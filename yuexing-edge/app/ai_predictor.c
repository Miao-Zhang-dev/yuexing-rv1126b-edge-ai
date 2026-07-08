#include "ai_predictor.h"
#include "logger.h"
#include "buzzer.h"
#include "watchdog.h"
#include "mqtt_client.h"
#include "rknn_api.h"

#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define FEATURE_DIM  84
#define OUTPUT_DIM   1
#define MAX_LAYERS   8
#define WINDOW_SIZE  10
#define NUM_SENSORS  3

#define ADAPTIVE_HISTORY_SIZE  200

static int g_use_adaptive_scaler = 0;

typedef struct {
    int count;
    int head;
    float history[ADAPTIVE_HISTORY_SIZE][FEATURE_DIM];
    float mean[FEATURE_DIM];
    float scale[FEATURE_DIM];
    int initialized;
} adaptive_scaler_t;

static adaptive_scaler_t g_adaptive = {0};

typedef struct {
    int in_features;
    int out_features;
    float *weights;
    float *bias;
} mlp_layer_t;

typedef struct {
    int num_layers;
    mlp_layer_t layers[MAX_LAYERS];
} mlp_model_t;

static mlp_model_t g_cpu_model = {0};
static int g_cpu_ready = 0;

static float g_scaler_mean[FEATURE_DIM] = {0};
static float g_scaler_scale[FEATURE_DIM] = {0};

static ai_result_t latest_result = {0};
static pthread_mutex_t ai_mutex = PTHREAD_MUTEX_INITIALIZER;

static int g_active_npu = 0;
static rknn_context g_rknn_ctx = 0;

static float clamp01(float x) {
    if (x < 0.0f) return 0.0f;
    if (x > 1.0f) return 1.0f;
    return x;
}

static float sigmoid_safe(float x) {
    if (x > 40.0f) return 1.0f;
    if (x < -40.0f) return 0.0f;
    return 1.0f / (1.0f + expf(-x));
}

/* ==================== Scaler ==================== */

static int load_scaler_params(const char *dir) {
    char path[512];

    snprintf(path, sizeof(path), "%s/scaler_mean.txt", dir);
    FILE *fp = fopen(path, "r");
    if (!fp) {
        logger_write(LOG_ERROR, "Missing %s", path);
        return -1;
    }

    for (int i = 0; i < FEATURE_DIM; i++) {
        if (fscanf(fp, "%f", &g_scaler_mean[i]) != 1) {
            fclose(fp);
            logger_write(LOG_ERROR, "Invalid scaler mean file: %s", path);
            return -1;
        }
    }
    fclose(fp);

    snprintf(path, sizeof(path), "%s/scaler_scale.txt", dir);
    fp = fopen(path, "r");
    if (!fp) {
        logger_write(LOG_ERROR, "Missing %s", path);
        return -1;
    }

    for (int i = 0; i < FEATURE_DIM; i++) {
        if (fscanf(fp, "%f", &g_scaler_scale[i]) != 1) {
            fclose(fp);
            logger_write(LOG_ERROR, "Invalid scaler scale file: %s", path);
            return -1;
        }
    }
    fclose(fp);

    for (int i = 0; i < FEATURE_DIM; i++) {
        if (fabsf(g_scaler_scale[i]) < 1e-6f) {
            g_scaler_scale[i] = 1.0f;
        }
    }

    return 0;
}

static void standardize(float *data) {
    if (g_use_adaptive_scaler) {
        for (int i = 0; i < FEATURE_DIM; i++) {
            float s = g_adaptive.scale[i];
            if (s < 0.001f) s = 1.0f;
            data[i] = (data[i] - g_adaptive.mean[i]) / s;
        }
    } else {
        for (int i = 0; i < FEATURE_DIM; i++) {
            data[i] = (data[i] - g_scaler_mean[i]) / g_scaler_scale[i];
        }
    }
}

static void adaptive_scaler_update(const float *features) {
    adaptive_scaler_t *a = &g_adaptive;

    for (int i = 0; i < FEATURE_DIM; i++) {
        a->history[a->head][i] = features[i];
    }

    a->head = (a->head + 1) % ADAPTIVE_HISTORY_SIZE;

    if (a->count < ADAPTIVE_HISTORY_SIZE) {
        a->count++;
    }

    for (int i = 0; i < FEATURE_DIM; i++) {
        float sum = 0.0f;
        for (int j = 0; j < a->count; j++) {
            sum += a->history[j][i];
        }
        a->mean[i] = sum / (float)a->count;
    }

    if (a->count >= WINDOW_SIZE) {
        for (int i = 0; i < FEATURE_DIM; i++) {
            float var = 0.0f;
            for (int j = 0; j < a->count; j++) {
                float d = a->history[j][i] - a->mean[i];
                var += d * d;
            }

            a->scale[i] = sqrtf(var / (float)a->count);
            if (a->scale[i] < 0.001f) {
                a->scale[i] = 1.0f;
            }
        }

        a->initialized = 1;
    }
}

/* ==================== CPU Inference ==================== */

static int cpu_load_weights(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        logger_write(LOG_ERROR, "Cannot open CPU weights: %s", path);
        return -1;
    }

    int32_t num_layers = 0;
    if (fread(&num_layers, sizeof(int32_t), 1, fp) != 1) {
        fclose(fp);
        return -1;
    }

    if (num_layers <= 0 || num_layers > MAX_LAYERS) {
        fclose(fp);
        logger_write(LOG_ERROR, "Invalid CPU MLP layer count: %d", num_layers);
        return -1;
    }

    g_cpu_model.num_layers = num_layers;

    for (int i = 0; i < num_layers; i++) {
        int32_t in_f = 0;
        int32_t out_f = 0;

        if (fread(&in_f, sizeof(int32_t), 1, fp) != 1 ||
            fread(&out_f, sizeof(int32_t), 1, fp) != 1) {
            fclose(fp);
            return -1;
        }

        if (in_f <= 0 || out_f <= 0 || in_f > 128 || out_f > 128) {
            fclose(fp);
            logger_write(LOG_ERROR, "Invalid MLP layer shape: %d -> %d", in_f, out_f);
            return -1;
        }

        g_cpu_model.layers[i].in_features = in_f;
        g_cpu_model.layers[i].out_features = out_f;
        g_cpu_model.layers[i].weights = (float *)malloc((size_t)in_f * (size_t)out_f * sizeof(float));
        g_cpu_model.layers[i].bias = (float *)malloc((size_t)out_f * sizeof(float));

        if (!g_cpu_model.layers[i].weights || !g_cpu_model.layers[i].bias) {
            fclose(fp);
            return -1;
        }

        if (fread(g_cpu_model.layers[i].weights, sizeof(float), (size_t)in_f * (size_t)out_f, fp) !=
                (size_t)in_f * (size_t)out_f ||
            fread(g_cpu_model.layers[i].bias, sizeof(float), (size_t)out_f, fp) != (size_t)out_f) {
            fclose(fp);
            return -1;
        }
    }

    fclose(fp);

    g_cpu_ready = 1;
    logger_write(LOG_INFO, "CPU MLP loaded: %d layers", num_layers);
    return 0;
}

static void relu_inplace(float *x, int n) {
    for (int i = 0; i < n; i++) {
        if (x[i] < 0.0f) {
            x[i] = 0.0f;
        }
    }
}

static void fc_forward(const mlp_layer_t *layer, const float *input, float *output) {
    for (int j = 0; j < layer->out_features; j++) {
        float sum = layer->bias[j];

        for (int i = 0; i < layer->in_features; i++) {
            sum += layer->weights[i * layer->out_features + j] * input[i];
        }

        output[j] = sum;
    }
}

static int cpu_infer(float *input, float *risk_out) {
    float buf1[128];
    float buf2[128];
    float *cur_in = buf1;
    float *cur_out = buf2;

    memcpy(cur_in, input, FEATURE_DIM * sizeof(float));

    for (int i = 0; i < g_cpu_model.num_layers; i++) {
        fc_forward(&g_cpu_model.layers[i], cur_in, cur_out);

        if (i < g_cpu_model.num_layers - 1) {
            relu_inplace(cur_out, g_cpu_model.layers[i].out_features);
        }

        float *tmp = cur_in;
        cur_in = cur_out;
        cur_out = tmp;
    }

    float raw = cur_in[0];
    float risk = sigmoid_safe(raw);

    *risk_out = clamp01(risk);

    logger_write(LOG_INFO, "AI debug: CPU raw=%.4f risk=%.4f", raw, *risk_out);
    return 0;
}

static void cpu_cleanup(void) {
    for (int i = 0; i < g_cpu_model.num_layers; i++) {
        free(g_cpu_model.layers[i].weights);
        free(g_cpu_model.layers[i].bias);
        g_cpu_model.layers[i].weights = NULL;
        g_cpu_model.layers[i].bias = NULL;
    }

    memset(&g_cpu_model, 0, sizeof(g_cpu_model));
    g_cpu_ready = 0;
}

/* ==================== NPU Inference ==================== */

static int npu_init(const char *model_path) {
    FILE *fp = fopen(model_path, "rb");
    if (!fp) {
        logger_write(LOG_ERROR, "Cannot open RKNN model: %s", model_path);
        return -1;
    }

    fseek(fp, 0, SEEK_END);
    int size = ftell(fp);
    rewind(fp);

    if (size <= 0) {
        fclose(fp);
        logger_write(LOG_ERROR, "Invalid RKNN model size: %s", model_path);
        return -1;
    }

    unsigned char *data = (unsigned char *)malloc((size_t)size);
    if (!data) {
        fclose(fp);
        return -1;
    }

    if (fread(data, 1, (size_t)size, fp) != (size_t)size) {
        free(data);
        fclose(fp);
        return -1;
    }

    fclose(fp);

    int ret = rknn_init(&g_rknn_ctx, data, size, 0, NULL);
    free(data);

    if (ret < 0) {
        logger_write(LOG_ERROR, "rknn_init failed: %d", ret);
        g_rknn_ctx = 0;
        return -1;
    }

    logger_write(LOG_INFO, "NPU initialized (RKNN, %d bytes)", size);
    return 0;
}

static int npu_infer(float *features, float *risk_out) {
    rknn_input inputs[1];
    memset(inputs, 0, sizeof(inputs));

    inputs[0].index = 0;
    inputs[0].type = RKNN_TENSOR_FLOAT32;
    inputs[0].size = FEATURE_DIM * sizeof(float);
    inputs[0].fmt = RKNN_TENSOR_UNDEFINED;
    inputs[0].buf = features;

    int ret = rknn_inputs_set(g_rknn_ctx, 1, inputs);
    if (ret < 0) {
        logger_write(LOG_ERROR, "rknn_inputs_set failed: %d", ret);
        return -1;
    }

    ret = rknn_run(g_rknn_ctx, NULL);
    if (ret < 0) {
        logger_write(LOG_ERROR, "rknn_run failed: %d", ret);
        return -1;
    }

    rknn_output outputs[1];
    memset(outputs, 0, sizeof(outputs));

    outputs[0].index = 0;
    outputs[0].want_float = 1;

    ret = rknn_outputs_get(g_rknn_ctx, 1, outputs, NULL);
    if (ret < 0) {
        logger_write(LOG_ERROR, "rknn_outputs_get failed: %d", ret);
        return -1;
    }

    float risk = ((float *)outputs[0].buf)[0];
    *risk_out = clamp01(risk);

    rknn_outputs_release(g_rknn_ctx, 1, outputs);

    logger_write(LOG_INFO, "AI debug: NPU risk raw=%.4f", *risk_out);
    return 0;
}

static void npu_cleanup(void) {
    if (g_rknn_ctx != 0) {
        rknn_destroy(g_rknn_ctx);
        g_rknn_ctx = 0;
    }
}

/* ==================== 84-dim Feature Engineering ==================== */

static float calc_mean(const float *values, int n) {
    float sum = 0.0f;

    for (int i = 0; i < n; i++) {
        sum += values[i];
    }

    return sum / (float)n;
}

static float calc_std(const float *values, int n, float mean) {
    float var = 0.0f;

    for (int i = 0; i < n; i++) {
        float d = values[i] - mean;
        var += d * d;
    }

    return sqrtf(var / (float)n);
}

static float calc_slope(const float *values, int n) {
    float sum_x = 0.0f;
    float sum_y = 0.0f;
    float sum_xy = 0.0f;
    float sum_xx = 0.0f;

    for (int i = 0; i < n; i++) {
        float x = (float)i;
        float y = values[i];

        sum_x += x;
        sum_y += y;
        sum_xy += x * y;
        sum_xx += x * x;
    }

    float nf = (float)n;
    float denom = nf * sum_xx - sum_x * sum_x;

    if (fabsf(denom) < 1e-8f) {
        return 0.0f;
    }

    return (nf * sum_xy - sum_x * sum_y) / denom;
}

static void build_feature_vector(const float history[WINDOW_SIZE][NUM_SENSORS], float *features) {
    int idx = 0;

    for (int i = 0; i < WINDOW_SIZE; i++) {
        for (int s = 0; s < NUM_SENSORS; s++) {
            features[idx++] = history[i][s];
        }
    }

    for (int i = 0; i < WINDOW_SIZE - 1; i++) {
        for (int s = 0; s < NUM_SENSORS; s++) {
            features[idx++] = history[i + 1][s] - history[i][s];
        }
    }

    for (int s = 0; s < NUM_SENSORS; s++) {
        float full[10];
        float first[5];
        float second[5];

        for (int i = 0; i < 10; i++) {
            full[i] = history[i][s];
        }

        for (int i = 0; i < 5; i++) {
            first[i] = history[i][s];
            second[i] = history[i + 5][s];
        }

        float mean_full = calc_mean(full, 10);
        float mean_first = calc_mean(first, 5);
        float mean_second = calc_mean(second, 5);

        features[idx++] = mean_full;
        features[idx++] = calc_std(full, 10, mean_full);
        features[idx++] = mean_first;
        features[idx++] = calc_std(first, 5, mean_first);
        features[idx++] = mean_second;
        features[idx++] = calc_std(second, 5, mean_second);
    }

    for (int s = 0; s < NUM_SENSORS; s++) {
        float full[10];
        float first[5];
        float second[5];

        for (int i = 0; i < 10; i++) {
            full[i] = history[i][s];
        }

        for (int i = 0; i < 5; i++) {
            first[i] = history[i][s];
            second[i] = history[i + 5][s];
        }

        features[idx++] = calc_slope(full, 10);
        features[idx++] = calc_slope(first, 5);
        features[idx++] = calc_slope(second, 5);
    }

    if (idx != FEATURE_DIM) {
        logger_write(LOG_ERROR, "Feature dim mismatch: got %d, expected %d", idx, FEATURE_DIM);
    }
}

/* ==================== Public Interface ==================== */

int ai_predictor_init(const app_config_t *cfg) {
    char dir_buf[512];
    const char *model_dir = "./model";
    const char *last_slash = strrchr(cfg->rknn_model_path, '/');

    if (last_slash) {
        int len = (int)(last_slash - cfg->rknn_model_path);
        if (len > 0 && len < (int)sizeof(dir_buf)) {
            memcpy(dir_buf, cfg->rknn_model_path, (size_t)len);
            dir_buf[len] = '\0';
            model_dir = dir_buf;
        }
    }

    if (load_scaler_params(model_dir) != 0) {
        logger_write(LOG_WARN, "Scaler files not found, switching to adaptive mode");
        g_use_adaptive_scaler = 1;
        memset(&g_adaptive, 0, sizeof(g_adaptive));
    } else {
        logger_write(LOG_INFO, "Scaler loaded from %s (file mode)", model_dir);
        g_use_adaptive_scaler = 0;
    }

    ai_mode_t mode = cfg->ai_mode;
    int npu_ok = 0;
    int cpu_ok = 0;

    if (mode == AI_MODE_NPU || mode == AI_MODE_AUTO) {
        if (npu_init(cfg->rknn_model_path) == 0) {
            npu_ok = 1;
        }
    }

    if (mode == AI_MODE_CPU || mode == AI_MODE_AUTO) {
        if (cpu_load_weights(cfg->cpu_weights_path) == 0) {
            cpu_ok = 1;
        }
    }

    if (mode == AI_MODE_AUTO) {
        g_active_npu = npu_ok ? 1 : 0;
    } else if (mode == AI_MODE_NPU) {
        g_active_npu = npu_ok ? 1 : 0;
    } else {
        g_active_npu = 0;
    }

    if (!g_active_npu && !cpu_ok) {
        logger_write(LOG_ERROR, "AI predictor init failed: no available inference backend");
        return -1;
    }

    logger_write(LOG_INFO, "AI predictor ready: mode=%s feature_dim=%d",
                 g_active_npu ? "NPU" : "CPU", FEATURE_DIM);

    return 0;
}

int ai_predictor_infer(float *features, int feature_len, ai_result_t *result) {
    if (feature_len != FEATURE_DIM) {
        return -1;
    }

    if (g_use_adaptive_scaler) {
        adaptive_scaler_update(features);

        if (!g_adaptive.initialized) {
            return -1;
        }
    }

    logger_write(LOG_INFO, "AI debug: features[0..4] before std: %.3f %.3f %.3f %.3f %.3f",
                 features[0], features[1], features[2], features[3], features[4]);

    standardize(features);

    logger_write(LOG_INFO, "AI debug: features[0..4] after std: %.3f %.3f %.3f %.3f %.3f",
                 features[0], features[1], features[2], features[3], features[4]);

    float prob_anomaly = 0.0f;

    struct timespec t0;
    struct timespec t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    int ret;
    if (g_active_npu) {
        ret = npu_infer(features, &prob_anomaly);
    } else {
        ret = cpu_infer(features, &prob_anomaly);
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);

    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 +
                (t1.tv_nsec - t0.tv_nsec) / 1000000.0;

    if (ret < 0) {
        return -1;
    }

    prob_anomaly = clamp01(prob_anomaly);

    pthread_mutex_lock(&ai_mutex);

    latest_result.risk_probability = prob_anomaly;
    latest_result.ai_alarm = (prob_anomaly >= 0.5f) ? 1 : 0;
    latest_result.inference_count++;
    latest_result.inference_time_ms = (float)ms;
    snprintf(latest_result.mode_str, sizeof(latest_result.mode_str), "%s",
             g_active_npu ? "NPU" : "CPU");

    *result = latest_result;

    pthread_mutex_unlock(&ai_mutex);

    return 0;
}

void ai_predictor_get_result(ai_result_t *result) {
    pthread_mutex_lock(&ai_mutex);
    *result = latest_result;
    pthread_mutex_unlock(&ai_mutex);
}

int ai_predictor_is_ready(void) {
    if (g_active_npu) {
        return g_rknn_ctx != 0;
    }

    return g_cpu_ready;
}

void ai_predictor_cleanup(void) {
    npu_cleanup();
    cpu_cleanup();
    logger_write(LOG_INFO, "AI predictor cleaned up");
}

void *ai_thread_func(void *arg) {
    extern volatile int g_running;
    (void)arg;

    logger_write(LOG_INFO, "AI thread started (%s, 84-dim features)",
                 g_active_npu ? "NPU" : "CPU");

    float history[WINDOW_SIZE][NUM_SENSORS] = {0};
    int count = 0;
    time_t last_ai_timestamp = 0;

    while (g_running) {
        watchdog_kick(WD_THREAD_AI);
        sleep(2);

        mqtt_latest_data_t latest;

        if (mqtt_data_peek(&latest) != 0 || !latest.updated) {
            continue;
        }

        if (latest.timestamp <= last_ai_timestamp) {
            continue;
        }

        last_ai_timestamp = latest.timestamp;

        for (int i = 0; i < WINDOW_SIZE - 1; i++) {
            history[i][0] = history[i + 1][0];
            history[i][1] = history[i + 1][1];
            history[i][2] = history[i + 1][2];
        }

        history[WINDOW_SIZE - 1][0] = latest.temperature;
        history[WINDOW_SIZE - 1][1] = latest.humidity;
        history[WINDOW_SIZE - 1][2] = latest.lux;

        if (count < WINDOW_SIZE) {
            count++;
        }

        if (count < WINDOW_SIZE) {
            continue;
        }

        float features[FEATURE_DIM];
        build_feature_vector(history, features);

        ai_result_t result;

        if (ai_predictor_infer(features, FEATURE_DIM, &result) == 0) {
            logger_write(LOG_INFO, "AI(%s): risk=%.3f alarm=%d count=%d time=%.2fms",
                         result.mode_str,
                         result.risk_probability,
                         result.ai_alarm,
                         result.inference_count,
                         result.inference_time_ms);

            if (result.ai_alarm) {
                logger_write(LOG_WARN, "AI predicted anomaly! Risk=%.3f [%s]",
                             result.risk_probability,
                             result.mode_str);
                buzzer_beep(300);
            }
        }
    }

    logger_write(LOG_INFO, "AI thread stopped");
    return NULL;
}
/**
 * @file fusion_engine.c
 * @brief 多模型融合推理引擎实现
 *
 * 融合三种推理方法：
 *   1. 规则引擎 — 基于config.ini阈值，计算超限程度评分
 *   2. Z-Score统计 — 滑动窗口标准差检测异常
 *   3. AI模型推理 — 调用ai_predictor_infer（保持兼容）
 *
 * 通过加权融合产生最终告警决策，内部数据用mutex保护。
 */

#include "fusion_engine.h"
#include "ai_predictor.h"
#include "logger.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <pthread.h>
#include <time.h>

/* ========== 内部常量 ========== */

/* Z-Score滑动窗口大小（20个采样点） */
#define ZSCORE_WINDOW_SIZE   20

/* 异常事件历史记录最大条数 */
#define EVENT_HISTORY_MAX    50

/* ========== 阈值配置（默认值，可通过远程更新覆盖） ========== */

static struct {
    float temp_high;
    float humi_low;
    float humi_high;
    float lux_high;
} s_thresholds = {
    .temp_high = 40.0f,
    .humi_low  = 20.0f,
    .humi_high = 80.0f,
    .lux_high  = 10000.0f
};

/* ========== Z-Score滑动窗口 ========== */

typedef struct {
    float temp[ZSCORE_WINDOW_SIZE];
    float humi[ZSCORE_WINDOW_SIZE];
    float lux[ZSCORE_WINDOW_SIZE];
    int   count;
    int   head;
} zscore_window_t;

static zscore_window_t s_zscore_win;

/* ========== 融合引擎全局状态 ========== */

static fusion_config_t s_config;
static fusion_result_t s_last_result;
static int s_initialized = 0;
static int s_ai_available = 0;
static int s_total_infer_count = 0;
static pthread_mutex_t s_mutex = PTHREAD_MUTEX_INITIALIZER;

/* ========== 异常事件历史 ========== */

typedef struct {
    long  timestamp;
    float temp;
    float humi;
    float lux;
    float fused_score;
    char  method[16];
} event_record_t;

static event_record_t s_event_history[EVENT_HISTORY_MAX];
static int s_event_count = 0;
static int s_event_head = 0;

/* ========== 内部辅助函数 ========== */

static void zscore_window_push(float temp, float humi, float lux)
{
    zscore_window_t *w = &s_zscore_win;
    w->temp[w->head] = temp;
    w->humi[w->head] = humi;
    w->lux[w->head]  = lux;
    w->head = (w->head + 1) % ZSCORE_WINDOW_SIZE;
    if (w->count < ZSCORE_WINDOW_SIZE) {
        w->count++;
    }
}

static float calc_mean(const float *data, int count)
{
    if (count <= 0) return 0.0f;
    float sum = 0.0f;
    for (int i = 0; i < count; i++) sum += data[i];
    return sum / count;
}

static float calc_stddev(const float *data, int count, float mean)
{
    if (count <= 1) return 0.001f;
    float sum_sq = 0.0f;
    for (int i = 0; i < count; i++) {
        float diff = data[i] - mean;
        sum_sq += diff * diff;
    }
    return sqrtf(sum_sq / count);
}

static float calc_zscore(float value, const float *data, int count)
{
    if (count < 3) return 0.0f;
    float mean = calc_mean(data, count);
    float std  = calc_stddev(data, count, mean);
    if (std < 0.001f) std = 0.001f;
    return fabsf(value - mean) / std;
}

/* 变化率检测：最近 N 个采样点的最大变化率 */
#define RATE_WINDOW_SIZE   5
#define RATE_TEMP_MAX      5.0f   /* 5秒内温度变化超过5°C */
#define RATE_HUMI_MAX      20.0f  /* 5秒内湿度变化超过20% */
#define RATE_LUX_MAX       5000.0f /* 5秒内光照变化超过5000lx */

static float s_rate_temp[RATE_WINDOW_SIZE];
static float s_rate_humi[RATE_WINDOW_SIZE];
static float s_rate_lux[RATE_WINDOW_SIZE];
static int   s_rate_count = 0;
static int   s_rate_head = 0;

static void rate_window_push(float temp, float humi, float lux)
{
    s_rate_temp[s_rate_head] = temp;
    s_rate_humi[s_rate_head] = humi;
    s_rate_lux[s_rate_head]  = lux;
    s_rate_head = (s_rate_head + 1) % RATE_WINDOW_SIZE;
    if (s_rate_count < RATE_WINDOW_SIZE) s_rate_count++;
}

static float rate_engine_eval(void)
{
    if (s_rate_count < 3) return 0.0f;

    /* 计算窗口内最大变化量 */
    float max_dt = 0.0f, max_dh = 0.0f, max_dl = 0.0f;
    for (int i = 0; i < s_rate_count; i++) {
        for (int j = i + 1; j < s_rate_count; j++) {
            float dt = fabsf(s_rate_temp[i] - s_rate_temp[j]);
            float dh = fabsf(s_rate_humi[i] - s_rate_humi[j]);
            float dl = fabsf(s_rate_lux[i] - s_rate_lux[j]);
            if (dt > max_dt) max_dt = dt;
            if (dh > max_dh) max_dh = dh;
            if (dl > max_dl) max_dl = dl;
        }
    }

    float scores[3] = {0};
    if (max_dt > RATE_TEMP_MAX)
        scores[0] = (max_dt > RATE_TEMP_MAX * 2) ? 1.0f : 0.5f;
    if (max_dh > RATE_HUMI_MAX)
        scores[1] = (max_dh > RATE_HUMI_MAX * 2) ? 1.0f : 0.5f;
    if (max_dl > RATE_LUX_MAX)
        scores[2] = (max_dl > RATE_LUX_MAX * 2) ? 1.0f : 0.5f;

    float max_score = 0.0f;
    for (int i = 0; i < 3; i++)
        if (scores[i] > max_score) max_score = scores[i];
    return max_score;
}

/* ========== 规则引擎 ========== */

static float rule_eval_single(float value, float threshold, int is_high)
{
    float exceed_ratio;
    if (is_high) {
        if (value <= threshold) return 0.0f;
        exceed_ratio = (value - threshold) / threshold;
    } else {
        if (value >= threshold) return 0.0f;
        exceed_ratio = (threshold - value) / threshold;
    }
    if (exceed_ratio <= 0.10f) return 0.3f;
    else if (exceed_ratio <= 0.30f) return 0.6f;
    else return 1.0f;
}

static float rule_engine_eval(float temp, float humi, float lux)
{
    /* 绝对阈值评分 */
    float scores[4];
    scores[0] = rule_eval_single(temp, s_thresholds.temp_high, 1);
    scores[1] = rule_eval_single(humi, s_thresholds.humi_low, 0);
    scores[2] = rule_eval_single(humi, s_thresholds.humi_high, 1);
    scores[3] = rule_eval_single(lux, s_thresholds.lux_high, 1);

    float max_score = 0.0f;
    for (int i = 0; i < 4; i++) {
        if (scores[i] > max_score) max_score = scores[i];
    }

    /* 变化率评分（与绝对阈值取最大值） */
    float rate_score = rate_engine_eval();
    if (rate_score > max_score) max_score = rate_score;

    return max_score;
}

/* ========== Z-Score统计方法 ========== */

static float zscore_engine_eval(float temp, float humi, float lux)
{
    zscore_window_t *w = &s_zscore_win;
    if (w->count < 3) return 0.0f;

    float max_score = 0.0f;
    float vals[] = {temp, humi, lux};
    const float *arrays[] = {w->temp, w->humi, w->lux};

    for (int s = 0; s < 3; s++) {
        float z = calc_zscore(vals[s], arrays[s], w->count);
        float sc = 0.0f;
        if (z > 3.0f) sc = 1.0f;
        else if (z > 2.0f) { sc = z / 4.0f; if (sc > 1.0f) sc = 1.0f; }
        if (sc > max_score) max_score = sc;
    }
    return max_score;
}

/* ========== AI模型推理 ========== */

static float ai_engine_eval(float temp, float humi, float lux)
{
    (void)temp;
    (void)humi;
    (void)lux;

    /* 动态检查 AI 是否可用，而非仅在初始化时检查一次 */
    if (!ai_predictor_is_ready()) return 0.0f;

    ai_result_t ai_res;
    memset(&ai_res, 0, sizeof(ai_res));
    ai_predictor_get_result(&ai_res);
    return ai_res.risk_probability;
}

/* ========== 异常事件记录 ========== */

static void record_event(long timestamp, float temp, float humi, float lux,
                         float fused_score, const char *method)
{
    event_record_t *ev = &s_event_history[s_event_head];
    ev->timestamp   = timestamp;
    ev->temp        = temp;
    ev->humi        = humi;
    ev->lux         = lux;
    ev->fused_score = fused_score;
    snprintf(ev->method, sizeof(ev->method), "%s", method);

    s_event_head = (s_event_head + 1) % EVENT_HISTORY_MAX;
    if (s_event_count < EVENT_HISTORY_MAX) s_event_count++;
}

/* ========== 公共接口 ========== */

int fusion_engine_init(const fusion_config_t *cfg)
{
    if (!cfg) return -1;

    pthread_mutex_lock(&s_mutex);
    memcpy(&s_config, cfg, sizeof(fusion_config_t));
    memset(&s_zscore_win, 0, sizeof(zscore_window_t));
    memset(&s_last_result, 0, sizeof(fusion_result_t));
    memset(s_event_history, 0, sizeof(s_event_history));
    s_event_count = 0;
    s_event_head  = 0;
    s_ai_available = ai_predictor_is_ready();
    s_total_infer_count = 0;
    s_initialized = 1;
    pthread_mutex_unlock(&s_mutex);
    return 0;
}

int fusion_engine_infer(float temp, float humi, float lux, fusion_result_t *result)
{
    if (!s_initialized || !result) return -1;

    pthread_mutex_lock(&s_mutex);

    zscore_window_push(temp, humi, lux);
    rate_window_push(temp, humi, lux);

    float rule_score   = rule_engine_eval(temp, humi, lux);
    float zscore_score = zscore_engine_eval(temp, humi, lux);
    float ai_score     = ai_engine_eval(temp, humi, lux);

    /* 加权融合 */
    float w_rule   = s_config.rule_weight;
    float w_zscore = s_config.zscore_weight;
    float w_ai     = s_config.ai_weight;

    /* 动态检查 AI 可用性，实时调整权重 */
    int ai_ready_now = ai_predictor_is_ready();
    if (!ai_ready_now && w_ai > 0.0f) {
        float total_other = w_rule + w_zscore;
        if (total_other > 0.001f) {
            w_rule   = w_rule * (1.0f + w_ai / total_other);
            w_zscore = w_zscore * (1.0f + w_ai / total_other);
        } else {
            w_rule = 0.5f; w_zscore = 0.5f;
        }
        w_ai = 0.0f;
    }

    float fused_score = w_rule * rule_score + w_zscore * zscore_score + w_ai * ai_score;
    if (fused_score < 0.0f) fused_score = 0.0f;
    if (fused_score > 1.0f) fused_score = 1.0f;

    int final_alarm = (fused_score >= s_config.alarm_threshold) ? 1 : 0;

    /* 确定触发方法 */
    char method[16];
    if (rule_score >= s_config.alarm_threshold &&
        zscore_score < s_config.alarm_threshold &&
        ai_score < s_config.alarm_threshold) {
        snprintf(method, sizeof(method), "RULE");
    } else if (zscore_score >= s_config.alarm_threshold &&
               rule_score < s_config.alarm_threshold &&
               ai_score < s_config.alarm_threshold) {
        snprintf(method, sizeof(method), "ZSCORE");
    } else if (ai_score >= s_config.alarm_threshold &&
               rule_score < s_config.alarm_threshold &&
               zscore_score < s_config.alarm_threshold) {
        snprintf(method, sizeof(method), "AI");
    } else {
        snprintf(method, sizeof(method), "FUSED");
    }

    /* 置信度 */
    float confidence = 0.0f;
    if (final_alarm) {
        int agree = 0;
        if (rule_score >= s_config.alarm_threshold) agree++;
        if (zscore_score >= s_config.alarm_threshold) agree++;
        if (ai_score >= s_config.alarm_threshold) agree++;
        confidence = (float)agree / 3.0f;
    } else {
        int agree = 0;
        if (rule_score < s_config.alarm_threshold) agree++;
        if (zscore_score < s_config.alarm_threshold) agree++;
        if (ai_score < s_config.alarm_threshold) agree++;
        confidence = (float)agree / 3.0f;
    }

    result->rule_score   = rule_score;
    result->zscore_score = zscore_score;
    result->ai_score     = ai_score;
    result->fused_score  = fused_score;
    result->final_alarm  = final_alarm;
    snprintf(result->method, sizeof(result->method), "%s", method);
    result->confidence   = confidence;

    memcpy(&s_last_result, result, sizeof(fusion_result_t));
    s_total_infer_count++;

    logger_write(LOG_INFO,
                 "fusion: rule=%.3f zscore=%.3f ai=%.3f fused=%.3f alarm=%d method=%s",
                 rule_score, zscore_score, ai_score, fused_score, final_alarm, method);

    if (final_alarm) {
        record_event((long)time(NULL), temp, humi, lux, fused_score, method);
    }

    pthread_mutex_unlock(&s_mutex);
    return 0;
}

void fusion_engine_get_status(char *buf, int buf_size)
{
    if (!buf || buf_size <= 0) return;
    pthread_mutex_lock(&s_mutex);
    snprintf(buf, buf_size,
             "{"
             "\"rule_score\":%.4f,"
             "\"zscore_score\":%.4f,"
             "\"ai_score\":%.4f,"
             "\"fused_score\":%.4f,"
             "\"final_alarm\":%d,"
             "\"method\":\"%s\","
             "\"confidence\":%.4f,"
             "\"ai_available\":%d,"
             "\"total_infer\":%d,"
             "\"zscore_window_count\":%d,"
             "\"event_history_count\":%d,"
             "\"config\":{"
             "\"rule_weight\":%.3f,"
             "\"zscore_weight\":%.3f,"
             "\"ai_weight\":%.3f,"
             "\"alarm_threshold\":%.3f"
             "}"
             "}",
             s_last_result.rule_score, s_last_result.zscore_score,
             s_last_result.ai_score, s_last_result.fused_score,
             s_last_result.final_alarm, s_last_result.method,
             s_last_result.confidence, s_ai_available,
             s_total_infer_count, s_zscore_win.count, s_event_count,
             s_config.rule_weight, s_config.zscore_weight,
             s_config.ai_weight, s_config.alarm_threshold);
    pthread_mutex_unlock(&s_mutex);
}

void fusion_engine_get_history(char *buf, int buf_size)
{
    if (!buf || buf_size <= 0) return;
    pthread_mutex_lock(&s_mutex);
    int offset = 0;
    offset += snprintf(buf + offset, buf_size - offset, "[");
    int start = (s_event_count < EVENT_HISTORY_MAX) ? 0 : s_event_head;
    for (int i = 0; i < s_event_count && offset < buf_size - 2; i++) {
        int idx = (start + i) % EVENT_HISTORY_MAX;
        event_record_t *ev = &s_event_history[idx];
        if (i > 0) offset += snprintf(buf + offset, buf_size - offset, ",");
        offset += snprintf(buf + offset, buf_size - offset,
                           "{\"timestamp\":%ld,\"temp\":%.1f,\"humi\":%.1f,"
                           "\"lux\":%.0f,\"fused_score\":%.4f,\"method\":\"%s\"}",
                           ev->timestamp, ev->temp, ev->humi,
                           ev->lux, ev->fused_score, ev->method);
    }
    offset += snprintf(buf + offset, buf_size - offset, "]");
    pthread_mutex_unlock(&s_mutex);
}

void fusion_engine_get_stats(char *buf, int buf_size)
{
    if (!buf || buf_size <= 0) return;
    pthread_mutex_lock(&s_mutex);
    int rule_count = 0, zscore_count = 0, ai_count = 0, fused_count = 0;
    int start = (s_event_count < EVENT_HISTORY_MAX) ? 0 : s_event_head;
    for (int i = 0; i < s_event_count; i++) {
        int idx = (start + i) % EVENT_HISTORY_MAX;
        if (strcmp(s_event_history[idx].method, "RULE") == 0) rule_count++;
        else if (strcmp(s_event_history[idx].method, "ZSCORE") == 0) zscore_count++;
        else if (strcmp(s_event_history[idx].method, "AI") == 0) ai_count++;
        else fused_count++;
    }
    snprintf(buf, buf_size,
             "{"
             "\"total_infer\":%d,"
             "\"total_events\":%d,"
             "\"rule_events\":%d,"
             "\"zscore_events\":%d,"
             "\"ai_events\":%d,"
             "\"fused_events\":%d,"
             "\"ai_available\":%d,"
             "\"zscore_window_size\":%d,"
             "\"zscore_window_used\":%d"
             "}",
             s_total_infer_count, s_event_count,
             rule_count, zscore_count, ai_count, fused_count,
             s_ai_available, ZSCORE_WINDOW_SIZE, s_zscore_win.count);
    pthread_mutex_unlock(&s_mutex);
}

void fusion_engine_cleanup(void)
{
    pthread_mutex_lock(&s_mutex);
    s_initialized = 0;
    memset(&s_zscore_win, 0, sizeof(zscore_window_t));
    memset(&s_last_result, 0, sizeof(fusion_result_t));
    memset(s_event_history, 0, sizeof(s_event_history));
    s_event_count = 0;
    s_event_head  = 0;
    s_total_infer_count = 0;
    pthread_mutex_unlock(&s_mutex);
}

int fusion_engine_update_config(const char *json)
{
    if (!json || !s_initialized) return -1;
    float val;
    pthread_mutex_lock(&s_mutex);

    char key[64];
    const char *p;

    snprintf(key, sizeof(key), "\"rule_weight\":");
    p = strstr(json, key);
    if (p) { p += strlen(key); val = strtof(p, NULL); if (val >= 0.0f && val <= 1.0f) s_config.rule_weight = val; }

    snprintf(key, sizeof(key), "\"zscore_weight\":");
    p = strstr(json, key);
    if (p) { p += strlen(key); val = strtof(p, NULL); if (val >= 0.0f && val <= 1.0f) s_config.zscore_weight = val; }

    snprintf(key, sizeof(key), "\"ai_weight\":");
    p = strstr(json, key);
    if (p) { p += strlen(key); val = strtof(p, NULL); if (val >= 0.0f && val <= 1.0f) s_config.ai_weight = val; }

    snprintf(key, sizeof(key), "\"alarm_threshold\":");
    p = strstr(json, key);
    if (p) { p += strlen(key); val = strtof(p, NULL); if (val >= 0.0f && val <= 1.0f) s_config.alarm_threshold = val; }

    snprintf(key, sizeof(key), "\"temp_high\":");
    p = strstr(json, key);
    if (p) { p += strlen(key); val = strtof(p, NULL); if (val > 0.0f) s_thresholds.temp_high = val; }

    snprintf(key, sizeof(key), "\"humi_low\":");
    p = strstr(json, key);
    if (p) { p += strlen(key); val = strtof(p, NULL); if (val > 0.0f) s_thresholds.humi_low = val; }

    snprintf(key, sizeof(key), "\"humi_high\":");
    p = strstr(json, key);
    if (p) { p += strlen(key); val = strtof(p, NULL); if (val > 0.0f) s_thresholds.humi_high = val; }

    snprintf(key, sizeof(key), "\"lux_high\":");
    p = strstr(json, key);
    if (p) { p += strlen(key); val = strtof(p, NULL); if (val > 0.0f) s_thresholds.lux_high = val; }

    pthread_mutex_unlock(&s_mutex);
    return 0;
}

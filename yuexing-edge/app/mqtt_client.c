#include "mqtt_client.h"
#include "logger.h"
#include "database.h"
#include "watchdog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <mosquitto.h>

#include "common.h"
#include "alarm.h"

// 从 JSON 字符串中提取指定 key 的 float 值
static float json_get_float(const char *json, const char *key) {
    char search[64];
    snprintf(search, sizeof(search), "\"%s\":", key);
    const char *p = strstr(json, search);
    if (!p) return -1.0f;
    p += strlen(search);
    return strtof(p, NULL);
}

/* ---------- 共享最新数据（线程安全） ---------- */
static mqtt_latest_data_t latest_data;
static pthread_mutex_t data_mutex = PTHREAD_MUTEX_INITIALIZER;

void mqtt_data_init(void) {
    pthread_mutex_lock(&data_mutex);
    memset(&latest_data, 0, sizeof(latest_data));
    latest_data.updated = 0;
    pthread_mutex_unlock(&data_mutex);
}

void mqtt_data_update(time_t ts, float temp, float humi, float lux, int alarm) {
    pthread_mutex_lock(&data_mutex);
    latest_data.timestamp = ts;
    latest_data.temperature = temp;
    latest_data.humidity = humi;
    latest_data.lux = lux;
    latest_data.alarm_level = alarm;
    latest_data.updated = 1;
    pthread_mutex_unlock(&data_mutex);
}

/* ---------- MQTT 客户端全局变量 ---------- */
static struct mosquitto *mosq = NULL;
static mqtt_config_t mqtt_cfg;
static volatile int mqtt_connected = 0;
static pthread_t mqtt_tid;
static time_t mqtt_last_publish_ts = 0;

/* ---------- 补发缓存消息 ---------- */
static void mqtt_resend_cached(void) {
    if (!mosq) return;

    int count;
    char **topics, **payloads;
    int *qos_arr, *ids;

    if (database_get_cached_mqtt(&topics, &payloads, &qos_arr, &ids, &count) != 0 || count == 0)
        return;

    logger_write(LOG_INFO, "Found %d cached messages, resending...", count);
    for (int i = 0; i < count; i++) {
        int ret = mosquitto_publish(mosq, NULL, topics[i], strlen(payloads[i]), payloads[i], qos_arr[i], false);
        if (ret == MOSQ_ERR_SUCCESS) {
            database_delete_cached_mqtt(ids[i]);
        } else {
            logger_write(LOG_WARN, "Resend failed for cached id %d, will retry later", ids[i]);
        }
        free(topics[i]);
        free(payloads[i]);
    }
    free(topics);
    free(payloads);
    free(qos_arr);
    free(ids);
}

/* ---------- 消息接收回调（处理远程控制指令） ---------- */
static void on_message(struct mosquitto *mosq, void *obj, const struct mosquitto_message *msg) {
    (void)obj;
    if (msg->payloadlen == 0) return;

    char payload[256];
    int len = msg->payloadlen > 255 ? 255 : msg->payloadlen;
    memcpy(payload, msg->payload, len);
    payload[len] = '\0';

    logger_write(LOG_INFO, "MQTT control received: %s", payload);

    float temp_high = json_get_float(payload, "temp_high");
    float humi_low  = json_get_float(payload, "humi_low");
    float humi_high = json_get_float(payload, "humi_high");
    float lux_high  = json_get_float(payload, "lux_high");

    const alarm_config_t *cur = alarm_get_config();
    alarm_config_t new_cfg;
    memcpy(&new_cfg, cur, sizeof(alarm_config_t));

    int changed = 0;
    if (temp_high > 0) { new_cfg.temp_high = temp_high; changed = 1; }
    if (humi_low > 0)  { new_cfg.humi_low  = humi_low;  changed = 1; }
    if (humi_high > 0) { new_cfg.humi_high = humi_high; changed = 1; }
    if (lux_high > 0)  { new_cfg.lux_high  = lux_high;  changed = 1; }

    char response[256];
    if (changed) {
        alarm_update_config(&new_cfg);
        snprintf(response, sizeof(response),
                 "{\"result\":\"ok\",\"temp_high\":%.1f,\"humi_low\":%.1f,\"humi_high\":%.1f,\"lux_high\":%.0f}",
                 new_cfg.temp_high, new_cfg.humi_low, new_cfg.humi_high, new_cfg.lux_high);
    } else {
        snprintf(response, sizeof(response),
                 "{\"result\":\"error\",\"message\":\"no valid keys\"}");
    }

    mosquitto_publish(mosq, NULL, "yuexing/response", strlen(response), response, 0, false);
    logger_write(LOG_INFO, "Control response: %s", response);
}

/* 回调：连接成功 */
static void on_connect(struct mosquitto *mosq, void *obj, int rc) {
    (void)mosq;
    (void)obj;
    if (rc == 0) {
        logger_write(LOG_INFO, "MQTT connected to %s:%d", mqtt_cfg.broker, mqtt_cfg.port);
        mqtt_connected = 1;
        mosquitto_subscribe(mosq, NULL, "yuexing/control", 0);
        mqtt_resend_cached();
    } else {
        logger_write(LOG_ERROR, "MQTT connect failed: %d", rc);
        mqtt_connected = 0;
    }
}

/* 回调：断开连接 */
static void on_disconnect(struct mosquitto *mosq, void *obj, int rc) {
    (void)mosq;
    (void)obj;
    logger_write(LOG_WARN, "MQTT disconnected (rc=%d)", rc);
    mqtt_connected = 0;
}

/* 线程函数：定期上报数据 */
void *mqtt_thread_func(void *arg) {
    (void)arg;
    mosquitto_lib_init();

    mosq = mosquitto_new(NULL, true, NULL);
    if (!mosq) {
        logger_write(LOG_ERROR, "Failed to create MQTT client");
        return NULL;
    }

    mosquitto_connect_callback_set(mosq, on_connect);
    mosquitto_disconnect_callback_set(mosq, on_disconnect);
    mosquitto_message_callback_set(mosq, on_message);

    mosquitto_subscribe(mosq, NULL, "yuexing/control", 0);

    int rc = mosquitto_connect(mosq, mqtt_cfg.broker, mqtt_cfg.port, 60);
    if (rc != MOSQ_ERR_SUCCESS) {
        logger_write(LOG_ERROR, "MQTT connect error: %s", mosquitto_strerror(rc));
        mosquitto_destroy(mosq);
        mosq = NULL;
        mosquitto_lib_cleanup();
        return NULL;
    }

    mosquitto_loop_start(mosq);

    while (g_running) {
        watchdog_kick(WD_THREAD_MQTT);

        sleep(5);

        mqtt_latest_data_t data;
        if (mqtt_data_peek(&data) != 0) continue;

        if (!data.updated || data.timestamp <= mqtt_last_publish_ts || !mqtt_connected) continue;

        char payload[256];
        snprintf(payload, sizeof(payload),
                "{\"timestamp\":%ld,\"temperature\":%.1f,\"humidity\":%.1f,\"lux\":%.0f,\"alarm\":%d}",
                data.timestamp, data.temperature, data.humidity, data.lux, data.alarm_level);

        int pub_rc = mosquitto_publish(mosq, NULL, mqtt_cfg.topic, strlen(payload), payload, mqtt_cfg.qos, false);
        if (pub_rc != MOSQ_ERR_SUCCESS) {
            logger_write(LOG_WARN, "MQTT publish failed, caching locally");
            database_cache_mqtt(mqtt_cfg.topic, payload, mqtt_cfg.qos);
        } else {
            logger_write(LOG_INFO, "MQTT published: %s", payload);
            mqtt_last_publish_ts = data.timestamp;
            mqtt_resend_cached();
        }
    }

    mosquitto_loop_stop(mosq, true);
    mosquitto_disconnect(mosq);
    mosquitto_destroy(mosq);
    mosquitto_lib_cleanup();
    logger_write(LOG_INFO, "MQTT thread exited");
    return NULL;
}

int mqtt_start(const mqtt_config_t *cfg) {
    memcpy(&mqtt_cfg, cfg, sizeof(mqtt_config_t));
    if (pthread_create(&mqtt_tid, NULL, mqtt_thread_func, NULL) != 0) {
        logger_write(LOG_ERROR, "Failed to create MQTT thread");
        return -1;
    }
    return 0;
}

int mqtt_data_peek(mqtt_latest_data_t *data) {
    if (!data) return -1;
    pthread_mutex_lock(&data_mutex);
    *data = latest_data;
    pthread_mutex_unlock(&data_mutex);
    return 0;
}

int mqtt_data_get(mqtt_latest_data_t *data) {
    return mqtt_data_peek(data);
}

void mqtt_cleanup(void) {
    if (mqtt_tid) {
        pthread_join(mqtt_tid, NULL);
    }
}

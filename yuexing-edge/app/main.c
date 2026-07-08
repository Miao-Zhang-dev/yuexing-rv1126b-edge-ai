#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <pthread.h>
#include <errno.h>

#include "database.h"
#include "config.h"
#include "logger.h"
#include "ringbuf.h"
#include "sht30.h"
#include "bh1750.h"
#include "buzzer.h"
#include "alarm.h"
#include "mqtt_client.h"
#include "common.h"
#include "ai_predictor.h"
#include "watchdog.h"
#include "web_server.h"
#include "fusion_engine.h"

volatile int g_running = 1;
static ringbuf_t g_rb;
static app_config_t g_cfg;
static pthread_t g_collector_tid, g_web_tid, g_ai_tid, g_wd_tid;
static int g_has_ai = 0, g_has_wd = 0;

static void signal_handler(int sig) {
    (void)sig;
    g_running = 0;
}

static int find_config(const char *filename, app_config_t *cfg) {
    const char *paths[] = { ".", "/etc/yuexing-edge", NULL };
    for (int i = 0; paths[i] != NULL; i++) {
        char full[256];
        snprintf(full, sizeof(full), "%s/%s", paths[i], filename);
        if (config_load(full, cfg) == 0) {
            logger_write(LOG_INFO, "Config loaded from %s", full);
            return 0;
        }
    }
    return -1;
}

static void *collector_thread(void *arg) {
    (void)arg;
    if (sht30_init("/dev/i2c-4") < 0) {
        logger_write(LOG_ERROR, "SHT30 init failed, collector exiting");
        return NULL;
    }
    if (bh1750_init("/dev/i2c-4") < 0) {
        logger_write(LOG_ERROR, "BH1750 init failed, collector exiting");
        sht30_close();
        return NULL;
    }
    logger_write(LOG_INFO, "Sensor collector started");

    while (g_running) {
        float temp, humi, lux;
        if (sht30_read(&temp, &humi) == 0 && bh1750_read(&lux) == 0) {
            alarm_level_t lvl = alarm_evaluate(temp, humi, lux);
            env_data_t data;
            data.timestamp = time(NULL);
            data.temperature = temp;
            data.humidity = humi;
            data.lux = lux;
            data.alarm_level = lvl;
            ringbuf_push(&g_rb, &data);
            database_insert(data.timestamp, data.temperature, data.humidity, data.lux, data.alarm_level);
        } else {
            logger_write(LOG_ERROR, "Sensor read error");
        }
        watchdog_kick(WD_THREAD_COLLECTOR);
        usleep(g_cfg.sample_interval_ms * 1000);
    }
    sht30_close();
    bh1750_close();
    logger_write(LOG_INFO, "Sensor collector stopped");
    return NULL;
}

int main(int argc, char *argv[]) {
    int daemon_mode = 0;
    if (argc > 1 && strcmp(argv[1], "-d") == 0) daemon_mode = 1;

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    if (logger_init(daemon_mode ? "/tmp" : ".") < 0) {
        fprintf(stderr, "Logger init failed\n");
        return 1;
    }
    logger_write(LOG_INFO, "yuexing-edge starting...");

    if (find_config("config.ini", &g_cfg) != 0) {
        logger_write(LOG_WARN, "Config file not found, using defaults");
    }

    if (buzzer_init("/dev/gpiochip4", 0) < 0) {
        logger_write(LOG_ERROR, "Buzzer init failed, alarm disabled");
    }

    alarm_config_t alarm_cfg;
    alarm_cfg.temp_high = g_cfg.temp_high;
    alarm_cfg.humi_low = g_cfg.humi_low;
    alarm_cfg.humi_high = g_cfg.humi_high;
    alarm_cfg.lux_high = g_cfg.lux_high;
    alarm_cfg.cooldown_sec = 10;
    alarm_init(&alarm_cfg);

    ringbuf_init(&g_rb);
    if (database_init(g_cfg.db_path) < 0) {
        logger_write(LOG_WARN, "Database init failed, trying /tmp/env.db");
        if (database_init("/tmp/env.db") < 0)
            logger_write(LOG_ERROR, "Database init failed, running without DB");
    }

    mqtt_data_init();
    mqtt_config_t mqtt_conf;
    strcpy(mqtt_conf.broker, g_cfg.mqtt_broker);
    mqtt_conf.port = g_cfg.mqtt_port;
    strcpy(mqtt_conf.topic, g_cfg.mqtt_topic);
    mqtt_conf.qos = 0;
    if (mqtt_start(&mqtt_conf) != 0)
        logger_write(LOG_WARN, "MQTT start failed, running without MQTT");

    if (pthread_create(&g_wd_tid, NULL, watchdog_thread_func, NULL) != 0)
        logger_write(LOG_WARN, "Failed to start watchdog thread");
    else { g_has_wd = 1; logger_write(LOG_INFO, "Watchdog thread created"); }

    if (pthread_create(&g_web_tid, NULL, web_server_thread, NULL) != 0)
        logger_write(LOG_WARN, "Failed to start web server thread");
    else
        logger_write(LOG_INFO, "Web server thread created");

    /* 初始化 AI（双模：NPU/CPU/Auto） */
    if (g_cfg.ai_enable) {
        if (ai_predictor_init(&g_cfg) == 0) {
            if (pthread_create(&g_ai_tid, NULL, ai_thread_func, NULL) != 0)
                logger_write(LOG_WARN, "Failed to start AI thread");
            else { g_has_ai = 1; logger_write(LOG_INFO, "AI thread created"); }
        } else {
            logger_write(LOG_ERROR, "AI predictor init failed");
        }
    }

    /* 初始化融合引擎 */
    fusion_config_t fusion_cfg = {
        .rule_weight = 0.2,
        .zscore_weight = 0.3,
        .ai_weight = 0.5,
        .alarm_threshold = 0.5,
        .feature_dim = 84,
        .history_window = 10
    };
    fusion_engine_init(&fusion_cfg);
    /* 同步 config.ini 中的阈值到融合引擎 */
    {
        char threshold_json[256];
        snprintf(threshold_json, sizeof(threshold_json),
                 "{\"temp_high\":%.1f,\"humi_low\":%.1f,\"humi_high\":%.1f,\"lux_high\":%.0f}",
                 g_cfg.temp_high, g_cfg.humi_low, g_cfg.humi_high, g_cfg.lux_high);
        fusion_engine_update_config(threshold_json);
    }
    logger_write(LOG_INFO, "Fusion engine initialized (rule=0.2 zscore=0.3 ai=0.5)");

    if (pthread_create(&g_collector_tid, NULL, collector_thread, NULL) != 0) {
        logger_write(LOG_ERROR, "Failed to create collector thread");
        return 1;
    }

    /* 主循环：超时 pop，信号处理不再需要 ringbuf_push */
    while (g_running) {
        env_data_t data;
        if (ringbuf_pop_timeout(&g_rb, &data, 1000) != 0) continue;

        mqtt_data_update(data.timestamp, data.temperature, data.humidity, data.lux, data.alarm_level);

        /* 融合推理 */
        fusion_result_t fusion_res;
        if (fusion_engine_infer(data.temperature, data.humidity, data.lux, &fusion_res) == 0) {
            if (fusion_res.final_alarm) {
                    logger_write(LOG_WARN, "Fusion alarm: score=%.3f method=%s confidence=%.0f%%",
                    fusion_res.fused_score, fusion_res.method, fusion_res.confidence * 100);
                    buzzer_beep(200);
            }
        }
        fprintf(stdout, "[%s] T:%.1f°C H:%.1f%% L:%.0flx Alarm:%d\n",
                ctime(&data.timestamp),
                data.temperature, data.humidity, data.lux, data.alarm_level);
        fflush(stdout);
        logger_write(LOG_INFO, "T:%.1f°C H:%.1f%% L:%.0flx Alarm:%d",
                     data.temperature, data.humidity, data.lux, data.alarm_level);
        alarm_trigger(data.alarm_level);
    }

    logger_write(LOG_INFO, "Shutting down...");
    g_running = 0;
    if (g_has_wd) { pthread_join(g_wd_tid, NULL); logger_write(LOG_INFO, "Watchdog stopped"); }
    pthread_join(g_collector_tid, NULL);
    if (g_has_ai) { pthread_join(g_ai_tid, NULL); ai_predictor_cleanup(); }
    fusion_engine_cleanup();
    pthread_join(g_web_tid, NULL);
    database_close();
    ringbuf_destroy(&g_rb);
    mqtt_cleanup();
    alarm_cleanup();
    buzzer_close();
    logger_write(LOG_INFO, "yuexing-edge stopped");
    logger_close();
    return 0;
}

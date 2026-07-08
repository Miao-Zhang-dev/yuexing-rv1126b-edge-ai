#include "config.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define MAX_LINE 128

static void trim(char *s) {
    char *p = s;
    while (*p == ' ' || *p == '\t') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    p = s + strlen(s) - 1;
    while (p >= s && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) *p-- = '\0';
}

static void safe_strcpy(char *dest, size_t dest_size, const char *src) {
    if (dest_size == 0) return;
    size_t i = 0;
    while (i < dest_size - 1 && src[i] != '\0') { dest[i] = src[i]; i++; }
    dest[i] = '\0';
}

int config_load(const char *filename, app_config_t *cfg) {
    FILE *fp = fopen(filename, "r");
    if (!fp) { perror("config_load"); return -1; }

    memset(cfg, 0, sizeof(*cfg));
    safe_strcpy(cfg->db_path, sizeof(cfg->db_path), "./env.db");
    cfg->temp_high = 35.0f;
    cfg->humi_low = 30.0f;
    cfg->humi_high = 70.0f;
    cfg->lux_high = 50000.0f;
    cfg->sample_interval_ms = 2000;
    safe_strcpy(cfg->mqtt_broker, sizeof(cfg->mqtt_broker), "192.168.1.100");
    cfg->mqtt_port = 1883;
    safe_strcpy(cfg->mqtt_topic, sizeof(cfg->mqtt_topic), "yuexing/env");
    safe_strcpy(cfg->rknn_model_path, sizeof(cfg->rknn_model_path), "./model/env_anomaly.rknn");
    safe_strcpy(cfg->cpu_weights_path, sizeof(cfg->cpu_weights_path), "./model/mlp_weights.bin");
    cfg->ai_enable = 0;
    cfg->ai_mode = AI_MODE_AUTO;

    char line[MAX_LINE];
    char section[32] = "";
    while (fgets(line, sizeof(line), fp)) {
        trim(line);
        if (line[0] == '#' || line[0] == '\0') continue;
        if (line[0] == '[') { sscanf(line, "[%31[^]]]", section); continue; }
        char key[32], val[64];
        if (sscanf(line, "%31[^=]=%63s", key, val) == 2) {
            trim(key); trim(val);
            if (strcmp(section, "temperature") == 0) {
                if (strcmp(key, "high") == 0) cfg->temp_high = atof(val);
            } else if (strcmp(section, "humidity") == 0) {
                if (strcmp(key, "low") == 0) cfg->humi_low = atof(val);
                else if (strcmp(key, "high") == 0) cfg->humi_high = atof(val);
            } else if (strcmp(section, "lux") == 0) {
                if (strcmp(key, "high") == 0) cfg->lux_high = atof(val);
            } else if (strcmp(section, "sample") == 0) {
                if (strcmp(key, "interval_ms") == 0) cfg->sample_interval_ms = atoi(val);
            } else if (strcmp(section, "mqtt") == 0) {
                if (strcmp(key, "broker") == 0)
                    safe_strcpy(cfg->mqtt_broker, sizeof(cfg->mqtt_broker), val);
                else if (strcmp(key, "port") == 0)
                    cfg->mqtt_port = atoi(val);
                else if (strcmp(key, "topic") == 0)
                    safe_strcpy(cfg->mqtt_topic, sizeof(cfg->mqtt_topic), val);
            } else if (strcmp(section, "ai") == 0) {
                if (strcmp(key, "enable") == 0)
                    cfg->ai_enable = atoi(val);
                else if (strcmp(key, "model") == 0)
                    safe_strcpy(cfg->rknn_model_path, sizeof(cfg->rknn_model_path), val);
                else if (strcmp(key, "cpu_weights") == 0)
                    safe_strcpy(cfg->cpu_weights_path, sizeof(cfg->cpu_weights_path), val);
                else if (strcmp(key, "mode") == 0) {
                    if (strcmp(val, "npu") == 0) cfg->ai_mode = AI_MODE_NPU;
                    else if (strcmp(val, "cpu") == 0) cfg->ai_mode = AI_MODE_CPU;
                    else cfg->ai_mode = AI_MODE_AUTO;
                }
            } else if (strcmp(section, "database") == 0) {
                if (strcmp(key, "path") == 0)
                    safe_strcpy(cfg->db_path, sizeof(cfg->db_path), val);
            }
        }
    }
    fclose(fp);
    return 0;
}

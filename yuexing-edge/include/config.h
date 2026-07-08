#ifndef CONFIG_H
#define CONFIG_H

/* AI 推理模式 */
typedef enum {
    AI_MODE_AUTO = 0,   /* 自动：优先 NPU，失败降级 CPU */
    AI_MODE_NPU  = 1,   /* 强制 NPU */
    AI_MODE_CPU  = 2    /* 强制 CPU */
} ai_mode_t;

typedef struct {
    float temp_high;
    float humi_low;
    float humi_high;
    float lux_high;
    int sample_interval_ms;
    char db_path[128];
    char mqtt_broker[64];
    int mqtt_port;
    char mqtt_topic[64];
    char rknn_model_path[128];
    char cpu_weights_path[128];
    int ai_enable;
    ai_mode_t ai_mode;
} app_config_t;

int config_load(const char *filename, app_config_t *cfg);

#endif

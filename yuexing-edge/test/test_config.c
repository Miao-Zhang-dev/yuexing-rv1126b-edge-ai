#include <stdio.h>
#include "config.h"

int main(void) {
    app_config_t cfg;
    if (config_load("config.ini", &cfg) == 0) {
        printf("Temp high: %.1f\n", cfg.temp_high);
        printf("Humi low: %.1f, high: %.1f\n", cfg.humi_low, cfg.humi_high);
        printf("Lux high: %.1f\n", cfg.lux_high);
        printf("Sample interval: %d ms\n", cfg.sample_interval_ms);
        printf("MQTT: %s:%d -> %s\n", cfg.mqtt_broker, cfg.mqtt_port, cfg.mqtt_topic);
        printf("AI: %d, model: %s\n", cfg.ai_enable, cfg.rknn_model_path);
    }
    return 0;
}
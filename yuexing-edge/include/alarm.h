#ifndef ALARM_H
#define ALARM_H

#include <stdint.h>

// 告警等级定义
typedef enum {
    ALARM_NONE = 0,
    ALARM_WARN,
    ALARM_CRITICAL,
    ALARM_SEVERE
} alarm_level_t;

// 告警配置（与 config 联动）
typedef struct {
    float temp_high;
    float humi_low;
    float humi_high;
    float lux_high;
    unsigned int cooldown_sec;   // 同级别告警冷却时间（秒）
} alarm_config_t;

// 初始化（设置阈值和冷却时间）
void alarm_init(const alarm_config_t *cfg);

// 根据传感器数据评估告警等级
alarm_level_t alarm_evaluate(float temp, float humi, float lux);

// 根据等级触发蜂鸣器（非阻塞，会管理冷却）
void alarm_trigger(alarm_level_t level);

// 释放资源
void alarm_cleanup(void);

// 动态更新告警配置（用于远程配置下发）
int alarm_update_config(const alarm_config_t *new_cfg);

const alarm_config_t *alarm_get_config(void);

#endif
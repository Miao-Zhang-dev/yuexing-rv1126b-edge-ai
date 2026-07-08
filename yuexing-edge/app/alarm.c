#include "alarm.h"
#include "buzzer.h"
#include "logger.h"
#include <time.h>
#include <string.h>
#include <unistd.h>

static alarm_config_t alarm_cfg;
static alarm_level_t last_level = ALARM_NONE;
static time_t last_trigger_time = 0;

void alarm_init(const alarm_config_t *cfg) {
    memcpy(&alarm_cfg, cfg, sizeof(alarm_config_t));
    logger_write(LOG_INFO, "Alarm init: temp>%.1f, humi<%.1f or >%.1f, lux>%.0f, cooldown=%us",
                 cfg->temp_high, cfg->humi_low, cfg->humi_high,
                 cfg->lux_high, cfg->cooldown_sec);
}

int alarm_update_config(const alarm_config_t *new_cfg) {
    if (!new_cfg) return -1;
    memcpy(&alarm_cfg, new_cfg, sizeof(alarm_config_t));
    logger_write(LOG_INFO, "Alarm config updated remotely: temp>%.1f, humi<%.1f or >%.1f, lux>%.0f",
                 alarm_cfg.temp_high, alarm_cfg.humi_low, alarm_cfg.humi_high, alarm_cfg.lux_high);
    return 0;
}

static alarm_level_t evaluate_level(float temp, float humi, float lux) {
    int temp_exceed = (temp > alarm_cfg.temp_high);
    int humi_exceed = (humi < alarm_cfg.humi_low || humi > alarm_cfg.humi_high);
    int lux_exceed = (lux > alarm_cfg.lux_high);
    int exceed_count = temp_exceed + humi_exceed + lux_exceed;

    if (exceed_count >= 3) return ALARM_SEVERE;
    if (exceed_count >= 2) return ALARM_CRITICAL;
    if (exceed_count >= 1) return ALARM_WARN;
    return ALARM_NONE;
}

alarm_level_t alarm_evaluate(float temp, float humi, float lux) {
    return evaluate_level(temp, humi, lux);
}

void alarm_trigger(alarm_level_t level) {
    if (level == ALARM_NONE) {
        // 若从有告警状态恢复到正常，可选择性停一下蜂鸣器（安全起见）
        if (last_level != ALARM_NONE) {
            buzzer_off();
        }
        last_level = level;
        return;
    }

    time_t now = time(NULL);
    // 冷却检查：同级别且在冷却时间内则忽略
    if (level == last_level && difftime(now, last_trigger_time) < alarm_cfg.cooldown_sec) {
        return;
    }

    last_level = level;
    last_trigger_time = now;

    // 根据等级执行蜂鸣器模式
    switch (level) {
    case ALARM_WARN:
        logger_write(LOG_WARN, "Alarm WARN triggered");
        buzzer_beep(200);
        break;
    case ALARM_CRITICAL:
        logger_write(LOG_WARN, "Alarm CRITICAL triggered");
        for (int i = 0; i < 3; i++) {
            buzzer_beep(200);
            usleep(200000);
        }
        break;
    case ALARM_SEVERE:
        logger_write(LOG_ERROR, "Alarm SEVERE triggered");
        buzzer_beep(1000);
        break;
    default:
        break;
    }
}

void alarm_cleanup(void) {
    buzzer_off();
}

const alarm_config_t *alarm_get_config(void) {
    return &alarm_cfg;
}
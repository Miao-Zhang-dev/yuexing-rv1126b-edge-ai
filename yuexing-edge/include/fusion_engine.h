/**
 * @file fusion_engine.h
 * @brief 多模型融合推理引擎头文件
 */

#ifndef FUSION_ENGINE_H
#define FUSION_ENGINE_H

#include <stdint.h>

/* 融合结果 */
typedef struct {
    float rule_score;       /* 规则引擎评分 0~1 */
    float zscore_score;     /* Z-Score统计评分 0~1 */
    float ai_score;         /* AI模型评分 0~1 */
    float fused_score;      /* 融合评分 0~1 */
    int   final_alarm;      /* 最终告警 0/1 */
    char  method[16];       /* 触发方法: "RULE"/"ZSCORE"/"AI"/"FUSED" */
    float confidence;       /* 置信度 */
} fusion_result_t;

/* 融合引擎配置 */
typedef struct {
    float rule_weight;      /* 规则引擎权重 */
    float zscore_weight;    /* Z-Score权重 */
    float ai_weight;         /* AI权重 */
    float alarm_threshold;   /* 融合告警阈值 */
    int   feature_dim;       /* 特征维度 (84) */
    int   history_window;    /* 历史窗口大小 (10) */
} fusion_config_t;

/* 初始化融合引擎 */
int fusion_engine_init(const fusion_config_t *cfg);

/* 输入原始传感器数据，执行融合推理 */
int fusion_engine_infer(float temp, float humi, float lux, fusion_result_t *result);

/* 获取内部状态用于Web API /api/fusion */
void fusion_engine_get_status(char *buf, int buf_size);

/* 获取异常事件历史用于Web API /api/history */
void fusion_engine_get_history(char *buf, int buf_size);

/* 获取模型评估统计用于Web API /api/stats */
void fusion_engine_get_stats(char *buf, int buf_size);

/* 清理 */
void fusion_engine_cleanup(void);

/* 远程更新配置 */
int fusion_engine_update_config(const char *json);

#endif

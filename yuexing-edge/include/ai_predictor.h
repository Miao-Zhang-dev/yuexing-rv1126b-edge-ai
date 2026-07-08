#ifndef AI_PREDICTOR_H
#define AI_PREDICTOR_H

#include <stdint.h>
#include "config.h"

typedef struct {
    float risk_probability;
    int   ai_alarm;
    int   inference_count;
    float inference_time_ms;
    char  mode_str[8];    /* "NPU" or "CPU" */
} ai_result_t;

int ai_predictor_init(const app_config_t *cfg);
int ai_predictor_infer(float *features, int feature_len, ai_result_t *result);
void ai_predictor_get_result(ai_result_t *result);
int ai_predictor_is_ready(void);
void ai_predictor_cleanup(void);
void *ai_thread_func(void *arg);

#endif

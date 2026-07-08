#ifndef RINGBUF_H
#define RINGBUF_H

#include <pthread.h>
#include <time.h>

#define RINGBUF_SIZE 10

typedef struct {
    time_t timestamp;
    float temperature;
    float humidity;
    float lux;
    int   alarm_level;
} env_data_t;

typedef struct
{
    env_data_t buffer[RINGBUF_SIZE];
    int head;
    int tail;
    int count;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
} ringbuf_t;

void ringbuf_init(ringbuf_t *rb);
void ringbuf_push(ringbuf_t *rb, const env_data_t *data);
void ringbuf_pop(ringbuf_t *rb, env_data_t *data);
/* 超时版本：timeout_ms 毫秒超时，超时返回 -1 */
int  ringbuf_pop_timeout(ringbuf_t *rb, env_data_t *data, int timeout_ms);
void ringbuf_destroy(ringbuf_t *rb);

#endif

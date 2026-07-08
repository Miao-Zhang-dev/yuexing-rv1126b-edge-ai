#include "ringbuf.h"
#include <string.h>
#include <errno.h>

void ringbuf_init(ringbuf_t *rb) {
    memset(rb, 0, sizeof(*rb));
    pthread_mutex_init(&rb->mutex, NULL);
    pthread_cond_init(&rb->cond, NULL);
}

/* 非阻塞 push：满时覆盖最旧数据，避免阻塞采集线程 */
void ringbuf_push(ringbuf_t *rb, const env_data_t *data) {
    pthread_mutex_lock(&rb->mutex);
    if (rb->count == RINGBUF_SIZE) {
        /* 缓冲区满，丢弃最旧数据 */
        rb->tail = (rb->tail + 1) % RINGBUF_SIZE;
        rb->count--;
    }
    rb->buffer[rb->head] = *data;
    rb->head = (rb->head + 1) % RINGBUF_SIZE;
    rb->count++;
    pthread_cond_signal(&rb->cond);
    pthread_mutex_unlock(&rb->mutex);
}

void ringbuf_pop(ringbuf_t *rb, env_data_t *data) {
    pthread_mutex_lock(&rb->mutex);
    while (rb->count == 0) {
        pthread_cond_wait(&rb->cond, &rb->mutex);
    }
    *data = rb->buffer[rb->tail];
    rb->tail = (rb->tail + 1) % RINGBUF_SIZE;
    rb->count--;
    pthread_cond_signal(&rb->cond);
    pthread_mutex_unlock(&rb->mutex);
}

/* 超时 pop：timeout_ms 毫秒内无数据返回 -1，有数据返回 0 */
int ringbuf_pop_timeout(ringbuf_t *rb, env_data_t *data, int timeout_ms) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec  += timeout_ms / 1000;
    ts.tv_nsec += (timeout_ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec  += 1;
        ts.tv_nsec -= 1000000000L;
    }

    pthread_mutex_lock(&rb->mutex);
    while (rb->count == 0) {
        int rc = pthread_cond_timedwait(&rb->cond, &rb->mutex, &ts);
        if (rc == ETIMEDOUT) {
            pthread_mutex_unlock(&rb->mutex);
            return -1;  /* 超时，无数据 */
        }
    }
    *data = rb->buffer[rb->tail];
    rb->tail = (rb->tail + 1) % RINGBUF_SIZE;
    rb->count--;
    pthread_cond_signal(&rb->cond);
    pthread_mutex_unlock(&rb->mutex);
    return 0;
}

void ringbuf_destroy(ringbuf_t *rb) {
    pthread_mutex_destroy(&rb->mutex);
    pthread_cond_destroy(&rb->cond);
}

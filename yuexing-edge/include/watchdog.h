#ifndef WATCHDOG_H
#define WATCHDOG_H

typedef enum {
    WD_THREAD_COLLECTOR,
    WD_THREAD_MQTT,
    WD_THREAD_AI,
    WD_THREAD_COUNT
} wd_thread_id_t;

// 各线程调用，刷新心跳
void watchdog_kick(wd_thread_id_t id);

// 看门狗线程函数
void *watchdog_thread_func(void *arg);

#endif
#include "watchdog.h"
#include "logger.h"
#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>

#define WATCHDOG_TIMEOUT_SEC 15

static pthread_mutex_t wd_mutex = PTHREAD_MUTEX_INITIALIZER;
static time_t last_kick[WD_THREAD_COUNT] = {0};

void watchdog_kick(wd_thread_id_t id) {
    pthread_mutex_lock(&wd_mutex);
    last_kick[id] = time(NULL);
    pthread_mutex_unlock(&wd_mutex);
}

void *watchdog_thread_func(void *arg) {
    (void)arg;
    logger_write(LOG_INFO, "Watchdog thread started (timeout=%ds)", WATCHDOG_TIMEOUT_SEC);
    while (g_running) {  /* 修复：检查 g_running，允许正常退出 */
        sleep(5);
        pthread_mutex_lock(&wd_mutex);
        time_t now = time(NULL);
        for (int i = 0; i < WD_THREAD_COUNT; i++) {
            if (last_kick[i] == 0) continue;
            if (difftime(now, last_kick[i]) > WATCHDOG_TIMEOUT_SEC) {
                logger_write(LOG_ERROR, "Watchdog: thread %d hung (last kick %lds ago) – rebooting!",
                             i, (long)difftime(now, last_kick[i]));
                exit(EXIT_FAILURE);
            }
        }
        pthread_mutex_unlock(&wd_mutex);
    }
    logger_write(LOG_INFO, "Watchdog thread exiting");
    return NULL;
}

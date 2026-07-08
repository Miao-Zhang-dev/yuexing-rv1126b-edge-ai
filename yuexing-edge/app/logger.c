#include "logger.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <time.h>
#include <string.h>

static FILE *log_fp = NULL;

int logger_init(const char *log_dir) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    char path[256];
    snprintf(path, sizeof(path), "%s/yuexing_%04d%02d%02d.log",
             log_dir, t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
    log_fp = fopen(path, "a");
    if (!log_fp) {
        perror("logger_init");
        return -1;
    }
    return 0;
}

void logger_write(log_level_t level, const char *fmt, ...) {
    if (!log_fp) return;

    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    char time_str[32];
    strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", t);

    const char *level_str[] = {"INFO", "WARN", "ERROR"};
    fprintf(log_fp, "[%s] [%s] ", time_str, level_str[level]);

    va_list args;
    va_start(args, fmt);
    vfprintf(log_fp, fmt, args);
    va_end(args);

    fprintf(log_fp, "\n");
    fflush(log_fp);
}

void logger_close(void) {
    if (log_fp) {
        fclose(log_fp);
        log_fp = NULL;
    }
}
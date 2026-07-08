#ifndef LOGGER_H
#define LOGGER_H

typedef enum { LOG_INFO, LOG_WARN, LOG_ERROR } log_level_t;

int logger_init(const char *log_dir);
void logger_write(log_level_t level, const char *fmt, ...);
void logger_close(void);

#endif

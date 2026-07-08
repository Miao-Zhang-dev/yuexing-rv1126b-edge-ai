#ifndef DATABASE_H
#define DATABASE_H

#include <time.h>

int database_init(const char *db_path);
int database_insert(time_t timestamp, float temp, float humi, float lux, int alarm_level);
void database_close(void);

// MQTT 断网缓存
int database_cache_mqtt(const char *topic, const char *payload, int qos);
int database_get_cached_mqtt(char ***topics, char ***payloads, int **qos_arr, int **ids, int *count);
int database_delete_cached_mqtt(int id);

#endif
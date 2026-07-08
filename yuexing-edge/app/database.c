#include "database.h"
#include "logger.h"
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

static sqlite3 *db = NULL;
static pthread_mutex_t db_mutex = PTHREAD_MUTEX_INITIALIZER;

int database_init(const char *db_path) {
    pthread_mutex_lock(&db_mutex);

    int rc = sqlite3_open(db_path, &db);
    if (rc != SQLITE_OK) {
        logger_write(LOG_ERROR, "Cannot open database: %s", sqlite3_errmsg(db));
        sqlite3_close(db);
        db = NULL;
        pthread_mutex_unlock(&db_mutex);
        return -1;
    }

    /* 修复：启用 WAL 模式，提升并发写入性能，减少 fsync 阻塞 */
    sqlite3_exec(db, "PRAGMA journal_mode=WAL;", NULL, NULL, NULL);
    sqlite3_exec(db, "PRAGMA synchronous=NORMAL;", NULL, NULL, NULL);

    // 环境数据表
    const char *sql_env = "CREATE TABLE IF NOT EXISTS env_data ("
                          "timestamp INTEGER PRIMARY KEY,"
                          "temperature REAL,"
                          "humidity REAL,"
                          "lux REAL,"
                          "alarm_level INTEGER"
                          ");";
    char *err_msg = NULL;
    rc = sqlite3_exec(db, sql_env, NULL, NULL, &err_msg);
    if (rc != SQLITE_OK) {
        logger_write(LOG_ERROR, "SQL error (env_data): %s", err_msg);
        sqlite3_free(err_msg);
        sqlite3_close(db);
        db = NULL;
        pthread_mutex_unlock(&db_mutex);
        return -1;
    }

    // MQTT 离线缓存表
    const char *sql_cache = "CREATE TABLE IF NOT EXISTS mqtt_cache ("
                            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
                            "topic TEXT,"
                            "payload TEXT,"
                            "qos INTEGER,"
                            "created_at INTEGER"
                            ");";
    rc = sqlite3_exec(db, sql_cache, NULL, NULL, &err_msg);
    if (rc != SQLITE_OK) {
        logger_write(LOG_ERROR, "SQL error (mqtt_cache): %s", err_msg);
        sqlite3_free(err_msg);
        sqlite3_close(db);
        db = NULL;
        pthread_mutex_unlock(&db_mutex);
        return -1;
    }

    logger_write(LOG_INFO, "Database initialized: %s", db_path);
    pthread_mutex_unlock(&db_mutex);
    return 0;
}

int database_insert(time_t timestamp, float temp, float humi, float lux, int alarm_level) {
    if (!db) return -1;
    pthread_mutex_lock(&db_mutex);

    const char *sql = "INSERT INTO env_data (timestamp, temperature, humidity, lux, alarm_level) "
                      "VALUES (?, ?, ?, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        logger_write(LOG_ERROR, "SQL prepare failed: %s", sqlite3_errmsg(db));
        pthread_mutex_unlock(&db_mutex);
        return -1;
    }

    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)timestamp);
    sqlite3_bind_double(stmt, 2, temp);
    sqlite3_bind_double(stmt, 3, humi);
    sqlite3_bind_double(stmt, 4, lux);
    sqlite3_bind_int(stmt, 5, alarm_level);

    rc = sqlite3_step(stmt);
    if (rc != SQLITE_DONE) {
        logger_write(LOG_ERROR, "SQL insert failed: %s", sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&db_mutex);
    return (rc == SQLITE_DONE) ? 0 : -1;
}

// ---------- 离线缓存 ----------
int database_cache_mqtt(const char *topic, const char *payload, int qos) {
    if (!db) return -1;
    pthread_mutex_lock(&db_mutex);

    const char *sql = "INSERT INTO mqtt_cache (topic, payload, qos, created_at) VALUES (?, ?, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        logger_write(LOG_ERROR, "cache_mqtt prepare: %s", sqlite3_errmsg(db));
        pthread_mutex_unlock(&db_mutex);
        return -1;
    }

    sqlite3_bind_text(stmt, 1, topic, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, payload, -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, 3, qos);
    sqlite3_bind_int64(stmt, 4, (sqlite3_int64)time(NULL));

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&db_mutex);
    return (rc == SQLITE_DONE) ? 0 : -1;
}

int database_get_cached_mqtt(char ***topics, char ***payloads, int **qos_arr, int **ids, int *count) {
    if (!db) return -1;
    pthread_mutex_lock(&db_mutex);

    const char *sql = "SELECT topic, payload, qos, id FROM mqtt_cache ORDER BY id ASC LIMIT 100;";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        logger_write(LOG_ERROR, "get_cached prepare: %s", sqlite3_errmsg(db));
        pthread_mutex_unlock(&db_mutex);
        return -1;
    }

    int cap = 100;
    *topics = malloc(cap * sizeof(char *));
    *payloads = malloc(cap * sizeof(char *));
    *qos_arr = malloc(cap * sizeof(int));
    *ids = malloc(cap * sizeof(int));
    *count = 0;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        (*topics)[*count] = strdup((const char *)sqlite3_column_text(stmt, 0));
        (*payloads)[*count] = strdup((const char *)sqlite3_column_text(stmt, 1));
        (*qos_arr)[*count] = sqlite3_column_int(stmt, 2);
        (*ids)[*count] = sqlite3_column_int(stmt, 3);
        (*count)++;
    }

    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&db_mutex);
    return 0;
}

int database_delete_cached_mqtt(int id) {
    if (!db) return -1;
    pthread_mutex_lock(&db_mutex);

    const char *sql = "DELETE FROM mqtt_cache WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        logger_write(LOG_ERROR, "delete_cached prepare: %s", sqlite3_errmsg(db));
        pthread_mutex_unlock(&db_mutex);
        return -1;
    }

    sqlite3_bind_int(stmt, 1, id);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&db_mutex);
    return (rc == SQLITE_DONE) ? 0 : -1;
}

void database_close(void) {
    pthread_mutex_lock(&db_mutex);
    if (db) {
        sqlite3_close(db);
        db = NULL;
        logger_write(LOG_INFO, "Database closed");
    }
    pthread_mutex_unlock(&db_mutex);
}

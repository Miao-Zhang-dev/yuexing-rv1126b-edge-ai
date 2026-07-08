#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <sqlite3.h>

void print_usage(const char *prog) {
    fprintf(stderr, "Usage: %s <db_path> [start_time] [end_time]\n", prog);
    fprintf(stderr, "  start_time, end_time: Unix timestamps (optional)\n");
    fprintf(stderr, "  If omitted, shows last 10 records.\n");
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    const char *db_path = argv[1];
    sqlite3 *db;
    int rc = sqlite3_open(db_path, &db);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "Cannot open database: %s\n", sqlite3_errmsg(db));
        return 1;
    }

    char sql[256];
    if (argc >= 4) {
        // 时间范围查询
        time_t start = atol(argv[2]);
        time_t end = atol(argv[3]);
        snprintf(sql, sizeof(sql),
                 "SELECT timestamp, temperature, humidity, lux, alarm_level "
                 "FROM env_data WHERE timestamp BETWEEN %ld AND %ld "
                 "ORDER BY timestamp ASC;", start, end);
    } else {
        // 默认查询最后10条
        snprintf(sql, sizeof(sql),
                 "SELECT timestamp, temperature, humidity, lux, alarm_level "
                 "FROM env_data ORDER BY timestamp DESC LIMIT 10;");
    }

    sqlite3_stmt *stmt;
    rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "SQL error: %s\n", sqlite3_errmsg(db));
        sqlite3_close(db);
        return 1;
    }

    printf("%-20s %8s %8s %8s %6s\n", "Timestamp", "Temp(C)", "Humi(%)", "Lux(lx)", "Alarm");
    printf("--------------------------------------------------------------\n");
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        time_t ts = sqlite3_column_int64(stmt, 0);
        double temp = sqlite3_column_double(stmt, 1);
        double humi = sqlite3_column_double(stmt, 2);
        double lux = sqlite3_column_double(stmt, 3);
        int alarm = sqlite3_column_int(stmt, 4);

        char time_str[32];
        strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", localtime(&ts));
        printf("%-20s %8.1f %8.1f %8.0f %6d\n", time_str, temp, humi, lux, alarm);
    }

    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return 0;
}
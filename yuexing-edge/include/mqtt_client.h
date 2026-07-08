#ifndef MQTT_CLIENT_H
#define MQTT_CLIENT_H

#include <stdint.h>
#include <time.h>

/* 最新数据包（由主线程更新，MQTT 线程读取） */
typedef struct {
    time_t timestamp;
    float temperature;
    float humidity;
    float lux;
    int alarm_level;
    int updated;            // 标记是否有新数据
} mqtt_latest_data_t;

/* 初始化全局最新数据区 */
void mqtt_data_init(void);

/* 更新最新数据（由主线程调用） */
void mqtt_data_update(time_t ts, float temp, float humi, float lux, int alarm);

/* 只读最新数据，不改变 updated 标志。Web、AI、融合引擎应使用该接口。 */
int mqtt_data_peek(mqtt_latest_data_t *data);

/* 兼容旧接口：当前实现等同于 mqtt_data_peek，不再消费 updated 标志。 */
int mqtt_data_get(mqtt_latest_data_t *data);

/* MQTT 线程启动（会阻塞运行，直到 g_running=0） */
void *mqtt_thread_func(void *arg);

/* MQTT 配置 */
typedef struct {
    char broker[64];
    int port;
    char topic[64];
    int qos;
} mqtt_config_t;

/* 初始化 MQTT 并创建线程 */
int mqtt_start(const mqtt_config_t *cfg);

/* 清理资源 */
void mqtt_cleanup(void);

#endif
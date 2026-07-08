#include <stdio.h>
#include <unistd.h>
#include "i2c_wrapper.h"
#include "sht30.h"

static int sht30_fd = -1;
static const uint8_t SHT30_ADDR = 0x44;
static const uint8_t MEASURE_CMD[] = {0x2C, 0x06};

int sht30_init(const char *i2c_dev) 
{
    sht30_fd = i2c_open(i2c_dev, SHT30_ADDR);
    if (sht30_fd < 0) 
    {
        fprintf(stderr, "SHT30 init failed\n");
        return -1;
    }
    printf("SHT30 initialized successfully\n");
    return 0;
}

int sht30_read(float *temp, float *humidity) 
{
    if (sht30_fd < 0) return -1;

    // 发送测量命令
    if (write(sht30_fd, MEASURE_CMD, 2) != 2) 
    {
        perror("SHT30 write command failed");
        return -1;
    }

    // 等待测量完成（≥20ms，取50ms更可靠）
    usleep(50000);

    uint8_t buf[6];
    if (read(sht30_fd, buf, 6) != 6) 
    {
        perror("SHT30 read data failed");
        return -1;
    }

    // 解析温湿度（跳过CRC校验，简化版本）
    uint16_t raw_temp = (buf[0] << 8) | buf[1];
    uint16_t raw_humi = (buf[3] << 8) | buf[4];

    *temp = -45.0f + 175.0f * (float)raw_temp / 65535.0f;
    *humidity = 100.0f * (float)raw_humi / 65535.0f;

    return 0;
}

void sht30_close(void) 
{
    if (sht30_fd >= 0) 
    {
        i2c_close(sht30_fd);
        sht30_fd = -1;
    }
}
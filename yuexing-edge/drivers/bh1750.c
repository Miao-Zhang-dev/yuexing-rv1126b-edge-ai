#include <stdio.h>
#include <unistd.h>
#include "i2c_wrapper.h"
#include "bh1750.h"

static int bh1750_fd = -1;
static const uint8_t BH1750_ADDR = 0x23;
static const uint8_t BH1750_CMD_POWER_ON = 0x01;
static const uint8_t BH1750_CMD_CONT_HRES = 0x10;

int bh1750_init(const char *i2c_dev) 
{
    bh1750_fd = i2c_open(i2c_dev, BH1750_ADDR);
    if (bh1750_fd < 0) 
    {
        fprintf(stderr, "BH1750 init failed\n");
        return -1;
    }

    // 上电命令
    if (write(bh1750_fd, &BH1750_CMD_POWER_ON, 1) != 1) 
    {
        perror("BH1750 power on failed");
        i2c_close(bh1750_fd);
        bh1750_fd = -1;
        return -1;
    }
    usleep(10000);  // 等待10ms

    // 设置连续高分辨率模式
    if (write(bh1750_fd, &BH1750_CMD_CONT_HRES, 1) != 1) 
    {
        perror("BH1750 set mode failed");
        i2c_close(bh1750_fd);
        bh1750_fd = -1;
        return -1;
    }

    // 等待首次测量完成（手册要求180ms）
    usleep(200000);
    printf("BH1750 initialized successfully\n");
    return 0;
}

int bh1750_read(float *lux) 
{
    if (bh1750_fd < 0) return -1;

    uint8_t buf[2];
    if (read(bh1750_fd, buf, 2) != 2) 
    {
        perror("BH1750 read data failed");
        return -1;
    }

    uint16_t raw = (buf[0] << 8) | buf[1];
    *lux = (float)raw / 1.2f;

    return 0;
}

void bh1750_close(void) 
{
    if (bh1750_fd >= 0) 
    {
        i2c_close(bh1750_fd);
        bh1750_fd = -1;
    }
}
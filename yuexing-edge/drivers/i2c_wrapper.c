#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/i2c-dev.h>
#include "i2c_wrapper.h"

int i2c_open(const char *device, uint8_t addr)
{
    int fd = open(device, O_RDWR);
    if (fd < 0) 
    {
        perror("Failed to open i2c device");
        return -1;
    }
    if (ioctl(fd, I2C_SLAVE, addr) < 0) 
    {
        perror("Failed to set i2c slave address");
        close(fd);
        return -1;
    }
    return fd;
}

int i2c_write_byte(int fd, uint8_t val) 
{
    if (write(fd, &val, 1) != 1) 
    {
        perror("Failed to write to i2c device");
        return -1;
    }
    return 0;
}

int i2c_read_bytes(int fd, uint8_t *buf, uint8_t len) 
{
    if (read(fd, buf, len) != len) 
    {
        perror("Failed to read from i2c device");
        return -1;
    }
    return 0;
}

int i2c_close(int fd) 
{
    return close(fd);
}
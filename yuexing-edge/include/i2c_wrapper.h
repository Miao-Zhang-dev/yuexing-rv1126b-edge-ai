#ifndef I2C_WRAPPER_H
#define I2C_WRAPPER_H

#include <stdint.h>

int i2c_open(const char *device, uint8_t addr);
int i2c_write_byte(int fd, uint8_t val);
int i2c_read_bytes(int fd, uint8_t *buf, uint8_t len);
int i2c_close(int fd);

#endif
#ifndef SHT30_H
#define SHT30_H

int sht30_init(const char *i2c_dev);
int sht30_read(float *temp, float *humidity);
void sht30_close(void);

#endif
#ifndef BH1750_H
#define BH1750_H

int bh1750_init(const char *i2c_dev);
int bh1750_read(float *lux);
void bh1750_close(void);

#endif
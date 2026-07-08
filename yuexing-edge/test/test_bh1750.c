#include <stdio.h>
#include <unistd.h>
#include "bh1750.h"

int main(void) 
{
    if (bh1750_init("/dev/i2c-4") < 0) 
    {
        return 1;
    }

    float lux;
    for (int i = 0; i < 10; i++) 
    {
        if (bh1750_read(&lux) == 0) 
        {
            printf("[%d] BH1750 -> Light: %.1f lx\n", i + 1, lux);
        } 
        else 
        {
            printf("[%d] BH1750 read error\n", i + 1);
        }
        sleep(2);
    }

    bh1750_close();
    return 0;
}
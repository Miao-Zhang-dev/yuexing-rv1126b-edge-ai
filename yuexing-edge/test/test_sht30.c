#include <stdio.h>
#include <unistd.h>
#include "sht30.h"

int main(void) 
{
    if (sht30_init("/dev/i2c-4") < 0) 
    {
        return 1;
    }

    float temp, hum;
    for (int i = 0; i < 10; i++) 
    {
        if (sht30_read(&temp, &hum) == 0) 
        {
            printf("[%d] SHT30 -> Temp: %.2f C, Humidity: %.2f %%\n", i + 1, temp, hum);
        } 
        else 
        {
            printf("[%d] SHT30 read error\n", i + 1);
        }
        sleep(2);
    }

    sht30_close();
    return 0;
}
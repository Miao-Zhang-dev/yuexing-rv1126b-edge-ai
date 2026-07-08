#include "buzzer.h"
#include <stdio.h>
#include <unistd.h>

int main(void) 
{
    const char *chip = "/dev/gpiochip4";
    unsigned int line_num = 0;

    if (buzzer_init(chip, line_num) < 0) 
    {
        fprintf(stderr, "Buzzer init failed\n");
        return 1;
    }

    printf("Beep test: 500ms\n");
    buzzer_beep(500);
    sleep(1);

    printf("Beep test: 200ms x 3\n");
    for (int i = 0; i < 3; i++) 
    {
        buzzer_beep(200);
        usleep(200000);
    }

    buzzer_close();
    return 0;
}
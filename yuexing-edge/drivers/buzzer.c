#include "buzzer.h"
#include <gpiod.h>
#include <stdio.h>
#include <unistd.h>

static struct gpiod_chip *chip = NULL;
static struct gpiod_line *line = NULL;

int buzzer_init(const char *chip_path, unsigned int line_num) 
{
    chip = gpiod_chip_open(chip_path);
    if (!chip) 
    {
        perror("gpiod_chip_open");
        return -1;
    }

    line = gpiod_chip_get_line(chip, line_num);
    if (!line) 
    {
        perror("gpiod_chip_get_line");
        gpiod_chip_close(chip);
        chip = NULL;
        return -1;
    }

    if (gpiod_line_request_output(line, "buzzer", 1) < 0) 
    {
        perror("gpiod_line_request_output");
        gpiod_chip_close(chip);
        chip = NULL;
        line = NULL;
        return -1;
    }

    printf("Buzzer initialized on %s line %u\n", chip_path, line_num);
    return 0;
}

int buzzer_on(void) 
{
    if (!line) return -1;
    return gpiod_line_set_value(line, 0);
}

int buzzer_off(void) 
{
    if (!line) return -1;
    return gpiod_line_set_value(line, 1);
}

int buzzer_beep(unsigned int ms) 
{
    if (buzzer_on() < 0) return -1;
    usleep(ms * 1000);
    return buzzer_off();
}

void buzzer_close(void) 
{
    if (line) 
    {
        gpiod_line_release(line);
        line = NULL;
    }
    if (chip) 
    {
        gpiod_chip_close(chip);
        chip = NULL;
    }
}

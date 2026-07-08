#ifndef BUZZER_H
#define BUZZER_H

#include <stdint.h>

int buzzer_init(const char *chip_path, unsigned int line);
int buzzer_on(void);
int buzzer_off(void);
int buzzer_beep(unsigned int ms);
void buzzer_close(void);

#endif
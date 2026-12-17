#ifndef ATTITUDE_TRAINER_OLED_DISPLAY_H
#define ATTITUDE_TRAINER_OLED_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

bool oled_display_init(void);
bool oled_display_write_line(uint8_t row, const char *text);

#endif

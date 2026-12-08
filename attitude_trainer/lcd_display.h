#ifndef ATTITUDE_TRAINER_LCD_DISPLAY_H
#define ATTITUDE_TRAINER_LCD_DISPLAY_H

#include <stdint.h>

void lcd_display_init(void);
void lcd_display_write_line(uint8_t row, const char *text);

#endif

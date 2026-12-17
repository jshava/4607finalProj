/*
 * Character-LCD implementation using the controller's four-bit data mode.
 * The display is intentionally kept behind the same small interface as OLED.
 */
#include "lcd_display.h"

#include <stddef.h>
#include <stdint.h>

#include "board_pins.h"
#include "pico/stdlib.h"

static void lcd_write_nibble(uint8_t nibble) {
    gpio_put(LCD_D4_GPIO, (nibble >> 0) & 1u);
    gpio_put(LCD_D5_GPIO, (nibble >> 1) & 1u);
    gpio_put(LCD_D6_GPIO, (nibble >> 2) & 1u);
    gpio_put(LCD_D7_GPIO, (nibble >> 3) & 1u);

    gpio_put(LCD_ENABLE_GPIO, true);
    sleep_us(1);
    gpio_put(LCD_ENABLE_GPIO, false);
    sleep_us(50);
}

static void lcd_send(uint8_t value, bool data) {
    gpio_put(LCD_RS_GPIO, data);
    /* High nibble first, then low nibble, as required by four-bit mode. */
    lcd_write_nibble(value >> 4);
    lcd_write_nibble(value & 0x0f);
}

static void lcd_command(uint8_t command) {
    lcd_send(command, false);
    if (command == 0x01 || command == 0x02) {
        sleep_ms(2);
    }
}

void lcd_display_write_line(uint8_t row, const char *text) {
    lcd_command(row == 0 ? 0x80 : 0xc0);
    for (size_t column = 0; column < 16; ++column) {
        char character = text[column];
        lcd_send((uint8_t)(character == '\0' ? ' ' : character), true);
        if (character == '\0') {
            for (++column; column < 16; ++column) {
                lcd_send(' ', true);
            }
            break;
        }
    }
}

void lcd_display_init(void) {
    const uint lcd_pins[] = {
        LCD_RS_GPIO, LCD_ENABLE_GPIO, LCD_D4_GPIO, LCD_D5_GPIO,
        LCD_D6_GPIO, LCD_D7_GPIO
    };
    for (size_t i = 0; i < sizeof(lcd_pins) / sizeof(lcd_pins[0]); ++i) {
        gpio_init(lcd_pins[i]);
        gpio_set_dir(lcd_pins[i], GPIO_OUT);
        gpio_put(lcd_pins[i], false);
    }

    sleep_ms(50);

    gpio_put(LCD_RS_GPIO, false);
    lcd_write_nibble(0x03);
    sleep_ms(5);
    lcd_write_nibble(0x03);
    sleep_us(150);
    lcd_write_nibble(0x03);
    sleep_us(150);
    lcd_write_nibble(0x02);

    lcd_command(0x28);
    lcd_command(0x08);
    lcd_command(0x01);
    lcd_command(0x06);
    lcd_command(0x0c);
}

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "board_pins.h"
#include "button_debounce.h"
#include "lcd_display.h"
#include "pico/stdlib.h"

static void show_led_state(uint8_t row, uint button_gpio, uint led_gpio,
                           bool led_on) {
    char line[17];
    snprintf(line, sizeof(line), "GP%u->LED%u:%s",
             button_gpio, led_gpio, led_on ? "ON" : "OFF");
    lcd_display_write_line(row, line);
}

int main(void) {
    stdio_init_all();

    uint32_t now_ms = to_ms_since_boot(get_absolute_time());
    DebouncedButton button_3;
    DebouncedButton button_14;
    button_debounce_init(&button_3, CALIBRATE_BUTTON_GPIO, now_ms);
    button_debounce_init(&button_14, RECORD_BUTTON_GPIO, now_ms);

    gpio_init(STATUS_LED_GPIO);
    gpio_set_dir(STATUS_LED_GPIO, GPIO_OUT);
    gpio_put(STATUS_LED_GPIO, false);

    gpio_init(RESET_LED_GPIO);
    gpio_set_dir(RESET_LED_GPIO, GPIO_OUT);
    gpio_put(RESET_LED_GPIO, false);

    lcd_display_init();
    show_led_state(0, CALIBRATE_BUTTON_GPIO, STATUS_LED_GPIO, false);
    show_led_state(1, RECORD_BUTTON_GPIO, RESET_LED_GPIO, false);
    printf("PERIPHERAL_TEST_READY\n");

    bool led_4_on = false;
    bool led_5_on = false;
    while (true) {
        now_ms = to_ms_since_boot(get_absolute_time());

        if (button_debounce_pressed(&button_3, now_ms)) {
            led_4_on = !led_4_on;
            gpio_put(STATUS_LED_GPIO, led_4_on);
            show_led_state(0, CALIBRATE_BUTTON_GPIO, STATUS_LED_GPIO, led_4_on);
            printf("BUTTON,GP3,LED4,%s\n", led_4_on ? "ON" : "OFF");
        }

        if (button_debounce_pressed(&button_14, now_ms)) {
            led_5_on = !led_5_on;
            gpio_put(RESET_LED_GPIO, led_5_on);
            show_led_state(1, RECORD_BUTTON_GPIO, RESET_LED_GPIO, led_5_on);
            printf("BUTTON,GP14,LED5,%s\n", led_5_on ? "ON" : "OFF");
        }

        sleep_ms(5);
    }
}

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "pico/stdlib.h"

#define BUTTON_GPIO 3
#define LED_GPIO 4
#define DEBOUNCE_MS 30
#define HEARTBEAT_MS 1000

static uint32_t debounce_deadline_ms;
static bool last_button_state;
static bool led_state;

static bool button_pressed(void) {
    bool released = gpio_get(BUTTON_GPIO);
    uint32_t now_ms = to_ms_since_boot(get_absolute_time());

    // A released button reads HIGH because GP3 uses the Pico's internal pull-up.
    if (released != last_button_state) {
        debounce_deadline_ms = now_ms + DEBOUNCE_MS;
        last_button_state = released;
    }

    if (now_ms < debounce_deadline_ms) {
        return false;
    }

    return !released;
}

int main(void) {
    stdio_init_all();

    gpio_init(BUTTON_GPIO);
    gpio_set_dir(BUTTON_GPIO, GPIO_IN);
    gpio_pull_up(BUTTON_GPIO);

    gpio_init(LED_GPIO);
    gpio_set_dir(LED_GPIO, GPIO_OUT);
    gpio_put(LED_GPIO, false);

    last_button_state = gpio_get(BUTTON_GPIO);

    uint32_t last_heartbeat_ms = to_ms_since_boot(get_absolute_time());

    while (true) {
        static bool button_was_pressed = false;
        bool button_is_pressed = button_pressed();

        if (button_is_pressed && !button_was_pressed) {
            led_state = !led_state;
            gpio_put(LED_GPIO, led_state);
            printf("BUTTON_PRESSED,1\n");
        }
        button_was_pressed = button_is_pressed;

        uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        if (now_ms - last_heartbeat_ms >= HEARTBEAT_MS) {
            last_heartbeat_ms = now_ms;
            printf("HEARTBEAT,%lu\n", (unsigned long)now_ms);
        }

        sleep_ms(5);
    }

    return 0;
}

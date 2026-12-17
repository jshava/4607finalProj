#include "button_debounce.h"

#define DEBOUNCE_MS 30

/* Match both states to the pin at startup so a held button is not a new press. */
void button_debounce_init(DebouncedButton *button, uint gpio,
                          uint32_t now_ms) {
    button->gpio = gpio;
    gpio_init(gpio);
    gpio_set_dir(gpio, GPIO_IN);
    gpio_pull_up(gpio);

    button->stable_high = gpio_get(gpio);
    button->candidate_high = button->stable_high;
    button->candidate_since_ms = now_ms;
}

bool button_debounce_pressed(DebouncedButton *button, uint32_t now_ms) {
    bool raw_high = gpio_get(button->gpio);

    /* Restart the settling interval whenever the electrical level changes. */
    if (raw_high != button->candidate_high) {
        button->candidate_high = raw_high;
        button->candidate_since_ms = now_ms;
        return false;
    }

    if (raw_high != button->stable_high &&
        now_ms - button->candidate_since_ms >= DEBOUNCE_MS) {
        button->stable_high = raw_high;
        return !raw_high;
    }

    return false;
}

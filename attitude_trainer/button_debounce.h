#ifndef ATTITUDE_TRAINER_BUTTON_DEBOUNCE_H
#define ATTITUDE_TRAINER_BUTTON_DEBOUNCE_H

#include <stdbool.h>
#include <stdint.h>

#include "pico/stdlib.h"

/* A press is active-low, and each level change must settle before acceptance. */
typedef struct {
    uint gpio;
    bool stable_high;
    bool candidate_high;
    uint32_t candidate_since_ms;
} DebouncedButton;

void button_debounce_init(DebouncedButton *button, uint gpio,
                          uint32_t now_ms);
/* Returns true once per stable press, not continuously while held. */
bool button_debounce_pressed(DebouncedButton *button, uint32_t now_ms);

#endif

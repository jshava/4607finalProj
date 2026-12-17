/*
 * SSD1306-style OLED driver with a small built-in font and page framebuffer.
 * Application text is rendered here so main.c does not depend on I2C details.
 */
#include "oled_display.h"

#include <stddef.h>
#include <string.h>

#include "hardware/i2c.h"
#include "board_pins.h"
#include "pico/stdlib.h"

#define OLED_I2C i2c0
#define OLED_WIDTH 128
#define OLED_HEIGHT 64
#define OLED_ADDRESS_1 0x3c
#define OLED_ADDRESS_2 0x3d
#define OLED_I2C_TIMEOUT_US 100000

static const uint8_t font_upper[26][5] = {
    {0x7e, 0x11, 0x11, 0x11, 0x7e}, {0x7f, 0x49, 0x49, 0x49, 0x36},
    {0x3e, 0x41, 0x41, 0x41, 0x22}, {0x7f, 0x41, 0x41, 0x22, 0x1c},
    {0x7f, 0x49, 0x49, 0x49, 0x41}, {0x7f, 0x09, 0x09, 0x09, 0x01},
    {0x3e, 0x41, 0x49, 0x49, 0x7a}, {0x7f, 0x08, 0x08, 0x08, 0x7f},
    {0x00, 0x41, 0x7f, 0x41, 0x00}, {0x20, 0x40, 0x41, 0x3f, 0x01},
    {0x7f, 0x08, 0x14, 0x22, 0x41}, {0x7f, 0x40, 0x40, 0x40, 0x40},
    {0x7f, 0x02, 0x0c, 0x02, 0x7f}, {0x7f, 0x04, 0x08, 0x10, 0x7f},
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, {0x7f, 0x09, 0x09, 0x09, 0x06},
    {0x3e, 0x41, 0x51, 0x21, 0x5e}, {0x7f, 0x09, 0x19, 0x29, 0x46},
    {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7f, 0x01, 0x01},
    {0x3f, 0x40, 0x40, 0x40, 0x3f}, {0x1f, 0x20, 0x40, 0x20, 0x1f},
    {0x7f, 0x20, 0x18, 0x20, 0x7f}, {0x63, 0x14, 0x08, 0x14, 0x63},
    {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43}
};

static const uint8_t font_digits[10][5] = {
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, {0x00, 0x42, 0x7f, 0x40, 0x00},
    {0x42, 0x61, 0x51, 0x49, 0x46}, {0x41, 0x49, 0x49, 0x49, 0x36},
    {0x18, 0x14, 0x12, 0x7f, 0x10}, {0x4f, 0x49, 0x49, 0x49, 0x31},
    {0x3e, 0x49, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03},
    {0x36, 0x49, 0x49, 0x49, 0x36}, {0x06, 0x49, 0x49, 0x49, 0x3e}
};

static uint8_t display_address;
static bool display_ready;
static uint8_t framebuffer[OLED_WIDTH * OLED_HEIGHT / 8];

static bool send_commands(const uint8_t *commands, size_t count) {
    uint8_t packet[32];
    if (count == 0 || count >= sizeof(packet)) {
        return false;
    }

    packet[0] = 0x00;
    memcpy(&packet[1], commands, count);
    return i2c_write_timeout_us(OLED_I2C, display_address, packet,
                                count + 1, false,
                                OLED_I2C_TIMEOUT_US) == (int)(count + 1);
}

static bool probe_address(uint8_t address) {
    const uint8_t probe[] = {0x00, 0xae};
    display_address = address;
    return i2c_write_timeout_us(OLED_I2C, display_address, probe,
                                sizeof(probe), false,
                                OLED_I2C_TIMEOUT_US) == (int)sizeof(probe);
}

static const uint8_t *glyph_for(char character) {
    static const uint8_t blank[5] = {0, 0, 0, 0, 0};
    static const uint8_t colon[5] = {0, 0x36, 0x36, 0, 0};
    static const uint8_t period[5] = {0, 0x60, 0x60, 0, 0};
    static const uint8_t plus[5] = {0x08, 0x08, 0x3e, 0x08, 0x08};
    static const uint8_t minus[5] = {0x08, 0x08, 0x08, 0x08, 0x08};
    static const uint8_t slash[5] = {0x20, 0x10, 0x08, 0x04, 0x02};

    if (character >= 'a' && character <= 'z') {
        character = (char)(character - 'a' + 'A');
    }
    if (character >= 'A' && character <= 'Z') {
        return font_upper[character - 'A'];
    }
    if (character >= '0' && character <= '9') {
        return font_digits[character - '0'];
    }

    switch (character) {
        case ':': return colon;
        case '.': return period;
        case '+': return plus;
        case '-': return minus;
        case '/': return slash;
        default: return blank;
    }
}

static bool write_page(uint8_t page) {
    uint8_t address_commands[] = {
        (uint8_t)(0xb0 | page), 0x00, 0x10
    };
    if (!send_commands(address_commands, sizeof(address_commands))) {
        return false;
    }

    uint8_t packet[OLED_WIDTH + 1];
    packet[0] = 0x40;
    memcpy(&packet[1], &framebuffer[page * OLED_WIDTH], OLED_WIDTH);
    return i2c_write_timeout_us(OLED_I2C, display_address, packet,
                                sizeof(packet), false,
                                OLED_I2C_TIMEOUT_US) == (int)sizeof(packet);
}

static bool write_header_separator(void) {
    uint8_t *page_buffer = &framebuffer[OLED_WIDTH];
    memset(page_buffer, 0, OLED_WIDTH);
    for (size_t x = 8; x < OLED_WIDTH - 8; ++x) {
        page_buffer[x] = 0x01;
    }
    return write_page(1);
}

bool oled_display_init(void) {
    display_ready = false;
    i2c_init(OLED_I2C, 400 * 1000);
    gpio_set_function(OLED_SDA_GPIO, GPIO_FUNC_I2C);
    gpio_set_function(OLED_SCL_GPIO, GPIO_FUNC_I2C);
    gpio_pull_up(OLED_SDA_GPIO);
    gpio_pull_up(OLED_SCL_GPIO);
    sleep_ms(100);

    if (!probe_address(OLED_ADDRESS_1) &&
        !probe_address(OLED_ADDRESS_2)) {
        return false;
    }

    const uint8_t initialization[] = {
        0xae, 0xd5, 0x80, 0xa8, 0x3f, 0xd3, 0x00, 0x40,
        0x8d, 0x14, 0x20, 0x02, 0xa1, 0xc8, 0xda, 0x12,
        0x81, 0x7f, 0xd9, 0xf1, 0xdb, 0x40, 0xa4, 0xa6, 0xaf
    };
    memset(framebuffer, 0, sizeof(framebuffer));
    if (!send_commands(initialization, sizeof(initialization))) {
        return false;
    }

    display_ready = true;
    return write_page(0) && write_page(1) && write_page(2) &&
           write_page(3) && write_page(4) && write_page(5) &&
           write_page(6) && write_page(7);
}

bool oled_display_write_line(uint8_t row, const char *text) {
    if (!display_ready || row > 6 || text == NULL) {
        return false;
    }

    /* Page 1 is reserved for the divider; later text rows skip that page. */
    uint8_t page = row == 0 ? 0 : row + 1;
    uint8_t *page_buffer = &framebuffer[page * OLED_WIDTH];
    memset(page_buffer, 0, OLED_WIDTH);

    size_t x = 16;
    for (size_t column = 0; column < 16 && text[column] != '\0'; ++column) {
        const uint8_t *glyph = glyph_for(text[column]);
        memcpy(&page_buffer[x], glyph, 5);
        x += 6;
    }

    if (!write_page(page)) {
        return false;
    }
    return row != 0 || write_header_separator();
}

#include <stdbool.h> // Provides bool, true, and false.
#include <stdint.h>  // Provides fixed-width integer types.
#include <stdio.h>   // Provides printf for USB serial messages.
#include <stdarg.h>  // Provides variable-argument handling for telemetry messages.
#include <math.h>    // Provides angle and square-root calculations.

#include "hardware/i2c.h" // Gives the Pico functions for I2C communication.
#include "pico/stdlib.h"  // Provides GPIO, timing, and sleep functions.
#include "pico/stdio_usb.h" // Lets the USB activity LED reflect a connected host.
#include "wifi_module.h" // Provides the local Wi-Fi access point and telemetry TCP link.

#define CALIBRATE_BUTTON_GPIO 3 // GP3 sets the current orientation as the reference.
#define STATUS_LED_GPIO 4       // GP4 indicates that live USB sensor data is flowing.
#define RESET_LED_GPIO 5        // GP5 is on for one second after startup/reset.
#define MPU_SDA_GPIO 6        // GP6 carries I2C serial data.
#define MPU_SCL_GPIO 7        // GP7 carries I2C serial clock.
#define MPU_I2C i2c1          // GP6/GP7 are available on I2C controller 1.
#define MPU_ADDRESS 0x68      // The MPU-6050 default 7-bit I2C address.
#define RECORD_BUTTON_GPIO 14 // GP14 toggles the recording marker in the CSV.
#define LCD_RS_GPIO 8         // LCD register-select pin.
#define LCD_ENABLE_GPIO 9     // LCD enable/strobe pin.
#define LCD_D4_GPIO 10        // LCD data bit 4; the module runs in 4-bit mode.
#define LCD_D5_GPIO 11        // LCD data bit 5.
#define LCD_D6_GPIO 12        // LCD data bit 6.
#define LCD_D7_GPIO 13        // LCD data bit 7.
#define DEBOUNCE_MS 30        // Ignore state changes during a 30 ms debounce window.
#define HEARTBEAT_MS 1000     // Send one heartbeat each second.
#define ATTITUDE_MS 50        // Target an attitude update every 50 ms.
#define RESET_LED_MS 1000     // Keep the reset indicator on for one second.
#define STATUS_BLINK_MS 500   // Blink the data-status LED at a visible rate.
#define LCD_UPDATE_MS 200     // Refresh the LCD five times per second.

#define MPU_PWR_MGMT_1 0x6B       // Register that wakes the sensor from sleep.
#define MPU_CONFIG 0x1A           // Register that configures sensor filtering.
#define MPU_ACCEL_XOUT_H 0x3B     // Address of the first acceleration measurement.
#define MPU_GYRO_XOUT_H 0x43      // Address of the first gyroscope measurement.
#define MPU_WHO_AM_I 0x75         // Register used to verify the device identity.
#define MPU_ACCEL_LSB_PER_G 16384.0f // Conversion factor for acceleration at +/-2g.
#define MPU_GYRO_LSB_PER_DPS 131.0f  // Conversion factor for gyro at +/-250 dps.

typedef struct {
    uint gpio;
    bool stable_high;
    bool candidate_high;
    uint32_t candidate_since_ms;
} DebouncedButton;

static bool mpu_ready;             // Tracks whether the sensor initialized.
static bool recording;             // Marks which samples belong to the flight segment.
static bool have_sensor_sample;    // Prevents calibration before the first valid reading.
static float roll_deg;             // Filtered roll angle before reference subtraction.
static float pitch_deg;            // Filtered pitch angle before reference subtraction.
static float roll_reference_deg;   // Roll value captured when the user calibrates.
static float pitch_reference_deg;  // Pitch value captured when the user calibrates.

static bool reportf(const char *format, ...) {
    char message[160];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);

    if (length < 0 || (size_t)length >= sizeof(message)) {
        printf("TELEMETRY_ERROR,LINE_FORMAT_FAILED\n");
        return false;
    }

    printf("%s", message);
    return wifi_module_send_line(message);
}

static void button_init(DebouncedButton *button, uint gpio, uint32_t now_ms) {
    button->gpio = gpio;
    gpio_init(gpio);
    gpio_set_dir(gpio, GPIO_IN);
    gpio_pull_up(gpio);

    // The internal pull-up makes an unpressed button read HIGH.
    button->stable_high = gpio_get(gpio);
    button->candidate_high = button->stable_high;
    button->candidate_since_ms = now_ms;
}

static bool button_pressed_event(DebouncedButton *button, uint32_t now_ms) {
    bool raw_high = gpio_get(button->gpio);

    // Start a new debounce interval whenever the raw electrical state changes.
    if (raw_high != button->candidate_high) {
        button->candidate_high = raw_high;
        button->candidate_since_ms = now_ms;
        return false;
    }

    // Accept the new state only after it has stayed unchanged for the full interval.
    if (raw_high != button->stable_high &&
        now_ms - button->candidate_since_ms >= DEBOUNCE_MS) {
        button->stable_high = raw_high;
        return !raw_high; // A stable LOW transition means the button was pressed.
    }

    return false;
}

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
    lcd_write_nibble(value >> 4);
    lcd_write_nibble(value & 0x0f);
}

static void lcd_command(uint8_t command) {
    lcd_send(command, false);
    if (command == 0x01 || command == 0x02) {
        sleep_ms(2); // Clear and home take longer than ordinary LCD commands.
    }
}

static void lcd_write_line(uint8_t row, const char *text) {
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

static void lcd_init(void) {
    const uint lcd_pins[] = {
        LCD_RS_GPIO, LCD_ENABLE_GPIO, LCD_D4_GPIO, LCD_D5_GPIO,
        LCD_D6_GPIO, LCD_D7_GPIO
    };
    for (size_t i = 0; i < sizeof(lcd_pins) / sizeof(lcd_pins[0]); ++i) {
        gpio_init(lcd_pins[i]);
        gpio_set_dir(lcd_pins[i], GPIO_OUT);
        gpio_put(lcd_pins[i], false);
    }

    sleep_ms(50); // Wait for the LCD controller after power becomes stable.

    // The controller powers up in 8-bit mode; this sequence switches it to 4-bit.
    gpio_put(LCD_RS_GPIO, false);
    lcd_write_nibble(0x03);
    sleep_ms(5);
    lcd_write_nibble(0x03);
    sleep_us(150);
    lcd_write_nibble(0x03);
    sleep_us(150);
    lcd_write_nibble(0x02);

    lcd_command(0x28); // Four data bits, two display lines, 5x8 character cells.
    lcd_command(0x08); // Turn the display off while clearing it.
    lcd_command(0x01);
    lcd_command(0x06); // Move the cursor after each written character.
    lcd_command(0x0c); // Display on, cursor and blinking cursor off.
}

static void lcd_show_status(float displayed_roll, float displayed_pitch) {
    char first_line[17];
    char second_line[17];

    if (mpu_ready && have_sensor_sample) {
        snprintf(first_line, sizeof(first_line), "R%+5.1f P%+5.1f",
                 displayed_roll, displayed_pitch);
        snprintf(second_line, sizeof(second_line), "REC:%s MPU:OK",
                 recording ? "ON" : "OFF");
    } else {
        snprintf(first_line, sizeof(first_line), "Waiting for MPU");
        snprintf(second_line, sizeof(second_line), "Check SDA/SCL");
    }

    lcd_write_line(0, first_line);
    lcd_write_line(1, second_line);
}

static bool mpu_write_byte(uint8_t register_address, uint8_t value) {
    uint8_t packet[] = {register_address, value}; // I2C writes send register, then value.
    // A successful write returns exactly both bytes sent.
    return i2c_write_timeout_us(MPU_I2C, MPU_ADDRESS, packet, sizeof(packet),
                                false, 100000) == sizeof(packet);
}

static bool mpu_read_bytes(uint8_t register_address, uint8_t *data,
                           size_t data_size) {
    // This write identifies the register to read without ending the I2C transaction.
    if (i2c_write_timeout_us(MPU_I2C, MPU_ADDRESS, &register_address, 1,
                             true, 100000) != 1) {
        return false;
    }
    // This read obtains the requested number of bytes from that register.
    return i2c_read_timeout_us(MPU_I2C, MPU_ADDRESS, data, data_size,
                               false, 100000) == (int)data_size;
}

static int16_t combine_bytes(uint8_t high, uint8_t low) {
    // Sensor values are signed 16-bit numbers split across two I2C bytes.
    return (int16_t)(((uint16_t)high << 8) | low);
}

static bool mpu_init(void) {
    i2c_init(MPU_I2C, 400 * 1000); // Start I2C at a standard 400 kHz fast mode.
    gpio_set_function(MPU_SDA_GPIO, GPIO_FUNC_I2C); // Give GP6 the I2C data function.
    gpio_set_function(MPU_SCL_GPIO, GPIO_FUNC_I2C); // Give GP7 the I2C clock function.
    gpio_pull_up(MPU_SDA_GPIO); // Enable the Pico-side SDA pull-up.
    gpio_pull_up(MPU_SCL_GPIO); // Enable the Pico-side SCL pull-up.

    sleep_ms(100);

    uint8_t who_am_i = 0; // Store the identity register answer here.
    // Stop initialization if the register cannot be read or is not an MPU-6050.
    if (!mpu_read_bytes(MPU_WHO_AM_I, &who_am_i, 1) ||
        (who_am_i != 0x68 && who_am_i != 0x70)) {
        reportf("MPU_ERROR,NOT_FOUND\n");
        return false;
    }

    // A zero in power-management wakes the sensor; 0x03 enables a modest noise filter.
    if (!mpu_write_byte(MPU_PWR_MGMT_1, 0x00) ||
        !mpu_write_byte(MPU_CONFIG, 0x03)) {
        reportf("MPU_ERROR,INIT_FAILED\n");
        return false;
    }

    sleep_ms(100); // Give the sensor time to settle after configuration.
    reportf("MPU_READY,address=0x68\n"); // Report success to connected telemetry clients.
    return true; // Let the main loop begin sensor updates.
}

static bool mpu_read(float *ax_g, float *ay_g, float *az_g,
                     float *gx_dps, float *gy_dps, float *gz_dps) {
    uint8_t accel_data[6]; // Three signed axes require six bytes.
    // Reading from X high reads X, Y, and Z consecutively.
    if (!mpu_read_bytes(MPU_ACCEL_XOUT_H, accel_data, sizeof(accel_data))) {
        return false;
    }

    uint8_t gyro_data[6]; // Gyroscope values use the same six-byte layout.
    // Reading from X high obtains all three angular-velocity axes.
    if (!mpu_read_bytes(MPU_GYRO_XOUT_H, gyro_data, sizeof(gyro_data))) {
        return false;
    }

    int16_t ax = combine_bytes(accel_data[0], accel_data[1]);
    int16_t ay = combine_bytes(accel_data[2], accel_data[3]);
    int16_t az = combine_bytes(accel_data[4], accel_data[5]);
    int16_t gx = combine_bytes(gyro_data[0], gyro_data[1]);
    int16_t gy = combine_bytes(gyro_data[2], gyro_data[3]);
    int16_t gz = combine_bytes(gyro_data[4], gyro_data[5]);

    *ax_g = (float)ax / MPU_ACCEL_LSB_PER_G; // Convert X acceleration to g.
    *ay_g = (float)ay / MPU_ACCEL_LSB_PER_G; // Convert Y acceleration to g.
    *az_g = (float)az / MPU_ACCEL_LSB_PER_G; // Convert Z acceleration to g.
    *gx_dps = (float)gx / MPU_GYRO_LSB_PER_DPS; // Convert X rotation to degrees/s.
    *gy_dps = (float)gy / MPU_GYRO_LSB_PER_DPS; // Convert Y rotation to degrees/s.
    *gz_dps = (float)gz / MPU_GYRO_LSB_PER_DPS; // Convert Z rotation to degrees/s.
    return true; // All six measurements were obtained and converted.
}

int main(void) {
    // Minor update.
    stdio_init_all(); // Enable USB serial output for the laptop.
    wifi_module_init(); // Start the standalone Wi-Fi network and telemetry server.

    uint32_t boot_ms = to_ms_since_boot(get_absolute_time());
    DebouncedButton calibrate_button;
    DebouncedButton record_button;
    button_init(&calibrate_button, CALIBRATE_BUTTON_GPIO, boot_ms);
    button_init(&record_button, RECORD_BUTTON_GPIO, boot_ms);

    gpio_init(STATUS_LED_GPIO);
    gpio_set_dir(STATUS_LED_GPIO, GPIO_OUT);
    gpio_put(STATUS_LED_GPIO, false);

    gpio_init(RESET_LED_GPIO);
    gpio_set_dir(RESET_LED_GPIO, GPIO_OUT);
    gpio_put(RESET_LED_GPIO, true); // Briefly show that the Pico has just restarted.

    lcd_init(); // Initialize the 3.3 V character display in 4-bit mode.
    mpu_ready = mpu_init(); // Detect and configure the I2C sensor if present.

    uint32_t last_heartbeat_ms = boot_ms;
    uint32_t last_attitude_ms = boot_ms;
    uint32_t last_lcd_ms = 0;
    uint32_t last_transfer_ms = 0;
    uint32_t last_status_blink_ms = boot_ms;
    bool reset_led_on = true;
    bool status_led_on = false;

    while (true) {
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());

        if (button_pressed_event(&calibrate_button, now_ms)) {
            if (have_sensor_sample) {
                roll_reference_deg = roll_deg;
                pitch_reference_deg = pitch_deg;
                reportf("CALIBRATED,1\n");
            } else {
                reportf("CALIBRATION_ERROR,NO_SENSOR_SAMPLE\n");
            }
        }

        if (button_pressed_event(&record_button, now_ms)) {
            recording = !recording;
            reportf("RECORDING,%s\n", recording ? "ON" : "OFF");
        }

        if (now_ms - last_heartbeat_ms >= HEARTBEAT_MS) {
            last_heartbeat_ms = now_ms;
            reportf("HEARTBEAT,%lu\n", (unsigned long)now_ms);
        }

        wifi_module_poll();

        // Only perform attitude work after the sensor has initialized successfully.
        if (mpu_ready && now_ms - last_attitude_ms >= ATTITUDE_MS) {
            float elapsed_s = (float)(now_ms - last_attitude_ms) / 1000.0f;
            last_attitude_ms = now_ms; // Reset the attitude timer.

            float ax_g, ay_g, az_g, gx_dps, gy_dps, gz_dps;
            if (mpu_read(&ax_g, &ay_g, &az_g,
                         &gx_dps, &gy_dps, &gz_dps)) {
                // Gravity-based measurements provide relatively stable absolute roll.
                float accel_roll = atan2f(ay_g, az_g) * 180.0f / (float)M_PI;
                // Gravity-based measurements provide relatively stable absolute pitch.
                float accel_pitch = atan2f(-ax_g,
                    sqrtf(ay_g * ay_g + az_g * az_g)) * 180.0f / (float)M_PI;

                // Trust gyro for fast changes while slowly correcting drift with acceleration.
                roll_deg = 0.98f * (roll_deg + gx_dps * elapsed_s)
                           + 0.02f * accel_roll;
                // Apply the same complementary-filter balance to pitch.
                pitch_deg = 0.98f * (pitch_deg + gy_dps * elapsed_s)
                            + 0.02f * accel_pitch;

                have_sensor_sample = true;
                float displayed_roll = roll_deg - roll_reference_deg;
                float displayed_pitch = pitch_deg - pitch_reference_deg;

                bool wifi_sent = reportf(
                    "ATTITUDE,%.2f,%.2f,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f\n",
                    displayed_roll, displayed_pitch, ax_g, ay_g, az_g,
                    gx_dps, gy_dps, gz_dps);
                if (wifi_sent || stdio_usb_connected()) {
                    last_transfer_ms = now_ms;
                }
            } else {
                reportf("MPU_ERROR,READ_FAILED\n");
            }
        }

        // Blink only when a host is connected and fresh sensor data are being transferred.
        if ((stdio_usb_connected() || wifi_module_client_connected()) &&
            have_sensor_sample &&
            now_ms - last_transfer_ms < 1000) {
            if (now_ms - last_status_blink_ms >= STATUS_BLINK_MS) {
                last_status_blink_ms = now_ms;
                status_led_on = !status_led_on;
                gpio_put(STATUS_LED_GPIO, status_led_on);
            }
        } else {
            status_led_on = false;
            gpio_put(STATUS_LED_GPIO, false);
        }

        if (reset_led_on && now_ms - boot_ms >= RESET_LED_MS) {
            reset_led_on = false;
            gpio_put(RESET_LED_GPIO, false);
        }

        if (now_ms - last_lcd_ms >= LCD_UPDATE_MS) {
            last_lcd_ms = now_ms;
            lcd_show_status(roll_deg - roll_reference_deg,
                            pitch_deg - pitch_reference_deg);
        }

        sleep_ms(5);
    }

    return 0;
}

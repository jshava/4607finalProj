#include <stdbool.h> // Provides bool, true, and false.
#include <stdint.h>  // Provides fixed-width integer types.
#include <stdio.h>   // Provides printf for USB serial messages.
#include <math.h>    // Provides angle and square-root calculations.

#include "hardware/i2c.h" // Gives the Pico functions for I2C communication.
#include "pico/stdlib.h"  // Provides GPIO, timing, and sleep functions.

#define BUTTON_GPIO 3         // GP3 is the button input.
#define LED_GPIO 4            // GP4 drives the external LED.
#define MPU_SDA_GPIO 6        // GP6 carries I2C serial data.
#define MPU_SCL_GPIO 7        // GP7 carries I2C serial clock.
#define MPU_I2C i2c1          // GP6/GP7 are available on I2C controller 1.
#define MPU_ADDRESS 0x68      // The MPU-6050 default 7-bit I2C address.
#define DEBOUNCE_MS 30        // Ignore state changes during a 30 ms debounce window.
#define HEARTBEAT_MS 1000     // Send one heartbeat each second.
#define ATTITUDE_MS 50        // Target an attitude update every 50 ms.

#define MPU_PWR_MGMT_1 0x6B       // Register that wakes the sensor from sleep.
#define MPU_CONFIG 0x1A           // Register that configures sensor filtering.
#define MPU_ACCEL_XOUT_H 0x3B     // Address of the first acceleration measurement.
#define MPU_GYRO_XOUT_H 0x43      // Address of the first gyroscope measurement.
#define MPU_WHO_AM_I 0x75         // Register used to verify the device identity.
#define MPU_ACCEL_LSB_PER_G 16384.0f // Conversion factor for acceleration at +/-2g.
#define MPU_GYRO_LSB_PER_DPS 131.0f  // Conversion factor for gyro at +/-250 dps.

static uint32_t debounce_deadline_ms; // Time when button debounce becomes stable.
static bool last_button_state;        // Last sampled electrical button state.
static bool led_state;                // Current software state of the LED.
static bool mpu_ready;                // Tracks whether the sensor initialized.
static float roll_deg;                // Filtered roll angle in degrees.
static float pitch_deg;               // Filtered pitch angle in degrees.

static bool button_pressed(void) {
    bool released = gpio_get(BUTTON_GPIO);
    uint32_t now_ms = to_ms_since_boot(get_absolute_time());

    // A released button reads HIGH because GP3 uses the Pico's internal pull-up.
    if (released != last_button_state) {
        debounce_deadline_ms = now_ms + DEBOUNCE_MS;
        last_button_state = released;
    }

    if ((int32_t)(now_ms - debounce_deadline_ms) < 0) {
        return false;
    }

    return !released;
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
        printf("MPU_ERROR,NOT_FOUND\n");
        return false;
    }

    // A zero in power-management wakes the sensor; 0x03 enables a modest noise filter.
    if (!mpu_write_byte(MPU_PWR_MGMT_1, 0x00) ||
        !mpu_write_byte(MPU_CONFIG, 0x03)) {
        printf("MPU_ERROR,INIT_FAILED\n");
        return false;
    }

    sleep_ms(100); // Give the sensor time to settle after configuration.
    printf("MPU_READY,address=0x68\n"); // Report success to the serial ground station.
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
    stdio_init_all(); // Enable USB serial output for the laptop.

    gpio_init(BUTTON_GPIO); // Reserve GP3 for software use.
    gpio_set_dir(BUTTON_GPIO, GPIO_IN); // Configure GP3 as an input.
    gpio_pull_up(BUTTON_GPIO); // Pressing the switch connects GP3 to ground.

    gpio_init(LED_GPIO); // Reserve GP4 for software use.
    gpio_set_dir(LED_GPIO, GPIO_OUT); // Configure GP4 as an output.
    gpio_put(LED_GPIO, false); // Start with the LED off.

    last_button_state = gpio_get(BUTTON_GPIO); // Establish the released initial state.
    mpu_ready = mpu_init(); // Detect and configure the I2C sensor if present.

    uint32_t last_heartbeat_ms = to_ms_since_boot(get_absolute_time());
    uint32_t last_attitude_ms = to_ms_since_boot(get_absolute_time());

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

        // Only perform attitude work after the sensor has initialized successfully.
        if (mpu_ready && now_ms - last_attitude_ms >= ATTITUDE_MS) {
            float elapsed_s = (float)(now_ms - last_attitude_ms) / 1000.0f; // Convert interval to seconds.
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

                printf("ATTITUDE,%.2f,%.2f,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f\n",
                       roll_deg, pitch_deg, ax_g, ay_g, az_g,
                       gx_dps, gy_dps, gz_dps);
            } else {
                printf("MPU_ERROR,READ_FAILED\n");
            }
        }

        sleep_ms(5);
    }

    return 0;
}

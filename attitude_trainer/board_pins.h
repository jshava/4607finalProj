#ifndef ATTITUDE_TRAINER_BOARD_PINS_H
#define ATTITUDE_TRAINER_BOARD_PINS_H

/* Keep shared controls and display pins in one map for all firmware targets. */
#define CALIBRATE_BUTTON_GPIO 16
#define RECORD_BUTTON_GPIO 17
#define STATUS_LED_GPIO 19
#define RESET_LED_GPIO 18

#define MPU_SDA_GPIO 6
#define MPU_SCL_GPIO 7

#define LCD_RS_GPIO 8
#define LCD_ENABLE_GPIO 9
#define LCD_D4_GPIO 10
#define LCD_D5_GPIO 11
#define LCD_D6_GPIO 12
#define LCD_D7_GPIO 13

#define OLED_SDA_GPIO 8
#define OLED_SCL_GPIO 9

#endif

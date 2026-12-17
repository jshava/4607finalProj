# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13) # CMake language baseline needed by the Pico SDK.

set(PICO_BOARD pico2_w) # Select the RP2350 Pico 2 W board configuration.

include(pico_sdk_import.cmake) # Locate and load the Raspberry Pi Pico SDK.

project(attitude_trainer C CXX ASM) # Name this project and enable required languages.
set(CMAKE_C_STANDARD 11) # Compile firmware using C11.
set(CMAKE_CXX_STANDARD 17) # Compile SDK C++ components using C++17.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # Let editors use each target's real SDK flags.

pico_sdk_init() # Initialize Pico SDK build settings and libraries.

# The LCD and OLED handhelds share sensor, button, and network logic; only the
# display driver differs between these two firmware variants.
set(ATTITUDE_TRAINER_SOURCES
    main.c # Build the project from this application source.
    wifi_module.c # Keep Wi-Fi access-point and telemetry logic separate.
    dhcpserver.c # Assign laptop addresses on the local access point.
    button_debounce.c # Share debounced button handling with the bench test.
)

add_executable(attitude_trainer
    ${ATTITUDE_TRAINER_SOURCES}
    lcd_display.c
)

add_executable(attitude_trainer_oled
    ${ATTITUDE_TRAINER_SOURCES}
    oled_display.c
)
target_compile_definitions(attitude_trainer_oled PRIVATE USE_OLED_DISPLAY=1)

foreach(target attitude_trainer attitude_trainer_oled)
    target_include_directories(${target} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR} # Supplies the lwIP configuration to SDK sources.
    )
    target_link_libraries(${target}
        pico_stdlib # Provides GPIO, timing, sleep, and USB stdio.
        hardware_i2c # Provides the Pico I2C functions.
        pico_cyw43_arch_lwip_poll # Provides Pico W Wi-Fi and polled lwIP networking.
    )
    pico_enable_stdio_usb(${target} 1)
    pico_enable_stdio_uart(${target} 0)
    pico_add_extra_outputs(${target})
endforeach()

# This second-Pico target bridges the handheld's TCP stream to laptop USB serial.
add_executable(attitude_receiver wifi_receiver.c)
target_include_directories(attitude_receiver PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)
target_link_libraries(attitude_receiver
    pico_stdlib
    pico_cyw43_arch_lwip_poll
)
pico_enable_stdio_usb(attitude_receiver 1)
pico_enable_stdio_uart(attitude_receiver 0)
pico_add_extra_outputs(attitude_receiver)

# This bench target isolates local display/button/LED checks from sensor and Wi-Fi.
add_executable(peripheral_test
    peripheral_test.c
    button_debounce.c
    lcd_display.c
)

target_include_directories(peripheral_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(peripheral_test
    pico_stdlib
)

pico_enable_stdio_usb(peripheral_test 1)
pico_enable_stdio_uart(peripheral_test 0)

pico_add_extra_outputs(peripheral_test)

cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w)

include(pico_sdk_import.cmake)

project(attitude_trainer C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(attitude_trainer
    main.c
)

target_link_libraries(attitude_trainer
    pico_stdlib
)

pico_enable_stdio_usb(attitude_trainer 1)
pico_enable_stdio_uart(attitude_trainer 0)

pico_add_extra_outputs(attitude_trainer)

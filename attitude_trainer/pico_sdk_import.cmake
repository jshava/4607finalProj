# This file is based on the standard Pico SDK CMake import template.
if (DEFINED ENV{PICO_SDK_PATH} AND (NOT PICO_SDK_PATH))
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
    message("Using PICO_SDK_PATH from environment ('${PICO_SDK_PATH}')")
endif ()

if (NOT PICO_SDK_PATH)
    message(FATAL_ERROR
        "Pico SDK not found. Set PICO_SDK_PATH or open this project through "
        "the Pico VS Code extension."
    )
endif ()

include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)

# One pad per build: -DPAD=<folder in boards/>. Host build: the portable code with its tests.
# With the pad's toolchain file: its firmware and test images.
cmake_minimum_required(VERSION 3.20)
project(ultimate3c C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE MinSizeRel) # -Os throughout
endif()
include(cmake/strict.cmake)
set(PAD ultimate3c CACHE STRING "The pad to build for: a folder in boards/")

# Knows no pad: it is built without any pad's include folder, so using one by mistake fails.
add_library(pad_core STATIC src/battery.c src/crc32.c src/debounce.c src/extras.c src/gyro_aim.c src/hid_map.c src/hid_report.c src/holds.c src/imu.c
            src/macro.c src/mode_ds4.c src/mode_switch.c src/mode_xbox.c src/pad_input.c src/profile.c
            src/report_pacer.c src/stick.c src/switch_memory.c src/triggers.c)
target_include_directories(pad_core PUBLIC src)
p10_strict(pad_core)

# Common code that each pad builds with its own pad_config.h or tusb_config.h.
set(PAD_COMMON src/mode.c src/profile_report.c src/settings.c src/sticks.c src/store.c)
set(PAD_APP src/app.c src/main.c)
set(PAD_USB src/usb_link.c src/usb_xinput.c)
include(cmake/tinyusb.cmake)
include(boards/${PAD}/pad.cmake)

if(NOT CMAKE_CROSSCOMPILING)
    enable_testing()
    # Proves that the common code needs nothing of the 3C but its pad_config.h: compiled for a made-up pad, never linked.
    add_library(other_pad OBJECT ${PAD_COMMON} ${PAD_APP})
    target_include_directories(other_pad PRIVATE src tests/other_pad)
    p10_strict(other_pad)
    foreach(name extras gyro_aim input modes profile settings store triggers ${PAD_TESTS})
        add_executable(test_${name} tests/test_${name}.c)
        target_link_libraries(test_${name} PRIVATE pad_board)
        p10_strict(test_${name})
        add_test(NAME ${name} COMMAND test_${name})
    endforeach()
endif()

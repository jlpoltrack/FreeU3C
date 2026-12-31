# The Ultimate 3C Bluetooth (YC3121, Cortex-M0). Host build: only pad_board. Toolchain file: cmake/cortex-m0.cmake.
# Images: ultimate3c (the firmware), bringup and trial (to flash first) and boot_test (emulator only).
set(BOARD ${CMAKE_CURRENT_LIST_DIR})

# Tested on the host: what depends on pad_config.h, and this pad's Bluetooth link and radio formats.
add_library(pad_board STATIC ${PAD_COMMON} ${BOARD}/bt_link.c ${BOARD}/radio_blob.c ${BOARD}/radio_ring.c ${BOARD}/sdp.c
            ${BOARD}/stock_cal.c)
target_include_directories(pad_board PUBLIC ${BOARD})
target_link_libraries(pad_board PUBLIC pad_core)
p10_strict(pad_board)
set(PAD_TESTS bt_link radio_blob radio_ring sticks) # tests/test_<name>.c that only fit this pad

if(NOT CMAKE_CROSSCOMPILING)
    return()
endif()
enable_language(ASM)

# The radio core's microcode is never committed. Normally the firmware uses the copy that the stock app left in flash.
option(RADIO_BUILT_IN "Also build ultimate3c-full, with the microcode from STOCK_FIRMWARE: private, never share it" OFF)
set(STOCK_FIRMWARE "${CMAKE_SOURCE_DIR}/vendor/stock-firmware/Ultimate_3C_Bluetooth_Firmware_V1.00.dat" CACHE FILEPATH "Stock Ultimate 3C BT firmware (.dat)")
set(radio_sources ${BOARD}/radio.c ${BOARD}/radio_in_place.c)

add_tinyusb(${BOARD})

function(app_image target)
    set_target_properties(${target} PROPERTIES SUFFIX .elf)
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS ${BOARD}/app.ld)
    target_link_libraries(${target} PRIVATE pad_board)
    p10_strict(${target})
    target_link_options(${target} PRIVATE -nostartfiles -T${BOARD}/app.ld -Wl,--gc-sections)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary --gap-fill 0xFF $<TARGET_FILE:${target}> $<TARGET_FILE_BASE_NAME:${target}>.bin)
endfunction()

add_executable(boot_test ${BOARD}/startup.S ${BOARD}/board.c ${BOARD}/soc.c ${BOARD}/boot_test.c)
app_image(boot_test)

# First image to flash: proves the watchdog and the way back to the bootloader, on purpose with little else.
add_executable(bringup ${BOARD}/startup.S ${BOARD}/rom.S ${BOARD}/board.c ${BOARD}/bringup.c ${BOARD}/recovery.c ${BOARD}/soc.c ${radio_sources})
target_compile_definitions(bringup PRIVATE BOARD_KEEPS_SWD=1 BOARD_HOLDS_POWER=0)
app_image(bringup)

set(board_sources "")
foreach(name startup.S rom.S adc.c board.c bt.c dcd_yc3121.c flash.c i2c.c identity.c lights.c recovery.c rumble.c soc.c)
    list(APPEND board_sources ${BOARD}/${name})
endforeach()
set(firmware_sources ${PAD_APP} ${PAD_USB} ${radio_sources} ${board_sources})
add_executable(ultimate3c ${firmware_sources})
# Without sleep until bringup's sleep test has passed: a pad that hangs asleep on battery might not even switch off.
target_compile_definitions(ultimate3c PRIVATE SOC_SLEEPS=0)
app_image(ultimate3c)
target_link_libraries(ultimate3c PRIVATE tinyusb)

# The same with the microcode inside: it uses that copy only, and needs nothing of the stock app in flash.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
function(complete_image target) # then the arguments for radio_blob.py
    set(blob ${CMAKE_BINARY_DIR}/${target}.blob)
    execute_process(COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/radio_blob.py ${ARGN} ${blob} COMMAND_ERROR_IS_FATAL ANY)
    add_executable(${target} ${PAD_APP} ${PAD_USB} ${board_sources} ${BOARD}/radio.c ${BOARD}/radio_built_in.c ${BOARD}/radio_blob_data.S)
    target_compile_definitions(${target} PRIVATE SOC_SLEEPS=0 RADIO_BUILT_IN RADIO_BLOB_FILE="${blob}")
    set_target_properties(${target} PROPERTIES LINK_DEPENDS ${blob})
    app_image(${target})
    target_link_libraries(${target} PRIVATE tinyusb)
endfunction()
complete_image(ultimate3c-stub --stub) # for the emulator, with a stand-in: it can't run a radio
if(RADIO_BUILT_IN)
    complete_image(ultimate3c-full ${STOCK_FIRMWARE})
endif()

# To flash between the two: the whole firmware, but it goes to the bootloader after half an hour, or 5 min without a host, writes no flash and never sleeps.
add_executable(trial ${firmware_sources})
target_compile_definitions(trial PRIVATE FLASH_WRITES=0 SOC_SLEEPS=0 TRIAL_LIMIT_MS=1800000U)
app_image(trial)
target_link_libraries(trial PRIVATE tinyusb)

# If trial doesn't start: the same start, one lamp per step. Never holds its power.
add_executable(stages ${firmware_sources} ${BOARD}/stages.c)
target_compile_definitions(stages PRIVATE BOARD_KEEPS_SWD=1 BOARD_HOLDS_POWER=0 FLASH_WRITES=0 SOC_SLEEPS=0 SHOW_STAGES)
app_image(stages)
target_link_libraries(stages PRIVATE tinyusb)

# A serial port that runs one step of the start per key. Reads only, never holds its power.
add_library(tinyusb_console STATIC ${tinyusb_SOURCE_DIR}/src/tusb.c ${tinyusb_SOURCE_DIR}/src/common/tusb_fifo.c
            ${tinyusb_SOURCE_DIR}/src/device/usbd.c ${tinyusb_SOURCE_DIR}/src/class/cdc/cdc_device.c
            ${tinyusb_SOURCE_DIR}/src/class/hid/hid_device.c)
target_include_directories(tinyusb_console SYSTEM PUBLIC ${tinyusb_SOURCE_DIR}/src)
target_include_directories(tinyusb_console PRIVATE ${BOARD})
target_compile_definitions(tinyusb_console PUBLIC PAD_CONSOLE)
add_executable(console ${radio_sources})
foreach(name startup.S rom.S adc.c board.c bt.c console.c console_bt.c console_ep0.c console_menu.c console_probe.c console_sensor.c dcd_yc3121.c flash.c i2c.c identity.c recovery.c soc.c usb_console.c)
    target_sources(console PRIVATE ${BOARD}/${name})
endforeach()
target_compile_definitions(console PRIVATE USB_TRACE BOARD_KEEPS_SWD=1 BOARD_HOLDS_POWER=0 FLASH_WRITES=0 SOC_SLEEPS=0)
app_image(console)
target_link_libraries(console PRIVATE tinyusb_console)

# The only test image that writes: shows whether saving works, in the two store sectors. For tools/pad_store.py.
add_executable(storetest ${radio_sources})
foreach(name startup.S rom.S board.c console_ep0.c console_menu.c dcd_yc3121.c flash.c recovery.c soc.c store_test.c usb_console.c)
    target_sources(storetest PRIVATE ${BOARD}/${name})
endforeach()
target_compile_definitions(storetest PRIVATE USB_TRACE STORE_TEST BOARD_KEEPS_SWD=1 BOARD_HOLDS_POWER=0 SOC_SLEEPS=0)
app_image(storetest)
target_link_libraries(storetest PRIVATE tinyusb_console)

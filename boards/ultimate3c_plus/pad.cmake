# The Ultimate 3C+ Wireless (WCH CH585, RISC-V). Host build: only pad_board. Toolchain file: cmake/riscv-ch585.cmake.
# Images: ultimate3c_plus (the firmware), bringup and trial (to flash first), and for the adapter dongle and dongle_bringup.
set(BOARD ${CMAKE_CURRENT_LIST_DIR})
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# WCH's libraries (Apache-2.0), pinned by commit and checksum.
set(WCH ${CMAKE_BINARY_DIR}/wch)
set(WCH_URL https://raw.githubusercontent.com/openwch/ch585/bd4cc37d2089bad2ca132a433755ecb0b0d1438e/EVT/EXAM)
# Up to 4 tries, as GitHub sometimes refuses one. Nothing with another checksum is ever used.
function(wch_file path hash)
    get_filename_component(name ${path} NAME)
    foreach(pause 0 2 5 10)
        if(EXISTS ${WCH}/${name})
            file(SHA256 ${WCH}/${name} found)
            if(found STREQUAL hash)
                return()
            endif()
        endif()
        execute_process(COMMAND ${CMAKE_COMMAND} -E sleep ${pause})
        file(DOWNLOAD ${WCH_URL}/${path} ${WCH}/${name} STATUS status)
    endforeach()
    file(SHA256 ${WCH}/${name} found)
    if(NOT found STREQUAL hash)
        message(FATAL_ERROR "${name}: download failed (${status}) or wrong checksum (${found})")
    endif()
endfunction()
wch_file(BLE/LIB/wchrf.h
    1a99fc087ad4daf4840d52312182abde5a1525195272f16a2ab3b72d1c72196e)
wch_file(BLE/LIB/CH58xBLE_LIB.h
    eded0c5ed08be8fb95fa9b63408e6168792faf1571a49e84006aaa75f57eb4c8)

# Tested on the host: what depends on pad_config.h, the stock app's calibration records, and Bluetooth above the library.
add_library(pad_board STATIC ${PAD_COMMON} ${BOARD}/stock_cal.c ${BOARD}/ble_gatt.c ${BOARD}/ble_pairing.c ${BOARD}/le_link.c
    ${BOARD}/chacha.c ${BOARD}/air.c ${BOARD}/air_pad.c ${BOARD}/air_dongle.c)
target_include_directories(pad_board PUBLIC ${BOARD})
target_include_directories(pad_board SYSTEM PUBLIC ${WCH})
target_link_libraries(pad_board PUBLIC pad_core)
p10_strict(pad_board)
set(PAD_TESTS air ble chacha sticks_plus) # tests/test_<name>.c that only fit this pad

if(NOT CMAKE_CROSSCOMPILING)
    return()
endif()
enable_language(ASM)

wch_file(SRC/StdPeriphDriver/libISP585.a
    8ede32a24e09344e86ecd74731069e19d6befa287bd6de2dd7c757c6f1d06a9e)
wch_file(BLE/LIB/libCH58xBLE.a
    ad9798cb7ea3fb919936f6e186ba7f8b283eaee4925189ada0fc979c278a878d)

add_tinyusb(${BOARD} portable/wch/usbfs/dcd_wch_usbfs.c)
# Its function to wake the host is empty: ours in usb_ch585.c takes its place.
set_source_files_properties(${tinyusb_SOURCE_DIR}/src/portable/wch/usbfs/dcd_wch_usbfs.c PROPERTIES
    COMPILE_DEFINITIONS dcd_remote_wakeup=wch_dcd_remote_wakeup)

function(app_image target product)
    target_compile_definitions(${target} PRIVATE PRODUCT=${product})
    set_target_properties(${target} PROPERTIES SUFFIX .elf LINK_DEPENDS ${BOARD}/app.ld)
    target_link_libraries(${target} PRIVATE pad_board)
    p10_strict(${target})
    target_link_options(${target} PRIVATE -nostartfiles -T${BOARD}/app.ld -Wl,--gc-sections)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${target}> $<TARGET_FILE_BASE_NAME:${target}>.bin
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/seal_3c_plus.py $<TARGET_FILE_BASE_NAME:${target}>.bin
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/pack_3c_plus.py $<TARGET_FILE_BASE_NAME:${target}>.bin
            $<TARGET_FILE_BASE_NAME:${target}>.dat)
endfunction()

# First image to flash: proves the watchdog and the way back to the bootloader, on purpose with little else.
add_executable(bringup ${BOARD}/startup.S ${BOARD}/no_drivers.S ${BOARD}/board.c ${BOARD}/bringup.c ${BOARD}/recovery.c ${BOARD}/soc.c)
app_image(bringup 0x2066)

set(firmware_sources ${PAD_APP} ${PAD_USB})
foreach(name startup.S adc.c board.c dongle_link.c flash.c i2c.c identity.c lights.c radio.c recovery.c packet_radio.c rumble.c soc.c usb_ch585.c
        wireless.c)
    list(APPEND firmware_sources ${BOARD}/${name})
endforeach()
add_executable(ultimate3c_plus ${firmware_sources})
app_image(ultimate3c_plus 0x2066)
target_compile_definitions(ultimate3c_plus PRIVATE SOC_SLEEPS=0) # until bringup has shown that sleep works
target_link_libraries(ultimate3c_plus PRIVATE tinyusb ${WCH}/libCH58xBLE.a ${WCH}/libISP585.a)

# To flash between the two: the whole firmware, but it writes no flash, never sleeps, and goes back to the bootloader by itself.
add_executable(trial ${firmware_sources})
target_compile_definitions(trial PRIVATE FLASH_WRITES=0 SOC_SLEEPS=0 TRIAL_LIMIT_MS=1800000U)
app_image(trial 0x2066)
target_link_libraries(trial PRIVATE tinyusb ${WCH}/libCH58xBLE.a ${WCH}/libISP585.a)

# The 2.4 GHz adapter: the same chip, with its own IDs, which the bootloader checks.
set(dongle_sources startup.S dongle_board.c dongle_store.c flash.c soc.c)
list(TRANSFORM dongle_sources PREPEND ${BOARD}/)
add_executable(dongle_bringup ${dongle_sources} ${BOARD}/dongle_bringup.c ${BOARD}/no_drivers.S)
app_image(dongle_bringup 0x2069)
target_link_libraries(dongle_bringup PRIVATE ${WCH}/libISP585.a)

add_executable(dongle ${dongle_sources} ${BOARD}/dongle.c ${PAD_USB} ${BOARD}/adc.c ${BOARD}/identity.c ${BOARD}/radio.c ${BOARD}/packet_radio.c
    ${BOARD}/usb_ch585.c)
app_image(dongle 0x2069)
target_link_libraries(dongle PRIVATE tinyusb ${WCH}/libCH58xBLE.a ${WCH}/libISP585.a)

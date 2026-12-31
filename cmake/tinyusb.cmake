# TinyUSB (MIT licence), pinned by commit and checksum. add_tinyusb(<folder of tusb_config.h> [more of its sources]).
include(FetchContent)
FetchContent_Declare(tinyusb
    URL https://codeload.github.com/hathach/tinyusb/tar.gz/0a146eeb213a9b4828fd267f7e36674764c78c21
    URL_HASH SHA256=167a69d3f9a10f3bfd6a4130550becbff312225d1bb2567bf3167b5971093b06
    DOWNLOAD_NAME tinyusb.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SOURCE_SUBDIR none) # only its sources are used, not its build files

function(add_tinyusb config)
    FetchContent_MakeAvailable(tinyusb)
    set(tinyusb_SOURCE_DIR ${tinyusb_SOURCE_DIR} PARENT_SCOPE)
    list(TRANSFORM ARGN PREPEND ${tinyusb_SOURCE_DIR}/src/)
    add_library(tinyusb STATIC ${tinyusb_SOURCE_DIR}/src/tusb.c ${tinyusb_SOURCE_DIR}/src/common/tusb_fifo.c
                ${tinyusb_SOURCE_DIR}/src/device/usbd.c ${tinyusb_SOURCE_DIR}/src/class/hid/hid_device.c ${ARGN})
    target_include_directories(tinyusb SYSTEM PUBLIC ${tinyusb_SOURCE_DIR}/src)
    target_include_directories(tinyusb PRIVATE ${config})
    target_compile_options(tinyusb PRIVATE -fstack-usage -fcallgraph-info=su)
endfunction()

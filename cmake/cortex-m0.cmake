# Toolchain file for the YC3121's Cortex-M0: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/cortex-m0.cmake
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR cortex-m0)
set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_C_FLAGS_INIT "-mcpu=cortex-m0 -mthumb -masm-syntax-unified -ffunction-sections -fdata-sections")

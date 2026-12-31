# Toolchain file for the CH585's RISC-V core: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/riscv-ch585.cmake
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv32)
set(CMAKE_C_COMPILER riscv-none-elf-gcc) # xPack GNU RISC-V Embedded GCC
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
# Without the bit instructions that the core also has (zba, zbb, zbs): the emulator in tests/ does not know them.
set(CMAKE_C_FLAGS_INIT "-march=rv32imac_zicsr_zifencei -mabi=ilp32 -ffunction-sections -fdata-sections")
set(CMAKE_ASM_FLAGS_INIT "-march=rv32imac_zicsr_zifencei -mabi=ilp32")

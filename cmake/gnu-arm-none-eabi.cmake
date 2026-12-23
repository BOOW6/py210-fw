#
# CMake toolchain file: GNU Arm Embedded (arm-none-eabi) for bare-metal Cortex-M
#
# Toolchain lookup order:
#   1. -DARM_GNU_TOOLCHAIN_DIR=<dir containing arm-none-eabi-gcc>
#   2. $ENV{ARM_GNU_TOOLCHAIN_DIR}
#   3. arm-none-eabi-gcc already on PATH
#   4. a few well-known install locations
#

set(CMAKE_SYSTEM_NAME      Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

# Do not try to link a test executable (no startup/libc for the host).
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(ARM_GNU_TOOLCHAIN_DIR "" CACHE PATH
    "Directory that contains arm-none-eabi-gcc (empty = auto-detect)")

set(_arm_hints "")
if(ARM_GNU_TOOLCHAIN_DIR)
    list(APPEND _arm_hints "${ARM_GNU_TOOLCHAIN_DIR}")
endif()
if(DEFINED ENV{ARM_GNU_TOOLCHAIN_DIR})
    list(APPEND _arm_hints "$ENV{ARM_GNU_TOOLCHAIN_DIR}")
endif()

# Fallbacks: STM32CubeCLT and the official Arm GNU Toolchain installer layout.
file(GLOB _arm_hints_cubeclt
    "C:/ST/STM32CubeCLT*/GNU-tools-for-STM32/bin"
    "D:/ST/STM32CubeCLT*/GNU-tools-for-STM32/bin"
    "D:/Binaries/ST/STM32CubeCLT*/GNU-tools-for-STM32/bin")
file(GLOB _arm_hints_official
    "C:/Program Files (x86)/Arm GNU Toolchain arm-none-eabi/*/bin"
    "C:/Program Files/Arm GNU Toolchain arm-none-eabi/*/bin")
list(APPEND _arm_hints ${_arm_hints_cubeclt} ${_arm_hints_official})

find_program(ARM_NONE_EABI_GCC
    NAMES arm-none-eabi-gcc
    HINTS ${_arm_hints}
    DOC "GNU Arm Embedded C compiler")

if(NOT ARM_NONE_EABI_GCC)
    message(FATAL_ERROR
        "arm-none-eabi-gcc was not found.\n"
        "Install the GNU Arm Embedded toolchain, or configure with:\n"
        "  -DARM_GNU_TOOLCHAIN_DIR=<path to bin directory>")
endif()

get_filename_component(_arm_bin_dir "${ARM_NONE_EABI_GCC}" DIRECTORY)
message(STATUS "GNU Arm toolchain: ${_arm_bin_dir}")

set(CMAKE_C_COMPILER   "${ARM_NONE_EABI_GCC}")
set(CMAKE_ASM_COMPILER "${ARM_NONE_EABI_GCC}")

find_program(CMAKE_OBJCOPY NAMES arm-none-eabi-objcopy HINTS ${_arm_bin_dir} NO_DEFAULT_PATH)
find_program(CMAKE_OBJDUMP NAMES arm-none-eabi-objdump HINTS ${_arm_bin_dir} NO_DEFAULT_PATH)
find_program(CMAKE_SIZE    NAMES arm-none-eabi-size    HINTS ${_arm_bin_dir} NO_DEFAULT_PATH)
find_program(ARM_NONE_EABI_GDB NAMES arm-none-eabi-gdb HINTS ${_arm_bin_dir} NO_DEFAULT_PATH)

set(CMAKE_C_COMPILER_FORCED   TRUE)
set(CMAKE_ASM_COMPILER_FORCED TRUE)

# Keep CMake from finding host libraries/headers when probing.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)

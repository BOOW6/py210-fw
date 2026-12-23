cmake_minimum_required(VERSION 3.20)

project(c210
    VERSION 0.1.0
    DESCRIPTION "C210 soldering iron formal firmware (PY32F002AF15P6)"
    LANGUAGES C ASM)

# ---------------------------------------------------------------------------
# Target / toolchain settings
# ---------------------------------------------------------------------------
set(MCU_CPU      "cortex-m0plus" CACHE STRING "Cortex-M CPU (-mcpu=...)")
set(MCU_FLOAT_ABI "soft"         CACHE STRING "Floating point ABI")

set(PY32_FW_ROOT
    "${CMAKE_CURRENT_SOURCE_DIR}/../PY32/PY32F0xx_Firmware_V1.5.0"
    CACHE PATH "PY32F0xx Firmware V1.5.0 root")
set(PY32_DFP_SVD
    "${PY32_FW_ROOT}/Packs/GCC/.pack/Puya/PY32F0xx_DFP/CMSIS/SVD/py32f002axx.svd"
    CACHE FILEPATH "SVD file for mcu-debug peripheral viewer")
set(C210_LINKER_SCRIPT
    "${CMAKE_CURRENT_SOURCE_DIR}/ld/py32f002ax5.ld"
    CACHE FILEPATH "Linker script")
set(C210_OPENOCD_EXE
    "${CMAKE_CURRENT_SOURCE_DIR}/../PY32_Flasher_27d2d020f4e24e69aa37459801c4672d/openocd.exe"
    CACHE FILEPATH "OpenOCD executable")

set(CMAKE_C_STANDARD          11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS        ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT EXISTS "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Inc/py32f0xx_ll_adc.h")
    message(FATAL_ERROR "PY32 firmware library not found at ${PY32_FW_ROOT}")
endif()

# ---------------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------------
set(APP_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/startup/startup_py32f002xx.s"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/system_py32f0xx.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/board.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/display.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/input.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/sensors.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/py32f0xx_it.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/main.c")

set(PY32_LL_SOURCES
    "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Src/py32f0xx_ll_utils.c"
    "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Src/py32f0xx_ll_gpio.c"
    "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Src/py32f0xx_ll_adc.c")

set(PY32_INCLUDE_DIRS
    "${CMAKE_CURRENT_SOURCE_DIR}/Inc"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src"
    "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Inc"
    "${PY32_FW_ROOT}/Drivers/CMSIS/Device/PY32F0xx/Include"
    "${PY32_FW_ROOT}/Drivers/CMSIS/Include")

# Vendor LL driver is its own target so vendor warnings do not hide app warnings.
add_library(py32_ll STATIC ${PY32_LL_SOURCES})
target_include_directories(py32_ll PUBLIC ${PY32_INCLUDE_DIRS})
target_compile_definitions(py32_ll PUBLIC
    PY32F002Ax5
    USE_FULL_LL_DRIVER)
target_compile_options(py32_ll PRIVATE
    -mcpu=${MCU_CPU}
    -mthumb
    -mfloat-abi=${MCU_FLOAT_ABI}
    -ffunction-sections
    -fdata-sections
    -fno-common
    -Wall
    -Wextra
    -Wno-unused-parameter
    $<$<CONFIG:Debug>:-Og;-g3>
    $<$<CONFIG:Release>:-Os;-g3>)

add_executable(${PROJECT_NAME} ${APP_SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE ${PY32_INCLUDE_DIRS})
target_compile_definitions(${PROJECT_NAME} PRIVATE
    PY32F002Ax5
    USE_FULL_LL_DRIVER)
target_link_libraries(${PROJECT_NAME} PRIVATE py32_ll)

target_compile_options(${PROJECT_NAME} PRIVATE
    -mcpu=${MCU_CPU}
    -mthumb
    -mfloat-abi=${MCU_FLOAT_ABI}
    -ffunction-sections
    -fdata-sections
    -fno-common
    -Wall
    -Wextra
    -Wno-unused-parameter
    $<$<CONFIG:Debug>:-Og;-g3>
    $<$<CONFIG:Release>:-Os;-g3>)

target_link_options(${PROJECT_NAME} PRIVATE
    -mcpu=${MCU_CPU}
    -mthumb
    -mfloat-abi=${MCU_FLOAT_ABI}
    -T${C210_LINKER_SCRIPT}
    -nostartfiles
    --specs=nano.specs
    --specs=nosys.specs
    -Wl,--gc-sections
    -Wl,--print-memory-usage
    -Wl,-Map=${PROJECT_NAME}.map)

set_target_properties(${PROJECT_NAME} PROPERTIES
    SUFFIX ".elf"
    LINK_DEPENDS "${C210_LINKER_SCRIPT}"
    ADDITIONAL_CLEAN_FILES
        "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.hex;${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.bin")

# ---------------------------------------------------------------------------
# Post-build: .hex / .bin + size report
# ---------------------------------------------------------------------------
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex   "$<TARGET_FILE:${PROJECT_NAME}>" "${PROJECT_NAME}.hex"
    COMMAND ${CMAKE_OBJCOPY} -O binary "$<TARGET_FILE:${PROJECT_NAME}>" "${PROJECT_NAME}.bin"
    COMMAND ${CMAKE_SIZE} "$<TARGET_FILE:${PROJECT_NAME}>"
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    COMMENT "Generating .hex/.bin and size report")

# ---------------------------------------------------------------------------
# OpenOCD helper targets (flash / reset / halt)
# ---------------------------------------------------------------------------
if(NOT OPENOCD_EXECUTABLE)
    find_program(OPENOCD_EXECUTABLE
        NAMES openocd
        HINTS "${CMAKE_CURRENT_SOURCE_DIR}/../PY32_Flasher_27d2d020f4e24e69aa37459801c4672d"
              "${C210_OPENOCD_EXE}")
endif()

if(OPENOCD_EXECUTABLE)
    set(OPENOCD_COMMON
        -f "${CMAKE_CURRENT_SOURCE_DIR}/openocd/cmsis-dap.cfg"
        -f "${CMAKE_CURRENT_SOURCE_DIR}/openocd/py32f002a.cfg")

    add_custom_target(flash
        COMMAND ${OPENOCD_EXECUTABLE} ${OPENOCD_COMMON}
                -c "init" -c "reset halt"
                -c "program $<TARGET_FILE:${PROJECT_NAME}> verify reset"
                -c "shutdown"
        DEPENDS ${PROJECT_NAME}
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Flashing ${PROJECT_NAME}.elf with OpenOCD")

    add_custom_target(reset
        COMMAND ${OPENOCD_EXECUTABLE} ${OPENOCD_COMMON}
                -c "init" -c "reset run" -c "shutdown"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Resetting target with OpenOCD")

    add_custom_target(halt
        COMMAND ${OPENOCD_EXECUTABLE} ${OPENOCD_COMMON}
                -c "init" -c "halt" -c "shutdown"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Halting target with OpenOCD")
else()
    message(STATUS "OpenOCD not found: flash/reset/halt targets disabled")
endif()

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
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/py32/PY32F0xx_Firmware_V1.5.0"
    CACHE PATH "PY32F0xx Firmware V1.5.0 root")
set(PY32_DFP_SVD
    "${PY32_FW_ROOT}/Packs/GCC/.pack/Puya/PY32F0xx_DFP/CMSIS/SVD/py32f002axx.svd"
    CACHE FILEPATH "SVD file for mcu-debug peripheral viewer")
set(U8G2_ROOT
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/u8g2"
    CACHE PATH "u8g2 submodule root")
set(C210_LINKER_SCRIPT
    "${CMAKE_CURRENT_SOURCE_DIR}/ld/py32f002ax5.ld"
    CACHE FILEPATH "Linker script")

set(CMAKE_C_STANDARD          11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS        ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT EXISTS "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Inc/py32f0xx_ll_adc.h")
    message(FATAL_ERROR "PY32 firmware library not found at ${PY32_FW_ROOT}")
endif()
if(NOT EXISTS "${U8G2_ROOT}/csrc/u8g2.h")
    message(FATAL_ERROR
        "u8g2 submodule is not initialized at ${U8G2_ROOT}.\n"
        "Run: git submodule update --init --recursive")
endif()

# Fusion Pixel UI font (BDF, fetched from upstream before first build)
# and build-time subset generator
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(FUSION_FONT_BDF
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/fusion-pixel-font/fusion-pixel-10px-monospaced-zh_hans.bdf"
    CACHE FILEPATH "Fusion Pixel 10px monospaced zh_hans BDF font")
if(NOT EXISTS "${FUSION_FONT_BDF}")
    message(FATAL_ERROR
        "Fusion Pixel BDF font not found at ${FUSION_FONT_BDF}.\n"
        "Run once before the first build: python tools/fetch_font.py")
endif()
set(UI_FONT_GEN_C "${CMAKE_CURRENT_BINARY_DIR}/generated/ui_font_10px.c")
add_custom_command(
    OUTPUT "${UI_FONT_GEN_C}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_ui_font.py"
            --bdf "${FUSION_FONT_BDF}"
            --u8g2 "${CMAKE_CURRENT_SOURCE_DIR}/tools/fonts/u8g2_font_6x10_tr.c"
            --strings "${CMAKE_CURRENT_SOURCE_DIR}/Src/ui_strings.c"
            --out "${UI_FONT_GEN_C}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_ui_font.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/fonts/u8g2_font_6x10_tr.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/Src/ui_strings.c"
            "${FUSION_FONT_BDF}"
    COMMENT "Generating Chinese UI font subset"
    VERBATIM)

# ---------------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------------
set(APP_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/startup/startup_py32f002xx.s"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/system_py32f0xx.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/board.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/display.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/input.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/heater.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/control.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/control_pid.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/power.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/menu.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/safety.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/ui.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/settings.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/stats.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/ui_strings.c"
    "${UI_FONT_GEN_C}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/sensors.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/py32f0xx_it.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/main.c")

set(PY32_LL_SOURCES
    "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Src/py32f0xx_ll_utils.c"
    "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Src/py32f0xx_ll_gpio.c"
    "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Src/py32f0xx_ll_adc.c"
    "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Src/py32f0xx_ll_tim.c")

set(U8G2_SOURCES
    "${U8G2_ROOT}/csrc/u8g2_setup.c"
    "${U8G2_ROOT}/csrc/u8g2_buffer.c"
    "${U8G2_ROOT}/csrc/u8g2_font.c"
    "${U8G2_ROOT}/csrc/u8g2_hvline.c"
    "${U8G2_ROOT}/csrc/u8g2_ll_hvline.c"
    "${U8G2_ROOT}/csrc/u8g2_intersection.c"
    "${U8G2_ROOT}/csrc/u8x8_setup.c"
    "${U8G2_ROOT}/csrc/u8x8_display.c"
    "${U8G2_ROOT}/csrc/u8x8_cad.c"
    "${U8G2_ROOT}/csrc/u8x8_byte.c"
    "${U8G2_ROOT}/csrc/u8x8_gpio.c"
    "${U8G2_ROOT}/csrc/u8x8_8x8.c")

set(PY32_INCLUDE_DIRS
    "${CMAKE_CURRENT_SOURCE_DIR}/Inc"
    "${CMAKE_CURRENT_SOURCE_DIR}/Src"
    "${PY32_FW_ROOT}/Drivers/PY32F0xx_HAL_Driver/Inc"
    "${PY32_FW_ROOT}/Drivers/CMSIS/Device/PY32F0xx/Include"
    "${PY32_FW_ROOT}/Drivers/CMSIS/Include"
    "${U8G2_ROOT}/csrc")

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

add_library(u8g2 STATIC ${U8G2_SOURCES})
target_include_directories(u8g2 PUBLIC "${U8G2_ROOT}/csrc")
target_compile_options(u8g2 PRIVATE
    -mcpu=${MCU_CPU}
    -mthumb
    -mfloat-abi=${MCU_FLOAT_ABI}
    -ffunction-sections
    -fdata-sections
    -fno-common
    -w
    $<$<CONFIG:Debug>:-Og;-g3>
    $<$<CONFIG:Release>:-Os;-g3>)

add_executable(${PROJECT_NAME} ${APP_SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE ${PY32_INCLUDE_DIRS})
target_compile_definitions(${PROJECT_NAME} PRIVATE
    PY32F002Ax5
    USE_FULL_LL_DRIVER)
target_link_libraries(${PROJECT_NAME} PRIVATE py32_ll u8g2)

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
# pyOCD helper targets (flash / reset / halt)
# ---------------------------------------------------------------------------
set(PYOCD_EXECUTABLE "" CACHE FILEPATH "pyOCD executable (empty: PATH, then python -m pyocd)")
set(PY32_PYOCD_PACK
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/py32/pyocd/Puya.PY32F002A_DFP.pack")
set(_PYOCD_CMD "")
if(PYOCD_EXECUTABLE)
    set(_PYOCD_CMD "${PYOCD_EXECUTABLE}")
elseif(DEFINED ENV{PYOCD_EXECUTABLE} AND EXISTS "$ENV{PYOCD_EXECUTABLE}")
    set(_PYOCD_CMD "$ENV{PYOCD_EXECUTABLE}")
else()
    find_program(_PYOCD_PROGRAM NAMES pyocd pyocd.exe)
    if(_PYOCD_PROGRAM)
        set(_PYOCD_CMD "${_PYOCD_PROGRAM}")
    else()
        execute_process(
            COMMAND ${Python3_EXECUTABLE} -m pyocd --version
            RESULT_VARIABLE _PYOCD_MODULE_RESULT
            OUTPUT_QUIET ERROR_QUIET)
        if(_PYOCD_MODULE_RESULT EQUAL 0)
            set(_PYOCD_CMD "${Python3_EXECUTABLE}" "-m" "pyocd")
        endif()
    endif()
endif()

if(_PYOCD_CMD)
    add_custom_target(flash
        COMMAND ${_PYOCD_CMD} flash -e sector -O load.post_reset=emulated
                --target py32f002ax5 --pack "${PY32_PYOCD_PACK}" -f 1000000
                "$<TARGET_FILE:${PROJECT_NAME}>"
        DEPENDS ${PROJECT_NAME}
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Flashing ${PROJECT_NAME}.elf with pyOCD")

    add_custom_target(reset
        COMMAND ${_PYOCD_CMD} reset -m emulated
                --target py32f002ax5 --pack "${PY32_PYOCD_PACK}" -f 1000000
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Resetting target with pyOCD")

    add_custom_target(halt
        COMMAND ${_PYOCD_CMD} commander
                --target py32f002ax5 --pack "${PY32_PYOCD_PACK}" -f 1000000
                -c "halt" -c "exit"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Halting target with pyOCD")
else()
    message(STATUS "pyOCD not found: flash/reset/halt targets disabled "
                   "(pip install pyocd, or pass -DPYOCD_EXECUTABLE=<path>)")
endif()

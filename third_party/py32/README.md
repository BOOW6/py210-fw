# PY32F0xx Firmware V1.5.0 (minimal subset)

Vendored minimal subset of the Puya PY32F0xx Firmware Library V1.5.0 so that
`fw` builds without the full 153 MB SDK checkout.

Only the files used by this firmware are included:

- `Drivers/CMSIS/Include/`: cmsis_gcc.h, core_cm0plus.h, core_cmFunc.h, core_cmInstr.h
- `Drivers/CMSIS/Device/PY32F0xx/Include/`: py32f002ax5.h, py32f0xx.h, system_py32f0xx.h
- `Drivers/PY32F0xx_HAL_Driver/Inc/`: LL headers for adc/bus/cortex/flash/gpio/iwdg/rcc/system/tim/utils
- `Drivers/PY32F0xx_HAL_Driver/Src/`: py32f0xx_ll_adc/gpio/tim/utils.c
- `Packs/GCC/.pack/Puya/PY32F0xx_DFP/CMSIS/SVD/py32f002axx.svd`

All files retain their original copyright/license headers from the vendor
package. To update, copy the same files from a newer vendor SDK release (or
override `-DPY32_FW_ROOT=...` at CMake configure time).

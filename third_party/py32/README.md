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

## pyOCD pack (`pyocd/`)

`pyocd/Puya.PY32F002A_DFP.pack` is a minimal CMSIS-Pack used by pyOCD for
flashing/debugging PY32F002Ax5:

- Flash algorithm `Flash/PY061xx_32.FLM` and SVD `SVD/PY32F002Axx.svd` are
  extracted from Puya's MDK DFP `Puya.PY32F0xx_DFP.1.2.6.pack` (`CMSIS/Flash/`
  and `CMSIS/SVD/`). The MDK PDSC maps PY32F002Ax5 to the 20 KB FLM variant;
  this pack uses the 32 KB variant (matching the detected 32 KB Flash on the
  C210 board, needed for the >20 KB debug image).
- The PDSC in the pack declares device `PY32F002Ax5`, 32 KB Flash at
  `0x08000000` and 3 KB SRAM at `0x20000000`; pyOCD target name is
  `py32f002ax5`.
- `fw/pyocd.yaml` points at this pack (`target_override: py32f002ax5`).

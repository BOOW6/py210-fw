# C210 正式固件（PY32F002AF15P6）

本工程是 C210 便携烙铁的正式固件工程，使用厂商
`../PY32/PY32F0xx_Firmware_V1.5.0` 的 **LL 库**（`USE_FULL_LL_DRIVER`）构建，
采用 **VS Code + CMake + Ninja + GNU Arm GCC + mcu-debug + OpenOCD**，不依赖 EIDE。

当前阶段：**Bring-up v0** —— PB0 始终关闭，仅验证：

- 24 MHz HSI（出厂校准 trim）与 SysTick 1 ms
- CH1115 OLED（PA5/PA6 软件 I2C，PB6/PF4 释放 RES#）
- 按键 PA0/PA1/PA2、振动开关 U10（PA7）
- ADC：PA3 热电偶、PA4 输入电压、通道 11 MCU 内部温度
- OLED 实时显示 VBUS、PA3 raw、估算烙铁温度、MCU 温度、按键/U10 状态

**此版本不会驱动 PB0 加热**；后续加热/闭环在单独阶段加入。

## 为什么选 LL 而不是 HAL

- PY32F002A 只有 3 KB SRAM / 32 KB Flash；当前 v0 工程仅约 1.7 KB RAM、5 KB Flash。
- 显示是软件 I2C，ADC 在 PY32F002A 上有已知的 `ADEN/CHSELR` 时序限制，
  本工程需要贴近寄存器的确定性时序。
- LL 头文件提供 CMSIS 器件定义、GPIO/RCC/ADC 等静态内联 API；只编译用到的
  `ll_utils/gpio/adc` 三个 .c，代码小、没有 HAL handle/MSP 回调层级。
- HAL 的初始化结构/回调对当前任务没有额外收益；如果后续使用复杂外设需要更高层封装，
  可以在同一工程里按需追加 HAL 模块，但 v0 保持 LL。

## 目录结构

```text
fw/
├─ Inc/                  # board/display/input/sensors/py32f0xx_it 头文件
├─ Src/                  # main.c、board.c、display.c、input.c、sensors.c、py32f0xx_it.c
├─ startup/              # 厂商 GCC 启动文件（去掉未使用的 __libc_init_array 调用）
├─ Src/system_py32f0xx.c # 厂商 CMSIS SystemInit/SystemCoreClock
├─ ld/py32f002ax5.ld     # 厂商链接脚本，FLASH 改为实际 32 KB
├─ openocd/              # cmsis-dap.cfg + 精简 py32f002a.cfg（不含解锁/烧写 C245 固件逻辑）
├─ cmake/gnu-arm-none-eabi.cmake
├─ CMakeLists.txt
├─ CMakePresets.json     # debug / release
└─ .vscode/              # settings/tasks/launch/c_cpp_properties/extensions
```

## 环境要求

- VS Code + 扩展 `mcu-debug.mcu-debug`、`ms-vscode.cpptools`、`ms-vscode.cmake-tools`
- GNU Arm GCC（CubeCLT 自带，`cmake/gnu-arm-none-eabi.cmake` 自动探测）
- CMake ≥ 3.25、Ninja
- WCH-LinkE（CMSIS-DAP） + 工作区根目录的 `PY32_Flasher_.../openocd.exe`

## 构建

```bash
cmake --preset debug
cmake --build --preset debug

cmake --preset release
cmake --build --preset release
```

产物位于 `build/debug/c210.elf/.hex/.bin/.map` 与 `build/release/...`。

## VS Code / 调试

- `Ctrl+Shift+B`：默认执行 `CMake: build (debug)`。
- `Tasks: Run Task`：可执行 configure/build/clean，以及
  `OpenOCD: flash (debug/release)`、`OpenOCD: reset/run`、`OpenOCD: halt`。
- `F5`：`Debug (OpenOCD, debug build)`，mcu-debug 会启动 OpenOCD
  （`openocd/cmsis-dap.cfg` + `openocd/py32f002a.cfg`），连接 GDB 到
  `main`，并加载厂商 `py32f002axx.svd` 供外设寄存器查看。
- metercam 原本使用 pyOCD；PY32F002A 没有内置 pyOCD target，本工程改用工作区已验证的
  OpenOCD + CMSIS-DAP 配置（reset 时用出厂 24 MHz trim 写 RCC_ICSCR）。

## 调试变量

`main.c` 中保留以下全局变量，便于在 mcu-debug Watch 中直接观察：

- `g_dbg_uptime_ms`
- `g_dbg_pa3_raw`、`g_dbg_vbus_mv`、`g_dbg_mcu_raw`
- `g_dbg_display_ok`、`g_dbg_sensor_ok`
- `g_dbg_keys`（bit0左/1中/2右，按下为1）、`g_dbg_u10_level`、`g_dbg_u10_events`

## v0 显示格式

```text
C210 BRINGUP V0
V5.06 L0M0R0U1
A0000 T23 M23
```

- 第2行：`V` 为按 75k/10k 分压换算的 VBUS；`L/M/R` 按下为1；`U` 为 PA7 实时电平
  （静止闭合到3.3V为1，振动/断开为0）。
- 第3行：`A` 为 PA3 raw（4位）；`T` 为估算烙铁温度（短路/未插头显示 `OPN`）；
  `M` 为 MCU 内部温度。

## 安全约束

- PB0 在 `board_init()` 第一段被明确配置为推挽输出低；v0 全工程没有任何置高 PB0 的代码。
- 不驱动 PB3（硬连3.3V）、PF0/PF1（硬连GND）；不修改 PA13/PA14 SWD。
- 显示 RES# 在启动后通过 PF4 模拟高阻 + PB6 输出高释放，保持 BOOT0 启动条件安全。

## v0 首次实机验证（2026-12-23）

- 烧录 `build/debug/c210.elf` 校验通过（OpenOCD + WCH-LinkE）。
- SWD 读取调试变量：
  - `g_dbg_display_ok = 1`（CH1115 ACK/初始化/刷屏全部成功）
  - `g_dbg_sensor_ok = 1`
  - `g_dbg_vbus_mv = 4850`（75k/10k 分压换算）
  - `g_dbg_mcu_raw = 912`（约 23°C）
  - `g_dbg_pa3_raw = 4074`（当时烙铁头未接触/未插头，前端开路饱和）
  - `g_dbg_keys = 0`
  - `g_dbg_u10_level = 1`（U10 常闭高电平）
- 确认 PB0 输出低（GPIOB MODER=输出、ODR bit0=0），RCC_ICSCR=0x015892fc（24 MHz trim 正确）。
- OLED 对应显示应为：
  `C210 BRINGUP V0` / `V4.85 L0M0R0U1` / `A4074 TOPN M23`。

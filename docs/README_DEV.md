# C210 正式固件（PY32F002AF15P6）

本工程是 C210 便携烙铁的正式固件工程，使用厂商
`third_party/py32/PY32F0xx_Firmware_V1.5.0`（最小子集）的 **LL 库**（`USE_FULL_LL_DRIVER`）构建，
采用 **VS Code + CMake + Ninja + GNU Arm GCC + mcu-debug + pyOCD**，不依赖 EIDE。

当前阶段：**Bring-up v2（5V 限流闭环控温）** —— PB0 上电默认关闭，未插烙铁头时禁止开启加热：

- TIM1_CH2N（PB0 AF2）20 kHz PWM（`PSC=0, ARR=1199`，`CCR2=1200-duty`），
  `BDTR.MOE` 默认关闭；PB0 空闲状态为低
- 测温与加热：**自适应控制周期 + 20 kHz 门控突发基线**：
  - 高功率模式 `100 ms` 周期（采样点脉冲起点后 `88 ms`），20 V 下 20 kHz 突发窗口 ≤75 ms（其他电压 ≤86 ms）；
  - 稳态低功率模式 `200 ms` 周期（采样点 `185 ms`），20 kHz 突发仅数毫秒，随后静默 170–180 ms；切换阈值 `12%` 进入高功率、`7%` 退回低功率（滞回）；
  - TIM16 作为 4 µs 分辨率门控定时器，窗口结束中断自动清 TIM1 `MOE` 并停计数；
  - 按充电头额定电流限制突发包络：20 V 轨额定 3.25 A（65 W max，实取 3.1 A 余量），5/9/12/15 V 轨 3 A；限流折算保守使用冷态最小电阻 2.8 Ω（不依赖未标定的热态 R(T) 上升），防止热态实际包络超限；20 V 平均占空比仍严格 ≤ `duty_cap` 热预算；
- 闭环 PID（`Src/control_pid.c`，`Src/control.c` 转发）：自适应 100/200 ms 控制周期，整数 PID，输出按 5V 满功率归一化
  （`1000` = 5V 满占空比等效功率）；默认设定 200°C，范围 50..400°C，过温保护 430°C：
  - 输出按 VBUS² 折算为实际 PWM 占空比，保持不同输入电压下环路增益/功率一致
  - 积分项在误差 ±25°C 内启用并限制在 `min(gain_max_out/4, 512)`（5V 上限仍为 250，20V 约 3.9–4.5W 积分权限，抑制宽积分窗口带来的过冲），避免 5V 末段爬升过慢和大幅过冲；默认 PID 参数 Kp=25 / Ki=100 / Kd=15
  - 20V 功率上限由栅极 470Ω 电阻功耗决定：20V 下 Q1 导通时单颗 470Ω 瞬时功耗
    `(20×235/335)²/470 ≈ 418.8mW`；原按 65°C 温升取 95.6mW 得 22.8% 占空比；
    实测 PCB+外壳散热温升未达 70°C 后，将 `RES_470_ALLOW_UW` 提高到 0805 额定 125mW：
    20V 平均占空比 ≈ `125/418.8 ≈ 29.8%`（约 358/1200；100Ω 平均约 106mW）；
    新增热预算时间门控：未激活时允许 PID 请求（按 5 s 连续超预算宽限，限制激活后保持 60 s）；
    宽限期间 PID 增益基准与积分基准固定为 `base_max_out`（min(热预算, 瓦特) 折算），仅把输出限幅提升到瓦特上限，超预算按未限幅请求 `last_req_out > base_max_out` 连续累计，退出宽限时输出连续无跳变；
    限制激活期间 20 V 平均上限仍按 `duty_cap` 约束，菜单功率限幅可设 5–100 W（默认 60 W），
    实际输出始终取“470Ω 热预算上限”与“瓦特折算上限”的较小值；
    输入侧另按充电头额定限流（20 V 实取 3.1 A / 其他电压 3 A，按冷态 2.8 Ω 保守折算）。
    5V 下电阻功耗仅约 26mW/颗，允许 100% 占空比；该上限随实测 VBUS 动态计算。
  - 中键短按：开/关闭环加热（休眠时短按唤醒）
  - 右键：设定温度 +5°C；左键：-5°C；长按左右键 500ms 后每 120ms 连调
  - 左右键同时按住（≥300ms）：切换 Boost（目标 = min(设定+50°C, 400°C)，30s 后自动恢复；入菜单/休眠/关断取消）
  - 设定值修改后静置 2 s 自动写入 Flash 配置页（最后 1 页 0x08007F80，128B，CRC16），上电自动恢复；
    记录版本 v4（magic `0x43323130`）：setpoint/offset/gain/sleep_timeout_s/display_flip/power_limit_w/standby_temp_c/language/pid_kp/pid_ki/pid_kd；
    v1–v3 记录通过 CRC 校验后迁移（旧字段保留，新字段取默认：中文、PID 25/100/15）
  - 中键长按约 1 s：停止加热并进入列表式设置界面（每页 3 行，自动换页；选中行首 `>`；60s 无按键自动放弃退出）：
    - 短按中键：切到下一项；长按中键：应用并退出
    - 共 12 项 / 4 页：第1页 温度偏移/温度增益/休眠时间；第2页 待机温度/左右手/语言；
      第3页 PID比例/PID积分/PID微分（三项同页）；第4页 功率限幅/恢复默认/应用退出
    - 英文界面（`语言=EN`）：Offset/Gain/Sleep/Standby/Rotate/Language/PID Kp/PID Ki/PID Kd/Max Power/Reset/Apply，值为 Right/Left、Yes/No、EN
    - 左右键调整：OFFSET ±1°C（±50）、GAIN ±1%（80–120%）、SLEEP 30/60/120/300s、STBY 100/150/200°C、
      ROT 左=右手/右=左手、LANG 左=中文/右=EN、PID Kp ±1（1–100）、Ki ±5（0–500）、Kd ±5（0–500）、
      PWR ±5W（5–100W，默认60W；实际仍受470Ω热预算与VBUS限流）、RESET 左=否/右=是、APPLY 左=否/右=是（默认 是）
    - 编辑在 `g_edit` 工作副本上进行：ROT/OFS/GAIN/语言/PID 均不即时生效，仅在应用时调用 `apply_settings()`（含 `control_set_gains()`）并保存
    - `RESET=YES` 短按中键：直接恢复默认（中文、PID 25/100/15）、应用并保存退出；`APPLY=YES` 应用并保存退出；`APPLY=NO` 放弃并退出；长按中键任意位置=应用并退出
    - 公式为 `T = M + offset + LUT(PA3_raw) × (gain/1000)`；LUT 为 10 点表（PA3 0..4095，步长 455，线性插值），
      初始斜率 0.384°C/count（3.3V/4096÷221÷9.5µV/°C），后续标定只替换 `sensors.c` 的 `k_tip_lut_x10` 表
  - 安全与保护：
    - 未插头（PA3 开路饱和）、传感器失败、VBUS < 3.5V 或 > 22V 时拒绝/停止加热；温度 >= 430°C 立即关断；
    - 合理性监测：单周期温度跳变 >100°C/100ms 或读数越界(-50..600°C) → `SEN`（20V 冷机启动实测 100ms 内可升 33°C，
      原 30°C 阈值会误报，已放宽；PA3 残差/真实快升温均低于 100°C/100ms）；强输出持续 10s 且温升 <5°C → `NOH`；
      关断后 5s 内温升 >=10°C → `STK`（锁存并禁止加热，按键/进菜单清除）
    - 大字区故障码（3 字母）：持续条件 `SEN/OPN/OVP/LOV` 优先，跳闸 `HOT/TIM/NOH/STK` 锁存显示 5s 或到下次按键
    - 休眠/待机：加热中无按键/U10 活动达到 `sleep_timeout_s` → 待机 `SBY`（目标 min(设定, `standby_temp_c`)）；
      待机持续 5min 无活动 → `SLP` 关断加热；任意键/U10 振动唤醒回 ON 设定值
    - 连续加热 10 分钟强制关断（OFF，`TIM`），需重新按键开启
    - 非菜单状态 30s 无按键/U10 → OLED 对比度 0x48→0x10 调暗，任意键/U10/入菜单恢复 0x48
  - 功率限幅：`PWR` 为瓦特上限 5–100W（步进5W，默认60W），取“热预算（5 s 连续超预算后启用，保持 60 s）占空比上限”与
    “P = VBUS²/R_total(T)×duty ≤ 限值”的较小值；20V 轨同时受充电头 3.1A（按冷态 2.8Ω 保守折算，对应额定 3.25A/65W 留余量）突发包络限流。
  - 统计持久化（`Src/stats.c`）：Flash 页 0x08007E80/0x08007F00 乒乓写入（128B，magic `0x43323153`，seq+CRC16）；
    记录累计加热秒（u32 饱和）、8 类故障计数（u16 饱和）、启动次数（u32）、IWDG 复位次数；
    事件触发及加热中每 5 分钟写入；上电加载到 `g_stat_*`（SWD 可读）；设置页与统计页互不影响
- OLED 首屏（大字 3x）：左侧 54px 为 3x 放大温度（故障时显示 3 字母故障码，`OPN`/负数/0–999），右侧 x=58 四行：
  `ON 200`/`BST400`/`SBY150`/`SLP400`/`OFF400`、`V4.86`、`D01%`（2s 平均占空比）、`P 8.9W`（预估近期平均功率，0.1W）
  - 功率模型：`R_total(T) = 2.8Ω × (1 + 0.0006/°C × (T_tip − 25°C))`，`P = VBUS²/R_total(T) × avg_duty`；
    宏 `R_COLD_TOTAL_MILLIOHM=2800`、`R_HOT_ALPHA_MILLI_PER_C=600`（`main.c`），待外部电流表实测后收口
  - 设置菜单：中文/英文列表式 3 行/页自动分页（统一字库渲染，值右对齐），菜单项顺序/操作见上

v1 手动 PWM 与测温已在 5V 实机验证；v2 闭环参数尚待实机验证和整定。

## v1 手动 PWM 联调实测（2026-12-24，5V 限流 USB）

- 屏幕显示正确；插入烙铁头后 `TOPN` 变为 `T 21`，`T` 与 `M` 同步变化。
- USB 电流计：关闭 PWM 时 VBUS=5.03 V、电流 0.00 A；
  - 5%：0.07 A，60 s 约 85°C
  - 10%：0.16 A，60 s 约 150°C
  - 15%：0.22 A，十几秒约 200°C
  - 20%：0.28 A，十几秒约 270°C
- 占空比—电流近似线性，20% 上限已能覆盖 200°C 附近闭环并留有余量。

## Bring-up v0 验证内容（已完成）

- 24 MHz HSI（出厂校准 trim）与 SysTick 1 ms
- CH1115 OLED：PA5/PA6 软件 I2C，PB6/PF4 释放 RES#；显示渲染使用
  `third_party/u8g2` 子模块（全缓冲 + 6×10 字体），`Src/display.c` 提供
  CH1115 96×32 的 u8x8 显示驱动与 I2C 字节回调兼容层
- 按键 PA0/PA1/PA2、振动开关 U10（PA7）
- ADC：PA3 热电偶、PA4 输入电压、通道 11 MCU 内部温度
- OLED 实时显示 VBUS、PA3 raw、估算烙铁温度、MCU 温度、按键/U10 状态

## 为什么选 LL 而不是 HAL

- PY32F002A 只有 3 KB SRAM / 32 KB Flash；当前 u8g2 v0 工程约 1.8 KB RAM、9.5 KB Flash。
- 显示是软件 I2C，ADC 在 PY32F002A 上有已知的 `ADEN/CHSELR` 时序限制，
  本工程需要贴近寄存器的确定性时序。
- LL 头文件提供 CMSIS 器件定义、GPIO/RCC/ADC/TIM 等静态内联 API；只编译用到的
  `ll_utils/gpio/adc/tim` 四个 .c，代码小、没有 HAL handle/MSP 回调层级。
- HAL 的初始化结构/回调对当前任务没有额外收益；如果后续使用复杂外设需要更高层封装，
  可以在同一工程里按需追加 HAL 模块，当前阶段保持 LL。

## u8g2 子模块

- `third_party/u8g2` 是 Git submodule（`https://github.com/olikraus/u8g2.git`），用于后续 OLED 图形/字体渲染。
- 由于 C210 面板是 96×32，而 u8g2 内置 CH1115 驱动只覆盖 88×48，本工程在
  `Src/display.c` 中提供 **u8g2 兼容层**：
  - `c210_display_cb`：96×32 CH1115 显示回调（初始化/开关显示/反显/对比度/DRAW_TILE）
  - `c210_byte_cb`：u8g2 byte 回调，落到 PA5/PA6 软件 I2C（地址 0x3C）
  - 全缓冲使用 `Src/display.c` 内 384 B 静态 buffer，配合 `u8g2_cb_mirror` 保持右手视角方向
- CMake 仅编译 u8g2 核心 C 源文件；早期字体从 `csrc/u8g2_fonts.c` 抽取后移入 `tools/fonts/u8g2_font_6x10_tr.c`，
  现由 `tools/gen_ui_font.py` 生成时作为 ASCII 字形源（不再直接编译）。

## 目录结构

```text
fw/
├─ Inc/                  # board/control/display/heater/input/sensors/py32f0xx_it 头文件
├─ Src/                  # main.c、menu.c、power.c、safety.c、ui.c、board.c、control.c、control_pid.c、display.c、heater.c、input.c、sensors.c、settings.c、stats.c、py32f0xx_it.c
├─ startup/              # 厂商 GCC 启动文件（去掉未使用的 __libc_init_array 调用）
├─ Src/system_py32f0xx.c # 厂商 CMSIS SystemInit/SystemCoreClock
├─ ld/py32f002ax5.ld     # 厂商链接脚本，FLASH 改为实际 32 KB
├─ pyocd.yaml            # pyOCD 配置（target_override: py32f002ax5、pack、SWD 频率）
├─ third_party/u8g2/     # u8g2 Git submodule（来自原仓库，需初始化）
├─ third_party/py32/     # PY32F0xx Firmware V1.5.0 最小子集（入库，不再依赖外部 SDK）
├─ third_party/fusion-pixel-font/ # 首次构建前由 tools/fetch_font.py 下载（不入库）
├─ tools/                # gen_ui_font.py、fetch_font.py、swd_logger.py、fonts/u8g2_font_6x10_tr.c
├─ cmake/gnu-arm-none-eabi.cmake
├─ CMakeLists.txt
├─ CMakePresets.json     # debug / release
└─ .vscode/              # settings/tasks/launch/c_cpp_properties/extensions
```

## 环境要求与首次构建（另一台电脑）

必需：CMake ≥ 3.25、Ninja、GNU Arm GCC（CubeCLT 或官方包；`cmake/gnu-arm-none-eabi.cmake` 自动探测，
也可用 `-DARM_GNU_TOOLCHAIN_DIR=<bin>` 指定）、Python 3、Git。
可选：pyOCD（`pip install pyocd`，在 PATH 上或 `-DPYOCD_EXECUTABLE=<path>`）与 CMSIS-DAP 探针（WCH-LinkE）用于烧录/调试；
VS Code 调试另需 `mcu-debug.mcu-debug` 等扩展（见 `.vscode/extensions.json`）。

全新克隆后一次性步骤：

```bash
# 1) 获取 u8g2 子模块（来自原仓库 https://github.com/olikraus/u8g2.git）
git clone --recurse-submodules <fw-repo>
#   若克隆时未带 --recurse-submodules：
git submodule update --init --recursive

# 2) 获取最新 Fusion Pixel 10px zh_hans BDF（来自原仓库 TakWolf/fusion-pixel-font，下载到
#    third_party/fusion-pixel-font/，已 gitignore，不入库）
python tools/fetch_font.py

# 3) 配置并编译（自动生成中文字库子集；字库缺失会给出提示）
cmake --preset debug && cmake --build --preset debug
cmake --preset release && cmake --build --preset release
```

- 烧录：`cmake --build --preset debug --target flash`（需 pyOCD 在 PATH 或 `-DPYOCD_EXECUTABLE=...`；找不到时仅禁用 flash/reset/halt 目标，不影响编译）。
  目标使用仓库内最小 CMSIS pack `third_party/py32/pyocd/Puya.PY32F002A_DFP.pack`（FLM/SVD 取自 Puya MDK DFP 1.2.6，
  `PY061xx_32.FLM`，32 KB 映射）且 `-e sector` 只擦除固件扇区，保留配置页/统计页。
- 无需修改 `.vscode` 中的工具路径：`tasks.json` 通过 CMake 目标调用 pyOCD；`launch.json` 使用 PATH 中的
  `pyocd`/`arm-none-eabi-gdb`（若未在 PATH，请将工具链与 pyOCD 加入 PATH 或手动改为本机绝对路径）。
- 供应商 SDK 已以最小子集入库（`third_party/py32/`，来源 PY32F0xx Firmware V1.5.0），无需外部 SDK 目录；
  如需改用其他版本可用 `-DPY32_FW_ROOT=<path>` 覆盖。
- 其他调试点：首次烧录前确认芯片配置页位于 `0x08007F80`（`flash` 目标使用 `-e sector` 只擦除固件扇区，会保留配置页/统计页；勿整片擦除）。
- 注意：本板 SYSRESETREQ 复位可能进 PY32 BootROM（`PC=0x1fff...`）；`pyocd.yaml` 使用 `load.post_reset: emulated` 与 `reset_type: emulated`，CMake flash/reset 目标也显式传入。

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
  `pyOCD: flash (debug/release)`、`pyOCD: reset/run`、`pyOCD: halt`。
- `F5`：`Debug (pyOCD, debug build)`，mcu-debug 启动 pyOCD（target `py32f002ax5` +
  仓库内 CMSIS pack），连接 GDB 到 `main`，并加载厂商 `py32f002axx.svd` 供外设寄存器查看。
- PY32F002A 没有 pyOCD 内置 target，本仓库通过最小 CMSIS pack（`third_party/py32/pyocd/`）提供
  目标描述与 Flash 算法；本仓库不提供 OpenOCD 配置（若需 OpenOCD，请自行从 Puya 官网获取支持 PY32 的版本）。
- 只读遥测采集（不 reset/halt/erase，输出到 `captures/`，默认 100 ms 采样）：
  `python tools/swd_logger.py --elf build/release/c210.elf --duration 30`；
  可选 `--scenario <name>` 输出到 `captures/compare/`，`--symbols-only` 仅检查符号解析。

## 调试变量

`main.c` 中保留以下全局变量，便于在 mcu-debug Watch 中直接观察：

- `g_dbg_uptime_ms`
- `g_dbg_pa3_raw`、`g_dbg_vbus_mv`、`g_dbg_mcu_raw`
- `g_dbg_display_ok`、`g_dbg_sensor_ok`
- `g_dbg_keys`（bit0左/1中/2右，按下为1）、`g_dbg_u10_level`、`g_dbg_u10_events`
- `g_dbg_heater_duty`、`g_dbg_heater_on`、`g_dbg_heat_request`、`g_dbg_heat_blocks`
- `g_dbg_heat_trips`、`g_dbg_setpoint_c`、`g_dbg_tip_c`、`g_dbg_tip_c_x10`
- `g_dbg_pid_out`（按 5V 满功率归一化，1000=5V 100%等效）、`g_dbg_pid_i`、`g_dbg_poll_ms`
- `g_dbg_duty_cap`（当前 VBUS 下电阻限定的占空比计数上限，1200=100%）、`g_dbg_max_out`
- `g_dbg_temp_offset_c`、`g_dbg_temp_gain_permille`、`g_dbg_menu_mode`、`g_dbg_settings_save_ok`、`g_dbg_settings_saves`
- `g_dbg_settings_resets`、`g_dbg_sleep_timeout_s`、`g_dbg_left_hand`、`g_dbg_power_limit_w`、`g_dbg_standby_temp_c`
- `g_dbg_language`、`g_dbg_pid_kp`、`g_dbg_pid_ki`、`g_dbg_pid_kd`
- `g_dbg_standby_active`、`g_dbg_boost_active`、`g_dbg_fault_code`、`g_dbg_display_dimmed`
- `g_dbg_avg_duty_q4`、`g_dbg_power_x10`、`g_dbg_r_total_mohm`
- `g_dbg_duty_target`（目标平均占空比计数）、`g_dbg_duty_q4`（1/16 计数单位目标）
- 遥测环形缓冲（仅加热时记录，每 400 ms 一条，64 条）：`g_trace_temp_x10`、`g_trace_out`、
  `g_trace_duty`、`g_trace_i`，以及 `g_trace_idx`、`g_trace_count`

## v0 显示格式（历史）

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

- PB0 在 `board_init()` 第一段被明确配置为推挽输出低；`heater_init()` 后 `MOE=0`，只有闭环 `heater_set_duty()` 能置位 `MOE`。
- 不驱动 PB3（硬连3.3V）、PF0/PF1（硬连GND）；不修改 PA13/PA14 SWD。
- 显示 RES# 在启动后通过 PF4 模拟高阻 + PB6 输出高释放，保持 BOOT0 启动条件安全。
- 加热只由 `heater.c` 的 TIM1_CH2N 模块输出；`board_init()` 最先拉低 PB0，
  `heater_init()` 配置期间保持 PB0 低，初始化后 `MOE=0`。
- `HardFault_Handler`/`NMI_Handler` 会立即清 TIM1 `MOE`、把 PB0 强制为推挽输出低，
  防止异常时 PWM 继续输出。
- 启用独立看门狗 IWDG（LSI/32/1024，约 1s）：主循环持续喂狗，程序卡死时复位回到默认关断状态。
  同时设置 DBGMCU `APBFZ1.DBG_IWDG_STOP`，调试器 halt 内核时冻结 IWDG（halt >1s 不再复位，正常运行不变）。
- 测温前必须 `heater_suspend_for_sample()` 并等待 `HEATER_BLANKING_US`（150 µs），
  避免 PWM 开关耦合使 PA3 饱和。

## v0 首次实机验证（2026-12-23）

- 烧录 `build/debug/c210.elf` 校验通过（当时使用 OpenOCD + WCH-LinkE；现已改用 pyOCD + CMSIS pack）。
- u8g2 切换后重新烧录并运行，SWD 读取调试变量：
  - `g_dbg_display_ok = 1`（u8g2 + CH1115 兼容层 I2C ACK/初始化/刷屏成功）
  - `g_dbg_sensor_ok = 1`
  - `g_dbg_vbus_mv = 4863`（75k/10k 分压换算）
  - `g_dbg_mcu_raw = 914`（约 23°C）
  - `g_dbg_pa3_raw = 4077`（当时烙铁头未接触/未插头，前端开路饱和）
  - `g_dbg_keys = 0`
  - `g_dbg_u10_level = 1`（U10 常闭高电平）
- 构建尺寸（v0 u8g2）：debug RAM 1824 B / Flash 9220 B；release RAM 1824 B / Flash 8460 B。
  v1 加入 TIM1 加热与消隐后：debug RAM 1848 B / Flash 10892 B；release RAM 1848 B / Flash 9908 B。
  v2 加入 PID 闭环与 20V 电阻限幅后：debug RAM 1904 B / Flash 11680 B；release RAM 1904 B / Flash 10612 B。
  v3 加入抖动与遥测后：debug RAM 2432 B / Flash 12084 B；release RAM 2432 B / Flash 10956 B。
  v3.1 延长 20V 消隐并丢弃首次 PA3 转换后：debug RAM 2432 B / Flash 12108 B；release RAM 2432 B / Flash 11004 B。
  v3.2 改为 VBUS 线性消隐后：debug RAM 2432 B / Flash 12184 B；release RAM 2432 B / Flash 11056 B。
  v4 加入 HardFault 强制关断与 60s 无活动休眠后：debug RAM 2440 B / Flash 12492 B；release RAM 2440 B / Flash 11364 B。
  v4.1 加入 IWDG 后：debug RAM 2440 B / Flash 12608 B；release RAM 2440 B / Flash 11460 B。
  v5 加入温度校准/设定值掉电保存后：debug RAM 2360 B / Flash 14540 B；release RAM 2360 B / Flash 12972 B。
  v6 加入 400°C 量程、设置菜单（SLEEP/ROT/PWR/RESET）、配置页 v2（兼容 v1 迁移）与 IWDG 调试冻结：debug RAM 2376 B / Flash 15480 B；release RAM 2368 B / Flash 13904 B。
  v7 加入新首屏（3x 大字 + 右侧 4 行）、10 点温度 LUT（0.384°C/count 初始）与 R_total(T) 功率估算：debug RAM 2432 B / Flash 16284 B；release RAM 2424 B / Flash 14704 B。
  v8 设置界面改为列表式（3 行/页自动换页、工作副本 `g_edit`、APPLY YES/NO、RESET 直接恢复）：debug RAM 2440 B / Flash 16360 B；release RAM 2440 B / Flash 14824 B。
  v9 加入故障码与安全监测、待机/菜单超时、OLED 调暗、5°C 步进+连调、Boost、瓦特限幅(配置 v3)、统计持久化(`stats.c`)：debug RAM 2696 B / Flash 20048 B；release RAM 2696 B / Flash 18060 B。
  v10 中文字库/统一字库（`tools/gen_ui_font.py` 生成：ASCII 来自 u8g2 6x10、汉字来自 Fusion Pixel 10px）、设置页中英文与 PID 参数（配置 v4）：debug RAM 2728 B / Flash 21124 B；release RAM 2728 B / Flash 19180 B。
  v11 拆分 `Src/power.c`（功率/热预算数学与平均）与 `Src/menu.c`（设置列表状态机/格式化）出 `main.c`：debug RAM 2728 B / Flash 21544 B；release RAM 2728 B / Flash 19476 B（main.c 1364→约 1009 行）。
  v12 拆分 `Src/safety.c`（故障码/锁存/合理性监测）与 `Src/ui.c`（`ui_view_t` 快照渲染）出 `main.c`：debug RAM 2736 B / Flash 21680 B；release RAM 2736 B / Flash 19620 B（main.c 约 756 行）。
  v13 20V 功率优化：PID 增益按 `max_out/1000` 缩放（A1）、测量消隐死区占空比补偿（A2）、`RES_470_ALLOW_UW` 95.6mW→125mW：debug RAM 2736 B / Flash 21864 B；release RAM 2736 B / Flash 19796 B。
  v14 Flash 裁剪：字库只保留实际用到的 ASCII+汉字（133→95 字形，位图 1270→1040B），并消除全部有符号除法调用（去掉 `__divsi3`）：debug RAM 2736 B / Flash 20912 B；release RAM 2736 B / Flash 18868 B。
  v15 首屏显示温度平滑：main 增加独立于 PID/加热状态的显示 EMA（α=1/4，每 100ms，传感器无效/OPN 重置），消除 PWM 相关 ±2.5°C 原始采样抖动造成的屏幕跳动：debug RAM 2736 B / Flash 21084 B；release RAM 2736 B / Flash 19004 B。
  实机验证（20V，PCB+外壳）：室温→250°C 约 3 s，→330°C 约 5 s，小焊点回温足够快，未见明显超调/振荡。

## 中文字库与构建时子集化

- 字符串源文件：`Src/ui_strings.c` / `Inc/ui_strings.h`（中英文菜单名与值词）。
- 生成脚本：`tools/gen_ui_font.py`，由 CMake 在编译前调用（依赖 `Src/ui_strings.c`、`tools/fonts/u8g2_font_6x10_tr.c`、BDF）。
- 字库来源：ASCII 0x20–0x7E 解码自 `tools/fonts/u8g2_font_6x10_tr.c`（旧 `Src/u8g2_font_6x10_tr.c` 已移入 tools，不再编译）；非 ASCII 来自
  `third_party/fusion-pixel-font/fusion-pixel-10px-monospaced-zh_hans.bdf`（首次构建前由 `python tools/fetch_font.py` 从原仓库
  TakWolf/fusion-pixel-font 最新 release 下载，目录已 gitignore；也可用 CMake 变量 `FUSION_FONT_BDF` 指向其他 BDF）。
- 输出：`build/<preset>/generated/ui_font_10px.c`（当前 95 字形 = 57 ASCII + 38 汉字，1040B 位图）；`display.c` 用该表渲染所有文本与 3x 大字温度，程序仅使用这一套字库。
- 子集规则：只取 `ui_strings.c` 字符串字面量中的字符 + 注释 `ui-generated-chars:` 中的动态 ASCII（见 `ui_strings.c` 头部）；新增动态字符需同步该注释。
- 改字后只需重新编译；若引入新汉字，脚本会自动从 BDF 提取。
- 确认 PB0 输出低，RCC_ICSCR=0x015892fc（24 MHz trim 正确）。
- OLED 对应显示应为：
  `C210 BRINGUP V0` / `V4.86 L0M0R0U1` / `A4077 TOPN M23`。

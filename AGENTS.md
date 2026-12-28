# AGENTS.md — C210 固件仓库工作指南

本文件面向在本仓库工作的开发者与 AI agent。项目背景、硬件网表、实测数据与更细的历史记录见
[`docs/README_DEV.md`](docs/README_DEV.md)。

## 项目概述

- 目标：C210 便携烙铁正式固件，MCU **PY32F002AF15P6**（Cortex-M0+，TSSOP20，实际 3 KB RAM / 32 KB Flash）。
- 全裸机单主循环，无 RTOS；使用厂商 **LL 库**（`USE_FULL_LL_DRIVER`），只编译 utils/gpio/adc/tim 四个 .c。
- 显示：0.54" CH1115 96×32 OLED，PA5/PA6 软件 I2C；统一像素字库由构建脚本生成（见下）。
- 交互：PA0 左 / PA1 中 / PA2 右三键 + PA7 振动开关 U10；中键长按进设置。
- 加热：PB0（TIM1_CH2N，20 kHz）经 Q1 驱动 AON7401 P-MOS；ADC PA3 热电偶（8551S 增益 221）、PA4 VBUS。
- 当前尺寸：debug RAM 2760 B / Flash 22328 B；release RAM 2760 B / Flash 20120 B。

## ⛔ 硬性安全约束（任何改动都不得违反）

1. **加热默认关断**：`board_init()` 最先拉低 PB0；`heater_init()` 后 `BDTR.MOE=0`；只有 `heater_start_burst()`
   能置位 MOE；`HardFault_Handler`/`NMI_Handler` 必须清 MOE 并把 PB0 强制推挽低。
2. **引脚约束**：禁止把 PB3 驱动为低（硬连 3.3 V）、禁止把 PF0/PF1 驱动为高（硬连 GND）、不动 PA13/PA14 SWD。
   PB6/PF4 共享 BOOT0/CH1115 RES#：PF4 保持高阻，PB6 推挽高释放。
3. **20 V 功率上限不可擅改**：当前 0805 470 Ω 热预算按单只平均 125 mW（`RES_470_ALLOW_UW`
   in `power.c`，20 V 平均占空比约 30%，约 358/1200；100 Ω 约 106 mW）计算；
   允许连续超预算宽限 **5 s**（PID 请求占空比持续超过热预算触发），限制激活后保持 **60 s**（用户授权，依据 470Ω/100Ω 功耗核算与温升假设，5 s 宽限属短时超额定）。
   不得自行退回保守值、扩大宽限/保持时间或继续提高热预算；再提高前必须重新核算 470 Ω/100 Ω 功耗、实测最高温升并先向用户说明假设。
   瓦特限幅 `power_limit_w`（菜单可设 5–100 W，默认 60 W）只能取“热预算上限”与“瓦特折算上限”的较小值；
   20 V 轨输入突发包络电流按充电头额定 3.25 A（65 W max，实取 3.1 A 留余量并按冷态 2.8 Ω 保守折算）限制，5/9/12/15 V 按 3 A 限制（20 kHz 局部占空比限流）。
4. **保护阈值**：未插头 `pa3_raw > 3800`（OPN）、VBUS 加热窗口 3.5–22 V、`T >= 430°C` 立即关断、
   连续加热 10 分钟强制关断；传感器失败/跳变、强输出无温升、关断后升温的检测见 `main.c`，
   不得删除或放宽到失效。
5. **Flash 布局不可占用**：设置页在 `0x08007F80`（128 B，`settings.c`）；统计页在 `0x08007E80`、`0x08007F00`
   （`stats.c`）；链接脚本有 `ASSERT` 防止代码越界；`flash` 目标使用 `-e sector` 只擦除固件扇区，会保留配置页/统计页，
   整片擦除会恢复默认。
6. **烧录只通过 pyOCD + 仓库内 CMSIS pack**：使用 `pyocd.yaml` / `third_party/py32/pyocd/Puya.PY32F002A_DFP.pack`
   （目标 `py32f002ax5`，FLM 取自 Puya MDK DFP 1.2.6，32 KB 映射），`flash` 目标带 `-e sector`
   只擦除固件扇区，保留配置页/统计页；**禁止 `pyocd erase --chip`**（会恢复默认设置并清空统计）；
   禁止使用来源不明的解锁/一键烧录工具或其他型号固件。本仓库不提供 OpenOCD 配置，也不将 OpenOCD
   作为支持路径（如用户坚持使用，需自行从 Puya 官网获取支持 PY32 的版本并自行配置）。

## 构建 / 首次配置 / 烧录

```bash
# 首次（另一台机器）：
git clone --recurse-submodules <repo>      # 或 git submodule update --init --recursive
python tools/fetch_font.py                 # 从上游下载 Fusion Pixel BDF（gitignored）
# 日常构建：
cmake --preset debug && cmake --build --preset debug       # build/debug/c210.elf/.hex/.bin/.map
cmake --preset release && cmake --build --preset release
cmake --build --preset debug --target flash                # pyOCD 烧录（也可 release）

# 或直接（仓库根的 pyocd.yaml 已配置 target/pack/frequency/reset）：
# pyocd flash -e sector build/debug/c210.elf
```

- 依赖：CMake ≥3.25、Ninja、GNU Arm GCC（`cmake/gnu-arm-none-eabi.cmake` 自动探测，可用
  `-DARM_GNU_TOOLCHAIN_DIR=` 指定）、Python 3；烧录需 `pyocd`（`pip install pyocd`，PATH 中、环境变量
  `PYOCD_EXECUTABLE` 或 `-DPYOCD_EXECUTABLE=`；缺失时仅禁用 flash/reset/halt 目标，不影响编译）。
- 烧录目标使用 `third_party/py32/pyocd/Puya.PY32F002A_DFP.pack`（`-e sector`，保留配置/统计页）；
  该最小 pack 的 Flash 算法/SVD 来自 Puya MDK DFP 1.2.6（`CMSIS/Flash/PY061xx_32.FLM`，32 KB Flash 映射）。
- 本板 SYSRESETREQ 会进 PY32 BootROM（`PC=0x1fff...`）；`pyocd.yaml` 已设 `load.post_reset: emulated` 与
  `reset_type: emulated`，CMake flash/reset 目标也显式传入 emulated reset，确保烧录/复位后从 Flash 启动。
- PY32 SDK 最小子集已入库 `third_party/py32/PY32F0xx_Firmware_V1.5.0/`（`-DPY32_FW_ROOT=` 可覆盖）；
  u8g2 为上游 submodule；Fusion BDF 不入库，由 `tools/fetch_font.py` 下载到
  `third_party/fusion-pixel-font/`（`-DFUSION_FONT_BDF=` 可覆盖）。
- `.vscode/tasks.json` 通过 CMake 目标 flash/reset/halt 调用 pyOCD；`launch.json` 使用 pyOCD（`targetId: py32f002ax5`、
  `cmsisPack` 指向仓库内 pack）及 PATH 中的 `pyocd`/`arm-none-eabi-gdb`。
- **没有自动化测试**。验证方式 = debug/release 构建通过（无警告）+ SWD 读遥测变量 + 用户实机反馈。

## 字库生成（统一字库）

- 所有 UI 字符串在 `Src/ui_strings.c`（中英文菜单名与值词，`UI_MENU_ITEM_COUNT=12`）；
  新增/修改字符串后直接重新编译，CMake 自定义命令会重跑 `tools/gen_ui_font.py`。
  脚本只提取该文件字符串字面量里出现的字符 + 注释 `ui-generated-chars:` 中列出的动态字符
  （数字/符号/单位/状态与故障码字母/菜单标记）；若在 `ui.c/menu.c/safety.c` 中用到了新的
  动态 ASCII 字符，务必同步加入该注释，否则该字形不会生成（渲染时会跳过）。
- 生成规则：ASCII `0x20–0x7E` 解码自 `tools/fonts/u8g2_font_6x10_tr.c`（覆盖 Fusion 的 ASCII）；
  非 ASCII 从 `third_party/fusion-pixel-font/fusion-pixel-10px-monospaced-zh_hans.bdf` 提取。
  输出 `build/<preset>/generated/ui_font_10px.c`（当前 95 字形 = 57 ASCII + 38 汉字，1040 B 位图）。
- `display.c` 用生成的 `ui_font_glyphs/ui_font_bitmap` 统一渲染：`display_draw_ui_text/width`、
  `display_draw_text`、`display_draw_text_x3`（3× 大字）；不再调用 u8g2 字体绘制。
  行高 10 px；汉字墨迹 9 px（步进 10 px），ASCII 墨迹 7 px（步进 6 px）。
- 旧 `Src/u8g2_font_6x10_tr.c` 已移至 `tools/fonts/` 仅作脚本输入，不参与编译；不要引入第二套字库。

## 架构与关键实现

- `Src/board.c`：24 MHz HSI、GPIO 安全初始化、SysTick 1 ms、IWDG（LSI/32/1024 ≈1 s）、
  DBGMCU `APBFZ1.DBG_IWDG_STOP`（调试 halt 时冻结 IWDG，正常运行不变）。
- `Src/main.c`：仅保留主循环 tick 编排、外设初始化、按键去抖/长按/连调计时、加热状态转换
  （`clear_heater_output/stop_heating/enter_sleep/start_heating`，串起 heater/control/power/stats/trace）、
  应用/保存设置事件及 `update_debug`；不再包含功率数学、菜单状态机、渲染和故障监测实现。
  - 自适应控制周期（高功率 100 ms / 稳态低功率 200 ms，目标占空比 12% 进高功率、7% 退回低功率，滞回）：
    - 高功率周期：脉冲起点后约 `88 ms` 采样（脉冲起点后开通 20 kHz 突发窗口，结束即清 MOE 并静默至采样）；
    - 稳态低功率周期：脉冲起点后约 `185 ms` 采样（20 kHz 突发仅数毫秒，采样前自然静默 170–180 ms）；
  - 控制周期内：`heater_suspend_for_sample()` → `sensors_poll()` → `safety_monitor_sensors(..., step_ms)` → PID（`control_step(..., step_ms)`）→ `safety_monitor_heating(..., step_ms)` → `power_duty_q4()` → 按实际周期/热预算及输入限流折算局部 20 kHz 占空比与 TIM16 突发时长 → `heater_start_burst()`；
  - 保留 20 V 470Ω/100Ω 热预算：20 V 平均占空比仍 ≤ `duty_cap`（30.7%）；高功率模式 20 V 突发 ≤75 ms、其他电压 ≤86 ms；5 V 因采样死区平均最大占空比约 88–93%；
  - 热预算时间门控：PID 增益缩放与积分基准固定为 `base_max_out = power_max_out(min(thermal_cap,watt_cap))`；宽限期仅将输出限幅提升到 `watt_cap` 对应最大值，`last_req_out > base_max_out` 连续累计达 `5 s` 后进入热限幅并锁存 `60 s`（退出/进入宽限时输出与增益均连续无跳变）；限制期间以 `min(thermal_cap,watt_cap)` 限制，停止加热/故障/休眠清除计数与状态；调试变量 `g_dbg_thermal_hold`、`g_dbg_thermal_over_ms`、`g_dbg_thermal_hold_s`；
  - 输入突发包络限流：20 V 轨 3.1 A（充电头额定 3.25 A/65 W max，留余量；按冷态 2.8 Ω 最小阻值折算，不依赖未标定热态 R(T)），5/9/12/15 V 轨 3 A（独立于热预算宽限，始终生效）；
  - 每 200 ms 显示刷新（含 OLED 30 s 无操作调暗 0x48→0x10，按键/U10/入菜单恢复）；
  - 状态：`ON`（`g_heat_request`，`g_standby_active=0`）→ 无活动 `sleep_timeout_s` 后 `SBY`
    （目标 = min(设定, `standby_temp_c`)）→ 5 min 无活动 `SLP`（停止加热）；任意键/U10 唤醒。
  - Boost：左右键同时按住 ≥300 ms 切换（+50°C，上限 400°C，30 s 自动恢复，入菜单/休眠/关断取消）。
  - 故障码（大字区 3 字母）：持续条件 `SEN/OPN/OVP/LOV` 优先；跳闸 `HOT/TIM/NOH/STK` 锁存 5 s
    或到下次按键。`SEN` 判据：ADC 失败、读数越界（-50..600°C）、单周期跳变 >100°C/100ms
    （**不要改回 30°C**：20 V 冷机启动实测 100 ms 内可升 33°C，会误报）；`NOH`：`out > max_out/2`
    持续 10 s 且温升 <5°C；`STK`：关断后 5 s 温升 ≥10°C（锁存并禁止加热，按键/进菜单清除）。
- `Src/safety.c/h`（已从 main 拆出）：故障码判定/锁存/显示文本（`safety_persistent_fault`、
  `safety_active_fault`、`safety_fault_text`、`safety_latch_fault/blocked`、`safety_clear_latch/faults`）、
  `safety_can_heat`/`safety_fault_blocked`，以及合理性监测状态机：`safety_monitor_sensors`（返回
  `SAFETY_TRIP_SEN/STK` 位，含传感器失败计数、量程/速率判定、关断后升温 STK 锁存；跳变阈值按 `step_ms` 折算为等价 100°C/100ms 速率）、
  `safety_monitor_heating`（强输出无温升 NOH）、`safety_monitor_reset`（清加热输出时调用）。
  锁存后停热、跳闸计数、状态转换仍由 main 编排。
- `Src/ui.c/h`（已从 main 拆出）：`ui_view_t` 只读快照（菜单状态/故障码/温度/状态枚举/显示设定值/
  VBUS/平均占空比/功率）→ `ui_render(&view)` 纯绘制（首屏 3× 大字、右侧四行、设置列表 3 行），
  不读业务全局；`build_view()` 仍在 main 负责填快照（状态枚举 `UI_STATE_OFF/ON/BOOST/STANDBY/SLEEP`）。
  首屏温度显示用 main 的独立显示 EMA（α=1/4@100ms、α=1/2@200ms，保持同等物理平滑；传感器无效/OPN 时重置，
  不影响 PID）；`g_dbg_tip_c` 仍为原始瞬时值。
- `Src/control_pid.c`（经 `Src/control.c` 转发）：整数 PID；`Kp=25, Ki=100, Kd=15` 为默认值，运行时通过 `control_set_gains()`
  从设置（菜单 PID比例/积分/微分：Kp 1–100、Ki/Kd 0–500）加载；输出按 5 V 满功率归一化（1000=100%），
  **增益按 `gain_max_out/1000` 缩放**（20V 下 P/I/D 相对可用功率保持一致，5V max_out≈1000 时行为不变），
  积分仅在 |误差|≤25°C 时累积并限幅 `min(gain_max_out/4, 512)`，带抗饱和；`control_step(ctrl, sp, temp, gain_max_out, out_limit, step_ms)`
  将增益/积分基准 `gain_max_out` 与输出限幅 `out_limit` 分开（正常两者相同，热预算宽限期仅提高 `out_limit`），
  按实际控制周期（100/200 ms）对微分、积分和温度 EMA 做 dt 归一化；VBUS² 折算到实际占空比。
  有符号除法统一走 `div_s32_trunc()`（无符号除法），避免链接 `__divsi3`（省 ~468 B）。
- `Src/power.c/h`：热预算与功率数学（已从 main 拆出）：`power_r_total_milliohm`（R(T) 模型，
  `R_COLD_TOTAL_MILLIOHM=2800`、`R_HOT_ALPHA_MILLI_PER_C=600`）、`power_thermal_duty_cap`（470Ω 热预算）、
  `power_watt_duty_cap`（瓦特限幅）、`power_duty_cap`（两者取小）、`power_max_out`、`power_duty_q4`（1/16 计数目标）、2s 环形平均
  `power_avg_push/reset/avg_duty_q4/estimate_x10`；无独立消隐函数（使用 TIM16 门控突发）。
- `Src/menu.c/h`：设置列表状态机（已从 main 拆出）：`menu_enter` 复制工作副本 `g_edit`、
  `menu_adjust(dir,now)`（12 项调整/步进/范围，更新编辑副本与按键活动时间，不改生效配置）、
  `menu_short_press/long_press` 返回 `MENU_EVT_ADVANCE/APPLY/RESET_DEFAULT/DISCARD`、
  `menu_tick`（60s 超时放弃）、`menu_value_text`/`menu_item_name`、`menu_mode/index/edit`。
  目前 12 项/4 页，PID 三项同页；应用/保存由 main 按事件执行。
- `Src/sensors.c`：ADC 每次转换前禁 ADEN/重设 CHSELR（PY32F002A 限制）；每次测温丢弃第一次 PA3 后
  取 8 次平均；温度换算 `T = mcu_c + offset + LUT(pa3_raw) × gain/1000`，其中 10 点表 `k_tip_lut_x10`
  覆盖 PA3 0..4095（步长 455，线性插值），初始斜率 0.3838°C/count（3.3V/4096÷221÷9.5µV/°C）。
  后续精度标定只需替换该表；`sensors_set_calibration()` 钳位使用 `settings.h` 范围宏。
- `Src/heater.c`：TIM1_CH2N（PB0 AF2），PSC=0、ARR=1199（20 kHz），CCR2=1200-duty，MOE 总开关；TIM16 4 µs 单次门控窗口（`heater_start_burst`），`TIM16_IRQHandler` 在窗口结束时清 TIM1 MOE/计数。
- `Src/input.c`：按键低有效、U10 低脉冲事件累计；`input_set_swap_left_right()` 支持左手模式交换 PA0/PA2。
- `Src/display.c`：CH1115 96×32 软件 I2C + u8g2 缓冲/绘制；`display_set_orientation()`
  （右手 `u8g2_cb_mirror`，左手 `u8g2_cb_mirror_vertical`）、`display_set_contrast()`（0x81 命令）；
  统一字库渲染函数（见上）。旧 3x 大字“缓冲角落绘制→读回”实现已删除。
- `Src/settings.c/h`：配置页 v4，128 B，magic `0x43323130`，CRC16（覆盖前 124 B，crc 偏移 124），
  字段：`setpoint_c/offset/gain/sleep_timeout_s/display_flip/power_limit_w/standby_temp_c/language/pid_kp/ki/kd`；
  兼容 v1–v3 迁移（旧字段保留、新字段取默认：中文、PID 25/100/15、60 W、150°C）；`settings_defaults()` 供 RESET 用；`power_limit_w` 菜单上限 100 W。
- `Src/stats.c/h`：统计页 `0x08007E80`/`0x08007F00` 双页乒乓（128 B，magic `0x43323153`，seq+CRC16）；
  字段 `total_heat_s`(u32)、8 类故障计数(u16)、`boot_count`(u32)、`iwdg_reset_count`(u16)、`reset_flags`；
  所有计数饱和累加（不回绕）；事件（停止/休眠/跳闸）及加热中每 5 分钟写 Flash；上电加载到 `g_stat_*`。
- **设置界面**（`Src/menu.c` 状态机 + `main.c` 事件分派）：12 项 / 4 页 / 每页 3 行自动换页（选中行首 `>`）：
  1) 温度偏移 / 温度增益 / 休眠时间；2) 待机温度 / 左右手 / 语言；
  3) PID比例 / PID积分 / PID微分（三项同页）；4) 功率限幅 / 恢复默认 / 应用退出。
  短按中键下一项；长按中键任意位置应用并退出；60 s 无按键自动放弃退出；`APPLY` 默认“是”
  （是=应用退出，否=放弃退出）；`RESET=是` 短按直接恢复默认（中文/PID 默认）并保存退出。
  编辑都在 `g_edit` 工作副本上进行，**应用前不产生任何副作用**（ROT/校准/语言/PID 均如此）；
  `apply_settings()` 负责写入 `g_cfg` 后同步外设/传感器/显示方向/按键交换/PID。
- **首屏**：左侧 3× 大字温度/故障码（最多 3 字符）；右侧 x=58 四行：状态+目标（`ON 200`/`BST400`/
  `SBY150`/`SLP400`/`OFF400`）、VBUS（`V20.00`）、平均占空比（`D01%`）、预估功率（`P25.5W`）。
- 功率估算 `power.c`：`P = VBUS²/R_total(T) × avg_duty`，avg_duty 为 20×100 ms 环形平均（当前 100/200 ms 周期约 2–4 s 环形平均）；宏在 `power.c`。

## 调试与 gotcha

- IWDG ≈1 s 运行中；**v10 起已置 DBGMCU `DBG_IWDG_STOP`，调试 halt 不再复位**（若实测异常检查该位）。
- SWD 读变量前 `init; halt`（或直接运行态读 AHB）；若正在加热，建议先 `mww 0x40012c44 0` 清 TIM1 BDTR（MOE）。
- `g_dbg_*`/`g_trace_*`/`g_stat_*`/`g_cfg` 地址随构建变化：
  `arm-none-eabi-nm -n build/debug/c210.elf | grep g_dbg`；按变量宽度/对齐读取（`mdh`/`mdw`/`mdb`）。
- `reset run` 可能落进 PY32 BootROM（`pc=0x1fff...`）；重新 `program ... verify reset` 即可。
- 只读 SWD 采集工具 `tools/swd_logger.py`（需 `pyocd`，不 reset/halt/erase，默认输出到 `captures/`）：
  `python tools/swd_logger.py --elf build/release/c210.elf --duration 30`。
- Flash 擦写时关闭中断（`__disable_irq`）；擦写耗时几 ms，期间不要依赖时序/看门狗（调用前喂狗）。
- **RAM 很紧**：2728/3072 B（已含 1024 B 栈保留）。不要新增大缓冲区；需要时先考虑缩减 32 条遥测环。
- 更新 PID/加热/消隐后必须实测 5 V/20 V 温度曲线；温度异常先结合遥测功率-能量收支与关断后真实温度，
  排除 PA3 采样伪影再下结论。
- 温度 LUT 初始为理论值、未实测标定；功率为无电流采样的模型预估。`R_COLD_TOTAL_MILLIOHM` 等宏待实测收口。
- `g_dbg_menu_mode`：0=未开菜单，1..12=当前项；`g_dbg_fault_code` 为当前显示故障码；
  `g_dbg_language`/`g_dbg_pid_kp/ki/kd` 为生效值（菜单编辑中的值在 `g_edit`，未应用前不变）。
- 字库/字符串：不要在 `main.c` 里重新硬编码中文；统一放 `Src/ui_strings.c`（英文 ASCII 也可放该文件注释/新增词条，
  非 ASCII 会自动提取）；不要提交 `third_party/fusion-pixel-font/`（gitignore，构建前由脚本下载）。

## 约定

- C11、无浮点（M0+ 软浮点避免使用）；新增数学用整数并注意 uint32 溢出/除法精度。
- 保持现有模块边界与命名（`xxx_init/poll/set_...`）；每步小改动后先构建 debug+release，再等待实机反馈。
- 文档：行为/参数/菜单/配置/调试变量变化时同步更新 `README.md`、`docs/README_DEV.md` 与本文件。
- 提交到本仓库（`fw`）用小而有意义的提交（本仓库即 `fw` 目录）。
- 协作：使用中文、偏好精确数据（尺寸/实测值/构建状态）；涉及实物测试要停下等待用户反馈，不替用户假设结果。

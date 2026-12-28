# C210 便携烙铁固件

基于 **PY32F002AF15P6**（Cortex-M0+，3 KB RAM / 32 KB Flash）的 C210 便携烙铁自研固件。
全裸机单主循环、LL 库驱动，支持 USB-C PD（5 V / 20 V）供电、闭环 PID 控温、
96×32 OLED 中英文界面、按键 + 振动开关交互、掉电保存设置与运行统计。

> 硬件说明、实测数据与完整开发记录见 [`docs/README_DEV.md`](docs/README_DEV.md)；
> 面向开发/AI agent 的工作指南见 [`AGENTS.md`](AGENTS.md)。

## 功能特性

- **闭环控温**：自适应控制周期（高功率 100 ms / 稳态低功率 200 ms，7%/12% 滞回切换）整数 PID（默认 Kp=25 / Ki=100 / Kd=15，菜单可调），
  设定范围 50–400 °C；输出按 5 V 满功率归一化并按基础可用输出 `base_max_out = power_max_out(min(thermal,watt))` 自动缩放增益（热预算宽限期仅提升输出限幅、不改增益），按 `VBUS²` 折算实际占空比；`control_step(..., step_ms)` 对微分/积分/温度 EMA 做 dt 归一化。
- **20 kHz 门控加热 PWM**：TIM1_CH2N（PB0，20 kHz 载波）上电默认关断，`BDTR.MOE` 为总开关；每周期仅开头通过 TIM16（4 µs 分辨率）开启一段 PWM 突发窗口，窗口结束中断自动清 MOE，之后保持 0 V 到采样。
- **供电轨限流与 20 V 热预算**：按 20 V 充电头额定 3.25 A（65 W max，突发包络取 3.1 A 留充电头/LDO 余量并按冷态 2.8 Ω 保守折算）、5/9/12/15 V 额定 3 A 限制 20 kHz 局部占空比（等效突发包络电流）；20 V 栅极 470 Ω 电阻热预算（单只 0805 平均 ≤125 mW，20 V 平均占空比约 30%）保持不变；当 PID 请求持续超过热预算达 **5 s** 后才启用热限幅，激活后保持 **60 s**；叠加 5–100 W 瓦特限幅（默认 60 W，可手动设到 100 W；实际输出仍受热预算、突发窗口与充电头限流约束）。
- **测温与校准**：8551S 热电偶前端（增益 221）+ 内部温度传感器冷端补偿；
  10 点温度查找表（初始 0.384 °C/count 理论斜率），菜单提供 ±50 °C 偏移与 80–120% 增益校准。
- **抗 20 V 采样饱和**：实测 20 V 停热后 PA3/8551S 残余恢复尾 τ≈50 ms；高功率模式周期末保留短静默，稳态低功率模式突发仅几毫秒后静默 170–180 ms 再采样；丢弃首次 PA3 转换后 8 次平均。
- **中英文界面**：统一像素字库（ASCII 来自 u8g2 6x10，中文来自 Fusion Pixel 10px，
  构建时按字符串源文件自动子集生成，共 95 字形（按实际用到的字符自动裁剪））；菜单支持中文/EN 切换。
- **首屏**：左侧 3× 放大温度（大字），右侧显示状态+设定温度、VBUS、平均占空比、
  预估平均功率（`P = VBUS² / R_total(T) × avg_duty`，2 s 滑动平均）。
- **列表式设置页**（3 行/页、4 页 12 项）：温度偏移、温度增益、休眠时间、待机温度、
  左右手模式、语言、PID 比例/积分/微分（同页）、功率限幅、恢复默认、应用退出；
  支持左右键长按连调与 60 s 无操作超时自动放弃。
- **交互**：主界面左右键 ±5 °C 调设定值（长按连调）；左右键同时按住 ≥300 ms 切换
  Boost（+50 °C 上限 400 °C，持续 30 s）；中键短按开/关加热，长按进设置；
  振动开关 U10 可唤醒休眠。
- **状态管理**：`ON → SBY（待机温度 100/150/200 °C）→ SLP（停止加热）` 两级休眠，
  无活动时间可配（30/60/120/300 s），任意键/U10 振动唤醒；连续加热 10 分钟强制关断。
- **故障保护与故障码**：未插头 `OPN`、传感器失败/异常跳变 `SEN`、欠压 `LOV`、
  过压 `OVP`、过温 `HOT`（≥430 °C）、超时 `TIM`、强输出无温升 `NOH`、
  关断后异常升温 `STK`；大字区直接显示 3 字母故障码。
- **系统安全**：HardFault/NMI 强制清 MOE 并拉低 PB0；IWDG 约 1 s 看门狗；
  OLED 30 s 无操作自动调暗对比度防烧屏；DBGMCU 在调试 halt 时冻结 IWDG。
- **掉电保存**：设置存 Flash 最后一页 `0x08007F80`（128 B，CRC16，v4，兼容 v1–v3 迁移）；
  运行统计（累计加热秒、8 类故障计数、启动次数、IWDG 复位次数）存前两页
  `0x08007E80/0x08007F00`，双页乒乓 + 饱和计数。

## 硬件概览

| 项目 | 规格 |
|---|---|
| MCU | PY32F002AF15P6（Cortex-M0+，TSSOP20，3 KB RAM / 32 KB Flash，24 MHz HSI） |
| 显示 | 0.54 英寸 CH1115 OLED，96×32，PA5/PA6 软件 I2C，PB6/PF4 复位 |
| 按键 | PA0 左 / PA1 中 / PA2 右（低有效，内部上拉） |
| 振动开关 | U10 → PA7（常闭到 3.3 V，内部下拉，低脉冲计振动事件） |
| 热电偶 | 8551S 同相放大（增益 221）→ PA3（ADC3） |
| VBUS 采样 | 75 kΩ / 10 kΩ 分压 → PA4（ADC4） |
| 加热驱动 | PB0（TIM1_CH2N，AF2）→ Q1 → AON7401 P-MOS，高有效 |
| 供电 | USB-C + CH224K（5 V / 20 V PD），7533 LDO 提供 3.3 V |

> 详细引脚、栅极电阻热预算推导、AFE 网络与实测记录见 `docs/README_DEV.md`。

## 界面预览

```text
首屏（右侧示例）                   设置页（示例）
┌───────────────┬─────────┐       ┌────────────────────────┐
│        200    │ ON 200  │       │>温度偏移           +00C│
│  （3× 大字）   │ V20.00  │       │ 温度增益           100%│
│               │ D22%    │       │ 休眠时间            60S│
│               │ P25.5W  │       ├────────────────────────┤
└───────────────┴─────────┘       │>PID比例              25│
                                   │ PID积分             100│
                                   │ PID微分              15│
                                   └────────────────────────┘
```

英文界面：`Offset / Gain / Sleep / Standby / Rotate / Language / PID Kp / PID Ki / PID Kd / Max Power / Reset / Apply`。

## 快速开始

### 环境要求

- CMake ≥ 3.25、Ninja、GNU Arm GCC（`cmake/gnu-arm-none-eabi.cmake` 自动探测，
  可用 `-DARM_GNU_TOOLCHAIN_DIR=<bin>` 或环境变量指定）
- Python 3（构建时生成中文子集字库）
- Git（用于克隆 u8g2 子模块，来源：<https://github.com/olikraus/u8g2.git>）
- 烧录/调试：`pyocd`（`pip install pyocd`，在 PATH 中或 `-DPYOCD_EXECUTABLE=<path>`）+ CMSIS-DAP 探针（如 WCH-LinkE）
- 可选：若坚持使用 OpenOCD，请自行从 Puya 官网获取支持 PY32 的定制版 OpenOCD 并自行准备配置（本仓库不提供 OpenOCD 配置，上游/xpack OpenOCD 不含 PY32 flash 驱动）
- 可选：VS Code + `mcu-debug.mcu-debug` / `ms-vscode.cpptools` / `ms-vscode.cmake-tools`

### 首次构建

```bash
# 1) 克隆并初始化子模块（u8g2 直接取自上游仓库）
git clone --recurse-submodules <本仓库地址>
# 如已普通克隆：
git submodule update --init --recursive

# 2) 从上游 release 下载 Fusion Pixel 10px 中文字体（不随仓库分发）
python tools/fetch_font.py

# 3) 配置并构建
cmake --preset debug && cmake --build --preset debug
cmake --preset release && cmake --build --preset release
```

产物位于 `build/debug/c210.elf/.hex/.bin/.map` 与 `build/release/...`。

### 烧录与调试

```bash
# pyOCD 在 PATH 中，或配置时传入 -DPYOCD_EXECUTABLE=<path/to/pyocd>
cmake --build --preset debug --target flash      # 编译并用 pyOCD 烧录 debug 固件
cmake --build --preset debug --target halt       # halt
cmake --build --preset debug --target reset      # reset run
```

也可直接调用 pyOCD（仓库根目录下的 `pyocd.yaml` 已配置目标/频率）：

```bash
pyocd flash -e sector -O load.post_reset=emulated -f 1000000 --target py32f002ax5 \
    --pack third_party/py32/pyocd/Puya.PY32F002A_DFP.pack build/debug/c210.elf
```

- 目标支持来自仓库内最小 CMSIS pack `third_party/py32/pyocd/Puya.PY32F002A_DFP.pack`：
  Flash 算法与 SVD 取自 Puya `Puya.PY32F0xx_DFP.1.2.6.pack`（MDK pack）中的
  `CMSIS/Flash/PY061xx_32.FLM`，pdsc 映射为 32 KB Flash。
- 本机板子的硬件/SYSRESETREQ 复位会采样共享 BOOT0 引脚并可能落入 PY32 BootROM（`PC=0x1fff...`），
  因此烧录后/复位使用 **emulated reset**（`pyocd.yaml` 已配置 `load.post_reset: emulated`、
  `reset_type: emulated`；CMake 目标也显式传入），让 CPU 从 Flash 向量表重新启动。
- `flash` 目标显式使用 `-e sector`（只擦除固件覆盖的扇区），保留 Flash 末尾的配置页与统计页；
  **不要整片擦除**（`pyocd erase --chip` 会恢复默认设置并清空统计）。
- 未找到 pyOCD 时会禁用 flash/reset/halt 目标，不影响编译。
- **OpenOCD**：本仓库不再包含 OpenOCD 配置，也不将 OpenOCD 作为支持路径。如确需 OpenOCD，请自行从
  Puya 官网获取支持 PY32 的定制版本（含 `py32f002a` flash 驱动；xpack/上游 OpenOCD 不支持）并自行编写配置。
- VS Code：`Ctrl+Shift+B` 默认构建；`Tasks: Run Task` 可选 configure/build/clean 以及
  `pyOCD: flash (debug/release)`、`pyOCD: reset/run`、`pyOCD: halt`；
  `F5` 使用 mcu-debug + pyOCD（`pyocd`、`arm-none-eabi-gdb` 需在 PATH 中）。
- 调试要点：`g_dbg_*` 遥测变量地址随构建变化，可用
  `arm-none-eabi-nm -n build/debug/c210.elf | grep g_dbg` 查看；
  固件在调试 halt 时通过 DBGMCU 冻结 IWDG（正常运行仍为约 1 s 看门狗）。

## 项目结构

```text
fw/
├─ Inc/                  # 应用头文件（board/control/display/heater/input/sensors/settings/stats 等）
├─ Src/                  # 应用源码（main.c、menu.c、power.c、safety.c、ui.c、control.c、control_pid.c、display.c、
│                        #   heater.c、sensors.c、settings.c、stats.c、input.c、board.c、ui_strings.c、py32f0xx_it.c）
├─ cmake/                # GNU Arm 工具链探测
├─ ld/py32f002ax5.ld     # 链接脚本（32 KB Flash / 3 KB RAM；统计页/配置页保护区）
├─ startup/              # 启动文件
├─ pyocd.yaml            # pyOCD 配置（目标 py32f002ax5、pack、SWD 频率）
├─ tools/
│  ├─ gen_ui_font.py     # 构建前生成统一字库子集（ASCII: u8g2 6x10；汉字: Fusion Pixel）
│  ├─ fetch_font.py      # 从上游下载 Fusion Pixel BDF（首次构建前运行一次）
│  ├─ swd_logger.py      # 只读 SWD 遥测采集脚本（需 pyocd；输出到 captures/）
│  └─ fonts/             # u8g2_font_6x10_tr.c（字库生成输入，不直接编译）
├─ third_party/
│  ├─ u8g2/              # u8g2 上游 submodule（仅编译核心 csrc；OLED 图形缓冲/绘制）
│  └─ py32/              # PY32F0xx Firmware V1.5.0 最小子集（LL 头文件/4 个 LL .c/SVD）
│     └─ pyocd/          # 最小 CMSIS-Pack（FLM 取自 Puya MDK DFP，供 pyOCD 烧录）
├─ docs/README_DEV.md    # 详细开发、实测与交接记录
├─ AGENTS.md             # 开发/AI agent 工作指南（含安全约束与调试 gotcha）
├─ CMakeLists.txt
├─ CMakePresets.json     # debug / release
└─ .vscode/              # tasks/launch/settings/c_cpp_properties/extensions
```

## 字库生成

- 所有 UI 字符串集中在 `Src/ui_strings.c`（中英文菜单名与值词）。
- 每次构建前（当字符串/脚本/字体变化时），`tools/gen_ui_font.py` 解析字符串源文件并生成
  `build/<preset>/generated/ui_font_10px.c`：
  - ASCII `0x20–0x7E`：解码自 u8g2 6×10 字库（`tools/fonts/u8g2_font_6x10_tr.c`）；
  - 非 ASCII：取自 Fusion Pixel 10px 等宽字体（`third_party/fusion-pixel-font/*.bdf`）。
- 程序最终只使用这一套字库（行高 10 px，汉字 9 px 墨迹/10 px 步进，ASCII 7 px 墨迹/6 px 等宽步进）；
  新增汉字后重新编译即可自动提取。
- 修改字号/字体：`tools/fetch_font.py` 下载的 BDF 可通过 CMake 变量 `FUSION_FONT_BDF` 替换。

## 配置与数据

- **设置页（Flash `0x08007F80`，128 B，CRC16）**：`setpoint`、`offset`、`gain`、
  `sleep_timeout_s`、`display_flip`、`power_limit_w`、`standby_temp_c`、`language`、
  `pid_kp/ki/kd`；旧版本（v1–v3）配置页自动迁移。
- **统计页（`0x08007E80` / `0x08007F00`，双页乒乓 + CRC16）**：累计加热秒（u32 饱和）、
  故障计数 8 类（u16 饱和）、启动次数、IWDG 复位次数；事件触发及加热中每 5 分钟写入。
- 调试变量 `g_dbg_*` 与遥测环 `g_trace_*` 可通过 SWD 读取；完整清单见 `docs/README_DEV.md`。

## 安全说明

- 本固件针对特定 C210 主板与散热结构编写。**20 V 功率上限（平均约 30% 占空比，对应每只
  0805 470 Ω 平均约 125 mW、100 Ω 约 106 mW）由栅极电阻热预算及 PCB/外壳散热实测确定；
  提高前必须重新核算电阻功耗并实测最高温度。**
- 硬件 PCB 存在硬连引脚约束（PB3 接 3.3 V、PF0/PF1 接 GND）：**不要将其驱动为相反电平**，
  不要占用 PA13/PA14（SWD）。
- 加热输出默认必须保持关断：`PB0` 低电平、`TIM1 BDTR.MOE=0`；异常处理（HardFault/NMI）
  必须保持该状态。
- 温度换算默认使用理论斜率，实际精度取决于烙铁头与前端误差，量产/高精度使用前请按
  `docs/README_DEV.md` 的说明进行实测标定并替换 LUT；功率为模型预估（无电流采样）。
- 这是 DIY/研究性质的固件，按现状提供；因使用、接线或硬件改动造成的损坏由使用者承担。

## 第三方组件与许可

| 组件 | 来源 | 许可 |
|---|---|---|
| u8g2 | <https://github.com/olikraus/u8g2>（submodule，从原仓库获取） | BSD 2-Clause（见 `third_party/u8g2/LICENSE`） |
| PY32F0xx Firmware V1.5.0（最小子集） | Puya Semiconductor 官方 SDK | 保留原文件版权/许可头 |
| Fusion Pixel Font 10px | <https://github.com/TakWolf/fusion-pixel-font>（首次构建前由脚本从上游下载，不随仓库分发） | SIL OFL 1.1 |
| u8g2_font_6x10 | 取自 u8g2 字库 | 见 u8g2 仓库字体许可说明 |

本工程自有源码采用 **MIT License**，详见 [`LICENSE`](LICENSE)。
第三方组件（u8g2、PY32 SDK 子集、Fusion Pixel 字体）保留其各自许可证与版权声明，见上表。

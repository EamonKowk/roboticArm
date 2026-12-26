# Hunters 机械臂电控

郭奕铭负责选型采购、扩展板设计与焊接、电控测试，与蒋智宇共享仓库。`main` 支持逐轴点动、四轴与夹爪联测，尚未接入 K230 视觉数据。

[主程序](Core/Src/main.c) · [串口控制台](axis_console.ps1) · [接线](#接线) · [蓝牙烧录](#蓝牙烧录) · [分支调试](#分支调试)

## 硬件

| 模块 | 型号与数量 |
| --- | --- |
| 主控与调试 | M144Z-M4 核心板（STM32F407ZGT6）、MiniDAP、板载 CH340 各 1 |
| 关节与夹爪 | MS42CG 步进电机 ×4、双路 D36AX1 驱动板（带风扇）×2、众灵科技 ZP10S 舵机 ×1 |
| 供电与通信 | HJ-DC12 电源模块、HC-05 蓝牙串口模块、立创庐山派 K230 与摄像头各 1 套 |
| 第二版 PCB | 自制扩展板、Type-C 母座、排母与排针、2×5 简牛座 ×2、5.1 kΩ 电阻 ×2、100 nF 电容 ×4 |
| 线材与结构 | 10 芯 IDC 排线 ×2、电机线、USB 线、底座、转台、3D 打印臂段、齿轮连杆夹爪及紧固件 |

## 接线

**先用支架托稳机械臂。断电改线，烧录时断开驱动和舵机电源。** 以下为第二版实物（扩展板 7），CN1、CN3 已旋转 180° 重焊。表中数字为焊盘号，方焊盘是 1 脚。

| 通道 | 排线 → 驱动 | STEP 脉冲 | DIR 方向 | EN 使能 |
| --- | --- | --- | --- | --- |
| M1 | CN1 → A | 3 · PC8 | 5 · PC9 | 7 · PD7 |
| M2 | CN1 → B | 4 · PC6 | 6 · PC7 | 8 · PD6 |
| M3 | CN3 → A | 3 · PF7 | 5 · PC1 | 7 · PE2 |
| M4 | CN3 → B | 4 · PF6 | 6 · PC0 | 8 · PE3 |

两座 1、2 接 GND，9、10 各自悬空（驱动侧 5V、ADC）。VIN+/− 接动力电源，A+/A−、B+/B− 各接一组电机线圈。

| 接口 | 接法 |
| --- | --- |
| HJ-DC12 | USB 1 → 核心板，USB 2 → P1。两路共地，板上 5 V 分开走线。电脑经 USB_UART 供电时断开 USB 1 |
| P1 供电 | Type-C 的 VBUS 接舵机 5 V，GND 和外壳接地，CC1、CC2 各经 5.1 kΩ 接地 |
| H1 舵机 | 1 信号 → PA6（TIM3_CH1），2 → 舵机 5 V，3 → GND |
| U2 蓝牙 | 2 RXD ← PB10，3 TXD → PB11，4 GND，5 接核心板 5 V（带稳压底板），1、6 悬空 |
| MiniDAP / SWD | SWDIO → PA13，SWCLK → PA14，GND → GND，复位线接 NRST（可选） |
| CH340 / USART1 | PA9（TX）→ CH340 RX，PA10（RX）← CH340 TX。电脑接 USB_UART，115200 8N1 |

<details>
<summary>核心板排母 H2、H3 焊盘速查（未列脚不接）</summary>

- H2 的 1 接地，2、4 接 3.3 V，21/22 对应 PF6/PF7。
- H3 的 1、3 接核心板 5 V，2、4 接地。11/12 对应 PE3/PE2，15/16 对应 PC0/PC1，28/29 对应 PB10/PB11，33 接 PA6，39/40 对应 PC9/PC8，47/48 对应 PD7/PD6，49/50 对应 PC7/PC6。

</details>

## 蓝牙烧录

日常用 MiniDAP。HC-05 通过 USART3 连接 [STM32 系统引导程序](https://www.st.com/resource/en/application_note/an2606-introduction-to-system-memory-boot-mode-stmicroelectronics.pdf#page=170)，无需应用代码。

1. 首次配置时，断开主控，用 3.3 V 逻辑电平的 USB 转串口交叉接 TX/RX 并共地。KEY 拉高后上电，以 **38400 8N1、CR+LF** 逐行发送。

~~~text
AT
AT+ROLE=0
AT+UART=9600,0,2
AT+UART?
~~~

2. 确认返回 `9600,0,2`，断电退出 AT 模式，接回 U2。设 **BOOT0=1、BOOT1（PB2）=0**，上电复位。Windows 配对后选蓝牙**传出**串口。
3. 将 STM32CubeProgrammer CLI 加入 PATH，在工程根目录用 PowerShell 编译 `main` 并烧录。替换 `COM5`，任一步失败即停止。

~~~powershell
cmake --preset Debug
cmake --build --preset Debug --target roboticArm --clean-first
STM32_Programmer_CLI.exe -c port=COM5 br=9600 P=EVEN -w ".\build\Debug\roboticArm.elf" -v
~~~

校验成功后断电，将 **BOOT0 恢复为 0** 再上电。蓝牙烧录使用 USART3 **9600 8E1**，运行控制台使用 CH340。

## 分支调试

每次切换分支后重新编译、烧录，脚本与固件用同一分支。自动动作版本仅限脱载台架。夹爪单测时断开步进驱动和排线。

| 分支 | 用途与操作 |
| --- | --- |
| [`main`](https://github.com/EamonKowk/roboticArm/tree/main) | 现板四轴与夹爪。`.\axis_console.ps1` 中选 1～4，按 A，用左右键点动。空格等 `STOP`，按 T 后 5 秒内按 Y。每轴每程 200 脉冲，夹爪同步开合 |
| [`minidap-flash-test`](https://github.com/EamonKowk/roboticArm/tree/minidap-flash-test) | 用 MiniDAP 烧录，在调试器中观察 `flash_test_heartbeat` 每 500 ms 加 1 |
| [`test/servo-pwm-pa6`](https://github.com/EamonKowk/roboticArm/tree/test/servo-pwm-pa6) | 空载看 PA6 自动输出 50 Hz PWM，脉宽每秒切换 1500 → 1300 → 1500 → 1700 µs |
| [`test/stepper-d36a`](https://github.com/EamonKowk/roboticArm/tree/test/stepper-d36a) | 双电机台架。上电约 1 秒后自动依次测试 A、B、双机，每程 200 脉冲 |
| [`test/gripper-calibration`](https://github.com/EamonKowk/roboticArm/tree/test/gripper-calibration) | 独立标定。**只烧录 `gripper_cal` 目标**，运行 `.\calibration\gripper_console.ps1`。默认目标会自动运行四轴 |
| [`test/gripper`](https://github.com/EamonKowk/roboticArm/tree/test/gripper) | 夹爪单测。`.\gripper_console.ps1`，操作同标定版 |
| [`test/axis-id`](https://github.com/EamonKowk/roboticArm/tree/test/axis-id) | 逐轴识别。运行 `.\axis_console.ps1`，选 1～4，按 A 后用 ←/→ 发单脉冲，`?` 查 `pos` |
| [`maint`](https://github.com/EamonKowk/roboticArm/tree/maint) | 队友的夹爪测试。PA6 上电自动在 1500 与 1000 µs 间渐变，用 CH340 看 `RAMP`、`CLAMP` 日志 |
| [`feature/actioncalculationjiang`](https://github.com/EamonKowk/roboticArm/tree/feature/actioncalculationjiang) | 队友的视觉帧与逆解原型。断开执行器，3.3 V 串口接 PD8（TX）、PD9（RX），收发交叉共地。9600 8N1 发 `#bad$` 查 `ERR:FRAME`。与 U2 引脚不同，未合入主程序 |

**夹爪标定**　两个 gripper 分支均按 A 启动，↑/↓ 微调 2 µs，←/→ 调 10 µs，O/G 标记张开和夹持，X 停 PWM。

**四轴测试**　旧双机版和 `test/axis-id` 的 A/B 顺序与现板相反。现板用 `main`，先核对行程。`?` 查询的 `pos` 只计脉冲，不能自动回零。空格或 X 停步后仍带电。支架承重后，按空格等 `STOP`，15 秒内按 R，再于 5 秒内按 Y，确认 `FREE`。

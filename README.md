# Hunters 机械臂 · 四轴识别（main）

目标是确定 M1～M4 分别带动哪个关节，并记录每个关节的正方向。使用工程原有的 `roboticArm` 编译目标，入口在 `Core/Src/main.c`。本版不发舵机 PWM，不循环转动，不自动回零。复位后四路 EN 都为低电平。

**版本提醒**　当前 `main` 上电不产生步进脉冲。旧版四轴程序（提交 `2819837` 及其对应的构建产物）会自动往复运动。切换分支后请重新构建并确认串口显示 `AXIS1` 后再开驱动电源。夹爪单测保留在 `test/gripper`。

## 接线对照

从扩展板 CN1、CN3 顺着排线找驱动板。面对风扇，红色拨码朝上，电机座在下，按板上 Motor A、Motor B 丝印辨认。A+、A−、B+、B− 是一台电机的两组线圈。

| 通道 | 排线 | 驱动板插座 | STEP | DIR | EN |
| --- | --- | --- | --- | --- | --- |
| M1 | CN1 | Motor A | PC6 | PC7 | PD6 |
| M2 | CN1 | Motor B | PC8 | PC9 | PD7 |
| M3 | CN3 | Motor A | PF6 | PC0 | PE3 |
| M4 | CN3 | Motor B | PF7 | PC1 | PE2 |

## 准备和烧录

1. 固定底座，夹爪空载。用可靠的支架或吊带托住大臂、前臂，给试探方向留少量余量，避免硬顶。让人在机械臂下落和扫动范围以外操作，确保随时能切断驱动电源。不要用手托住关节试机。
2. 断开两块 D36A 的动力电源，确认放电后再检查电机插头和排线。断开 H1 舵机和 P1 舵机电源。不带电插拔电机或改变拨码。核对两板供电、电流档位与电机额定值。保持 STM32 与驱动板共地。
3. 在原工程根目录打开 PowerShell，确认第一行输出为 `main`，再依次执行后两行。也可以在 CLion 中重新加载 CMake 并构建 Debug 下的 `roboticArm`。若构建出错，请勿使用旧 ELF 烧录。

~~~powershell
git branch --show-current
cmake --preset Debug
cmake --build --preset Debug --target roboticArm
~~~

4. 只给主控和 MiniDAP 供电。保持驱动动力电源断开，使用已验证的 SWD 接法，烧录后确认校验成功。

~~~powershell
openocd -f .\mini-hsdap.cfg -c "program build/Debug/roboticArm.elf verify reset exit"
~~~

5. 核心板用 USB_UART 数据线连接电脑并单路供电。确认 CH340 对应的 COM 号，退出占用串口的软件。保持动力电源断开，启动控制台。用 Windows PowerShell 5.1 或 pwsh 的交互窗口。

~~~powershell
.\axis_console.ps1
~~~

复位后应显示以下初始状态。没有收到 AXIS1 回应、显示 GRIP 或 en 不全为 0 时，都不要开驱动电源。确认支撑、位置、负载和线缆后再接通 D36A 动力电源。先让 MCU 正常运行，避免使能线悬空。测试中不要复位、打断点、拔主控 USB 或重新下载。

~~~text
AXIS1 STATUS sel=0 arm=0 en=0000 pos=0,0,0,0 left=0
~~~

## 识别 M1，然后逐个换轴

在底座、肩、肘、腕每个转动副两侧分别贴对齐的细标线。观察哪一对标线发生相对转动。肩关节转动时前臂也随之移动，重点看关节两侧的相对位置。可将手机固定在侧面录像，别把手伸进机构内。

1. 按 **1**。显示 SELECT、sel=1。只选通道，尚未使能。
2. 按 **A**，看到 ARMED、arm=1。首次使能可能出现小幅吸合，先观察并等半秒。若出现下坠、卡住或异常振动，停止测试。
3. 点一次 **→**，等 DONE。第一次应显示 pos=1,0,0,0。观察哪道标线移动，记下方向。太小时先检查能否安全继续，间隔至少半秒单击同一方向，先累积至 4 个脉冲。切勿长按或在无响应时不断加大。
4. 只在反方向有余量时，用相同次数的 **←** 退回，比较标线和 pos。计数回到 0 不保证实物回到原位置。按空格等 STOP。若有两个关节同时相对转动、异响、过热或标线无法复原，先停下检查。
5. 按 **2、3、4** 依次重复，每次都要重新按 A。记录到 `axis_map.csv`。关节可填底座回转、肩部大臂、肘部小臂、腕部夹爪架。正向指按 → 后的实际动作，例如从上向下看顺时针、抬高、下压。遇到耦合运动如实记录，暂不假定一一对应。

| 按键或状态 | 含义 |
| --- | --- |
| 1～4 | 选择通道并取消上一次点动授权。其他已使能轴保持通电 |
| A | 仅使能当前通道并允许点动。不主动发 STEP，电机仍可能吸合 |
| → / ← | 正 / 负一个脉冲。正方向为 DIR 高 |
| ↑ / ↓ | 正 / 负指定角度，仅在已设置换算参数时开放 |
| ? | 查询状态。en 的四位和 pos 的四项均按 M1～M4 排列 |
| 空格或 X | 停止后续脉冲并取消选轴，保持已有 EN。软件停止存在通信延迟 |
| Esc | 请求停步后退出，驱动继续通电。请勿放置无人看管 |
| 空格，等 STOP，再按 R 和 Y | 先确认支架独立承重。STOP 后 15 秒内按 R，5 秒内按 Y，主动释放全部驱动。看到 FREE 和 en=0000 才算成功 |
| WAIT / BUSY | 操作间隔太短或前一次未结束。没有排队 |
| RANGE | 超出单轴净指令偏移 ±16 脉冲，本次未执行。这只是软件限制，无法防止机构提前碰撞 |
| IDLE / LOCKED / FAULT | 15 秒未点动会取消授权。检查状态和接线后重新选轴并按 A。串口异常时先停止测试 |

结束时先独立支撑好全部关节，再释放驱动、关闭动力电源，最后关闭主控供电。电源切断或 MCU 复位会失去保持力。故障或失联时不要依赖键盘急停。一次最多 8 脉冲，正常步频约 25 Hz。软件只知道发了多少个 STEP，无法检测驱动欠压、失步、碰撞或滑落。

## 按角度点动

红色拨码 1～3 为 MS1～MS3，4～6 为电流档。分别确认两块板的细分和各关节传动比。未确认前使用左右键即可。每圈脉冲数按关节计算。

- 每关节一圈的脉冲数 = 360 / 电机整步角 × 细分数 × 电机转数与关节转数之比。
- 仅示例，四轴都是 1.8°、16 细分、直连时，每圈 3200 个脉冲。单脉冲理论转角 0.1125°，四脉冲 0.45°。换算后程序显示理论转角，受机械回差和负载影响，实际位移可能不同。
- 依 M1 到 M4 的顺序填入四个脉冲数，不明的轴填 0 禁止其角度点动。下例只有在上述条件全部成立时适用。

~~~powershell
.\axis_console.ps1 -PulsesPerRev 3200,3200,3200,3200 -Degrees 0.45
~~~

上下键的脉冲数按最接近的整数取整。若结果低于 1 或高于 8，脚本拒绝发送。不要专门转一整圈来试参数。

## 下一阶段再设置复位姿态

识别完成后先记录每个关节的物理标线、期望复位姿态、初始方向和限位。此版未接入编码器反馈或原点检测。每次复位计数自动清零，断电、手动挪动、释放使能或失步后均不能把计数当作真实坐标。要做可靠的断电后回零，需建立可重复的物理基准或接入适用的位置反馈。

## 电脑端自测

用电脑原生 GCC 运行，不连接开发板。

~~~powershell
New-Item -ItemType Directory -Force -Path build | Out-Null
gcc -std=c11 -Wall -Wextra -Werror -pedantic -ICore/Inc Core/Src/axis_id.c tests/test_axis_id.c -o build/test_axis_id.exe
.\build\test_axis_id.exe
~~~

## 项目硬件

| 部件 | 型号 |
| --- | --- |
| 主控 | STM32F407ZGT6 |
| 步进电机 | MS42CG × 4 |
| 驱动模块 | D36AX1 × 2 |
| 舵机 | 众灵科技 ZP10S |
| 电源模块 | HJ-DC12 |
| 摄像头 | 立创庐山派 K230 |

## 原工程蓝牙烧录备忘

本次识别使用 MiniDAP 烧录和 CH340 串口控制。以下保留原项目的蓝牙下载命令，仅适用于已经配置好串口引导程序和蓝牙连接的场景。烧录期间保持驱动电源断开。按电脑实际情况替换示例中的 COM 端口。

~~~powershell
$cli = (Get-Command STM32_Programmer_CLI.exe -ErrorAction SilentlyContinue).Source
if (-not $cli) {
    $cli = Get-ChildItem 'D:\Program Files\ST' -Recurse -Filter STM32_Programmer_CLI.exe -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty FullName
}
$cli

& $cli -c port=COM5 br=9600 P=EVEN
& $cli -c port=COM5 br=9600 P=EVEN -w ".\build\Debug\roboticArm.elf" -v
~~~

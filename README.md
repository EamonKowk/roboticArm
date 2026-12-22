# 夹爪单测 · test/gripper

本分支使用原工程的 `roboticArm` 目标。入口在 `Core/Src/main.c`，调节逻辑在 `Core/Src/grip_control.c`，脉宽范围和超时在 `Core/Inc/grip_control.h`。四轴 STEP、DIR 和 EN 保持低电平。复位后 PA6 不发舵机脉冲，直到手动启用。

## 烧录前

- 固定底座并用支架托住大臂和前臂。让手和线缆远离粉色齿轮、连杆和爪尖。
- 先全部断电，断开两块 D36A 的电源及 CN1、CN3 排线。整个测试不接步进驱动。烧录和第一次串口检查时，H1 舵机和扩展板 P1 均保持断开。
- 务必确认当前分支是 `test/gripper`。原 `main` 分支的同名固件会自动运行四轴和舵机。切换分支后重新构建再烧录。

## 编译和运行

在 CLion 重新加载 CMake，构建 Debug 下的 `roboticArm`，再使用 MiniDAP 和 OpenOCD 下载到 STM32F407ZGT6。也可以在当前分支的工程根目录依次执行以下命令，构建成功后再执行烧录命令。

~~~powershell
git branch --show-current
cmake --preset Debug
cmake --build --preset Debug --target roboticArm
openocd -f .\mini-hsdap.cfg -c "program build/Debug/roboticArm.elf verify reset exit"
~~~

校验通过后，用 USB 数据线接核心板的 CH340 串口。在交互式 Windows PowerShell 窗口执行以下命令，按提示输入实际 COM 端口。

~~~powershell
.\gripper_console.ps1
~~~

首次应收到 `GRIP OFF us=1500 open=0 grasp=0`。没有回复时检查 CH340、数据线、端口是否被占用以及 PA9/PA10 的串口跳线。按 Esc 退出，断电后接 H1 的 S、5、G。核心板由 USB_UART 单路供电，P1 使用已测通的舵机 5 V 支路，地线相连。重启脚本，确认显示 OFF。

## 操作

首次按 A 会立即给出 1500 µs。若装配时没定过中位，先让舵盘与齿轮脱开，固定舵机后再按 A 定中。停发脉冲并断电，保持轴的位置，装回传动件并给两侧留足行程。

| 按键 | 串口指令 | 功能 |
| --- | --- | --- |
| A | ARM | 启用 PWM，同一次上电内再次启用沿用上次目标 |
| ↓ / ↑ | `<` / `>` | 减 / 加 2 µs，试方向和微调 |
| ← / → | `-` / `+` | 减 / 加 10 µs，远离物块和限位时使用 |
| O / G | O / G | 记录当前张开值 OPEN / 夹持值 GRASP，不移动 |
| ? | ? | 查询状态和记录 |
| 空格或 X | X | 停发 PWM |
| Esc | X | 请求停发 PWM 并退出脚本 |

也可单独使用串口助手，设为 115200、8N1、无流控、文本加 CRLF，关闭定时发送。间隔至少 200 ms，每次点一下并等夹爪停稳。距启用或有效移动满 15 秒，程序停发脉冲，查询和记录不会延长计时。停发 PWM 无法保证立即释放或断电。持续嗡鸣、卡住、跳齿或发热时立即切断 P1。

## 记录开度

1. 将标准物块稳定放在桌面上。对于高 70 mm、中间球面直径 50 mm 的标准件，可先把爪面中心对准离桌面约 35 mm 的位置。
2. 试出脉宽增大时的开合方向。先试爪口最窄处 55–60 mm，确认物块进出不刮碰后按 O。
3. 接近物块后每次调 2 µs，找到轻拉不滑、打印件没有明显弯曲的最小夹紧量，按 G。按反方向键退回张开值。桌面重复 3–5 次，暂不悬空提起物块。
4. 记下 OPEN 和 GRASP 的微秒数。复位或掉电会清空记录。1300–1700 µs 是试验窗口，机械限位可能更早，行程不足时先断电检查舵盘角度和齿轮啮合。

## 在电脑上测试指令逻辑

有本机 GCC 时可在工程根目录执行以下命令，不需要连接开发板。

~~~powershell
New-Item -ItemType Directory -Force -Path build | Out-Null
gcc -std=c11 -Wall -Wextra -Werror -pedantic -ICore/Inc Core/Src/grip_control.c tests/test_grip.c -o build/test_grip.exe
.\build\test_grip.exe
~~~

---

## Hunters末期考核机械臂
#### 材料列表
单片机: STM32F407ZGT6  
步进电机: MS42CG * 4  
电机驱动模块: D36AX1 * 2  
舵机: 众灵科技ZP10S * 1  
电源模块: HJ-DC12 * 1  
摄像头: 立创庐山派K230 * 1

#### 蓝牙烧录
打开 STM32_Programmer_CLI.exe(修改为自己的路径):  
`$cli = (Get-Command STM32_Programmer_CLI.exe -ErrorAction SilentlyContinue).Source
if (-not $cli) {
    $cli = Get-ChildItem 'D:\Program Files\ST' -Recurse -Filter STM32_Programmer_CLI.exe -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty FullName
}
$cli`

测试传出串口(视情况修改COM串口):  
`& $cli -c port=COM5 br=9600 P=EVEN`

烧录命令:  
`& $cli -c port=COM5 br=9600 P=EVEN -w ".\build\Debug\roboticArm.elf" -v`
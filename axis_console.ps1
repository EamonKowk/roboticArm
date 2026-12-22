# 在交互式 Windows PowerShell 5.1 或 pwsh 中运行。连接和选轴都不发步进脉冲。
param(
    [string]$Port,
    [ValidateCount(4,4)][double[]]$PulsesPerRev,
    [ValidateRange(0.000001,360.0)][double]$Degrees
)
$ErrorActionPreference = 'Stop'
$angles = $PSBoundParameters.ContainsKey('Degrees') -and $PSBoundParameters.ContainsKey('PulsesPerRev')
foreach ($p in $PulsesPerRev) {
    if ($p -lt 0 -or [double]::IsNaN($p) -or [double]::IsInfinity($p)) {
        throw '每圈脉冲数应为非负有限值，未知轴填 0。'
    }
}
function Get-AxisAngleCommand([int]$Axis, [int]$Sign) {
    if (!$angles -or $PulsesPerRev[$Axis - 1] -le 0) {
        Write-Host '角度点动需指定 -Degrees 和四轴 -PulsesPerRev，当前轴每圈脉冲数须已确认。'
        return
    }
    $p = $PulsesPerRev[$Axis - 1]
    $n = [Math]::Round($Degrees * $p / 360.0, [MidpointRounding]::AwayFromZero)
    if ($n -lt 1 -or $n -gt 8) {
        Write-Host "折算为 $n 个脉冲，超出每次 1 至 8 个的范围，未发送。"
        return
    }
    Write-Host ('M{0} 拟发送 {1} 个脉冲，理论转角 {2:+0.######;-0.######;0}°' -f $Axis, ($Sign * $n), ($Sign * $n * 360.0 / $p))
    if ($Sign -gt 0) { return "+$n" }
    return "-$n"
}

if ([Console]::IsInputRedirected) { throw '请在交互式 PowerShell 终端中运行。' }
if (!$Port) {
    $ports = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
    if (!$ports) { throw '没有串口，请检查 CH340 数据线。' }
    Write-Host "可用串口 $($ports -join ', ')"
    $Port = Read-Host '请输入 CH340 端口（例如 COM7）'
}
$Port = $Port.Trim().ToUpperInvariant()
if ($Port -notmatch '^COM[1-9][0-9]*$') { throw '请输入完整端口名，例如 COM7。' }

# 每次抬键后才允许下一次点动，同时丢弃等待应答时的输入。
if (!('AxisKeyRelease' -as [type])) {
    Add-Type -TypeDefinition @'
using System.Runtime.InteropServices;
public static class AxisKeyRelease {
    [DllImport("user32.dll")]
    private static extern short GetAsyncKeyState(int key);
    public static bool Released(int key) { return GetAsyncKeyState(key) >= 0; }
}
'@
}

$serial = [System.IO.Ports.SerialPort]::new($Port, 115200, 'None', 8, 'One')
$serial.Handshake = 'None'
$serial.DtrEnable = $false
$serial.RtsEnable = $false
$serial.NewLine = "`n"
$serial.WriteTimeout = 200
$held = @{}
$expectedMap = 'AXISMAP CN1=SWAP_CHANNELS CN3=SWAP_CHANNELS TEST=RUN4'
$mapSeen = $false
$linked = $ready = $manualStop = $canRelease = $false
$confirmUntil = $moveAfter = 0
$confirmAction = ''
$cycling = $false
$nextPing = $lastPong = 0
$buffer = ''
$waiting = 'STATUS'
$retried = $false
$clock = [Diagnostics.Stopwatch]::StartNew()
try {
    $serial.Open()
    $serial.DiscardInBuffer()
    $serial.WriteLine('?')
    $sent = $clock.ElapsedMilliseconds
    while ($true) {
        $buffer += $serial.ReadExisting()
        while (($end = $buffer.IndexOf("`n")) -ge 0) {
            $line = $buffer.Substring(0,$end).TrimEnd("`r")
            $buffer = $buffer.Substring($end + 1)
            if ($line -ceq '~') {
                if ($cycling) { $lastPong = $clock.ElapsedMilliseconds }
                continue
            }
            if ($line.StartsWith('AXISMAP ')) {
                Write-Host $line
                if ($line -cne $expectedMap) {
                    throw '固件不匹配。请保持驱动断电，确认烧录了反焊版 main，且串口标识包含 TEST=RUN4。'
                }
                $mapSeen = $true
                continue
            }
            if ($line -cnotmatch '^AXIS1 ([A-Z_]+) sel=([0-4]) arm=([01]) en=([01]{4}) pos=[+-]?\d+(,[+-]?\d+){3} left=(\d+)$') { continue }
            $eventName = $Matches[1]
            if ($eventName -eq 'STATUS') {
                if (!$mapSeen) { throw '未收到反焊版 AXISMAP。请保持驱动断电，重新构建并烧录 main。' }
                $mapSeen = $false
            }
            if (!$linked -and $eventName -ne 'STATUS') { continue }
            $sel = [int]$Matches[2]
            $armed = [int]$Matches[3]
            $left = [int]$Matches[6]
            if ($eventName -eq 'PENDING' -and $waiting -eq 'RUN') {
                if ($sel -or $armed -or $left) { throw '联动准备状态异常。' }
                $serial.Write('~')
            }
            if ($eventName -eq 'RUN' -and $waiting -eq 'RUN') {
                if ($sel -or !$armed -or $Matches[4] -ne '1111') { throw '联动状态异常。' }
                $cycling = $true
                $lastPong = $clock.ElapsedMilliseconds
                $nextPing = 0
            }
            if ($eventName -in 'FAULT','LINK_LOST','STOP','FREE','IDLE' -or !$armed) {
                $cycling = $false
            }
            if ($eventName -in 'LINK_LOST','FAULT') {
                $waiting = ''
                $confirmUntil = 0
                Write-Host '通信异常，已停步并维持输出。检查连接后按空格，等 STOP 再操作。'
            }
            Write-Host $line
            if (!$linked) {
                $linked = $true
                if ($sel -or $armed -or $left) {
                    $waiting = 'STOP'
                    $serial.WriteLine('X')
                    $sent = $clock.ElapsedMilliseconds
                    continue
                }
            }
            if ($waiting -eq 'STOP' -and ($eventName -ne 'STOP' -or $sel -or $armed -or $left)) { continue }
            if ($eventName -eq $waiting -or $eventName -in 'WAIT','RANGE','LOCKED','INVALID','FAULT') {
                $waiting = ''
            }
            if (!$ready -and !$waiting -and !$armed -and !$sel -and !$left) {
                $ready = $true
                while ([Console]::KeyAvailable) { $null = [Console]::ReadKey($true) }
                Write-Host '请用支架承重，确认安全后操作。1–4 选轴，A 使能，← / → 为 -1 / +1 脉冲，正号为 DIR 高。'
                Write-Host '四轴联动和夹爪测试请按 T，再按 Y 确认。每程 200 脉冲，循环往返。'
                if ($angles) { Write-Host "↓ / ↑ 角度点动，目标每次 $Degrees 度，按每圈脉冲数取整。" }
                Write-Host '? 查询。空格或 X 停步并取消选择，Esc 停步并退出，均保留已使能轴。'
                Write-Host '切换轴后重新按 A。使能后及每次点动后等半秒，15 秒无操作会取消授权。'
            }
            if ($eventName -eq 'ARMED') { $moveAfter = $clock.ElapsedMilliseconds + 100 }
            if ($eventName -eq 'DONE') { $moveAfter = $clock.ElapsedMilliseconds + 250 }
            if ($eventName -eq 'STOP' -and $manualStop -and !$armed -and !$sel -and !$left) {
                $manualStop = $false
                $canRelease = $true
                Write-Host '已停步。需要释放全部驱动时，先用支架稳定承重，再按 R。'
            }
        }
        if ($buffer.Length -gt 512) { throw '串口格式异常。' }
        # 断线前若有半条指令，固件会丢弃至行尾。只重试初始查询，不重发运动指令。
        if (!$linked -and !$retried -and $clock.ElapsedMilliseconds - $sent -ge 600) {
            $retried = $true
            $serial.WriteLine('?')
            $sent = $clock.ElapsedMilliseconds
        }
        if ($waiting -and $clock.ElapsedMilliseconds - $sent -gt 3000) {
            throw "未收到 $waiting 应答，请检查固件、CH340 端口和连接。"
        }
        # 一个轮询周期只接收一次按键。停止始终优先，不缓存运动指令。
        $key = ''
        $count = 0
        $stopNow = $false
        while ([Console]::KeyAvailable) {
            $k = [Console]::ReadKey($true)
            if ($k.Key -eq 'Escape') { return }
            $code = [int]$k.Key
            if ($held.ContainsKey($code)) { continue }
            $held[$code] = $true
            if ($k.Key -in 'Spacebar','X') { $stopNow = $true }
            $key = $k.Key.ToString()
            if ($k.KeyChar -eq '?') { $key = '?' }
            ++$count
        }
        foreach ($code in @($held.Keys)) {
            if ([AxisKeyRelease]::Released($code)) { $held.Remove($code) }
        }
        if ($confirmUntil -and $clock.ElapsedMilliseconds -ge $confirmUntil) {
            $confirmUntil = 0
            Write-Host '确认已超时，未执行。'
        }
        $cmd = ''
        if ($stopNow -and $linked) {
            $cycling = $false
            $manualStop = $true
            $confirmUntil = 0
            $cmd = 'X'
            $waiting = 'STOP'
        } elseif ($cycling) {
            if ($clock.ElapsedMilliseconds - $lastPong -ge 250) {
                throw '未收到联动心跳，正在请求停步。请检查串口及机械臂状态。'
            }
            if ($key -eq '?' -and !$waiting -and $clock.ElapsedMilliseconds - $nextPing -lt 30) {
                $cmd = '?'
                $waiting = 'STATUS'
            } elseif ($clock.ElapsedMilliseconds -ge $nextPing) {
                $serial.Write('~')
                $nextPing = $clock.ElapsedMilliseconds + 75
            }
        } elseif ($count -gt 1) {
            $confirmUntil = 0
        } elseif ($key -and $ready -and !$waiting -and !$left) {
            if ($confirmUntil) {
                $confirmUntil = 0
                if ($key -eq 'Y' -and !$sel -and !$armed) {
                    if ($confirmAction -eq 'RUN4') { $cmd = 'RUN4'; $waiting = 'RUN' }
                    elseif ($confirmAction -eq 'FREE') { $cmd = 'FREE'; $waiting = 'FREE' }
                } else { Write-Host '操作已取消。' }
                $confirmAction = ''
            } elseif ($key -eq 'T') {
                if ($sel -or $armed) { Write-Host '请先按空格并等待 STOP。' }
                else {
                    $confirmAction = 'RUN4'
                    $confirmUntil = $clock.ElapsedMilliseconds + 5000
                    Write-Host '确认支架、行程和夹爪净空。5 秒内按 Y 启动四轴和舵机连续往返，空格停步并保持。'
                }
            } elseif ($key -eq 'R') {
                if ($canRelease -and !$sel -and !$armed) {
                    $canRelease = $false
                    $confirmAction = 'FREE'
                    $confirmUntil = $clock.ElapsedMilliseconds + 5000
                    Write-Host '机械臂可能下落！仅在支架已承重时，5 秒内按 Y 释放四轴并关闭舵机 PWM。其他键取消。'
                } else { Write-Host '请先按空格并等待 STOP。' }
            } elseif ($key -match '^(D|NumPad)([1-4])$') {
                $cmd = "M$($Matches[2])"; $waiting = 'SELECT'
            } elseif ($key -eq 'A' -and $sel) {
                $cmd = 'A'; $waiting = 'ARMED'
            } elseif ($key -eq '?') {
                $cmd = '?'; $waiting = 'STATUS'
            } elseif ($key -like '*Arrow') {
                if (!$sel -or !$armed) { Write-Host '请先选轴并按 A。' }
                elseif ($clock.ElapsedMilliseconds -ge $moveAfter) {
                    switch ($key) {
                        'RightArrow' { $cmd = '+1' }
                        'LeftArrow'  { $cmd = '-1' }
                        'UpArrow'    { $cmd = Get-AxisAngleCommand $sel 1 }
                        'DownArrow'  { $cmd = Get-AxisAngleCommand $sel -1 }
                    }
                    if ($cmd) { $waiting = 'DONE' }
                }
            }
        }
        if ($cmd) {
            $canRelease = $false
            $serial.WriteLine($cmd)
            $sent = $clock.ElapsedMilliseconds
        }
        Start-Sleep -Milliseconds 10
    }
} finally {
    try {
        if ($linked -and $serial.IsOpen) { $serial.WriteLine('X') }
    } finally {
        $serial.Dispose()
        if ($linked) { Write-Host '已退出。先确认支架承重再断电，退出不会主动释放驱动。' }
    }
}

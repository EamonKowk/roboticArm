# Windows PowerShell 5.1 / pwsh, in an interactive Windows terminal.
param([string]$Port)

$ErrorActionPreference = 'Stop'
if ([Console]::IsInputRedirected) { throw 'Use an interactive PowerShell terminal.' }
if (-not $Port) {
    $ports = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
    if (-not $ports) { throw 'No COM ports found. Check the CH340 USB data cable.' }
    Write-Host "Available ports: $($ports -join ', ')"
    $Port = Read-Host 'CH340 port (e.g. COM4)'
}
$Port = $Port.Trim().ToUpperInvariant()
if ($Port -notmatch '^COM[1-9][0-9]*$') { throw 'Expected a port such as COM4.' }

# Console.ReadKey reports auto-repeat as new presses. Re-enable each command
# only after its key is released and queued repeat events have been drained.
if (-not ('GripperKeyRelease' -as [type])) {
    Add-Type -TypeDefinition @'
using System.Runtime.InteropServices;
public static class GripperKeyRelease {
    [DllImport("user32.dll")]
    private static extern short GetAsyncKeyState(int key);
    public static bool Released(int key) { return GetAsyncKeyState(key) >= 0; }
}
'@
}
$commands = @{
    A = 'ARM'; LeftArrow = '-'; RightArrow = '+'; UpArrow = '>'; DownArrow = '<'
    Spacebar = 'X'; X = 'X'; O = 'O'; G = 'G'
}
$held = @{}
$serial = [System.IO.Ports.SerialPort]::new($Port, 115200, 'None', 8, 'One')
$serial.DtrEnable = $false
$serial.RtsEnable = $false
$serial.Handshake = 'None'
$serial.NewLine = "`r`n"
$serial.WriteTimeout = 250
$ready = $false
try {
    $serial.Open()
    $serial.DiscardInBuffer()
    Write-Host "Checking $Port at 115200 8N1..."
    $serial.WriteLine('?')
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $buffer = ''
    while ($true) {
        $buffer += $serial.ReadExisting()
        while (($end = $buffer.IndexOf("`n")) -ge 0) {
            $line = $buffer.Substring(0, $end).TrimEnd("`r")
            $buffer = $buffer.Substring($end + 1)
            Write-Host $line
            if (-not $ready -and $line.StartsWith('GRIP ')) {
                while ([Console]::KeyAvailable) { $null = [Console]::ReadKey($true) }
                $ready = $true
                Write-Host 'A arm | Left/Right -/+10 us | Down/Up -/+2 us | O mark open | G mark grasp'
                Write-Host '? status | SPACE stop PWM | Esc stop and quit'
            }
        }
        if (-not $ready -and $timer.ElapsedMilliseconds -gt 3000) {
            throw 'No GRIP reply. Check the firmware, COM port and JP3 jumpers.'
        }
        while ([Console]::KeyAvailable) {
            $key = [Console]::ReadKey($true)
            if ($key.Key -eq 'Escape') { return }
            if (-not $ready) { continue }
            $code = [int]$key.Key
            if ($held.ContainsKey($code)) { continue }
            $cmd = $commands[$key.Key.ToString()]
            if ($key.KeyChar -eq '?') { $cmd = '?' }
            if ($cmd) {
                $held[$code] = $true
                $serial.WriteLine($cmd)
            }
        }
        foreach ($code in @($held.Keys)) {
            if ([GripperKeyRelease]::Released($code)) { $held.Remove($code) }
        }
        Start-Sleep -Milliseconds 10
    }
}
finally {
    try {
        if ($ready -and $serial.IsOpen) { $serial.WriteLine('X') }
    }
    finally { $serial.Dispose() }
}

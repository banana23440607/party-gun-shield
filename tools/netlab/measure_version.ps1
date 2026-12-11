param(
    [string]$BinDir,                 # folder with party_gun_shiled.exe and party_gun_shiled_server.exe
    [string]$Label,                  # name of this run
    [string]$OutDir,                 # where stats csv and frames go
    [int]$Bots = 4,
    [string]$Room = 'LABM',
    [switch]$Autostart,              # pass --demo-autostart N (11/02 and later)
    [string]$ClientExtra = '',       # e.g. "--server 127.0.0.1:12400" (11/12 and later)
    [double]$Loss = 0,
    [int]$Delay = 0,
    [int]$Seconds = 120,             # total run length
    [int]$CaptureClient = -1,        # client index to record frames from (-1 = none)
    [double]$CaptureFrom = 30,       # seconds after start to begin frames
    [double]$CaptureSeconds = 20,
    [double]$Fps = 15
)
# Measure one game version with the same scenario (ASCII only on purpose).
# Used to compare old builds checked out with "git worktree add --detach <dir> <commit>".
# Builds before 11/12 have no --server option: change the demo connect target in TitleScene.cpp
# (SetServerIP("127.0.0.1") -> "127.0.0.1:12400") in the worktree so the clients go through the proxy.
# LagProxy sits between the clients and the server on port 12400 and writes per-second totals.
Add-Type -AssemblyName System.Drawing
if (-not ('W10' -as [type])) { Add-Type @"
using System; using System.Runtime.InteropServices;
public static class W10 {
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
  public struct R { public int L, T, X, Y; }
}
"@ }
[void][W10]::SetProcessDpiAwarenessContext([IntPtr](-4))
$proxy = Join-Path $PSScriptRoot 'bin\LagProxy.exe'  # build.bat builds it
$runDir = Join-Path $OutDir $Label
New-Item -ItemType Directory -Force $runDir | Out-Null
Remove-Item "$runDir\*" -Recurse -Force -ErrorAction SilentlyContinue
$jpg = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object { $_.MimeType -eq 'image/jpeg' }
$ep = New-Object System.Drawing.Imaging.EncoderParameters 1
$ep.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter ([System.Drawing.Imaging.Encoder]::Quality), 88L

$procs = @(); $clients = @()
try {
    $procs += Start-Process $proxy -ArgumentList "--listen 12400 --to 127.0.0.1:12346 --delay $Delay --loss $Loss --stats `"$runDir\proxy.csv`"" -WindowStyle Minimized -PassThru
    $procs += Start-Process (Join-Path $BinDir 'party_gun_shiled_server.exe') -ArgumentList "--room $Room" -WorkingDirectory $BinDir -PassThru -WindowStyle Minimized
    Start-Sleep -Seconds 3
    for ($i = 1; $i -le $Bots; $i++) {
        $a = "--demo-bot --demo-index $i --room $Room"
        if ($Autostart) { $a += " --demo-autostart $Bots" }
        if ($ClientExtra -ne '') { $a += " $ClientExtra" }
        # the client we record frames from draws every frame (newer builds draw bot windows in the background
        # only every 3rd frame to stay light, and PrintWindow shows black for frames that were not drawn)
        if ($CaptureClient -ge 0 -and ($i - 1) -eq $CaptureClient) { $a += " --draw-every-frame" }
        $p = Start-Process (Join-Path $BinDir 'party_gun_shiled.exe') -ArgumentList $a -WorkingDirectory $BinDir -PassThru
        $procs += $p; $clients += $p
        Start-Sleep -Milliseconds 800
    }
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $n = 0
    while ($sw.Elapsed.TotalSeconds -lt $Seconds) {
        $t = $sw.Elapsed.TotalSeconds
        if ($CaptureClient -ge 0 -and $t -ge $CaptureFrom -and $t -lt ($CaptureFrom + $CaptureSeconds)) {
            $next = $CaptureFrom + ($n + 1) / $Fps
            $p = $clients[$CaptureClient]; $p.Refresh(); $h = $p.MainWindowHandle
            $r = New-Object W10+R; [void][W10]::GetClientRect($h, [ref]$r)
            if ($r.X -gt 0) {
                $bmp = New-Object System.Drawing.Bitmap $r.X, $r.Y
                $g = [System.Drawing.Graphics]::FromImage($bmp); $dc = $g.GetHdc()
                [void][W10]::PrintWindow($h, $dc, 3)
                $g.ReleaseHdc($dc); $g.Dispose()
                $bmp.Save(("{0}\f_{1:D5}.jpg" -f $runDir, $n), $jpg, $ep); $bmp.Dispose()
            }
            $n++
            while ($sw.Elapsed.TotalSeconds -lt $next) { Start-Sleep -Milliseconds 5 }
        } else {
            Start-Sleep -Milliseconds 200
        }
    }
    # server process cost over the whole run (CPU seconds, memory)
    $srv = $procs[1]; $srv.Refresh()
    $wall = $sw.Elapsed.TotalSeconds + 3
    "cpu_seconds,wall_seconds,working_set_mb,peak_working_set_mb,private_mb`n{0:F2},{1:F1},{2:F1},{3:F1},{4:F1}" -f $srv.TotalProcessorTime.TotalSeconds, $wall, ($srv.WorkingSet64/1MB), ($srv.PeakWorkingSet64/1MB), ($srv.PrivateMemorySize64/1MB) | Set-Content "$runDir\server.csv"
    "done $Label frames=$n"
}
finally {
    $procs | ForEach-Object { Stop-Process -Id $_.Id -Force -ErrorAction SilentlyContinue }
}

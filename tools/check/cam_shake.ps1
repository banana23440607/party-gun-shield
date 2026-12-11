param(
    [string]$Config = 'Release',           # どのビルドの exe を使うか(Debug / Release)
    [string]$GameExe = '',                 # ゲームの exe(空なら x64\<Config>\party_gun_shiled.exe。前後を比べる時に前の exe を渡す)
    [int]$Players = 4,                     # Bot の人数
    [int]$Seconds = 90,                    # 試合を動かす秒(全員の窓が出た時から)
    [object]$GameEnv = @{},                # ゲームに足す環境変数
    [string]$OutDir = '',                  # 記録を置く所(空なら tools\check\out\camshake_<日時>)
    [string]$AnalyzeOnly = ''              # 試合は動かさず、このフォルダの botN_cam.csv を数えるだけ
)
# カメラのガクガクを数える。
# Bot の試合を、ゲームの環境変数 PGS_CAM_LOG(試合中のカメラを毎フレーム CSV へ書く)付きで動かし、Bot ごとに数える:
#   向きの揺れ戻し … 左右(上下)に回る向きが、前のフレームと逆になった回数(どちらのフレームも 15度/秒 以上で回っている時だけ。小刻みに行ったり来たり)
#   位置の跳び     … カメラの位置の加速度が 25m/秒² を超えたフレームの数(復活などで 15m/秒 以上動いたフレームは除く)
#   回る速さの飛び … 1フレームで、回る速さ(度/秒)がどれだけ変わったかの平均(なめらかなら小さい)
# どれも 1分あたりに直して出す(Bot が動かしている間だけ)
. "$PSScriptRoot\common.ps1"

function Measure-CamLog([string]$Path)
{
    $rows = @(Get-Content $Path | ForEach-Object { $c = $_.Split(','); if ($c.Count -ge 12) { ,$c } })
    $prev = $null; $prevW = $null; $prevP = $null; $prevV = $null
    $time = 0.0; $yawRev = 0; $pitchRev = 0; $jumps = 0; $dwSum = 0.0; $dwN = 0
    foreach ($c in $rows)
    {
        $t = [double]$c[0]; $cam = @([double]$c[1], [double]$c[2], [double]$c[3]); $yaw = [double]$c[7]; $pitch = [double]$c[8]; $bot = $c[11].Trim() -eq '1'
        if ($prev -and $bot)
        {
            $dt = $t - $prev.t
            if ($dt -gt 0.001 -and $dt -lt 0.1)
            {
                $time += $dt
                $dy = $yaw - $prev.yaw; while ($dy -gt [math]::PI) { $dy -= 2 * [math]::PI }; while ($dy -lt -[math]::PI) { $dy += 2 * [math]::PI }
                $w = $dy / $dt * 180 / [math]::PI                     # 左右に回る速さ(度/秒)
                $p = ($pitch - $prev.pitch) / $dt * 180 / [math]::PI  # 上下に回る速さ(度/秒)
                $v = @((($cam[0] - $prev.cam[0]) / $dt), (($cam[1] - $prev.cam[1]) / $dt), (($cam[2] - $prev.cam[2]) / $dt))
                $speed = [math]::Sqrt($v[0] * $v[0] + $v[1] * $v[1] + $v[2] * $v[2])
                if ($null -ne $prevW)
                {
                    if ([math]::Abs($w) -gt 15 -and [math]::Abs($prevW) -gt 15 -and [math]::Sign($w) -ne [math]::Sign($prevW)) { $yawRev++ }
                    if ([math]::Abs($p) -gt 15 -and [math]::Abs($prevP) -gt 15 -and [math]::Sign($p) -ne [math]::Sign($prevP)) { $pitchRev++ }
                    $dwSum += [math]::Abs($w - $prevW); $dwN++
                }
                if ($prevV -and $speed -lt 15)
                {
                    $ax = ($v[0] - $prevV[0]) / $dt; $ay = ($v[1] - $prevV[1]) / $dt; $az = ($v[2] - $prevV[2]) / $dt
                    if ([math]::Sqrt($ax * $ax + $ay * $ay + $az * $az) -gt 25) { $jumps++ }
                }
                $prevW = $w; $prevP = $p; $prevV = if ($speed -lt 15) { $v } else { $null }
            }
        }
        else { $prevW = $null; $prevV = $null }
        $prev = @{ t = $t; cam = $cam; yaw = $yaw; pitch = $pitch }
    }
    $min = [math]::Max($time / 60.0, 0.0001)
    return [pscustomobject]@{
        Seconds = [math]::Round($time, 1)
        YawRev = [math]::Round($yawRev / $min, 1); PitchRev = [math]::Round($pitchRev / $min, 1)
        Jumps = [math]::Round($jumps / $min, 1); TurnChange = if ($dwN) { [math]::Round($dwSum / $dwN, 2) } else { 0 }
        RawYawRev = $yawRev; RawPitchRev = $pitchRev; RawJumps = $jumps
    }
}

if ($AnalyzeOnly)
{
    $OutDir = $AnalyzeOnly
}
else
{
    if (-not $GameExe) { $GameExe = Join-Path (Get-PgsBinDir $Config) 'party_gun_shiled.exe' }
    $ServerExe = Join-Path (Split-Path -Parent $GameExe) 'party_gun_shiled_server.exe'
    $OutDir = New-PgsOutDir $OutDir 'camshake'
    $GameEnv = ConvertTo-PgsEnv $GameEnv
    Write-Host "カメラのガクガクを数える: Bot $Players 人・$Seconds 秒"
    Write-Host "  ゲーム: $GameExe"
    $procs = @(); $bots = @()
    try
    {
        $started = Start-PgsServer $ServerExe 12999 '--room TEST'
        $server = $started.Process; $procs += $server
        Wait-PgsWindow $server $script:ServerWindowClass 30 | Out-Null
        for ($i = 1; $i -le $Players; $i++)
        {
            $botEnv = @{} + $GameEnv
            $botEnv['PGS_CAM_LOG'] = Join-Path $OutDir "bot${i}_cam.csv"
            $p = Start-PgsProcess $GameExe "--demo-bot --demo-index $i --demo-title 1 --demo-autostart $Players --server 127.0.0.1:$($started.Port) --draw-every-frame" $botEnv
            $procs += $p; $bots += $p
            Start-Sleep -Milliseconds 700
        }
        $k = 0
        foreach ($b in $bots) { $h = Wait-PgsWindow $b $script:GameWindowClass 60; [PgsCheck.Win]::Place($h, $k * 640, 0, 640, 360); $k++ }
        Start-Sleep -Seconds $Seconds
    }
    finally { Stop-PgsProcesses $procs }
    foreach ($b in $bots) { [void]$b.WaitForExit(10000) }
    Start-Sleep -Seconds 1
}

$all = @()
Get-ChildItem $OutDir -Filter 'bot*_cam.csv' | Sort-Object Name | ForEach-Object {
    $m = Measure-CamLog $_.FullName
    "{0}: {1} 秒 / 左右の揺れ戻し {2} 回/分 / 上下の揺れ戻し {3} 回/分 / 位置の跳び {4} 回/分 / 回る速さの飛び 平均 {5} 度/秒" -f $_.BaseName, $m.Seconds, $m.YawRev, $m.PitchRev, $m.Jumps, $m.TurnChange
    $all += $m
}
if ($all.Count -gt 0)
{
    $sec = ($all | Measure-Object Seconds -Sum).Sum; $min = [math]::Max($sec / 60.0, 0.0001)
    "合計: {0} 秒 / 左右の揺れ戻し {1:N1} 回/分 / 上下の揺れ戻し {2:N1} 回/分 / 位置の跳び {3:N1} 回/分 / 回る速さの飛び 平均 {4:N2} 度/秒" -f $sec,
        (($all | Measure-Object RawYawRev -Sum).Sum / $min), (($all | Measure-Object RawPitchRev -Sum).Sum / $min), (($all | Measure-Object RawJumps -Sum).Sum / $min),
        (($all | Measure-Object TurnChange -Average).Average)
}
Write-Host "記録: $OutDir"

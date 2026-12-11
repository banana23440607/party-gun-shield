param(
    [string]$Config = 'Debug',             # どのビルドの exe を使うか(Debug / Release)
    [string]$GameExe = '',                 # ゲームの exe(空なら x64\<Config>\party_gun_shiled.exe。前後の撮り比べで前の exe を渡す時に)
    [string]$ServerExe = '',               # サーバーの exe(空なら x64\<Config>\party_gun_shiled_server.exe)
    [string[]]$ShotSeconds = @('10,20,30,40'),   # 撮る秒(全員の窓が出た時から数える。カンマで区切る)
    [int]$Players = 2,                     # Bot の人数
    [string]$Room = 'TEST',                # 合言葉(合言葉を決めて起動したサーバーは、試合の記録を残さない)
    [int]$Port = 12999,                    # サーバーのポート(遊んでいるサーバーの 12346 とぶつからないように)。使われていれば 13000, 13001 … と次を使う
    [double]$TitleSeconds = 1,             # タイトル画面を見せる秒(--demo-title)
    [switch]$ShotServer,                   # サーバーの窓も撮る
    [string[]]$ServerTabs = @(),           # サーバーの窓で開いておくタブ details / losses / db / memory(--open-details 等。付けるとサーバーの窓も撮る)
    [object]$GameEnv = @{},                # ゲームに足す環境変数(@{ PGS_SHOW_HITBOX = '1' } か 'PGS_SHOW_HITBOX=1;PGS_HUD_PREVIEW=1')
    [string]$GameArgs = '',                # ゲームに足す起動の指定
    [switch]$FpsLog,                       # Bot ごとに PGS_FPS_LOG を取る(botN_fps.csv)
    [int]$WindowWidth = 960,               # Bot の窓をこの幅(本当の画素)に縮めて横に並べる(0 = 全画面のまま)
    [string]$OutDir = '',                  # 撮った物を置く所(空なら tools\check\out\match_<日時>)
    [string]$Label = ''                    # ファイル名の頭に付ける言葉
)
# Bot 2人の試合を撮る。
# サーバー1つ(--room TEST --port 12999)と Bot のゲームを人数分動かし、決まった秒に窓を PrintWindow で撮る。
# 撮れる物: botN_<秒>s.png(1人ずつ)・match_<秒>s.png(全員を横に並べた物)・server_<秒>s.png(-ShotServer の時)
. "$PSScriptRoot\common.ps1"

$binDir = Get-PgsBinDir $Config
if (-not $GameExe) { $GameExe = Join-Path $binDir 'party_gun_shiled.exe' }
if (-not $ServerExe) { $ServerExe = Join-Path $binDir 'party_gun_shiled_server.exe' }
$OutDir = New-PgsOutDir $OutDir 'match'
$shotTimes = @(Split-PgsList $ShotSeconds | ForEach-Object { [double]$_ } | Sort-Object)  # 引数は文字の並びの型なので、数は別の変数に入れる
$ServerTabs = @(Split-PgsList $ServerTabs)
foreach ($tab in $ServerTabs) { if ($tab -notin 'details', 'losses', 'db', 'memory') { throw "知らないタブ: $tab(details / losses / db / memory のどれか)" } }
if ($ServerTabs.Count -gt 0) { $ShotServer = $true }
$GameEnv = ConvertTo-PgsEnv $GameEnv

Write-Host "Bot の試合: $Players 人・撮る秒 $($shotTimes -join ', ')"
Write-Host "  ゲーム: $GameExe"
Write-Host "  置き場: $OutDir"

$procs = @()
$blackShots = @()
try
{
    # サーバー
    # 同じポートで別の試合が動いていると、Bot がそちらの部屋に入って一緒に切れるので、空いているポートを選んで確かめる(docs\code_guide\83)
    $serverArgs = "--room $Room" + (($ServerTabs | ForEach-Object { " --open-$_" }) -join '')
    $started = Start-PgsServer $ServerExe $Port $serverArgs
    $server = $started.Process
    $Port = $started.Port
    $procs += $server
    Write-Host "  サーバー: ポート $Port(PID $($server.Id))"
    $serverHwnd = Wait-PgsWindow $server $script:ServerWindowClass 30

    # Bot(人数がそろったら自動で試合を始める)。後ろの窓でも毎フレーム描かせる(描かなかったフレームは黒く写るため)
    $bots = @()
    for ($i = 1; $i -le $Players; $i++)
    {
        $botEnv = @{} + $GameEnv
        if ($FpsLog) { $botEnv['PGS_FPS_LOG'] = Join-Path $OutDir ("{0}bot{1}_fps.csv" -f $Label, $i) }
        $botArgs = "--demo-bot --demo-index $i --demo-title $TitleSeconds --demo-autostart $Players --server 127.0.0.1:$Port --draw-every-frame $GameArgs"
        $p = Start-PgsProcess $GameExe $botArgs.Trim() $botEnv
        $procs += $p
        $bots += $p
        Start-Sleep -Milliseconds 700
    }

    # 全員の窓が出るまで待つ(Debug ビルドは準備を終えてから窓を出すので約5秒かかる)。時計はここから数える
    $hwnds = @($bots | ForEach-Object { Wait-PgsWindow $_ $script:GameWindowClass 60 })
    $clock = [Diagnostics.Stopwatch]::StartNew()
    Write-Host ("  全員の窓が出た(Bot {0} 人)" -f $hwnds.Count)

    if ($WindowWidth -gt 0)
    {
        # 縮めて横に並べる(全画面のままだと窓どうしが重なり、ユーザーの画面も全部ふさぐため)。サーバーの窓はその下の段へ
        $h = [int]($WindowWidth * 9 / 16)
        for ($i = 0; $i -lt $hwnds.Count; $i++) { [PgsCheck.Win]::Place($hwnds[$i], $i * $WindowWidth, 0, $WindowWidth, $h) }
        if ($ShotServer) { [PgsCheck.Win]::Place($serverHwnd, 0, $h, 1280, 900) }
    }

    foreach ($sec in $shotTimes)
    {
        $waitMs = [int]($sec * 1000 - $clock.ElapsedMilliseconds)
        if ($waitMs -gt 0) { Start-Sleep -Milliseconds $waitMs }
        $name = '{0}s' -f $sec
        $files = @()
        if ($server.HasExited) { throw "サーバーが途中で終わりました" }
        if ((Get-PgsUdpOwner $Port) -ne $server.Id) { throw "ポート $Port をこちらのサーバーが持っていません(ほかの作業とぶつかった)" }
        for ($i = 0; $i -lt $hwnds.Count; $i++)
        {
            if ($bots[$i].HasExited) { throw "Bot $($i + 1) が途中で終わりました" }
            $file = Join-Path $OutDir ("{0}bot{1}_{2}.png" -f $Label, ($i + 1), $name)
            if (Save-PgsShot $hwnds[$i] $file) { $blackShots += $file }
            $files += $file
        }
        Join-PgsImages $files ($files | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) }) (Join-Path $OutDir ("{0}match_{1}.png" -f $Label, $name))
        if ($ShotServer)
        {
            $file = Join-Path $OutDir ("{0}server_{1}.png" -f $Label, $name)
            if (Save-PgsShot $serverHwnd $file) { $blackShots += $file }
        }
        Write-Host "  撮った: $name"
    }
}
finally
{
    Stop-PgsProcesses $procs   # 自分で起動した物だけを止める
}

if ($blackShots.Count -gt 0)
{
    # PrintWindow の都合でたまに真っ黒に撮れる(docs\code_guide\06 で確かめた)。ゲームの不具合とは限らない
    Write-Host "  撮り直しても真っ黒だった物: $($blackShots.Count) 枚" -ForegroundColor Yellow
    $blackShots | ForEach-Object { Write-Host "    $_" }
}
Write-Host "できた: $OutDir"

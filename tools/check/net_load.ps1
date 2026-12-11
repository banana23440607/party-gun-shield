param(
    [string[]]$Players = @('2,4,8'),       # 測る人数(カンマで区切る)。人数ごとにサーバーを起動し直して1回ずつ測る
    [int]$Seconds = 60,                    # 試合が始まってから測る秒(長くしすぎない。1回1〜2分)
    [string]$Config = 'Release',           # どのビルドの exe を使うか(Release / Debug)
    [int]$Port = 13100,                    # サーバーのポート(ほかの作業の 12999 とぶつからないよう 13100 から。使われていれば次)
    [string]$Room = 'TEST',                # 合言葉(合言葉を決めて起動したサーバーは試合の記録を残さない)
    [int]$DelayMs = 0,                     # 擬似遅延: Bot ごとに LagProxy を挟み、片道この時間遅らせる(0 で、ゆらぎ・ロスも 0 なら挟まない)
    [int]$JitterMs = 0,                    # 擬似遅延: ゆらぎ(±ミリ秒)
    [double]$LossPercent = 0,              # 擬似遅延: 捨てる割合(%)
    [int]$WindowWidth = 480,               # Bot の窓をこの幅に縮めて並べる(8人でも画面に収まるよう小さめ)
    [int]$MatchWaitSeconds = 90,           # 試合が始まるまで待つ上限(秒)
    [string]$OutDir = '',                  # 置き場(空なら tools\check\out\netload_<日時>)
    [string]$Label = ''                    # まとめの表に出す名前(空なら「p人数」)
)
# 通信量とサーバーの負荷を、人数ごとに測る(発表資料の実測データ。docs\measurements・docs\code_guide\97)。
# 手元のサーバーを --measure-csv 付きで起動し(1秒に1行、人数・CPU・周回の処理時間・メモリ・通信量を種類ごとに書く)、
# Bot を人数分つないで試合を自動で始め、試合中の $Seconds 秒の平均をまとめる。
# できる物(人数ごとのフォルダ): server.csv(サーバーの1秒ごとの記録)・server.log・botN_fps.csv・proxyN.csv(擬似遅延の時)
# まとめ: summary.csv(1回1行)・kinds.csv(受け取った合図の種類ごとの内訳)
. "$PSScriptRoot\common.ps1"

$binDir = Get-PgsBinDir $Config
$GameExe = Join-Path $binDir 'party_gun_shiled.exe'
$ServerExe = Join-Path $binDir 'party_gun_shiled_server.exe'
$ProxyExe = Join-Path $script:RepoRoot 'tools\netlab\bin\LagProxy.exe'
$OutDir = New-PgsOutDir $OutDir 'netload'
$counts = @(Split-PgsList $Players | ForEach-Object { [int]$_ })
$useProxy = ($DelayMs -gt 0 -or $JitterMs -gt 0 -or $LossPercent -gt 0)
if ($useProxy -and -not (Test-Path $ProxyExe)) { throw "LagProxy がありません: $ProxyExe(先に tools\netlab\build.bat)" }

# 数の列を平均・最大にする(Import-Csv は文字で返すので数にする)
function Get-Avg($rows, [string]$col) { if (@($rows).Count -eq 0) { return 0.0 }; return (@($rows) | ForEach-Object { [double]$_.$col } | Measure-Object -Average).Average }
function Get-Max($rows, [string]$col) { if (@($rows).Count -eq 0) { return 0.0 }; return (@($rows) | ForEach-Object { [double]$_.$col } | Measure-Object -Maximum).Maximum }
function Get-Min($rows, [string]$col) { if (@($rows).Count -eq 0) { return 0.0 }; return (@($rows) | ForEach-Object { [double]$_.$col } | Measure-Object -Minimum).Minimum }

# ほかのプロセスが書いている(書いていた)ファイルを、書く側を妨げない開き方で読んで行に分ける
function Read-SharedLines([string]$path)
{
    $fs = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite')
    try { return @((New-Object IO.StreamReader $fs).ReadToEnd() -split "`r?`n" | Where-Object { $_ }) } finally { $fs.Dispose() }
}
function Read-SharedCsv([string]$path) { return @(Read-SharedLines $path | ConvertFrom-Csv) }

# CSV の最後の行(書きかけの行は飛ばす)。無ければ $null
function Get-LastRow([string]$path)
{
    if (-not (Test-Path $path)) { return $null }
    # サーバーが書いている最中のファイルなので、書く側を妨げない開き方で読む
    $lines = @(Read-SharedLines $path)
    if ($lines.Count -lt 2) { return $null }
    $rows = @($lines[0], $lines[-1]) | ConvertFrom-Csv
    return $rows[-1]
}

# 空いている UDP のポートを探す(LagProxy の待ち受け用)
function Find-FreePort([int]$from)
{
    for ($p = $from; $p -lt $from + 200; $p++) { if ((Get-PgsUdpOwner $p) -eq 0) { return $p } }
    throw "空いているポートが見つかりません($from から)"
}

Write-Host "通信量とサーバーの負荷を測る: 人数 $($counts -join ', ')・試合中 $Seconds 秒"
if ($useProxy) { Write-Host "  擬似遅延: 片道 $DelayMs ms ± $JitterMs ms・ロス $LossPercent %" }
Write-Host "  置き場: $OutDir"

$summaryPath = Join-Path $OutDir 'summary.csv'
$kindsPath = Join-Path $OutDir 'kinds.csv'
foreach ($n in $counts)
{
    $name = if ($Label) { "$Label-p$n" } else { "p$n" }
    $dir = Join-Path $OutDir $name
    New-Item -ItemType Directory -Force $dir | Out-Null
    $csv = Join-Path $dir 'server.csv'
    $procs = @()
    $note = ''
    try
    {
        # サーバー(空いているポートを選び、本当にこのサーバーが持っているか確かめる。docs\code_guide\83)
        $started = Start-PgsServer $ServerExe $Port "--room $Room --measure-csv `"$csv`" --log-file `"$(Join-Path $dir 'server.log')`""
        $server = $started.Process
        $serverPort = $started.Port
        $procs += $server
        Write-Host "[$name] サーバー: ポート $serverPort(PID $($server.Id))"

        # Bot(人数がそろったら自動で試合を始める)。擬似遅延の時は、Bot ごとに LagProxy を挟む
        $bots = @()
        $nextProxyPort = $serverPort + 100
        for ($i = 1; $i -le $n; $i++)
        {
            $target = "127.0.0.1:$serverPort"
            if ($useProxy)
            {
                $listen = Find-FreePort $nextProxyPort
                $nextProxyPort = $listen + 1
                $proxyArgs = "--listen $listen --to 127.0.0.1:$serverPort --delay $DelayMs --jitter $JitterMs --loss $LossPercent --stats `"$(Join-Path $dir "proxy$i.csv")`""
                $procs += Start-PgsProcess $ProxyExe $proxyArgs
                $target = "127.0.0.1:$listen"
            }
            $botEnv = @{ PGS_FPS_LOG = (Join-Path $dir "bot${i}_fps.csv") }
            $p = Start-PgsProcess $GameExe "--demo-bot --demo-index $i --demo-title 1 --demo-autostart $n --server $target" $botEnv
            $procs += $p
            $bots += $p
            Start-Sleep -Milliseconds 700
        }

        # 窓が出たら小さくして並べる(1段に4つ)
        $hwnds = @($bots | ForEach-Object { Wait-PgsWindow $_ $script:GameWindowClass 60 })
        $h = [int]($WindowWidth * 9 / 16)
        for ($i = 0; $i -lt $hwnds.Count; $i++) { [PgsCheck.Win]::Place($hwnds[$i], ($i % 4) * $WindowWidth, [math]::Floor($i / 4) * $h, $WindowWidth, $h) }

        # 試合が始まるまで待つ(サーバーの記録の in_match が 1 になる)
        $wait = [Diagnostics.Stopwatch]::StartNew()
        while ($true)
        {
            $last = Get-LastRow $csv
            if ($last -and [int]$last.in_match -eq 1) { break }
            if ($server.HasExited) { throw 'サーバーが途中で終わりました' }
            if ($wait.Elapsed.TotalSeconds -gt $MatchWaitSeconds) { throw "$MatchWaitSeconds 秒待っても試合が始まりませんでした" }
            Start-Sleep -Milliseconds 500
        }
        $matchStart = [double]$last.t_s
        Write-Host "[$name] 試合が始まった(サーバーの時刻 $matchStart 秒)。$Seconds 秒測る"

        # 測る間、全員が動いているかを見る
        $clock = [Diagnostics.Stopwatch]::StartNew()
        while ($clock.Elapsed.TotalSeconds -lt $Seconds + 2)
        {
            if ($server.HasExited) { throw 'サーバーが途中で終わりました' }
            $dead = @($bots | Where-Object { $_.HasExited })
            if ($dead.Count -gt 0) { $note = "Bot $($dead.Count) 人が途中で終わった"; break }
            Start-Sleep -Milliseconds 1000
        }
    }
    finally
    {
        Stop-PgsProcesses $procs   # 自分で起動した物だけを止める
        # 止めた直後はまだファイルを持っていることがある(4人の回で、Bot の FPS の記録が「使われています」で読めなかった)。終わるまで待つ
        foreach ($p in $procs) { if ($p) { [void]$p.WaitForExit(10000) } }
    }

    # ---- まとめ ----
    # 試合が始まって3秒後から $Seconds 秒(始まりの読み込み・入場の揺れを除く)
    $all = @(Read-SharedCsv $csv)
    $rows = @($all | Where-Object { [int]$_.in_match -eq 1 -and [double]$_.t_s -ge $matchStart + 3 -and [double]$_.t_s -lt $matchStart + 3 + $Seconds })
    $minPlayers = Get-Min $rows 'players'
    $endedEarly = @($all | Where-Object { [double]$_.t_s -ge $matchStart -and [int]$_.in_match -eq 0 }).Count -gt 0
    if ($minPlayers -lt $n) { $note += " 測る間に人数が $minPlayers 人まで減った" }
    if ($endedEarly) { $note += ' 測る間に試合が終わった' }

    # Bot の FPS(1秒あたりの update の回数。クライアントは毎フレーム、変化があれば状態を送るので、送る回数の上限になる)
    $fps = @()
    for ($i = 1; $i -le $n; $i++)
    {
        $f = Join-Path $dir "bot${i}_fps.csv"
        if (Test-Path $f) { $fps += @(Read-SharedCsv $f | Select-Object -Last ([math]::Max(5, $Seconds - 5))) }
    }

    $wireOut = Get-Avg $rows 'wire_out_B'; $wireIn = Get-Avg $rows 'wire_in_B'
    $outPk = Get-Avg $rows 'wire_out_pk'; $inPk = Get-Avg $rows 'wire_in_pk'
    $summary = [pscustomobject]@{
        label              = $name
        players            = $n
        rows               = $rows.Count
        delay_ms           = $DelayMs
        jitter_ms          = $JitterMs
        loss_pct           = $LossPercent
        min_players        = $minPlayers
        cpu_pct_avg        = [math]::Round((Get-Avg $rows 'cpu_pct'), 2)
        cpu_pct_max        = [math]::Round((Get-Max $rows 'cpu_pct'), 1)
        loop_ms_avg        = [math]::Round((Get-Avg $rows 'loop_ms_avg'), 4)
        loop_ms_max        = [math]::Round((Get-Max $rows 'loop_ms_max'), 3)
        loops_per_s        = [math]::Round((Get-Avg $rows 'loops'), 0)
        mem_mb_max         = [math]::Round((Get-Max $rows 'mem_mb'), 1)
        private_mb_max     = [math]::Round((Get-Max $rows 'private_mb'), 1)
        srv_out_KBps       = [math]::Round($wireOut / 1024, 2)
        srv_in_KBps        = [math]::Round($wireIn / 1024, 2)
        srv_out_pkps       = [math]::Round($outPk, 1)
        srv_in_pkps        = [math]::Round($inPk, 1)
        per_down_KBps      = [math]::Round($wireOut / 1024 / $n, 2)   # 1人あたり受信(サーバーから届く量)
        per_up_KBps        = [math]::Round($wireIn / 1024 / $n, 2)    # 1人あたり送信(サーバーへ送る量)
        per_down_pkps      = [math]::Round($outPk / $n, 1)
        per_up_pkps        = [math]::Round($inPk / $n, 1)
        app_out_KBps       = [math]::Round((Get-Avg $rows 'app_out_B') / 1024, 2)
        bundle_KBps        = [math]::Round((Get-Avg $rows 'bundle_B') / 1024, 2)
        bundle_pkps        = [math]::Round((Get-Avg $rows 'bundle_pk'), 1)
        bot_fps_avg        = [math]::Round((Get-Avg $fps 'updates'), 1)
        bot_fps_min        = (Get-Min $fps 'updates')
        note               = $note.Trim()
    }
    $summary | Export-Csv $summaryPath -NoTypeInformation -Encoding UTF8 -Append

    # 受け取った合図の種類ごとの内訳(1秒あたり・1人あたり)
    $kinds = @($all[0].PSObject.Properties.Name | Where-Object { $_ -match '^in_(.+)_pk$' } | ForEach-Object { $Matches[1] })
    foreach ($k in $kinds)
    {
        $pk = Get-Avg $rows "in_${k}_pk"
        $b = Get-Avg $rows "in_${k}_B"
        if ($pk -le 0) { continue }
        [pscustomobject]@{
            label = $name; players = $n; kind = $k
            pkps = [math]::Round($pk, 2); Bps = [math]::Round($b, 1)
            per_player_pkps = [math]::Round($pk / $n, 2); per_player_Bps = [math]::Round($b / $n, 1)
            bytes_per_packet = [math]::Round($b / $pk, 1)
        } | Export-Csv $kindsPath -NoTypeInformation -Encoding UTF8 -Append
    }

    Write-Host ("[{0}] 1人あたり 受信 {1} KB/s({2} 通/s)・送信 {3} KB/s({4} 通/s) / CPU 平均 {5}% / 周回 平均 {6} ms・最大 {7} ms / メモリ {8} MB / Bot FPS 平均 {9} {10}" -f `
        $name, $summary.per_down_KBps, $summary.per_down_pkps, $summary.per_up_KBps, $summary.per_up_pkps, $summary.cpu_pct_avg,
        $summary.loop_ms_avg, $summary.loop_ms_max, $summary.mem_mb_max, $summary.bot_fps_avg, $summary.note)
    Start-Sleep -Seconds 2   # 次の人数の前に、前のプロセスが片付くのを待つ
}
Write-Host "できた: $summaryPath"

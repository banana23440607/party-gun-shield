param(
    [int]$StartBots = 8,                   # 最初の人数
    [int]$StepBots = 8,                    # 1段ごとに増やす人数
    [int]$MaxBots = 40,                    # ここまで増やす(サーバーの部屋の上限人数ではなく、中継の重さを見るための数)
    [int]$StepSeconds = 15,                # 1段の長さ(秒)。全部で (段の数 × この秒) ほど。長くしすぎない
    [string]$Config = 'Release',           # どのビルドの exe を使うか
    [int]$Port = 13100,                    # サーバーのポート(ほかの作業の 12999 とぶつからないよう 13100 から)
    [string]$Room = 'TEST',                # 合言葉
    [string]$OutDir = ''                   # 置き場(空なら tools\check\out\serverload_<日時>)
)
# サーバーの重さを、本物のゲームより多い人数で測る(docs\measurements・docs\code_guide\97)。
# 負荷を測る道具(party_gun_shiled_loadtest。画面を描かずに状態を1秒60回送る bot を何十人もつなぐ)を、
# 手元のサーバー(--measure-csv 付き)へ向けて動かし、人数ごとにサーバーの1周の処理時間・CPU・通信量をまとめる。
# 道具の既定の行き先は Azure の本番なので、必ず --host 127.0.0.1 と --port を渡す(本番に負荷をかけない)。
# できる物: server.csv(サーバーの1秒ごとの記録)・loadtest.csv(道具の段ごとの結果。中継の遅れ)・load_steps.csv(人数ごとのまとめ)
. "$PSScriptRoot\common.ps1"

$binDir = Get-PgsBinDir $Config
$ServerExe = Join-Path $binDir 'party_gun_shiled_server.exe'
$LoadExe = Join-Path $binDir 'party_gun_shiled_loadtest.exe'
if (-not (Test-Path $LoadExe)) { throw "負荷を測る道具がありません: $LoadExe(party_gun_shiled_loadtest.vcxproj を $Config でビルドする)" }
$OutDir = New-PgsOutDir $OutDir 'serverload'
$csv = Join-Path $OutDir 'server.csv'

function Read-SharedCsv([string]$path)
{
    $fs = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite')
    try { return @(((New-Object IO.StreamReader $fs).ReadToEnd() -split "`r?`n" | Where-Object { $_ }) | ConvertFrom-Csv) } finally { $fs.Dispose() }
}
function Get-Avg($rows, [string]$col) { if (@($rows).Count -eq 0) { return 0.0 }; return (@($rows) | ForEach-Object { [double]$_.$col } | Measure-Object -Average).Average }
function Get-Max($rows, [string]$col) { if (@($rows).Count -eq 0) { return 0.0 }; return (@($rows) | ForEach-Object { [double]$_.$col } | Measure-Object -Maximum).Maximum }

$steps = [math]::Floor(($MaxBots - $StartBots) / $StepBots) + 1
Write-Host "サーバーの重さを測る: $StartBots 人から $StepBots 人ずつ $MaxBots 人まで($steps 段 × $StepSeconds 秒)"
Write-Host "  置き場: $OutDir"

$procs = @()
$startedAt = Get-Date
try
{
    $started = Start-PgsServer $ServerExe $Port "--room $Room --measure-csv `"$csv`" --log-file `"$(Join-Path $OutDir 'server.log')`""
    $server = $started.Process
    $procs += $server
    Write-Host "  サーバー: ポート $($started.Port)(PID $($server.Id))"

    # 必ず手元のサーバーへ(既定の行き先は本番なので、--host と --port を渡す)
    $loadArgs = "--host 127.0.0.1 --port $($started.Port) --room $Room --start-bots $StartBots --step $StepBots --max $MaxBots --step-seconds $StepSeconds --start --exit-when-done"
    $load = Start-PgsProcess $LoadExe $loadArgs
    $procs += $load
    $limitMs = ($steps * $StepSeconds + 60) * 1000
    if (-not $load.WaitForExit($limitMs)) { Write-Host '  道具が時間内に終わらなかったので止める' -ForegroundColor Yellow }
}
finally
{
    Stop-PgsProcesses $procs
    foreach ($p in $procs) { if ($p) { [void]$p.WaitForExit(10000) } }
}

# 道具が exe の隣に保存した結果を、置き場へ移す(このテストの間にできた物だけ)
$saved = Get-ChildItem (Join-Path $binDir 'loadtest_*.csv') -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $startedAt } | Sort-Object LastWriteTime | Select-Object -Last 1
$toolRows = @()
if ($saved)
{
    Move-Item $saved.FullName (Join-Path $OutDir 'loadtest.csv') -Force
    # 見出しは日本語なので、列の位置で読む(人数,送る回数,遅れ中央,遅れ95%,遅れ99%,往復,途切れ%,受信,送信,…,判定)
    $toolRows = @(Get-Content (Join-Path $OutDir 'loadtest.csv') -Encoding UTF8 | Select-Object -Skip 1 | ForEach-Object { , ($_ -split ',') })
}

# 人数ごとにまとめる(その人数になってから最初の3秒は、つないだ直後で落ち着かないので除く)
$all = @(Read-SharedCsv $csv)
$out = @()
for ($n = $StartBots; $n -le $MaxBots; $n += $StepBots)
{
    $rows = @($all | Where-Object { [int]$_.players -eq $n } | Select-Object -Skip 3)
    if ($rows.Count -eq 0) { continue }
    $tool = $toolRows | Where-Object { [int]$_[0] -eq $n } | Select-Object -First 1
    $wireOut = Get-Avg $rows 'wire_out_B'; $wireIn = Get-Avg $rows 'wire_in_B'
    $out += [pscustomobject]@{
        players        = $n
        rows           = $rows.Count
        cpu_pct_avg    = [math]::Round((Get-Avg $rows 'cpu_pct'), 2)
        loop_ms_avg    = [math]::Round((Get-Avg $rows 'loop_ms_avg'), 4)
        loop_ms_max    = [math]::Round((Get-Max $rows 'loop_ms_max'), 3)
        loops_per_s    = [math]::Round((Get-Avg $rows 'loops'), 0)
        mem_mb_max     = [math]::Round((Get-Max $rows 'mem_mb'), 1)
        srv_out_KBps   = [math]::Round($wireOut / 1024, 1)
        srv_in_KBps    = [math]::Round($wireIn / 1024, 1)
        per_down_KBps  = [math]::Round($wireOut / 1024 / $n, 2)
        per_up_KBps    = [math]::Round($wireIn / 1024 / $n, 2)
        per_down_pkps  = [math]::Round((Get-Avg $rows 'wire_out_pk') / $n, 1)
        relay_p50_ms   = if ($tool) { $tool[2] } else { '' }   # 道具が測った中継の遅れ(bot が送ってから、ほかの bot に届くまで)
        relay_p95_ms   = if ($tool) { $tool[3] } else { '' }
        tool_verdict   = if ($tool) { $tool[-1] } else { '' }
    }
}
$out | Export-Csv (Join-Path $OutDir 'load_steps.csv') -NoTypeInformation -Encoding UTF8
$out | Format-Table -AutoSize | Out-String -Width 250 | Write-Host
Write-Host "できた: $(Join-Path $OutDir 'load_steps.csv')"

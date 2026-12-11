param(
    [string]$InDir = '',                   # net_load.ps1 の置き場(summary.csv と kinds.csv がある所)
    [string]$LoadCsv = '',                 # 負荷を測る道具(party_gun_shiled_loadtest)と --measure-csv で取った人数ごとのまとめ(無ければ描かない)
    [string]$OutDir = ''                   # 画像を置く所(空なら docs\measurements)
)
# net_load.ps1 のまとめから、資料に貼るグラフを作る(docs\measurements・docs\code_guide\97)。
#   traffic_per_player.png … 人数ごとの、1人あたりの送信・受信(KB/秒)
#   server_load.png        … 人数ごとの、サーバーの1周の処理時間(平均・最大)と CPU
#   kinds.png              … 受け取った合図の種類ごとの量(1人あたり・バイト/分)
# 作り方は tools\netlab\chart.ps1 と同じ(.NET の Chart。Windows PowerShell 5.1 で動く)
. "$PSScriptRoot\common.ps1"
Add-Type -AssemblyName System.Windows.Forms.DataVisualization
if (-not $OutDir) { $OutDir = Join-Path $script:RepoRoot 'docs\measurements' }
New-Item -ItemType Directory -Force $OutDir | Out-Null
$summary = @(Import-Csv (Join-Path $InDir 'summary.csv') | Where-Object { [double]$_.delay_ms -eq 0 -and [double]$_.loss_pct -eq 0 })
$kinds = @(Import-Csv (Join-Path $InDir 'kinds.csv'))

$colorDown = [System.Drawing.Color]::FromArgb(110, 70, 170)
$colorUp = [System.Drawing.Color]::FromArgb(240, 120, 140)
$colorCpu = [System.Drawing.Color]::FromArgb(90, 190, 160)
$font = New-Object System.Drawing.Font('Meiryo', 11)

function New-Chart([string]$title, [string]$axisX, [string]$axisY)
{
    $c = New-Object System.Windows.Forms.DataVisualization.Charting.Chart
    $c.Width = 1000; $c.Height = 520
    $c.BackColor = [System.Drawing.Color]::White
    $area = New-Object System.Windows.Forms.DataVisualization.Charting.ChartArea
    foreach ($ax in @($area.AxisX, $area.AxisY, $area.AxisY2)) { $ax.TitleFont = $font; $ax.LabelStyle.Font = $font }
    $area.AxisX.Title = $axisX
    $area.AxisY.Title = $axisY
    $area.AxisY.Minimum = 0
    $area.AxisY.MajorGrid.LineColor = [System.Drawing.Color]::FromArgb(225, 225, 235)
    $area.AxisX.MajorGrid.Enabled = $false
    $c.ChartAreas.Add($area)
    $t = New-Object System.Windows.Forms.DataVisualization.Charting.Title
    $t.Text = $title
    $t.Font = New-Object System.Drawing.Font('Meiryo', 14, [System.Drawing.FontStyle]::Bold)
    $c.Titles.Add($t)
    $legend = New-Object System.Windows.Forms.DataVisualization.Charting.Legend
    $legend.Font = $font
    $legend.Docking = 'Bottom'
    $c.Legends.Add($legend)
    return $c
}

function Add-Series($chart, [string]$name, $color, $points, [string]$format, [string]$type = 'Column', [bool]$secondAxis = $false)
{
    $s = New-Object System.Windows.Forms.DataVisualization.Charting.Series
    $s.Name = $name
    $s.ChartType = $type
    $s.Color = $color
    $s.Font = $font
    $s.IsValueShownAsLabel = $true
    $s.LabelFormat = $format
    if ($type -eq 'Line') { $s.BorderWidth = 3; $s.MarkerStyle = 'Circle'; $s.MarkerSize = 9 }
    if ($secondAxis) { $s.YAxisType = 'Secondary' }
    foreach ($p in $points) { [void]$s.Points.AddXY([string]$p[0], [double]$p[1]) }  # 名前は文字として渡す(渡し方によっては数にしようとして失敗する)
    $chart.Series.Add($s)
}

# 1. 1人あたりの通信量
$c = New-Chart '1人あたりの通信量(実際のUDP・見出し込み)' '試合の人数' 'KB/秒'
Add-Series $c '受信(サーバーから届く)' $colorDown ($summary | ForEach-Object { , @("$($_.players)人", $_.per_down_KBps) }) '0.0'
Add-Series $c '送信(サーバーへ送る)' $colorUp ($summary | ForEach-Object { , @("$($_.players)人", $_.per_up_KBps) }) '0.0'
$c.SaveImage((Join-Path $OutDir 'traffic_per_player.png'), 'Png')
Write-Host "  traffic_per_player.png"

# 2. サーバーの負荷。負荷を測る道具のまとめ(server_load.ps1 の load_steps.csv)があればそれで、無ければ Bot の試合で描く
# (同じ人数が両方にあると棒が重なって読めないので、混ぜない)
$source = 'Bot の試合'
$load = @($summary | ForEach-Object { [pscustomobject]@{ players = [int]$_.players; avg = [double]$_.loop_ms_avg; max = [double]$_.loop_ms_max; cpu = [double]$_.cpu_pct_avg } })
if ($LoadCsv -and (Test-Path $LoadCsv))
{
    $source = '負荷を測る道具の bot・1秒60回送る'
    $load = @(Import-Csv $LoadCsv | ForEach-Object { [pscustomobject]@{ players = [int]$_.players; avg = [double]$_.loop_ms_avg; max = [double]$_.loop_ms_max; cpu = [double]$_.cpu_pct_avg } })
}
$load = @($load | Sort-Object players)
$c = New-Chart "サーバーの1周の処理時間($source。持ち時間は 1/60秒 = 16.7ms)" '1つの部屋の人数' 'ミリ秒'
Add-Series $c '1周の処理 平均' $colorDown ($load | ForEach-Object { , @("$($_.players)人", $_.avg) }) '0.000'
Add-Series $c '1周の処理 最大(1秒ごとの最大の、さらに最大)' $colorUp ($load | ForEach-Object { , @("$($_.players)人", $_.max) }) '0.00'
$c.SaveImage((Join-Path $OutDir 'server_load.png'), 'Png')
Write-Host "  server_load.png"

# 3. 種類ごとの内訳(一番多い人数の回)
$maxN = ($kinds | ForEach-Object { [int]$_.players } | Measure-Object -Maximum).Maximum
$names = @{ State = '状態(毎フレーム)'; Fire = '発射'; ShieldHit = '盾の命中'; HpHit = '吹っ飛ばし(古い計測)'; Knock = '吹っ飛ばし'; Parry = 'パリィ'; Kill = '撃破'; ShieldBreak = '盾破壊'; Ping = 'ping'; Pong = 'pong'; Profile = 'プロフィール'; Rules = '試合のルール' }
$rows = @($kinds | Where-Object { [int]$_.players -eq $maxN } | Sort-Object { [double]$_.per_player_Bps } -Descending)
# 状態がほとんどなので、小さい物も見えるよう対数の目盛りにする。対数の棒は1より小さいと下向きに描かれるので、1分あたりにして1以上にそろえる
$c = New-Chart "サーバーが受け取った合図の内訳($maxN 人・1人あたり・圧縮前)" '' 'バイト/分(対数の目盛り)'
$c.ChartAreas[0].AxisY.IsLogarithmic = $true
$c.ChartAreas[0].AxisY.Minimum = 1
Add-Series $c '1人あたり(バイト/分)' $colorDown ($rows | Where-Object { [double]$_.per_player_Bps * 60 -ge 1 } | ForEach-Object { $n = $names[$_.kind]; if (-not $n) { $n = $_.kind }; , @($n, ([double]$_.per_player_Bps * 60)) }) '#,0'
$c.SaveImage((Join-Path $OutDir 'kinds.png'), 'Png')
Write-Host "  kinds.png"
Write-Host "できた: $OutDir"

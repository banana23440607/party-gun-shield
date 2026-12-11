param(
    [string]$Summary = "$PSScriptRoot\out\summary.csv",  # measure_all.ps1 のまとめ
    [string]$OutDir = "$PSScriptRoot\..\..\docs"           # 画像を置く所(READMEから見せる)
)
# 計測のまとめから、READMEと解説メモに載せる棒グラフを2枚作る。
#   netlab_bullet.png … 弾のずれ(他の人の画面の弾と、撃った人の画面の弾の差)の平均
#   netlab_victim.png … 被弾の納得(弾で吹っ飛ばされた本人の画面でも、弾が自分に触れていた割合)
Add-Type -AssemblyName System.Windows.Forms.DataVisualization
Add-Type -AssemblyName System.Drawing
$rows = Import-Csv $Summary
New-Item -ItemType Directory -Force $OutDir | Out-Null

$scenarioNames = [ordered]@{ 'lan' = '遅れなし'; 'net50' = '全員 片道50ms'; 'uneven' = '1人だけ 片道120ms' }
$methods = [ordered]@{
    'old'   = @{ name = '前の方式(当てた側が判定)'; color = [System.Drawing.Color]::FromArgb(170, 160, 190) }
    'ref'   = @{ name = 'サーバー審判(巻き戻し100%)'; color = [System.Drawing.Color]::FromArgb(110, 70, 170) }
    'ref50' = @{ name = 'サーバー審判(巻き戻し50%)'; color = [System.Drawing.Color]::FromArgb(240, 120, 140) }
    'ref0'  = @{ name = 'サーバー審判(巻き戻し無し)'; color = [System.Drawing.Color]::FromArgb(90, 190, 160) }
}

function New-Chart([string]$title, [string]$axisTitle, [double]$max, [double]$interval) {
    $c = New-Object System.Windows.Forms.DataVisualization.Charting.Chart
    $c.Width = 1100; $c.Height = 520
    $c.BackColor = [System.Drawing.Color]::White
    $font = New-Object System.Drawing.Font('Meiryo', 11)
    $area = New-Object System.Windows.Forms.DataVisualization.Charting.ChartArea
    $area.AxisY.Title = $axisTitle
    $area.AxisY.TitleFont = $font
    $area.AxisY.LabelStyle.Font = $font
    $area.AxisX.LabelStyle.Font = $font
    $area.AxisY.Maximum = $max
    $area.AxisY.Minimum = 0
    $area.AxisY.Interval = $interval  # 目盛りの間隔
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

# 1つのグラフに、方式ごとの棒を条件ごとに並べる。$value は1行から値を取り出す式
function Add-Bars($chart, [scriptblock]$value, [string]$format) {
    foreach ($m in $methods.Keys) {
        $s = New-Object System.Windows.Forms.DataVisualization.Charting.Series
        $s.Name = $methods[$m].name
        $s.ChartType = 'Column'
        $s.Color = $methods[$m].color
        $s.IsValueShownAsLabel = $true
        $s.LabelFormat = $format
        $s.Font = New-Object System.Drawing.Font('Meiryo', 9)
        $any = $false
        foreach ($sc in $scenarioNames.Keys) {
            $row = $rows | Where-Object { $_.label -eq "$sc-$m" } | Select-Object -First 1
            if ($row) { [void]$s.Points.AddXY($scenarioNames[$sc], (& $value $row)); $any = $true }
            else { $p = $s.Points.Add(0); $p.AxisLabel = $scenarioNames[$sc]; $p.IsEmpty = $true }
        }
        if ($any) { $chart.Series.Add($s) }
    }
}

$bullet = New-Chart '弾のずれ(他の人の画面の弾と、撃った人の画面の弾の距離・平均)' 'm' 3.5 0.5
Add-Bars $bullet { param($r) [double]$r.bullet_mean } '0.00'
$bullet.SaveImage((Join-Path $OutDir 'netlab_bullet.png'), 'Png')

$victim = New-Chart '被弾の納得(吹っ飛ばされた本人の画面でも、弾が自分に触れていた割合)' '%' 100 20
Add-Bars $victim { param($r) if ([int]$r.victim_hits -gt 0) { 100.0 * [int]$r.victim_agreed / [int]$r.victim_hits } else { 0 } } '0'
$victim.SaveImage((Join-Path $OutDir 'netlab_victim.png'), 'Png')
"saved: $OutDir"

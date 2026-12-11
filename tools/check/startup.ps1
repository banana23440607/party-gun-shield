param(
    [string]$Config = 'Debug',        # どのビルドの exe を使うか(Debug / Release)
    [string]$GameExe = '',            # ゲームの exe(空なら x64\<Config>\party_gun_shiled.exe。前後の撮り比べで前の exe を渡す時に)
    [double]$Seconds = 8,             # 起動してから何秒まで撮るか
    [int]$IntervalMs = 100,           # 撮る間隔(ミリ秒)
    [double]$ShotScale = 0.5,         # 撮った絵を縮める割合(全画面の窓を0.1秒おきにそのまま残すと重いので)
    [object]$GameEnv = @{},           # ゲームに足す環境変数(@{ 名前 = '値' } か '名前=値;名前=値')
    [string]$GameArgs = '',           # ゲームに足す起動の指定
    [string]$OutDir = '',             # 撮った物を置く所(空なら tools\check\out\startup_<日時>)
    [string]$Label = ''               # ファイル名の頭に付ける言葉
)
# 起動直後を測る(docs\code_guide\79 で使ったやり方)。
# ゲームを1つ起動し、起動した時から0.1秒おきに窓を撮る。同時に PGS_FPS_LOG で1秒ごとのフレームの長さを取る。
# できる物: t<ミリ秒>.png(起動からの時刻)・timeline.csv(撮った時刻・窓があったか・真っ黒か)・fps.csv
# 起動直後の窓は全画面で出る(本当に見える物を測るため、並べ直さない)
. "$PSScriptRoot\common.ps1"

if (-not $GameExe) { $GameExe = Join-Path (Get-PgsBinDir $Config) 'party_gun_shiled.exe' }
$OutDir = New-PgsOutDir $OutDir 'startup'
$fpsCsv = Join-Path $OutDir ("{0}fps.csv" -f $Label)
$timelineCsv = Join-Path $OutDir ("{0}timeline.csv" -f $Label)

Write-Host "起動直後: $Seconds 秒・$IntervalMs ミリ秒おき"
Write-Host "  ゲーム: $GameExe"
Write-Host "  置き場: $OutDir"

$startEnv = @{} + (ConvertTo-PgsEnv $GameEnv)
$startEnv['PGS_FPS_LOG'] = $fpsCsv
$rows = @()
$firstShown = $null
$proc = $null
try
{
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $proc = Start-PgsProcess $GameExe $GameArgs $startEnv
    $tick = 0
    while ($clock.Elapsed.TotalSeconds -lt $Seconds)
    {
        # 決まった時刻に合わせる(撮るのが遅れた時は、間に合わなかった回を飛ばす)
        $target = $tick * $IntervalMs
        $waitMs = [int]($target - $clock.ElapsedMilliseconds)
        if ($waitMs -gt 0) { Start-Sleep -Milliseconds $waitMs }
        $tick = [math]::Floor($clock.ElapsedMilliseconds / $IntervalMs) + 1
        if ($proc.HasExited) { throw 'ゲームが途中で終わりました' }

        $ms = $clock.ElapsedMilliseconds
        # Debug ビルドは準備の間、プロセスの「メインの窓」がコンソールなので、窓の種類で探す
        $hwnd = [PgsCheck.Win]::FindVisibleWindow($proc.Id, $script:GameWindowClass)
        if ($hwnd -eq [IntPtr]::Zero)
        {
            $rows += [pscustomobject]@{ ms = $ms; window = 0; black = ''; file = '' }
            continue
        }
        if ($null -eq $firstShown) { $firstShown = $ms }
        $file = '{0}t{1:00000}.png' -f $Label, $ms
        # 撮り直しはしない(起動直後は、本当に真っ黒な窓が出ていたことがあるので、そのまま残す)
        $black = Save-PgsShot $hwnd (Join-Path $OutDir $file) 0 $ShotScale
        $rows += [pscustomobject]@{ ms = $ms; window = 1; black = [int]$black; file = $file }
    }
}
finally
{
    if ($proc) { Stop-PgsProcesses @($proc) }   # 自分で起動した物だけを止める
}

$rows | Export-Csv -NoTypeInformation -Encoding UTF8 $timelineCsv
$shots = @($rows | Where-Object { $_.window -eq 1 })
Write-Host ''
if ($null -eq $firstShown) { Write-Host "  $Seconds 秒の間に窓は出なかった" -ForegroundColor Yellow }
else
{
    Write-Host ("  窓が出た時刻: 約 {0:0.0} 秒" -f ($firstShown / 1000))
    Write-Host ("  撮った枚数: {0} 枚(そのうち真っ黒: {1} 枚)" -f $shots.Count, @($shots | Where-Object { $_.black -eq 1 }).Count)
}
if (Test-Path $fpsCsv)
{
    # 1秒ごとの記録(updates/draws = 回数、max_frame_ms = いちばん長かったフレーム)
    Write-Host '  1秒ごとの記録(PGS_FPS_LOG):'
    Import-Csv $fpsCsv | Format-Table second, updates, draws, max_frame_ms, max_update_ms, max_draw_ms -AutoSize | Out-String | Write-Host
}
Write-Host "できた: $OutDir"

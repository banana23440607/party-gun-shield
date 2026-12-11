param([int]$Seconds = 150, [string]$Tag = '')
# 回線の条件3つ × 判定の方式 を順に測り、out\summary.csv にまとめる。
#   lan    … 全員遅れなし(同じPC)
#   net50  … 全員が片道50ms(往復100ms。ふつうのネット対戦)
#   uneven … 1人だけ片道120ms、他は20ms(1人だけ回線が悪い)
# 方式: old=前の方式(当てた側が判定) / ref=サーバー審判(巻き戻し100%) / ref50=巻き戻し50% / ref0=巻き戻し無し
# 遅れの無いlanでは巻き戻しの差がほとんど出ないので、old と ref だけ測る
$scenarios = [ordered]@{
    'lan'    = @(0, 0, 0, 0)
    'net50'  = @(50, 50, 50, 50)
    'uneven' = @(120, 20, 20, 20)
}
$out = "$PSScriptRoot\out"
Remove-Item "$out\summary.csv" -ErrorAction SilentlyContinue
foreach ($name in $scenarios.Keys) {
    $d = $scenarios[$name]
    & "$PSScriptRoot\measure.ps1" -DelayMs $d -NoReferee -Seconds $Seconds -Label "$name-old$Tag"
    & "$PSScriptRoot\measure.ps1" -DelayMs $d -Seconds $Seconds -Label "$name-ref$Tag"
    if ($name -ne 'lan') {
        & "$PSScriptRoot\measure.ps1" -DelayMs $d -RewindScale 0.5 -Seconds $Seconds -Label "$name-ref50$Tag"
        & "$PSScriptRoot\measure.ps1" -DelayMs $d -RewindScale 0 -Seconds $Seconds -Label "$name-ref0$Tag"
    }
}
Get-Content "$out\summary.csv"

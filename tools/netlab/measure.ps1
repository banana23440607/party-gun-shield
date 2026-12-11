param(
    [int[]]$DelayMs = @(0, 0, 0, 0),  # Botごとの片道の遅れ(ミリ秒)。往復ではこの2倍(+サーバーまでの分)遅れる
    [int]$JitterPercent = 10,          # 遅れのゆらぎ(遅れの何%か)
    [switch]$NoReferee,                # 付けると前の方式(当てた側が判定)、付けないとサーバー審判
    [double]$RewindScale = -1,         # 審判の巻き戻しの効き(0〜1。負ならサーバーの既定=1)
    [double]$LossPercent = 0,          # 捨てる割合(%)
    [double]$LossRun = 1,              # 続けて捨てる平均の通数
    [int]$StallMs = 0,                 # Wi-Fiのため: 時々、最大この時間ためてから一気に出す(0=ためない)
    [int]$StallEveryMs = 300,          # ためる間隔の平均(ミリ秒)
    [int]$Seconds = 110,               # 試合を記録する長さ(秒)
    [string]$Label = 'run',            # 結果の表に出す名前
    [string]$OutDir = "$PSScriptRoot\out",  # 記録とまとめを置く所
    [string]$BinDir = ''                   # ゲームとサーバーのexeがある所(空なら x64\Release。遊んでいる最中でも測れるよう、別の所へビルドした物を使う時に)
)
# 画面どうしの食い違いを測る。
# このPCでサーバー1つと、Botのクライアントを人数分動かす。クライアントはLagProxy(擬似的に遅い回線)を通してサーバーへつなぐ。
# 各クライアントは --net-trace で自分の画面に見えた物を書き、最後に NetTraceAnalyze で突き合わせる。
# 先に build.bat で道具を、Visual Studio でゲームとサーバー(Release)をビルドしておく。
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..')  # リポジトリの一番上
if ($BinDir -eq '') { $BinDir = "$root\party_gun_shiled\x64\Release" }  # ソリューションでビルドすると、ゲームとサーバーが同じ所に出る
$client = "$BinDir\party_gun_shiled.exe"
$server = "$BinDir\party_gun_shiled_server.exe"
$proxy = "$PSScriptRoot\bin\LagProxy.exe"
$analyze = "$PSScriptRoot\bin\NetTraceAnalyze.exe"
$room = 'LAB1'  # 計測用の合言葉(合言葉を決めて起動したサーバーは、試合結果をクラウドへ送らない)
$runDir = Join-Path $OutDir $Label
New-Item -ItemType Directory -Force $runDir | Out-Null
Remove-Item "$runDir\*.csv" -ErrorAction SilentlyContinue

$procs = @()
try {
    # サーバー(審判あり/なし)
    $serverArgs = "--room $room" + $(if ($NoReferee) { ' --no-referee' } else { '' }) + $(if ($RewindScale -ge 0) { " --rewind-scale $RewindScale" } else { '' })
    $procs += Start-Process $server -ArgumentList $serverArgs -WorkingDirectory (Split-Path $server) -PassThru
    Start-Sleep -Seconds 2

    # Botごとに、遅れを決めた中継を1つずつ立てる(ポート12401〜)
    for ($i = 1; $i -le $DelayMs.Count; $i++) {
        $d = $DelayMs[$i - 1]
        $j = [int]($d * $JitterPercent / 100)
        $procs += Start-Process $proxy -ArgumentList "--listen $(12400 + $i) --to 127.0.0.1:12346 --delay $d --jitter $j --loss $LossPercent --loss-run $LossRun --stall $StallMs --stall-every $StallEveryMs" -WindowStyle Minimized -PassThru
    }
    Start-Sleep -Milliseconds 500

    # Bot(人数が揃ったら自動で試合を始める)。各自の画面に見えた物を記録する
    for ($i = 1; $i -le $DelayMs.Count; $i++) {
        $trace = Join-Path $runDir "c$i.csv"
        $procs += Start-Process $client -ArgumentList "--demo-bot --demo-index $i --room $room --server 127.0.0.1:$(12400 + $i) --demo-autostart $($DelayMs.Count) --net-trace `"$trace`"" -WorkingDirectory (Split-Path $client) -PassThru
        Start-Sleep -Milliseconds 700
    }

    Start-Sleep -Seconds $Seconds
}
finally {
    $procs | ForEach-Object { Stop-Process -Id $_.Id -Force -ErrorAction SilentlyContinue }
}

# 突き合わせて、表を出す(まとめは summary.csv に1行ずつ足す)
Start-Sleep -Milliseconds 500
& $analyze --label $Label --csv (Join-Path $OutDir 'summary.csv') --smooth-csv (Join-Path $OutDir 'smooth.csv') (Get-ChildItem "$runDir\c*.csv" | ForEach-Object { $_.FullName })

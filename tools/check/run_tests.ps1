param(
    [string]$Config = 'Debug',   # どのビルドで動かすか(Debug / Release)
    [string]$Filter = '',        # 名前にこの言葉を含むテストだけ動かす(空なら全部。例: BombRoll)
    [switch]$NoBuild             # ビルドせずに、今ある exe をそのまま動かす
)
# 自動テストを動かす(docs\code_guide\96)。
# テストの exe(tests\party_gun_shiled_tests.vcxproj)だけをビルドして動かす。ウィンドウは出ず、数秒で終わる。
# 確かめる物: shared\ の計算(爆弾の転がり・審判・マップ)・Bot の道さがし・試合のルールの送り受け
# 終了コード: 全部通れば0、ビルドの失敗・テストの失敗があれば1
. "$PSScriptRoot\common.ps1"

try
{
    # テストのプロジェクトだけビルドする(ゲームとサーバーはビルドしない。ソリューションの中の1つを名前で選ぶ)
    if (-not $NoBuild)
    {
        $msbuild = Find-PgsMSBuild
        $sln = Join-Path $script:RepoRoot 'party_gun_shiled\party_gun_shiled.sln'
        Write-Host "  ビルド: テスト($Config)"
        & $msbuild $sln /t:party_gun_shiled_tests /p:Configuration=$Config /p:Platform=x64 /m /nologo /v:minimal | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "テストのビルドに失敗しました($Config)" }
    }

    # 動かす(exe は日本語を UTF-8 で書くので、受け取る側も UTF-8 で読む)
    $exe = Join-Path (Get-PgsBinDir $Config) 'party_gun_shiled_tests.exe'
    if (-not (Test-Path $exe)) { throw "テストの exe がありません: $exe(-NoBuild を外してビルドする)" }
    [Console]::OutputEncoding = [System.Text.Encoding]::UTF8
    $sw = [Diagnostics.Stopwatch]::StartNew()
    if ($Filter) { & $exe $Filter | Out-Host } else { & $exe | Out-Host }
    $code = $LASTEXITCODE
    Write-Host ("  かかった時間: {0:N1} 秒" -f $sw.Elapsed.TotalSeconds)
    if ($code -ne 0)
    {
        Write-Host "  テストに失敗があります(終了コード $code)" -ForegroundColor Red
        exit 1
    }
    Write-Host '  全部通りました' -ForegroundColor Green
    exit 0
}
catch
{
    Write-Host "  $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}

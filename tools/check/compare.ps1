param(
    [Parameter(Mandatory = $true)]
    [string[]]$Files,                      # 前のコミットの中身に戻すファイル(リポジトリの一番上からの道筋。カンマで区切る。例: party_gun_shiled\scene\GameScene\GameSceneDraw.cpp)
    [string]$Before = 'HEAD',              # 前のコミット。変えた物がまだコミット前なら HEAD、コミット済みなら main など
    [ValidateSet('match', 'startup')]
    [string]$Mode = 'match',               # 撮り方: match = Bot の試合(bot_match.ps1)、startup = 起動直後(startup.ps1)
    [string]$Config = 'Debug',             # ビルドの種類
    [string[]]$ShotSeconds = @('10,20,30,40'),   # match の時に撮る秒(カンマで区切る)
    [int]$Players = 2,                     # match の時の Bot の人数
    [switch]$ShotServer,                   # match の時にサーバーの窓も撮る
    [string[]]$ServerTabs = @(),           # match の時にサーバーの窓で開くタブ(details / losses / db / memory)
    [double]$Seconds = 8,                  # startup の時に撮る長さ(秒)
    [object]$GameEnv = @{},                # ゲームに足す環境変数(前と今の両方に同じ物を付ける。@{ 名前 = '値' } か '名前=値;名前=値')
    [string]$GameArgs = '',                # ゲームに足す起動の指定(前と今の両方に同じ物を付ける)
    [string]$OutDir = ''                   # 撮った物を置く所(空なら tools\check\out\compare_<日時>)
)
# 前後の撮り比べ。
# 1. 指定したファイルを一時的に前のコミット($Before)の中身に戻してビルドし、できた exe を「_before」の名前で写しておく
# 2. ファイルを必ず元に戻し(途中で失敗しても finally で戻す)、今の中身でビルドする
# 3. 前の exe と今の exe を、同じ撮り方(bot_match.ps1 か startup.ps1)で撮る
# 4. 同じ名前の絵を「前 | 今」で横に並べる(side_by_side\)
# 前の exe は今の exe と同じフォルダに置くので、Assets・shader は同じ物を使う(シェーダーや絵を変えた時は、この比べ方では前が再現できない)
. "$PSScriptRoot\common.ps1"

$OutDir = New-PgsOutDir $OutDir 'compare'
$binDir = Get-PgsBinDir $Config
$backupDir = Join-Path $PSScriptRoot 'out\_compare_backup'   # 元のファイルの控え(終われば消す)
$manifest = Join-Path $backupDir 'manifest.csv'

# 控えからファイルを元に戻す。戻したファイルは今の時刻にする(前の中身でビルドした後なので、
# 元の時刻のままだと MSBuild が「変わっていない」と見て、今の中身でビルドし直さない)
function Restore-Backup
{
    if (-not (Test-Path $manifest)) { return }
    foreach ($row in (Import-Csv $manifest))
    {
        $target = Join-Path $script:RepoRoot $row.path
        if ($row.existed -eq '1')
        {
            Copy-Item -LiteralPath (Join-Path $backupDir $row.backup) -Destination $target -Force
            (Get-Item -LiteralPath $target).LastWriteTime = Get-Date
        }
        elseif (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Force }   # 前の中身にするために置いた物を消す(今は無いファイル)
        Write-Host "  元に戻した: $($row.path)"
    }
    Remove-Item -Recurse -Force $backupDir
}

# 前に途中で止まって、控えが残っていたら、先に元に戻す
if (Test-Path $manifest)
{
    Write-Host '前の撮り比べで戻し切れなかったファイルがあったので、先に元に戻します' -ForegroundColor Yellow
    Restore-Backup
}

# ファイルの道筋をそろえる(リポジトリの一番上からの、/ 区切り)
$paths = @(Split-PgsList $Files | ForEach-Object {
    $full = if ([IO.Path]::IsPathRooted($_)) { $_ } else { Join-Path $script:RepoRoot $_ }
    $full = [IO.Path]::GetFullPath($full)
    if (-not $full.StartsWith($script:RepoRoot, [StringComparison]::OrdinalIgnoreCase)) { throw "リポジトリの外のファイル: $_" }
    $full.Substring($script:RepoRoot.Length).TrimStart('\').Replace('\', '/')
})
$beforeSha = (& git -C $script:RepoRoot rev-parse --short $Before).Trim()
if ($LASTEXITCODE -ne 0) { throw "前のコミットが見つかりません: $Before" }
foreach ($p in $paths)
{
    if ($p -notmatch '\.(cpp|h|hpp|inl)$') { Write-Host "  注意: $p はコードではないので、前の exe でも今の物が使われることがある(Assets・shader は共通)" -ForegroundColor Yellow }
}

Write-Host "前後の撮り比べ: 前 = $Before ($beforeSha)・撮り方 = $Mode"
Write-Host "  置き場: $OutDir"

# 1. 前のコミットの中身に戻してビルドし、exe を写す
New-Item -ItemType Directory -Force $backupDir | Out-Null
$rows = @()
for ($i = 0; $i -lt $paths.Count; $i++)
{
    $p = $paths[$i]
    $full = Join-Path $script:RepoRoot $p
    $existed = Test-Path -LiteralPath $full
    if ($existed) { Copy-Item -LiteralPath $full -Destination (Join-Path $backupDir "$i.bak") }
    $rows += [pscustomobject]@{ path = $p; existed = [int]$existed; backup = "$i.bak" }
}
$rows | Export-Csv -NoTypeInformation -Encoding UTF8 $manifest   # 控えを取り終えてから書く(書いた後は、いつ止まっても戻せる)

$beforeGame = Join-Path $binDir 'party_gun_shiled_before.exe'
# サーバーのファイル(party_gun_shiled_server\)を変えた時だけ、前のコミットのサーバーを使う。それ以外は前も今も同じサーバーを使う
# (前のコミットのサーバーは名前の違う exe なので、初めて通信の口を開く時に Windows のファイアウォールの確認が出ることがある)
$serverChanged = @($paths | Where-Object { $_ -like 'party_gun_shiled_server/*' }).Count -gt 0
$afterServer = Join-Path $binDir 'party_gun_shiled_server.exe'
$beforeServer = if ($serverChanged) { Join-Path $binDir 'party_gun_shiled_server_before.exe' } else { $afterServer }
try
{
    foreach ($p in $paths)
    {
        $inBefore = & git -C $script:RepoRoot ls-tree --name-only $Before -- $p   # 前のコミットにあるか(無ければ何も出ない)
        if ($inBefore)
        {
            # 作業中のファイルだけを前のコミットの中身にする(git に覚えさせている内容 = インデックスは変えない)
            & git -C $script:RepoRoot restore "--source=$Before" --worktree -- $p
            if ($LASTEXITCODE -ne 0) { throw "前のコミットの中身に戻せませんでした: $p" }
        }
        else
        {
            # 前のコミットには無かったファイル = 今回足した物。前のビルドでは無い状態にする
            Remove-Item -LiteralPath (Join-Path $script:RepoRoot $p) -Force -ErrorAction SilentlyContinue
        }
        Write-Host "  前のコミットの中身にした: $p"
    }
    Invoke-PgsBuild $Config
    Copy-Item (Join-Path $binDir 'party_gun_shiled.exe') $beforeGame -Force
    if ($serverChanged) { Copy-Item (Join-Path $binDir 'party_gun_shiled_server.exe') $beforeServer -Force }
}
finally
{
    # 2. 必ず元に戻す
    Restore-Backup
}
$diff = & git -C $script:RepoRoot status --porcelain -- $paths
Write-Host "  元に戻した後の git status: $(if ($diff) { ($diff -join ' / ') } else { '(変わっていない)' })"

Invoke-PgsBuild $Config

# 3. 同じ撮り方で撮る
$sides = @(
    @{ name = 'before'; game = $beforeGame; server = $beforeServer; label = "前 ($beforeSha)" },
    @{ name = 'after'; game = (Join-Path $binDir 'party_gun_shiled.exe'); server = $afterServer; label = '今' }
)
foreach ($s in $sides)
{
    $dir = Join-Path $OutDir $s.name
    Write-Host ''
    Write-Host "=== $($s.label) ==="
    if ($Mode -eq 'match')
    {
        & "$PSScriptRoot\bot_match.ps1" -GameExe $s.game -ServerExe $s.server -ShotSeconds $ShotSeconds -Players $Players `
            -ShotServer:$ShotServer -ServerTabs $ServerTabs -GameEnv $GameEnv -GameArgs $GameArgs -OutDir $dir
    }
    else
    {
        & "$PSScriptRoot\startup.ps1" -GameExe $s.game -Seconds $Seconds -GameEnv $GameEnv -GameArgs $GameArgs -OutDir $dir
    }
}

# 4. 同じ名前の絵を「前 | 今」で並べる(起動直後は時刻がずれるので並べない。timeline.csv と fps.csv で比べる)
if ($Mode -eq 'match')
{
    $sideDir = Join-Path $OutDir 'side_by_side'
    New-Item -ItemType Directory -Force $sideDir | Out-Null
    foreach ($f in (Get-ChildItem (Join-Path $OutDir 'before') -Filter *.png))
    {
        $after = Join-Path (Join-Path $OutDir 'after') $f.Name
        if (-not (Test-Path $after)) { continue }
        Join-PgsImages @($f.FullName, $after) @($sides[0].label, $sides[1].label) (Join-Path $sideDir $f.Name)
    }
    Write-Host ''
    Write-Host "並べた物: $sideDir"
}
Write-Host "できた: $OutDir"

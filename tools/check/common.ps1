# 確かめの台本(tools\check)で共通に使う部品。
# bot_match.ps1・compare.ps1・startup.ps1 の最初で「. $PSScriptRoot\common.ps1」として読み込む。
#
# 気を付けていること(前に起きた事):
# - 窓を撮るのは PrintWindow だけ。画面から写す(CopyFromScreen)とユーザーの画面が写るので使わない
# - 最初に SetProcessDPIAware を呼ぶ。呼ばないと、拡大125%の画面で窓の大きさが小さく読めて、窓の左上しか撮れない
# - ゲームは準備を終えてから窓を出すので、Debug ビルドでは最初の約5秒、プロセスの「メインの窓」がコンソールになる。
#   だから MainWindowHandle は使わず、窓の種類(クラス名)が party_gun_shiled の見えている窓を探す
# - 止めるのは、自分で起動したプロセス(PID)だけ。ユーザーのゲーム・ランチャーは止めない
# - exe は環境変数 PGS_MUTE=1 を付けて起動する(音を鳴らさない)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$script:RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)  # リポジトリの一番上
$script:GameWindowClass = 'party_gun_shiled'          # ゲームの窓の種類(Application.cpp の ClassName)
$script:ServerWindowClass = 'PartyGunShieldServer'    # サーバーの窓の種類(ServerWindow.cpp)

if (-not ('PgsCheck.Win' -as [type]))
{
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Text;

namespace PgsCheck
{
    public static class Win
    {
        [StructLayout(LayoutKind.Sequential)]
        public struct RECT { public int Left, Top, Right, Bottom; }

        delegate bool EnumProc(IntPtr hwnd, IntPtr lParam);

        [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
        [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);
        [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hwnd, out RECT rect);
        [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hwnd);
        [DllImport("user32.dll")] static extern bool IsWindow(IntPtr hwnd);
        [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc callback, IntPtr lParam);
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr hwnd, StringBuilder name, int size);
        [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr hwnd, IntPtr after, int x, int y, int w, int h, uint flags);

        // そのプロセスの、見えている窓のうち、種類(クラス名)が className の物。無ければ IntPtr.Zero
        public static IntPtr FindVisibleWindow(int pid, string className)
        {
            IntPtr found = IntPtr.Zero;
            EnumWindows(delegate (IntPtr hwnd, IntPtr lParam)
            {
                uint owner;
                GetWindowThreadProcessId(hwnd, out owner);
                if (owner != (uint)pid || !IsWindowVisible(hwnd)) return true;
                var name = new StringBuilder(256);
                GetClassName(hwnd, name, name.Capacity);
                if (name.ToString() != className) return true;
                found = hwnd;
                return false;  // 見つかったので探すのをやめる
            }, IntPtr.Zero);
            return found;
        }

        public static bool Alive(IntPtr hwnd) { return hwnd != IntPtr.Zero && IsWindow(hwnd); }

        // 窓の場所と大きさを変える(重なりの順は変えない・前に出さない)。
        // ほかの窓のいちばん後ろへ置く形も試したが、その回は Bot の絵が4枚中3枚真っ黒だったのでやめた
        // (もう一度試すと黒くならず、はっきりした原因は分からない)
        public static void Place(IntPtr hwnd, int x, int y, int w, int h)
        {
            const uint SWP_NOACTIVATE = 0x0010, SWP_NOZORDER = 0x0004;
            SetWindowPos(hwnd, IntPtr.Zero, x, y, w, h, SWP_NOACTIVATE | SWP_NOZORDER);
        }


        // PrintWindow で窓の中身を撮る(PW_RENDERFULLCONTENT = 2。DirectX の窓も、ほかの窓に隠れていても撮れる)
        public static Bitmap Capture(IntPtr hwnd)
        {
            RECT r;
            if (!GetWindowRect(hwnd, out r)) return null;
            int w = r.Right - r.Left, h = r.Bottom - r.Top;
            if (w <= 0 || h <= 0) return null;
            var bmp = new Bitmap(w, h);
            using (var g = Graphics.FromImage(bmp))
            {
                IntPtr hdc = g.GetHdc();
                try { PrintWindow(hwnd, hdc, 2); }
                finally { g.ReleaseHdc(hdc); }
            }
            return bmp;
        }

        // ほぼ真っ黒か(縦横16点ずつ見て、どれも暗い)。PrintWindow はたまに真っ黒に撮れるので、撮り直しの目安にする
        public static bool IsBlack(Bitmap bmp)
        {
            for (int iy = 0; iy < 16; iy++)
            {
                for (int ix = 0; ix < 16; ix++)
                {
                    Color c = bmp.GetPixel((bmp.Width - 1) * ix / 15, (bmp.Height - 1) * iy / 15);
                    if (c.R + c.G + c.B > 24) return false;
                }
            }
            return true;
        }
    }
}
'@
}

# 窓の大きさを本当の画素で読むため、いちばん最初に呼ぶ(呼ばないと拡大125%の画面で左上しか撮れない)
[void][PgsCheck.Win]::SetProcessDPIAware()

# ゲームとサーバーの exe がある所(ソリューションでビルドすると、ゲームとサーバーは同じ所に出る)
function Get-PgsBinDir([string]$Config)
{
    return (Join-Path $script:RepoRoot "party_gun_shiled\x64\$Config")
}

# exe を起動する。環境変数は PGS_MUTE=1 と、$GameEnv に入れた物を足す。返すのは Process(止める時はこの PID だけを止める)
function Start-PgsProcess([string]$Exe, [string]$Arguments = '', [hashtable]$GameEnv = @{})
{
    if (-not (Test-Path $Exe)) { throw "exe がありません: $Exe(先にビルドする)" }
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $Exe
    $psi.Arguments = $Arguments
    $psi.WorkingDirectory = Split-Path -Parent $Exe   # Assets と shader を exe の隣から読むため
    $psi.UseShellExecute = $false                      # 環境変数を渡すため
    $psi.CreateNoWindow = $true                        # サーバーの文字の窓は出さない(ゲームの窓は普通に出る)
    $psi.EnvironmentVariables['PGS_MUTE'] = '1'
    # Debug ビルドが使う assimp-vc143-mtd.dll はプロジェクトのフォルダにある(ワークツリーでビルドした x64\Debug には無い)ので、探す所に足す
    $psi.EnvironmentVariables['PATH'] = (Join-Path $script:RepoRoot 'party_gun_shiled') + ';' + $psi.EnvironmentVariables['PATH']
    foreach ($k in $GameEnv.Keys) { $psi.EnvironmentVariables[$k] = [string]$GameEnv[$k] }
    return [System.Diagnostics.Process]::Start($psi)
}

# 自分で起動したプロセスだけを止める
function Stop-PgsProcesses($Processes)
{
    foreach ($p in @($Processes))
    {
        if ($p -and -not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
    }
}

# その UDP のポートを使っているプロセスの PID(誰も使っていなければ 0)
function Get-PgsUdpOwner([int]$Port)
{
    $owner = Get-NetUDPEndpoint -LocalPort $Port -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($owner) { return [int]$owner.OwningProcess }
    return 0
}

# サーバーを起動し、ゲームのポートを本当にこのサーバーが取れたか確かめる。
# 別の作業(ほかのワークツリーで動かした台本など)が同じポートでサーバーを動かしていると、こちらのサーバーはポートを取れない。
# それでも Bot は「127.0.0.1:ポート」へつなぐので、向こうのサーバーの同じ部屋に入ってしまい、
# 向こうの台本が終わってサーバーを止めた時に、こちらの Bot も「つなぎ直しています」になる(docs\code_guide\83)。
# だから、空いているポートを選び、起動した後にそのポートの持ち主がこのサーバーか確かめる。先に取られていたら次のポートでやり直す。
# 返すのは @{ Process = サーバーのプロセス; Port = 取れたポート }
function Start-PgsServer([string]$Exe, [int]$FirstPort, [string]$Arguments = '', [int]$Tries = 20, [double]$TimeoutSeconds = 20)
{
    for ($i = 0; $i -lt $Tries; $i++)
    {
        $Port = $FirstPort + $i
        if ((Get-PgsUdpOwner $Port) -ne 0) { Write-Host "  ポート $Port は使われているので次へ"; continue }
        $p = Start-PgsProcess $Exe ("$Arguments --port $Port").Trim()
        $sw = [Diagnostics.Stopwatch]::StartNew()
        $owner = 0
        while ($sw.Elapsed.TotalSeconds -lt $TimeoutSeconds)
        {
            # サーバーは公開IPの問い合わせ(最大3秒)の後にポートを開く。取れなかった時は1秒おきに5回やり直してから諦める
            if ($p.HasExited) { throw "サーバーが起動の途中で終わりました: $Exe" }
            $owner = Get-PgsUdpOwner $Port
            if ($owner -ne 0) { break }
            Start-Sleep -Milliseconds 300
        }
        if ($owner -eq $p.Id) { return @{ Process = $p; Port = $Port } }
        Stop-PgsProcesses $p
        if ($owner -eq 0) { throw "$TimeoutSeconds 秒待ってもサーバーがポート $Port を開きませんでした: $Exe" }
        Write-Host "  ポート $Port は起動の間にほかのプロセス(PID $owner)に取られたので次へ"
    }
    throw "空いているポートが見つかりませんでした($Tries 個試した)"
}

# そのプロセスの窓(種類が $ClassName)が出るまで待つ。出なければ例外
function Wait-PgsWindow($Process, [string]$ClassName, [double]$TimeoutSeconds = 40)
{
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.Elapsed.TotalSeconds -lt $TimeoutSeconds)
    {
        if ($Process.HasExited) { throw "窓が出る前にプロセスが終わりました: $($Process.StartInfo.FileName)" }
        $h = [PgsCheck.Win]::FindVisibleWindow($Process.Id, $ClassName)
        if ($h -ne [IntPtr]::Zero) { return $h }
        Start-Sleep -Milliseconds 100
    }
    throw "$TimeoutSeconds 秒待っても窓($ClassName)が出ませんでした: $($Process.StartInfo.FileName)"
}

# 窓を撮って PNG に保存する。真っ黒に撮れた時は、少し待って撮り直す($Retry 回まで)。
# PrintWindow は、DirectX の窓をたまに真っ黒に撮る(docs\code_guide\06。ゲームは止まっていない)。はっきりした原因は分かっていない。
# $Scale で縮める(1 = そのまま)。返すのは「真っ黒のままだったか」
function Save-PgsShot([IntPtr]$Hwnd, [string]$Path, [int]$Retry = 3, [double]$Scale = 1.0)
{
    $bmp = $null
    for ($i = 0; $i -le $Retry; $i++)
    {
        if ($bmp) { $bmp.Dispose(); Start-Sleep -Milliseconds 200 }
        $bmp = [PgsCheck.Win]::Capture($Hwnd)
        if (-not $bmp) { return $true }
        if (-not [PgsCheck.Win]::IsBlack($bmp)) { break }
    }
    $black = [PgsCheck.Win]::IsBlack($bmp)
    try
    {
        if ($Scale -ne 1.0)
        {
            $small = New-Object System.Drawing.Bitmap ([int]($bmp.Width * $Scale)), ([int]($bmp.Height * $Scale))
            $g = [System.Drawing.Graphics]::FromImage($small)
            $g.InterpolationMode = 'HighQualityBilinear'
            $g.DrawImage($bmp, 0, 0, $small.Width, $small.Height)
            $g.Dispose()
            $bmp.Dispose()
            $bmp = $small
        }
        $bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    }
    finally { $bmp.Dispose() }
    return $black
}

# 画像を横に並べて1枚にする。上に見出しの帯を付ける。横幅が $MaxWidth を超える時は縮める
function Join-PgsImages([string[]]$Paths, [string[]]$Labels, [string]$OutPath, [int]$MaxWidth = 2400)
{
    $images = @($Paths | ForEach-Object { [System.Drawing.Image]::FromFile($_) })
    try
    {
        $gap = 8
        $band = 36
        $width = ($images | Measure-Object Width -Sum).Sum + $gap * ($images.Count - 1)
        $height = ($images | Measure-Object Height -Maximum).Maximum + $band
        $scale = [math]::Min(1.0, $MaxWidth / $width)
        $out = New-Object System.Drawing.Bitmap ([int]($width * $scale)), ([int]($height * $scale))
        $g = [System.Drawing.Graphics]::FromImage($out)
        $g.InterpolationMode = 'HighQualityBilinear'
        $g.TextRenderingHint = 'AntiAlias'
        $g.Clear([System.Drawing.Color]::FromArgb(40, 40, 40))
        $font = New-Object System.Drawing.Font 'Yu Gothic UI', ([float](18 * $scale)), ([System.Drawing.FontStyle]::Bold)
        $x = 0
        for ($i = 0; $i -lt $images.Count; $i++)
        {
            $img = $images[$i]
            if ($Labels -and $i -lt $Labels.Count)
            {
                $g.DrawString($Labels[$i], $font, [System.Drawing.Brushes]::White, [float](($x + 8) * $scale), [float](6 * $scale))
            }
            $g.DrawImage($img, [float]($x * $scale), [float]($band * $scale), [float]($img.Width * $scale), [float]($img.Height * $scale))
            $x += $img.Width + $gap
        }
        $font.Dispose()
        $g.Dispose()
        $out.Save($OutPath, [System.Drawing.Imaging.ImageFormat]::Png)
        $out.Dispose()
    }
    finally { $images | ForEach-Object { $_.Dispose() } }
}

# カンマで区切った並びを読む。`powershell -File` で動かすと「8,25」が1つの文字(日本語の設定では数の825)として渡るため、
# 引数は文字の並びで受けて、ここで分ける
function Split-PgsList([string[]]$Values)
{
    return @($Values | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
}

# ゲームに足す環境変数を読む。@{ PGS_SHOW_HITBOX = '1' } のような表でも、`powershell -File` から渡せる
# 「PGS_SHOW_HITBOX=1;PGS_HUD_PREVIEW=1」のような文字でもよい
function ConvertTo-PgsEnv($Value)
{
    if ($Value -is [hashtable]) { return $Value }
    $table = @{}
    foreach ($pair in ("$Value" -split ';')) { if ($pair -match '^\s*([^=]+?)\s*=(.*)$') { $table[$Matches[1]] = $Matches[2] } }
    return $table
}

# 撮った物を置くフォルダを作って返す(既定は tools\check\out\<種類>_<日時>。out は git に入れない)
function New-PgsOutDir([string]$OutDir, [string]$Kind)
{
    if (-not $OutDir) { $OutDir = Join-Path $PSScriptRoot ("out\{0}_{1}" -f $Kind, (Get-Date -Format 'yyyyMMdd_HHmmss')) }
    New-Item -ItemType Directory -Force $OutDir | Out-Null
    return (Resolve-Path $OutDir).Path
}

function Find-PgsMSBuild
{
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw "vswhere.exe がありません: $vswhere" }
    $msbuild = & $vswhere -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
    if (-not $msbuild) { throw 'MSBuild.exe が見つかりません(Visual Studio の C++ を入れる)' }
    return $msbuild
}

# ゲームとサーバーをビルドする(ソリューション1つで両方)
function Invoke-PgsBuild([string]$Config)
{
    $msbuild = Find-PgsMSBuild
    $sln = Join-Path $script:RepoRoot 'party_gun_shiled\party_gun_shiled.sln'
    Write-Host "  ビルド: $Config"
    & $msbuild $sln /p:Configuration=$Config /p:Platform=x64 /m /nologo /v:minimal | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "ビルドに失敗しました($Config)" }
}

param(
    [string]$HostName = '20.194.224.87',                        # AzureのVMのアドレス(管理画面からは、見ているサーバーのアドレスが来る)
    [string]$KeyFile = (Join-Path $env:USERPROFILE '.ssh\id_rsa') # VMを作った時のSSHの鍵(パスワード無しで入る)
)
# PARTY GUN SHIELD: VMのMySQLの記録を、ブラウザで見る。
# show_db_web.bat か、管理画面の「DB」タブの「ブラウザで見る」から動く。
#  1) mysql\export_db.sh をSSHでVMに送って動かし、日本語のビューの中身を受け取る(1回つなぐだけ)
#  2) db_view.html のひな形に入れて %LOCALAPPDATA%\PartyGunShield\db_view.html に書き、ふだんのブラウザで開く
# アドレスが入っているので、自分のPCの中にだけ書く(ネットには上げない)。

$ErrorActionPreference = 'Stop'
# 日本語のメッセージが崩れないように
[Console]::OutputEncoding = [Text.Encoding]::UTF8

# 失敗した時は、窓を閉じる前に読めるよう止める
function Stop-WithMessage([string]$message) {
    Write-Host ''
    Write-Host "[だめでした] $message" -ForegroundColor Red
    Write-Host ''
    [void](Read-Host 'Enterで閉じます')
    exit 1
}

# 「アドレス:ポート」で来た時は、SSHにはアドレスだけ使う
$HostName = ($HostName -split ':')[0]
$here = $PSScriptRoot                                       # このスクリプトのフォルダ
$exportScript = Join-Path $here 'mysql\export_db.sh'         # VMで動かす書き出し
$template = Join-Path $here 'db_view.html'                   # ページのひな形

if (-not (Test-Path $KeyFile)) { Stop-WithMessage "SSHの鍵がありません: $KeyFile`nこのPCからはAzureのVMに入れません。" }
foreach ($f in $exportScript, $template) { if (-not (Test-Path $f)) { Stop-WithMessage "ファイルがありません: $f" } }
$ssh = (Get-Command ssh.exe -ErrorAction SilentlyContinue)  # Windowsに入っているOpenSSH
if ($null -eq $ssh) { Stop-WithMessage 'ssh.exe が見つかりません(Windowsの「OpenSSH クライアント」が要ります)。' }

Write-Host "AzureのVM($HostName)から記録を取り出しています…"

# --- 1) VMで書き出しを動かす。スクリプトは標準入力で渡し、出力はバイトのまま受け取る(日本語が崩れないように) ---
$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $ssh.Source
$psi.Arguments = "-i `"$KeyFile`" -o ConnectTimeout=15 -o BatchMode=yes azureuser@$HostName `"bash -s`""
$psi.UseShellExecute = $false
$psi.RedirectStandardInput = $true
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError = $true
$p = [System.Diagnostics.Process]::Start($psi)
$out = New-Object System.IO.MemoryStream                    # 受け取った記録
$copy = $p.StandardOutput.BaseStream.CopyToAsync($out)      # 出力は別に読み続ける(詰まらないように)
$errText = $p.StandardError.ReadToEndAsync()                # エラーの文
# Linuxで動くよう改行をLFにして送る
$body = [IO.File]::ReadAllText($exportScript, [Text.Encoding]::UTF8) -replace "`r`n", "`n"
$bytes = (New-Object System.Text.UTF8Encoding($false)).GetBytes($body)
$p.StandardInput.BaseStream.Write($bytes, 0, $bytes.Length)
$p.StandardInput.Close()
if (-not $p.WaitForExit(60000)) { $p.Kill(); Stop-WithMessage 'VMから60秒たっても返事がありません。' }
$copy.Wait()
$raw = [Text.Encoding]::UTF8.GetString($out.ToArray())       # 記録(タブ区切り)
if ($p.ExitCode -ne 0 -or $raw -notmatch '#TABLE') {
    Stop-WithMessage ("VMから記録を受け取れませんでした(終了コード $($p.ExitCode))。`n" + $errText.Result.Trim())
}

# --- 2) ひな形に入れて書き出し、開く ---
$html = [IO.File]::ReadAllText($template, [Text.Encoding]::UTF8)
# 記録はJavaScriptの文字列として埋める(引用符や「</script>」で崩れないよう、JSONの文字列にする)
$literal = ConvertTo-Json $raw -Compress
$literal = $literal.Replace('</', '<\/')
$html = $html.Replace('__DB_DATA__', $literal)
$outDir = Join-Path $env:LOCALAPPDATA 'PartyGunShield'       # ゲームの設定と同じフォルダ
New-Item -ItemType Directory -Force $outDir | Out-Null
$outFile = Join-Path $outDir 'db_view.html'
[IO.File]::WriteAllText($outFile, $html, (New-Object System.Text.UTF8Encoding($false)))
Start-Process $outFile
Write-Host "ブラウザで開きました: $outFile" -ForegroundColor Green
Start-Sleep -Seconds 2

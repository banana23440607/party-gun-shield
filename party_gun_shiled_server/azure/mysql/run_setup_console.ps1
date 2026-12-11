param([string]$HostName = '20.194.224.87', [string]$KeyFile = "$env:USERPROFILE\.ssh\id_rsa")
# PARTY GUN SHIELD: AzureのVMへMySQLを入れる手順を、見える窓で順に動かす。
# 1) 設定と表のファイルをVMへ送る → 2) VMの上で setup_mysql.sh を動かす(説明とコマンドを出しながら)
# この窓だけ、クリックしても「選択」モードで止まらないようにする(Windowsの設定は変えない)
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class PgsConsole {
  [DllImport("kernel32.dll")] public static extern IntPtr GetStdHandle(int h);
  [DllImport("kernel32.dll")] public static extern bool GetConsoleMode(IntPtr h, out uint m);
  [DllImport("kernel32.dll")] public static extern bool SetConsoleMode(IntPtr h, uint m);
}
"@
$inHandle = [PgsConsole]::GetStdHandle(-10)  # 入力のハンドル
$mode = 0
if ([PgsConsole]::GetConsoleMode($inHandle, [ref]$mode)) { [void][PgsConsole]::SetConsoleMode($inHandle, ($mode -band (-bnot 0x40)) -bor 0x80) }  # 0x40=クイック編集を外す、0x80=拡張フラグ
chcp 65001 > $null
[Console]::OutputEncoding = [Text.Encoding]::UTF8
$Host.UI.RawUI.WindowTitle = 'PARTY GUN SHIELD - MySQL setup'
$dir = $PSScriptRoot  # このスクリプトのフォルダ(送るファイルもここにある)

function Show-Step([string]$title, [string]$note) {
    Write-Host ''
    Write-Host "=== $title ===" -ForegroundColor Yellow
    if ($note) { Write-Host $note -ForegroundColor Green }
    Start-Sleep -Seconds 3
}
function Show-Command([string]$text) {
    Write-Host "PS> $text" -ForegroundColor Cyan
    Start-Sleep -Milliseconds 1500
}

Show-Step 'AzureのVMにMySQLを入れる' 'このPCから、SSHの鍵(パスワード無し)でVMへつないで作業する'
Show-Step '準備: 設定と表のファイルをVMへ送る' 'scp = SSHでファイルを送るコマンド'
Show-Command "ssh azureuser@$HostName 'mkdir -p ~/pgs_db'"
ssh -i $KeyFile -o ConnectTimeout=20 "azureuser@$HostName" 'mkdir -p ~/pgs_db'
Show-Command "scp zz-partygun.cnf schema.sql views_ja.sql show_db.sh setup_mysql.sh azureuser@${HostName}:~/pgs_db/"
scp -i $KeyFile -o ConnectTimeout=20 "$dir\zz-partygun.cnf" "$dir\schema.sql" "$dir\views_ja.sql" "$dir\show_db.sh" "$dir\setup_mysql.sh" "azureuser@${HostName}:~/pgs_db/"
Start-Sleep -Seconds 2

Show-Step 'VMの上で、入れる手順を動かす' 'ここからはVM(Ubuntu)の中の画面'
Show-Command "ssh azureuser@$HostName 'bash ~/pgs_db/setup_mysql.sh'"
ssh -t -i $KeyFile -o ConnectTimeout=20 "azureuser@$HostName" 'bash ~/pgs_db/setup_mysql.sh'
Start-Sleep -Seconds 6

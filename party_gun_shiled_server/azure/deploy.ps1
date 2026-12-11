param(
    [string]$HostName = '20.194.224.87',          # AzureのVM(rg-partygun-server / partygun-server)の公開IP
    [string]$KeyFile = "$env:USERPROFILE\.ssh\id_rsa"  # VMを作った時に az が作ったSSHの鍵(パスワードは使わない)
)
# サーバー(画面無し・審判あり)を、AzureのLinux VMへ入れ直す。
# 1) サーバーのビルドに要るソースだけをまとめる → 2) VMへ送る → 3) VMの上でビルドする → 4) 常駐しているサービスを入れ替えて起動し直す。
# 合言葉は、VMの /etc/systemd/system/partygun.service にある(ここでは触らない)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..')  # リポジトリの一番上(PartyGame)
$tgz = Join-Path $env:TEMP 'pgs_server_src.tgz'

# 1) ソース(共有コード・サーバー・クライアントの試合のルールの部分)
Push-Location $root
try {
    tar -czf $tgz shared party_gun_shiled_server/*.cpp party_gun_shiled_server/*.h party_gun_shiled_server/CMakeLists.txt `
        ThirdParty/enet/*.c ThirdParty/enet/include
} finally { Pop-Location }

# 2) 送る
scp -i $KeyFile -o ConnectTimeout=20 $tgz "azureuser@${HostName}:/home/azureuser/server_src.tgz"

# 3) 4) ビルドして入れ替える(ビルドに失敗したら、今動いているサーバーはそのまま)
$remote = @'
set -e
# Windowsのtarで固めたフォルダが読み取り専用で展開されることがあり、次の入れ直しで消せなくなるため、書けるようにしてから消し、展開後も書けるようにする
chmod -R u+w pgs 2>/dev/null || true
# Windowsのtarが付ける拡張の見出し(SCHILY.fflags)の警告は、エラー出力に出て止まって見えるので出さない
rm -rf pgs && mkdir pgs && tar --warning=no-unknown-keyword -xzf server_src.tgz -C pgs && chmod -R u+w pgs
cd pgs/party_gun_shiled_server
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release > /dev/null
# VMはメモリが1GB弱で、MySQL(約140MB)も動いているので、2本同時にコンパイルすると足りなくなる。1本ずつにする
cmake --build build -j1 2>&1 | grep -E 'error|Built target' || true
test -x build/party_gun_shiled_server
sudo systemctl stop partygun
sudo cp build/party_gun_shiled_server /opt/partygun/
sudo systemctl start partygun
sleep 2
systemctl is-active partygun
journalctl -u partygun -n 6 --no-pager -o cat
'@
ssh -i $KeyFile -o ConnectTimeout=20 "azureuser@$HostName" ($remote -replace "`r`n", "`n")

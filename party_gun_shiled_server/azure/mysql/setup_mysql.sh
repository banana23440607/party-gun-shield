#!/bin/bash
# PARTY GUN SHIELD: AzureのVMにMySQLを入れて、軽くする設定・DB・表を作る(2026-11-20)。
# 何をしているか見て覚えられるよう、1つずつ説明とコマンドを出してから動かす。
# 前もって ~/pgs_db/ に zz-partygun.cnf と schema.sql を送っておくこと(record_mysql_setup.ps1 が送る)
set -e
C='\e[1;36m'   # コマンドの色(水色)
Y='\e[1;33m'   # 見出しの色(黄色)
G='\e[0;32m'   # 説明の色(緑)
N='\e[0m'
step() { echo; echo -e "${Y}=== $1 ===${N}"; [ -n "$2" ] && echo -e "${G}$2${N}"; sleep 3; }
run()  { echo -e "${C}\$ $*${N}"; sleep 1.5; eval "$@"; sleep 2; }
mem()  { ps -o rss=,comm= -C mysqld 2>/dev/null | awk '{printf "mysqld のメモリ: %.0f MB\n", $1/1024}'; }

step "0. 今のVMのようす" "メモリは全部で0.9GB。ゲームのサーバーも同じVMで動いている"
run "free -h"

step "1. 軽くする設定を、入れる前に置いておく" "入れた直後の最初の起動から、この設定で動く(使わない機能を切ってメモリを減らす)"
run "sudo mkdir -p /etc/mysql/mysql.conf.d"
run "sudo cp ~/pgs_db/zz-partygun.cnf /etc/mysql/mysql.conf.d/zz-partygun.cnf"
run "grep -v '^#' /etc/mysql/mysql.conf.d/zz-partygun.cnf | grep -v '^\$'"

step "2. MySQLを入れる" "apt(Ubuntuの部品の入れ方)で、MySQLのサーバーと、C++からつなぐための部品(libmysqlclient-dev)を入れる"
run "sudo apt-get update -qq"
run "sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq mysql-server libmysqlclient-dev > /tmp/mysql_install.log 2>&1 && tail -n 4 /tmp/mysql_install.log"
run "mysql --version"

step "3. 動いているか・どれだけメモリを使っているか" "systemd(Linuxの常駐の仕組み)で動いている。ゲームのサーバーと同じ仕組み"
run "systemctl is-active mysql"
run "mem"
run "free -h"

step "4. 設定が効いているか" "SHOW VARIABLES で、今動いているMySQLの設定を見る"
run "sudo mysql -e \"SHOW VARIABLES WHERE Variable_name IN ('performance_schema','innodb_buffer_pool_size','log_bin','mysqlx','max_connections','bind_address','skip_name_resolve','event_scheduler');\""

step "5. DBと、ゲームのサーバー用のユーザーを作る" "auth_socket: パスワードを使わず、Linuxのユーザー(azureuser)そのものを本人確認に使う。ゲームのサーバーもazureuserで動いている"
run "sudo mysql -e \"CREATE DATABASE IF NOT EXISTS partygun CHARACTER SET utf8mb4;\""
run "sudo mysql -e \"CREATE USER IF NOT EXISTS 'azureuser'@'localhost' IDENTIFIED WITH auth_socket;\""
run "sudo mysql -e \"GRANT SELECT, INSERT, UPDATE ON partygun.* TO 'azureuser'@'localhost';\""
run "sudo mysql -e \"SHOW GRANTS FOR 'azureuser'@'localhost';\""

step "6. 表を作る" "schema.sql に書いた4つの表: players / sessions / matches / match_players"
run "sudo mysql partygun < ~/pgs_db/schema.sql"
run "sudo mysql partygun -e 'SHOW TABLES;'"
run "sudo mysql partygun -e 'DESCRIBE sessions;'"
run "[ -f ~/pgs_db/views_ja.sql ] && sudo mysql partygun < ~/pgs_db/views_ja.sql && echo 日本語のビューを作った || true"

step "7. azureuserで、パスワード無しでつなげるか" "sudo を付けずに、ふつうのユーザーとしてつなぐ"
run "mysql partygun -e 'SELECT CURRENT_USER() AS who, UTC_TIMESTAMP() AS utc_now;'"

step "8. まとめ: メモリ" "ゲームのサーバーとMySQLが、同じVMに収まっているか"
run "mem"
run "free -h"
echo
echo -e "${Y}=== おわり ===${N}"

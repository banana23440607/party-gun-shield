#!/bin/bash
# PARTY GUN SHIELD: VMのMySQLの記録を、日本語のビューで見る(2026-11-20)。show_db.bat から呼ぶ。
# VMの中で直接: bash ~/pgs_db/show_db.sh
Y='\e[1;33m'; N='\e[0m'
echo -e "${Y}=== 入室記録(新しい順に30件・日本時間) ===${N}"
mysql partygun -t -e 'SELECT `番号`, `名前`, `入った時刻`, `出た時刻`, `いた分数`, `家や学校の中のアドレス`, `インターネット側のアドレス`, `回線`, `ping平均`, `合言葉` FROM `入室記録` ORDER BY `番号` DESC LIMIT 30;'
echo
echo -e "${Y}=== 遊んだ人(最後に来た順) ===${N}"
mysql partygun -t -e 'SELECT * FROM `遊んだ人` ORDER BY `最後に来た時刻` DESC LIMIT 30;'
echo
echo -e "${Y}=== 試合(新しい順に10件) ===${N}"
mysql partygun -t -e 'SELECT * FROM `試合` ORDER BY `試合の番号` DESC LIMIT 10;'
echo
echo -e "${Y}=== 試合の成績(新しい試合から60人分) ===${N}"
mysql partygun -t -e 'SELECT `試合の番号`, `名前`, `陣営`, `撃破`, `盾破壊`, `パリィ`, `やられた`, `一番のふっとび%` FROM `試合の成績` ORDER BY `試合の番号` DESC, `陣営`, `撃破` DESC LIMIT 60;'

#!/bin/bash
# PARTY GUN SHIELD: VMのMySQLの記録を、ブラウザで見るために書き出す(2026-11-24)。show_db_web.ps1 から送って動かす。
# 日本語のビュー(views_ja.sql)を、そのまま表ごとに「タブ区切り」で出す。列はビューが決めるので、ここに列の名前は書かない。
# 出し方: 「#TABLE 名前」の行のあとに、1行目が列の名前、2行目から中身(mysql -B の形。空はNULL、改行とタブは \n \t)。
# VMの中で直接: bash ~/pgs_db/export_db.sh > db.tsv

set -e
# 書き出した時刻(日本時間)
echo "#CREATED $(TZ=Asia/Tokyo date '+%Y/%m/%d %H:%M:%S')"
# 表ごとに出す(名前の順はページのタブの順)
for view in 入室記録 遊んだ人 試合 試合の成績; do
  echo "#TABLE ${view}"
  mysql partygun -B -e "SELECT * FROM \`${view}\`;"
done

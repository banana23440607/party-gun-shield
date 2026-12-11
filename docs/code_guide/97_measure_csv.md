# 97 発表資料の実測データを取る(サーバーの計測CSV・net_load.ps1)

(2026-12-05、ブランチ `measure/server-numbers`)

11/14 の講評で「サーバー側として押す」「実測データ(パケット・費用・負荷)を見せる」と言われた。
資料に貼る数字を同じ物差しで何回でも取れるように、サーバーに「1秒ごとの計測の記録」を足し、人数を変えて測る台本を作った。
測った結果は [docs/measurements](../measurements/README.md) にある。

## 1. 前からあった測り方と、足りなかった所

| 前からある物 | 測れる物 | 足りなかった所 |
|---|---|---|
| サーバーの管理画面 | 受信・送信・CPU・ループ最大・メモリ・種類ごとの内訳 | 今の値が見えるだけで、残らない |
| サーバーのログ(10秒ごとの「試合中」の行・試合の終わりの「試合の通信」) | 受信・送信・CPU・メモリ、試合の終わりに種類ごとの内訳 | 10秒ごと。内訳は5分の試合が終わるまで出ない。1周の処理時間は出ない |
| `tools/netlab`(LagProxy・NetTraceAnalyze) | 擬似的に遅い回線・画面どうしの食い違い | サーバーの負荷は測らない |
| 負荷を測る道具(`party_gun_shiled_loadtest`) | bot を何十人もつないだ時の中継の遅れ・途切れ | 画面を描く本物のゲームではない(状態を送るだけ)。既定の行き先が Azure の本番 |

## 2. サーバーに足した物: `--measure-csv FILE`

起動の指定 `--measure-csv FILE` を付けた時だけ、1秒に1行 CSV を書く(Windows 版 `main.cpp` と Linux 版 `main_headless.cpp` の両方)。
書くのは `GameServerMeasure.cpp`(新しいファイル)。`GameServer::OnEverySecond` の中で、CPU とメモリを読んだ直後に呼ぶ。

| 列 | 中身 |
|---|---|
| `t_s` / `players` / `in_match` | 起動からの秒・合言葉の合った接続の数・試合中の部屋があるか |
| `cpu_pct` | 直近1秒の CPU(1コア分を100%。管理画面と同じ値。Windows 版は管理画面を描くスレッドの分も入る) |
| `loop_ms_avg` / `loop_ms_max` / `loops` | 通信のスレッドの1周(受け取る・審判を進める・まとめて送る)にかかった処理時間の平均・最大と、1秒に回った数。待っている時間は入れない |
| `mem_mb` / `private_mb` | メモリ(ワーキングセット・このプロセスだけの分) |
| `wire_out_B` `wire_out_pk` `wire_in_B` `wire_in_pk` | **実際の UDP**(ENet の合計。圧縮後。IP と UDP の見出し28バイトを通数から足した)。1秒あたりのバイトと通数 |
| `app_in_B` / `app_out_B` / `app_out_pk` | ゲームの中身の量(圧縮前・見出し無し) |
| `bundle_B` / `bundle_pk` | 配った量のうち、状態のまとめ(1/60秒ごとに全員の状態を1通にした物)の分 |
| `in_<種類>_pk` / `in_<種類>_B` | 受け取った物の種類ごとの内訳(State・Fire・Knock・Parry・Ping・Pong……。`PacketKind` と同じ並び) |

前の行との差を、経った秒で割って1秒あたりにしている。ENet の合計は32ビットなので、差は32ビットで取る(あふれて0に戻っても正しい)。

少し気を付けた所:

- **ファイルの開き方**: `fopen_s` で開くと、書いている間はほかのプロセスが読めない(最初に試した時、台本が「使われています」で止まった)。台本は試合が始まったかを途中の行で見るので、Windows では `_fsopen(..., _SH_DENYNO)` で開く
- **毎行 `fflush`**: 台本はサーバーを外から止める(`Stop-Process`)ので、閉じる処理が走らない。書いた行がファイルに残るよう、1行ごとに書き出す
- **1周の処理時間の平均**: 前は「1秒の中で一番長い周回」だけを持っていた。合計と回数も持つようにした(`RunClock::loopMsSum` / `loopCount`)
- 状態のまとめの量は、`FlushStateBundles` で送った所で数える(`MeasureState::bundleBytes`)

付けない時は何もしない(ファイルが無ければ、毎秒 `nullptr` を見るだけ)。

## 3. 台本: `tools/check/net_load.ps1`

人数ごとにサーバーを起動し直し、Bot を人数分つないで試合を自動で始め、試合中の決まった秒の平均をまとめる。

```powershell
powershell -ExecutionPolicy Bypass -File tools\check\net_load.ps1 -Players 2,4,8 -Seconds 60
```

1. サーバーを `--room TEST --measure-csv ... --log-file ...` で起動する。ポートは 13100 から空いている所を選び、本当にこのサーバーが持っているか確かめる([83](83_disconnect_port_clash.md) と同じ `Start-PgsServer`。ほかの作業の 12999 とぶつからない)
2. Bot を `--demo-bot --demo-autostart 人数` で人数分起動する。`PGS_MUTE=1`(音なし)と `PGS_FPS_LOG`(Bot の1秒ごとのフレーム数)を付ける。窓は幅480に縮めて4つずつ並べる
3. サーバーの CSV の `in_match` が 1 になったら試合が始まったとみなし、`-Seconds` 秒待つ(その間、全員が動いているか見る)
4. 自分で起動したプロセスだけを止め、**試合が始まって3秒後から `-Seconds` 秒**の行を平均する(入場の揺れを除く)
5. `summary.csv`(1回1行)と `kinds.csv`(種類ごとの内訳)に足す

| 指定 | 意味 |
|---|---|
| `-Players 2,4,8` | 測る人数(カンマで区切る) |
| `-Seconds 60` | 試合中に測る秒。長い Bot 対戦はしない(1回1〜2分) |
| `-DelayMs 100 -JitterMs 20 -LossPercent 2` | Bot ごとに LagProxy([76](76_lagproxy.md))を挟み、遅れ・ゆらぎ・ロスを入れる。LagProxy が通した量は `proxyN.csv` |
| `-Config Debug` | Debug の exe を使う(既定は Release) |
| `-Label lag100` | まとめの表に出す名前の頭 |

まとめの表で見る所:

- `per_down_KBps` / `per_up_KBps`: 1人あたりの受信・送信(サーバーの送信・受信を人数で割った物)
- `min_players`: 測る間に一番少なかった人数。人数より少なければ、誰かが切れた(`note` にも書く)
- `bot_fps_avg`: Bot の1秒あたりのフレーム数。クライアントは毎フレーム(変化があれば)状態を送るので、ここが下がると送る量も下がる。8人を1台で動かす時に、PC が足りているかの目安

止めたプロセスは、終わるまで待ってから記録を読む(4人の回で、止めた直後の Bot がまだ FPS の記録を持っていて「使われています」で読めなかった)。記録は書く側を妨げない開き方で読む(`Read-SharedCsv`)。

## 4. 多い人数: `tools/check/server_load.ps1`

本物のゲームを1台で何十個も動かすのは無理なので、多い人数は前からある負荷を測る道具([78](78_loadtest_run.md)。画面を描かずに状態を1秒60回送る bot)で測る。

```powershell
powershell -ExecutionPolicy Bypass -File tools\check\server_load.ps1      # 8→16→24→32→40人・1段15秒
```

- 手元のサーバーを `--measure-csv` 付きで起動し、道具を `--host 127.0.0.1 --port <そのポート> --start --exit-when-done` で動かす。**道具の既定の行き先は Azure の本番なので、必ず `--host` と `--port` を渡す**
- 道具が exe の隣に保存した段ごとの結果(中継の遅れ・判定)を置き場へ移し、サーバーの記録を人数ごとに平均して `load_steps.csv` にする(その人数になってから最初の3秒は除く)
- 道具は `party_gun_shiled.sln` に入っていないので、先に `party_gun_shiled_loadtest.vcxproj` を Release でビルドする

## 5. グラフ: `tools/check/net_chart.ps1`

```powershell
powershell -ExecutionPolicy Bypass -File tools\check\net_chart.ps1 -InDir tools\check\out\netload_<日時>
```

`docs/measurements/` に `traffic_per_player.png`(1人あたりの通信量)・`server_load.png`(1周の処理時間)・`kinds.png`(合図の種類ごとの内訳)を作る。
`-LoadCsv` に負荷を測る道具で取った人数ごとのまとめを渡すと、サーバーの負荷のグラフに多い人数も並べる。
作り方は `tools/netlab/chart.ps1` と同じ(.NET の Chart)。

## 6. 確かめたこと

- Release のゲーム・サーバー・負荷を測る道具を警告・エラーなしでビルド(出た警告は前からある ENet の物だけ)
- `net_load.ps1 -Players 2 -Seconds 15` で試し、サーバーの CSV が1秒に1行増えること・試合の始まりを見つけること・平均の値がサーバーのログの10秒ごとの行(「実際のUDP」)と同じくらいになること(CSV 6.1 / 5.4KB/秒 ⇔ ログ 6.1 / 5.4KB/秒)を見た
- 測った結果(2・4・8人・各60秒 / 8→40人 / 擬似遅延2条件 / 費用)は [docs/measurements](../measurements/README.md)。主な数字:

| 測った物 | 結果 |
|---|---|
| 1人あたりの通信量(8人) | 受信 11.7KB/秒・送信 4.6KB/秒。1人に届く通数は2人→8人で 70→82通/秒(まとめて送るため増えない) |
| サーバーの1周の処理(40人) | 平均 0.23ms・最大 5.6ms(持ち時間 16.7ms)。中継の遅れの95%が 18ms |
| 擬似遅延(片道150ms・±30ms・ロス3%・4人) | 45秒の間に誰も切れず、試合が続いた |
| 費用 | 月 3,703円(VM 1,254・ディスク 1,868・IP 581) |

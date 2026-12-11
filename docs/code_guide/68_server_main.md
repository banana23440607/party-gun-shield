# 68 サーバーの起動の所(main.cpp の main)を分ける

(2026-12-02、ブランチ `refactor/split-server-main`)

Windows 版のサーバーの入口 `main` は約147行あり、「起動オプションを読む」「見るだけの起動」「ポートを決める」「古いサーバーを止める」「サーバーのオプションを当てはめる」「管理画面を作る」「中継のスレッドと、Azure からまとめを取るスレッドを動かす」が順に書かれていました。

## 1. 分けた後の main

```cpp
int main(int argc, char** argv)
{
    画面のピクセルの決まり
    ServerMonitor monitor;
    const OpenTabs tabs = ReadOpenTabs(argc, argv);         // 起動した時に開いておくタブ
    「--watch HOST」があれば return RunWatchOnly(...);     // 見るだけの起動
    const int gamePort = ReadGamePort(argc, argv);          // 「--port N」
    (決まりのポートの時だけ、古いサーバーを止める)
    GameServer server(monitor);
    ApplyServerOptions(server, monitor, argc, argv);        // --room・--rooms・--no-referee など
    CreateServerWindow(window, tabs);                       // 管理画面を作る
    中継のスレッド・Azure からまとめを取るスレッドを動かし、窓が閉じるまで待つ
    片付け
}
```

| 部品 | すること |
|---|---|
| `OpenTabs` / `ReadOpenTabs` | `--open-details` / `--open-losses` / `--open-memory` / `--open-db` を読み、4つの値を1つの箱にまとめる(前はばらばらの4つの変数) |
| `CreateServerWindow` | 開いておくタブを伝えてから管理画面を作る。作れなければ知らせを出す(前は見るだけの起動と、ふつうの起動に同じ7行が2回書かれていた) |
| `RunWatchOnly` | 見るだけの起動: 見る係のスレッドと管理画面だけを動かす |
| `ReadGamePort` | `--port N` を読む(範囲の外なら決まりのポート) |
| `ApplyServerOptions` | 合言葉・部屋の数・審判なし・圧縮なし・巻き戻しの効き・ログのファイル、をサーバーに当てはめる |

中継のスレッドと、Azure からまとめを取るスレッドを動かす所は、片付けの順番(止める → 待つ → 片付ける)と一緒に読めるよう、`main` に残しました。

## 2. 確かめたこと

- Windows 版のサーバーを Debug でビルドし、警告・エラーなし(main.cpp は Windows 版だけ。Linux 版の入口は別の `main_headless.cpp`)
- 起動オプションで開くタブを決められることが分かったので、ここで、前に分けた管理画面のタブ([64](64_server_db_tab.md) の DB・[65](65_server_player_cards.md) の札・[66](66_server_losses_tab.md) のロス)もまとめて見比べた。
  - 「前」= DB のタブを分ける前の管理画面のファイルと、分ける前の main.cpp で作った exe
  - 「後」= 今の exe
  - それぞれで、`--open-losses` で開いたサーバー(Bot 2人の試合)・`--open-db` で開いたサーバー・`--watch` で見るだけの窓を、同じ秒に撮って並べた
- 結果:
  - ロスのタブ・見るだけの窓は、前と後で同じに出た(数字は撮った瞬間の違いだけ)
  - **DB のタブで、後の方だけ一番上の「VMのMySQL(partygun)のまとめ ○○時点」の1行が抜けていた。** [64](64_server_db_tab.md) で分けた時の台本の間違いだったので、ここで元の行に戻し、撮り直して前と同じに出ることを見た(詳しくは 64 の「後で見つけた抜け」)

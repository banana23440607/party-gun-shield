# 61 サーバーの「回り続ける所」(Run)を分ける

(2026-12-02、ブランチ `refactor/split-server-run`)

ここからはサーバー側です。`GameServer::Run` はサーバーが動いている間ずっと回り続ける周回で、約255行ありました。
「待つ → 届いた物を処理する → 審判を進める → まとめて送る → 決まった間隔の仕事」が1つの関数の中に全部書かれていたので、仕事ごとの関数に分けました。

## 1. 分けた後の Run

```cpp
while (動いている間)
{
    WaitForTraffic(...);        // 何か届くか、次にまとめて送る時刻まで待つ
    AnswerDiscover();           // (届いていれば)LAN探索に答える
    ServiceEnetEvents();        // つないだ・切れた・届いたを全部処理する
    TickRoomReferees(now);      // 部屋ごとに審判を進め、出た合図を送る
    (1/60秒ごと) まとめて送る
    enet_host_flush(...);       // 積んだパケットをすぐ送り出す
    (1/4秒ごと) 管理画面の値を写す + UpdateRefereeLatencies();
    (1秒ごと)   OnEverySecond(now, clock);
    (見ている人がいれば) 管理画面へ様子を送る
    RecordFinishedMatches();    // 決着した試合を記録する係へ渡す
    この周回にかかった時間を測る
}
```

上から読むだけで、1周の間にサーバーが何をしているかが分かる形にしました。

## 2. 分けた部品

| 部品 | すること |
|---|---|
| `WaitForTraffic` | LAN探索の口とゲームの通信の口の両方で待ち、どちらかに届いた瞬間に起きる(前に「最大約15.6ミリ秒寝てしまう」問題を直した所。その説明もそのまま付けてある) |
| `AnswerDiscover` | 「DISCOVER:合言葉」に、サーバーの場所を答える |
| `ServiceEnetEvents` | ENet に溜まっている出来事を全部取り出し、種類ごとに下の3つへ渡す |
| `OnPeerConnect` / `OnPeerDisconnect` | つないだ時・切れた時の片付けと記録 |
| `TickRoomReferees` | 部屋ごとに審判を1歩進め、出た合図(命中・吹っ飛ばし等)をその部屋の全員へ送る |
| `UpdateRefereeLatencies` | 審判が「遅れを差し引く」ために使う、各プレイヤーの片道の遅れを更新する |
| `OnEverySecond` | 1秒ごとの仕事: 空いた部屋の片付け・CPUの重さ・メモリ・通信の欠け |
| `LogRoomStatus` | 試合中の部屋の様子を1行ログに出す(`OnEverySecond` から呼ぶ) |
| `RecordFinishedMatches` | 決着した試合をログに残し、記録(MySQL)する係へ渡す |

## 3. 「次にする時刻」をまとめた箱(RunClock)

前は `Run` の中に「次に統計を取る時刻」「次に1秒ごとの仕事をする時刻」「次に管理画面へ送る時刻」「次にまとめて送る時刻」「前に測ったCPU時間」「周回の一番長かった時間」などの変数が並んでいました。
部品に分けると、これらを何個も引数で渡すことになるので、`GameServer.h` に1つの箱 `RunClock` を作り、まとめて渡すようにしました。

```cpp
struct RunClock
{
    double nextStatsAt = 0.0;   // 次に管理画面の値を写す時刻
    double nextTickAt = 1.0;    // 次に1秒ごとの仕事をする時刻
    double nextWatchAt = 0.0;   // 次に管理画面へ様子を送る時刻
    double nextBundleAt = 0.0;  // 次にまとめて送る時刻
    double lastCpu = 0.0;       // 前に測った CPU 時間(重さを出すため)
    double lastLoadAt = 0.0;
    double loopMsMax = 0.0;     // 1秒の間で一番長かった周回(ミリ秒)
    ServerMonitor::LossTotals statusLoss;  // 前の1行を出した時の欠けの数
};
```

値の始まり(`nextTickAt = 1.0` など)は、前の `Run` の中の書き方と同じにしています。

## 4. 確かめたこと

- Windows 版のサーバー(管理画面つき)を Debug でビルドし、警告・エラーなし
- そのサーバーにゲームを2つ(Bot)つないで試合をさせ、15秒・30秒・45秒の時点で2つとも止まらずに動いていることを見た(中継・審判・まとめて送る所が動いていないと、Bot は止まったり画面が進まなかったりする)
- **Linux 版(Azure の VM で動く、画面の無いサーバー)はこの PC ではビルドできない**(WSL が入っていない)。使っている物は標準の C++ と、前から Linux で通っていた関数だけなので通るはずですが、次に VM へ入れ直す時に向こうでビルドして確かめます

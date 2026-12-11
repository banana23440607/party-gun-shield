# 62 サーバーの「受け取ったパケットの振り分け」(HandleReceive)を分ける

(2026-12-02、ブランチ `refactor/split-handle-receive`)

`GameServer::HandleReceive` は、ゲームから届いたパケット1件を「大きさ(と先頭の目印)」で種類を見分け、種類ごとに確かめて中継する関数です。約253行あり、9種類の処理が `if (大きさ == ○○) { … return; }` の形で縦に並んでいました。

## 1. 分けた後の HandleReceive

```cpp
void GameServer::HandleReceive(送った人, チャンネル, パケット)
{
    記録用に中身を写す → ReceivedPacket in{ ... } にまとめる
    (管理画面で見るだけの接続・「部屋をさがす」の問い合わせは、ここで短く片付ける)
    if (先頭の目印が「詰めた状態」) { ReceivePackedState(in); return; }

    if (大きさ == 試合のルール)        ReceiveMatchRules(in);
    else if (大きさ == ping/pong)      ReceivePing(in);
    else if (大きさ == 合図)           ReceiveGameEvent(in);
    else if (大きさ == プロフィール)   ReceiveProfile(in);
    else if (大きさ == 入室した人の情報) ReceiveClientInfo(in);
    else if (大きさ == 戦績の頼み)     ReceiveDbStatsRequest(in);
    else if (大きさ == 届かなかった知らせ) ReceiveLossReport(in);
    else 知らない形なので捨てる
}
```

見分ける順番は前と同じです(同じ大きさの種類があっても、前と同じ方が選ばれる)。

## 2. 種類ごとの関数

| 関数 | 届く物 | すること |
|---|---|---|
| `ReceivePackedState` | 毎フレームの状態 | 戻して、その人の部屋の処理(`HandleState`)へ渡す |
| `ReceiveMatchRules` | 試合のルール | 部屋のルールとして覚え、審判にも当てはめて、全員へ中継 |
| `ReceivePing` | 遅延の計測 | ping は全員へ、pong は宛先の人にだけ |
| `ReceiveGameEvent` | 発射・命中・パリィ等の合図 | 発射は審判へ渡して弾を作る。ばね床の着地は審判にだけ渡し、中継しない |
| `ReceiveProfile` | 名前・モデル・接続時刻 | 覚えておき、全員へ中継 |
| `ReceiveClientInfo` | 入室した人の情報 | 記録にだけ使う |
| `ReceiveDbStatsRequest` | ロビーの「戦績」の頼み | 頼んだ人にだけ返す |
| `ReceiveLossReport` | 届かなかったまとめの知らせ | 記録する |
| `RejectPacket` | (合言葉・目印が合わない物) | 捨てて、記録し、送った人へ「合言葉が違う」と知らせる |

## 3. 引数を1つの箱にまとめた(ReceivedPacket)

どの関数も「送った人・チャンネル・パケット・管理画面で見分ける番号・大きさ・写した中身」の6つを使います。毎回6つ並べると読みにくいので、`GameServer.h` に `ReceivedPacket` という箱を作り、それ1つを渡すようにしました。

前は、合言葉が合わない時の処理が関数の中のラムダ(`reject`)で、捨てる理由の文字(`"rules"` など)を受け取っていましたが、その文字はどこにも使われていませんでした(`(void)why;` で捨てていた)。関数 `RejectPacket` にした時に、この使われない文字はやめました。

合図の種類を、管理画面で数える時の分け方(`PacketKind`)に直す `switch` は、`PacketKindOfEvent` という小さな関数にしました(このファイルの中だけで使う)。

## 4. 確かめたこと

- Windows 版のサーバーを Debug でビルドし、警告・エラーなし
- そのサーバーに Bot を2つつないで試合をさせ、15秒・30秒・45秒の時点で2つとも止まらずに動いた(ルール・ping・プロフィール・状態・合図のどれかが中継されないと、ロビーから試合へ進まない・相手が動かない)
- Linux 版(Azure の VM)は、この PC ではビルドできないので、次に入れ直す時に向こうで確かめる([61](61_server_run.md) と同じ)

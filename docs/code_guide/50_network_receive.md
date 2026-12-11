# 50 受け取ったデータの処理(受信ループ・HandlePacket・HandleStateWire)を、種類ごとに分ける

(2026-12-02、ブランチ `refactor/split-network-receive`)

## 1. 受け取る流れ

サーバーから届く物は、受信用のスレッド(ゲームの画面とは別に動き続ける処理)で受け取ります。

```
受信ループ(ReceiveLoop)
  ├ 知らせの類(戦績の答え・試合のルール・サーバーからの知らせ) … HandleControlPacket   すぐ渡す
  └ それ以外(状態・合図・ping/pong)                         … DeliverWithPseudoLag  擬似遅延を通す
        └ HandlePacket(1件を種類ごとに見分ける)
              ├ 詰めた形のまとめ       … HandlePackedBundle
              ├ 1人分の詰めた状態
              ├ ping/pong            … HandlePing
              ├ 合図(発射・命中など)  … HandleGameEvent
              ├ 何人分かのまとめ       … HandleStateBundle → HandleWireArray
              ├ 名前・モデル          … HandleProfile
              └ 1人分の状態
                    └ HandleStateWire(その人の履歴に足す)
                          ├ 抜けた人を消す       … RemoveRemotePlayer
                          ├ 届く間隔の揺れを測る … MeasureArrivalJitter
                          ├ 送った時刻で並べる   … AppendBySendTime
                          └ 届いた時刻で並べる   … AppendByReceiveTime(古い版の相手)
```

前は、受信ループ(約136行)・`HandlePacket`(約184行)・`HandleStateWire`(約129行)の3つが長い関数でした。

**擬似遅延** は、F1 やロビーで「わざと回線を悪くする」設定です(遅れ・ゆらぎ・取りこぼし)。
試合のルールや「合言葉が違う」の知らせは、擬似遅延の設定そのものや案内なので待たせません。なので受信ループで先に見分けます。

## 2. 見分ける順番は変えていない

`HandlePacket` は、届いた物が何かを「先頭の目印 → 決まった大きさ → まとめ → 名前 → 1人分の状態」の順に試します。
大きさで見分ける物は、たまたま同じ大きさの別の物と取り違えないよう、この順番に意味があります。部品にした後も、同じ順で試しています。

## 3. 同じ物を1つに

| まとめた物 | 前に書いてあった所 |
|---|---|
| `NoteBundleSeq`: まとめの通し番号を数え、飛んでいたら「届かなかった」とサーバーへ知らせる | 詰めた形のまとめ・通し番号付きのまとめの2か所 |
| `HandleWireArray`: 並んだ1人分の状態を順に取り出して扱う | 通し番号付き・通し番号無しのまとめの2か所 |

## 4. 鍵(m_mutex)の持ち方

受け取った状態は、画面のスレッドも読むので、鍵(`m_mutex`)をかけてから書き換えます。
`HandleStateWire` は最初に鍵をかけ、その中で `RemoveRemotePlayer`・`MeasureArrivalJitter`・`AppendBySendTime`・`AppendByReceiveTime` を呼びます。
この4つは「鍵を持った状態で呼ぶ」決まりにして、ヘッダーにも書きました(中でもう一度鍵をかけると、止まってしまうため)。

### 古い物を使わない時

送った時刻で並べる時、前に受け取った物より古い(順番が入れ替わって届いた)物は使いません。
前は `HandleStateWire` の途中で `return` していて、その後の「古い履歴を捨てる」も飛ばしていました。
部品にした後は `AppendBySendTime` が `false` を返し、`HandleStateWire` がそこで `return` するので、同じく飛ばします。

## 5. 確かめたこと

- Debug ビルドが警告・エラーなし
- デモBot 2人の試合を40秒動かし、止まらず応答し続けた。30秒の画面で、相手(デモ2)が名前付きで、銃を持った姿で出ていた(名前・状態が届いている)。試合の時計も進んでいた

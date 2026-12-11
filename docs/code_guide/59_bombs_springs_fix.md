# 59 爆弾積み木とばね床を分け、ばね床の着地の爆発が起きない不具合を直す

(2026-12-02、ブランチ `fix/spring-landing-blast`)

## 1. 分けた形(動きは変えない。1つ目のコミット)

`UpdateBombsAndSprings`(約117行)を、次のように分けました。

```cpp
void GameScene::UpdateBombsAndSprings(float deltaSeconds)
{
    AgeBlastFx(deltaSeconds);        // 爆発の見た目を進める(0.4秒で消える)
    UpdateBombBlocks(deltaSeconds);  // 爆弾積み木: 導火線が燃え尽きたら爆発し、しばらくしたら元に戻る
    UpdateSpringPads(deltaSeconds);  // ばね床の板: 誰かが乗っている間は沈め、離れたらぽんと飛び出す
    (やられている・観戦・練習でも試合でもない時は、ここで終わり)
    TryMySpringLaunch(pos);          // 自分がばね床に乗ったら跳ねる
    MySpringLandingBlast(pos);       // 跳ねて着地したら、着地した所で爆発する
}
```

## 2. 見つけた不具合: ばね床の着地の爆発が、審判なしだと一度も起きていなかった(2つ目のコミット)

### 着地を知らせる関数の作り

`Player::ConsumeSpringLanding()` は、ばね床で跳ねて着地した時に **`true` を1回だけ返し、読んだら消える** 作りです。

```cpp
bool ConsumeSpringLanding() { const bool landed = m_springLanded; m_springLanded = false; return landed; }
```

### 前の書き方

```cpp
if (m_player->ConsumeSpringLanding() && RefereeOn())   // ← 1回目の呼び出し
{
    (審判あり: 着地した所をサーバーへ知らせる)
}
else if (m_player->ConsumeSpringLanding())             // ← 2回目の呼び出し
{
    (審判なし: 自分の画面で吹っ飛ばす人を決めて爆発させる)
}
```

審判なし(練習・審判をしないサーバー)で着地した時、

1. `if` の1回目の呼び出しが `true` を返し、**着地の印を消す**
2. `RefereeOn()` が `false` なので、`if` の中には入らない
3. `else if` の2回目の呼び出しは、印がもう消えているので `false`

となり、**着地の爆発がどちらでも起きていませんでした**。審判ありの試合では1回目で `if` に入るので、問題は出ていませんでした。

### 直した書き方

```cpp
const bool landed = m_player->ConsumeSpringLanding();  // 1回だけ読む
if (!landed) return;
if (RefereeOn())
{
    (審判あり: 着地した所をサーバーへ知らせる)
}
else
{
    (審判なし: 自分の画面で吹っ飛ばす人を決めて爆発させる)
}
```

「読んだら消える」関数は、**1回だけ呼んで変数に入れ、その値で分ける** のが決まりです。
`&&` は左から順に調べ、途中で答えが決まると残りを調べない(短絡評価)ので、`if` の条件の中で呼ぶと「呼んだけれど中に入らない」ことが起きます。

## 3. 確かめたこと

- 分けただけの段階と、直した後の両方で、Debug ビルドが警告・エラーなし
- 審判をしないサーバー(`--no-referee`)で、デモBot 2人の試合を60秒動かし、止まらず応答し続けた
- (Bot がばね床で跳ねて着地する場面は狙って起こせないので、着地の爆発そのものは画面で撮れていない。直した理由は上の流れで確かめた)

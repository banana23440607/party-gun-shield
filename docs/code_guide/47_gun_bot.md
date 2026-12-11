# 47 銃の陣営のBot(DemoBotController::UpdateGun)を、状態ごとに分ける

(2026-12-02、ブランチ `refactor/split-gun-bot`)

[46](46_shield_bot.md) の盾の陣営と同じく、**銃の陣営(拠点を攻める側)** の考えを状態ごとの関数にしました。前は約142行の `switch` の中に4つの状態が並んでいました。

| 状態 | すること | 部品 |
|---|---|---|
| 前進(Advance) | 攻めのルートの経由地点を順にたどる。敵が見えたら構えて左右に小刻みに動きながら詰める。突入した直後は撃ち合わずに走り込む | `GunAdvance` |
| 遮蔽物の裏(HoldCover) | 遮蔽物の裏で左右に顔を出して撃つ。リロード中は真後ろに隠れる | `GunHoldCover` |
| 仲間を待つ(Rally) | 拠点の手前の輪で仲間がそろうのを待ち、そろったら一斉に突入する(せーので攻める。11/20) | `GunRally` |
| 居座る(Capture) | 拠点の中をゆっくり回りながら居座る(止まっていると狙われやすいので) | `GunCapture` |

```cpp
Vector3 DemoBotController::UpdateGun(...)
{
    (撃てるか・拠点までの距離・突入してからの時間)
    switch (m_state)
    {
    case State::Advance:   return GunAdvance(...);
    case State::HoldCover: return GunHoldCover(...);
    case State::Rally:     return GunRally(...);
    case State::Capture:   return GunCapture(...);
    default:               m_state = State::Advance; return Vector3::Zero;
    }
}
```

前の `case` の中は、どれも最後に `return` していたので、塊をそのまま関数の中身にできました(字下げを1段浅くしただけ)。
それぞれの部品で使う値(調整値・今のルート・拠点の真ん中)は、部品の中で取り直しています。どれも同じフレームの中では変わらない値です。

## 確かめたこと

- Debug ビルドが警告・エラーなし
- デモBot 2人の試合を40秒動かし、止まらず応答し続けた。15秒の銃の陣営のBotの画面で、出てきた所からルートに沿って遮蔽物の方へ進んでいた

# 45 デモBotの考え(DemoBotController::Update)を、見出しごとに分ける

(2026-12-02、ブランチ `refactor/split-demo-bot-brain`)

## 1. 何をする関数か

デモBotは、人の代わりに自分のキャラを動かすコントローラーです。人の入力(`HumanController`)と同じく、
毎フレーム「どうしたいか」(`PlayerIntent`: 移動・視点・撃つ・ガード・ダッシュ・突進・持ち替えなど)を作り、`Player` に渡します。

`Update` はその「考え」の本体で、前は約366行に、`// --- 索敵 ---` などの見出しで区切られた塊が順に並んでいました。

## 2. 分けた形

```cpp
void DemoBotController::Update(uint64_t delta)
{
    (動かない時・復活した時の準備・タイマーを進める)

    const int target = UpdateTarget(range, dt);             // 索敵
    Vector3 wish = 陣営ごとの考え(UpdateGun / UpdateShield);  // 前から別の関数
    SeekItem(target, wish);                                 // アイテムを拾いに行く
    const bool finisher = SeekRingOut(target, wish);        // 場外を狙う
    WatchIncomingBlast(dt, wish);                           // 曲射の爆発への備え
    (壁・穴をよける・詰まったら横へ)

    WatchChargeThreat(target, range);                       // 溜め撃ちへの備え
    ChooseWeapon(target, dt, wantAim);                      // 武器の持ち替え
    const float aimMiss = AimAt(target, wish, dt, yawDelta);// 照準
    WishToMoveAxis(wish, yawDelta);                         // 移動の入力
    TryTackle(target, aimMiss);                             // 突進
    ChooseShotMode(target, dt);                             // 曲射
    PressButtons(target, finisher, aimMiss, dt);            // 撃つ・ガード・パリィ・リロード
}
```

「撃つ・ガード・パリィ・リロード」は、銃を持っている時(`PressGunButtons`)と盾を持っている時(`PressShieldButtons`)でさらに分けました。

### 部品の間で受け渡す値

| 値 | 意味 | どう渡すか |
|---|---|---|
| `target` | 狙う相手(`m_others` の番号。いなければ -1) | 値で渡す |
| `wish` | 進みたい方向。アイテム・場外・爆発の部品が **順に上書き** していく | 参照(`&`)で渡す |
| `finisher` | 場外へ落とせる場面か(溜め撃ちを狙う) | `SeekRingOut` が返す |
| `yawDelta` | このフレームに回る左右の角度(移動の入力を直すのに使う) | `AimAt` が参照で返す |
| `aimMiss` | 回りきれずに残る狙いのずれ(小さい時だけ撃つ・突進する) | `AimAt` が返す |

`wish` は「後の部品ほど優先」です。アイテムより場外、場外より爆発から逃げる方が強い、という順番を、呼ぶ順で表しています。

### 乱数を使う順番も同じ

Botは乱数(`Random::Float01`)で、反応の遅れ・狙いのブレ・撃つ間隔などを決めます。
塊を行の順のまま移したので、1フレームの中で乱数を引く順番も前と同じです。

## 3. 確かめたこと

- Debug ビルドが警告・エラーなし
- 台本で、見出しの行・塊の終わりの行・空行を確かめ、塊の中に `return` が無いことも確かめてから移した
- 1回目は、索敵の前の調整値(`tu`)を読む行を移し忘れてビルドが通らなかった(台本の行の範囲の書きまちがい)。直してから、デモBot 2人の試合を40秒動かし、止まらず応答し続けた。30秒の画面で、Bot が遮蔽物の裏から相手を狙って撃ち(残り1発)、相手の盾の陣営は銃に持ち替えて撃ち返していた(持ち替えの考えも動いている)

# 44 自分のキャラの1フレーム(Player::update)を、することごとに分ける

(2026-12-02、ブランチ `refactor/split-player-update`)

## 1. 何をする関数か

`Player` は自分のキャラ(人が動かしても、デモBotが動かしても同じ)です。
`update` は毎フレーム、コントローラー(人の入力・Bot)から「どうしたいか」(`PlayerIntent`)を受け取り、
視点・体の向き・移動・突進・ダッシュ・持ち替え・溜め・リロード・ガードを進めます。

前は約403行が1つの関数でした。ゲームの中で一番長い関数でした。

## 2. 分けた形

```cpp
void Player::update(uint64_t delta)
{
    if (!m_isAlive) { UpdateWhileDown(deltaSeconds); return; }  // 撃破中: 穴へ落ちる・リスポーンを待つ

    (入力を受け取る・吹っ飛び中は視点だけ・視点を動かす・移動の向きを決める・構え)

    TurnBody(move, aimForward, deltaSeconds);      // 体の向き
    UpdateTackle(aimForward, move, deltaSeconds);  // 突進
    UpdateFlight(deltaSeconds);                    // 吹っ飛び(前から別の関数)
    UpdateDash(move, deltaSeconds);                // ダッシュ
    ApplyMoveVelocity(move, deltaSeconds);         // 位置を進める

    (撃つ間隔を減らす)

    const bool weaponReady = UpdateWeaponSwitch(deltaSeconds);  // 持ち替え
    UpdateShotMode();                          // 撃つ向き(まっすぐ⇔山なり)
    UpdateCharge(weaponReady, deltaSeconds);   // 溜め撃ちの溜め
    UpdateReload(weaponReady, deltaSeconds);   // リロード
    UpdateGuard(weaponReady, deltaSeconds);    // ガード・パリィ・盾の壊れと復帰
}
```

### 部品の間で受け渡す値

| 値 | 作る所 | 使う所 | 理由 |
|---|---|---|---|
| `move`(移動の向き) | `update` | 体の向き・突進・ダッシュ・位置 | 突進中は `UpdateTackle` が0にする(参照で渡す)ので、その後のダッシュ・位置は「動いていない」扱いになる |
| `aimForward`(視点の正面) | `update` | 体の向き・突進 | 突進は出した瞬間の視点の向きへまっすぐ進む |
| `weaponReady`(今の武器を使えるか) | `UpdateWeaponSwitch` が返す | 溜め・リロード・ガード | 持ち替えの途中は、溜まらない・リロードしない・守れない |

### 順番が大事な所(変えていない)

- **突進 → ダッシュ**: 突進中はダッシュの残量を減らしも戻しもしない。`UpdateTackle` が `move` を0にしてから `UpdateDash` を呼ぶ
- **持ち替え → 溜め・リロード・ガード**: 持ち替えた瞬間に `weaponReady` が false になり、同じフレームで溜め・ガードが解ける
- **構え(`m_isAiming`)→ 体の向き → ダッシュ**: 構え中は視点の方を向き、ダッシュできない

## 3. ついでに直した所(動きは変わらない)

`Player.h` の `UpdateFlight` の宣言の行の後ろ(コメントの中)に、`m_moveVelocity` の宣言がもう一度写って紛れていました。
コメントの中なので何もしていませんでしたが、読むと宣言が2つあるように見えるので消しました(本物は少し上の行)。

## 4. 確かめたこと

- Debug ビルドが警告・エラーなし
- 台本で、塊の始まりと終わりの行・空行・塊の中に `return` などが無いことを確かめてから、行の順のまま移した
- デモBot(この `Player` を Bot が動かす)2人の試合を40秒動かし、止まらず応答し続けた。30秒の画面で、Bot が遮蔽物の裏へ動き、相手を狙って6発のうち3発撃っていた(移動・向き・撃つ・弾数が動いている)

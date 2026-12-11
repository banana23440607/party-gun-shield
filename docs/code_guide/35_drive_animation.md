# 35 1人分のアニメーション(DriveOneAnimation)を、順番の部品に分ける

(2026-12-02、ブランチ `refactor/split-drive-animation`)

## 1. 何をする関数か

毎フレーム、自分と見えている相手の1人ずつについて呼ばれ、

1. どのモーション(クリップ)を流すか決め、
2. 前のフレームと違うクリップなら、なめらかに混ぜ始め、
3. 銃・盾を持つ腕を構えの姿勢に固定し、
4. 姿勢を1フレーム分進め、
5. 手の位置(銃と盾を持たせる所)を読む

までを行います。前は約195行が1つの関数に続けて書いてありました。

## 2. 分けた形

```cpp
void GameScene::DriveOneAnimation(...)
{
    PlayerAnimSlot& slot = AnimSlotFor(playerId, animMesh);       // この人のアニメーター一式(無ければ作る)

    AnimChoice pick = PickEventAnim(playerId, animMesh, isAlive, isSelf, slot);  // 撃破・穴・調整の窓・一瞬のモーション
    if (!pick.anim) pick = PickMoveAnim(playerId, animMesh, flying);              // 無ければ 待機・歩き・走り
    const float advance = AnimAdvance(pick.anim, animDeltaSeconds, pick.playRate);

    if (pick.anim != slot.lastAnim) SwitchAnimClip(slot, animMesh, pick);  // 切り替わった瞬間

    HoldItemArm(slot, animMesh, rig, 固定するか, heldWeapon, animDeltaSeconds);
    PlayAnimFrame(slot, animMesh, pick, advance, animDeltaSeconds);
    animMesh->SetBoneOverride(nullptr, "");
    ReadHandPositions(slot, animMesh, rig);
    slot.guardBlend = StepToward(...);  // 盾を構える途中の割合
}
```

部品は .cpp の中で、呼ぶ順に並べています。

### 選んだ結果をまとめる型(AnimChoice)

前は `activeAnim`(クリップ)・`activeLoop`(ループするか)・`playRate`(再生の速さ)・`oneShotNow`(一瞬のモーションか)の
4つの変数を、関数の中のあちこちで書き換えていました。これを1つの型にまとめ、選ぶ部品が返すようにしました。

```cpp
struct AnimChoice
{
    aiAnimation* anim = nullptr;  // 流すクリップ
    bool  loop = true;
    float playRate = 1.0f;
    bool  oneShot = false;
};
```

### 選ぶ部品を2つに分けた理由

選び方には優先の順があります。

| 優先 | 場合 | 部品 |
|---|---|---|
| 1 | 穴へ落ちている | `PickEventAnim` |
| 2 | 撃破されている | `PickEventAnim` |
| 3 | F1 の「Animation Test」で選んでいる(自分だけ) | `PickEventAnim` |
| 4 | 被弾・突進の一瞬 | `PickEventAnim` |
| 5 | 吹っ飛び中・ダッシュ・歩き・止まっている | `PickMoveAnim` |

前の書き方も「1〜4で決まらなかったら(`if (!activeAnim)`)5で選ぶ」でした。なので、1〜4を「出来事」、5を「いつもの動き」として2つに分けました。
モデルに被弾のモーションが無い時などは、1〜4でクリップが空のまま返り、5で選ばれます(前と同じ)。

`PickMoveAnim` は「動きの様子」(`m_motion`。速さ・ダッシュ中か)を読むだけで何も書き換えないので、`const` の関数にしました。

### 同じ計算を1つに

| 関数(ファイルの中だけ) | 何をするか | 前に書いてあった所 |
|---|---|---|
| `AnimAdvance(クリップ, 秒, 速さ)` | このフレームに進めるキーの数(1秒あたりのキー数 × 秒 × 速さ。キー数が無いデータは60) | 1人分のアニメ・練習ダミーの2か所 |
| `StepToward(今, 目標, 1回の量)` | 目標へ少しずつ近づける(行き過ぎない) | 腕の固定の強さ・盾を構える割合の2か所 |

練習ダミーは速さ1倍なので `AnimAdvance(idleAnim, 秒, 1.0f)` です。1.0 を掛けても小数の値はまったく変わらないので、前と同じ結果になります。

## 3. 順番を変えていない所

メッシュ(モデルの形とクリップ)は、**同じモデルを選んだ人どうしで1つを共有** しています。なので、

- 腕の固定(`SetBoneOverride`)は、姿勢を進める直前に設定し、進めた直後に外す
- 手の位置は、その人の姿勢を計算した直後に読む(次の人の計算で上書きされる前に)

という順番が大事です。この順番はそのまま残しています。

## 4. ヘッダーに足した物

`HoldItemArm` と `ReadHandPositions` は「モデルごとの持ち方」(`HeldItemView::HandRig`)を参照で受け取ります。
`GameScene.h` には `namespace HeldItemView { struct HandRig; }`(そういう型がある、とだけ書く前方宣言)を足し、
`HeldItemView.h` は読ませないようにしました([34](34_debug_tabs.md) の `struct STYLE;` と同じ考え方)。

## 5. 確かめたこと

- Debug ビルドが警告・エラーなし
- 前(main)と後の exe で、Bot 2人の試合を36秒ずつ動かし、どちらも止まらず応答し続けた
  (撮った画面は、画面が消えていた時間だったのでほぼ真っ黒で、見た目の比べはできていない)
- 優先の順(1〜5)の条件・混ぜ始めの条件・腕の固定の条件を、前の書き方と1行ずつ見比べた。
  前の4つの変数(`activeAnim` など)は `pick.anim` などへ名前を置きかえただけで、計算の式と順番は同じ

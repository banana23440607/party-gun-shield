# 10 いちばん長かった関数 DrawStateHud を部品に分ける

(2026-12-02、ブランチ `refactor/split-statehud`)

## 1. 前と後

`DrawStateHud()` は、試合中の画面の部品(盾の耐久・弾数・武器スロット・ヒットマーカー…)を全部描く関数で、
**1つの関数で約755行** ありました(GameScene の中でいちばん長い)。

```cpp
void GameScene::DrawStateHud()
{
    if (観戦・ロビー・結果画面) return;

    // 部品ごとの関数。描く順番 = 重なる順番(後に描いた物ほど手前)
    DrawGuardEdgeFx();            // ガード中、画面の四辺を盾の色でにじませる      16行
    DrawStatusTags();             // 右上の札(AUTO PLAY・SPEED xN)                 39行
    DrawFirstPersonShield();      // 一人称の盾                                     85行
    DrawParryFlash();             // パリィの瞬間に画面が白く光る                     9行
    DrawScreenSparks();           // ブロック/パリィの火花                          18行
    DrawScopeVignette();          // 銃を構えている間、四隅を暗く                   23行
    DrawShieldGauge();            // 盾の耐久                                       45行
    DrawGuardIcon();              // 盾アイコン(パリィ受付・盾破壊のリング)        107行
    DrawRespawnCountdown();       // 復活までの秒数                                 57行
    DrawAmmoCount();              // 弾数とリロード                                 64行
    DrawIncomingBulletMarkers();  // 自分へ向かってくる敵の弾の印                   66行
    DrawWeaponSlots();            // 左下の武器スロット                            180行
    DrawHitMarker();              // 当たった時の×印                                28行
}
```

## 2. 分け方で気をつけたこと

### 2-1. みんなが使っていた値

前は関数の頭で、こういう値を1回だけ作り、13個の部品が下でそれを使っていました。

```cpp
const bool preview = HudLayout::IsPreview();       // F1のHUDのプレビュー中か
const bool isShield = m_player->IsHoldingShield(); // 今持っているのが盾か
const float time = static_cast<float>(ImGui::GetTime());
ImDrawList* dl = ImGui::GetForegroundDrawList();   // 一番手前の描画リスト
...(全部で10個)
```

部品を別の関数にすると、この値が見えなくなります。方法は2つありました。

| 方法 | 良い所 | 悪い所 |
|---|---|---|
| 値をまとめた構造体を作って、全部の部品に渡す | 1回だけ作る | 部品が「何を使っているか」が分からない(全部もらう) |
| **部品ごとに、使う値だけを頭で作る**(選んだ方) | 部品の頭を見れば、何を使うか分かる | 同じ値を何度か作る |

これらはどれも **同じフレームの中なら何度作っても同じ値** で、作るのも一瞬(関数を1回呼ぶだけ)なので、後の方を選びました。
台本で、部品の本文に出てくる名前だけを頭に足しています。例:

```cpp
void GameScene::DrawIncomingBulletMarkers()
{
    ImDrawList* dl = ImGui::GetForegroundDrawList();  // この部品が使うのはこれだけ
    ...
}
```

1つだけ、`previewGun`(プレビュー中に銃と盾のどちらを見せるか)が **途中の部品で作られ、後の部品でも使われていた** ので、
使う部品(盾の耐久・弾数)の両方の頭で作るようにしました。こういう「途中で作って後で使う」値は、長い関数を読む時の落とし穴です。

### 2-2. ラムダ

中にラムダが3つありました。

- `drawOutlinedText` … 中身は `PopUI::Text(dl, ...)` を呼ぶだけ → `PopUI::Text(dl, ...)` を直接呼ぶ
- `drawRing`(円弧のリング)→ ファイルの中だけの関数 `DrawProgressRing(dl, ...)` に
- `drawShieldIcon` → **どこからも使われていなかった**ので消した

### 2-3. 使われていなかった物

`drawShieldIcon` の後ろに、こう書いてありました。

```cpp
(void)drawRing;
(void)drawShieldIcon;
```

`(void)名前;` は「使っていない」という警告を消すための書き方です。盾アイコンを `PopUI::IconShield` で描くように直した時、
前のラムダが消されずに残り、警告だけ黙らせていました。
`(void)` で警告を消している所は、**本当に要るのか** を疑うきっかけになります。

## 3. 確かめ方: 前と後の exe を並べる

HUD は状態によって出たり出なかったりする(撃破中だけ・リロード中だけ…)ので、普通に遊んだ画面では全部の部品を確かめられません。
F1 の「HUD」タブには **プレビュー表示**(全部の部品を見本の値で出す)がありますが、チェックボックスなので外から押せません。

そこで、前からある `PGS_SHOW_HITBOX`(当たり判定の枠を出す)と同じ形で、
**環境変数 `PGS_HUD_PREVIEW` を付けて起動するとプレビュー表示がONで始まる** ようにしました(開発用)。

```
set PGS_HUD_PREVIEW=1
party_gun_shiled.exe ...
```

確かめた手順:

1. 分ける前の状態(この環境変数の追加だけ入れた物)をビルドして、exe を別の名前で取っておく
2. 分けた後をビルドする
3. 両方を `PGS_HUD_PREVIEW=1` で、同じ撮り方(ローカルのサーバー + Bot 2人、24秒後)で撮って並べる

→ 復活までのリング(`DrawProgressRing` を使う)・パリィの文字・拠点の告知・戦績の表が、前と同じに出た。

## 4. 確かめたこと

- Debug ビルドが警告・エラーなしで通る
- 上の前後比較

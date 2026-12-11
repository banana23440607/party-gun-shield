# 34 F1 の調整の画面(バランス・見た目のタブ)を見出しごとに分ける

(2026-12-02、ブランチ `refactor/split-debug-tabs`)

## 1. F1 の画面とは

開発中に F1 を押すと出る「Debug Tools」の窓です。タブごとに、ゲームの値(弾の速さ・吹っ飛ぶ距離・色・カメラなど)を
その場でスライダーで変えて試せます。「調整値を保存」で、次からの既定の値になります。

長いタブが2つありました。

| タブ | 長さ | 中身 |
|---|---|---|
| バランス | 約200行 | 「-- シールド側 --」「-- 銃側 --」などの見出しごとに、スライダーが並ぶ |
| 見た目 | 約170行 | 「見た目のプリセット」「描き方」「空・霧」などの見出しごとに、色やスライダーが並ぶ |

## 2. 見出しごとの関数に

画面の見出しと、関数を1対1にしました。**画面で見えている見出しの名前で、コードを探せます**。

```cpp
void GameScene::DebugTabBalance()
{
    (ホストの値が配られる説明・誰が判定しているか)
    DebugBalanceShield();       // シールド側
    DebugBalanceGun();          // 銃側
    DebugBalanceKnock();        // 共通: 吹っ飛ばしの式
    DebugBalanceBlast();        // 爆発
    DebugBalanceItems();        // アイテム
    DebugBalanceDash();         // ダッシュ
    DebugBalanceBase();         // 拠点制圧(勝敗条件)
    DebugBalanceNetwork();      // ネットワーク補間
    DebugBalanceModelHitbox();  // モデル別当たり判定
}
```

### 見出しの間で受け渡す値(見た目のタブ)

見た目のタブは、上の4つの見出しで同じ「見た目の値」(`style`)を変えていき、
どれかが変わったら最後に1回だけ `Renderer::SetStyle(style)` で反映していました。
なので、その4つの部品には `style` と `changed`(変えたか)を **参照(`&`)で渡して**、書き換えてもらうようにしました。

```cpp
STYLE style = Renderer::GetStyle();
bool changed = false;
DebugLookToyBox(style, changed);   // 変えたら changed を true にする
DebugLookPattern(style, changed);
DebugLookToon(style, changed);
DebugLookSky(style, changed);
if (changed) Renderer::SetStyle(style);   // まとめて1回だけ反映
```

`STYLE` は描画の決まり(`renderer.h`)にある型です。`GameScene.h` には `struct STYLE;`(「そういう型がある」とだけ書く前方宣言)を足しました。
参照で受け取るだけなら、中身を知らなくても宣言できるので、`GameScene.h` に `renderer.h` を読ませずに済みます([07](07_precompiled_header.md) のビルドの速さのため)。

### 人数補正のスライダー

バランスのタブには、「人数補正」の項目(1対1の時の値を動かすと、今の人数で計算し直す)用のラムダがあり、いくつもの見出しで使っていました。
ファイルの中だけの関数 `ScaledSlider` にしました。

## 3. 確かめるための環境変数(PGS_DEBUG_TAB)

F1 の画面は、ゲームの中で F1 を押さないと開きません。前と後を同じ撮り方で比べるため、

```
PGS_DEBUG_TAB=バランス   → 起動した時に F1 の窓を開き、「バランス」のタブを選ぶ
```

を足しました(`DebugUI.cpp`)。環境変数は Windows では古い文字コードで読まれることがあるので、
ワイド文字(`_wdupenv_s`)で読んでから、タブの見出しと同じ UTF-8 に直して比べています。

## 4. 確かめたこと

- Debug ビルドが警告・エラーなし
- 台本で、見出しの行・関数の終わりの行を確かめてから移した(見た目のタブの終わりを1行まちがえていて、台本が何も書かずに止まった)
- `PGS_DEBUG_TAB` でバランス・見た目のタブを開き、前(main+確かめ用の環境変数だけ)と後の exe を撮って並べた。どちらのタブも、見出し・スライダーの値・ボタンの並びが同じに出た

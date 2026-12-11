# 39 空の飾り(ArenaView::DrawBackdrop)を飾りごとに分け、ロビーのステージと道具を共有する

(2026-12-02、ブランチ `refactor/split-backdrop`)

## 1. 何を描く関数か

遊び場のまわりの空に浮かぶ、当たり判定の無い飾りです(11/17。外周を低い柵にして外が見えるようになったので、空だけだと寂しくならないように)。
試合とタイトルの両方で使います(`ArenaView` はタイトルと試合で共通のマップの見た目)。

前は約237行の1つの関数に、7種類の飾りが順に書いてありました。

| 飾り | 関数 | 動き |
|---|---|---|
| 雲の海 | `DrawCloudSea` | 遊び場の下に、球を4つ重ねた雲の塊を40個。ゆっくり行ったり来たり |
| 風船 | `DrawRisingBalloons` | 32個がゆらゆら昇り、上まで行くと下からまた出る |
| 浮島 | `DrawFloatingIslands` | 草・土・木・積み木の小さな島を8つ。ゆっくり上下 |
| 虹 | `DrawRainbow` | 北の遠くに6色の半円。平たい球を並べて帯にする |
| 気球 | `DrawHotAirBalloons` | しま模様の気球3つが、遊び場のまわりを回る |
| 柵の飾り | `DrawFenceBunting` | 柵の上に柱と玉、柱の間にひし形の旗。風でゆらゆら |
| 飛行機 | `DrawAirplane` | 高い所をぐるっと回る。プロペラが回る |

## 2. 分けた形

```cpp
void ArenaView::DrawBackdrop(float timeSeconds)
{
    (シェーダーを決める)
    const Vector3 center = 遊び場の真ん中;
    const float reach = ここより外に置く距離;
    DrawCloudSea(center, reach, timeSeconds);
    DrawRisingBalloons(center, reach, timeSeconds);
    DrawFloatingIslands(center, reach, timeSeconds);
    DrawRainbow(center, reach);
    DrawHotAirBalloons(center, reach, timeSeconds);
    DrawFenceBunting(timeSeconds);
    DrawAirplane(center, reach, timeSeconds);
}
```

描く順は前と同じです。

### 小さな道具を、ロビーのステージと共有

前は関数の中に、名前の無い小さな関数(ラムダ)が6つありました。そのうち4つと「パステルの色」の表は、
すぐ下の `DrawLobbyStage`(ロビーのステージ。ケーキのような台と風船のアーチ)にも **同じ物がもう一度** 書いてありました。

| 前(ラムダ・表) | 今 | 使う所 |
|---|---|---|
| `setColor` | `SetDecorColor(色, 光る強さ)` | 空の飾り・ステージ |
| `drawWith` / `draw` | `DrawDecorMesh(形, 置き方)` | 空の飾り・ステージ |
| `ball` | `DecorBall(位置, 大きさ)` | 空の飾り・ステージ |
| `cylinder` | `DecorCylinder(底の位置, 半径, 高さ)` | 空の飾り・ステージ |
| `avoided` | `BackdropAvoided(位置, 大きさ)` | 空の飾り |
| `rnd` | `DecorRand(番号, 種類)`(ファイルの中だけ) | 空の飾り |
| `kPastel`(2か所) | `kPastel`(ファイルの中だけ、1つ) | 空の飾り・ステージ |

2か所の `kPastel` は、6色の値がまったく同じだったので1つにしました。

`DecorRand` は「番号と種類から毎回同じ値」を返す乱数です(sin の値を大きく伸ばして小数部分だけ取る)。
本当の乱数を使わないので、**誰の画面でも同じ所に飾りが置かれます**。

## 3. 確かめたこと

- Debug ビルドが警告・エラーなし
- タイトル画面(背景に試合と同じ空の飾りが出る)を、前(main)と後の exe で同じ秒に撮って並べた。
  雲の海・風船・浮島(木と積み木)・虹・柵の柱と旗が、どちらも同じ色と形で出た(カメラの位置は模擬戦の出し物しだいで毎回違う)
- ロビーのステージ(ケーキの台・パステルの水玉・風船のアーチ)も、後の exe で撮って、ふつうに出ることを見た
- 飾りごとの塊は、ラムダの名前を置きかえた所(`rnd` → `DecorRand` など)以外は前の行のまま

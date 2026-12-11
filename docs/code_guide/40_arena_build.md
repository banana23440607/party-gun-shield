# 40 マップの見た目を作る(ArenaView::Build)を、作る物ごとに分ける

(2026-12-02、ブランチ `refactor/split-arena-build`)

## 1. 何をする関数か

試合とタイトルの最初に1回だけ呼ばれ、マップの見た目に使う物を全部作ります(形・描く物・色)。
前は約196行の1つの関数でした。

## 2. 分けた形

```cpp
void ArenaView::Build(float wallHeightScale, float outerWallHeightScale)
{
    m_pieces.clear();
    CreateWorldMaterial();                              // 地面・壁の共通の色
    BuildGround();                                      // 地面と、その下の土台
    BuildWalls(wallHeightScale, outerWallHeightScale);  // 壁・遮蔽物
    FitShadowBounds();                                  // 本物の影で囲む範囲
    BuildBaseZone();                                    // 拠点の円盤
    BuildSharedShapes();                                // 使い回す形(円盤・箱・球)
    CreatePropMaterials();                              // 足元の影・落とし穴・爆弾・ばね床の色
    BuildPits();                                        // 落とし穴のくぼみ
}
```

| 部品 | 作る物 |
|---|---|
| `BuildGround` | 遊び場の床(上面が高さ0)と、その下の厚さ5mの土台(空に浮かぶ板に見せる。11/17) |
| `BuildWalls` | マップの決まり(`MapLayout::Blocks`)の箱ごとに、壁・遮蔽物。名前で柄を決め(外周・拠点・その他・遮蔽物)、遮蔽物は置き場所から決まるパステル色 |
| `FitShadowBounds` | 壁・遮蔽物を全部囲む円。太陽から見た影の範囲に使う |
| `BuildBaseZone` | 拠点の金色の円盤 |
| `BuildSharedShapes` | 半径1mの円盤(黒・白)・1mの箱・球(粗い・なめらか)。足元の影・ばね床・爆弾・空の飾りで大きさと色を変えて使い回す |
| `CreatePropMaterials` | 足元の影・落とし穴・くぼみ・爆弾積み木・導火線・ばね床の色 |
| `BuildPits` | 穴ごとに、くぼみ(筒の壁と底)と、ふちの輪 |

### 箱1つ分の部品を作る関数(MakeBoxPiece)

床・土台・壁は、どれも「箱の形を作る → 描く物を作る → 置く所を決める」の同じ4行でした。
これを `MakeBoxPiece(幅, 高さ, 奥行き, 色, 置く所)` にまとめました。
大きさ(`size`)・柄(`lookKind`)・地面か(`isGround`)は物ごとに違うので、呼んだ側で入れます
(床だけは `size` を入れない。前からそうで、床は接地の影を作らないため)。

## 3. 1つだけ順番を変えた所

前は「足元の影・落とし穴の色 → くぼみの形 → 爆弾・ばね床の色」の順で、色を作る所が2つに分かれていました。
色は1つにまとめて(`CreatePropMaterials`)、くぼみの形(`BuildPits`)はその後にしました。
色とくぼみの形はおたがいを使わないので、作る順が変わっても結果は同じです。

## 4. 確かめたこと

- Debug ビルドが警告・エラーなし
- タイトル画面(背景で同じマップを使う)を、前(main)と後の exe で撮って並べた。床・土台・壁・遮蔽物の色・落とし穴・拠点の円盤が同じに出た

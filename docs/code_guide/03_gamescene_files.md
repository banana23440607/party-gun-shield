# 03 GameScene.cpp をファイルで分ける

(2026-12-02、ブランチ `refactor/split-gamescene-files`)

[01](01_gamescene_init.md)・[02](02_gamescene_update.md) で関数に名前を付けたので、今回は **ファイル** を分けました。
動きは変えていません。

## 1. 前と後

| ファイル | 中身 | 行数 |
|---|---|---|
| `scene/GameScene.cpp` | ロビー・練習・試合の本体(init/update/draw/dispose、弾、拠点、通信の合図…) | 11,878 → **8,185** |
| `scene/GameSceneHud.cpp`(新) | init()で登録する画面表示10個(ロビー画面・拠点ゲージ・ふっとび%・照準・盾のHUD など) | 2,319 |
| `scene/GameSceneDebugTabs.cpp`(新) | F1のデバッグタブ11個 | 1,043 |
| `scene/GameSceneHelpers.h` / `.cpp`(新) | このシーンだけで使う小さな道具(当たり判定の箱・カーソル・振動・盾の形 など) | 105 / 418 |

`GameScene.h`(クラスの宣言)は1つのままです。C++ では、1つのクラスのメンバー関数の中身を
**いくつの .cpp に分けて書いてもよい** ので、`GameSceneHud.cpp` の中身も `void GameScene::DrawLobbyMenu() { ... }` と書けます。

## 2. なぜ分けるのか: ビルドの時間

C++ は **.cpp ファイル1つ単位** でコンパイルします。1行直すと、その .cpp を最初から全部コンパイルし直します。
前は画面の文字を1か所直すだけでも、約1.2万行の `GameScene.cpp` を全部コンパイルし直していました。

Debug ビルドで「そのファイルだけを直した」時に、もう一度ビルドが終わるまでの時間(2回測った平均):

| 直したファイル | 前 | 後 |
|---|---|---|
| 画面表示(ロビー画面・HUD) | 12.7秒(GameScene.cpp) | **6.7秒**(GameSceneHud.cpp) |
| F1のタブ | 12.7秒 | **6.7秒**(GameSceneDebugTabs.cpp) |
| 本体 | 12.7秒 | **10.4秒** |
| (参考)小さいファイル(HumanController.cpp) | 4.5秒 | 4.5秒 |

- 4.5秒ぶんは、どのファイルを直しても掛かる時間(MSBuild の起動・リンク・Assets のコピー)。
- 画面の見た目を調整する時は何度もビルドするので、1回6秒速くなるのは効きます。
- 新しいファイルも 6.4〜6.7秒かかるのは、どのファイルも同じヘッダー(約40個)を読んでいるから。
  使っていないヘッダーを外せば、もう少し速くなる余地があります(次の候補)。

## 3. 分けるために必要だったこと: 名前の無い名前空間

`GameScene.cpp` の先頭には、こういう小さな道具が約420行ありました。

```cpp
namespace
{
    bool ConnectedEarlier(...) { ... }   // ホストを決める並び順
    Vector3 SelfBounds() { ... }         // 自分の体の大きさ
    void SetCursorShown(bool) { ... }    // カーソルの表示
    ...(約35個)
}
```

`namespace { }`(**名前の無い名前空間**)の中身は、**そのファイルの中からしか見えません**。
他のファイルに同じ名前の関数があってもぶつからない、という利点がありますが、
HUD を別のファイルに移すと、HUD の中で使っている `SelfBounds()` などが見えなくなってコンパイルが通りません。

そこで、次のように分けました。

| ファイル | 書く物 |
|---|---|
| `GameSceneHelpers.h` | **宣言**(関数の頭だけ)・決まった値(`constexpr`)・形の種類(`enum`)・小さな構造体 |
| `GameSceneHelpers.cpp` | **定義**(関数の中身) |

```cpp
// GameSceneHelpers.h
namespace GameSceneHelpers
{
    bool ConnectedEarlier(long long epochA, int idA, long long epochB, int idB);  // 宣言
    extern float g_selfBodyScale;                                                // 変数の宣言
}

// GameSceneHelpers.cpp
namespace GameSceneHelpers
{
    float g_selfBodyScale = 1.0f;                                                // 変数の本物は1つだけ
    bool ConnectedEarlier(long long epochA, int idA, long long epochB, int idB) { ... }  // 定義
}

// GameScene.cpp / GameSceneHud.cpp / GameSceneDebugTabs.cpp
#include "GameSceneHelpers.h"
using namespace GameSceneHelpers;   // 前と同じく ConnectedEarlier(...) と書ける
```

### 気をつけた所

- **変数 `g_selfBodyScale`(ジャンボの間の体の倍率)**
  ヘッダーに `float g_selfBodyScale = 1.0f;` と書くと、読んだファイルごとに別の変数ができてしまう
  (リンクの時に「2つある」と怒られる)。ヘッダーには `extern`(本物は別の所にある、という宣言)だけを書き、
  本物は `GameSceneHelpers.cpp` に1つだけ置いた。
- **引数の省略した時の値**(`ComputeOBBPushOut(..., bool allowVertical = true)`)
  `= true` は宣言(ヘッダー)にだけ書く。定義にも書くとコンパイルエラーになる。
- **`constexpr` の値・`enum`・構造体** は、ヘッダーに中身ごと置く(どのファイルでも同じ値として使える)。
- **`namespace Collision = PGS::GE::Collision;`**(長い名前の別名)は GameScene.cpp にも元からあるが、
  同じ名前空間を指す別名は何度書いてもよいので、そのまま。

## 4. 移し方

1. 道具(先頭の約420行)を、行番号と中身を確かめながら `GameSceneHelpers.cpp` へ移す台本を動かした。ヘッダーは手で書いた
2. ビルドが通ることを確かめた
3. 01で作った「init()で登録する関数」のかたまりを、関数名で振り分けた(`Draw` で始まる → Hud、`DebugTab` で始まる → DebugTabs)。
   21個そろっていなければ止まるようにした
4. 新しい .cpp を `party_gun_shiled.vcxproj` と `.filters`(Visual Studio のフォルダ表示)に足した

## 5. 確かめたこと

- Debug・Release の両方でビルドが警告・エラーなしで通る
- ローカルのサーバー + Bot 2人の試合で、残り時間・拠点ゲージ・ふっとび%・照準が出る(画面表示は Hud.cpp に移った物)

## 6. 説明する時のポイント

- 「1.2万行のファイルを、役割ごとに4つに分けた。画面の調整のたびのビルドが 12.7秒 → 6.7秒」と数字で言える。
- 名前の無い名前空間は「そのファイルの中だけで使う」ための物。ファイルを分けるなら、ヘッダーに宣言を出す必要がある。
- `extern` は「本物は別のファイルに1つだけある」という約束。

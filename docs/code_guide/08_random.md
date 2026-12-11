# 08 乱数を1か所にまとめる

(2026-12-02、ブランチ `refactor/one-random`)

## 1. 前はどうなっていたか

ゲーム(クライアント)で乱数を作る方法が、場所ごとにばらばらでした。

| 場所 | 作り方 | 困ること |
|---|---|---|
| 演出(土煙・火花・紙吹雪)4か所 | `std::rand() / RAND_MAX` を割る小さな関数を毎回書く | 同じ物の写しが4つ。MSVC の `rand()` は 0〜32767(15ビット)しか出ない |
| `rand() % 5` などの抽選 約10か所 | 割った余り | 少し偏る(例: 32768通りを100で割ると、0〜67が少しだけ出やすい) |
| デモ用Bot | そのファイル専用の `std::mt19937` | 別の作り方がもう1つ |
| 紙吹雪 2か所 | 手で書いた線形合同法 `seed = seed * 1664525 + 1013904223` | 同じ式の写しが2つ。アイテムの紙吹雪は種が777で固定(起動しても毎回同じ散り方の並び) |
| タイトル | `srand(時刻)` で種を入れる | タイトルを通らないと種が入らない作り |

## 2. どう直したか

`system/Core/Random.h/.cpp` を作り、ゲームの乱数を1つにしました。

```cpp
namespace Random
{
    float Float01();                    // 0以上1未満の小数
    float Range(float lo, float hi);    // lo以上hi未満の小数
    int   Int(int count);               // 0〜count-1 の整数
    unsigned int UInt();                // 大きな整数(重み付きの抽選に)
}
```

- 中身は **メルセンヌ・ツイスタ**(`std::mt19937`)。`rand()` より並びの質が良く、32ビットの値が出る。
- `Int(count)` は `std::uniform_int_distribution` を使うので、`rand() % count` のような偏りが無い。
- 種は **最初に使った時に1回だけ**、OS の乱数(`std::random_device`)と時刻から入れる。タイトルの `srand` は要らなくなった。
- 本体は関数の中の `static` 変数にした。グローバル変数にすると、ほかのファイルの初期化より先か後かが決まらず、
  起動中に使われた時に危ない(「静的初期化順序の問題」)。関数の中の static なら、最初に呼ばれた時に必ず作られる。

使う側はこうなりました:

```cpp
// 前
auto random01 = []() { return static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX); };
const Vector3 jitter((random01() - 0.5f) * 0.8f, ...);
BurstShapeType shape = static_cast<BurstShapeType>(rand() % 5);

// 後
const Vector3 jitter((Random::Float01() - 0.5f) * 0.8f, ...);
BurstShapeType shape = static_cast<BurstShapeType>(Random::Int(5));
```

直したファイル: GameSceneEffects・GameSceneFeedback・GameSceneMatchHud・GameSceneItems・TitleScene・DemoBotController。

## 3. わざと別にしている乱数

全部を1つにすればよい、というわけではありません。次の物は **理由があって** 別のままです(`Random.h` にも書いた)。

| 場所 | 別にしている理由 |
|---|---|
| サーバーの審判(`shared/Referee.h`) | 決まった種で、同じ試合なら同じ結果にする(調べ直せるように) |
| 効果音の高さのゆらぎ(`SoundManager`) | 決まった種でよい。ゲームの乱数の並びに影響させない |
| 回線の遅れのまね(`NetworkClient`) | 通信のスレッドから呼ぶ。`Random` はメインのスレッド用(同時に使うと並びが壊れる) |
| プレイヤーの番号(`GameSession`) | 64ビットの値が要る |
| `utility.cpp` の2つの関数 | 学校の配布の物で、どこからも呼ばれていない(使われていない物は、動きを確かめられないので触らない) |

## 4. 見た目が変わる所

- アイテムを拾った時の紙吹雪: 前は種が777で固定だったので、起動するたびに同じ散り方の順番だった。今は起動ごとに違う。
- ほかは、もともと乱数で決めていた物なので、見た目の傾向は同じ。

## 5. 確かめたこと

- Debug ビルドが警告・エラーなしで通る
- タイトル: 背景のBotが動き回り、カメラの撮り方が切り替わる(どちらも乱数で選んでいる)
- 試合: アイテムが出て(場所と種類は乱数)、吹っ飛ばしが起きる

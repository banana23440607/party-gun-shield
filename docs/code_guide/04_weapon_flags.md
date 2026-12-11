# 04 weaponFlags のビットに名前を付ける

(2026-12-02、ブランチ `refactor/weapon-flag-names`)

## 1. weaponFlags とは

毎フレーム送る自分の状態 `PlayerState` の中に、`int weaponFlags` という欄があります。
「溜めている?」「突進中?」「ジャンボ中?」のような **はい/いいえ** を、1つの int に詰めた物です(**ビットフラグ**)。

```
ビットの番号:  8      7        6      5      4      3       2        1       0
値:          256    128      64     32     16      8       4        2       1
意味:        スター スニーカー ジャンボ じしゃく ダンベル 吹っ飛び 突進中  曲射    溜め
```

- 立てる: `flags |= WeaponFlag::Jumbo;`(OR で足す)
- 調べる: `if (flags & WeaponFlag::Jumbo)`(AND で、そのビットだけ取り出す。0 でなければ立っている)
- 例: 溜め(1)+ジャンボ(64)なら `weaponFlags = 65`

9個の bool を別々に送るより小さく済みます。通信ではさらに16ビットに詰めて送っています
(`NetworkTypes.h` の `PlayerStateWire`)。だから使えるビットは 0〜15 番までです。

## 2. 何が困っていたか

コードの中に、ビットが **数字のまま** 書いてありました。

```cpp
if ((state.weaponFlags & 4) == 0 || !state.isAlive) continue;          // 4 って何?
const float body = (state.weaponFlags & 64) ? BalanceConfig::jumboScale : 1.0f;
if (!(me.weaponFlags & 256) || !me.alive) continue;                    // 256 って何?
```

- `4` や `256` が何かは、`NetworkTypes.h` の説明を見に行かないと分からない
- その説明も古く、128(スニーカー)と256(スター)が書かれていなかった
- 4つのファイル(ゲーム3つ + サーバーの審判 `shared/Referee.cpp`)に、調べる所が29か所、立てる所が8か所

## 3. どう直したか

### 3-1. 名前を1か所に

`shared/WeaponFlags.h` を作りました。何も `#include` しない小さなヘッダーなので、
ゲームからも、Linux でビルドするサーバーの審判からも読めます。

```cpp
namespace WeaponFlag
{
    constexpr int Charging = 1 << 0;  // 1   溜め撃ちを溜めている
    constexpr int ArcMode  = 1 << 1;  // 2   撃つ向きが山なり(曲射)
    constexpr int Tackling = 1 << 2;  // 4   盾で突進している
    constexpr int Flying   = 1 << 3;  // 8   吹っ飛んでいる最中・目を回している
    constexpr int Dumbbell = 1 << 4;  // 16  ダンベル
    constexpr int Magnet   = 1 << 5;  // 32  じしゃく(今は出さない)
    constexpr int Jumbo    = 1 << 6;  // 64  ジャンボ
    constexpr int Sneaker  = 1 << 7;  // 128 スニーカー
    constexpr int Star     = 1 << 8;  // 256 スター
}
```

- `1 << 6` は「1 を左へ6つずらす」= 64。何番目のビットかが一目で分かる書き方。
- `enum class` にしなかったのは、`|` や `&` で int と混ぜて使うため(enum class だと毎回キャストが要る)。
- 番号は **通信の形の一部** なので変えてはいけない(古い版と話が合わなくなる)。ヘッダーにもそう書いた。

### 3-2. 数字を名前に置き換え

`weaponFlags & 数字` の形を、台本(perl)で一度に置き換えました。表にない数字は置き換えないようにしてあります。

```cpp
// 後
if ((state.weaponFlags & WeaponFlag::Tackling) == 0 || !state.isAlive) continue;
if (!(me.weaponFlags & WeaponFlag::Star) || !me.alive) continue;
```

送る側(`SendMyState` と `MyItemFlags`)も名前で組み立てるようにしました。

### 3-3. 体の大きさの倍率を1つに

「ジャンボなら1.6倍、それ以外は1倍」という式が4か所(ゲームに3つ、審判に1つ)に別々にありました。
`BalanceConfig::BodyScaleFromFlags(int weaponFlags)` を1つ作り、全部これを使うようにしました。

```cpp
static float BodyScaleFromFlags(int weaponFlags) { return (weaponFlags & WeaponFlag::Jumbo) ? jumboScale : 1.0f; }
```

ゲームとサーバーの審判で **当たり判定の大きさが同じ式から出る** ことが、コードの上で保証されます
(前は片方だけ直すと、画面で当たって見えるのに審判は外れ、という食い違いが起き得た)。

## 4. ついでに直した物

- `ModelCatalog.cpp` の警告 C4244(`int` のコマ番号を `float` の引数へ渡していた)。`static_cast<float>` で明示した。動きは同じ。
  `BalanceConfig.h` を直したことでこのファイルもコンパイルし直され、元からあった警告が見えた。

## 5. 確かめたこと

- ゲーム・サーバーの Debug ビルドが警告・エラーなしで通る
- ローカルのサーバー + Bot 2人の試合が動き、相手が普通の大きさで見える
- 値は前と同じ(64 → `WeaponFlag::Jumbo` = `1 << 6` = 64)なので、通信の中身は変わらない。古い配布物ともそのまま遊べる

## 6. 説明する時のポイント

- 「マジックナンバー(意味の分からない数字)を名前付きの定数にした」
- 「ゲームとサーバーで同じヘッダー・同じ関数を使うので、判定の食い違いが起きにくい」
- ビットフラグは、はい/いいえを小さく送るための工夫(9個の bool → 16ビット)

# 102. 依存関係を減らす(include を、使う所だけに)

2026-12-09。「依存関係を減らせるだけ減らす。でも、人間が追えるぐらいの深さで」という依頼で、
**ファイルどうしの読み込み(#include)を、本当に使う所だけに絞りました**。

## 考え方(人間が追えるように)

- 1つのヘッダーを直すと、それを読んでいる全部の .cpp がビルドし直しになり、読む人も「このファイルは何に頼っているのか」を追う量が増えます。
- そこで、**外の大きな部品(assimp・ENet など)は、本当に使うファイルだけが読む**ようにしました。
- やり方は3つだけに絞りました。どれも C++ の基本の書き方で、読む人が迷わない物です。
  1. 型の名前だけで足りる所は、`struct aiAnimation;` のように**名前だけ知らせる**(前方宣言)
  2. ヘッダーに書いた関数の中身が重い型を使う時は、**中身を .cpp へ移す**
  3. 型の中身を使う .cpp は、**自分で必要なヘッダーを読む**(よそのヘッダーのついでに入ってくるのに頼らない)
- pImpl(クラスの中身を別の入れ物に隠す書き方)のような、読む時に1段深くなる書き方はしていません。

## 数え方

`git ls-files` の .cpp と .h を読み、`#include` をたどって数えました(ThirdParty と imgui は数えない)。
「.cpp が見る」= その .cpp から #include をたどって、そのヘッダーまで届く事です。

## 1. assimp(モデルを読む部品)を、読む係の中に閉じ込める

### 前

`CAnimationMesh.h`(ボーンで動くメッシュ)が、assimp で読む係の `AssimpPerse.h` を読み、
`AssimpPerse.h` は assimp の読み込みの道具(`Importer.hpp`・`postprocess.h`・`cimport.h`)まで読んでいました。
アニメを使うファイルは多いので、**108個の .cpp のうち44個が assimp を見ていました**。

### 変えた事

| ファイル | 変えた事 |
| --- | --- |
| `CAnimationMesh.h` | `AssimpPerse.h` を読まない。`struct aiAnimation; struct aiNodeAnim;` と名前だけ知らせる(ポインタで持つだけなので足りる) |
| `CAnimationMesh.h` → `.cpp` | クリップの中身を読む `FindAnimation`・`MoreRotatedBone` の中身を .cpp へ移した(中身はそのまま) |
| `AssimpPerse.h` | 型に要る `<assimp/scene.h>` だけを読む。読み込みの道具(`Importer.hpp`・`postprocess.h`)は `AssimpPerse.cpp` へ。使っていなかった `cimport.h` はやめた |
| クリップの名前・長さを読む .cpp(GameScene・タイトルのデモBot・モデルの一覧など8つ) | `<assimp/anim.h>`(クリップの型だけのヘッダー)を自分で読む |

### 後

**assimp を見る .cpp は 44個 → 12個**。残った12個は、モデルを読む係(`AssimpPerse.cpp`・`utility.cpp`)・メッシュ(`CStaticMesh.cpp`・`CAnimationMesh.cpp`)と、クリップの名前・長さを読む8つだけです。

### 確かめ方

- Release と Debug の両方でビルド(警告0)、自動テスト 37/37
- Bot 2人の試合を撮って、キャラが動いて銃・盾を持っている事を見た(クリップを探す・持つ腕を選ぶ関数を移したため)
- 関数の中身は1文字も変えていない(移しただけ)

## 2. 通信の形(NetworkTypes.h)から ENet を外す

### 前

ゲームとサーバーが同じ物を使う「通信の形」(`shared/NetworkTypes.h`)が、通信の部品 ENet(`<enet/enet.h>`)を読んでいました。
使っていたのはチャンネル番号の型 `enet_uint8` だけです。
そのため、通信の形を読むだけのファイル(自動テスト・サーバーの管理画面など)も ENet と WinSock2 を読み、
自動テストのプロジェクトは ENet を使わないのに ENet の場所を教える設定が要っていました。

### 変えた事

| ファイル | 変えた事 |
| --- | --- |
| `shared/NetworkTypes.h` | ENet を読まない。チャンネル番号は同じ大きさの `std::uint8_t` で書く(`enet_uint8` は `unsigned char` で、同じ型) |
| ENet を本当に使うファイル(`NetworkClient.h`・`RoomBrowser.cpp`・`GameServer.h`・`RemoteWatcher.cpp`・負荷の道具の `LoadEngine.cpp`) | `<enet/enet.h>` を自分で読む |
| `NetQuality.cpp` | `<WinSock2.h>` を一番先に読む。前は ENet のついでに WinSock2 が先に入っていて、それに頼っていた(Windows では WinSock2 を Windows.h より先に読む決まりがある) |
| 自動テストのプロジェクト | ENet の場所の設定を消した(もう要らない) |

### 後

- `shared/` の通信の形は、標準の部品だけで読める(Linux のサーバー・テスト・ゲームのどこからでも同じ)
- 自動テストは ENet に頼らない
- ENet を見る .cpp は 43個 → 37個。残りの多くは GameScene(`GameScene.h` が通信の係 `NetworkClient` をそのまま持っている)です。
  `NetworkClient` を隠す書き方(pImpl)にすればもっと減りますが、読む時に1段深くなるので、ここで止めました。

### 確かめ方

- ゲーム・サーバー・テストを Release でビルド(警告0)、自動テスト 37/37
- 負荷の道具(.sln の外)もビルド(警告は前からある ENet 自身の物だけ)
- Azure の VM の別の場所で、Linux のサーバーをビルド(動いているサービスには触らない)

## 3. shared/ が、ゲームのフォルダを見ないようにする

### 前

`shared/` は「ゲーム・サーバー(Windows と Linux)・自動テストが同じ物を使う」置き場です。
ところが、その中の `BombRoll.h`・`MapData.cpp`・`Referee.cpp` が、ゲームのフォルダの奥にある
`party_gun_shiled/system/GameSystems/BalanceConfig.h` を読んでいました。
同じように、試合のルール(`MatchRules`)と人数補正(`TeamScaling`)も、ゲームのフォルダにあるのにサーバーとテストがビルドしていて、
Azure へ送るソースの一覧も、ゲームのフォルダから5つだけ拾っていました。

```text
前: shared/ ──読む──▶ party_gun_shiled/system/GameSystems/BalanceConfig.h   (共有の物が、ゲームの物に頼る「逆向き」)
後: party_gun_shiled/ ──読む──▶ shared/                                        (共有の物は、どこにも頼らない)
```

### 変えた事

| 変えた事 | 中身 |
| --- | --- |
| 5つのファイルを `shared/` へ移した | `BalanceConfig.h`・`MatchRules.h/.cpp`・`TeamScaling.h/.cpp`(中身は変えていない。`git mv` なので履歴も続く) |
| include の道のり | 28か所を新しい場所へ。`shared/` の中どうしは名前だけ(`"BalanceConfig.h"`) |
| ビルドの設定 | ゲーム・サーバー・テストの vcxproj、Linux の CMakeLists.txt |
| Azure へ送るソースの一覧(`deploy.ps1`) | `shared` をまるごと送っているので、ゲームのフォルダから拾う5行を消した |

### 後

- **`shared/` の中の `#include "../…"` は0か所**。`shared/` だけを見れば、サーバーとテストが使う物が全部そろっています
- 依存の向きが「ゲーム → 共有」の一方向だけになりました(説明する時も「共有の物は、どこにも頼らない」の一言で済む)

### 確かめ方

- ゲーム・サーバー・テストを Release でビルド(警告0)、自動テスト 37/37
- Azure の VM の別の場所で、Linux のサーバーをビルド(新しい CMakeLists.txt と、`deploy.ps1` と同じ一覧で)

## まとめ(数字)

| 測った物 | 前 | 後 |
| --- | --- | --- |
| assimp を見る .cpp | 44 | 12 |
| ENet を見る .cpp | 43 | 37 |
| `shared/` から外への #include | 3 | 0 |
| 自動テストが頼る外の部品 | DirectXTK・ENet | DirectXTK |

## わざとしなかった事

- **pImpl(クラスの中身を隠す書き方)**: `GameScene.h` が通信の係などを中に持っているので、GameScene の .cpp は WinSock2・ENet まで見ます。
  隠せば減りますが、クラスの中身を読むのに1段深くたどる必要が出るので、「人間が追える深さ」を優先してしていません。
- **include の深さ(一番長い連なり 10段)**: `GameScene.h → アニメ → メッシュ → 描画 → 共通の型` という、作りの順番そのものの長さです。
  途中を抜くと、かえって「どこから来た型か」が分かりにくくなるので、そのままにしました。

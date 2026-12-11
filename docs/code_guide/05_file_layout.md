# 05 ファイルの並びを整理する

(2026-12-02、ブランチ `refactor/layout-gamescene-folder`)

## 1. 何がバラバラだったか

Visual Studio のソリューションエクスプローラーに出る **フォルダの形** と、ディスクの **本物のフォルダ** が合っていませんでした。

| 困っていたこと | 例 |
|---|---|
| ヘッダーとソースが別々の木に分かれている | `Player.h` は「ヘッダー ファイル\gameobject」、`Player.cpp` は「ソース ファイル」の直下 |
| `system\` の中の .cpp 41個が1つのフォルダにべったり | Animation・Network・UI・Rendering… の .cpp が全部「ソース ファイル\system」 |
| 場所が間違っている | `scene\GameScene.h` が「ヘッダー ファイル\gameobject\scene」に出る |
| 表示に載っていないファイル | .cpp 10個・.h 3個がフォルダ表示の設定から漏れていて、一番上に散らばる |

(本物のフォルダの方は、`scene` / `gameobject` / `system\Network` のように分かれていて、おおむね良かった)

## 2. どう直したか

### 2-1. GameScene に自分のフォルダを作った

次の周で `GameScene.cpp` を機能ごとにたくさんのファイルに分けるので、先に `scene/GameScene/` を作って移しました。

```
scene/
  ArenaView.cpp/.h        … マップの見た目(タイトルと共通)
  TitleScene.cpp/.h
  ModelViewerScene.cpp/.h
  GameScene/              … ロビー・練習・試合(ここから下は全部 GameScene の部品)
    GameScene.h / GameScene.cpp
    GameSceneHud.cpp
    Debug/                … F1 のタブ(遊び・デモ・バランス・マップ・見た目・調整値の結び付け の6つ。12/9 に分けた)
    GameSceneHelpers.h / .cpp
```

- `git mv` で移したので、ファイルの履歴(いつ誰が何を直したか)はそのまま追える。
- 1段深くなったので、中の `#include "../system/..."` を `"../../system/..."` に直した(台本で一度に)。
- ファイル名の頭の `GameScene` は残した。Visual Studio は .obj(コンパイルした結果)を1つのフォルダに出すので、
  別のフォルダに同じ名前の .cpp(例: `Hud.cpp` が2つ)があるとぶつかるため。

### 2-2. フォルダ表示を、本物のフォルダと同じ形に作り直した

フォルダ表示は `party_gun_shiled.vcxproj.filters` という別のファイルに書いてあります
(ビルドには関係なく、見た目だけの設定)。手で直すとまたずれるので、
**プロジェクトのファイル一覧(.vcxproj)から作り直す道具** `tools/regen_filters.ps1` を作りました。

- 表示のフォルダ = 本物のフォルダ(`system\Network` など)。`.h` と `.cpp` が同じ所に並ぶ
- リポジトリ直下の物(`..\shared\NetworkTypes.h`)は `shared` に出す
- 直下のファイル(`main.cpp`・`game.cpp`・`Application.cpp`)は一番上
- フォルダの番号(GUID)は名前から毎回同じ値を作る(作り直しても余計な差分が出ない)

ファイルを足したら:

```
powershell -ExecutionPolicy Bypass -File tools/regen_filters.ps1
```

結果: 19フォルダ・173ファイル(前は表示から漏れていた13個も入った)。

## 3. 確かめたこと

- Debug ビルドが警告・エラーなしで通る(動かしたのは場所と #include の道筋だけ)

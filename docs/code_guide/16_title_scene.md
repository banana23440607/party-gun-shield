# 16 タイトル画面 TitleScene を GameScene と同じ形に整理する

(2026-12-02、ブランチ `refactor/title-scene-files`)

GameScene で01〜07でやった整理を、タイトル画面(`TitleScene`、2,329行)にもまとめて行いました。動きは変えていません。

## 1. やったこと(GameScene の時と同じ手順)

| 手順 | GameScene の時 | 今回 |
|---|---|---|
| init() のラムダに名前を付ける | [01](01_gamescene_init.md) | 4つ: `DrawDemoHud` / `DrawTitlePanel`(約260行)/ `DrawOptionsPanel` / `DrawModelSelectPanel` |
| 先頭の名前の無い名前空間をヘッダーへ | [03](03_gamescene_files.md) | `TitleSceneHelpers.h` |
| 自分のフォルダへ | [05](05_file_layout.md) | `scene/TitleScene/` |
| 役割ごとのファイルへ | [06](06_gamescene_features.md) | 下の表 |
| プリコンパイル済みヘッダー | [07](07_precompiled_header.md) | `TitleScenePch.h` |

```
scene/TitleScene/
  TitleScene.h                 クラスの宣言
  TitleScene.cpp        279行  本体(init・update・draw・dispose・背景のマップを作る)
  TitleSceneMenu.cpp    469行  タイトルの札・接続の欄・オプション・モデル選び・背景のBotの頭の上の表示
  TitleSceneDemo.cpp  1,374行  背景の模擬戦(Botの参加と退出・撃ち合い・吹っ飛ばし・カメラ・紙吹雪・見せ場)
  TitleSceneModelPreview.cpp 99行  モデル選びの見本
  TitleSceneHelpers.h          決まった値(Azureのサーバー・モデルの一覧・Botの動きの調整値)と小さな道具
  TitleScenePch.h / .cpp       プリコンパイル済みヘッダー
```

## 2. ヘッダーに置く時の工夫: constexpr と inline

GameScene の時は、道具を「宣言はヘッダー、中身は .cpp」に分けました([03](03_gamescene_files.md))。
今回の道具は **決まった値と、数行の計算だけ** だったので、全部ヘッダーに置きました。

- **モデルIDの一覧**(`const char* kMiniModelIds[] = {...}`)を `constexpr const char* kMiniModelIds[]` にした。
  `const` の付いた物は「読んだファイルごとに自分の分を持つ」決まりなので、何個の .cpp から読んでもぶつからない。
  (`const char*` だけだと「文字は変えないが、配列の中身(どの文字を指すか)は変えられる」になり、
  ヘッダーに置くと、読んだファイルの数だけ同じ名前の変数ができてリンクの時にぶつかる)
- **小さな関数**(`YawToward`・`SmoothDamp` など)には `inline` を付けた。
  「同じ中身の定義が何個あってもよい」という印で、ヘッダーに中身ごと書ける。

| 物 | GameScene | TitleScene |
|---|---|---|
| 置き方 | 宣言 .h + 中身 .cpp | 全部 .h(constexpr と inline) |
| 向いている物 | 中身の長い関数・変数(`g_selfBodyScale`) | 決まった値・数行の関数 |

## 3. 途中で止まった所

台本は「行き先が決まっていない関数があったら、何も書かずに止まる」ようにしてあります。
1回目は `RuleFor` という関数が表に無くて止まりました。最初に関数の一覧を取った時、

```cpp
const TitleScene::ShowRule& TitleScene::RuleFor(DemoShow show)
```

の行から、戻り値の型の `ShowRule` を関数の名前として拾っていたためです。表を直して、残りの手順だけを動かしました。
**止まる仕組みが無ければ、`RuleFor` がどのファイルにも入らずに消えていた** ところでした。

## 4. 確かめたこと

- Debug・Release の両方でビルドが警告・エラーなしで通る
- タイトル画面: ロゴ・タイトルの札(「はじめる」)・背景のBotと頭の上の%・紙吹雪・カメラの切り替えが出る

## 5. 失敗: 中身の入っていない PR をマージした(#175 → #176 で直した)

この周の PR #175 は、**ファイルの名前の付け替え(git mv)だけ** が入った状態でマージしてしまいました。

- 起きたこと: `git add -A` に、もう無い古いファイルの場所を一緒に渡したため、`git add` がエラーで止まった。
  それに気づかずに commit したので、先に `git mv` で入れていた名前の付け替えだけが commit に入った
- その結果: main は「プロジェクトは新しいファイルを指している(または古い場所を指している)のに、ファイルが無い」状態になり、ビルドが通らなかった
- 直し方: 足りない11ファイルを **1つずつ名前を書いて** `git add` し、`git status` が空になったのを見てから、はじめから作り直し(Rebuild)て通るのを確かめ、PR #176 でマージした

ここから毎回: commit の後に `git status` が空か(入れ忘れが無いか)を見てから push する。

## 6. 次

`TitleSceneDemo.cpp` の `UpdateBackgroundDemo` が1つで約770行あります(背景のBotの考え・弾・当たり・カメラ)。次の周([17](17_title_demo.md))で分けます。

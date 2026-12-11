# 01 GameScene の全体と、init() の分け方

(2026-12-02、ブランチ `refactor/split-gamescene-init`)

## 1. GameScene は何をしているか

`party_gun_shiled/scene/GameScene.cpp` は、タイトルの後の **ロビー・練習・試合のすべて** を受け持つシーンです。
シーンを切り替えずに、中の「フェーズ」(`GamePhase::LobbyMenu / Practice / Match`)を切り替えて画面を変えています。
接続を切らずにロビーと試合を行き来できるのは、このためです。

### 1-1. 1フレームの流れ(`game.cpp`)

```
gameloop()
 ├ gameupdate()  … 入力を読む → SceneManager::Update() → GameScene::update(delta)
 └ gamedraw()
     ├ Renderer::Begin()
     ├ SceneManager::Draw() → GameScene::draw(delta)   … 3D(地面・キャラ・弾)を描く
     ├ Renderer::PostProcess()                          … 輪郭線などの仕上げ(3Dだけにかかる)
     ├ DebugUI::Render()                                … ImGuiで HUD とメニューを描く ← 今回の話はここ
     └ Renderer::End()
```

- `update()` は **動かす**(入力・移動・弾・通信)。`draw()` は **3Dを描く**。
- 画面の文字やゲージ(HUD)は `draw()` ではなく、その後の `DebugUI::Render()` が描きます。

### 1-2. HUD はどうやって描かれるか(「登録」の仕組み)

`DebugUI` は「毎フレーム呼んでほしい関数」の一覧を持っています。

| 登録する関数 | 何の一覧に入るか | いつ描かれるか |
|---|---|---|
| `DebugUI::RegisterHudFunction(f)` | HUDの一覧(`m_hudfunction`) | いつも(F1を閉じていても) |
| `DebugUI::RegisterDebugFunction("名前", f)` | F1のタブの一覧(`m_debugTabs`) | F1を開いていて、そのタブを選んでいる時 |

- 登録すると番号(ID)が返ります。`GameScene` はそれを `m_lobbyFunctionId` などに取っておき、
  `dispose()` で `RemoveHudFunction(id)` して外します。外さないと、消えた `GameScene` を指したまま呼ばれて落ちます。
- HUD は **登録した順に描かれます**。後に登録した物ほど手前に出ます
  (だから結果画面 `DrawResultScreen` は最後の方に登録してある)。

`f` には `[this]() { ... }` という **ラムダ式**(その場で書く名前の無い関数)を渡しています。
`[this]` は「この `GameScene` のメンバーを中で使います」という意味です。

## 2. 何が困っていたか

`init()` の中に、HUD とデバッグタブの **中身がラムダとして直接書いてありました**。

```cpp
void GameScene::init()
{
    ...
    m_lobbyFunctionId = DebugUI::RegisterHudFunction([this]()
        {
            // ↓ ここにロビー画面を描く処理が 約400行
        });
    m_stateHudFunctionId = DebugUI::RegisterHudFunction([this]()
        {
            // ↓ ここに盾・拠点・弾数のHUDが 約750行
        });
    ...(全部で21個)
}
```

その結果:

- `init()` が **約3,500行**(ファイル全体の3割)になっていた。「初期化で何をしているか」が読めない。
- 「ロビー画面のコードはどこ?」と聞かれても、名前が無いので **行番号でしか言えない**。
- エディタの関数一覧・コールスタック(落ちた時の呼び出し履歴)に `<lambda_1>` のように出て、どの画面か分からない。

## 3. どう直したか

ラムダの **中身をそのまま**、名前の付いたメンバー関数へ移しました。`init()` には登録の1行だけが残ります。

```cpp
// 前
m_lobbyFunctionId = DebugUI::RegisterHudFunction([this]()
    {
        ...約400行...
    });

// 後(init()の中)
m_lobbyFunctionId = DebugUI::RegisterHudFunction([this]() { DrawLobbyMenu(); });

// 後(init()の外。GameScene.cpp の CreateWorld() の直前に並べた)
void GameScene::DrawLobbyMenu()
{
    ...前と同じ約400行...
}
```

### 動きが変わらない理由

- 前のラムダは `[this]` だけを受け取っていた(`init()` のローカル変数は使っていない)。
  メンバー関数も `this` を通してメンバーを使うので、**中で使える物が同じ**です。
  もしローカル変数を使っていたら、移した時点でコンパイルが通らないので気づけます(実際には全部そのまま通った)。
- 中の `return;` は、前は「ラムダから抜ける」、今は「関数から抜ける」。どちらも **このHUDの描画だけを途中でやめる** ので同じ。
- 中の `static` 変数(1回だけ作って使い回す値)も、ラムダでもメンバー関数でも「プログラムに1つ」で同じ。
- 登録の順番は変えていないので、描かれる順番(どれが手前か)も同じ。

### 移した関数(21個)

画面表示(HUD):

| 関数 | 中身 |
|---|---|
| `DrawLobbyMenu` | ロビー画面(設定・キャラ・遊び方・準備OK/試合開始・仲間と敵)、練習中の「ロビーに戻る」 |
| `DrawNetPanel` | F4の「通信」パネル |
| `DrawLobbyOptions` | ロビーの「オプション」(ニックネーム・陣営・操作) |
| `DrawPhaseCover` | フェーズを切り替える時の暗転 |
| `DrawOutcomeBanner` | パリィ/ブロック/命中のバナー |
| `DrawBaseHud` | 拠点の制圧ゲージと残り時間 |
| `DrawStatsHud` | ふっとび%・ダッシュの残り |
| `DrawNameTags` | 頭の上のニックネーム |
| `DrawReticle` | 照準 |
| `DrawStateHud` | 盾の耐久・パリィの受付・拠点の状況・復活までの秒数・弾数 |

F1のデバッグタブ: `DebugTabCamera` / `DebugTabCollision` / `DebugTabBulletLook` / `DebugTabDemo` / `DebugTabBalance` /
`DebugTabPracticeDummy` / `DebugTabMap` / `DebugTabLook` / `DebugTabFeel` / `DebugTabTeamScaling` / `DebugTabAnimation`

(「HUD」タブだけは中身が `HudLayout::DrawEditorTab();` の1行なので、そのままにした)

### 移し方

手で3,500行を切り貼りすると写し間違いが起きるので、PowerShell の小さな台本で機械的に移しました。

1. 登録している行(例: `m_lobbyFunctionId = DebugUI::RegisterHudFunction([this]()`)を、行番号と中の文字の両方で確かめる
2. その次の行の `{` から、同じ深さの `});`(または `}));`)までを本体として切り出す
3. 本体は字下げを8文字ぶん左へ寄せて、`void GameScene::関数名() { ... }` にする
4. 直前の説明コメントは関数の上へ移し、`init()` には1行目だけを残す

## 4. 結果

| | 前 | 後 |
|---|---|---|
| `init()` の長さ | 約3,500行 | 約300行 |
| ファイル全体 | 11,719行 | 11,787行(関数の頭と区切りのコメントのぶん増えた) |

確かめたこと:

- Debug ビルドが警告・エラーなしで通る
- ロビー画面が前と同じに出る
- ローカルのサーバー+Bot 2人の試合で、残り時間・拠点ゲージ・ふっとび%・名前・照準が出る

## 5. 説明する時のポイント

- 「**登録**(何を描くか決める)」と「**中身**(どう描くか)」を分けた、と言うと伝わりやすい。
- `init()` を開くと、どんなHUDとデバッグタブがあるかが **目次のように一覧できる** ようになった。
- 動きを変えない整理(リファクタリング)なので、ビルドが通ること+画面が同じことで確かめた。

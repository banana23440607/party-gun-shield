# 26 タイトルの札(DrawTitlePanel)を段ごとに分け、「接続の予約」を1つの型にする

(2026-12-02、ブランチ `refactor/split-title-panel`)

## 1. 前と後

タイトル画面の左下の札(`DrawTitlePanel`、約260行)は、2つの段を切り替えて出します。

- 1段目: 「はじめる」だけ(背景の Bot 対戦を主役にする)
- 2段目: 接続フォーム(合言葉・アドレス・Azure にすぐつなぐ・部屋をさがす・接続してスタート)

```cpp
void TitleScene::DrawTitlePanel()
{
    ConnectRequest req;  // 押された接続

    if (遊び方・ルールを開いていない) DrawTitleLogo();   // ロゴ

    (札の窓を開く)
    if (1段目) DrawTitleStart();
    else       DrawConnectForm(req);     // 中で DrawRoomBrowser(req) も呼ぶ
    DrawTitleMenuButtons();              // オプション・モデル選択・はじめ方・遊び方・ルール
    (札の窓を閉じる)

    if (req.wants) (合言葉とアドレスを渡して、接続を予約する)
}
```

いちばん長い関数は、部屋をさがす `DrawRoomBrowser` の約65行です。

## 2. 「接続の予約」を型にする: ConnectRequest

前は関数の先頭に、3つの変数がありました。

```cpp
bool wantsConnect = false;     // 接続が押されたか
std::string pendingRoomCode;   // 合言葉
std::string pendingServerIP;   // アドレス
```

接続は3か所(Azure のボタン・部屋の一覧の「入る」・接続してスタート)から押されます。
部品に分けると、この3つを全部の部品へ渡すことになるので、1つの型にまとめて **参照(`&`)で渡す** ようにしました。

```cpp
struct ConnectRequest
{
    bool        wants = false;
    std::string roomCode;
    std::string serverIP;
};
void DrawConnectForm(ConnectRequest& req);   // & = 呼んだ側の req をそのまま書き換える
```

### なぜ、その場でつながないのか(前からの決まり)

接続を押した瞬間にシーンを切り替えると、タイトルのシーンがすぐ消えます。
でも、この関数は `DebugUI::Render()` の中から呼ばれていて、そのあとに「オプション」「モデル選択」の描画も続きます。
消えたシーンの関数を呼ぶことになり、落ちます(9月に実際に落ちた)。

なので、ここでは **予約だけ** して(`m_pendingConnect = true`)、実際の切り替えは `update()`(描画の外)で行います。
`ConnectRequest` は、その予約の中身を、関数の最後まで運ぶための入れ物です。

## 3. そのほか

- 部屋をさがす先(アドレスの欄に IP が入っていればそのサーバー、空なら Azure)を決める所を `ResolveBrowseServer` にした
- 「押したパネルだけ開く」ラムダ `toggleOnly` を `ToggleOnlyPanel` にした
- 使っていないラムダ `pushPrimaryButton`(オレンジの主ボタンの色)を消した

## 4. 確かめたこと

- Debug ビルドが警告・エラーなし
- 前(main)と後の exe で、タイトル画面の1段目と、`--open-rooms`(2段目と部屋の一覧を開いて起動)で2段目を撮って並べた。1段目(ロゴ・はじめる・下のボタン)も2段目(合言葉・アドレス・Azure・部屋の一覧・作る・更新)も同じに出た(背景の模擬戦は乱数なので違う)

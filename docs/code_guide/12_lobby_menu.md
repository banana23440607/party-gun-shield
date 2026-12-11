# 12 ロビー画面 DrawLobbyMenu を札ごとに分ける

(2026-12-02、ブランチ `refactor/split-lobby-menu`)

## 1. 前と後

ロビー画面(設定・合言葉・練習へ・準備OK/試合開始・名簿)は `DrawLobbyMenu()` 1つで約390行でした。

```cpp
void GameScene::DrawLobbyMenu()
{
    if (練習中) { DrawPracticeBar(); return; }   // 練習中は「練習中」の札だけ
    if (ロビーでない) return;

    LobbyFrame f = MakeLobbyFrame();  // 画面の大きさ・倍率・名簿・ホストか
    DrawLobbyTopBar(f);               // 左上: 設定・キャラ・遊び方・ルール・戦績(上の帯の下の端を f に書く)
    DrawLobbyRoomInfo(f);             // 上の真ん中: 合言葉・人数・ホストか
    DrawLobbyPracticeButton(f);       // 右上: 練習へ
    DrawLobbyStartPanel(f);           // 右下: 準備完了 / 試合開始(上の端を f に書く)
    DrawLobbyRoster(f);               // 左右: 陣営を変えるボタンと、仲間・相手の名簿
}
```

## 2. [10](10_state_hud.md) との違い: 札どうしが値を渡し合う

[10](10_state_hud.md) の HUD の部品は、それぞれ別々に描くだけでした。ロビーの札は **前の札の結果で後の札の場所が決まります**。

| 先に置く札 | 渡す値 | 使う札 |
|---|---|---|
| 左上の帯 | 下の端 `topBarBottom` | 名簿(この下から並べる) |
| 左上の帯 | 右の端 `gearRight` | 上の真ん中(これより右に収まらなければ短く出す) |
| 右下の開始ボタン | 上の端 `startPanelTop` | 右の名簿(これより上に収まらなければ1行に詰める) |

そこで、札を置くのに要る値を **`LobbyFrame`** という構造体にまとめ、関数から関数へ渡すようにしました。

- 値を **書く** 札は `LobbyFrame& f`(書き換えられる参照)で受け取る: `DrawLobbyTopBar`・`DrawLobbyStartPanel`
- **読むだけ** の札は `const LobbyFrame& f` で受け取る: 書き換えないことが関数の頭で分かる

`const` の付け方で「この関数は何を変えるか」を見せられるのが、構造体にまとめる良い所です。

## 3. ラムダ → メンバー関数

| 前(ラムダ) | 後 |
|---|---|
| `beginPanel` / `endPanel`(札を始める・終わる) | `BeginLobbyPanel(f, ...)` / `EndLobbyPanel()` |
| `drawBanner`(名簿の1人分のカード。マウスを乗せると広がる) | `DrawLobbyBanner(f, e, ..., oneLineRows)` |
| `drawColumnHeading`(列の見出し) | `DrawLobbyColumnHeading(f, ...)` |

`drawBanner` は `[&]` で周りの変数を10個以上使っていました(倍率・カードの大きさ・陣営の色・ホストのID・1行に詰めるか…)。
メンバー関数にしたことで、**何を使っているかが引数と関数の頭に全部出る** ようになりました。

## 4. 確かめたこと

- Debug ビルドが警告・エラーなしで通る(1回目で通った)
- 分ける前(配布フォルダに作り直したばかりの main の exe)と分けた後を、ローカルのサーバー + Bot 2人のロビーで同じ撮り方をして並べ、
  札の場所・文字・名簿が同じに出ることを見た

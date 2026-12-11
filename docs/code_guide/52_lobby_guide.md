# 52 遊び方の画面(HowToPlay::DrawLobbyGuide)を、画面の場所ごとに分ける

(2026-12-02、ブランチ `refactor/split-lobby-guide`)

## 1. 何を出す関数か

ロビーやタイトルの「遊び方」から開く、画面全体の窓です。起動して初めてロビーに来た時は自動で開き、星の形の穴が開いていくアイリスで見せます。
前は約171行の1つの関数でした。

## 2. 分けた形

```cpp
void HowToPlay::DrawLobbyGuide(bool& open, PlayerTeam myTeam, float, bool inLobby)
{
    (開いた瞬間か・後ろを暗くする・画面全体の窓・文字の大きさ)
    DrawGuideHeading(myTeam, f);            // 見出し: 「遊び方」と「あなたは 銃 の陣営」
    DrawGuidePages(justOpened, myTeam, f);  // 4つのページ(コントローラー・その得意技・キーボード・その得意技)
    DrawGuideFooter(open, inLobby, f);      // 下の段: キラキラの「閉じる」と、練習の案内(ロビーだけ)
    (窓を閉じる)
    UpdateGuideIris(justOpened, myTeam);    // 自動で開いた時のアイリス(星の穴が開いていく)
}
```

4つの部品は、このファイルの中だけの関数です(名前の無い名前空間)。前からあるページの中身(`DrawBasicPage`・`DrawTeamPage`・`DrawKeyboardPage`)や、
アイリスの時刻を覚える値(`s_irisStart` など)も同じ所にあるので、そのまま使えます。

### 開いた瞬間(justOpened)を渡す理由

ページは、開いた瞬間だけ「パッドで遊んでいれば コントローラー、キーボードなら キーボード・マウス」を選び直します。
アイリスも、開いた瞬間に始めます。開いた瞬間かどうかは `DrawLobbyGuide` の頭で1回だけ決め、ページとアイリスの部品へ渡しています。

## 3. 確かめるための環境変数

ロビーの遊び方は、デモ起動(Bot)では自動で開きません。確かめる時に開けるよう、
前からある `PGS_LOBBY_PANEL` に `howto` を足しました(`PGS_LOBBY_PANEL=howto` で、初めてロビーに来た時に遊び方を開く)。

## 4. 確かめたこと

- Debug ビルドが警告・エラーなし
- `PGS_LOBBY_PANEL=howto` で、前(main)と後の exe のロビーの遊び方を撮って並べた。見出し・4つのタブ・キーボードとマウスの図・キラキラの「閉じる」・練習の案内が同じに出た
- (Bot 2人だとロビーがすぐ終わって試合が始まり、遊び方が閉じてしまったので、Bot 1人だけでロビーに留まらせて撮った)

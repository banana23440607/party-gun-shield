# 75 ランチャーの画面(DrawUi)を分ける

(2026-12-02、ブランチ `refactor/split-launcher-ui`)

[71](71_server_records_tab.md) で見つけた残りの7つ目です。ランチャー(何人分のゲームとサーバーを並べて起動する道具)の画面を描く `DrawUi` で、約106行ありました。

## 1. 分けた形

```cpp
void DrawUi()
{
    窓を画面いっぱいに
    起動中か・動いている数
    // 起動中と動いている間は、人数と設定を変えられない
    ImGui::BeginDisabled(locked);
    DrawClientCountButtons();   // クライアントの数(0〜8のボタン)
    DrawLaunchOptions();        // bot・自動で始める・タイトルから・サーバーの画面・Azure
    ImGui::EndDisabled();
    並び方の見本(前からある DrawLayoutPreview)
    DrawActionButtons(locked, launching, running);  // 起動・並べ直す・全部閉じる
    状態の文字
}
```

「変えられない(灰色にする)」の範囲は、前は人数のボタンの頭から設定の終わりまでを1つの `BeginDisabled` / `EndDisabled` で囲んでいました。部品に分けても範囲が変わらないよう、囲む所は `DrawUi` に残し、その中で2つの部品を呼ぶ形にしました。

## 2. 確かめたこと

- ランチャーを Debug でビルドし、警告・エラーなし
- 字下げを除いて前と後の行を比べ、変わったのは関数の頭・呼ぶ行・説明だけであることを見た
- 前の exe と後の exe を起動して窓を撮り(起動ボタンは押さないので、何も起動しない)、**画素を比べて違いが0だった**
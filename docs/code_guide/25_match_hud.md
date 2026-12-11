# 25 試合の HUD(告知・カウントダウン・キルログ・途中のスコア)を分け、活躍の点の数え方を1つにする

(2026-12-02、ブランチ `refactor/split-match-hud`)

## 1. 前と後

`DrawMatchHud()`(約200行)は、試合中に出る4つの物と、決着の時の暗転を描いていました。
それぞれが `if (出す時) { ... }` の塊で、塊どうしは何も受け渡していません。こういう関数は、塊をそのまま関数にできます。

```cpp
void GameScene::DrawMatchHud()
{
    (ロビーでは出さない)

    if (m_matchOver) DrawMatchEndDim();                         // 決着のスローの間、画面を暗くする
    if (告知を出す時)            DrawAnnouncement();           // 「拠点が危険!」など
    if (残り10秒を数える時)      DrawFinalCountdown(counting);  // 大きな数字
    if (キルログを出す時)        DrawKillLog();                // 右上
    if (途中のスコアを出す時)    DrawScoreboard(preview);       // Tab を押している間
}
```

「出すかどうか」の条件は `DrawMatchHud` に残し、部品は「出す時の描き方」だけにしました。
`DrawMatchHud` を読めば、**いつ何が出るか** が1画面で分かります。

## 2. 消した物: 使っていないラムダ3つ

関数の先頭に、`drawOutlined`(縁取りの文字)・`withAlpha`(色の濃さを変える)・`teamColor`(陣営の色)の3つのラムダがありました。
どれも関数の中で1回も使われていませんでした(11月にポップな UI へ作り直した時に、`PopUI` の部品へ置き換わった残り)。

## 3. 活躍の点の数え方を1つに

「活躍の点 = 撃破×2 + 盾破壊 + パリィ」の式が、2か所に書かれていました。

| 場所 | 使い道 |
|---|---|
| 途中のスコアの表(このファイル) | 陣営の中で、活躍した人を上に並べる |
| 結果画面のカード([15](15_result_screen.md)) | 並び順と MVP |

片方だけ直すと、途中のスコアと結果画面で順番が食い違います。
`ActivityScore(stats)`(GameScene の static 関数)にまとめ、両方から呼ぶようにしました。

```cpp
int GameScene::ActivityScore(const MatchStats& stats)
{
    return stats.kills * 2 + stats.shieldBreaks + stats.parries;
}
```

`static` にしたのは、GameScene の値(`m_...`)を何も使わず、渡した成績だけで決まるからです。

## 4. 台本が止まった所

台本は「外へ出す所に `return` が無いか」を確かめます。キルログの中の小さなラムダ `nameColor`(陣営で名前の色を選ぶ)の `return` で止まりました。
ラムダの中の `return` はラムダから抜けるだけなので、関数にしても意味は変わりません。その行を確かめの対象から外して、動かし直しました。

## 5. 確かめたこと

- Debug ビルドが警告・エラーなし
- `PGS_HUD_PREVIEW=1` で、前(main)と後の exe の試合の画面を撮って並べた: 告知(拠点が危険! 75%)・カウントダウンの「10」・右上のキルログ・途中のスコアの表が同じに出た

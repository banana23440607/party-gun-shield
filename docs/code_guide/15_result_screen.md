# 15 結果画面 DrawResultScreen を部品に分ける

(2026-12-02、ブランチ `refactor/split-result-screen`)

## 1. 前と後

試合が終わった後の結果画面(VICTORY! / DEFEAT...・陣営のカード・MVP・紙吹雪)は `DrawResultScreen()` 1つで約310行でした。

```cpp
void GameScene::DrawResultScreen()
{
    if (結果画面でない) return;
    if (ロビーへ戻る暗転が濃くなった) return;

    ResultFrame f = MakeResultFrame(coverProgress);  // 画面の大きさ・時刻・勝ち負け
    StartResultScreenOnce(f);                        // 出始めの1回だけ: 時刻を覚えて、勝った時は紙吹雪を用意する
    f.t = f.now - m_resultShownAt;                   // 結果画面を出してからの秒

    DrawResultBackground(f);       // 暗くして、見出しの後ろに回る光の筋
    DrawResultTitle(f);            // VICTORY! / DEFEAT... と、何で決まったか
    DrawResultTeamCards(f);        // 陣営ごとのカード(名簿・数字・MVP)
    DrawResultReturnCountdown(f);  // ロビーへ戻るまでの秒
    DrawResultConfetti(f);         // 紙吹雪
    DrawResultCoverOverlay(f);     // ロビーへ戻る暗転を、結果画面の上にも重ねる
}
```

陣営のカードはさらに分けました。

| 関数 | 中身 |
|---|---|
| `BuildResultTeams` | 陣営ごとの名簿を「活躍の点」(撃破×2 + 盾破壊 + パリィ)の高い順に並べ、MVP を決める |
| `DrawResultTeamCards` | カードの大きさ・並べ方を決めて、2枚描く |
| `DrawResultTeamCard` | カード1枚(下からぽよんと出る・王冠と WIN!・1人ずつ右から滑り込む・MVP の札) |

## 2. 気をつけたこと: continue の意味が変わる所

カードは `for (陣営 0, 1)` のループで描いていて、中に `continue` が3つありました。

| 場所 | 意味 | 関数にした後 |
|---|---|---|
| カードを出す時刻がまだ | このカードは描かない | `return` |
| その陣営に誰もいない | このカードの名簿は描かない | `return` |
| 名簿の1人がまだ出る時刻でない(名簿のループの中) | この人は飛ばして次の人へ | **`continue` のまま** |

カード1枚を関数にすると、外側のループの `continue`(このカードをやめる)は `return` になります。
でも内側の名簿のループの `continue` は、名簿の次の人へ進む意味なので変えてはいけません。
台本では、変える2か所を **行番号で指定** しました(「continue を全部 return に」だと3つ目まで変わってしまう)。

## 3. 確かめ方: 試合の時間を短くして結果画面を出す

結果画面は試合が終わらないと出ません(試合は5分)。試合の時間は F1 で保存した調整値 `balance.matchTimeLimit` なので、
**ビルドの出力先の写し**(`x64\Debug\Assets\Config\tuning.txt`。元の `Assets\Config` ではない)だけを一時的に30秒にして撮り、終わったら元に戻しました。

- 分ける前と後の exe で、同じ所(決着から少し後)の結果画面が同じに出た(DEFEAT...・「盾チームが守り切った!」・カード・王冠と WIN!)
- 分けた後で1秒ごとに撮り、見出しが出る → カードが出る → 結果が出たまま → 「LOBBY」の暗転 → ロビー → 次の試合の開始、まで続くことを見た

(撮った画面が時々真っ黒になるのは、いつもの撮り方の都合)

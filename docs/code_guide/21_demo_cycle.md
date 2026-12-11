# 21 タイトルの模擬戦の「参加・退出のサイクル」を段階ごとに分ける

(2026-12-02、ブランチ `refactor/split-demo-cycle`)

## 1. サイクルとは

タイトルの後ろの模擬戦は、同じ顔ぶれでずっと戦うのではなく、こう回っています。

```
始める(StartDemoCycle): 出し物と顔ぶれを選び、1対1で始める
  ↓ joinInterval 秒ごと
参加(Joining): 人数の少ない方から1人ずつ参加
  ↓ 全員そろった
見せる(Full): holdTime 秒そのまま戦う
  ↓
退出(Leaving): 後から来た人から1人ずつ退出
  ↓ 全員いなくなった
始める(次の出し物へ)
```

## 2. 前と後

```cpp
void TitleScene::UpdateDemoCycle(float dt)
{
    (参加・退出の演出の時間を進める)
    m_cycleTimer -= dt;
    if (m_cycleTimer > 0.0f) return;  // 次の順番まで待つ

    switch (m_cyclePhase)
    {
    case CyclePhase::Joining:  JoinNextDemoBot(rule); break;  // 1人参加
    case CyclePhase::Full:     (退出へ)               break;
    case CyclePhase::Leaving:  LeaveNextDemoBot();    break;  // 1人退出
    }
}
```

`StartDemoCycle()`(70行)も、選ぶ所を分けました。

| 関数 | 中身 |
|---|---|
| `PickDemoShow` | 出し物を選ぶ(前と同じ物は続けない。`PGS_TITLE_SHOW` で最初の1回を決められる) |
| `PickDemoLineup` | 顔ぶれ: 並びをまぜて、先頭から銃側の人数、続けて盾側の人数を取る |

## 3. 置き場所を直した物: 吹っ飛ばしの文字

`UpdateDemoCycle` の中に、サイクルと関係のない「吹っ飛ばしの文字(+10%・ドボン!)を進めて消す」2行が入っていました。
`AgeDemoPopups()` にして、`UpdateBackgroundDemo` からサイクルの直後に呼ぶようにしました。

順番が変わっても同じ動きになる理由:

- 前も後も、文字は **毎フレーム1回** 進む(前は「次の順番まで待つ」の `return` より前に書いてあった)
- サイクル(参加・退出・次の出し物)は文字に触らないので、サイクルの前に進めても後に進めても同じ

## 4. 気をつけた所: switch の中の break

`case` を関数にする時は、中の `break` が「switch を抜ける」意味か、ループを抜ける意味かを確かめます([17](17_title_demo.md))。
今回は台本で「関数にする部分に `return`・`break`・`continue` が無い」ことを確かめてから移しました。
`case` の最後の `break` は switch に残しています。

台本は、消すはずの空の行の一覧に `case` の `}` の行を入れてしまい、何も書かずに止まりました。一覧を直して動かし直しました。

## 5. 確かめたこと

- Debug ビルドが警告・エラーなし
- タイトル画面を100秒動かして撮った: 5秒は1対1で始まり、20・40秒で人数が増え、60秒で減り(退出)、
  70〜90秒は別の顔ぶれで次の出し物が始まっていた。吹っ飛ばしの文字(+14% など)も出て、消えていた
- 試合と違い、背景の模擬戦は乱数で動くので、前と後で同じ絵にはならない。行の中身は台本で確かめて移した

# 77 画面どうしの食い違いを数える道具(NetTraceAnalyze の main)を分ける

(2026-12-02、ブランチ `refactor/split-nettrace`)

[71](71_server_records_tab.md) で見つけた残りの9つ目です。`tools/netlab/NetTraceAnalyze.cpp` は、同じPCで動かした全員の記録(ゲームの `--net-trace` で書いたCSV)を読み、「人のずれ・弾のずれ・被弾の納得・命中の納得・パリィの食い違い・相手の動きの滑らかさ」を数える計測の道具です。`main` が約302行あり、読み込みと6つの数え方と書き出しが全部 `main` の中にありました。

## 1. 分けた形

```cpp
int main(...)
{
    起動の指定を Options に読む
    TraceData data; LoadTraces(files, data);              // 読み込み
    PlayerErrors(data);                                   // 人のずれ
    MeasureSmoothness(data);                              // 相手の動きの滑らかさ(中で BestLag を使う)
    BulletErrors(data);                                   // 弾のずれ
    MeasureVictims(data, detail);                         // 被弾の納得(触れていなかった時は MeasureMissedHit)
    MeasureShooters(data, referee, ...);                  // 命中の納得
    MeasureParries(data, ...);                            // パリィの食い違い
    表を出す・ReportSmoothness・まとめの CSV に1行足す
}
```

| 部品 | すること |
|---|---|
| `TraceData` | 読んだ記録の入れ物(本人の位置・画面の相手の位置・弾・触れて見えた・パリィ・決まった判定・消えた弾)。記録した人ごとに分けた物も持つ |
| `ReadTraceLine` / `LoadTraces` | 1行を種類(M・P・B・S・R・G・D)ごとに入れる / 全部のファイルを読んで時刻順に並べる |
| `BestLag` | 本人の位置を何ms前にずらすと画面の相手と一番合うか(0〜400msを5msずつ試す) |
| `MeasureMissedHit` | 被弾が食い違った時、直前1秒にその弾が一番近づいた距離(`--detail` なら1件ずつ出す) |
| そのほか | 上の図の通り、数える物ごとに1つずつ |

## 2. 少しだけ変えた所

前は、記録した人ごとの一覧を `decisionsBy[obs]` のように `[]` で引いていました。`map` の `[]` は、無い時に空の物を足してしまいます(数えた結果は変わらないが、読むだけのつもりの所で入れ物が変わる)。分けた関数は読むだけ(`const`)にしたので、`find` で探し、無ければ飛ばす形にしました。

## 3. 確かめたこと

- `build.bat` と同じ指定(`/W4`)で、前と後の両方をビルドし、警告・エラーなし
- この道具は同じ記録を読めば必ず同じ答えを出すので、**前に計測した記録30組すべて**(`tools/netlab/out*` の中)を、前の exe と後の exe で読ませて比べた。`--detail`(食い違いを1件ずつ出す)・`--csv`・`--smooth-csv` も付けた
- 結果: 30組すべてで、出た表・1件ずつの行・2つのまとめの CSV が**1文字も違わなかった**
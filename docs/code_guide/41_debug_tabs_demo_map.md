# 41 F1 の「デモ」「マップ」のタブを見出しごとに分ける

(2026-12-02、ブランチ `refactor/split-debug-tabs-demo-map`)

[34](34_debug_tabs.md)(バランス・見た目のタブ)と同じやり方で、残りの長いタブ2つを、画面の見出しと1対1の関数にしました。

## 1. デモのタブ(約116行)

審査会で1台に窓を並べて見せる時や、試合の確認を早く済ませる時に使うタブです。

```cpp
void GameScene::DebugTabDemo()
{
    DebugDemoBotMode();       // botに動かしてもらうか(オフ・アクティブでない間だけ・常に)
    DebugDemoTimeScale();     // 試合の速さ(1〜3倍。ホストだけ)
    DebugDemoSkipMatch();     // 試合の進行を飛ばす(残り時間・制圧ゲージ・決着)
    DebugDemoTryEffects();    // 演出を試す(撃破・カウンター撃破・盾破壊・パリィ。自分の画面だけ)
    DebugDemoThisWindow();    // このウィンドウ(botが操作中か・ランチャーのデモ起動か)
    DebugDemoBotStrength();   // 強さ(反応の遅れ・狙いのブレ・撃つ間隔など)
}
```

## 2. マップのタブ(約111行)

マップの大きさ(小・中・大)を切り替えて試し、人数での段階分けや大きさごとの値を調整するタブです。

```cpp
void GameScene::DebugTabMap()
{
    BeginRuleLock();   // 試合のルールに関わる値なので、ホスト以外は触れないようにする
    (今の大きさを表示)
    const bool inMatch = (m_phase == GamePhase::Match);

    DebugMapLobbySize(inMatch);         // ロビー・練習で使う大きさ
    DebugMapRespawn();                  // リスポーン
    DebugMapPlayerTiers();              // 人数での段階分け
    DebugMapBaseScaling();              // 拠点の人数補正
    DebugMapPerSize(current, inMatch);  // 大きさごとの設定

    (最後の説明)
    EndRuleLock();
}
```

### 作り直す処理を関数に(RebuildLobbyMap)

前は関数の中にラムダ `rebuildNow`(今の大きさでマップを作り直して、自分をスポーン位置へ戻す)があり、
「ロビー・練習で使う大きさ」と「大きさごとの設定」の2つの見出しで使っていました。
見出しを別の関数にしたので、ラムダはメンバー関数 `RebuildLobbyMap` にしました。

### 試合中かどうか(inMatch)を渡す理由

試合中にマップを作り直すと、全員の画面と一致しなくなります。なので「大きさを切り替える」「値を変えたら作り直す」の2つの見出しは、
試合中は作り直さないようにしていました。この判定は `DebugTabMap` で1回だけして、2つの部品へ引数で渡しています。

## 3. 確かめたこと

- Debug ビルドが警告・エラーなし
- 台本で、見出しの行・塊の終わりの行・空行を確かめてから移した(`return` などが無いことも確かめた)
- `PGS_DEBUG_TAB=デモ` / `PGS_DEBUG_TAB=マップ` で、前(main)と後の exe のタブを撮って並べた

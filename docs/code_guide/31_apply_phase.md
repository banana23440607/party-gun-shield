# 31 ロビー・練習・試合の切り替え(ApplyPhase)を段階ごとに分ける

(2026-12-02、ブランチ `refactor/split-apply-phase`)

## 1. 何をする関数か

ロビー → 試合、試合 → ロビー、ロビー ⇔ 練習 と切り替える時、画面が暗くなります(暗転)。
暗転のいちばん暗い所で1回だけ呼ばれ、**中身を次のフェーズ用に入れ替える** のが `ApplyPhase()` です。
暗い間に入れ替えるので、マップを作り直したり、全員をスポーン地点へ戻したりしても、見ている人には見えません。

## 2. 前と後

前は約180行に、10種類くらいの「やり直し」が並んでいました。上から読むと何をしているかは分かりますが、
「どこからどこまでが何の準備か」は、コメントを探さないと分かりませんでした。

```cpp
void GameScene::ApplyPhase(GamePhase p)
{
    m_phase = p;
    ResetPhaseEffects(p);    // 登場の演出・結果画面・ヒント・BGM
    ApplyPhaseRules(p);      // 試合のルール(ホストから受け取ったバランス値)と擬似遅延
    ApplyPhaseMapSize(p);    // マップの大きさ
    ApplyPhaseScaling(p);    // 人数補正(盾の耐久値・弾のダメージなど)
    ResetMatchProgress();    // 拠点ゲージ・タイマー・戦績・告知・ふっとび%・置いてある物
    (スポーン地点へ戻す)

    if (試合)       EnterMatchPhase();     // 開始演出・全員の光の柱・カーソルを隠す
    else if (練習)  EnterPracticePhase();
    else            EnterLobbyPhase();     // 合図を押し直してもらう・カーソルを出す
}
```

### 順番に意味がある所(変えていない)

- **ルール → マップ → 人数補正**: ホストから受け取ったルールにマップの大きさが入っているので、ルールが先。
  人数補正は、マップの大きさごとの設定の上にかけるので、マップの後
- **人数補正 → ふっとび%・耐久値を戻す**(`ResetMatchProgress` の中の `ResetForNewRound`): 新しい耐久値の最大で満たすため、補正が先

## 3. まとめた物

### カーソルを隠す3行

試合に入る時と練習に入る時に、同じ3行(カーソルを隠す・窓の中に閉じ込める)がありました。`HideCursorForPlay()` にしました。

### 「早く入った順」の比べ方

試合の開始では、全員が光の柱と一緒に、陣営の中で早く入った順に少しずつ遅れて降り立ちます。
その順番を数える所に「時刻が早い、同じ時刻ならIDが小さい」が直接2回書いてありました。
これはホストの決め方と同じ並べ方 `ConnectedEarlier`([20](20_name_tags.md))なので、それを使うようにしました。答えは同じです。

```cpp
// 前
if (other.connectedAtEpochMs < connectedAt || (other.connectedAtEpochMs == connectedAt && otherId < id)) order++;
// 後
if (ConnectedEarlier(other.connectedAtEpochMs, otherId, connectedAt, id)) order++;
```

## 4. 確かめたこと

- Debug ビルドが警告・エラーなし
- 前(main)と後の exe で、サーバー1つ+Bot 2つを動かし、ロビー → 試合の開始 → 試合中を撮って並べた。試合が始まり(残り時間 5:00 → 4:59)、開始のヒント(突進)・HUD が同じに出て、20秒の時点でも残り時間 4:52 と同じだった

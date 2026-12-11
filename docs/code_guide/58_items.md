# 58 アイテム(UpdateItems・DrawItemOverlay)を、することごとに分ける

(2026-12-02、ブランチ `refactor/split-items`)

試合中に拠点のまわりに出てくるアイテム(ダンベル・ジャンボ・スニーカー・スター・ばんそうこう)の、
毎フレームの処理(約119行)と、画面の表示(約109行)を分けました。

## 1. 毎フレームの処理(UpdateItems)

```cpp
void GameScene::UpdateItems(float deltaSeconds)
{
    UpdateItemPickupFx(deltaSeconds);  // 拾った瞬間の演出と紙吹雪を進める
    TickItemTimers(deltaSeconds);      // 自分のアイテムの効き目の時間・置いてあるアイテムの寿命
    if (試合中でない) return;           // アイテムは試合中だけ
    SpawnItemsAsHost(deltaSeconds);    // ホスト: 決まった間隔で、空いている場所にアイテムを出す
    if (やられている・観戦) return;
    PickUpTouchedItem();               // 触れたアイテムを拾う
    UpdateStarKnock(deltaSeconds);     // スター: 触れた敵を吹っ飛ばす
}
```

「試合中だけ」「生きている人だけ」の早く戻る所(`return`)は、`UpdateItems` に残しました。
こうすると、上から読んで「どの処理が、どんな時だけ動くか」がそのまま分かります。

- **出す(ホストだけ)**: 決まった間隔で、まだアイテムが置いていない場所(1.5m以内に無い所)からランダムに選んで出し、全員へ知らせる。
  サーバーが審判をしている時はサーバーが出す
- **拾う**: 1.2m以内に入ったら拾い、全員へ知らせ、効き目を受け取る。今効いているアイテムと重ねて効く
- **スター**: スター中に触れた敵を、突進と同じように吹っ飛ばす(同じ敵へは0.6秒あける)

## 2. 画面の表示(DrawItemOverlay)

```cpp
void GameScene::DrawItemOverlay(ImDrawList* dl)
{
    DrawItemNameTags(...);   // 置いてあるアイテムの上の名前の札
    DrawItemPickupFx(...);   // 拾った瞬間: 画面のふちが光り、名前が大きく出て、説明が出る
    DrawItemConfetti(...);   // 紙吹雪
    DrawMyItemGauges(...);   // 自分のアイテムの残り時間のゲージ(重ねて効く分だけ下から積む)
}
```

拾った時の説明の文(「10秒間 ふっとばす力 1.5倍!」など)は、種類ごとに調整値から作る `ItemPickupDescription` にしました。

### 使っていなかった計算を消した

名前の札を描く所に、札の四隅を計算して、使わずに捨てる(`(void)p0; (void)p1;`)行が残っていました。
札は `PopUI::PillCentered` が真ん中の位置から描くので、この計算は要りません。消しても描く物は変わりません。

## 3. 確かめたこと

- Debug ビルドが警告・エラーなし
- 前(main)と後の exe で、HUD を見本で出した試合の画面を撮って並べ、同じに出た
- ただし、撮った時刻(試合の最初の20秒ほど)にはまだアイテムが出ておらず、HUD の見本にもアイテムは入っていないので、アイテムの札・ゲージ・拾った瞬間の演出そのものは撮れていない。塊を行の順のまま移したことを1行ずつ見比べて確かめた

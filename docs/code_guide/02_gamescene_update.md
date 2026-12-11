# 02 GameScene::update() の1フレーム

(2026-12-02、ブランチ `refactor/split-gamescene-update`)

[01](01_gamescene_init.md) で `init()` を整理したのに続いて、毎フレーム呼ばれる `update()` を整理しました。
動きは変えていません。ここでは **1フレームの中で何がどの順に起きるか** を説明します。

## 1. 前と後

| | 前 | 後 |
|---|---|---|
| `update()` の長さ | 約870行 | 約180行 |
| 中に直接書いてあった塊 | 13個(最大はアニメーションの約250行) | 名前の付いた関数へ移した |
| 「自分がホストか」を数える同じ処理 | 4か所(`AmIHost()` と `IsLocalHost()` は中身が1文字も違わなかった) | `IsLocalHost()` と `CountLobbyReadiness()` の2つ |

## 2. 時間は2種類ある

`update(delta)` の `delta` は、前のフレームから **実際に過ぎた時間**(マイクロ秒)です。
このゲームには時間を伸び縮みさせる仕組みが3つあるので、最初に2種類の時間に分けます。

```cpp
const float realSeconds = delta / 1000000.0f;   // 実際に過ぎた秒
delta = ScaleFrameTime(delta, realSeconds);     // ゲームを進める時間に変える
const float deltaSeconds = delta / 1000000.0f;  // 同じ物を秒で
```

`ScaleFrameTime()` がかける物:

| 仕組み | 倍率 | ねらい |
|---|---|---|
| 倍速 | ホストが選んだ 1〜3倍(全員がホストに合わせる) | 動画や展示で早く回す |
| パリィのヒットストップ | 0倍(一瞬止める) | 「弾いた!」の手応え |
| 決着のスロー | 0.3倍 | 勝負が決まった瞬間を見せる |

使い分け:

- **`realSeconds`(現実の時計)** … 通信の計測、弾の結果待ち、つなぎ直しの間隔、告知。
  倍速にしても回線は速くならないし、ヒットストップ中も通信は止めたくないから。
- **`deltaSeconds`(ゲームの時計)** … 移動、弾、アニメ、演出、拠点の制圧、残り時間。

## 3. 1フレームの順番

`update()` は次の8段階になっています(コードにも `// ---- 1. ... ----` の見出しを付けた)。

```
1. 時間を決める        ScaleFrameTime
2. 入力                UpdateCursorAndInput / HandleDebugKeys / HandleLobbyKeys / UpdateDemoAutoStart
                       (+ 遅延の計測 UpdateLatency、弾の結果待ち ResolvePendingHits)
3. 自分を動かす        UpdateDemoBot → m_player->update → UpdateMyTackle
4. アニメ・撃つ・カメラ UpdateHoleDives → UpdateAnimations → TryFire/SpawnBullet → 演出 → UpdateCamera
5. 画面と試合の進み    UpdatePhaseCover → CheckMatchStartSignal → ReceiveMatchRules → UpdateBaseCapture
                       → UpdateDefenderRecover → 告知・ヒント
6. 通信の合図を反映    UpdateReconnect → 切断 → SpawnRemoteBullets → ApplyShieldHitEvents → ApplyParryEvents
                       → 撃破 → ApplyKnockEvents → 爆弾・アイテム
7. 物を進める          UpdateDustTrails → パーティクル → StepBullets(弾の移動と当たり)
8. 送る                SendMyState
```

### 順番に意味がある所

- **自分を動かす → アニメ → カメラ**
  アニメは「今動いているか」で歩き/走りを選ぶので、先に動かす必要がある。
  カメラは動いた後の位置に置かないと、1フレーム遅れて付いてくる(揺れて見える)。
  演出の揺れ(`UpdateFeedback`)もカメラより先に進める。
- **ロビーの並び・観戦の切り替え → カメラ**(`UpdateLobbyLineup` / `UpdateSpectate`)
  どこを映すかを決めてからカメラを置く。
- **届いた合図の反映 → 弾を進める**
  他の人の弾を先に作っておくと、同じフレームの `StepBullets` で一緒に動いて当たりも調べられる。
- **送るのは一番最後**(`SendMyState`)
  このフレームで動いた後の、いちばん新しい位置・状態を送るため。
  このフレームで起きた合図(撃った・当たった・パリィ)もここでまとめて送る。

## 4. 移した関数

| 関数 | 中身 |
|---|---|
| `ScaleFrameTime` | 倍速・ヒットストップ・決着のスローをかけた「ゲームを進める時間」を返す |
| `UpdateCursorAndInput` | Escでカーソルを出し入れ、操作を受け付けるか、構えの方式、Tabの戦績表 |
| `HandleDebugKeys` | F1・F2・F4 |
| `HandleLobbyKeys` | ロビーの準備OK(Space)と試合開始(Enter) |
| `UpdateDemoAutoStart` | `--demo-autostart` の自動試合開始 |
| `UpdateAnimations` / `DriveOneAnimation` | 全員のアニメーション / 1人分のクリップ選びと進め方 |
| `CheckMatchStartSignal` | 試合開始の合図を探す(ホストならルールと人数を送る) |
| `UpdateDefenderRecover` | 盾の陣営が拠点で立て直す |
| `UpdateReconnect` | 接続が切れたらつなぎ直す |
| `SpawnRemoteBullets` | 他の人の弾を自分の画面に出す |
| `ApplyShieldHitEvents` / `ApplyParryEvents` | 盾で受けた・パリィした合図の反映 |
| `UpdateDustTrails` | 突進・ダッシュの土煙 |
| `SendMyState` | 自分の状態と合図を送る |

### アニメーションのラムダについて

前は `update()` の中に `auto driveOneAnimation = [&](...) { ... };` というラムダがありました。
`[&]` は「周りのローカル変数を全部参照で使う」という意味で、中では `animDeltaSeconds` を使っていました。
メンバー関数 `DriveOneAnimation()` にする時は、それを **引数で渡す** ようにしました。
`[&]` だと何を使っているかがコードを全部読まないと分からないが、引数にすると関数の頭を見るだけで分かります。

## 5. 同じ処理を1つにまとめた

ロビーで「自分がホストか」「何人いて、何人が準備OKか」を数える処理が、4か所にありました。

- `AmIHost()` と `IsLocalHost()`: 中身がまったく同じ関数が2つ → `IsLocalHost()` だけにした
- 試合開始のキー操作と、デモの自動開始: 同じループを2回書いていた → `CountLobbyReadiness()` にした

```cpp
struct LobbyReadiness { bool isHost; int guests; int readyGuests; };
LobbyReadiness CountLobbyReadiness();
```

こうしておくと、ホストの決め方を変える時(例: 同じ時刻ならIDの小さい方、という決まりを足した時)に
1か所直せば全部に効きます。前は4か所のどれかを直し忘れると、画面ごとにホストが食い違うおそれがありました。

## 6. 確かめたこと

- Debug ビルドが警告・エラーなしで通る
- ローカルのサーバー + Bot 2人で、デモの自動開始(`CountLobbyReadiness` を使う)で試合が始まり、
  残り時間が進み、HUD が出る

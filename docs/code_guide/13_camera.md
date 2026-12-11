# 13 カメラ UpdateCamera を段階ごとに分ける

(2026-12-02、ブランチ `refactor/split-camera`)

## 1. カメラは「段階を重ねて直していく」作り

`UpdateCamera()`(約360行)は、毎フレーム **カメラの位置と見る先** を決めます。
1回で答えを出すのではなく、ふつうの位置を出してから、段階ごとに少しずつ直していく作りです。

```cpp
void GameScene::UpdateCamera(uint64_t delta)
{
    if (ロビー) { UpdateLobbyCamera(); return; }      // ステージに並んだ人を正面から
    UpdateIris(dt);                                   // 落ちた時のアイリス
    UpdateGuardFx(dt);                                // ガードしている感
    if (観戦) { SpectateCamera(dt); return; }

    yaw, pitch, playerPos, focusPoint(頭の上), backDirection(真後ろの向き) を出す

    UpdateFirstPersonBlend(dt);                                        // 構えたら一人称(肩越し)へ寄せる
    const float currentDistance = CameraArmLength(dt);                 // 腕の長さ
    focusPoint = ApplyShoulderOffset(focusPoint, yaw, backDirection, currentDistance, dt);  // 肩の上へずらす
    UpdateCameraFov(dt);                                               // 視野角
    Vector3 cameraPos = SolveCameraAgainstWalls(focusPoint, yaw, backDirection, currentDistance, dt);  // 壁よけ
    cameraPos.y -= UpdateLandingDip(playerPos.y, dt);                  // 着地の沈み

    床より下へ回り込まない・壁の面から少し離す・見る先(lookat)を決める

    ApplyIntroShot(cameraPos, lookat, dt);           // 試合開始の演出
    ApplyFallShot(cameraPos, lookat, backDirection); // 落ちた時の演出
    m_camera.SetPosition(cameraPos); m_camera.SetLookat(lookat);
    UpdateSelfModelVisibility(cameraPos, dt);        // 寄りすぎたら自分のキャラを透かす・隠す
}
```

## 2. 分け方: 段階どうしで渡す値を、引数と戻り値にする

[12](12_lobby_menu.md) のロビーでは値を構造体にまとめましたが、カメラは **1本の流れ** なので、
各段階の関数が「受け取る物」と「返す物」をはっきりさせる形にしました。

| 段階 | 受け取る | 返す |
|---|---|---|
| `CameraArmLength` | 時間 | 腕の長さ |
| `ApplyShoulderOffset` | 回り込みの中心・向き・腕の長さ | ずらした後の中心 |
| `SolveCameraAgainstWalls` | 中心・向き・腕の長さ | 壁に埋まらないカメラの位置 |
| `UpdateLandingDip` | 足元の高さ | 沈ませる量 |
| `ApplyIntroShot` / `ApplyFallShot` | カメラの位置・見る先(参照) | 同じ物を書き換える |

- `ApplyShoulderOffset` は `Vector3 focusPoint` を **値で** 受け取り、直した物を返す(呼んだ側の変数を勝手に変えない)
- 演出の2つは `Vector3&`(参照)で受け取って書き換える(「場合によっては上書きする」段階なので)

関数の頭を見るだけで「この段階は何を見て、何を変えるか」が分かります。

## 3. ついでに直した物: 場所のずれたコメント

肩越しの処理の上に、こう書いてありました。

> 壁回避。本来の距離に対する「壁に当たらずに済む割合」を求め、縮む時は即座に合わせ、伸びる時だけゆっくり戻す…

これは壁よけの説明で、すぐ下の肩越しの処理とは関係ありませんでした(壁よけを作り直した時に、説明だけ元の場所に残った)。
壁よけの関数 `SolveCameraAgainstWalls` の上へ移しました。

## 4. 確かめたこと

- Debug ビルドが警告・エラーなしで通る(1回目で通った)
- ロビーのカメラ: 分ける前と後を同じ撮り方で並べて、同じ映り方
- 試合のカメラ: 肩越しの見え方・壁際での寄り方・自分のキャラを隠す動きが、前の回と同じように出る

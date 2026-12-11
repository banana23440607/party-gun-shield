# 99. 全画面の切り替えを F11 へ・陣営に合わないヒントを出さない

2026-12-07。遊んだ人から2つ言われた事を直しました。

## 1. タイトルで F3 を押すと、つなぐのと一緒に画面の大きさが変わる

### 何が起きたか

F3 キーに、2つの仕事が付いていました。

| 場所 | F3 の仕事 |
| --- | --- |
| `game.cpp` の `gameupdate`(どの場面でも、毎フレーム) | 全画面 ⇔ 窓 の切り替え(`Application::ToggleBorderless`) |
| `TitleScene::update`(タイトルだけ) | Azure のサーバーへ、入力せずにすぐつなぐ |

`gameupdate` は場面(シーン)の更新より先に、キーを見ます。
そのためタイトルで F3 を押すと、**同じフレームで両方が動きます**。
「Azure につなぐ」つもりで押したのに、画面の大きさまで変わってしまい、不愉快でした。

### 直し方

全画面の切り替えを **F11** に移しました(F3 の「Azure にすぐつなぐ」はそのまま)。
F11 は、ブラウザなど多くのアプリで「全画面」に使われているキーなので、覚えやすいです。

先に、F11 がほかで使われていないかを確かめました。

- ゲームのキー入力(DirectInput の `DIK_F11`)… 使っている所は無し(使っているのは F1・F2・F4・F9 と、タイトルの F3 だけ)
- ImGui のキー(`ImGuiKey_F11`)・Windows の仮想キー(`VK_F11`)… ImGui の中の変換表にあるだけで、ゲームからは使っていない
- デバッグ用のキー … F1(デバッグ画面)・F2・F4(GameScene)・F9(Debug だけ、モデル確認の場面)で、F11 は空き

```cpp
// game.cpp(gameupdate の中)
if (CInputManager::GetInstance().IsKeyTriggered(DIK_F11))
{
    Application::ToggleBorderless();
}
```

### キーを書いている所

全画面の切り替えのキーを書いている所を探しました(遊び方 `HowToPlay.cpp`・F1 のデバッグ画面・README・`docs\code_guide\`・`make_dist.ps1`)。
**F3 = 全画面 と書いている所はどこにもありませんでした**(`game.cpp` のコメントだけ)。

そのため、今まで全画面の切り替えは「知っている人だけが使えるキー」でした。
タイトルの1段目の下にある F3 の案内の下へ、1行足しました。

```
F3: Azureのサーバーにすぐつなぐ
F11: 全画面 / 窓 の切り替え
```

## 2. 盾の陣営なのに、曲射のヒントが出る

### 何が起きたか

初めての人向けのヒント(2026-11-17)は、きっかけが来た時に画面の下へ一言ずつ出します。

| ヒント | きっかけ | 使える陣営 |
| --- | --- | --- |
| 溜め撃ち `GunCharge` | 練習・試合に入って4秒 | 銃 |
| 突進 `ShieldTackle` | 練習・試合に入って4秒 | 盾 |
| 曲射 `GunArc` | 自分の弾が盾に3回止められた(`m_hintBlockedShots`) | 銃 |
| パリィ `ShieldParry` | パリィにならずに3回ガードした(`m_hintPlainBlocks`) | 盾 |
| ふっとび% `KnockHigh` | ふっとび% が 80 を超えた | どちらも |

このゲームでは、**どちらの陣営も銃と盾の両方を持てます**。違うのは得意技だけです(`Player.h`)。

- `CanUseGunSkills()`(溜め撃ち・曲射)… 銃の陣営だけ
- `CanTackle()`(突進)・`CanParry()`(パリィ)… 盾の陣営だけ

ところが、曲射とパリィのヒントのきっかけは陣営を見ていませんでした。

- 盾の陣営が銃に持ち替えて撃ち、その弾が3回止められると → **曲射のヒント**(盾の陣営は曲射に切り替えられない。`Player::UpdateShotMode` で止めている)
- 銃の陣営が盾に持ち替えて3回ガードすると → **パリィのヒント**(銃の陣営の盾はガードだけで、パリィは出ない)

ユーザーが見つけたのは1つ目ですが、ほかのヒントも見て、2つ目も同じ形の間違いだと分かったので一緒に直しました。
溜め撃ち・突進のヒントは、もともと `UpdateHints` で陣営を見ていたので正しく出ていました。ふっとび% はどちらの陣営にも合います。

### 直し方

3か所で陣営を見るようにしました。

1. **きっかけを数える所**: 使えない陣営の時は数えない
   ```cpp
   // GameSceneBullets.cpp(OnMyBulletResult)
   if ((outcome == "Block" || outcome == "Parry") && m_player->CanUseGunSkills() && !m_player->IsArcMode())
   // GameSceneFeedback.cpp(OnGuardImpact)
   if (!parry && m_player->CanParry() && ++m_hintPlainBlocks >= 3) ShowHint(HintId::ShieldParry);
   ```
2. **ヒントを並べる所**(`ShowHint`): 新しく作った `HintFitsMyTeam` で、今の陣営に合わないヒントは並べない。
   この時「もう見た」の印(`s_hintSeen`)も付けないので、あとで使える陣営になった時にはちゃんと出ます
3. **ヒントを出す所**(`UpdateHints`): 順番待ちの中から、今の陣営に合う物を先に出す。合わない物は順番待ちに残す
   (並べた後に陣営が変わった時のため。今は練習・試合の途中で陣営は変わらないが、念のため)

ヒントの技とその陣営の対応は `HintFitsMyTeam` の1か所にまとめ、`Player` の `CanUseGunSkills`・`CanTackle`・`CanParry` をそのまま使っています。
技を使える陣営を変えた時も、ヒントが自然に付いてきます。

```cpp
bool GameScene::HintFitsMyTeam(int index) const
{
    switch (static_cast<HintId>(index))
    {
    case HintId::GunCharge:
    case HintId::GunArc:       return m_player->CanUseGunSkills();
    case HintId::ShieldTackle: return m_player->CanTackle();
    case HintId::ShieldParry:  return m_player->CanParry();
    default:                   return true;  // ふっとび%は、どちらの陣営にも合う
    }
}
```

## 3. 確かめ方

- Release x64 のビルドでエラー 0
- 自動テスト(`tools\check\run_tests.ps1 -Config Release`)… 36 個中 36 個通過
- exe(`PGS_MUTE=1`)を起動し、タイトルでゲームの窓を前に出してから、スキャンコードでキーを送って窓の大きさを読んだ

  | した事 | 窓の大きさ |
  | --- | --- |
  | 起動した直後 | 1920×1080(全画面) |
  | F11 | 1618×947(窓) |
  | F3 | 1618×947(変わらない。Azure の部屋へつなぎに行った) |
  | もう一度 F11 | 1920×1080(全画面へ戻る) |

- ヒントは、確かめる時だけ一時的に「練習・試合に入って4.5秒で、弾を止められた・盾で受けた を3回ずつ起こす」印を入れてビルドし、
  Bot 2人の短い試合(`tools\check\bot_match.ps1`、約50秒)を2秒おきに撮った(印は確かめた後に外した)

  | Bot | 1つ目のヒント | 2つ目のヒント |
  | --- | --- | --- |
  | 銃の陣営 | 溜め撃ち | **曲射**(今まで通り出る)。パリィは出ない |
  | 盾の陣営 | 突進 | **パリィ**。曲射は出ない(盾の陣営の Bot も銃に持ち替えて撃っていた) |

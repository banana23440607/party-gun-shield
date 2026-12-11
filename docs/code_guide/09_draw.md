# 09 draw() を描く順番だけにする

(2026-12-02、ブランチ `refactor/split-draw`)

## 1. 前と後

`GameScene::draw()`(3Dを描く関数)は約390行で、中にラムダが4つありました。

```cpp
void GameScene::draw(uint64_t delta)
{
    if (Renderer::ShadowsWanted()) DrawShadowMap();   // 太陽から見た影(シャドウマップ)
    m_camera.Draw();
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();

    DrawArena();           // 空・マップ・空の飾り・ロビーのステージ・置いてあるアイテム
    DrawBlobShadows();     // キャラの足元の丸い影
    DrawCharacters();      // 自分・相手・練習のダミー(スキン用のシェーダー)

    DrawSpawnPillars();    // 登場の演出の光の柱(キャラの後)
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();

    DrawHeldItems();       // 手に持った銃・盾
    DrawCollisionBoxes();  // F2: 当たり判定の箱
    DrawParticles();       // パーティクル(加算合成)
    DrawBullets();         // 弾(飴玉)
    DrawBlastFx();         // 爆発の球
}
```

## 2. 描く順番に意味がある

GPU は、後に描いた物を前の物の上に重ねます(奥行きの比べっこ = 深度テストで、手前の物が残る)。

| 順番 | 理由 |
|---|---|
| 空を最初に、深度を書かずに | 何よりも奥にある。深度を書かないので、後から何を描いても上に乗る |
| 地面・壁 → 足元の影 → キャラ | 影は地面の上、キャラは影の上 |
| キャラはスキン用のシェーダー、それ以外はスキン無し | キャラはボーンで曲がる(スキニング)。描き終えたらシェーダーを戻す |
| 手に持つ物はキャラの後 | キャラを描きながら「どの手に何を持つか」を集めて、最後にまとめて描く |
| **半透明・光る物は最後**(光の柱・パーティクル・弾・爆発) | 半透明は「後ろにある物に色を混ぜる」。後ろの物がまだ描かれていないと、混ぜる相手がいない(透けて見えない) |

## 3. キャラに重ねる「殻」

試合・練習の間、キャラには3種類の縁が付きます。

| 関数 | 何か |
|---|---|
| `DrawTeamOutline` | 陣営の色の細い縁取り |
| `DrawParryAura` | パリィを受け付けている間の白金色の光 |
| `DrawItemAura` | アイテムが効いている間の光(スターは虹色) |

どれも **インバーテッドハル** という描き方です。

1. キャラのモデルを、体の真ん中を中心に少しだけ大きくする
2. 表ではなく **裏の面だけ** を1色で描く(カリングを反対にする)
3. その上に本体をふつうに描く → はみ出した外側だけが縁として残る

前は「少し大きくする行列」の計算が3つのラムダに1つずつ書いてあり、光る2つは描く手順(加算合成にする → 描く → 戻す)も同じ物の写しでした。
これを2つの関数にまとめました。

```cpp
// 体の真ん中を中心に grow 倍ふくらませた行列
static Matrix4x4 ShellWorld(const Matrix4x4& baseWorld, float modelHeight, float modelScale, float grow);
// 加算合成で、emission の色の殻を重ねる
void DrawGlowShell(CAnimationObject& anim, const Matrix4x4& shellWorld, const Color& emission);
```

```
ShellWorld = 平行移動(体の真ん中を原点へ) × 拡大(grow) × 平行移動(元の高さへ戻す) × baseWorld
```

足元を中心に大きくすると殻が上へずれるので、真ん中へ動かしてから大きくして戻します(行列の掛け算の順番がそのまま手順)。
前の縁取りは `(移動×拡大×移動)` を作ってから `× baseWorld` していましたが、行列の掛け算は順番さえ同じならどこから掛けても同じ(結合法則)なので、結果は変わりません。

### ラムダ → メンバー関数

前のラムダは `[&]`(周りの変数を何でも使える)で、使っていた周りの変数は `showTeamOutline`(試合か練習か)の1つだけでした。
メンバー関数 `CharacterShellsVisible()` にして、3つの関数がそれを呼ぶようにしました。

## 4. 途中のコンパイルエラー

```
'void Renderer::SetWorldMatrix(Matrix4x4 *)': 引数 1 を 'const Matrix4x4 *' から 'Matrix4x4 *' へ変換できません
```

学校の配布の `Renderer::SetWorldMatrix` は、書き換えない行列でも `const` でないポインタを受け取ります。
`const` の行列を渡せないので、いったんローカル変数に写してから渡しました。

## 5. 確かめたこと

- Debug ビルドが警告・エラーなしで通る
- ローカルのサーバー + Bot 2人の試合で、前(r8)と後(r9)の相手のキャラを切り抜いて並べ、縁取りが同じに出ることを見た。
  後の画面では、ガード中の相手にパリィの光(盾のふちの白金色)も出ていた

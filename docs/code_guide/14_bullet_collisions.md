# 14 弾の当たり判定 CheckBulletCollisions を分ける

(2026-12-02、ブランチ `refactor/split-bullet-collisions`)

## 1. 前と後

`CheckBulletCollisions()`(約340行)は、飛んでいる弾が何かに当たったかを毎フレーム調べる、ゲームの中心の関数です。
1発の弾について8種類の調べ方を順に行い、当たった弾を消していました。

```cpp
void GameScene::CheckBulletCollisions()
{
    for (弾を1発ずつ)
    {
        const bool remove = CheckOneBullet(弾, 相手の状態, 受信したそのままの状態);
        if (remove) 消す; else 次へ;
    }
}

bool GameScene::CheckOneBullet(...)   // 1発の弾の調べ方の順番。返すのは「この弾を消すか」
{
    hit = BulletHitsTerrain(...);                    // 地面・壁・遮蔽物
    if (!hit) hit = (BulletHitsBomb(...) >= 0);      // 爆弾積み木
    曲射の爆発・爆弾に火を付ける
    if (!hit) hit = BulletHitsRemotePlayers(...);    // 相手(結果待ち・跳ね返し・爆発も)
    if (!hit && 敵の曲射) hit = EnemyArcHitsMe(...);        // 敵の曲射が自分に(見た目の爆発)
    if (!hit && 自分へ戻る弾) hit = BulletHitsSelf(...);    // 練習ダミーの弾・跳ね返った自分の弾
    if (!hit && 敵の弾でパリィ受付中) PredictMyParry(...); // パリィの先出し
    hit = MarkBulletTouchingMe(..., hit);           // 計測の記録・サーバーが当てた弾を消す
    return hit;
}
```

| 関数 | 行 |
|---|---|
| `CheckBulletCollisions` | 13 |
| `CheckOneBullet` | 61 |
| `BulletHitsTerrain` / `BulletHitsBomb` | 16 / 16 |
| `BulletHitsRemotePlayers` | 87 |
| `EnemyArcHitsMe` | 13 |
| `BulletHitsSelf` | 82 |
| `PredictMyParry` | 32 |
| `MarkBulletTouchingMe` | 23 |

## 2. 「いつ調べるか」と「どう調べるか」を分けた

`CheckOneBullet` には **いつ調べるか**(条件: まだ当たっていない・敵の弾・パリィ受付中…)を、
各関数には **どう調べるか**(箱と球の当たり・盾の向き・跳ね返し)を書きました。
弾の当たりの流れを説明する時は `CheckOneBullet` だけを見せればよくなります。

## 3. 移す時に気をつけたこと(移す前に台本を見直して3つ直した)

台本で機械的に移す前に、出来上がる形を読み直して、間違いを3つ見つけてから動かしました。

1. **音の順番**: 地形に当たった時、元は「`hit = true;` → 当たった音を鳴らす → `break;`」の順でした。
   `hit = true;` を `return true;` に置き換えると、**音を鳴らす前に抜けてしまう**。
   → `hit = true;` を消し、音の後の `break;` を `return true;` にした。
2. **曲射の爆発**: 自分に当たった時に `return true` が抜けていて、当たっても「当たっていない」を返す形になっていた。→ 手で書いた
3. **字下げの量**: ループの中(8文字)と、その中の `if` の中(12文字)を取り違えていた所が2か所

「機械的に移す」と言っても、**置き換えの規則が中身の意味(順番・戻り値)と合っているか** は、人が確かめる必要があります。

### break が抜けるのは「一番内側のループ」だけ

相手との判定には `for (相手を1人ずつ) { ... break; }` がありました。
`break` は一番内側のループ(相手のループ)だけを抜けるので、ループごと関数に移せば、関数の中でも同じ意味のままです。
関数の最後で `return hit;` を返します。

`hit` は「当たったか」ではなく **「この弾を消すか」** です。パリィで跳ね返した時は当たっていても `false`(消さずに飛ばし続ける)になります。

## 4. 同じ物を1つにまとめた

- **弾を盾で跳ね返す手順**(反射の式 `r = d - 2(d・n)n`・追尾にする・盾の前へ押し出す・寿命を数え直す)が3か所
  (相手の盾 / 練習ダミー / パリィの先出し)に写してあった → `ReflectBulletOffShield(bullet, 盾の正面)`
- **自分の体の真ん中**(足元 + 足元のずれ + 体の高さの半分)が3か所 → `SelfBodyCenter()`

## 5. 確かめたこと

- Debug ビルドが警告・エラーなしで通る
- 分ける前と後の exe で、ローカルのサーバー + Bot 2人の試合を55秒ずつ、**サーバーの審判あり・なし** の両方で動かし、
  計測の記録(`--net-trace`)の種類ごとの数を比べた。どちらも同じ種類の記録が同じくらい出た(Bot の動きは毎回違うので、数はぶれる)

| 審判 | | 決まった結果(D) | サーバーが消した弾(G) |
|---|---|---|---|
| あり | 前 / 後 | 34 / 14 | 93 / 88 |
| なし(各画面が判定) | 前 / 後 | 18 / 20 | — |

- 練習ダミーの弾(`BulletHitsSelf`)は F1 で練習ダミーを出した時だけ通るので、この比べ方では通っていない
  (中身は移しただけで、変えたのは跳ね返しを `ReflectBulletOffShield` にした所だけ)

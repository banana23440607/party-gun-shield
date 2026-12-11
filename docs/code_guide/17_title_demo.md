# 17 タイトルの背景の模擬戦 UpdateBackgroundDemo を分ける

(2026-12-02、ブランチ `refactor/split-title-demo`)

## 1. 前と後

タイトル画面の後ろで流れている Bot どうしの模擬戦は、`UpdateBackgroundDemo()` 1つで約770行でした。
Bot の考え・守り・撃つ・動く・向く・アニメーション、弾、カメラが、全部この中にありました。

```cpp
void TitleScene::UpdateBackgroundDemo(uint64_t delta)
{
    (Botを1体ずつ読む・参加と退出のサイクル・今の出し物の決まり)

    for (size_t i = 0; i < m_demoBots.size(); ++i) UpdateDemoBot(i, rule, dt);  // Bot 1人ずつ

    UpdateDemoBullets(rule, dt);  // 弾を進め、壁・Bot・ガードに当てる
    UpdateDemoCamera(rule, dt);   // カメラのカットを選び、拠点のまわりを回す
}
```

Bot 1人の動きは、順番がそのまま読めるようにしました(新しいファイル `TitleSceneDemoBot.cpp`)。

```cpp
void TitleScene::UpdateDemoBot(size_t i, const ShowRule& rule, float dt)
{
    (タイマーを進める)
    DemoIntent intent;
    if (!transitioning && !b.flying) intent = ThinkDemoBot(i, rule);  // 考える
    Vector3 wish = intent.wish;
    int faceTarget = intent.faceTarget;

    UpdateDemoGuard(b, rule, transitioning, dt);             // 守り: ガードの構え直し・パリィの空振り
    UpdateDemoRecover(b, dt);                                // 拠点で立て直す(%が下がる)
    UpdateDemoFire(i, rule, transitioning, faceTarget, dt);  // 攻め: リロード・溜め撃ち・撃つ
    PushApartDemoBots(i, wish);                              // 押し合う
    if (b.flying) FlyDemoBot(b, dt);                         // 吹っ飛んでいる間は飛ぶだけ
    else          WalkDemoBot(b, wish, dt);                  // それ以外は歩く
    TurnDemoBot(b, faceTarget, dt);                          // 向き
    AnimateDemoBot(b, dt);                                   // アニメーション
}
```

| ファイル | 中身 | 行 |
|---|---|---|
| `TitleSceneDemo.cpp` | 本体・参加と退出・弾・カメラ・紙吹雪・見どころカメラ・描画 | 1,374 → 851 |
| `TitleSceneDemoBot.cpp`(新しい) | Bot 1人の動き(23の関数) | 665 |

いちばん長い関数は、`UpdateDemoBullets` の68行になりました(前は770行)。

## 2. 「考える」を状態ごとの関数に: switch の break が return になる

前は `switch (b.state)` の中に5つの状態(前進・遮蔽物の裏・拠点に居座る・持ち場・詰め寄る)の中身が全部書いてありました。
それぞれの中身を `ThinkAdvance` などの関数にして、**向かいたい速度と、体を向ける相手** を1つの型で返すようにしました。

```cpp
struct DemoIntent
{
    Vector3 wish{};           // このフレームで向かいたい速度
    int     faceTarget = -1;  // 体を向ける相手(-1なら進行方向)
};
```

case の中の `break` は「この状態の考えはここまで」の意味なので、関数にした後は `return out;` になります。
例えば前進では、ルートの最後に着いた時に「拠点に居座る」へ切り替えて、その場で抜けています。

```cpp
if (b.waypoint + 1 >= static_cast<int>(route.size()))
{
    b.state = DemoState::Capture;
    ...
    return out;   // 前は break;(速度0・向く相手なしのまま、switch を抜けていた)
}
```

`out` は何も入れていなければ「速度0・向く相手なし」なので、前の `break` と同じ結果になります。
5つの case の中には `for` などのループが無いので、`break` は全部「switch を抜ける」意味でした(全部 `return out;` にしてよい)。
[15](15_result_screen.md) の結果画面では、内側のループの `continue` だけは変えてはいけませんでした。毎回、`break`・`continue` がどのループの物かを確かめます。

## 3. ラムダをメンバー関数に

前は関数の先頭で4つのラムダ(`bodyCenter`・`present`・`canSee`・`nearestVisibleEnemy`)を作り、770行の中で使っていました。
分けた関数どうしで使えるように、名前を付けたメンバー関数にしました。

| 前(ラムダ) | 後 | static |
|---|---|---|
| `bodyCenter(b)` | `DemoBodyCenter(b)` | ○(Bot だけを見る) |
| `present(b)` | `IsDemoPresent(b)` | ○ |
| `canSee(from, to)` | `DemoCanSee(from, to)` | ○(マップだけを見る) |
| `nearestVisibleEnemy(i, range)` | `NearestVisibleEnemy(i, range)` | ×(全員の一覧 `m_demoBots` を見る。`const`) |
| `fireAt(enemy, charged)` | `FireDemoBullet(i, enemy, charged)` | ×(弾の一覧に足す) |

`static` は「そのクラスの物(`m_` の付いた変数)を使わない」という印です。読む人には「この関数は渡した物だけで決まる」と分かります。

## 4. 分けていて見つけた、前からの不具合(この周では直さない)

拠点で立て直す所(`UpdateDemoRecover`)は、こうなっています。

```cpp
if (盾の陣営 && 撃破中でない && 飛んでいない && 最後に%を増やされてから2秒たった)
{
    拠点の中なら %を少し下げる
}
else
{
    b.guarding = false;   // ← ガードを下ろす
}
```

git の履歴を見ると、この `else` は元々 **ガードの if**(「盾の陣営で、撃破中・演出中・飛んでいない時はガードを構え直す」)の物でした。
11/30 に「拠点で立て直す」を本編に合わせて足した時、ガードの if と `else` の **間** に差し込んだので、`else` が立て直しの if に付いてしまいました。

その結果、盾の Bot は **撃たれてから2秒の間、ガードを構えられません**(構えてもすぐ下ろされる)。
タイトルの見せ場のパリィが、思ったより出にくくなっていたはずです。

この周は「動きを変えずに分ける」ので、そのまま残して印(コメント)だけ付けました。直すのは次の周([18](18_title_guard_fix.md))です。
分けて「立て直し」が1つの関数になったことで、`else` の中身(ガードを下ろす)が関数の名前と合っていないのが目立つようになり、見つけられました。

## 5. 確かめたこと

- Debug で警告・エラーなしでビルドが通る
- タイトル画面を60秒動かし、10秒ごとに撮った: Bot の参加(光の柱)・撃ち合い・「パリィ!」・頭の上の%が増える(24%・41%・88%)・カメラのカット(引き・低め・俯瞰)が出て、落ちない
- 背景の模擬戦は乱数で動くので、前と後で同じ絵にはならない。代わりに、台本で **行の中身を1行ずつ確かめてから** 移した(合わない行があったら何も書かずに止まる)

## 6. 台本の作り

`scratchpad/split_demo.ps1`(作業用)で、

1. 移す行の番号と、その行に入っているはずの文字を 100か所ほど確かめる(違ったら止まる)
2. 行を取り出して左の空白を減らす(減らす分の空白が無い行があったら止まる)
3. ラムダの呼び出しをメンバー関数の呼び出しに置き換える(`-creplace`、大文字小文字を区別する)
4. 置き換え残しが無いか確かめてから、ファイルを書く

最初に書いた台本を動かす前に読み直して、弾のところでラムダの置き換えを忘れていたのを見つけました(4の確かめでも止まるようにしてあった)。

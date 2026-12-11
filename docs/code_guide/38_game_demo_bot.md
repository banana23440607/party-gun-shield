# 38 試合のデモBot(GameScene::UpdateDemoBot)を、流れの部品に分ける

(2026-12-02、ブランチ `refactor/split-game-demo-bot`)

タイトルの背景の模擬戦の Bot(`TitleScene::UpdateDemoBot`。[17](17_title_demo.md) で分けた)とは別の物です。
こちらは **試合の中で、人の代わりに自分のキャラを動かす Bot** です(審査会で1台に窓を並べて見せる時、前面でない窓のキャラを動かす)。

## 1. 何をする関数か

毎フレーム、自分のキャラを動かす前(`Player::update` の前)に呼ばれ、

1. Bot が動かすか、人が動かすかを決めて、操作する物(コントローラー)を差し替える
2. (確かめ用)`PGS_TEST_FALL=1` の Bot を8秒ごとに穴の真ん中へ移す
3. Bot 操作の窓は、ロビーで自動的に準備OKにする
4. Bot に「自分の様子」「周りの人」「自分に当たりうる敵の弾」「置いてあるアイテム」を渡す

までを行います。前は約143行が1つの関数でした。

## 2. 分けた形

```cpp
void GameScene::UpdateDemoBot()
{
    SwitchBotOrHuman();   // 1
    TestFallIntoHole();   // 2
    (ロビーで準備OK)       // 3(数行なのでそのまま)
    if (!m_isBotMode) return;

    const bool active = (練習・試合の中で、暗転・開始演出・撃破中・決着後でない);
    const SelfInfo self = MakeBotSelfInfo();          // 自分の様子
    std::unordered_map<int, int> teamOf;              // 他の人のID → 陣営
    others = CollectBotOthers(teamOf);                // 周りの人(teamOf も埋める)
    shots  = CollectBotShots(teamOf);                 // 敵の弾(teamOf で持ち主の陣営を見る)
    m_demoBot->SetFrame(active, self, others, shots);
    (アイテムの場所を渡す)
}
```

### teamOf を受け渡す理由

弾が「敵の弾」かは、撃った人の陣営で決めます。撃った人が今は画面に映っていない(倒れている・練習していない)こともあるので、
陣営の表は **映っていない人も含めた全員** で作ります。前は「周りの人」を集めるループの中で一緒に作っていたので、
その形のまま `CollectBotOthers` が表を埋めて返し、`CollectBotShots` が受け取って使います。

### 穴へ落ちる確かめ(TestFallIntoHole)

条件が全部そろった時だけ動く形(`if (A && B && C) { ... }`)を、
そろっていなければすぐ戻る形(`if (!A || !B || !C) return;`)にして、字下げを浅くしました。意味は同じです。

今の時刻(`GetTickCount64()`)は、前は関数の最初で1回取ったものを使っていましたが、この部品の中で取り直しています。
同じフレームの中なので差は1ミリ秒もなく、8秒ごとに動く確かめ用の仕組みには関係ありません。

## 3. 順番を変えていない所

- 自分の様子 → 周りの人 → 敵の弾、の順に集める(前と同じ)
- 「Botか人か」を決めてから、ロビーの準備OK・Botへ渡す、の順(準備OKは Bot の時かで決まるため)

## 4. 確かめたこと

- Debug ビルドが警告・エラーなし
- この部品を使う Bot 2人の試合を40秒動かし、止まらず応答し続けた
- 移した塊の中身は、前の行の順のまま(1行ずつ見比べた)

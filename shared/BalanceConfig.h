#pragma once
#include "WeaponFlags.h"  // weaponFlags のビットの名前(体の大きさの倍率を求めるのに使う)

// ゲームのバランスに関わる調整値を1か所に集めたもの。ゲームとサーバーの審判の両方が読む。
// F1(ImGui)で動かしながら調整できるよう、実行中に書き換えられるstatic変数にしている。
//
// 人数で変わる値はTeamScaling(同じ shared/ の TeamScaling.h)が受け持ち、盾の耐久値・制圧の速さなど
// 一部の値を試合開始時にここへ上書きする(対象の項目には「人数補正」と書いてある。基準値はTeamScaling側が持つ)。
// 試合中の動きに関わる値は、試合開始時にホストの値を全員へ配る(MatchRules)。
// HPで倒していた頃の値(弾のダメージ・最大HPなど)は、F1と試合のルールの値の並びを変えないよう残しているだけで、今は使っていない
struct BalanceConfig
{
    // --- 盾 ---
    static inline float shieldMaxDurability = 70.0f;     // 盾の最大耐久値(人数補正)
    static inline float shieldBrokenDuration = 3.0f;     // 盾の耐久値が0になってから、守れない時間(秒)
    // ガードは盾を持っている時に左クリックで出し、押している間続く(構えは要らない)。
    // パリィは、ガードを出してからparryWindow秒の間に弾を受けると出る
    static inline float parryWindow = 0.3f;              // ガードを出してからパリィ判定になる猶予時間(秒)。過ぎると通常のブロックに戻る
    // パリィを空振りした後、次のパリィが出ない時間(秒)。空振りしてもガードはできる。
    // 0(待ち無し)ではガードの連打でパリィし放題になり、テストプレイで盾の陣営が強すぎた(1対1の1試合でパリィ53回)ので、
    // 空振りしたら少し待つようにした。0.8秒でもまだ強かったので1.0秒にしている
    static inline float parryWhiffCooldown = 1.0f;
    static inline float parryChargeTime = 1.0f;        // パリィゲージが満タンになるまでの時間(秒)(人数補正)。パリィゲージは無くなったので、今は使っていない
    static inline float parryChargePerBlock = 0.5f;      // ブロックで弾を1発受けるごとに溜まるパリィゲージ(満タン=1.0)。パリィゲージは無くなったので、今は使っていない
    static inline float guardCooldown = 0.0f;            // ガードを出してから次のガードを出せるまでの時間(秒)。0なら無し(ガードの連打を止めるのは、パリィの空振りの待ち parryWhiffCooldown の方)
    static inline float guardArcCosThreshold = 0.5f;     // 盾が防げる範囲(正面からの角度のcos)。cos(60°)=0.5で、正面から左右60度ずつ=全部で120度(人数補正)
    static inline float shieldBlockDamage = 30.0f;       // ブロック1回で減る盾の耐久値(人数補正)
    static inline float parryCounterDamage = 30.0f;      // パリィで跳ね返した弾が撃った人に当たった時のダメージ(人数補正)。HPで倒していた頃の値で、今は使っていない
    // パリィが決まった時のご褒美。どれも最大値に対する割合で、0なら無し
    // パリィゲージをこの量まで戻す(1.0で満タン)。パリィゲージは無くなったので、今は使っていない
    static inline float parryRewardCharge = 0.0f;
    static inline float parryRewardHeal = 0.0f;          // ふっとび%を、100%に対するこの割合だけ減らす(0なので減らない。1.0では盾の陣営が強くなりすぎた)
    static inline float parryRewardShield = 0.5f;        // 盾の耐久値を最大耐久値のこの割合だけ回復する(1.0では盾の陣営が強すぎた)

    // --- 銃 ---
    static inline float bulletSpeed = 20.0f;    // 弾の飛翔速度(m/秒)
    static inline float bulletLifeTime = 3.0f;  // 弾の寿命(秒)。地形/敵に当たらなくてもこれで消える(マップの大きさごとにMapLayoutが上書きする)
    static inline float bulletHitDamage = 30.0f; // ガード無しで当たった時のHPのダメージ(人数補正)。HPで倒していた頃の値で、今は使っていない
    // パリィ返しの弾(自分へ戻ってくる弾)を、自分の弾で撃ち当てると両方消える(相殺)。
    // 弾同士がこの距離(m)まで近づいたら当たりにする。弾の見た目の半径(0.25)の2倍より少し大きくし、撃ち落としやすくしている
    static inline float parryCancelRadius = 0.7f;
    static inline float fireCooldown = 0.3f;     // 発射間隔(秒)。単発(1クリック1発)(人数補正)
    static inline int   magazineSize = 6;        // 弾倉の弾数(予備弾は無限)(人数補正)
    static inline float reloadTime = 1.5f;       // リロードにかかる時間(秒)。Rキーか弾切れで始まる(人数補正)

    // 溜め撃ち。短く押して離すと普通の弾、溜めきってから離すと大きな弾が出る。
    // ガードで受けると盾の耐久値を大きく削る(一撃で割ると、Bot対戦で盾の陣営が何もできずに負けたので弱めてある)。きれいに止められるのはパリィだけ
    static inline float chargeShieldDamageMultiplier = 1.7f;  // ガードで受けた時に減る耐久値の倍率(ブロック1回の何倍か。30×1.7=51で、耐久値70の盾が7割ほど削れる)
    static inline float chargeStartDelay = 0.25f;      // 押してからこの秒数で溜め始める(普通に撃つだけの短い押し方で溜まらないように)
    static inline float chargeTime = 0.8f;             // 溜め始めてから溜めきるまでの秒数
    static inline int   chargeAmmoCost = 2;            // 溜め撃ち1発で使う弾の数
    static inline float chargeDamageMultiplier = 1.5f; // ガード無しで当たった時のダメージの倍率(HPで倒していた頃の値で、今は使っていない)
    static inline float chargeSpeedMultiplier = 1.3f;  // 弾の速さの倍率
    static inline float chargeRadiusMultiplier = 1.8f; // 弾の大きさ(見た目と当たり)の倍率

    // 曲射(撃ち方の切り替え)。山なりに撃つと、弾が弧を描いて盾の上を越えて落ちてくる
    static inline float arcSpeed = 15.0f;   // 山なりの弾の、狙った向きへの初速(m/秒)
    static inline float arcLift = 6.0f;     // 山なりの弾に足す上向きの初速(m/秒)
    static inline float arcGravity = 14.0f; // 山なりの弾を引き下ろす重力(m/秒²)

    // --- 共通 ---
    static inline float weaponSwitchTime = 0.2f;  // 武器(銃⇔盾)の持ち替えにかかる時間(秒)。この間は撃てず、守れない
    static inline float maxHP = 100.0f;       // 最大HP(HPで倒していた頃の値で、今は使っていない)
    // 体の大きさ。どのモデルを選んでも、見た目の背丈・浮いている高さ・当たり判定を同じにする
    // (モデルごとにバラバラだと見た目の統一感が無く、大きいモデルほど弾が当たりやすくて不公平なため)
    static inline float playerHeight = 2.3f;  // 見た目の背丈と、当たり判定の高さ(m)。モデルはこの背丈になるよう自動で拡大・縮小する
    // 当たり判定は「体の箱」と「頭の箱」の2つ。Mini Charactersは頭が大きいちびキャラなので、全身を1つの箱で囲うと
    // 頭の前後・左右が箱からはみ出て壁にめり込み、首から下は箱の方が太くて、体の横の何も無い所でも弾が当たってしまう。
    // モデルを高さごとに輪切りにして測り(ModelCatalog::DescribeBodyProfile)、正面の見た目と重ねて決めた。どのモデルでも同じ形(性能は同じ)
    static inline float playerWidth = 1.3f;   // 頭の箱の幅(m)。体で一番太い所なので、人どうしの押し合い・外周の内側に収める時はこの大きさで見る
    static inline float playerDepth = 1.25f;  // 頭の箱の奥行(m)。頭は前後にも大きい
    static inline float playerBodyWidth = 0.95f;  // 体の箱の幅(m。胴と脚。腕の先は少し出る)
    static inline float playerBodyDepth = 0.75f;  // 体の箱の奥行(m)
    static inline float playerHeadBottom = 1.1f;  // 頭の箱の下の高さ(m。足元から。ここから下が体の箱)
    static inline float playerHover = 0.0f;   // 体の下端が地面から浮いている高さ(m)。ちびキャラは足を地面に着けるので0
    // 当たり判定の箱1つ分(足元からの中心の高さと、幅・高さ・奥行。体の向きに回して使う)
    struct BodyBox { float centerY, w, h, d; };
    // 体の箱(0)と頭の箱(1)を返す。scaleは体の大きさの倍率(アイテムの「ジャンボ」)。ゲームとサーバーの審判で同じ形を使う
    static void BodyBoxes(BodyBox out[2], float scale = 1.0f)
    {
        const float headBottom = playerHeadBottom < playerHeight ? playerHeadBottom : playerHeight * 0.5f;  // 頭の下(背丈より上にはしない)
        out[0] = { (playerHover + headBottom * 0.5f) * scale, playerBodyWidth * scale, headBottom * scale, playerBodyDepth * scale };
        out[1] = { (playerHover + (headBottom + playerHeight) * 0.5f) * scale, playerWidth * scale, (playerHeight - headBottom) * scale, playerDepth * scale };
    }

    static inline float moveSpeed = 4.0f;     // 移動速度(m/秒)。マップの大きさごとにMapLayoutが上書きする
    static inline float respawnDelay = 3.0f;  // 落ちた時以外で倒された時の、復活までの時間(秒。両方の陣営で同じ)。落ちた時は ringOutRespawnDelay を使う
    // 盾の陣営だけに足す復活までの時間(秒)。拠点に近い守る側がすぐ戻ってこられて攻めにくい時の微調整用の枠。
    // 既定は0(両方の陣営で同じ)。今はマップの北側を広げてスポーン地点を遠ざける方で調整している
    static inline float shieldRespawnExtra = 0.0f;
    static float RespawnDelayFor(bool isShield) { return respawnDelay + (isShield ? shieldRespawnExtra : 0.0f); }
    // 落ちた時以外で復活する時に、倒された場所から自陣のスポーン地点の方へ戻す距離(小マップでのm。マップの倍率に合わせて伸ばす)。
    // 試合のルールとしてホストから配る(MatchRules)ので、ここに置く
    static inline float respawnPullback = 12.0f;
    static inline float aimMoveSpeedMultiplier = 0.5f;  // ガード中の移動速度の倍率。ずっしり構えているように見せる(ガード中はダッシュもできない。名前のaimは銃の構えがあった頃の名残で、今はガードの時だけに使う)

    // --- 突進(盾を持っている時の技) ---
    // 盾を持っている時にダッシュを押した瞬間、向いている方へ一気に進み、当たった敵を吹っ飛ばす(tackleKnockAdd・tackleKnockBase)。
    // 押し続ければそのまま普通のダッシュに続く。使えない間(tackleCooldown)のダッシュは普通のダッシュ
    static inline float tackleDistance = 4.0f;          // 突進で進む距離(m)
    static inline float tackleDuration = 0.35f;         // 突進にかかる時間(秒)
    static inline float tackleCooldown = 3.0f;          // 突進してから、次の突進を出せるまでの時間(秒)
    static inline float tackleDashCost = 1.0f;          // 突進で使うダッシュの残量(秒。dashMaxDurationの3分の1)
    static inline float tackleKnockback = 4.0f;         // 当たった敵を押し飛ばす距離(m)。吹っ飛ばしの形にする前の値で、今は使っていない
    static inline float tackleKnockbackTime = 0.25f;    // 押し飛ばしにかかる時間(秒)。同じく、今は使っていない
    static inline float tackleStunTime = 0.5f;          // 当たった敵がよろける時間(秒)。この間は撃てず、守れず、動けない(今は使っていない)
    static inline float tackleDamage = 10.0f;           // 当たった敵のHPを減らす量(HPで倒していた頃の値で、今は使っていない)

    // --- 吹っ飛ばし。当たるたびに「ふっとび%」がたまり、%が高いほど遠くへ吹っ飛ぶ(HPを削って倒す形はやめた)。
    // 落とし穴・場外へ落ちたら、少しして戻ってくる。吹っ飛ぶ距離(m) = 基本の距離 × (1 + %/knockPctScale) × knockScale ---
    static inline float knockScale = 1.0f;              // 吹っ飛び具合の全体の倍率(試遊ページの「吹っ飛び具合」と同じ)
    static inline float knockPctScale = 60.0f;          // この%で、吹っ飛ぶ距離が0%の時の2倍になる
    static inline float knockMaxPct = 500.0f;           // %の上限(本編・タイトルの裏の試合の両方で使う)
    static inline float bulletKnockAdd = 8.0f;          // 普通の弾で増える%
    static inline float bulletKnockBase = 2.0f;         // 普通の弾の基本の距離(m。ふっとび%が0の時に吹っ飛ぶ距離)
    static inline float chargedKnockAdd = 18.0f;        // 溜め撃ちで増える%
    static inline float chargedKnockBase = 4.0f;        // 溜め撃ちの基本の距離(m)
    static inline float tackleKnockAdd = 12.0f;         // 突進で増える%
    static inline float tackleKnockBase = 3.2f;         // 突進の基本の距離(m)
    static inline float counterKnockAdd = 14.0f;        // パリィ返しの弾(跳ね返された自分の弾)で増える%
    static inline float counterKnockBase = 3.6f;        // パリィ返しの弾の基本の距離(m)
    static inline float guardKnockScale = 0.25f;         // ガードで受けた時の吹っ飛び(%は増えない)
    // 守る側の手段。曲射の爆発はガードの上からでもそのまま吹っ飛ぶので、これが無いと守る側が拠点を守り切れなかった
    static inline float blastGuardAddScale = 0.4f;       // 爆発の方を向いてガードしていると、増える%がこの倍率になる
    static inline float blastGuardKnockScale = 0.5f;     // 同じく、吹っ飛ぶ距離の倍率
    static inline float defenderHoldAddScale = 0.8f;     // 拠点の中にいる盾の陣営は踏ん張れる: 増える%の倍率(下の距離の倍率と一緒に、もっと小さい値ではテストプレイで盾の陣営が強すぎた)
    static inline float defenderHoldKnockScale = 0.7f;   // 同じく、吹っ飛ぶ距離の倍率
    // 拠点で立て直す。これが無いと、盾の陣営は拠点で撃たれ続けて%が上限まで溜まり、終盤は一発ごとにマップの端まで飛ばされて
    // 拠点に戻れなくなる(Bot対戦で守る側が1勝5敗だった)。拠点の中でしばらく撃たれずにいると、%が少しずつ下がる
    static inline float defenderRecoverDelay = 2.0f;     // 最後に%を増やされてから、下がり始めるまでの秒
    static inline float defenderRecoverRate = 4.0f;      // 下がる速さ(%/秒)。8では立て直しが速すぎて盾の陣営が強かったので、4にしている
    static inline float bowlingSpeed = 6.5f;            // 巻き込み: この速さ(m/秒)より速く吹っ飛んでいる人がぶつかると、相手も巻き込む
    static inline float knockDrag = 2.6f;               // 吹っ飛んでいる間の速さの落ち方(1秒あたり。宙でも地面でも同じ。大きいほど勢いよく飛び出してすぐ止まる)
    static inline float knockControlSpeed = 3.0f;       // 吹っ飛ぶ速さがこれより遅くなったら、また自分で動ける(m/秒)
    static inline float knockGravity = 22.0f;           // 吹っ飛んで浮いた時の重力(m/秒²)
    // 外周の柵。吹っ飛んで柵へ向かう速さがこれ以上なら、柵を越えて場外へ落ちる(遅ければ跳ね返る)。
    // 普通の弾なら%がおよそ70%を超えたあたり、溜め撃ちなら0%でも柵のすぐそばで当たると越える
    static inline float fenceHopSpeed = 9.0f;
    static inline float ringOutRespawnDelay = 2.0f;     // 落とし穴・場外に落ちてから戻ってくるまでの時間(秒)。アイリスアウトで画面が閉じた後、少し間を置いてから戻れる長さにしている
    static inline float knockCreditTime = 5.0f;         // 最後に%を増やされてからこの秒数以内に落ちたら、増やした人の撃破にする
    // 爆発。ガードの上からでも吹っ飛ぶ。真ん中ほど強く、ふちでは半分。味方は押されるだけ(%は増えない)
    static inline float arcBlastRadius = 2.4f;        // 曲射の弾が着地した時の、ぽよん爆発の半径(m)
    static inline float arcBlastAdd = 10.0f;          // 曲射の爆発で増える%(真ん中)。12ではBot対戦で攻める側が強すぎた
    static inline float arcBlastBase = 2.6f;          // 曲射の爆発の基本の距離(m、真ん中)。3.0では同じく攻める側が強すぎた
    static inline float bombBlastRadius = 3.2f;       // 爆弾積み木の爆発の半径(m)
    static inline float bombBlastAdd = 15.0f;         // 爆弾積み木の爆発で増える%(真ん中)
    static inline float bombBlastBase = 3.6f;         // 爆弾積み木の爆発の基本の距離(m、真ん中)
    static inline float bombFuseTime = 1.0f;          // 導火線: 爆弾積み木に火が付いてから爆発するまで(秒)
    static inline float bombRespawnTime = 7.0f;       // 爆弾積み木が爆発してから元に戻るまで(秒)
    // 爆弾積み木を転がす。撃つと火が付いて弾の向きへ転がり、体で押すと火を付けずに転がせる
    static inline float bombShotRollSpeed = 9.0f;     // 撃った時に転がり出す速さ(m/秒)
    static inline float bombPushRollSpeed = 5.5f;     // 体で押した時に転がり出す速さ(m/秒)
    static inline float bombRollFriction = 6.0f;      // 転がる速さが1秒に落ちる量(m/秒)。9m/秒で撃つと約6.7m転がって止まる
    static inline float bombWallBounce = 0.55f;       // 壁で跳ね返った後に残る速さの割合
    static inline float bombContactSpeed = 2.0f;      // 火が付いて転がっている爆弾が、この速さ以上で相手にぶつかったらその場で爆発する(m/秒)
    static inline float bombBaseShake = 8.0f;         // 盾の陣営が火を付けた爆弾が拠点の中で爆発すると、制圧ゲージがこれだけ戻る
    static inline float springLaunchSpeed = 11.0f;    // ばね床で跳ねる上向きの速さ(m/秒)
    static inline float springBlastRadius = 2.6f;     // ばね床で跳ねて着地した時の爆発の半径(m)
    static inline float springBlastAdd = 10.0f;       // ばね床の着地の爆発で増える%(真ん中)
    static inline float springBlastBase = 2.6f;       // ばね床の着地の爆発の基本の距離(m、真ん中)
    // アイテム。ホスト(審判ありの時は審判)が決まった場所に出し、拾うとしばらく効く
    static inline float itemDuration = 10.0f;         // アイテムが効いている時間(秒)
    static inline float itemSpawnInterval = 10.0f;    // 次のアイテムを出すまでの間隔(秒)
    static inline float itemMaxActive = 2.0f;         // 同時に置いておくアイテムの数の上限
    static inline float itemLifeTime = 20.0f;         // 誰も拾わなかったアイテムが消えるまで(秒)
    static inline float dumbbellKnockMul = 1.8f;      // ダンベル: 自分が吹っ飛ばす距離の倍率
    // じしゃく(出さなくなった。試合のルールの値の並びを変えないよう、入れ物だけ残す)
    static inline float magnetRange = 6.0f;
    static inline float magnetPull = 4.0f;
    static inline float jumboScale = 1.6f;            // ジャンボ: 体の大きさの倍率(当たり判定も大きくなる)
    // weaponFlagsから体の大きさの倍率を求める(ジャンボの間はjumboScale、それ以外は1)。
    // ゲームとサーバーの審判で同じ式を使う
    static float BodyScaleFromFlags(int weaponFlags) { return (weaponFlags & WeaponFlag::Jumbo) ? jumboScale : 1.0f; }
    static inline float jumboKnockTaken = 0.55f;      // ジャンボ: 吹っ飛ばされる距離の倍率(重くて飛びにくい)
    static inline float jumboTackleAdd = 18.0f;       // ジャンボ: 突進で増える%
    static inline float jumboTackleBase = 4.5f;       // ジャンボ: 突進の基本の距離(m)
    // スニーカー・スター・ばんそうこう
    static inline float sneakerSpeedMul = 1.4f;       // スニーカー: 歩く・走る速さの倍率(ダッシュの残量も減らない)
    static inline float starDuration = 6.0f;          // スター: 効いている時間(秒。強いので短め)
    static inline float starKnockAdd = 14.0f;         // スター: 触れた敵の増える%
    static inline float starKnockBase = 4.0f;         // スター: 触れた敵の基本の距離(m)
    static inline float bandageHealRatio = 0.5f;      // ばんそうこう: 拾った瞬間に、ふっとび%をこの割合だけ減らす(0.5で半分に)
    // 出すアイテムを選ぶ(サーバーの審判とホストで同じ割合にする)。rは乱数。番号は 0=ダンベル 2=ジャンボ 3=スニーカー 4=スター 5=ばんそうこう
    // (1=じしゃくは分かりにくいので出さない)。ダンベル25%・スニーカー25%・ジャンボ20%・ばんそうこう20%・スター10%(強いので少なめ)
    static int PickItemKind(unsigned int r)
    {
        const unsigned int p = r % 100u;
        if (p < 25u) return 0;
        if (p < 50u) return 3;
        if (p < 70u) return 2;
        if (p < 90u) return 5;
        return 4;
    }

    // --- ダッシュ ---
    static inline float dashSpeedMultiplier = 1.8f;  // ダッシュ中、通常移動速度に掛ける倍率
    // 1.5秒ではすぐ使い切ってしまったので3秒にした。回復の速さも上げ、空から満タンまでの時間(約2秒)は変えていない
    static inline float dashMaxDuration = 3.0f;      // 連続でダッシュし続けられる最大時間(秒)。使い切るとクールダウンに入る
    static inline float dashCooldown = 2.0f;         // 使い切ってから再度ダッシュできるようになるまでの時間(秒)
    static inline float dashRecoverRate = 1.5f;      // ダッシュしていない間、1秒あたりどれだけ回復するか(dashMaxDuration基準の秒数)
    static inline float dashDrainRate = 0.5f;        // ダッシュ1秒あたりに使う残量(秒)。1なら残量の秒数だけ走れる。0.5で倍の6秒走れる(減りが早いという声で半分にした)

    // --- 拠点制圧(勝敗条件) ---
    static inline float baseCaptureRatePerAttacker = 1.6f;  // 拠点の中にいる銃の陣営1人あたりの、制圧ゲージが進む速さ(%/秒)(人数補正)
    static inline int   baseCaptureMaxAttackers = 2;        // 何人分まで速度が上がるか(頭打ち。全員で押し込む瞬間を作るための上限)
    static inline float matchTimeLimit = 300.0f;             // 試合の制限時間(秒)。時間切れなら盾の陣営の勝ち
    // 押し合い(拠点に両方の陣営がいる)の時も、拠点の中の銃の陣営の人数が盾の陣営と同じ以上なら、ゆっくり進む
    // (盾の陣営が1人拠点に立っているだけでゲージが止まると、盾の陣営が強すぎたため)。
    // 進む速さ = この値 × (銃の陣営の人数 − 盾の陣営の人数 + 1)。1対1で0.8%/秒(約2分5秒で制圧)、2対1で1.6%/秒
    static inline float contestedCaptureRatePerExtra = 0.8f;  // 押し合いの時の、上の式の「この値」(%/秒)
    static inline float contestedCaptureRateMax = 1.6f;       // その上限(%/秒)
    // 拠点に銃の陣営が誰もいない間、制圧ゲージが戻る速さ(%/秒)。0なので戻らない(一度取った分はずっと残る)。
    // 戻すとテストプレイで盾の陣営が強すぎ、取った分が消えると攻める側が報われなかったため。仕組みは残してあり、F1で値を入れれば戻る
    static inline float baseCaptureDecayRate = 0.0f;
    // 押し戻し: 拠点の中で盾の陣営の方が多い時に、制圧ゲージを押し戻す速さ(%/秒)。
    // 0なので押し戻さない(上と同じ理由。盾の陣営が拠点にいる間は「止まる」だけ)。仕組みは残してあり、F1で値を入れれば効く
    static inline float defenderPushbackRate = 0.0f;

    // --- ネットワーク補間 ---
    // ほかの人を「今」ではなく少し過去の位置で描くことで、通信の揺れ・取りこぼしがあっても、
    // 実際に届いた2つの位置の間を滑らかにつなげる(補間の遅れ)
    static inline float interpolationDelayMs = 50.0f;    // どれだけ過去を描くか(ms)。大きいほど滑らかだが見た目の遅れも増える(片道の遅れ100msまでで、補間が切れるのが1%未満になる中で一番小さい値)
    static inline float interpolationHistoryMs = 500.0f; // 届いた位置を覚えておく長さ(ms)。これより古い物は捨てる

    // --- モデルの大きさを測る時のトリム率 ---
    // 全頂点の単純なmin/maxだと、翼・尻尾・角のように中心から細く飛び出た部位の先端まで含んでしまい、
    // 見た目の胴体よりずっと大きく測ってしまう。外れ値に強いパーセンタイル方式(両端を割合で捨ててから範囲を取る)で緩和する。
    // 横幅・奥行(X/Z)は翼などの張り出しの影響が大きいので広めに、高さ(Y)は頭・足の切れ込みが
    // 目立つので狭めに捨てるのが基本。測った背丈は、全員の背丈をそろえる倍率(ModelCatalog::ScaleForModel)に使う。
    // ModelCatalogの結果はモデルIDごとに覚えておくので、この値を変えたら「Recompute Model Bounds」ボタンで作り直す
    static inline float modelBoundsTrimXZ = 0.12f;  // 幅・奥行のトリム率(左右それぞれ何%を外れ値として捨てるか)
    static inline float modelBoundsTrimY = 0.02f;   // 高さのトリム率(同上)
};

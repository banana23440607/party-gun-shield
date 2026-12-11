// GameSceneの部品(F1): 遊びの数値のタブ。バランス(盾・銃・吹っ飛ばし・爆発・アイテム・ダッシュ・拠点・補間・当たり判定)と人数補正
// F1 の「Debug Tools」の中身は、このフォルダ(scene/GameScene/Debug)の6つのファイルに、タブの種類ごとに分けてある。
// どの関数もタブが開いている間、毎フレーム呼ばれ、中身だけを描く(ImGui::Begin/Endは呼ばない)。登録は GameScene::init() の DebugUI::RegisterDebugFunction
#include "../GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../../../shared/TeamScaling.h"  // 人数での補正

using namespace GameSceneHelpers;

// 人数補正の対象の項目のスライダー: 1対1の時の基準値を動かし、今の人数で計算し直す(バランスのタブで使う)
namespace
{
    void ScaledSlider(const char* label, TeamScaling::Param param, float minV, float maxV)
    {
        TeamScaling::Entry& e = TeamScaling::Get(param);
        if (ImGui::SliderFloat(label, &e.base, minV, maxV, e.integer ? "%.0f" : "%.2f"))
        {
            TeamScaling::Reapply();
        }
    }
}

// バランスのタブ: 遊びの数値(BalanceConfig・人数補正の基準値)をその場で動かす。
// 「-- 盾の陣営 --」などの見出しごとに関数を分け、上から順に F1 のタブに並ぶ
void GameScene::DebugTabBalance()
{
    BeginRuleLock();  // 試合中は変えられないようにする(ここから EndRuleLock まで)
    ImGui::TextDisabled("試合開始時に、ホストの値が全員へ配られる(ホスト以外の変更は、その人のロビー・練習でだけ効く)");
    ImGui::TextDisabled("[人数補正] の項目は1対1の時の基準値。今は銃%d対盾%dの値が使われている",
        TeamScaling::AppliedGunCount(), TeamScaling::AppliedShieldCount());
    // 審判なしの時に、試合の判定(制圧ゲージ・残り時間・勝敗)を誰が決めているか。制圧・時間の数値はホストのウィンドウで変えた値が効く
    ImGui::TextDisabled("試合の判定: %s", IsLocalHost() ? "このウィンドウ(ホスト)が計算して配っている"
        : (m_usingHostJudgment ? "ホストから受け取った値を使っている" : "ホストの試合開始を待っている"));
    // 審判ありの時は、制圧ゲージ(と残り時間・決着)をサーバーが決める。その値が届いているかを出す
    if (RefereeOn()) ImGui::TextDisabled("制圧ゲージ: %s", m_serverCaptureSeen ? "サーバーが全員の位置から計算した値" : "サーバーの値を待っている");

    DebugBalanceShield();        // 盾・ガード・パリィ
    DebugBalanceGun();           // 銃・弾
    DebugBalanceKnock();         // 共通: 吹っ飛ばしの式
    DebugBalanceBlast();         // 爆発(曲射・爆弾積み木・ばね床)
    DebugBalanceItems();         // アイテム
    DebugBalanceDash();          // ダッシュ
    DebugBalanceBase();          // 拠点制圧(勝敗条件)
    DebugBalanceNetwork();       // 補間の遅れ
    DebugBalanceModelHitbox();   // モデル別当たり判定
    EndRuleLock();
}

// バランスのタブ: 盾・ガード・パリィ(見出しの文字は「盾の陣営」)
void GameScene::DebugBalanceShield()
{
    ImGui::Text("-- 盾の陣営 --");
    ScaledSlider("[人数補正] Shield Max Durability", TeamScaling::Param::ShieldMaxDurability, 10.0f, 300.0f);
    ImGui::SliderFloat("Shield Broken Duration", &BalanceConfig::shieldBrokenDuration, 0.5f, 10.0f);
    ImGui::SliderFloat("Parry Window", &BalanceConfig::parryWindow, 0.05f, 1.0f);
    ImGui::SliderFloat("パリィを空振りした後に出せない秒", &BalanceConfig::parryWhiffCooldown, 0.0f, 2.0f, "%.2f 秒");
    ImGui::TextDisabled("  (ブロック中にSpaceでパリィを出してからの受付時間。過ぎるとブロックに戻る)");
    ImGui::SliderFloat("Guard Cooldown", &BalanceConfig::guardCooldown, 0.0f, 3.0f);
    ImGui::TextDisabled("  (ガードを出してから次のガードを出せるまでの時間。0なら無し)");
    ScaledSlider("[人数補正] Guard Half Angle (deg)", TeamScaling::Param::GuardHalfAngleDeg, 10.0f, 90.0f);
    ImGui::TextDisabled("  (ガードが防げる範囲。正面から左右それぞれ何度か。今: %.0f度ずつ)",
        DirectX::XMConvertToDegrees(acosf(BalanceConfig::guardArcCosThreshold)));
    ScaledSlider("[人数補正] Shield Block Damage", TeamScaling::Param::ShieldBlockDamage, 1.0f, 100.0f);
    ImGui::SliderFloat("パリィのご褒美: ふっとび%%を減らす", &BalanceConfig::parryRewardHeal, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("パリィのご褒美: 盾の回復", &BalanceConfig::parryRewardShield, 0.0f, 1.0f, "%.2f");
    ImGui::TextDisabled("  (パリィが決まった時のご褒美。ふっとび%%は100%%に対する割合、盾は最大の耐久値に対する割合。0なら無し)");

    ImGui::Spacing();
}

// バランスのタブ: 銃・弾(見出しの文字は「銃の陣営」)
void GameScene::DebugBalanceGun()
{
    ImGui::Text("-- 銃の陣営 --");
    ImGui::SliderFloat("Bullet Speed", &BalanceConfig::bulletSpeed, 1.0f, 60.0f);
    ImGui::TextDisabled("  (弾の寿命(射程)と移動速度は、マップの大きさごとに「マップ」タブで設定)");
    ScaledSlider("[人数補正] Fire Cooldown", TeamScaling::Param::FireCooldown, 0.05f, 2.0f);
    ScaledSlider("[人数補正] Magazine Size", TeamScaling::Param::MagazineSize, 1.0f, 30.0f);
    ScaledSlider("[人数補正] Reload Time", TeamScaling::Param::ReloadTime, 0.1f, 5.0f);
    ImGui::SliderFloat("Parry Cancel Radius (m)", &BalanceConfig::parryCancelRadius, 0.2f, 2.0f, "%.2f");
    ImGui::TextDisabled("  (パリィで跳ね返されて戻ってくる弾を、自分の弾で撃ち当てると両方消える。弾同士がこの距離まで近づけば当たり)");

    ImGui::Spacing();
}

// バランスのタブ: 共通・吹っ飛ばしの式。弾・溜め撃ち・突進・パリィ返しごとの「増える%」と「基本の距離」、
// 守る側の手段の倍率、巻き込み・減速・重力・落ちてから戻るまでの時間など
void GameScene::DebugBalanceKnock()
{
    ImGui::Text("-- 共通 --");
    ImGui::Text("-- 吹っ飛ばしの式 --");
    ImGui::SliderFloat("吹っ飛ぶ強さ(全体)", &BalanceConfig::knockScale, 0.2f, 3.0f, "x%.2f");
    ImGui::SliderFloat("何%%で2倍飛ぶか", &BalanceConfig::knockPctScale, 20.0f, 200.0f, "%.0f%%");
    ImGui::SliderFloat("弾: 増える%%", &BalanceConfig::bulletKnockAdd, 0.0f, 40.0f, "%.0f");
    ImGui::SliderFloat("弾: 0%%の時の距離", &BalanceConfig::bulletKnockBase, 0.0f, 10.0f, "%.1f m");
    ImGui::SliderFloat("溜め撃ち: 増える%%", &BalanceConfig::chargedKnockAdd, 0.0f, 60.0f, "%.0f");
    ImGui::SliderFloat("溜め撃ち: 0%%の時の距離", &BalanceConfig::chargedKnockBase, 0.0f, 12.0f, "%.1f m");
    ImGui::SliderFloat("突進: 増える%%", &BalanceConfig::tackleKnockAdd, 0.0f, 60.0f, "%.0f");
    ImGui::SliderFloat("突進: 0%%の時の距離", &BalanceConfig::tackleKnockBase, 0.0f, 12.0f, "%.1f m");
    ImGui::SliderFloat("跳ね返し: 増える%%", &BalanceConfig::counterKnockAdd, 0.0f, 60.0f, "%.0f");
    ImGui::SliderFloat("跳ね返し: 0%%の時の距離", &BalanceConfig::counterKnockBase, 0.0f, 12.0f, "%.1f m");
    ImGui::SliderFloat("ガードの上から押される割合", &BalanceConfig::guardKnockScale, 0.0f, 1.0f, "%.2f");
    // 守る側の手段(爆発をガードした時・拠点の中で守っている時に、吹っ飛ばしを弱める倍率と、拠点で%が下がる仕組み)
    ImGui::SliderFloat("爆発をガード: 増える%%の倍率", &BalanceConfig::blastGuardAddScale, 0.0f, 1.0f, "x%.2f");
    ImGui::SliderFloat("爆発をガード: 距離の倍率", &BalanceConfig::blastGuardKnockScale, 0.0f, 1.0f, "x%.2f");
    ImGui::SliderFloat("拠点の守る側: 増える%%の倍率", &BalanceConfig::defenderHoldAddScale, 0.0f, 1.0f, "x%.2f");
    ImGui::SliderFloat("拠点の守る側: 距離の倍率", &BalanceConfig::defenderHoldKnockScale, 0.0f, 1.0f, "x%.2f");
    ImGui::SliderFloat("拠点で立て直す: 待つ秒", &BalanceConfig::defenderRecoverDelay, 0.0f, 10.0f, "%.1f 秒");
    ImGui::SliderFloat("拠点で立て直す: 下がる%%/秒", &BalanceConfig::defenderRecoverRate, 0.0f, 30.0f, "%.1f");
    ImGui::SliderFloat("ボウリングになる速さ", &BalanceConfig::bowlingSpeed, 2.0f, 20.0f, "%.1f m/s");
    ImGui::SliderFloat("吹っ飛びの減速", &BalanceConfig::knockDrag, 0.5f, 8.0f, "%.2f");
    ImGui::TextDisabled("  (大きいほど、勢いよく飛び出してすぐ止まる。距離は変わらない)");
    ImGui::SliderFloat("操作できない速さ", &BalanceConfig::knockControlSpeed, 0.5f, 10.0f, "%.1f m/s");
    ImGui::SliderFloat("重力", &BalanceConfig::knockGravity, 5.0f, 40.0f, "%.1f");
    ImGui::SliderFloat("穴から戻るまで", &BalanceConfig::ringOutRespawnDelay, 0.3f, 6.0f, "%.1f 秒");
    ImGui::SliderFloat("落とした手柄になる時間", &BalanceConfig::knockCreditTime, 1.0f, 15.0f, "%.1f 秒");
    ImGui::TextDisabled("  (吹っ飛ぶ距離 = 0%%の時の距離 x (1 + %% / 何%%で2倍飛ぶか) x 強さ)");
}

// バランスのタブ: 爆発(曲射・爆弾積み木・ばね床)の半径・増える%・基本の距離と、爆弾積み木の導火線・転がり方
void GameScene::DebugBalanceBlast()
{
    ImGui::Text("-- 爆発(曲射・爆弾積み木・ばね床) --");
    ImGui::SliderFloat("曲射: 爆発の半径", &BalanceConfig::arcBlastRadius, 0.5f, 6.0f, "%.1f m");
    ImGui::SliderFloat("曲射: 増える%%", &BalanceConfig::arcBlastAdd, 0.0f, 40.0f, "%.0f");
    ImGui::SliderFloat("曲射: 0%%の時の距離", &BalanceConfig::arcBlastBase, 0.0f, 10.0f, "%.1f m");
    ImGui::SliderFloat("爆弾: 爆発の半径", &BalanceConfig::bombBlastRadius, 0.5f, 8.0f, "%.1f m");
    ImGui::SliderFloat("爆弾: 増える%%", &BalanceConfig::bombBlastAdd, 0.0f, 50.0f, "%.0f");
    ImGui::SliderFloat("爆弾: 0%%の時の距離", &BalanceConfig::bombBlastBase, 0.0f, 12.0f, "%.1f m");
    ImGui::SliderFloat("爆弾: 導火線", &BalanceConfig::bombFuseTime, 0.1f, 4.0f, "%.1f 秒");
    ImGui::SliderFloat("爆弾: 元に戻るまで", &BalanceConfig::bombRespawnTime, 1.0f, 30.0f, "%.0f 秒");
    // 爆弾積み木の転がり方。審判は自分の値を使うので、ここで変えて効くのは練習・審判なしの時だけ
    ImGui::SliderFloat("爆弾: 撃った時の転がる速さ", &BalanceConfig::bombShotRollSpeed, 0.0f, 20.0f, "%.1f m/秒");
    ImGui::SliderFloat("爆弾: 押した時の転がる速さ", &BalanceConfig::bombPushRollSpeed, 0.0f, 12.0f, "%.1f m/秒");
    ImGui::SliderFloat("爆弾: 転がりの止まりやすさ", &BalanceConfig::bombRollFriction, 0.5f, 20.0f, "%.1f m/秒毎秒");
    ImGui::SliderFloat("爆弾: 拠点で戻るゲージ", &BalanceConfig::bombBaseShake, 0.0f, 30.0f, "%.0f %%");
    ImGui::SliderFloat("ばね床: 跳ねる速さ", &BalanceConfig::springLaunchSpeed, 3.0f, 25.0f, "%.1f m/s");
    ImGui::SliderFloat("ばね床: 着地の爆発の半径", &BalanceConfig::springBlastRadius, 0.5f, 6.0f, "%.1f m");
    ImGui::SliderFloat("ばね床: 増える%%", &BalanceConfig::springBlastAdd, 0.0f, 40.0f, "%.0f");
    ImGui::SliderFloat("ばね床: 0%%の時の距離", &BalanceConfig::springBlastBase, 0.0f, 10.0f, "%.1f m");
    ImGui::TextDisabled("  (爆発はガードの上からでも吹っ飛ばす。真ん中ほど強く、ふちでは半分。味方は押されるだけ)");
}

// バランスのタブ: アイテムの時間・出方・効き目。見出しの終わりに、復活までの時間とガード中の移動の速さもここに並ぶ
void GameScene::DebugBalanceItems()
{
    ImGui::Text("-- アイテム(ダンベル・ジャンボ・スニーカー・スター・ばんそうこう。じしゃくは出さない) --");
    ImGui::SliderFloat("効いている時間", &BalanceConfig::itemDuration, 1.0f, 30.0f, "%.0f 秒");
    ImGui::SliderFloat("出る間隔", &BalanceConfig::itemSpawnInterval, 2.0f, 60.0f, "%.0f 秒");
    ImGui::SliderFloat("同時に置く数", &BalanceConfig::itemMaxActive, 0.0f, 5.0f, "%.0f 個");
    ImGui::SliderFloat("拾われずに消えるまで", &BalanceConfig::itemLifeTime, 5.0f, 60.0f, "%.0f 秒");
    ImGui::SliderFloat("ダンベル: 吹っ飛ばす距離", &BalanceConfig::dumbbellKnockMul, 1.0f, 4.0f, "x%.2f");
    ImGui::SliderFloat("ジャンボ: 大きさ", &BalanceConfig::jumboScale, 1.0f, 3.0f, "x%.2f");
    ImGui::SliderFloat("ジャンボ: 吹っ飛ばされる距離", &BalanceConfig::jumboKnockTaken, 0.1f, 1.0f, "x%.2f");
    ImGui::SliderFloat("ジャンボ: 突進で増える%%", &BalanceConfig::jumboTackleAdd, 0.0f, 60.0f, "%.0f");
    ImGui::SliderFloat("ジャンボ: 突進の0%%の時の距離", &BalanceConfig::jumboTackleBase, 0.0f, 12.0f, "%.1f m");
    ImGui::SliderFloat("スニーカー: 速さ", &BalanceConfig::sneakerSpeedMul, 1.0f, 2.5f, "x%.2f");
    ImGui::SliderFloat("スター: 効いている時間", &BalanceConfig::starDuration, 1.0f, 15.0f, "%.1f 秒");
    ImGui::SliderFloat("スター: 触れた敵の増える%%", &BalanceConfig::starKnockAdd, 0.0f, 60.0f, "%.0f");
    ImGui::SliderFloat("スター: 触れた敵の0%%の時の距離", &BalanceConfig::starKnockBase, 0.0f, 12.0f, "%.1f m");
    ImGui::SliderFloat("ばんそうこう: 減らす割合", &BalanceConfig::bandageHealRatio, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("Respawn Delay", &BalanceConfig::respawnDelay, 0.5f, 10.0f);
    ImGui::SliderFloat("Shield Respawn Extra", &BalanceConfig::shieldRespawnExtra, 0.0f, 10.0f, "+%.1f sec");
    ImGui::TextDisabled("  (盾の陣営だけに足す復活時間。0なら両陣営とも同じ。守り側がすぐ戻ってきて攻めにくい時の微調整用)");
    ImGui::SliderFloat("Guard Move Speed", &BalanceConfig::aimMoveSpeedMultiplier, 0.1f, 1.0f, "x%.2f");
    ImGui::TextDisabled("  (ガード中の移動速度の倍率。ガード中はダッシュ不可)");

    ImGui::Spacing();
}

// バランスのタブ: ダッシュの速さの倍率・続けられる秒・使い切った後の待ち・残量の戻る速さと減る速さ
void GameScene::DebugBalanceDash()
{
    ImGui::Text("-- ダッシュ --");
    ImGui::SliderFloat("Dash Speed Multiplier", &BalanceConfig::dashSpeedMultiplier, 1.0f, 4.0f);
    ImGui::SliderFloat("Dash Max Duration (sec)", &BalanceConfig::dashMaxDuration, 0.2f, 5.0f);
    ImGui::SliderFloat("Dash Cooldown (sec)", &BalanceConfig::dashCooldown, 0.5f, 10.0f);
    ImGui::SliderFloat("Dash Recover Rate (sec/sec)", &BalanceConfig::dashRecoverRate, 0.1f, 5.0f);
    ImGui::SliderFloat("Dash Drain Rate (sec/sec)", &BalanceConfig::dashDrainRate, 0.1f, 2.0f);  // 走っている間に残量を使う速さ

    ImGui::Spacing();
}

// バランスのタブ: 拠点の制圧(勝ち負けの決まり)。1人あたりの制圧の速さ(%/秒)・数える人数の上限・制限時間・
// 押し合いの時の進み方・ゲージの戻り方
void GameScene::DebugBalanceBase()
{
    ImGui::Text("-- 拠点制圧(勝敗条件) --");
    ScaledSlider("[人数補正] Capture Rate / Attacker (%/sec)", TeamScaling::Param::CaptureRatePerAttacker, 0.5f, 10.0f);
    ImGui::SliderInt("Capture Max Attackers", &BalanceConfig::baseCaptureMaxAttackers, 1, 8);
    ImGui::SliderFloat("Match Time Limit (sec)", &BalanceConfig::matchTimeLimit, 30.0f, 900.0f);
    ImGui::TextDisabled("  (Match Time Limitの変更は次の試合から反映されます)");
    ImGui::SliderFloat("Contested Rate / Extra (%/sec)", &BalanceConfig::contestedCaptureRatePerExtra, 0.0f, 1.0f, "%.3f");
    ImGui::SliderFloat("Contested Rate Max (%/sec)", &BalanceConfig::contestedCaptureRateMax, 0.0f, 2.0f, "%.3f");
    ImGui::TextDisabled("  (盾の陣営がいても銃の陣営の人数が上回れば進む量と、その上限。上限×制限時間 = %.0f%%)",
        BalanceConfig::contestedCaptureRateMax * BalanceConfig::matchTimeLimit);
    ImGui::SliderFloat("Capture Decay (%/sec)", &BalanceConfig::baseCaptureDecayRate, 0.0f, 5.0f, "%.2f");
    ImGui::SliderFloat("押し戻し(盾の陣営が人数で負けずにいる時、%%/sec)", &BalanceConfig::defenderPushbackRate, 0.0f, 5.0f, "%.2f");
    ImGui::TextDisabled("  (拠点に銃の陣営が誰もいない間、制圧ゲージが戻る速さ。0なら戻らない)");

    ImGui::Spacing();
}

// バランスのタブ: 補間の遅れ(ms)と、補間に使うために取っておく過去の状態の長さ(ms)
void GameScene::DebugBalanceNetwork()
{
    ImGui::Text("-- ネットワーク補間 --");
    ImGui::SliderFloat("Interpolation Delay (ms)", &BalanceConfig::interpolationDelayMs, 0.0f, 300.0f);
    ImGui::TextDisabled("  (大きいほど滑らかだが見た目の遅延も増える)");
    ImGui::SliderFloat("Interpolation History (ms)", &BalanceConfig::interpolationHistoryMs, 100.0f, 1000.0f);

    ImGui::Spacing();
}

// バランスのタブ: モデルごとの当たり判定の箱の削り方と、いちばん下の「Reset to Default」(既定値に戻す)
void GameScene::DebugBalanceModelHitbox()
{
    ImGui::Text("-- モデル別当たり判定 --");
    ImGui::SliderFloat("Bounds Trim X/Z", &BalanceConfig::modelBoundsTrimXZ, 0.0f, 0.4f, "%.2f");
    ImGui::TextDisabled("  (翼・尻尾等の張り出しをどれだけ切り捨てるか。大きいほど当たり判定が細くなる)");
    ImGui::SliderFloat("Bounds Trim Y", &BalanceConfig::modelBoundsTrimY, 0.0f, 0.4f, "%.2f");
    ImGui::TextDisabled("  (頭・足の切れ込み。大きいほど当たり判定が低くなる)");
    if (ImGui::Button("Recompute Model Bounds"))
    {
        ModelCatalog::ClearBoundsCache();  // 上の削る割合を効かせるため、覚えている箱の大きさを作り直させる
        m_collisionBoxVisuals.clear();      // F2で見せる箱のメッシュも古い大きさのままなので、合わせて作り直す
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(F2の黄色い箱で確認しながら調整)");

    ImGui::Spacing();
    // 既定値に戻す。戻すのは下のボタンで戻す項目(盾・パリィ・ガードの待ち、弾の速さ、復活の秒、ガード中の移動の速さ、ダッシュ、
    // 拠点制圧、補間、モデルの当たり判定の削り方)と人数補正だけ(吹っ飛ばし・爆発・アイテムなどの項目は戻さない)
    if (ImGui::Button("Reset to Default"))
    {
        BalanceConfig::shieldBrokenDuration = 3.0f;
        BalanceConfig::parryWindow = 0.3f;
        BalanceConfig::parryWhiffCooldown = 1.0f;
        BalanceConfig::guardCooldown = 0.0f;
        BalanceConfig::parryRewardHeal = 0.0f;
        BalanceConfig::parryRewardShield = 0.5f;
        BalanceConfig::bulletSpeed = 20.0f;
        BalanceConfig::respawnDelay = 3.0f;
        BalanceConfig::shieldRespawnExtra = 0.0f;
        BalanceConfig::aimMoveSpeedMultiplier = 0.5f;
        BalanceConfig::dashSpeedMultiplier = 1.8f;
        BalanceConfig::dashMaxDuration = 3.0f;
        BalanceConfig::dashCooldown = 2.0f;
        BalanceConfig::dashRecoverRate = 1.5f;
        BalanceConfig::dashDrainRate = 0.5f;
        BalanceConfig::baseCaptureMaxAttackers = 2;
        BalanceConfig::matchTimeLimit = 300.0f;
        BalanceConfig::contestedCaptureRatePerExtra = 0.8f;
        BalanceConfig::contestedCaptureRateMax = 1.6f;
        BalanceConfig::baseCaptureDecayRate = 0.0f;  // 制圧ゲージは、銃の陣営がいなくなっても減らない
        BalanceConfig::defenderPushbackRate = 0.0f;
        TeamScaling::ResetToDefault();  // 人数補正の基準値・指数も既定に戻し、今の人数で計算し直す
        TeamScaling::Reapply();
        BalanceConfig::interpolationDelayMs = 50.0f;
        BalanceConfig::interpolationHistoryMs = 500.0f;
        BalanceConfig::modelBoundsTrimXZ = 0.12f;
        BalanceConfig::modelBoundsTrimY = 0.02f;
        ModelCatalog::ClearBoundsCache();  // 削る割合を既定に戻したので、覚えている箱の大きさも作り直す
        m_collisionBoxVisuals.clear();
    }
}



// 人数補正のタブ(ホストだけ)。実際に8人を集めて試すのは難しいため、想定人数を入れると、その人数での
// 実際の値と目安(何発で盾が壊れるか・最短の制圧時間など)を一覧で見られる。Botで人数を水増しすることはできない。
// 人数補正の値 = 1対1の時の基準値 × 人数の比 ^ 指数 を、項目ごとの上限・下限に収めた物(計算は TeamScaling)
void GameScene::DebugTabTeamScaling()
{
    if (!IsLocalHost())
    {
        ImGui::TextDisabled("ホスト(部屋に一番早く入った人)だけが使えます");
        return;
    }
    BeginRuleLock();
    {
        ImGui::Text("今使っている値: 銃 %d 対 盾 %d", TeamScaling::AppliedGunCount(), TeamScaling::AppliedShieldCount());

        ImGui::SeparatorText("想定人数(合計8人まで)");
        bool simChanged = false;
        // 片方を動かしたら、合計が8人を超えないよう、もう片方を減らす
        if (ImGui::SliderInt("銃の陣営", &m_scalingSimGun, 1, 7))
        {
            m_scalingSimShield = std::min(m_scalingSimShield, 8 - m_scalingSimGun);
            simChanged = true;
        }
        if (ImGui::SliderInt("盾の陣営", &m_scalingSimShield, 1, 7))
        {
            m_scalingSimGun = std::min(m_scalingSimGun, 8 - m_scalingSimShield);
            simChanged = true;
        }
        simChanged |= ImGui::Checkbox("練習中はこの人数の値を使う(このPCのみ)", &m_scalingSimInPractice);
        if (simChanged && m_phase == GamePhase::Practice)
        {
            // 練習中なら、すぐ効かせる(使わない時は1対1の値に戻す)
            if (m_scalingSimInPractice) TeamScaling::Apply(m_scalingSimGun, m_scalingSimShield);
            else TeamScaling::Apply(1, 1);
        }

        const int g = m_scalingSimGun;     // 想定の銃の陣営の人数
        const int s = m_scalingSimShield;  // 想定の盾の陣営の人数
        // 表: 項目ごとに、1対1の値・想定人数の値・指数(その場で変えられる)
        if (ImGui::BeginTable("##scaling", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("項目");
            ImGui::TableSetupColumn("1対1");
            ImGui::TableSetupColumn("想定人数");
            ImGui::TableSetupColumn("指数");
            ImGui::TableHeadersRow();
            for (int i = 0; i < static_cast<int>(TeamScaling::Param::Count); i++)
            {
                const auto param = static_cast<TeamScaling::Param>(i);
                // HP・パリィゲージの頃の項目は今は使っていないので出さない(試合のルールの並びを変えないよう、値の入れ物だけ残している)
                if (param == TeamScaling::Param::ParryChargeTime || param == TeamScaling::Param::ParryCounterDamage || param == TeamScaling::Param::BulletHitDamage) continue;
                TeamScaling::Entry& e = TeamScaling::Get(param);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(e.label);
                ImGui::TableSetColumnIndex(1); ImGui::Text(e.integer ? "%.0f" : "%.2f", TeamScaling::Value(param, 1, 1));
                ImGui::TableSetColumnIndex(2); ImGui::Text(e.integer ? "%.0f" : "%.2f", TeamScaling::Value(param, g, s));
                ImGui::TableSetColumnIndex(3);
                ImGui::PushID(i);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::SliderFloat("##exp", &e.exponent, -1.0f, 1.0f, "%+.2f"))
                {
                    TeamScaling::Reapply();
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        // 数字だけでは強弱が分かりにくいので、遊んだ時の感覚に近い目安に直して出す
        ImGui::SeparatorText("目安(想定人数)");
        const float durability = TeamScaling::Value(TeamScaling::Param::ShieldMaxDurability, g, s);
        const float blockDamage = std::max(TeamScaling::Value(TeamScaling::Param::ShieldBlockDamage, g, s), 0.01f);
        const float magazine = TeamScaling::Value(TeamScaling::Param::MagazineSize, g, s);
        const float captureRate = TeamScaling::Value(TeamScaling::Param::CaptureRatePerAttacker, g, s);
        const int shotsToBreak = static_cast<int>(std::ceil(durability / blockDamage));
        const int shotsToKill = static_cast<int>(std::ceil(100.0f / std::max(BalanceConfig::bulletKnockAdd, 0.01f)));  // ふっとび100%まで溜める弾の数
        const int attackers = std::min(g, BalanceConfig::baseCaptureMaxAttackers);
        ImGui::BulletText("盾を壊すのに必要な弾: %d発(1弾倉%.0f発)", shotsToBreak, magazine);
        ImGui::BulletText("盾なしでふっとび100%%まで溜める弾: %d発(弾1発の距離 %.1fm → 100%%で%.1fm)", shotsToKill,
            BalanceConfig::bulletKnockBase * BalanceConfig::knockScale, BalanceConfig::bulletKnockBase * (1.0f + 100.0f / BalanceConfig::knockPctScale) * BalanceConfig::knockScale);
        ImGui::BulletText("邪魔されない時の最短制圧時間: %.0f秒(銃の陣営%d人で押し込んだ場合)", 100.0f / std::max(captureRate * attackers, 0.01f), attackers);
        ImGui::BulletText("押し合い(1対1)だけで制圧しきる時間: %.0f秒(制限時間%.0f秒)",
            100.0f / std::max(std::min(BalanceConfig::contestedCaptureRatePerExtra, BalanceConfig::contestedCaptureRateMax), 0.01f), BalanceConfig::matchTimeLimit);

        ImGui::Spacing();
        ImGui::TextDisabled("指数や基準値は、試合開始時にホスト(このウィンドウ)の値が全員へ配られる。");
        ImGui::TextDisabled("決まった値は「調整値を保存」で既定値にできる");
    }
    EndRuleLock();
}


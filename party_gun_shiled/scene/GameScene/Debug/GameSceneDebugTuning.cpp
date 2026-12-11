// GameSceneの部品(F1): F1 の「調整値を保存」で残した値(Assets/Config/tuning.txt)と、変数を名前で結び付ける(BindTuningValues)
// F1 の「Debug Tools」の中身は、このフォルダ(scene/GameScene/Debug)の6つのファイルに、タブの種類ごとに分けてある。
// どの関数もタブが開いている間、毎フレーム呼ばれ、中身だけを描く(ImGui::Begin/Endは呼ばない)。登録は GameScene::init() の DebugUI::RegisterDebugFunction
#include "../GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../../../shared/TeamScaling.h"            // 人数での補正(基準値と指数を保存する)
#include "../../../system/UI/TuningStore.h"            // F1で調整した値の保存

using namespace GameSceneHelpers;

// F1 で保存した調整値(Assets/Config/tuning.txt)と、変数を名前で結び付ける。結び付けた時に、保存してあった値が変数へ入る。
// init() で、マップを作る・カメラを決めるより先に1回呼ぶ。F1 のタブの種類ごとに関数を分けている
void GameScene::BindTuningValues()
{
    BindDemoBotTuning();   // デモ用botの強さ
    BindCameraTuning();    // カメラ
    TuningStore::BindLook(this);  // 見た目(陰影・空・霧・模様・ライト)。タイトル画面と共通
    BindFeelTuning();      // 手応え
    BindMapTuning();       // マップ
    BindBalanceTuning();   // バランス(最後に人数補正を計算し直す)
    BindLookExtras();      // 見た目(足元の影・輪郭線・プリセット)
}

// 調整値の結び付け: デモ用botの強さ
void GameScene::BindDemoBotTuning()
{
    using namespace TuningStore;
    const void* o = this;  // 登録する持ち主(このシーン。抜ける時にまとめて外す)
    DemoBotController::Tuning& tu = DemoBotController::GetTuning();
    BindFloat(o, "demoBot.reactionTime", &tu.reactionTime);
    BindFloat(o, "demoBot.aimErrorDeg", &tu.aimErrorDeg);
    BindFloat(o, "demoBot.turnSpeedDeg", &tu.turnSpeedDeg);
    BindFloat(o, "demoBot.fireRange", &tu.fireRange);
    BindFloat(o, "demoBot.fireIntervalMin", &tu.fireIntervalMin);
    BindFloat(o, "demoBot.fireIntervalMax", &tu.fireIntervalMax);
    BindFloat(o, "demoBot.threatRange", &tu.threatRange);
    BindFloat(o, "demoBot.parryReach", &tu.parryReach);
    BindFloat(o, "demoBot.baseDefendRange", &tu.baseDefendRange);
}

// 調整値の結び付け: カメラ
void GameScene::BindCameraTuning()
{
    using namespace TuningStore;
    const void* o = this;  // 登録する持ち主(このシーン。抜ける時にまとめて外す)
    BindFloat(o, "camera.sensitivity", m_humanController->MouseSensitivityPtr());
    BindBool(o, "camera.invertX", m_humanController->InvertXPtr());
    BindBool(o, "camera.invertY", m_humanController->InvertYPtr());
    BindFloat(o, "camera.distance", &m_cameraDistance);
    BindFloat(o, "camera.height", &m_cameraHeight);
    BindBool(o, "camera.shoulderAim", &m_shoulderAim);              // ガード中のカメラを肩越しにする
    BindFloat(o, "camera.aimShoulderDistance", &m_aimShoulderDistance);
    BindFloat(o, "camera.wallMargin", &m_cameraWallMargin);
    BindFloat(o, "camera.returnSpeed", &m_cameraReturnSpeed);
    BindFloat(o, "camera.pullInTime", &m_cameraPullInTime);
    BindFloat(o, "camera.returnDelay", &m_cameraReturnDelay);
    BindFloat(o, "camera.wallTiltMaxDeg", &m_cameraWallTiltMaxDeg);
    BindFloat(o, "camera.wallRaise", &m_cameraWallRaise);
    BindFloat(o, "camera.pitchLimitDown", &m_pitchLimitDownDeg);
    BindFloat(o, "camera.pitchLimitUp", &m_pitchLimitUpDeg);
    BindFloat(o, "camera.hideSelfDistance", &m_cameraHideSelfDistance);
    BindInt(o, "camera.bodyFacing", reinterpret_cast<int*>(&m_bodyFacing));
    BindFloat(o, "camera.fov", &m_cameraFovDeg);
    BindFloat(o, "camera.aimFov", &m_aimFovDeg);
    BindFloat(o, "camera.shoulderOffset", &m_cameraShoulderOffset);
    BindFloat(o, "camera.introDuration", &m_introDuration);
    BindFloat(o, "camera.introHold", &m_introHoldRatio);
    BindFloat(o, "camera.introShotHeight", &m_introShotHeight);
    BindFloat(o, "camera.introShotDistance", &m_introShotDistance);
    BindFloat(o, "camera.introFov", &m_introFovDeg);
}

// 調整値の結び付け: 手応え
void GameScene::BindFeelTuning()
{
    using namespace TuningStore;
    const void* o = this;  // 登録する持ち主(このシーン。抜ける時にまとめて外す)
    BindFloat(o, "feedback.blockShake", &m_blockShakeDeg);
    BindFloat(o, "feedback.parryShake", &m_parryShakeDeg);
    BindFloat(o, "feedback.shakeDuration", &m_shakeDuration);
    BindInt(o, "feedback.sparkCount", &m_sparkCount);
    BindFloat(o, "feedback.shieldRaiseSpeed", &m_shieldRaiseSpeed);
    BindFloat(o, "feedback.recoil", &m_recoilDeg);
    BindFloat(o, "feedback.recoilRecover", &m_recoilRecoverSpeed);
    BindFloat(o, "feedback.hitMarkerDuration", &m_hitMarkerDuration);
    // パリィの縁の光は、名前を parryRim にしている(見た目の作りが違う古い光の保存値を、読み込まないように)
    BindFloat(o, "feedback.parryRimLinger", &m_parryAuraLinger);
    BindFloat(o, "feedback.parryRimSize", &m_parryAuraGrow);
    BindFloat(o, "feedback.parryHitStop", &m_parryHitStop);
}

// 調整値の結び付け: マップ
void GameScene::BindMapTuning()
{
    using namespace TuningStore;
    const void* o = this;  // 登録する持ち主(このシーン。抜ける時にまとめて外す)
    BindInt(o, "map.lobbySize", reinterpret_cast<int*>(&m_lobbyMapSize));
    BindBool(o, "map.lobbyAuto", &m_lobbyMapAuto);
    BindInt(o, "map.smallMaxPlayers", &MapLayout::SmallMaxPlayers());
    BindInt(o, "map.mediumMaxPlayers", &MapLayout::MediumMaxPlayers());
    BindFloat(o, "map.respawnPullback", &BalanceConfig::respawnPullback);
    BindFloat(o, "map.baseRadiusExponent", &MapLayout::BaseRadiusExponent());
    BindFloat(o, "map.baseRadiusMaxScale", &MapLayout::BaseRadiusMaxScale());
    for (int i = 0; i < static_cast<int>(MapLayout::MapSize::Count); i++)
    {
        MapLayout::SizeInfo& info = MapLayout::Size(static_cast<MapLayout::MapSize>(i));
        const std::string prefix = "map.size" + std::to_string(i) + ".";
        BindFloat(o, prefix + "scale", &info.scale);
        BindFloat(o, prefix + "baseRadius", &info.baseRadius);
        BindFloat(o, prefix + "moveSpeed", &info.moveSpeed);
        BindFloat(o, prefix + "bulletLifeTime", &info.bulletLifeTime);
    }
}

// 調整値の結び付け: バランス(人数補正の対象の項目は、1対1の基準値と指数を保存する)。最後に今の人数で計算し直す。
// 名前で引く表なので、同じ名前は1回だけ結び付ける
void GameScene::BindBalanceTuning()
{
    using namespace TuningStore;
    const void* o = this;  // 登録する持ち主(このシーン。抜ける時にまとめて外す)
    BindFloat(o, "balance.shieldBrokenDuration", &BalanceConfig::shieldBrokenDuration);
    BindFloat(o, "balance.parryWindow", &BalanceConfig::parryWindow);
    BindFloat(o, "balance.parryWhiffCooldown", &BalanceConfig::parryWhiffCooldown);
    BindFloat(o, "balance.parryRewardHeal", &BalanceConfig::parryRewardHeal);
    BindFloat(o, "balance.parryRewardShield", &BalanceConfig::parryRewardShield);
    BindFloat(o, "balance.parryCancelRadius", &BalanceConfig::parryCancelRadius);
    BindFloat(o, "balance.guardCooldown", &BalanceConfig::guardCooldown);
    BindFloat(o, "balance.bulletSpeed", &BalanceConfig::bulletSpeed);
    BindFloat(o, "balance.respawnDelay", &BalanceConfig::respawnDelay);
    // 吹っ飛ばしの式・守る側の手段・爆発の値
    BindFloat(o, "balance.knockScale", &BalanceConfig::knockScale);
    BindFloat(o, "balance.knockPctScale", &BalanceConfig::knockPctScale);
    BindFloat(o, "balance.knockMaxPct", &BalanceConfig::knockMaxPct);
    BindFloat(o, "balance.bulletKnockAdd", &BalanceConfig::bulletKnockAdd);
    BindFloat(o, "balance.bulletKnockBase", &BalanceConfig::bulletKnockBase);
    BindFloat(o, "balance.chargedKnockAdd", &BalanceConfig::chargedKnockAdd);
    BindFloat(o, "balance.chargedKnockBase", &BalanceConfig::chargedKnockBase);
    BindFloat(o, "balance.tackleKnockAdd", &BalanceConfig::tackleKnockAdd);
    BindFloat(o, "balance.tackleKnockBase", &BalanceConfig::tackleKnockBase);
    BindFloat(o, "balance.counterKnockAdd", &BalanceConfig::counterKnockAdd);
    BindFloat(o, "balance.counterKnockBase", &BalanceConfig::counterKnockBase);
    BindFloat(o, "balance.guardKnockScale", &BalanceConfig::guardKnockScale);
    BindFloat(o, "balance.blastGuardAddScale", &BalanceConfig::blastGuardAddScale);
    BindFloat(o, "balance.blastGuardKnockScale", &BalanceConfig::blastGuardKnockScale);
    BindFloat(o, "balance.defenderHoldAddScale", &BalanceConfig::defenderHoldAddScale);
    BindFloat(o, "balance.defenderHoldKnockScale", &BalanceConfig::defenderHoldKnockScale);
    BindFloat(o, "balance.defenderRecoverDelay", &BalanceConfig::defenderRecoverDelay);
    BindFloat(o, "balance.defenderRecoverRate", &BalanceConfig::defenderRecoverRate);
    BindFloat(o, "balance.bowlingSpeed", &BalanceConfig::bowlingSpeed);
    BindFloat(o, "balance.knockDrag", &BalanceConfig::knockDrag);
    BindFloat(o, "balance.knockControlSpeed", &BalanceConfig::knockControlSpeed);
    BindFloat(o, "balance.knockGravity", &BalanceConfig::knockGravity);
    BindFloat(o, "balance.ringOutRespawnDelay", &BalanceConfig::ringOutRespawnDelay);
    BindFloat(o, "balance.knockCreditTime", &BalanceConfig::knockCreditTime);
    BindFloat(o, "balance.arcBlastRadius", &BalanceConfig::arcBlastRadius);
    BindFloat(o, "balance.arcBlastAdd", &BalanceConfig::arcBlastAdd);
    BindFloat(o, "balance.arcBlastBase", &BalanceConfig::arcBlastBase);
    BindFloat(o, "balance.bombBlastRadius", &BalanceConfig::bombBlastRadius);
    BindFloat(o, "balance.bombBlastAdd", &BalanceConfig::bombBlastAdd);
    BindFloat(o, "balance.bombBlastBase", &BalanceConfig::bombBlastBase);
    BindFloat(o, "balance.bombFuseTime", &BalanceConfig::bombFuseTime);
    BindFloat(o, "balance.springLaunchSpeed", &BalanceConfig::springLaunchSpeed);
    BindFloat(o, "balance.springBlastRadius", &BalanceConfig::springBlastRadius);
    BindFloat(o, "balance.springBlastAdd", &BalanceConfig::springBlastAdd);
    BindFloat(o, "balance.springBlastBase", &BalanceConfig::springBlastBase);
    BindFloat(o, "balance.bombRespawnTime", &BalanceConfig::bombRespawnTime);
    BindFloat(o, "balance.bombShotRollSpeed", &BalanceConfig::bombShotRollSpeed);   // 爆弾積み木の転がり方
    BindFloat(o, "balance.bombPushRollSpeed", &BalanceConfig::bombPushRollSpeed);
    BindFloat(o, "balance.bombRollFriction", &BalanceConfig::bombRollFriction);
    BindFloat(o, "balance.bombBaseShake", &BalanceConfig::bombBaseShake);
    BindFloat(o, "balance.itemDuration", &BalanceConfig::itemDuration);
    BindFloat(o, "balance.itemSpawnInterval", &BalanceConfig::itemSpawnInterval);
    BindFloat(o, "balance.itemMaxActive", &BalanceConfig::itemMaxActive);
    BindFloat(o, "balance.itemLifeTime", &BalanceConfig::itemLifeTime);
    BindFloat(o, "balance.dumbbellKnockMul", &BalanceConfig::dumbbellKnockMul);
    BindFloat(o, "balance.jumboScale", &BalanceConfig::jumboScale);
    BindFloat(o, "balance.jumboKnockTaken", &BalanceConfig::jumboKnockTaken);
    BindFloat(o, "balance.jumboTackleAdd", &BalanceConfig::jumboTackleAdd);
    BindFloat(o, "balance.jumboTackleBase", &BalanceConfig::jumboTackleBase);
    BindFloat(o, "balance.sneakerSpeedMul", &BalanceConfig::sneakerSpeedMul);
    BindFloat(o, "balance.starDuration", &BalanceConfig::starDuration);
    BindFloat(o, "balance.starKnockAdd", &BalanceConfig::starKnockAdd);
    BindFloat(o, "balance.starKnockBase", &BalanceConfig::starKnockBase);
    BindFloat(o, "balance.bandageHealRatio", &BalanceConfig::bandageHealRatio);
    BindFloat(o, "balance.shieldRespawnExtra", &BalanceConfig::shieldRespawnExtra);
    BindFloat(o, "balance.aimMoveSpeed", &BalanceConfig::aimMoveSpeedMultiplier);
    BindFloat(o, "balance.dashSpeedMultiplier", &BalanceConfig::dashSpeedMultiplier);
    BindFloat(o, "balance.dashMaxDuration", &BalanceConfig::dashMaxDuration);
    BindFloat(o, "balance.dashCooldown", &BalanceConfig::dashCooldown);
    BindFloat(o, "balance.dashRecoverRate", &BalanceConfig::dashRecoverRate);
    BindFloat(o, "balance.dashDrainRate", &BalanceConfig::dashDrainRate);
    BindInt(o, "balance.captureMaxAttackers", &BalanceConfig::baseCaptureMaxAttackers);
    BindFloat(o, "balance.matchTimeLimit", &BalanceConfig::matchTimeLimit);
    BindFloat(o, "balance.contestedRatePerExtra", &BalanceConfig::contestedCaptureRatePerExtra);
    BindFloat(o, "balance.contestedRateMax", &BalanceConfig::contestedCaptureRateMax);
    BindFloat(o, "balance.captureDecayRate", &BalanceConfig::baseCaptureDecayRate);
    BindFloat(o, "balance.defenderPushbackRate", &BalanceConfig::defenderPushbackRate);
    BindFloat(o, "balance.interpolationDelayMs", &BalanceConfig::interpolationDelayMs);
    BindFloat(o, "balance.interpolationHistoryMs", &BalanceConfig::interpolationHistoryMs);
    BindFloat(o, "balance.boundsTrimXZ", &BalanceConfig::modelBoundsTrimXZ);
    BindFloat(o, "balance.boundsTrimY", &BalanceConfig::modelBoundsTrimY);
    for (int i = 0; i < static_cast<int>(TeamScaling::Param::Count); i++)
    {
        TeamScaling::Entry& e = TeamScaling::Get(static_cast<TeamScaling::Param>(i));
        const std::string prefix = "scaling." + std::to_string(i) + ".";
        BindFloat(o, prefix + "base", &e.base);
        BindFloat(o, prefix + "exponent", &e.exponent);
    }
    TeamScaling::Reapply();
}

// 調整値の結び付け: 見た目(おもちゃ箱・ジオラマ風)のうちシーンが持つ物: 足元の影・輪郭線の太さと色・プリセット
void GameScene::BindLookExtras()
{
    using namespace TuningStore;
    const void* o = this;  // 登録する持ち主(このシーン。抜ける時にまとめて外す)
    BindBool(o, "look.blobShadow", &m_blobShadowEnabled);
    BindFloat(o, "look.blobShadowAlpha", &m_blobShadowAlpha);
    BindFloat(o, "look.outlineGrow", &m_outlineGrow);
    BindColor(o, "look.gunOutline", &m_gunOutlineColor.x);
    BindColor(o, "look.shieldOutline", &m_shieldOutlineColor.x);
    BindInt(o, "look.preset", &m_lookPreset);
}

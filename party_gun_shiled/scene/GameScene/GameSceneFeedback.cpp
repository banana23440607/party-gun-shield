// GameSceneの部品: 攻防の手応え(揺れ・反動・火花・ヒットマーカー)とパリィの演出。
// 当たった・受けたを、3Dモデルを増やさずにカメラの揺れと2Dの火花などで伝える。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// 自分がパリィを決めた時に1回呼ぶ: 判定バナー・揺れ・音。3秒以内に続けて決めると「○連続」になり、強くなる
void GameScene::OnMyParry()
{
    constexpr float kChainWindowSeconds = 3.0f;  // この時間内に次を決めると連続になる
    m_parryChain = (m_parryChainTimer > 0.0f) ? (m_parryChain + 1) : 1;
    m_parryChainTimer = kChainWindowSeconds;

    if (m_parryChain >= 2)
    {
        char text[32];
        snprintf(text, sizeof(text), "パリィ %d連続!", m_parryChain);
        ShowOutcomeBanner(text, 0.3f, 1.0f, 0.4f);
    }
    else
    {
        ShowOutcomeBanner("パリィ!", 0.3f, 1.0f, 0.4f);
    }
    OnGuardImpact(true);
    // パリィの音。続けて決めるほど少しずつ高くする(4連続で頭打ち)
    SoundManager::Play(Se::Parry, 1.0f, 1.0f + 0.06f * static_cast<float>(std::min(m_parryChain, 4) - 1));

    // 続けて決めるほど揺れを強くする(酔わないように4連続で頭打ち)
    m_shakeAmplitudeDeg *= 1.0f + 0.4f * static_cast<float>(std::min(m_parryChain, 4) - 1);
}

// 自分の盾に弾が当たった時の手応え(parry=true ならパリィ、false ならふつうのガード)
void GameScene::OnGuardImpact(bool parry)
{
    // パリィした本人: 画面が一瞬白く光り、ゲームの進みを一瞬止める(ヒットストップ)。どちらも実時間で数える
    if (parry)
    {
        m_parryFlashTimer = 0.15f;
        m_hitStopTimer = m_parryHitStop;
    }

    // カメラを揺らし、画面下の盾を少し押し下げる(パリィは弾き返した手応えとして強めに揺らし、押し下げは小さめ)
    m_shakeTimer = m_shakeDuration;
    m_shakeAmplitudeDeg = parry ? m_parryShakeDeg : m_blockShakeDeg;
    m_shieldOverlayKick = parry ? 0.12f : 0.3f;
    m_guardImpact = parry ? 0.6f : 1.0f;  // 手に持った盾を体の方へ押し込む(ブロックは強く、パリィは弾き返すので少し)

    // パッドの振動: ブロックは短くコツンと、パリィは強く長めに(はじき返した手応え)
    if (parry) PadRumble(0.55f, 0.9f, 0.18f);
    else       { PadRumble(0.25f, 0.4f, 0.07f); SoundManager::Play(Se::Block); }  // パリィの音はOnMyParryで鳴らす

    // パリィにならずに3回受けたら、パリィのやり方を教える(初めての人向けのヒント)
    // (パリィは盾の陣営だけの技なので、銃の陣営が盾で受けた分は数えない)
    if (!parry && m_player->CanParry() && ++m_hintPlainBlocks >= 3) ShowHint(HintId::ShieldParry);

    // 一人称の盾の上辺あたりから、上向きに火花を散らす(パリィは黄色で多め、ブロックは白)
    const ShieldOverlayGeom g = ComputeShieldOverlay(m_shieldOverlayRaise - m_shieldOverlayKick);
    const float originX = g.center.x;
    const float originY = g.center.y - g.halfH * 0.8f;
    const int count = parry ? m_sparkCount * 3 / 2 : m_sparkCount;
    const uint32_t color = parry ? IM_COL32(255, 210, 80, 255) : IM_COL32(220, 235, 255, 255);
    for (int i = 0; i < count; i++)
    {
        const float angle = -1.5707963f + (Random::Float01() * 2.0f - 1.0f) * 1.2f;  // 真上を中心に左右約70度
        const float speed = 250.0f + Random::Float01() * 400.0f;
        const float life = 0.25f + Random::Float01() * 0.25f;
        m_screenSparks.push_back({ originX + (Random::Float01() * 2.0f - 1.0f) * g.halfW * 0.3f, originY,
            std::cos(angle) * speed, std::sin(angle) * speed, life, life, color });
    }
}

// 毎フレーム(カメラを置く前): 揺れ・反動・画面下の盾・ヒットマーカー・火花を進める
void GameScene::UpdateFeedback(float deltaSeconds)
{
    m_feedbackTime += deltaSeconds;
    m_predictedParryTimer = std::max(0.0f, m_predictedParryTimer - deltaSeconds);

    // カメラの揺れ。残り時間に比例して弱まる、周波数の違う2つの正弦波(揺れが規則的に見えないように)
    if (m_shakeTimer > 0.0f)
    {
        m_shakeTimer -= deltaSeconds;
        const float k = std::max(0.0f, m_shakeTimer) / std::max(0.001f, m_shakeDuration);
        const float amp = DirectX::XMConvertToRadians(m_shakeAmplitudeDeg) * k;
        m_shakeYawOffset = amp * std::sin(m_feedbackTime * 61.0f);
        m_shakePitchOffset = amp * std::sin(m_feedbackTime * 47.0f + 1.3f);
    }
    else
    {
        m_shakeYawOffset = 0.0f;
        m_shakePitchOffset = 0.0f;
    }

    // 反動・盾の押し下げはフレームレートに依存しない指数減衰で戻す
    m_recoilKick *= std::exp(-m_recoilRecoverSpeed * deltaSeconds);
    m_shieldOverlayKick *= std::exp(-10.0f * deltaSeconds);

    if (m_hitMarkerTimer > 0.0f)
    {
        m_hitMarkerTimer -= deltaSeconds;
    }

    // 画面下の盾は、ガード中はせり上がり、ガードしていない間は下に控える
    const float targetRaise = m_player->IsGuarding() ? 1.0f : 0.0f;  // ガード中(盾を持っている時だけ)は一人称の盾をせり上げる
    m_shieldOverlayRaise += (targetRaise - m_shieldOverlayRaise) * (1.0f - std::exp(-m_shieldRaiseSpeed * deltaSeconds));

    // 火花は重力で少し落ちながら飛び、寿命が来たら消す
    for (auto& spark : m_screenSparks)
    {
        spark.life -= deltaSeconds;
        spark.x += spark.vx * deltaSeconds;
        spark.y += spark.vy * deltaSeconds;
        spark.vy += 900.0f * deltaSeconds;
    }
    std::erase_if(m_screenSparks, [](const ScreenSpark& spark) { return spark.life <= 0.0f; });
}

// その人のパリィ受付の縁の光の強さ(0〜1。受付中は1、終わると0へ下がる)
float GameScene::ParryAuraIntensity(int playerId) const
{
    auto it = m_parryAuraTimers.find(playerId);
    if (it == m_parryAuraTimers.end() || m_parryAuraLinger <= 0.0f) return 0.0f;
    return std::clamp(it->second / m_parryAuraLinger, 0.0f, 1.0f);
}

// 毎フレーム: 盾の陣営の人(自分と、見えている相手)ごとに、縁の光の残り時間を更新する
void GameScene::UpdateParryAura(float deltaSeconds)
{
    // パリィ受付中なら縁の光を最大にし、受付が終わったらm_parryAuraLinger秒かけて消す
    auto touch = [&](int id, bool parrying)
        {
            float& timer = m_parryAuraTimers[id];
            timer = parrying ? m_parryAuraLinger : std::max(0.0f, timer - deltaSeconds);
        };

    if (m_player->GetTeam() == PlayerTeam::Shield)
    {
        touch(m_myPlayerId, m_player->IsAlive() && m_player->IsParryWindow());
    }

    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team != static_cast<int>(PlayerTeam::Shield) || !ShouldShowRemotePlayer(state)) continue;
        touch(id, state.isAlive && state.isGuarding && state.isParryWindow);
    }
}

// パリィが決まった点(pos、ワールド座標)に、3Dの火花を弾けさせる
void GameScene::SpawnParryBurst(const Vector3& pos)
{
    // 当たった点から全方向へ、速くて短命な白〜金の火花を放射状に飛ばす(下から立ち上る粒は回復に見えるので使わない)
    for (int i = 0; i < 26; i++)
    {
        // 球面上のばらけた向き
        const float z = Random::Float01() * 2.0f - 1.0f;
        const float a = Random::Float01() * DirectX::XM_2PI;
        const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        const Vector3 dir(r * std::cos(a), z, r * std::sin(a));
        CParticle particle;
        particle.Init(pos, dir * (8.0f + Random::Float01() * 6.0f), 0.18f + Random::Float01() * 0.12f,
            Color(1.0f, 1.0f, 0.95f, 1.0f), Color(1.0f, 0.75f, 0.2f, 0.0f), 7.0f, 0.0f);
        m_particles.push_back(particle);
    }
}

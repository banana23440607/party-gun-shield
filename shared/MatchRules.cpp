#include "MatchRules.h"
#include "BalanceConfig.h"
#include "TeamScaling.h"
#include "MapData.h"  // マップの大きさの設定(サーバーでもビルドできるよう、DirectXを使わない方を使う)
#include <algorithm>
#include <vector>

namespace
{
    // 配る値の一覧(並び順がそのまま送る順になる)。項目を足す時は末尾に足す
    std::vector<float*> Targets()
    {
        std::vector<float*> t;

        // 人数補正(基準値・指数・上下限)。実際の値は試合開始時にTeamScaling::Applyで計算し直す
        for (int i = 0; i < static_cast<int>(TeamScaling::Param::Count); i++)
        {
            TeamScaling::Entry& e = TeamScaling::Get(static_cast<TeamScaling::Param>(i));
            t.push_back(&e.base);
            t.push_back(&e.exponent);
            t.push_back(&e.minValue);
            t.push_back(&e.maxValue);
        }

        // F1「バランス」のうち、各ウィンドウが自分の値で試合中の動きを決めている値
        t.push_back(&BalanceConfig::shieldBrokenDuration);
        t.push_back(&BalanceConfig::parryWindow);
        t.push_back(&BalanceConfig::parryChargePerBlock);
        t.push_back(&BalanceConfig::guardCooldown);
        t.push_back(&BalanceConfig::parryRewardCharge);
        t.push_back(&BalanceConfig::parryRewardHeal);
        t.push_back(&BalanceConfig::parryRewardShield);
        t.push_back(&BalanceConfig::bulletSpeed);
        t.push_back(&BalanceConfig::parryCancelRadius);
        t.push_back(&BalanceConfig::maxHP);
        t.push_back(&BalanceConfig::respawnDelay);
        t.push_back(&BalanceConfig::shieldRespawnExtra);
        t.push_back(&BalanceConfig::respawnPullback);
        t.push_back(&BalanceConfig::aimMoveSpeedMultiplier);
        t.push_back(&BalanceConfig::dashSpeedMultiplier);
        t.push_back(&BalanceConfig::dashMaxDuration);
        t.push_back(&BalanceConfig::dashCooldown);
        t.push_back(&BalanceConfig::dashRecoverRate);

        // マップの大きさごとの設定(倍率・拠点の半径・移動速度・弾の寿命)。試合開始時のMapData::SetSizeで反映される
        for (int i = 0; i < static_cast<int>(MapData::MapSize::Count); i++)
        {
            MapData::SizeInfo& s = MapData::Size(static_cast<MapData::MapSize>(i));
            t.push_back(&s.scale);
            t.push_back(&s.baseRadius);
            t.push_back(&s.moveSpeed);
            t.push_back(&s.bulletLifeTime);
        }

        // 拠点の人数補正(指数・上限の倍率)。人数はホストが数えた試合の人数を全員が使う
        t.push_back(&MapData::BaseRadiusExponent());
        t.push_back(&MapData::BaseRadiusMaxScale());

        // ここから下は、後から足した値(前からある値の並びを変えないよう、最後に足していく)
        t.push_back(&BalanceConfig::dashDrainRate);

        // 吹っ飛ばし。吹っ飛ぶ距離・増える%は、当てた側と吹っ飛ぶ側で同じ値を使う必要がある
        t.push_back(&BalanceConfig::knockScale);
        t.push_back(&BalanceConfig::knockPctScale);
        t.push_back(&BalanceConfig::bulletKnockAdd);
        t.push_back(&BalanceConfig::bulletKnockBase);
        t.push_back(&BalanceConfig::chargedKnockAdd);
        t.push_back(&BalanceConfig::chargedKnockBase);
        t.push_back(&BalanceConfig::tackleKnockAdd);
        t.push_back(&BalanceConfig::tackleKnockBase);
        t.push_back(&BalanceConfig::counterKnockAdd);
        t.push_back(&BalanceConfig::counterKnockBase);
        t.push_back(&BalanceConfig::guardKnockScale);
        t.push_back(&BalanceConfig::bowlingSpeed);
        t.push_back(&BalanceConfig::ringOutRespawnDelay);
        // 爆発。爆発を起こした人が吹っ飛ばす量を決めるので、全員で同じ値にしておく
        t.push_back(&BalanceConfig::arcBlastRadius);
        t.push_back(&BalanceConfig::arcBlastAdd);
        t.push_back(&BalanceConfig::arcBlastBase);
        t.push_back(&BalanceConfig::bombBlastRadius);
        t.push_back(&BalanceConfig::bombBlastAdd);
        t.push_back(&BalanceConfig::bombBlastBase);
        t.push_back(&BalanceConfig::bombFuseTime);
        t.push_back(&BalanceConfig::springLaunchSpeed);
        t.push_back(&BalanceConfig::springBlastRadius);
        t.push_back(&BalanceConfig::springBlastAdd);
        t.push_back(&BalanceConfig::springBlastBase);
        // アイテム
        t.push_back(&BalanceConfig::itemDuration);
        t.push_back(&BalanceConfig::itemSpawnInterval);
        t.push_back(&BalanceConfig::itemMaxActive);
        t.push_back(&BalanceConfig::itemLifeTime);
        t.push_back(&BalanceConfig::dumbbellKnockMul);
        t.push_back(&BalanceConfig::magnetRange);  // (じしゃくは出さなくなったが、並びを変えないよう残す)
        t.push_back(&BalanceConfig::magnetPull);
        t.push_back(&BalanceConfig::jumboScale);
        t.push_back(&BalanceConfig::jumboKnockTaken);
        t.push_back(&BalanceConfig::jumboTackleAdd);
        t.push_back(&BalanceConfig::jumboTackleBase);
        t.push_back(&BalanceConfig::matchTimeLimit);  // 制限時間(サーバーが試合の時計を持つので、サーバーにも同じ値を渡す)
        // 守る側の手段
        t.push_back(&BalanceConfig::blastGuardAddScale);
        t.push_back(&BalanceConfig::blastGuardKnockScale);
        t.push_back(&BalanceConfig::defenderHoldAddScale);
        t.push_back(&BalanceConfig::defenderHoldKnockScale);
        t.push_back(&BalanceConfig::baseCaptureDecayRate);   // 制圧ゲージの戻り(サーバーが計算するので、ホストの値をサーバーにも渡す)
        t.push_back(&BalanceConfig::defenderPushbackRate);
        // 拠点で立て直す(%は各自の画面が持つので、全員が同じ値を使うようにルールで配る)
        t.push_back(&BalanceConfig::defenderRecoverDelay);
        t.push_back(&BalanceConfig::defenderRecoverRate);
        // スニーカー・スター・ばんそうこう
        t.push_back(&BalanceConfig::sneakerSpeedMul);
        t.push_back(&BalanceConfig::starDuration);
        t.push_back(&BalanceConfig::starKnockAdd);
        t.push_back(&BalanceConfig::starKnockBase);
        t.push_back(&BalanceConfig::bandageHealRatio);
        // 押し合いで進む速さ。サーバーの審判がホストと同じ値で数えるよう配る
        t.push_back(&BalanceConfig::contestedCaptureRatePerExtra);
        t.push_back(&BalanceConfig::contestedCaptureRateMax);
        return t;
    }
}

namespace MatchRules
{
    // ホストが試合開始を押した時に呼ぶ(サーバーも、起きた時に自分の既定値を覚えるのに使う)
    int Capture(float* out, int maxCount)
    {
        const std::vector<float*> t = Targets();
        const int n = std::min(static_cast<int>(t.size()), maxCount);
        for (int i = 0; i < n; i++)
        {
            out[i] = *t[i];
        }
        return n;
    }

    // 全員が、試合開始の暗転の中で呼ぶ(サーバーも、受け取ったルールを審判に当てはめるのに使う)
    void Apply(const float* values, int count)
    {
        const std::vector<float*> t = Targets();
        const int n = std::min(static_cast<int>(t.size()), count);
        for (int i = 0; i < n; i++)
        {
            *t[i] = values[i];
        }
    }
}

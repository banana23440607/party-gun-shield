#include "TeamScaling.h"
#include "BalanceConfig.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace
{
    // 既定値。指数の向きは「人数の少ない側の1人1人を強くする」。
    // 例: 銃の陣営が多いほど、盾の耐久値を上げる(+)、制圧の速さを下げる(-)。
    // 1対7/7対1の両端で極端になりすぎないよう、指数は0.5以下に抑えて上下限でも切る(ここは初期値で、F1の「人数補正」タブで詰める)
    const std::array<TeamScaling::Entry, static_cast<size_t>(TeamScaling::Param::Count)> kDefaults = { {
        { "盾の耐久値",            70.0f,  0.50f, 30.0f, 300.0f, false },  // ブロック3回で盾が壊れる(100では盾の陣営が強すぎた)
        { "ブロックで減る耐久値",  30.0f, -0.20f, 12.0f, 100.0f, false },  // 耐久70の盾がブロック3回で壊れる量
        { "ガードの角度(片側)",    60.0f,  0.15f, 35.0f,  85.0f, false },
        { "パリィゲージの溜め時間", 1.0f, -0.25f,  0.5f,   2.0f, false },  // パリィゲージは無くなったので、今は使っていない
        { "パリィの反撃ダメージ",  30.0f,  0.25f, 20.0f,  80.0f, false },  // HPで倒していた頃の値。今は使っていない
        { "弾のダメージ",          30.0f, -0.35f, 16.0f, 120.0f, false },  // HPで倒していた頃の値(HP100を4発)。今は使っていない
        { "弾倉の弾数",             6.0f, -0.30f,  3.0f,  12.0f, true  },
        { "リロード時間",           1.5f,  0.20f,  0.8f,   2.5f, false },
        { "発射間隔",               0.3f,  0.15f, 0.15f,   0.5f, false },
        { "制圧速度(1人あたり)",    1.6f, -0.30f,  0.8f,   4.0f, false },  // 2.0では、Bot対戦で守る側が2人とも離れた30秒ほどで取られきっていた
    } };

    std::array<TeamScaling::Entry, static_cast<size_t>(TeamScaling::Param::Count)> g_entries = kDefaults;  // 今の設定(F1と試合のルールで書き換わる)
    int g_appliedGun = 1;     // 最後にApplyした銃の陣営の人数
    int g_appliedShield = 1;  // 最後にApplyした盾の陣営の人数
}

TeamScaling::Entry& TeamScaling::Get(Param p)
{
    return g_entries[static_cast<size_t>(p)];
}

float TeamScaling::Value(Param p, int gunCount, int shieldCount)
{
    const Entry& e = Get(p);
    const float ratio = static_cast<float>(std::max(gunCount, 1)) / static_cast<float>(std::max(shieldCount, 1));
    float v = e.base * std::pow(ratio, e.exponent);
    v = std::clamp(v, e.minValue, e.maxValue);
    if (e.integer)
    {
        v = std::round(v);
    }
    return v;
}

void TeamScaling::Apply(int gunCount, int shieldCount)
{
    g_appliedGun = std::max(gunCount, 1);
    g_appliedShield = std::max(shieldCount, 1);
    const int g = g_appliedGun;
    const int s = g_appliedShield;

    BalanceConfig::shieldMaxDurability = Value(Param::ShieldMaxDurability, g, s);
    BalanceConfig::shieldBlockDamage = Value(Param::ShieldBlockDamage, g, s);
    BalanceConfig::guardArcCosThreshold = std::cos(Value(Param::GuardHalfAngleDeg, g, s) * 3.14159265f / 180.0f);  // 角度(度)をcosに直して入れる
    BalanceConfig::parryChargeTime = Value(Param::ParryChargeTime, g, s);
    BalanceConfig::parryCounterDamage = Value(Param::ParryCounterDamage, g, s);
    BalanceConfig::bulletHitDamage = Value(Param::BulletHitDamage, g, s);
    BalanceConfig::magazineSize = static_cast<int>(Value(Param::MagazineSize, g, s));
    BalanceConfig::reloadTime = Value(Param::ReloadTime, g, s);
    BalanceConfig::fireCooldown = Value(Param::FireCooldown, g, s);
    BalanceConfig::baseCaptureRatePerAttacker = Value(Param::CaptureRatePerAttacker, g, s);
}

void TeamScaling::Reapply()
{
    Apply(g_appliedGun, g_appliedShield);
}

int TeamScaling::AppliedGunCount() { return g_appliedGun; }
int TeamScaling::AppliedShieldCount() { return g_appliedShield; }

void TeamScaling::ResetToDefault()
{
    g_entries = kDefaults;
}

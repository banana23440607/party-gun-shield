#include "TestCheck.h"
#include "TestHelpers.h"
#include "../shared/BalanceConfig.h"

// サーバーの審判(shared\Referee.cpp)のテスト。
// 審判はプレイヤーを動かさない(位置は UpdatePlayer で受け取るだけ)ので、決まった位置に人を立たせ、
// 弾を撃たせて時間を進め、出てきた合図(吹っ飛ばし・ブロック・爆弾の火・制圧ゲージ)を見る。
// 座標は小マップ(倍率1)の MapData.cpp の数字のまま。拠点は真ん中 (0, 16)・半径3m
namespace
{
    using Pgs::V3;
    using Pgs::Referee;
    using Pgs::RefEvent;
    using PgsTest::MakePlayer;

    constexpr int kShooter = 1;  // 撃つ人のID
    constexpr int kTarget = 2;   // 撃たれる人のID

    // 南の集合エリアで、西から東へ撃つ(間に壁も爆弾も無い)。target は撃たれる人(位置は (-2, 0, -27) に置き直す)。
    // 1発撃って0.5秒進め、出た合図を返す
    std::vector<RefEvent> ShootEastAt(Pgs::RefPlayer target, int kind)
    {
        PgsTest::UseMap();
        Referee ref;
        ref.SetActive(true);
        double now = 0.0;
        target.pos = V3(-2.0f, 0.0f, -27.0f);
        ref.UpdatePlayer(kShooter, MakePlayer(V3(-6.0f, 0.0f, -27.0f), 0), now);
        ref.UpdatePlayer(kTarget, target, now);
        ref.Tick(now);
        ref.OnFire(kShooter, 1, V3(-5.0f, 1.2f, -27.0f), V3(1.0f, 0.0f, 0.0f), kind, now);
        std::vector<RefEvent> events;
        PgsTest::RunReferee(ref, now, 0.5, events);
        return events;
    }

    // 「吹っ飛ばし」の合図で、%が増えた(damage>0)物の数
    int CountPctKnocks(const std::vector<RefEvent>& events)
    {
        int n = 0;
        for (const auto& e : events) if (e.type == Referee::EvKnock && e.damage > 0.0f) n++;
        return n;
    }
}

PGS_TEST(RefereeBulletHitAddsKnockPct, "普通の弾がガード無しで当たると、ふっとび%が8増え、0%の時に2m吹っ飛ぶ合図が出る")
{
    const auto events = ShootEastAt(MakePlayer(V3(), 1), 0);
    const RefEvent* knock = PgsTest::FindEvent(events, Referee::EvKnock, kTarget);
    CHECK(knock != nullptr);
    if (!knock) return;
    CHECK_EQ(knock->senderId, kShooter);                              // 手柄は撃った人
    CHECK_NEAR(knock->damage, BalanceConfig::bulletKnockAdd, 1e-5f);  // 増える% = 8
    CHECK_NEAR(knock->origin.x, BalanceConfig::bulletKnockBase, 1e-5f);  // 0%の時の距離 = 2m
    CHECK_NEAR(knock->dir.x, 1.0f, 1e-4f);                            // 弾の向き(東)へ飛ぶ
    CHECK_EQ(knock->shotKind, Referee::CauseShot);
    // 弾はそこで消える
    CHECK(PgsTest::FindEvent(events, Referee::EvBulletGone) != nullptr);
}

PGS_TEST(RefereeChargedHitAddsMorePct, "溜め撃ちが当たると、ふっとび%が18増え、0%の時に4m吹っ飛ぶ")
{
    const auto events = ShootEastAt(MakePlayer(V3(), 1), 1);
    const RefEvent* knock = PgsTest::FindEvent(events, Referee::EvKnock, kTarget);
    CHECK(knock != nullptr);
    if (!knock) return;
    CHECK_NEAR(knock->damage, BalanceConfig::chargedKnockAdd, 1e-5f);
    CHECK_NEAR(knock->origin.x, BalanceConfig::chargedKnockBase, 1e-5f);
    CHECK_EQ(knock->shotKind, Referee::CauseCharged);
}

PGS_TEST(RefereeGuardBlocksBullet, "盾を正面に構えて受けると、%は増えず、盾が30削れ、吹っ飛びは4分の1になる")
{
    Pgs::RefPlayer guard = MakePlayer(V3(), 1, Pgs::kPi * 0.5f);  // 向き90度 = 正面が西(撃つ人の方)
    guard.heldWeapon = 1;
    guard.guarding = true;
    const auto events = ShootEastAt(guard, 0);

    const RefEvent* shield = PgsTest::FindEvent(events, Referee::EvShieldHit, kTarget);
    CHECK(shield != nullptr);
    if (shield) CHECK_NEAR(shield->damage, BalanceConfig::shieldBlockDamage, 1e-5f);
    const RefEvent* knock = PgsTest::FindEvent(events, Referee::EvKnock, kTarget);
    CHECK(knock != nullptr);
    if (knock)
    {
        CHECK_NEAR(knock->damage, 0.0f, 1e-6f);
        CHECK_NEAR(knock->origin.x, BalanceConfig::bulletKnockBase * BalanceConfig::guardKnockScale, 1e-5f);
        CHECK_EQ(knock->shotKind, Referee::CauseGuard);
    }
    CHECK_EQ(CountPctKnocks(events), 0);
}

PGS_TEST(RefereeGuardFromBehindDoesNotBlock, "盾を構えていても、背中から撃たれたら防げない")
{
    Pgs::RefPlayer guard = MakePlayer(V3(), 1, -Pgs::kPi * 0.5f);  // 向き-90度 = 正面が東(撃つ人に背中を向けている)
    guard.heldWeapon = 1;
    guard.guarding = true;
    const auto events = ShootEastAt(guard, 0);
    CHECK(PgsTest::FindEvent(events, Referee::EvShieldHit) == nullptr);
    CHECK_EQ(CountPctKnocks(events), 1);
}

PGS_TEST(RefereeIgnoresAlliesAndPractice, "味方・練習中の人には弾が当たらない")
{
    // 味方(撃つ人と同じ銃の陣営)
    auto events = ShootEastAt(MakePlayer(V3(), 0), 0);
    CHECK(PgsTest::FindEvent(events, Referee::EvKnock) == nullptr);
    // 練習中の敵
    Pgs::RefPlayer practicing = MakePlayer(V3(), 1);
    practicing.practicing = true;
    events = ShootEastAt(practicing, 0);
    CHECK(PgsTest::FindEvent(events, Referee::EvKnock) == nullptr);
}

PGS_TEST(RefereeDefenderInBaseHoldsOn, "拠点の中にいる盾の陣営は踏ん張れる(増える%は0.8倍、吹っ飛ぶ距離は0.7倍)")
{
    PgsTest::UseMap();
    Referee ref;
    ref.SetActive(true);
    double now = 0.0;
    // 拠点の真ん中に盾の陣営、その南(中央の出入口を抜けた所)から北へ撃つ
    ref.UpdatePlayer(kShooter, MakePlayer(V3(0.0f, 0.0f, 12.5f), 0), now);
    ref.UpdatePlayer(kTarget, MakePlayer(V3(0.0f, 0.0f, 16.0f), 1), now);
    ref.Tick(now);
    ref.OnFire(kShooter, 1, V3(0.0f, 1.2f, 13.0f), V3(0.0f, 0.0f, 1.0f), 0, now);
    std::vector<RefEvent> events;
    PgsTest::RunReferee(ref, now, 0.5, events);
    const RefEvent* knock = PgsTest::FindEvent(events, Referee::EvKnock, kTarget);
    CHECK(knock != nullptr);
    if (!knock) return;
    CHECK_NEAR(knock->damage, BalanceConfig::bulletKnockAdd * BalanceConfig::defenderHoldAddScale, 1e-4f);
    CHECK_NEAR(knock->origin.x, BalanceConfig::bulletKnockBase * BalanceConfig::defenderHoldKnockScale, 1e-4f);
}

PGS_TEST(RefereeCaptureGauge, "拠点の制圧ゲージ: 開始の演出の間は止まり、銃の陣営の人数(2人まで)・押し合いで進む速さが変わる")
{
    PgsTest::UseMap();
    Referee ref;
    ref.SetActive(true);
    double now = 0.0;
    std::vector<RefEvent> events;
    const V3 base = MapData::BaseCenter();  // (0, 0, 16)
    const float rate = BalanceConfig::baseCaptureRatePerAttacker;  // 1人あたり 1.6%/秒

    // 銃の陣営の1人が拠点の中にいても、暗転と開始の演出(4.9秒)の間は進まず、時計も止まっている
    ref.UpdatePlayer(1, MakePlayer(base, 0), now);
    ref.Tick(now);
    PgsTest::RunReferee(ref, now, Referee::kMatchStartWait - 0.1, events);
    CHECK_NEAR(ref.CaptureProgress(), 0.0f, 1e-6f);
    CHECK_NEAR(ref.TimeRemaining(), BalanceConfig::matchTimeLimit, 1e-4f);
    PgsTest::RunReferee(ref, now, 0.1, events);  // ここで時間が動き出す

    // 銃の陣営1人で10秒 → 16%
    float before = ref.CaptureProgress();
    PgsTest::RunReferee(ref, now, 10.0, events);
    CHECK_NEAR(ref.CaptureProgress() - before, rate * 10.0f, 0.05f);
    CHECK_NEAR(ref.TimeRemaining(), BalanceConfig::matchTimeLimit - 10.0f, 0.05f);
    CHECK(PgsTest::FindEvent(events, Referee::EvCaptureState) != nullptr);  // ゲージを全員へ送っている

    // 銃の陣営2人で5秒 → 2倍の速さ
    ref.UpdatePlayer(2, MakePlayer(base + V3(1.0f, 0.0f, 0.0f), 0), now);
    before = ref.CaptureProgress();
    PgsTest::RunReferee(ref, now, 5.0, events);
    CHECK_NEAR(ref.CaptureProgress() - before, rate * 2.0f * 5.0f, 0.05f);

    // 銃の陣営3人でも、速さは2人分で頭打ち
    ref.UpdatePlayer(3, MakePlayer(base + V3(-1.0f, 0.0f, 0.0f), 0), now);
    before = ref.CaptureProgress();
    PgsTest::RunReferee(ref, now, 5.0, events);
    CHECK_NEAR(ref.CaptureProgress() - before, rate * static_cast<float>(BalanceConfig::baseCaptureMaxAttackers) * 5.0f, 0.05f);

    // 盾の陣営の1人が入ると押し合い: 0.8 × (3 − 1 + 1) = 2.4 を上限 1.6 で切る → 1.6%/秒
    ref.UpdatePlayer(10, MakePlayer(base + V3(0.0f, 0.0f, 1.0f), 1), now);
    before = ref.CaptureProgress();
    PgsTest::RunReferee(ref, now, 5.0, events);
    CHECK_NEAR(ref.CaptureProgress() - before, BalanceConfig::contestedCaptureRateMax * 5.0f, 0.05f);

    // 銃の陣営1人・盾の陣営1人: 0.8 × 1 = 0.8%/秒
    ref.RemovePlayer(2);
    ref.RemovePlayer(3);
    before = ref.CaptureProgress();
    PgsTest::RunReferee(ref, now, 5.0, events);
    CHECK_NEAR(ref.CaptureProgress() - before, BalanceConfig::contestedCaptureRatePerExtra * 5.0f, 0.05f);

    // 拠点の外へ出た銃の陣営の人は数えない(盾の陣営だけ → 戻りも押し戻しも0なので、そのまま止まる)
    ref.UpdatePlayer(1, MakePlayer(base + V3(0.0f, 0.0f, -5.0f), 0), now);
    before = ref.CaptureProgress();
    PgsTest::RunReferee(ref, now, 5.0, events);
    CHECK_NEAR(ref.CaptureProgress(), before, 1e-4f);
    CHECK_EQ(ref.Result(), 0);
}

PGS_TEST(RefereeCaptureCompleteAndTimeout, "制圧ゲージが100%になると銃の陣営の勝ち、時間切れなら盾の陣営の勝ち")
{
    PgsTest::UseMap();
    {
        // 銃の陣営2人が拠点に居続ける → 100 ÷ 3.2 ≒ 31秒で制圧
        Referee ref;
        ref.SetActive(true);
        double now = 0.0;
        std::vector<RefEvent> events;
        ref.UpdatePlayer(1, MakePlayer(MapData::BaseCenter(), 0), now);
        ref.UpdatePlayer(2, MakePlayer(MapData::BaseCenter() + V3(1.0f, 0.0f, 0.0f), 0), now);
        ref.Tick(now);
        PgsTest::RunReferee(ref, now, Referee::kMatchStartWait + 32.0, events);
        CHECK_NEAR(ref.CaptureProgress(), 100.0f, 1e-4f);
        CHECK_EQ(ref.Result(), 1);
    }
    {
        // 誰も拠点に入らない → 制限時間(300秒)で盾の陣営の勝ち
        Referee ref;
        ref.SetActive(true);
        double now = 0.0;
        std::vector<RefEvent> events;
        ref.UpdatePlayer(1, MakePlayer(V3(0.0f, 0.0f, -24.0f), 0), now);
        ref.Tick(now);
        PgsTest::RunReferee(ref, now, Referee::kMatchStartWait + BalanceConfig::matchTimeLimit - 1.0, events);
        CHECK_EQ(ref.Result(), 0);  // まだ1秒残っている
        PgsTest::RunReferee(ref, now, 1.5, events);
        CHECK_EQ(ref.Result(), 2);
        CHECK_NEAR(ref.TimeRemaining(), 0.0f, 1e-6f);
    }
}

PGS_TEST(RefereeShotIgnitesBomb, "爆弾を撃つと火が付いて弾の向きへ転がり、導火線(1秒)が燃え尽きると爆発する")
{
    PgsTest::UseMap();
    Referee ref;
    ref.SetActive(true);
    double now = 0.0;
    std::vector<RefEvent> events;
    // 中央レーンの爆弾(置き場所2: 3.2, -7.5)を、北から南へ撃つ
    ref.UpdatePlayer(kShooter, MakePlayer(V3(3.2f, 0.0f, -4.5f), 0), now);
    ref.Tick(now);
    ref.OnFire(kShooter, 1, V3(3.2f, 0.45f, -5.0f), V3(0.0f, 0.0f, -1.0f), 0, now);
    PgsTest::RunReferee(ref, now, 1.0, events);

    const RefEvent* ignite = PgsTest::FindEvent(events, Referee::EvBombIgnite, 2);
    CHECK(ignite != nullptr);
    if (ignite)
    {
        CHECK_EQ(ignite->senderId, kShooter);                          // 火を付けた人
        CHECK_NEAR(ignite->origin.x, BalanceConfig::bombFuseTime, 1e-6f);  // 導火線の長さ
        CHECK_EQ(ignite->shotKind, 0);                                 // 火を付けた人の陣営(銃)
    }
    // 弾の向き(南)へ、撃った時の速さ(9m/秒)で転がり出した合図
    const RefEvent* roll = PgsTest::FindEvent(events, Referee::EvBombMove, 2);
    CHECK(roll != nullptr);
    if (roll)
    {
        CHECK_NEAR(roll->dir.z, -BalanceConfig::bombShotRollSpeed, 1e-3f);
        CHECK_NEAR(roll->dir.x, 0.0f, 1e-3f);
    }
    // 弾が当たってから1秒たつまでは爆発しない
    bool exploded = false;
    for (const auto& e : events) if (e.type == Referee::EvBombMove && e.targetId == 2 && e.shotKind == 2) exploded = true;
    CHECK(!exploded);

    // さらに0.3秒で爆発する(爆発した場所の合図 = 爆弾の動きの合図の種類2)
    events.clear();
    PgsTest::RunReferee(ref, now, 0.3, events);
    for (const auto& e : events) if (e.type == Referee::EvBombMove && e.targetId == 2 && e.shotKind == 2) exploded = true;
    CHECK(exploded);
}

PGS_TEST(RefereeResendsStoppedBomb, "体で押して転がり、止まった爆弾の位置は2秒ごとに送り直す(置き場所のままの爆弾は送らない)")
{
    PgsTest::UseMap();
    Referee ref;
    ref.SetActive(true);
    double now = 0.0;
    std::vector<RefEvent> events;
    const V3 home = MapData::Bombs()[2];  // 中央レーンの爆弾(3.2, -7.5)
    // 爆弾のすぐ北に立って体で触れる → 南へ押されて転がる(火は付かない)
    ref.UpdatePlayer(1, MakePlayer(home + V3(0.0f, 0.0f, 1.2f), 0), now);
    ref.Tick(now);
    PgsTest::RunReferee(ref, now, 0.1, events);
    ref.RemovePlayer(1);  // 押した人は離れる
    CHECK(PgsTest::FindEvent(events, Referee::EvBombIgnite) == nullptr);
    const RefEvent* pushed = PgsTest::FindEvent(events, Referee::EvBombMove, 2);
    CHECK(pushed != nullptr);
    if (pushed) CHECK(pushed->dir.z < 0.0f);  // 南へ

    // 止まるまで待つ(5.5m/秒なら1秒かからない)
    PgsTest::RunReferee(ref, now, 3.0, events);

    // 止まった後の2秒あまりの間に、転がった先の位置を送り直している。置き場所のままの爆弾(0番)は送らない
    events.clear();
    PgsTest::RunReferee(ref, now, 2.1, events);
    const RefEvent* resent = PgsTest::FindEvent(events, Referee::EvBombMove, 2);
    CHECK(resent != nullptr);
    if (resent)
    {
        CHECK_EQ(resent->shotKind, 0);                         // 0 = 転がっている/置いてある(消えた・爆発したではない)
        CHECK(Pgs::DistXZ(resent->origin, home) > 0.5f);       // 置き場所から動いた所
        CHECK_NEAR(resent->dir.Length(), 0.0f, 1e-6f);         // 止まっている
    }
    CHECK(PgsTest::FindEvent(events, Referee::EvBombMove, 0) == nullptr);
}

namespace
{
    // 拠点の手前の爆弾(置き場所0: 3.2, 11)を拠点の真ん中へ向けて撃ち、拠点の中で爆発させる。
    // 銃の陣営の1人が拠点の端(2, 18)で15秒ほど制圧ゲージを進めた後に、shooterTeam の陣営の人が撃つ。
    // 爆発した刻みのゲージの変わり方を delta に、爆発した場所を blastPos に入れる。爆発しなければ false
    bool ExplodeBombInBase(int shooterTeam, float& delta, V3& blastPos)
    {
        PgsTest::UseMap();
        Referee ref;
        ref.SetActive(true);
        double now = 0.0;
        std::vector<RefEvent> events;
        const V3 bomb = MapData::Bombs()[0];
        const V3 dir = (MapData::BaseCenter() - bomb).Flat().Normalized();  // 爆弾 → 拠点の真ん中
        // 銃の陣営の人は、爆弾の転がる道から離れた拠点の端にいる(転がってきた爆弾にぶつからない)
        ref.UpdatePlayer(1, MakePlayer(V3(2.0f, 0.0f, 18.0f), 0), now);
        ref.UpdatePlayer(kTarget, MakePlayer(bomb - dir * 2.0f, shooterTeam), now);
        ref.Tick(now);
        PgsTest::RunReferee(ref, now, Referee::kMatchStartWait + 10.0, events);
        if (ref.CaptureProgress() < 10.0f) return false;

        const V3 origin = bomb - dir * 1.2f + V3(0.0f, 0.45f, 0.0f);
        ref.OnFire(kTarget, 1, origin, dir, 0, now);
        for (int i = 0; i < 180; i++)  // 3秒まで
        {
            const float before = ref.CaptureProgress();
            now += 1.0 / 60.0;
            ref.Tick(now);
            for (const auto& e : ref.TakeEvents())
            {
                if (e.type == Referee::EvBombMove && e.targetId == 0 && e.shotKind == 2)
                {
                    delta = ref.CaptureProgress() - before;
                    blastPos = e.origin;
                    return true;
                }
            }
        }
        return false;
    }
}

PGS_TEST(RefereeShieldBombShakesBase, "盾の陣営が火を付けた爆弾が拠点の中で爆発すると、制圧ゲージが8戻る(銃の陣営の爆弾では戻らない)")
{
    const float stepGain = BalanceConfig::baseCaptureRatePerAttacker / 60.0f;  // その1刻みで進む分(銃の陣営1人)
    float delta = 0.0f;
    V3 blastPos;
    // 盾の陣営が撃った
    CHECK(ExplodeBombInBase(1, delta, blastPos));
    CHECK(Pgs::DistXZ(blastPos, MapData::BaseCenter()) <= MapData::BaseRadius());  // 拠点の中で爆発した
    CHECK_NEAR(delta, -BalanceConfig::bombBaseShake + stepGain, 0.01f);

    // 銃の陣営が撃った: 同じ所で爆発しても、ゲージはふつうに進むだけ
    delta = 0.0f;
    CHECK(ExplodeBombInBase(0, delta, blastPos));
    CHECK(Pgs::DistXZ(blastPos, MapData::BaseCenter()) <= MapData::BaseRadius());
    CHECK_NEAR(delta, stepGain, 0.01f);
}

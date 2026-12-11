#include "TestCheck.h"
#include "TestHelpers.h"
#include "../shared/BombRoll.h"

// 爆弾積み木を転がす計算(shared\BombRoll.h)のテスト。
// サーバーの審判とクライアントの見た目が同じ式で転がすので、ここが食い違うと「爆弾がいる場所」が人によって変わってしまう。
// 座標は小マップ(倍率1)の MapData.cpp の数字のまま書く。南の銃の陣営の集合エリア(z=-26 あたり)は、遮蔽物も穴も無い広い床
namespace
{
    using Pgs::V3;
    namespace BR = Pgs::BombRoll;

    constexpr float kDt = 1.0f / 60.0f;  // 審判と同じ1刻み(秒)

    // 爆弾1つを作る(足元・向き)
    BR::Body MakeBomb(const V3& pos, float angle = 0.0f)
    {
        BR::Body b;
        b.pos = pos;
        b.angle = angle;
        return b;
    }

    // 止まるか落ちるまで転がす。返すのは刻んだ回数。fell に「落ちた」を入れる(maxSteps で打ち切り)
    int RollUntilStop(BR::Body& b, bool& fell, int maxSteps = 600)
    {
        fell = false;
        int steps = 0;
        while (BR::IsRolling(b) && steps < maxSteps)
        {
            steps++;
            if (BR::Step(b, kDt)) { fell = true; break; }
        }
        return steps;
    }
}

PGS_TEST(BombRollDistanceAndStopTime, "9m/秒で転がすと約6.8m進み、1.5秒で止まる(摩擦6m/秒²)")
{
    PgsTest::UseMap();
    BR::Body b = MakeBomb(V3(-4.0f, 0.0f, -26.0f));
    BR::Kick(b, V3(1.0f, 0.0f, 0.0f), 9.0f);
    CHECK_NEAR(b.vel.x, 9.0f, 1e-5f);

    bool fell = false;
    const int steps = RollUntilStop(b, fell);
    CHECK(!fell);
    // 1刻みで0.1m/秒ずつ遅くなるので、90刻み(1.5秒)で止まる
    CHECK_NEAR(steps * kDt, 1.5f, 0.02f);
    // 進んだ距離: 刻みの合計は 6.825m(連続の式 v²/2a = 6.75m に、刻みの分の少しの差が乗る)
    const float moved = b.pos.x - (-4.0f);
    CHECK_NEAR(moved, 6.825f, 0.02f);
    CHECK_NEAR(moved, 9.0f * 9.0f / (2.0f * BalanceConfig::bombRollFriction), 0.1f);
    // まっすぐ転がる(横にずれない)・止まったら速さは0
    CHECK_NEAR(b.pos.z, -26.0f, 1e-5f);
    CHECK(!BR::IsRolling(b));
    CHECK_NEAR(b.vel.x, 0.0f, 1e-6f);
}

PGS_TEST(BombRollBouncesOffWall, "壁(南の柵)に当たると跳ね返り、速さは0.55倍になり、壁にめり込まない")
{
    PgsTest::UseMap();
    // 南の柵の内側の面は z=-31。爆弾の球(半径 0.45×0.92)がめり込むのは、真ん中が z=-30.586 より南に来た時
    const float wallLimit = -31.0f + BR::kHalf * 0.92f;
    BR::Body b = MakeBomb(V3(-4.0f, 0.0f, -29.0f));
    BR::Kick(b, V3(0.0f, 0.0f, -1.0f), 5.0f);

    bool bounced = false;  // 跳ね返ったか
    float minZ = b.pos.z;  // いちばん南へ行った所
    for (int i = 0; i < 300 && BR::IsRolling(b); i++)
    {
        const float before = b.vel.z;  // この刻みの前の速さ(南向きは負)
        CHECK(!BR::Step(b, kDt));      // 柵の内側なので落ちない
        minZ = std::min(minZ, b.pos.z);
        if (!bounced && before < 0.0f && b.vel.z > 0.0f)
        {
            bounced = true;
            // 跳ね返った刻みの速さ = 当たる前の速さ × 0.55 − その刻みの摩擦(6 × 1/60)
            CHECK_NEAR(b.vel.z, -before * BalanceConfig::bombWallBounce - BalanceConfig::bombRollFriction * kDt, 1e-3f);
        }
    }
    CHECK(bounced);
    CHECK(minZ >= wallLimit);
    CHECK(b.pos.z > minZ);  // 跳ね返って北へ戻った
}

PGS_TEST(BombRollSlidesAlongWall, "斜めに壁へ当たると、当たった向き(Z)だけ跳ね返り、横(X)の向きはそのまま")
{
    PgsTest::UseMap();
    BR::Body b = MakeBomb(V3(-6.0f, 0.0f, -30.0f));
    b.vel = V3(3.0f, 0.0f, -4.0f);
    bool bounced = false;
    for (int i = 0; i < 120 && !bounced; i++)
    {
        const V3 before = b.vel;
        BR::Step(b, kDt);
        if (before.z < 0.0f && b.vel.z > 0.0f)
        {
            bounced = true;
            CHECK(b.vel.x > 0.0f);  // 横は東向きのまま
            // 摩擦は向きを変えずに縮めるだけなので、比は「横 : 跳ね返った縦(0.55倍)」になる
            CHECK_NEAR(b.vel.x / b.vel.z, before.x / (-before.z * BalanceConfig::bombWallBounce), 1e-3f);
        }
    }
    CHECK(bounced);
}

PGS_TEST(BombRollFallsIntoHole, "落とし穴へ転がると「落ちた」を返す")
{
    PgsTest::UseMap();
    // 拠点の斜め後ろの穴(真ん中 6.5, 19.5・半径1.8)の手前から、北へ転がす
    BR::Body b = MakeBomb(V3(6.5f, 0.0f, 16.0f));
    BR::Kick(b, V3(0.0f, 0.0f, 1.0f), 6.0f);
    bool fell = false;
    RollUntilStop(b, fell);
    CHECK(fell);
    CHECK(MapData::IsOverHole(b.pos, 0.0f));
}

PGS_TEST(BombRollFallsOutsideFence, "柵の外では「落ちた」を返し、柵の内側では柵で跳ね返って落ちない")
{
    PgsTest::UseMap();
    // 柵の外(東の柵の外側の端 x=19 より外)で転がっている爆弾は落ちる
    BR::Body outside = MakeBomb(V3(19.6f, 0.0f, -1.5f));
    BR::Kick(outside, V3(1.0f, 0.0f, 0.0f), 3.0f);
    CHECK(BR::Step(outside, kDt));

    // 柵の内側から東へ転がしても、柵(高さ1m)で跳ね返るので外へは出ない
    BR::Body inside = MakeBomb(V3(17.0f, 0.0f, -1.5f));
    BR::Kick(inside, V3(1.0f, 0.0f, 0.0f), 5.0f);
    bool fell = false;
    RollUntilStop(inside, fell);
    CHECK(!fell);
    CHECK(!MapData::IsOutsideArena(inside.pos, 0.0f));
    CHECK(inside.pos.x < 18.0f);
}

PGS_TEST(BombBodyTouchesCorner, "人と爆弾が角どうしで当たっても「触れている」と分かる(上から見た箱の重なり)")
{
    // 爆弾は原点で向き0、人は斜め(北東)にいて向き0。真ん中どうしの距離は約1.63mあるが、箱の角どうしは重なっている
    const BR::Body bomb = MakeBomb(V3(0.0f, 0.0f, 0.0f));
    V3 pushDir;
    CHECK(BR::BodyTouches(bomb, V3(1.15f, 0.0f, 1.15f), 0.0f, 1.0f, pushDir));
    // 押す向きは長さ1で、人から離れる向き(南西側。重なりの浅い Z の向き)
    CHECK_NEAR(pushDir.Length(), 1.0f, 1e-4f);
    CHECK(pushDir.z < -0.99f);
    CHECK(pushDir.x <= 0.0f);

    // もう少し離れると触れていない(箱の幅 0.65+0.45 に、触れている幅 0.12 を足した所が境目)
    CHECK(!BR::BodyTouches(bomb, V3(1.25f, 0.0f, 1.25f), 0.0f, 1.0f, pushDir));
    // 爆弾の上を飛び越えている時は触れていない
    CHECK(!BR::BodyTouches(bomb, V3(1.15f, 1.0f, 1.15f), 0.0f, 1.0f, pushDir));
    // ジャンボ(1.6倍)の人は、もっと離れていても触れる
    CHECK(BR::BodyTouches(bomb, V3(1.5f, 0.0f, 1.5f), 0.0f, BalanceConfig::jumboScale, pushDir));
}

PGS_TEST(BombBodyTouchesRotatedBomb, "回った爆弾の角が人の正面に刺さる形でも「触れている」と分かる")
{
    // 爆弾を45度回すと、角が東へ 0.45×√2 ≒ 0.636m 出る。人(半分の幅0.65)を東 1.36m に置くと、角と面は 0.074m 離れている(触れている幅0.12の内側)
    const BR::Body bomb = MakeBomb(V3(0.0f, 0.0f, 0.0f), Pgs::kPi * 0.25f);
    V3 pushDir;
    CHECK(BR::BodyTouches(bomb, V3(1.36f, 0.0f, 0.0f), 0.0f, 1.0f, pushDir));
    CHECK(pushDir.x < 0.0f);  // 西へ押す
    // 回していない爆弾なら、同じ所では触れていない(面どうしで 0.26m 離れている)
    CHECK(!BR::BodyTouches(MakeBomb(V3(0.0f, 0.0f, 0.0f)), V3(1.36f, 0.0f, 0.0f), 0.0f, 1.0f, pushDir));
}

PGS_TEST(BombSeparatePairsMovesApartAndSharesSpeed, "重なった爆弾は押し離されて重ならなくなり、ぶつかった速さが止まっていた方へ移る")
{
    PgsTest::UseMap();
    BR::Body a = MakeBomb(V3(-1.0f, 0.0f, -26.0f));
    BR::Body b = MakeBomb(V3(-0.2f, 0.0f, -26.0f));  // 東西に 0.1m 重なっている
    a.vel = V3(5.0f, 0.0f, 0.0f);                     // a が東へ転がってきて、止まっている b に当たった
    std::vector<BR::Body*> bodies = { &a, &b };
    CHECK(BR::SeparatePairs(bodies));

    // 半分ずつ押し離され、ちょうど触れる所(真ん中どうし 0.9m)になる
    CHECK_NEAR(a.pos.x, -1.05f, 1e-4f);
    CHECK_NEAR(b.pos.x, -0.15f, 1e-4f);
    V3 n;
    float depth = 0.0f;
    if (BR::BoxesOverlap(BR::BombBox(a), BR::BombBox(b), 0.0f, n, depth)) CHECK(depth < 1e-3f);

    // 速さの入れ替え(残る割合0.85): a は 5 − 5×0.85 = 0.75、b は 5×0.85 = 4.25。東西の速さの合計は 5 のまま
    CHECK_NEAR(a.vel.x, 0.75f, 1e-4f);
    CHECK_NEAR(b.vel.x, 4.25f, 1e-4f);
    CHECK_NEAR(a.vel.x + b.vel.x, 5.0f, 1e-4f);
    CHECK(BR::IsRolling(b));  // 止まっていた方が転がり出す
}

PGS_TEST(BombSeparatePairsIgnoresReceding, "離れていく向きに動いている2つは、押し離すだけで速さは変えない")
{
    PgsTest::UseMap();
    BR::Body a = MakeBomb(V3(-1.0f, 0.0f, -26.0f));
    BR::Body b = MakeBomb(V3(-0.2f, 0.0f, -26.0f));
    a.vel = V3(-5.0f, 0.0f, 0.0f);  // a は西へ(b から離れていく)
    std::vector<BR::Body*> bodies = { &a, &b };
    CHECK(BR::SeparatePairs(bodies));
    CHECK_NEAR(a.vel.x, -5.0f, 1e-5f);
    CHECK_NEAR(b.vel.x, 0.0f, 1e-5f);
    CHECK(b.pos.x - a.pos.x >= 0.9f - 1e-4f);
}

PGS_TEST(BombSeparatePairsKeepsOutOfWall, "壁ぎわでは、押されると壁にめり込む側は動かさず、もう片方を全部押す")
{
    PgsTest::UseMap();
    // a は南の柵にぎりぎり触れない所(z=-30.55)。b が北から 0.1m 重なっている
    BR::Body a = MakeBomb(V3(-4.0f, 0.0f, -30.55f));
    BR::Body b = MakeBomb(V3(-4.0f, 0.0f, -29.75f));
    CHECK(!BR::HitsBlocks(a.pos));
    std::vector<BR::Body*> bodies = { &a, &b };
    CHECK(BR::SeparatePairs(bodies));
    CHECK_NEAR(a.pos.z, -30.55f, 1e-5f);  // 壁の側は動かない
    CHECK_NEAR(b.pos.z, -29.65f, 1e-4f);  // もう片方が重なりの分(0.1m)を全部動く
    CHECK(!BR::HitsBlocks(a.pos));
}

PGS_TEST(BombAngleKeptAfterStop, "転がった道のりの分だけ向きが回り、止まった後もその向きのまま(90度の倍数へ戻さない)")
{
    PgsTest::UseMap();
    const float startAngle = BR::HomeAngle(2);  // 置き場所2の最初の向き(0.7ラジアン)
    BR::Body b = MakeBomb(V3(-4.0f, 0.0f, -26.0f), startAngle);
    BR::Kick(b, V3(1.0f, 0.0f, 0.0f), 9.0f);
    bool fell = false;
    RollUntilStop(b, fell);
    CHECK(!fell);

    // 向き = 最初の向き + 道のり ÷ 半分の大きさ × 0.5
    const float moved = b.pos.x - (-4.0f);
    const float expected = startAngle + moved / BR::kHalf * 0.5f;
    CHECK_NEAR(b.angle, expected, 1e-3f);

    // 止まった後に何度刻んでも、向きは変わらない
    const float stopped = b.angle;
    for (int i = 0; i < 30; i++) CHECK(!BR::Step(b, kDt));
    CHECK_NEAR(b.angle, stopped, 0.0f);
    // 当たりの箱もこの向きを使う
    CHECK_NEAR(BR::BombBox(b).angle, stopped, 0.0f);
}

PGS_TEST(BombKickKeepsFasterSpeed, "今より遅い押し方なら、今の速さのまま向きだけ変わる。向きが0なら何もしない")
{
    BR::Body b = MakeBomb(V3(0.0f, 0.0f, 0.0f));
    b.vel = V3(6.0f, 0.0f, 0.0f);
    BR::Kick(b, V3(0.0f, 0.0f, 2.0f), BalanceConfig::bombPushRollSpeed);  // 5.5m/秒で北へ押す
    CHECK_NEAR(b.vel.x, 0.0f, 1e-5f);
    CHECK_NEAR(b.vel.z, 6.0f, 1e-5f);  // 速い方(今の6m/秒)が残る

    BR::Kick(b, V3(0.0f, 0.0f, 0.0f), 9.0f);  // 向きが無い
    CHECK_NEAR(b.vel.z, 6.0f, 1e-5f);
}

#include "TestCheck.h"
#include "TestHelpers.h"
#include "../party_gun_shiled/gameobject/BotNav.h"
#include <cmath>

// Bot の道さがし(party_gun_shiled\gameobject\BotNav.cpp)のテスト。
// マップを 0.75m のマス目に分け、A* で壁を回り込む道を探す。ゲーム側の型(SimpleMath の Vector3・MapLayout)を使うが、
// どちらも DirectX の画面を使わないので、テストの exe でもそのままコンパイルできる
namespace
{
    // 道の長さ(点と点の間の距離の合計)
    float PathLength(const std::vector<Vector3>& path)
    {
        float len = 0.0f;
        for (size_t i = 1; i < path.size(); i++) len += Vector3::Distance(path[i - 1], path[i]);
        return len;
    }

    // 道の形を確かめる: 最後は行きたい所そのもの・途中の点はどれも通れる所・となりの点はとなりのマス(斜めを含む)
    void CheckPathShape(const std::vector<Vector3>& path, const Vector3& from, const Vector3& to)
    {
        CHECK(!path.empty());
        if (path.empty()) return;
        CHECK_NEAR(path.back().x, to.x, 1e-5f);
        CHECK_NEAR(path.back().z, to.z, 1e-5f);
        CHECK(Vector3::Distance(path.front(), from) <= BotNav::kCell * 1.5f);  // 最初は今いる所のマス
        int blocked = 0;  // 通れない所にある点の数
        int jumps = 0;    // となりのマスより遠くへ飛んでいる所の数
        for (size_t i = 0; i + 1 < path.size(); i++)
        {
            if (!BotNav::Walkable(path[i])) blocked++;
            // 最後の1つ(行きたい所そのものに置き換えた点)の手前までは、マスの真ん中どうしで斜めでも √2 マス以内
            const float limit = (i + 2 == path.size()) ? BotNav::kCell * 2.2f : BotNav::kCell * 1.415f;
            if (Vector3::Distance(path[i], path[i + 1]) > limit) jumps++;
        }
        CHECK_EQ(blocked, 0);
        CHECK_EQ(jumps, 0);
    }
}

PGS_TEST(BotNavWalkable, "通れる所の判定: 床は通れる。壁の中・落とし穴・柵の外は通れない")
{
    PgsTest::UseMap();
    CHECK(BotNav::Walkable(Vector3(0.0f, 0.0f, 16.0f)));     // 拠点の真ん中
    CHECK(BotNav::Walkable(Vector3(0.0f, 0.0f, -26.0f)));    // 銃の陣営の集合エリア
    CHECK(!BotNav::Walkable(Vector3(4.5f, 0.0f, -4.0f)));    // 中央レーンの東の壁の中
    CHECK(!BotNav::Walkable(Vector3(6.5f, 0.0f, 19.5f)));    // 落とし穴
    CHECK(!BotNav::Walkable(Vector3(25.0f, 0.0f, 0.0f)));    // 柵の外
    CHECK(!BotNav::Walkable(Vector3(4.5f - 0.6f, 0.0f, -4.0f)));  // 壁のすぐそば(体の半径0.55より近い)
}

PGS_TEST(BotNavPathSpawnToBase, "銃の陣営のスポーン地点から拠点までの道が見つかり、壁や穴を通らない")
{
    PgsTest::UseMap();
    const Vector3 from(0.0f, 0.0f, -24.0f);
    const Vector3 to(0.0f, 0.0f, 16.0f);
    const auto path = BotNav::FindPath(from, to);
    CheckPathShape(path, from, to);
    CHECK(PathLength(path) >= Vector3::Distance(from, to) - 1e-3f);  // まっすぐより短い道は無い
}

PGS_TEST(BotNavPathGoesAroundWall, "壁の向こう側へは、壁の端を回り込む道になる")
{
    PgsTest::UseMap();
    // 中央レーンの西の壁(X:-5〜-4、Z:-16〜8)をはさんだ西と東。まっすぐなら5mだが、壁の南の端(Z=-16)を回る
    const Vector3 from(-7.0f, 0.0f, -8.0f);
    const Vector3 to(-2.0f, 0.0f, -6.0f);
    const auto path = BotNav::FindPath(from, to);
    CheckPathShape(path, from, to);
    CHECK(PathLength(path) > 15.0f);
    // 道のどこかで壁の南の端より南を通っている
    float minZ = 1e9f;
    for (const auto& p : path) minZ = std::min(minZ, p.z);
    CHECK(minZ < -16.0f);
}

PGS_TEST(BotNavRebuildsForMapSize, "マップの大きさを変えると、マス目を作り直して広いマップでも道が見つかる")
{
    PgsTest::UseMap(MapData::MapSize::Medium);
    const Pgs::V3 spawn = MapData::SpawnPosition(false, 0);
    const Pgs::V3 base = MapData::BaseCenter();
    const Vector3 from(spawn.x, 0.0f, spawn.z);
    const Vector3 to(base.x, 0.0f, base.z);
    const auto path = BotNav::FindPath(from, to);
    CheckPathShape(path, from, to);
    // 小のマップには無い所(中の柵のそば)も通れると分かる
    CHECK(BotNav::Walkable(Vector3(24.0f, 0.0f, -35.0f)));
    PgsTest::UseMap();
    CHECK(!BotNav::Walkable(Vector3(24.0f, 0.0f, -35.0f)));  // 小へ戻すと柵の外
}

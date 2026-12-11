#include "TestCheck.h"
#include "TestHelpers.h"
#include "../shared/BombRoll.h"
#include <algorithm>
#include <cstdio>
#include <string>

// マップの配置データ(shared\MapData.cpp)のテスト。
// 落とし穴・柵の外の判定は、サーバー(爆弾が落ちた)とクライアント(人が落ちた)の両方で使う。
// あわせて、配置を広げた時(中・大)に物どうしが重なっていないかも、3つの大きさすべてで確かめる
namespace
{
    using Pgs::V3;

    const MapData::MapSize kAllSizes[] = { MapData::MapSize::Small, MapData::MapSize::Medium, MapData::MapSize::Large };

    // 上から見た円(真ん中・半径)が、箱(回っていない)と重なっているか
    bool CircleTouchesBlock(const V3& c, float r, const MapData::Block& b)
    {
        const float qx = c.x - std::clamp(c.x, b.center.x - b.size.x * 0.5f, b.center.x + b.size.x * 0.5f);
        const float qz = c.z - std::clamp(c.z, b.center.z - b.size.z * 0.5f, b.center.z + b.size.z * 0.5f);
        return qx * qx + qz * qz < r * r;
    }

    // 食い違った物の説明を出す(どの大きさの、どれとどれか)
    void Describe(const char* what, MapData::MapSize size, int index, const char* name)
    {
        std::printf("    (大きさ %d の %s %d 番目: %s)\n", static_cast<int>(size), what, index, name ? name : "");
    }
}

PGS_TEST(MapIsOverHole, "落とし穴の判定: 半径の内側は落ちる・外は落ちない。margin の分だけ内側へ入らないと落ちない")
{
    PgsTest::UseMap();
    // 小の穴0: 真ん中 (6.5, 19.5)・半径1.8
    const V3 c(6.5f, 0.0f, 19.5f);
    CHECK(MapData::IsOverHole(c, 0.0f));
    CHECK(MapData::IsOverHole(c + V3(1.7f, 0.0f, 0.0f), 0.0f));
    CHECK(!MapData::IsOverHole(c + V3(1.9f, 0.0f, 0.0f), 0.0f));
    CHECK(MapData::IsOverHole(c + V3(0.0f, 0.0f, -1.2f), 0.5f));   // 半径 1.8−0.5 の内側
    CHECK(!MapData::IsOverHole(c + V3(0.0f, 0.0f, -1.4f), 0.5f));  // 縁から0.5より浅い
    CHECK(!MapData::IsOverHole(V3(0.0f, 0.0f, 0.0f), 0.0f));       // マップの真ん中に穴は無い

    // 中(1.5倍)では穴の場所も広がる(半径はそのまま)
    PgsTest::UseMap(MapData::MapSize::Medium);
    CHECK(MapData::IsOverHole(V3(6.5f * 1.5f, 0.0f, 19.5f * 1.5f), 0.0f));
    CHECK(!MapData::IsOverHole(c, 0.0f));
    PgsTest::UseMap();
}

PGS_TEST(MapIsOutsideArena, "柵の外の判定: 柵の外側の端(内側+1m)より外だけが「外」。margin の分だけ外へ広げて見る")
{
    PgsTest::UseMap();
    // 小の内側は X:-18〜18・Z:-31〜37。柵の厚みは1m
    CHECK(!MapData::IsOutsideArena(V3(0.0f, 0.0f, 0.0f), 0.0f));
    CHECK(!MapData::IsOutsideArena(V3(18.5f, 0.0f, 0.0f), 0.0f));   // 柵の上はまだ床
    CHECK(MapData::IsOutsideArena(V3(19.01f, 0.0f, 0.0f), 0.0f));
    CHECK(MapData::IsOutsideArena(V3(-19.01f, 0.0f, 0.0f), 0.0f));
    CHECK(!MapData::IsOutsideArena(V3(0.0f, 0.0f, 37.9f), 0.0f));
    CHECK(MapData::IsOutsideArena(V3(0.0f, 0.0f, 38.01f), 0.0f));
    CHECK(MapData::IsOutsideArena(V3(0.0f, 0.0f, -32.01f), 0.0f));
    CHECK(!MapData::IsOutsideArena(V3(19.5f, 0.0f, 0.0f), 1.0f));   // margin 1m なら x=20 まで外ではない

    // 中(1.5倍)では内側も広がる(X:-27〜27)
    PgsTest::UseMap(MapData::MapSize::Medium);
    CHECK(!MapData::IsOutsideArena(V3(19.5f, 0.0f, 0.0f), 0.0f));
    CHECK(MapData::IsOutsideArena(V3(28.01f, 0.0f, 0.0f), 0.0f));
    PgsTest::UseMap();
}

PGS_TEST(MapHolesDoNotOverlapBlocks, "どの大きさでも、落とし穴が壁・遮蔽物に重なっていない")
{
    for (MapData::MapSize size : kAllSizes)
    {
        PgsTest::UseMap(size);
        const auto& blocks = MapData::Blocks();
        const auto& holes = MapData::Holes();
        for (size_t h = 0; h < holes.size(); h++)
        {
            for (size_t b = 0; b < blocks.size(); b++)
            {
                const bool touches = CircleTouchesBlock(holes[h].center, holes[h].radius, blocks[b]);
                CHECK(!touches);
                if (touches) Describe("穴", size, static_cast<int>(h), blocks[b].name);
            }
        }
    }
    PgsTest::UseMap();
}

PGS_TEST(MapBombsStartOnFloor, "どの大きさでも、爆弾の置き場所が壁にめり込まず、穴の上・柵の外でもない")
{
    for (MapData::MapSize size : kAllSizes)
    {
        PgsTest::UseMap(size);
        const auto& bombs = MapData::Bombs();
        CHECK(!bombs.empty());
        for (size_t i = 0; i < bombs.size(); i++)
        {
            const bool bad = Pgs::BombRoll::HitsBlocks(bombs[i]) || MapData::IsOverHole(bombs[i], 0.0f) || MapData::IsOutsideArena(bombs[i], 0.0f);
            CHECK(!bad);
            if (bad) Describe("爆弾", size, static_cast<int>(i), "");
        }
    }
    PgsTest::UseMap();
}

PGS_TEST(MapSpawnsAreSafe, "どの大きさでも、両陣営のスポーン地点(8枠)が壁の中・穴の上・柵の外でない")
{
    for (MapData::MapSize size : kAllSizes)
    {
        PgsTest::UseMap(size);
        for (int team = 0; team < 2; team++)
        {
            for (int slot = 0; slot < MapData::kSpawnSlots; slot++)
            {
                const V3 p = MapData::SpawnPosition(team == 1, slot);
                bool inBlock = false;
                for (const auto& b : MapData::Blocks()) if (CircleTouchesBlock(p, 0.5f, b)) inBlock = true;
                const bool bad = inBlock || MapData::IsOverHole(p, -1.0f) || MapData::IsOutsideArena(p, 0.0f);
                CHECK(!bad);
                if (bad) Describe(team == 1 ? "盾のスポーン" : "銃のスポーン", size, slot, "");
            }
        }
    }
    PgsTest::UseMap();
}

PGS_TEST(MapSizeScalesLayout, "大きさを変えると配置が倍率どおりに広がり、移動速度・弾の寿命も切り替わる")
{
    PgsTest::UseMap(MapData::MapSize::Small);
    const V3 smallBase = MapData::BaseCenter();
    const int smallBombs = static_cast<int>(MapData::Bombs().size());
    const int revision = MapData::Revision();
    CHECK_NEAR(BalanceConfig::moveSpeed, MapData::Size(MapData::MapSize::Small).moveSpeed, 1e-6f);

    PgsTest::UseMap(MapData::MapSize::Large);
    CHECK_NEAR(MapData::BaseCenter().z, smallBase.z * 2.0f, 1e-4f);
    CHECK_NEAR(MapData::InteriorHalfWidth(), 18.0f * 2.0f, 1e-4f);
    CHECK(static_cast<int>(MapData::Bombs().size()) > smallBombs);  // 中以上では爆弾を足す
    CHECK(MapData::Revision() != revision);                          // 作り直したことが分かる
    CHECK_NEAR(BalanceConfig::moveSpeed, MapData::Size(MapData::MapSize::Large).moveSpeed, 1e-6f);
    CHECK_NEAR(BalanceConfig::bulletLifeTime, MapData::Size(MapData::MapSize::Large).bulletLifeTime, 1e-6f);
    PgsTest::UseMap();
}

PGS_TEST(MapBoundaryFitsArena, "どの大きさでも、外周の柵の内側の面が場の端(InteriorHalfWidth など)とぴったり合い、外側の面が床の端(+1m)と合う")
{
    for (MapData::MapSize size : kAllSizes)
    {
        PgsTest::UseMap(size);
        const float halfWidth = MapData::InteriorHalfWidth();
        const float northZ = MapData::InteriorNorthZ();
        const float southZ = MapData::InteriorSouthZ();
        int found = 0;  // 見つけた柵の数(東西南北の4つ)
        for (const auto& b : MapData::Blocks())
        {
            if (b.name == nullptr || std::string(b.name).rfind("外周", 0) != 0) continue;
            found++;
            const float minX = b.center.x - b.size.x * 0.5f, maxX = b.center.x + b.size.x * 0.5f;
            const float minZ = b.center.z - b.size.z * 0.5f, maxZ = b.center.z + b.size.z * 0.5f;
            const std::string name = b.name;
            if (name == "外周(東)")      { CHECK_NEAR(minX, halfWidth, 1e-4f);  CHECK_NEAR(maxX, halfWidth + 1.0f, 1e-4f); }
            else if (name == "外周(西)") { CHECK_NEAR(maxX, -halfWidth, 1e-4f); CHECK_NEAR(minX, -halfWidth - 1.0f, 1e-4f); }
            else if (name == "外周(北)") { CHECK_NEAR(minZ, northZ, 1e-4f);     CHECK_NEAR(maxZ, northZ + 1.0f, 1e-4f); }
            else if (name == "外周(南)") { CHECK_NEAR(maxZ, southZ, 1e-4f);     CHECK_NEAR(minZ, southZ - 1.0f, 1e-4f); }
            // 柵の外側の面は、床の端(IsOutsideArena の線)と同じ所にある
            CHECK(!MapData::IsOutsideArena(b.center, 0.0f));
        }
        CHECK(found == 4);
    }
    PgsTest::UseMap();
}

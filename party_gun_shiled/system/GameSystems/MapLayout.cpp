#include "MapLayout.h"
#include "collision.h"
#include "../../../shared/BalanceConfig.h"
#include <algorithm>
#include <array>
#include <cmath>

// 配置のデータ(壁・落とし穴・爆弾積み木など)と大きさの切り替えは、サーバーと共有する shared/MapData が持つ(サーバーの審判も同じ配置で判定するため)。
// ここでは、それをクライアントの形(SimpleMathのVector3・Color)へ変換して持ち、描画・カメラ・Bot用の幾何の計算をする
namespace
{
    Vector3 ToVec(const Pgs::V3& v) { return Vector3(v.x, v.y, v.z); }  // MapDataの3次元の値をSimpleMathのVector3にする

    // MapDataを変換した形(MapDataが作り直されたら、こちらも作り直す)
    int g_convertedRevision = -1;  // 変換した時のMapData::Revision()(MapDataを作り直した回数)。-1はまだ変換していない
    std::vector<MapLayout::Block> g_blocks;
    std::vector<MapLayout::Waypoint> g_routes[MapLayout::kAttackRouteCount];
    std::vector<Vector3> g_defensePosts;
    std::vector<MapLayout::Hole> g_holes;
    std::vector<Vector3> g_bombs;
    std::vector<MapLayout::Spring> g_springs;
    std::vector<Vector3> g_itemSpots;

    // MapDataが作り直されていたら(Revisionが変わっていたら)、全部変換し直す
    void EnsureBuilt()
    {
        const int rev = MapData::Revision();
        if (rev == g_convertedRevision) return;
        g_convertedRevision = rev;

        g_blocks.clear();
        for (const auto& b : MapData::Blocks())
        {
            g_blocks.push_back({ ToVec(b.center), ToVec(b.size), Color(b.color[0], b.color[1], b.color[2], b.color[3]), b.name });
        }
        for (int i = 0; i < MapLayout::kAttackRouteCount; i++)
        {
            g_routes[i].clear();
            for (const auto& wp : MapData::AttackRoute(i)) g_routes[i].push_back({ ToVec(wp.pos), wp.coverSpot });
        }
        g_defensePosts.clear();
        for (const auto& p : MapData::DefensePosts()) g_defensePosts.push_back(ToVec(p));
        g_holes.clear();
        for (const auto& h : MapData::Holes()) g_holes.push_back({ ToVec(h.center), h.radius });
        g_bombs.clear();
        for (const auto& b : MapData::Bombs()) g_bombs.push_back(ToVec(b));
        g_springs.clear();
        for (const auto& sp : MapData::Springs()) g_springs.push_back({ ToVec(sp.center), sp.radius });
        g_itemSpots.clear();
        for (const auto& p : MapData::ItemSpots()) g_itemSpots.push_back(ToVec(p));
    }

    // 点pが箱の中(面の上も含む)か
    bool Contains(const PGS::GE::Collision::BoundingBoxAABB& box, const Vector3& p)
    {
        return p.x >= box.min.x && p.x <= box.max.x
            && p.y >= box.min.y && p.y <= box.max.y
            && p.z >= box.min.z && p.z <= box.max.z;
    }
}

namespace MapLayout
{
    SizeInfo& Size(MapSize size) { return MapData::Size(size); }
    void SetSize(MapSize size) { MapData::SetSize(size); }
    MapSize CurrentSize() { return MapData::CurrentSize(); }
    float Scale() { return MapData::Scale(); }
    MapSize SizeForPlayerCount(int totalPlayers) { return MapData::SizeForPlayerCount(totalPlayers); }
    int& SmallMaxPlayers() { return MapData::SmallMaxPlayers(); }
    int& MediumMaxPlayers() { return MapData::MediumMaxPlayers(); }

    const std::vector<Block>& Blocks()
    {
        EnsureBuilt();
        return g_blocks;
    }

    float BaseRadius() { return MapData::BaseRadius(); }
    float& BaseRadiusExponent() { return MapData::BaseRadiusExponent(); }
    float& BaseRadiusMaxScale() { return MapData::BaseRadiusMaxScale(); }
    int BaseRadiusBasePlayers(MapSize size) { return MapData::BaseRadiusBasePlayers(size); }
    float BaseRadiusScaleFor(MapSize size, int totalPlayers) { return MapData::BaseRadiusScaleFor(size, totalPlayers); }
    void SetBaseRadiusPlayers(int totalPlayers) { MapData::SetBaseRadiusPlayers(totalPlayers); }

    Vector3 BaseCenter() { return ToVec(MapData::BaseCenter()); }

    Vector3 SpawnPosition(PlayerTeam team, int slot)
    {
        return ToVec(MapData::SpawnPosition(team == PlayerTeam::Shield, slot));  // 観戦は銃の陣営と同じ場所で十分
    }

    float SpawnViewYaw(PlayerTeam team)
    {
        // 視点yaw=0で+Z(北)を向く
        return (team == PlayerTeam::Shield) ? DirectX::XM_PI : 0.0f;
    }

    float InteriorHalfWidth() { return MapData::InteriorHalfWidth(); }
    float InteriorNorthZ() { return MapData::InteriorNorthZ(); }
    float InteriorSouthZ() { return MapData::InteriorSouthZ(); }
    Vector3 ClampToInterior(const Vector3& pos, float radius)
    {
        Vector3 p = pos;
        const float halfWidth = InteriorHalfWidth() - radius;
        p.x = std::clamp(p.x, -halfWidth, halfWidth);
        p.z = std::clamp(p.z, InteriorSouthZ() + radius, InteriorNorthZ() - radius);
        return p;
    }

    float FirstHitFraction(const Vector3& from, const Vector3& to, float margin)
    {
        using namespace PGS::GE::Collision;

        const float segmentLength = (to - from).Length();
        if (segmentLength < 1e-5f)
        {
            return 1.0f;
        }

        const PGS::GE::Collision::Segment segment{ from, to };  // グローバルにも別のSegment型があるため完全修飾で指定
        float best = 1.0f;

        for (const auto& block : Blocks())
        {
            const Vector3 half = block.size * 0.5f;
            const BoundingBoxAABB body{ block.center - half, block.center + half };
            if (Contains(body, from))
            {
                continue;  // 壁の中から始まる線分(通常は起きない)は、その壁を無視する
            }

            const BoundingBoxAABB inflated{ body.min - Vector3(margin), body.max + Vector3(margin) };
            const bool startsInsideMargin = Contains(inflated, from);

            float t = 1.0f;
            if (!IntersectSegmentAABB(segment, startsInsideMargin ? body : inflated, t))
            {
                continue;
            }

            // 余白の内側から始まる場合は本体の面で当たるので、余白ぶん手前へ戻す(壁面ぴったりに置くと
            // カメラのニアクリップ面が壁にめり込み、向こう側が透けて見えてしまうため)
            if (startsInsideMargin)
            {
                t = (std::max)(0.0f, t - margin / segmentLength);
            }

            best = (std::min)(best, t);
        }

        return best;
    }

    Vector3 PushOutOfBlocks(const Vector3& pos, float radius)
    {
        Vector3 p = pos;
        for (const auto& block : Blocks())
        {
            const float minX = block.center.x - block.size.x * 0.5f;
            const float maxX = block.center.x + block.size.x * 0.5f;
            const float minZ = block.center.z - block.size.z * 0.5f;
            const float maxZ = block.center.z + block.size.z * 0.5f;

            // 箱の上で一番近い点との距離で判定する(角は丸く押し出されるので、角で引っかかりにくい)
            const float dx = p.x - std::clamp(p.x, minX, maxX);
            const float dz = p.z - std::clamp(p.z, minZ, maxZ);
            const float distSq = dx * dx + dz * dz;
            if (distSq >= radius * radius)
            {
                continue;
            }

            if (distSq > 1e-8f)
            {
                const float dist = std::sqrt(distSq);
                p.x += dx / dist * (radius - dist);
                p.z += dz / dist * (radius - dist);
            }
            else
            {
                // 中心が箱の内側に入り込んでいる場合は、一番近い面から外へ出す
                const float toMinX = p.x - minX;
                const float toMaxX = maxX - p.x;
                const float toMinZ = p.z - minZ;
                const float toMaxZ = maxZ - p.z;
                const float nearest = (std::min)({ toMinX, toMaxX, toMinZ, toMaxZ });
                if (nearest == toMinX)      p.x = minX - radius;
                else if (nearest == toMaxX) p.x = maxX + radius;
                else if (nearest == toMinZ) p.z = minZ - radius;
                else                        p.z = maxZ + radius;
            }
        }
        return ClampToInterior(p, radius);  // 外周の柵の外へ押し出されることは無いようにする
    }

    Vector3 KeepPointOffBlocks(const Vector3& pos, float clearance)
    {
        Vector3 p = pos;
        // 押し出した先で別の箱(壁と遮蔽物の隅など)に寄ることがあるので、2回見直す
        for (int pass = 0; pass < 2; pass++)
        {
            for (const auto& block : Blocks())
            {
                const Vector3 half = block.size * 0.5f;
                const Vector3 closest(
                    std::clamp(p.x, block.center.x - half.x, block.center.x + half.x),
                    std::clamp(p.y, block.center.y - half.y, block.center.y + half.y),
                    std::clamp(p.z, block.center.z - half.z, block.center.z + half.z));
                const Vector3 away = p - closest;
                const float distSq = away.LengthSquared();
                // 箱の中に入っている時(距離0)は向きが決まらないので触らない(線分の判定で先に手前へ止めている)
                if (distSq >= clearance * clearance || distSq < 1e-8f)
                {
                    continue;
                }
                const float dist = std::sqrt(distSq);
                p += away * ((clearance - dist) / dist);
            }
        }
        return p;
    }

    const std::vector<Waypoint>& AttackRoute(int routeIndex)
    {
        EnsureBuilt();
        return g_routes[std::clamp(routeIndex, 0, kAttackRouteCount - 1)];
    }

    const std::vector<Vector3>& DefensePosts() { EnsureBuilt(); return g_defensePosts; }
    const std::vector<Hole>& Holes() { EnsureBuilt(); return g_holes; }
    const std::vector<Vector3>& Bombs() { EnsureBuilt(); return g_bombs; }
    const std::vector<Spring>& Springs() { EnsureBuilt(); return g_springs; }
    const std::vector<Vector3>& ItemSpots() { EnsureBuilt(); return g_itemSpots; }

    bool IsOverHole(const Vector3& pos, float margin)
    {
        return MapData::IsOverHole(Pgs::V3(pos.x, pos.y, pos.z), margin);
    }

    bool IsOutsideArena(const Vector3& pos, float margin)
    {
        return MapData::IsOutsideArena(Pgs::V3(pos.x, pos.y, pos.z), margin);
    }
}
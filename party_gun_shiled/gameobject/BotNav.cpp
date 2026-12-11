#include "BotNav.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <queue>

namespace
{
    constexpr float kBodyRadius = 0.55f;  // 通れるかを調べる時の体の半径(m。少し余裕を見る)

    // マス目(作った時のマップの大きさを覚えておき、変わったら作り直す)
    struct Grid
    {
        float minX = 0.0f, minZ = 0.0f;  // 左下のマスの角
        int   w = 0, h = 0;              // マスの数(東西・南北)
        std::vector<unsigned char> open; // 通れるか(1=通れる)
        float keyHalf = -1.0f, keyNorth = 0.0f, keySouth = 0.0f, keyScale = 0.0f;  // 作った時のマップの大きさ
    };
    Grid g_grid;

    // その点(足元)が通れるか。マス目を使わずに、柵・落とし穴・壁を直に調べる
    bool WalkableRaw(const Vector3& p)
    {
        // 柵の内側の端から体の半径より外(柵にめり込む・柵の外)
        const float half = MapLayout::InteriorHalfWidth() - kBodyRadius;
        const float north = std::max(MapLayout::InteriorNorthZ(), MapLayout::InteriorSouthZ()) - kBodyRadius;
        const float south = std::min(MapLayout::InteriorNorthZ(), MapLayout::InteriorSouthZ()) + kBodyRadius;
        if (std::fabs(p.x) > half || p.z > north || p.z < south) return false;
        for (const auto& hole : MapLayout::Holes())                    // 落とし穴(ふちから少し離れる)
        {
            const float dx = p.x - hole.center.x;
            const float dz = p.z - hole.center.z;
            if (dx * dx + dz * dz < (hole.radius + 0.7f) * (hole.radius + 0.7f)) return false;
        }
        const Vector3 pushed = MapLayout::PushOutOfBlocks(Vector3(p.x, 0.0f, p.z), kBodyRadius);  // 壁・遮蔽物にめり込むなら押し出される
        const float mx = pushed.x - p.x;
        const float mz = pushed.z - p.z;
        return mx * mx + mz * mz < 0.0004f;
    }

    // マス目を用意する。マップの大きさが前に作った時と同じなら何もしない
    void EnsureGrid()
    {
        const float half = MapLayout::InteriorHalfWidth();
        const float north = MapLayout::InteriorNorthZ();
        const float south = MapLayout::InteriorSouthZ();
        const float scale = MapLayout::Scale();
        if (g_grid.keyHalf == half && g_grid.keyNorth == north && g_grid.keySouth == south && g_grid.keyScale == scale) return;
        g_grid = Grid{};
        g_grid.keyHalf = half; g_grid.keyNorth = north; g_grid.keySouth = south; g_grid.keyScale = scale;
        const float minZ = std::min(north, south);
        const float maxZ = std::max(north, south);
        g_grid.minX = -half;
        g_grid.minZ = minZ;
        g_grid.w = std::max(1, static_cast<int>(std::ceil(2.0f * half / BotNav::kCell)));
        g_grid.h = std::max(1, static_cast<int>(std::ceil((maxZ - minZ) / BotNav::kCell)));
        g_grid.open.assign(static_cast<size_t>(g_grid.w) * g_grid.h, 0);
        for (int z = 0; z < g_grid.h; z++)
        {
            for (int x = 0; x < g_grid.w; x++)
            {
                const Vector3 c(g_grid.minX + (x + 0.5f) * BotNav::kCell, 0.0f, g_grid.minZ + (z + 0.5f) * BotNav::kCell);
                g_grid.open[static_cast<size_t>(z) * g_grid.w + x] = WalkableRaw(c) ? 1 : 0;
            }
        }
    }

    Vector3 CellCenter(int x, int z) { return Vector3(g_grid.minX + (x + 0.5f) * BotNav::kCell, 0.0f, g_grid.minZ + (z + 0.5f) * BotNav::kCell); }
    bool InGrid(int x, int z) { return x >= 0 && z >= 0 && x < g_grid.w && z < g_grid.h; }
    bool Open(int x, int z) { return InGrid(x, z) && g_grid.open[static_cast<size_t>(z) * g_grid.w + x] != 0; }

    // 点を含むマス。そのマスが通れなければ、近くの通れるマス(半径3マスまで)を探す
    bool NearestOpenCell(const Vector3& p, int& outX, int& outZ)
    {
        const int cx = static_cast<int>(std::floor((p.x - g_grid.minX) / BotNav::kCell));
        const int cz = static_cast<int>(std::floor((p.z - g_grid.minZ) / BotNav::kCell));
        float best = FLT_MAX;
        bool found = false;
        for (int r = 0; r <= 3 && !found; r++)
        {
            for (int dz = -r; dz <= r; dz++)
            {
                for (int dx = -r; dx <= r; dx++)
                {
                    if (std::max(std::abs(dx), std::abs(dz)) != r || !Open(cx + dx, cz + dz)) continue;
                    const Vector3 c = CellCenter(cx + dx, cz + dz);
                    const float d = (c.x - p.x) * (c.x - p.x) + (c.z - p.z) * (c.z - p.z);
                    if (d < best) { best = d; outX = cx + dx; outZ = cz + dz; found = true; }
                }
            }
        }
        return found;
    }
}

bool BotNav::Walkable(const Vector3& pos)
{
    EnsureGrid();
    return WalkableRaw(pos);
}

std::vector<Vector3> BotNav::FindPath(const Vector3& from, const Vector3& to)
{
    EnsureGrid();
    std::vector<Vector3> path;
    int sx, sz, gx, gz;
    if (!NearestOpenCell(from, sx, sz) || !NearestOpenCell(to, gx, gz)) return path;

    // A*: 8方向(斜めは、角をかすめないよう両隣のマスが通れる時だけ)。点 = ここまでの距離 + ゴールまでのまっすぐの距離(どちらもマスの数)
    const int n = g_grid.w * g_grid.h;
    std::vector<float> cost(static_cast<size_t>(n), FLT_MAX);
    std::vector<int> from_(static_cast<size_t>(n), -1);
    using Node = std::pair<float, int>;  // (点, マスの番号)
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> open;
    const int start = sz * g_grid.w + sx;
    const int goal = gz * g_grid.w + gx;
    auto heuristic = [&](int x, int z) { const float dx = static_cast<float>(x - gx), dz = static_cast<float>(z - gz); return std::sqrt(dx * dx + dz * dz); };
    cost[start] = 0.0f;
    open.push({ heuristic(sx, sz), start });
    int expanded = 0;
    while (!open.empty())
    {
        const auto [f, cur] = open.top();
        open.pop();
        if (cur == goal) break;
        if (++expanded > 20000) return path;  // 念のため(マップ全体でも数千マス)
        const int cx = cur % g_grid.w;
        const int cz = cur / g_grid.w;
        if (f - heuristic(cx, cz) > cost[cur] + 0.001f) continue;  // 古い候補
        for (int dz = -1; dz <= 1; dz++)
        {
            for (int dx = -1; dx <= 1; dx++)
            {
                if (dx == 0 && dz == 0) continue;
                const int nx = cx + dx, nz = cz + dz;
                if (!Open(nx, nz)) continue;
                if (dx != 0 && dz != 0 && (!Open(cx + dx, cz) || !Open(cx, cz + dz))) continue;  // 壁の角をかすめない
                const int next = nz * g_grid.w + nx;
                const float c = cost[cur] + ((dx != 0 && dz != 0) ? 1.4142f : 1.0f);
                if (c >= cost[next]) continue;
                cost[next] = c;
                from_[next] = cur;
                open.push({ c + heuristic(nx, nz), next });
            }
        }
    }
    if (cost[goal] == FLT_MAX) return path;
    for (int c = goal; c != -1; c = from_[c]) path.push_back(CellCenter(c % g_grid.w, c / g_grid.w));
    std::reverse(path.begin(), path.end());
    path.back() = Vector3(to.x, 0.0f, to.z);  // 最後は行きたい所そのもの
    return path;
}

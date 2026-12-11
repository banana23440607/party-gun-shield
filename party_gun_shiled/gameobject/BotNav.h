#pragma once
#include <vector>
#include "../system/GameSystems/MapLayout.h"

// デモBotの道さがし。
// 「行きたい所へまっすぐ向かい、壁があれば左右に角度を振ってよける」だけでは、
// 壁の向こうの目的地(遮蔽物の裏・拠点の反対側・壁の陰に隠れた相手)へは、壁に沿って行ったり来たりして詰まる。
// そこで、マップを細かいマス目に分けて通れるマスを調べておき、A*(エースター)で回り込む道を探す。
//
// 使い方: FindPath(今いる所, 行きたい所) で、通る点の並び(最初は今いる所の近く、最後は行きたい所)をもらう。
// マス目はマップの大きさ(倍率・人数で変わる)が変わった時だけ作り直す
namespace BotNav
{
    constexpr float kCell = 0.75f;  // マスの一辺(m)

    // from から to までの道(通る点の並び)。道が無い・from か to が壁の中でどうしても通れない時は空
    std::vector<Vector3> FindPath(const Vector3& from, const Vector3& to);

    // その点(足元)が、体の幅を見込んで通れる所か(壁・遮蔽物・落とし穴・柵の外でない)
    bool Walkable(const Vector3& pos);
}

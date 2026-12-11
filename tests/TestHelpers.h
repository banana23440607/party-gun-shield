#pragma once
#include <vector>
#include "../shared/MapData.h"
#include "../shared/Referee.h"

// テストどうしで使い回す部品。
// マップの大きさ・拠点の人数補正は本体では「今の値」を1つだけ持つ(グローバル)ので、
// どのテストも最初に UseMap で決め直し、前に動いたテストの影響を受けないようにする
namespace PgsTest
{
    // マップの大きさを決め直す(拠点の人数補正も切る)。小(倍率1)を使うと、座標を MapData.cpp の数字のまま書ける
    inline void UseMap(MapData::MapSize size = MapData::MapSize::Small)
    {
        MapData::SetBaseRadiusPlayers(0);
        MapData::SetSize(size);
    }

    // 審判の時間を、seconds 秒だけ 1/60 秒ずつ進める(Tick は1回に0.25秒までしか進めないので、細かく呼ぶ)。
    // now は進めた後の時刻になる。出た合図は events の後ろへ足す
    inline void RunReferee(Pgs::Referee& ref, double& now, double seconds, std::vector<Pgs::RefEvent>& events)
    {
        const double end = now + seconds;
        while (now < end - 1e-9)
        {
            now += 1.0 / 60.0;
            ref.Tick(now);
            for (const auto& e : ref.TakeEvents()) events.push_back(e);
        }
    }

    // 合図の中から、種類と宛先が合う最初の物を探す(無ければ nullptr)。targetId が -999 なら宛先は見ない
    inline const Pgs::RefEvent* FindEvent(const std::vector<Pgs::RefEvent>& events, int type, int targetId = -999)
    {
        for (const auto& e : events)
        {
            if (e.type == type && (targetId == -999 || e.targetId == targetId)) return &e;
        }
        return nullptr;
    }

    // 審判に渡すプレイヤーを作る(足元・陣営・体の向き。ほかは既定のまま)
    inline Pgs::RefPlayer MakePlayer(const Pgs::V3& pos, int team, float rotY = 0.0f)
    {
        Pgs::RefPlayer p;
        p.pos = pos;
        p.team = team;
        p.rotY = rotY;
        return p;
    }
}

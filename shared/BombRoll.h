#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "PgsMath.h"
#include "MapData.h"
#include "BalanceConfig.h"

// 爆弾積み木を転がす計算。サーバーの審判(試合)と、ゲーム(練習・審判なしの試合・試合中の見た目)で同じ式を使う。
// 爆弾積み木は床の上をすべるように転がり、壁・遮蔽物で跳ね返り、だんだん遅くなって止まる。落とし穴や場外へ出たら「落ちた」と返す。
// DirectX に頼らない型(Pgs::V3)だけで書き、Linux のサーバーでもビルドする。ヘッダーだけで完結させている(ビルドの設定を増やさない)
//
// 人と爆弾積み木・爆弾積み木どうしの「触れているか」は、真ん中どうしの距離ではなく、上から見た箱どうしの重なりで見る
// (距離で見ると、角と角で当たった時に「触れていない」となり、人は箱に止められるのに爆弾積み木は押されず、足踏みしてしまう)。
// 転がった向き(angle)は、見た目と当たりの箱の両方の向きにそのまま使う
namespace Pgs::BombRoll
{
    // 爆弾積み木1つの、転がりに使う状態。審判(Referee::BombState)とゲームの両方が持つ
    struct Body
    {
        V3    pos;            // 足元の真ん中(m。y=0)
        V3    vel;            // 水平の速さ(m/秒。y は使わない)
        float angle = 0.0f;   // 縦の軸まわりの向き(ラジアン)。転がった道のりの分だけ回る。見た目と当たりの箱の向き
    };

    constexpr float kHalf = MapData::kBombSize * 0.5f;  // 爆弾積み木の半分の大きさ(m)
    constexpr float kStopSpeed = 0.05f;                 // これより遅くなったら止める(m/秒)
    constexpr float kTouchMargin = 0.12f;               // 人と爆弾積み木の箱が、これだけ(m)離れていても「触れている」と見る(人は箱に止められて、ちょうど触れる所で止まるため)

    // 置き場所の番号ごとの、最初の向き(ラジアン)。番号ごとに 0.35 ずつ回して、手で並べた感じを出す
    inline float HomeAngle(size_t index) { return 0.35f * static_cast<float>(index); }

    // 上から見た、回った箱(真ん中・半分の幅と奥行・向き。単位は m とラジアン)
    struct Box2
    {
        float x = 0.0f, z = 0.0f;    // 真ん中
        float hx = 0.0f, hz = 0.0f;  // 半分の幅(横)と奥行
        float angle = 0.0f;          // 縦の軸まわりの向き(当たり判定の箱と同じ回し方)
    };

    // 箱の横と奥の向き(世界の座標で)。審判の当たり判定(lx = x*cos - z*sin, lz = x*sin + z*cos)と同じ回し方
    inline void BoxAxes(const Box2& b, float axes[2][2])
    {
        const float cs = std::cos(b.angle), sn = std::sin(b.angle);
        axes[0][0] = cs;  axes[0][1] = -sn;  // 横
        axes[1][0] = sn;  axes[1][1] = cs;   // 奥
    }

    // 2つの箱が重なっているか(margin だけ大きく見る)。分離軸の考え方で見る: 2つの箱の辺の向き4つのどれかへ映した時に
    // 影が離れていれば、重なっていない。全部の向きで重なっていれば、重なりが一番浅い向きへ押し出せばよい。
    // 重なっていれば、b を a から押し出す向き(pushDir、長さ1)と、重なりの深さ(depth、m)を返す
    inline bool BoxesOverlap(const Box2& a, const Box2& b, float margin, V3& pushDir, float& depth)
    {
        float axA[2][2], axB[2][2];
        BoxAxes(a, axA);
        BoxAxes(b, axB);
        const float* axes[4] = { axA[0], axA[1], axB[0], axB[1] };
        const float dx = b.x - a.x, dz = b.z - a.z;  // a の真ん中から b の真ん中へ
        float best = 1e9f;
        float bestX = 0.0f, bestZ = 0.0f;
        for (const float* ax : axes)
        {
            // それぞれの箱をこの向きへ映した時の、半分の長さ
            const float ra = a.hx * std::fabs(axA[0][0] * ax[0] + axA[0][1] * ax[1]) + a.hz * std::fabs(axA[1][0] * ax[0] + axA[1][1] * ax[1]);
            const float rb = b.hx * std::fabs(axB[0][0] * ax[0] + axB[0][1] * ax[1]) + b.hz * std::fabs(axB[1][0] * ax[0] + axB[1][1] * ax[1]);
            const float dist = dx * ax[0] + dz * ax[1];
            const float overlap = ra + rb + margin - std::fabs(dist);
            if (overlap <= 0.0f) return false;  // この向きで離れている
            if (overlap < best)
            {
                best = overlap;
                const float s = (dist >= 0.0f) ? 1.0f : -1.0f;  // a → b の向きにそろえる
                bestX = ax[0] * s;
                bestZ = ax[1] * s;
            }
        }
        pushDir = V3(bestX, 0.0f, bestZ);
        depth = best;
        return true;
    }

    // 爆弾積み木の、上から見た箱
    inline Box2 BombBox(const Body& b)
    {
        Box2 box;
        box.x = b.pos.x; box.z = b.pos.z;
        box.hx = kHalf; box.hz = kHalf;
        box.angle = b.angle;
        return box;
    }

    // 人の、上から見た箱(真ん中は足元 foot。体でいちばん太い頭の箱の幅と奥行。scale=体の大きさの倍率で、ジャンボの間は大きい)
    inline Box2 PlayerBox(const V3& foot, float rotY, float scale)
    {
        Box2 box;
        box.x = foot.x; box.z = foot.z;
        box.hx = BalanceConfig::playerWidth * 0.5f * scale;
        box.hz = BalanceConfig::playerDepth * 0.5f * scale;
        box.angle = rotY;
        return box;
    }

    // 転がっているか(水平の速さが kStopSpeed より大きいか)
    inline bool IsRolling(const Body& b)
    {
        return b.vel.x * b.vel.x + b.vel.z * b.vel.z > kStopSpeed * kStopSpeed;
    }

    // 足元が pos の爆弾積み木が、壁・遮蔽物の箱にめり込むか(地面は見ない)。爆弾積み木を球とみなし、箱の中で一番近い点との距離で見る
    inline bool HitsBlocks(const V3& pos)
    {
        const V3 c(pos.x, kHalf, pos.z);   // 球の真ん中
        const float r = kHalf * 0.92f;     // 角が少し丸い積み木なので、ぴったりより少し小さく見る
        for (const auto& blk : MapData::Blocks())
        {
            const float qx = c.x - std::clamp(c.x, blk.center.x - blk.size.x * 0.5f, blk.center.x + blk.size.x * 0.5f);
            const float qy = c.y - std::clamp(c.y, blk.center.y - blk.size.y * 0.5f, blk.center.y + blk.size.y * 0.5f);
            const float qz = c.z - std::clamp(c.z, blk.center.z - blk.size.z * 0.5f, blk.center.z + blk.size.z * 0.5f);
            if (qx * qx + qy * qy + qz * qz <= r * r) return true;
        }
        return false;
    }

    // 水平の向き dirFlat へ、speed(m/秒)の速さで転がす。向きは dirFlat に変わり、速さは speed と今の速さの大きい方
    // (今より遅い押しで、転がっている物を遅くしないため)
    inline void Kick(Body& b, const V3& dirFlat, float speed)
    {
        V3 d(dirFlat.x, 0.0f, dirFlat.z);
        const float len = std::sqrt(d.x * d.x + d.z * d.z);
        if (len < 1e-4f) return;
        d = V3(d.x / len, 0.0f, d.z / len);
        const float now = std::sqrt(b.vel.x * b.vel.x + b.vel.z * b.vel.z);  // 今の速さ
        const float s = std::max(speed, now);
        b.vel = V3(d.x * s, 0.0f, d.z * s);
    }

    // dt 秒だけ転がす。落とし穴・場外へ出たら true(呼んだ側が、消す・爆発させる)。審判は1刻みごと、ゲームは毎フレーム呼ぶ
    inline bool Step(Body& b, float dt)
    {
        if (!IsRolling(b))
        {
            b.vel = V3(0.0f, 0.0f, 0.0f);
            return false;
        }
        const float beforeX = b.pos.x, beforeZ = b.pos.z;
        // X と Z を別々に動かし、壁にめり込む向きの速さだけ逆にして bombWallBounce の割合に弱める(角に当たっても止まらず、すべるように曲がる)
        const V3 tryX(b.pos.x + b.vel.x * dt, 0.0f, b.pos.z);
        if (HitsBlocks(tryX)) b.vel.x = -b.vel.x * BalanceConfig::bombWallBounce;
        else b.pos.x = tryX.x;
        const V3 tryZ(b.pos.x, 0.0f, b.pos.z + b.vel.z * dt);
        if (HitsBlocks(tryZ)) b.vel.z = -b.vel.z * BalanceConfig::bombWallBounce;
        else b.pos.z = tryZ.z;

        // 転がった道のりの分だけ回す(道のり ÷ 半分の大きさ × 0.5 ラジアン。見た目で転がって見える程度の量)。
        // この向きがそのまま当たりの箱の向きになるので、止まった時に向きを直さない
        const float moved = std::sqrt((b.pos.x - beforeX) * (b.pos.x - beforeX) + (b.pos.z - beforeZ) * (b.pos.z - beforeZ));
        b.angle += moved / kHalf * 0.5f;

        // だんだん遅くなる: 速さを1秒に bombRollFriction(m/秒)ずつ同じ量で減らす(向きは変えない)。
        // 速さ v₀ で転がり始めると、止まるまでに v₀² / (2 × bombRollFriction) m 進む
        const float speed = std::sqrt(b.vel.x * b.vel.x + b.vel.z * b.vel.z);
        const float slowed = std::max(0.0f, speed - BalanceConfig::bombRollFriction * dt);
        if (slowed < kStopSpeed) b.vel = V3(0.0f, 0.0f, 0.0f);
        else b.vel = V3(b.vel.x * (slowed / speed), 0.0f, b.vel.z * (slowed / speed));

        return MapData::IsOverHole(b.pos, 0.0f) || MapData::IsOutsideArena(b.pos, 0.0f);
    }

    // 爆弾積み木どうしが重ならないようにする。全部の組を見て、重なった2つを半分ずつ押し離し、ぶつかった向きの速さの差の85%を交換する
    // (転がってきた物が止まっている物に当たると、止まっていた方が押されて転がり出す)。
    // 押し離した先が壁にめり込むなら、その爆弾積み木は動かさない。どれかが重なっていたら true
    inline bool SeparatePairs(std::vector<Body*>& bodies)
    {
        bool changed = false;
        for (size_t i = 0; i < bodies.size(); i++)
        {
            for (size_t j = i + 1; j < bodies.size(); j++)
            {
                Body& a = *bodies[i];
                Body& b = *bodies[j];
                V3 n;          // a から b を押し出す向き
                float depth;   // 重なりの深さ
                if (!BoxesOverlap(BombBox(a), BombBox(b), 0.0f, n, depth)) continue;
                // 半分ずつ押し離す(壁にめり込む側は動かさず、もう片方を全部動かす)
                const V3 aTo(a.pos.x - n.x * depth * 0.5f, 0.0f, a.pos.z - n.z * depth * 0.5f);
                const V3 bTo(b.pos.x + n.x * depth * 0.5f, 0.0f, b.pos.z + n.z * depth * 0.5f);
                const bool aStuck = HitsBlocks(aTo);
                const bool bStuck = HitsBlocks(bTo);
                if (!aStuck && !bStuck) { a.pos = aTo; b.pos = bTo; }
                else if (!bStuck) b.pos = V3(b.pos.x + n.x * depth, 0.0f, b.pos.z + n.z * depth);
                else if (!aStuck) a.pos = V3(a.pos.x - n.x * depth, 0.0f, a.pos.z - n.z * depth);
                // ぶつかった向き(n)の速さの成分 va・vb の差の kKeep 倍だけを交換する
                // (kKeep=1 なら同じ重さの玉どうしがまっすぐ当たった時と同じく完全に入れ替わる。0.85 なら、止まっている物に当てた時、当てた側に元の速さが 15% 残り、85% が相手へ渡る)
                const float va = a.vel.x * n.x + a.vel.z * n.z;
                const float vb = b.vel.x * n.x + b.vel.z * n.z;
                if (va - vb > 0.0f)  // 近づいている時だけ
                {
                    constexpr float kKeep = 0.85f;  // 速さの差のうち交換する割合(1=完全に入れ替わる)
                    const float dva = (vb - va) * kKeep;
                    const float dvb = (va - vb) * kKeep;
                    a.vel = V3(a.vel.x + n.x * dva, 0.0f, a.vel.z + n.z * dva);
                    b.vel = V3(b.vel.x + n.x * dvb, 0.0f, b.vel.z + n.z * dvb);
                }
                changed = true;
            }
        }
        return changed;
    }

    // 足元 foot・向き rotY(ラジアン)・体の大きさの倍率 scale の人が、爆弾積み木に体で触れているか(触れていれば、押す向き pushDir を返す)。
    // 上から見た箱どうしで見る(角と角で当たっても触れていると分かる)。足元が爆弾積み木の高さの 8 割より上なら(乗っている・飛び越えている)触れていない
    inline bool BodyTouches(const Body& b, const V3& foot, float rotY, float scale, V3& pushDir)
    {
        if (foot.y > MapData::kBombSize * 0.8f) return false;
        float depth;
        if (!BoxesOverlap(PlayerBox(foot, rotY, scale), BombBox(b), kTouchMargin, pushDir, depth)) return false;
        return true;
    }
}

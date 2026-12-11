#include "DemoBotController.h"
#include "../system/GameSystems/MapLayout.h"
#include "../../shared/BalanceConfig.h"
#include "BotNav.h"  // 道さがし(壁の向こうへ回り込む)
#include <algorithm>
#include <cfloat>
#include <cmath>
#include "../system/Core/Random.h"  // ゲームの乱数

namespace
{
    constexpr float kWaypointReach = 0.9f;   // 経由地点にこの距離まで近づいたら到着扱い(m)
    constexpr float kDashChance = 0.5f;      // 攻め: 経由地点を1つ進むごとに、次の区間をダッシュで移動する確率
    constexpr float kPeekOffset = 1.2f;      // 攻め: 遮蔽物の裏から左右へ顔を出す幅(m)
    constexpr float kPostPatrol = 1.5f;      // 守り: 持ち場の左右を行き来する幅(m)
    constexpr float kStopDistance = 1.8f;    // 守り: 詰め寄る時、相手の手前で止まる距離(m)
    constexpr float kRaiseShieldDist = 8.0f; // 守り: 詰め寄る相手がこの距離まで来たら、走るのをやめて相手へ向く(wantAim。それより遠い間は走って詰める)(m)
    constexpr float kProgressCheck = 1.2f;   // 詰まり判定の間隔(秒)
    constexpr float kProgressMin = 0.4f;     // その間にこれだけ動けていなければ詰まっている(m)
    constexpr float kSidestepTime = 0.6f;    // 詰まった時に横へ避ける時間(秒)
    constexpr float kFireAlignDeg = 1.5f;    // 狙いとの差がこの角度以内になったら撃つ(度)
    // 狙い始めてからこの秒数たつまでは撃たない。右クリックで覗く「構え」があった頃は、カメラが寄りきるまで(1/8秒)撃てなかった。
    // その撃ち始めの間合いを変えず、Botの強さを保つため、Botの中で数えている
    constexpr float kAimRaiseTime = 0.125f;
    constexpr float kBodyClearance = 0.5f;   // まっすぐ進めるかを調べる時に、壁を膨らませる幅(体の幅の半分くらい)(m)
    constexpr float kSteerProbe = 2.0f;      // 進む方向のこの距離先までに壁があれば、向きを曲げて避ける(m)

    // 角度(ラジアン)を -π〜π に収める
    float WrapAngle(float a)
    {
        while (a > DirectX::XM_PI) a -= DirectX::XM_2PI;
        while (a < -DirectX::XM_PI) a += DirectX::XM_2PI;
        return a;
    }

    // 水平の向き(yaw=0で+Z、Player・カメラと同じCreateFromYawPitchRollの向き)
    float YawOf(const Vector3& dir) { return atan2f(dir.x, dir.z); }

    // 2点の水平の距離(m。高さは見ない)
    float DistXZ(const Vector3& a, const Vector3& b)
    {
        const float dx = a.x - b.x;
        const float dz = a.z - b.z;
        return std::sqrt(dx * dx + dz * dz);
    }

    Vector3 Flat(const Vector3& v) { return Vector3(v.x, 0.0f, v.z); }  // 高さを0にした向き
}

// 強さの調整値(このウィンドウのBotで1つ)
DemoBotController::Tuning& DemoBotController::GetTuning()
{
    static Tuning tuning;
    return tuning;
}

// このフレームの様子を受け取る(DemoBotController.h を見る)
void DemoBotController::SetFrame(bool active, const SelfInfo& self, std::vector<OtherInfo> others, std::vector<ShotInfo> enemyShots)
{
    m_active = active;
    m_self = self;
    m_others = std::move(others);
    m_shots = std::move(enemyShots);
    if (!active)
    {
        m_needsReset = true;  // 次に動ける状態になった時(試合開始・練習に入った・復活)に行動を選び直す
    }
}

// 今の状態の名前(F1の「デモ」タブに出す)
const char* DemoBotController::StateName() const
{
    if (!m_active) return "待機";
    switch (m_state)
    {
    case State::Advance:   return "前進";
    case State::HoldCover: return "遮蔽物で待機";
    case State::Capture:   return "制圧";
    case State::GuardPost: return "持ち場";
    case State::Intercept: return "迎撃";
    case State::HoldBase:  return "拠点を守る";
    case State::Rally:     return "せーの待ち";
    }
    return "";
}

// 出現・復活して動ける様になった最初のフレームに、陣営に応じて最初の行動を選ぶ
void DemoBotController::ResetForSpawn()
{
    m_lives++;
    m_target = -1;
    m_guardHold = 0.0f;
    m_guardReact = -1.0f;
    m_stuckCount = 0;
    m_sidestepTimer = 0.0f;
    m_progressAnchor = m_self.pos;
    m_progressTimer = 0.0f;
    m_fireTimer = Random::Float01() * 0.5f;
    m_hasFacePoint = false;
    m_pushed = false;    // 復活したら、また拠点の手前で仲間を待ってから突入する
    m_pushTimer = 0.0f;
    m_yawVel = m_pitchVel = 0.0f;  // なめらかに回す・歩くための値も最初から
    m_faceDir = m_moveDir = Vector3::Zero;
    m_navPath.clear();
    m_navTimer = 0.0f;

    if (m_self.team == PlayerTeam::Gun)
    {
        // 復活のたびにルートを変える(同じ陣営の人とも散らばるよう、スポーン枠の番号もずらす)。
        // ただし今いる場所からまっすぐ行けないルートは避ける
        SelectRoute((m_self.spawnSlot + m_lives) % MapLayout::kAttackRouteCount);
        m_state = State::Advance;
        m_dashSegment = (Random::Float01() < kDashChance);
    }
    else
    {
        m_state = State::GuardPost;
    }
}

// 道さがし: goal へまっすぐ行ければその向き、行けなければ BotNav で回り込む道を探し、
// 道の上の「今いる所からまっすぐ行ける一番先の点」へ向かう(マス目のカクカクした道をそのままたどらず、なめらかに曲がる)。
// 返す長さは goal までの距離(呼ぶ側が「着いたか」を長さで見ているので、まっすぐの向きを返す時と同じにそろえる)。
// 道は、行き先が1.5m以上動いた時か0.6秒ごとに探し直す
Vector3 DemoBotController::NavToward(const Vector3& goal)
{
    const Vector3 straight = Flat(goal - m_self.pos);
    const float dist = straight.Length();
    if (dist < 0.05f || PathClear(m_self.pos, goal))
    {
        m_navPath.clear();
        return straight;
    }
    if (m_navPath.empty() || m_navTimer <= 0.0f || DistXZ(goal, m_navGoal) > 1.5f)
    {
        m_navPath = BotNav::FindPath(m_self.pos, goal);
        m_navGoal = goal;
        m_navIndex = 0;
        m_navTimer = 0.6f;
    }
    if (m_navPath.empty()) return straight;  // 道が見つからない時はまっすぐの向き(壁よけと詰まり対策に任せる)
    // 今いる所からまっすぐ行ける一番先の点(先の12点まで見る)
    const int last = static_cast<int>(m_navPath.size()) - 1;
    int pick = std::min(m_navIndex, last);
    for (int i = std::min(last, m_navIndex + 12); i > m_navIndex; i--)
    {
        if (PathClear(m_self.pos, m_navPath[i])) { pick = i; break; }
    }
    m_navIndex = pick;
    Vector3 dir = Flat(m_navPath[pick] - m_self.pos);
    if (dir.LengthSquared() < 0.01f && pick < last) dir = Flat(m_navPath[pick + 1] - m_self.pos);
    if (dir.LengthSquared() < 0.0001f) return straight;
    dir.Normalize();
    return dir * dist;
}

bool DemoBotController::PathClear(const Vector3& from, const Vector3& to) const
{
    // 壁の各面を体の半分くらい膨らませて、膝の高さで線を引く(細い隙間や壁の角をかすめる道は通れないとみなす)
    const Vector3 a(from.x, 0.5f, from.z);
    const Vector3 b(to.x, 0.5f, to.z);
    return MapLayout::FirstHitFraction(a, b, kBodyClearance) >= 1.0f;
}

void DemoBotController::SelectRoute(int preferredRoute)
{
    const Vector3 base = MapLayout::BaseCenter();
    // 好みのルートから順に、今いる場所からまっすぐ行ける一番近い経由地点を探す
    for (int k = 0; k < MapLayout::kAttackRouteCount; k++)
    {
        const int r = (preferredRoute + k) % MapLayout::kAttackRouteCount;
        const auto& route = MapLayout::AttackRoute(r);
        int nearest = -1;
        float nearestDist = FLT_MAX;
        for (int i = 0; i < static_cast<int>(route.size()); i++)
        {
            const float d = DistXZ(route[i].pos, m_self.pos);
            if (d < nearestDist && PathClear(m_self.pos, route[i].pos))
            {
                nearestDist = d;
                nearest = i;
            }
        }
        if (nearest < 0) continue;

        // その地点が自分より後ろ(拠点から遠い)で、次の地点へもまっすぐ行けるなら、戻らずに次へ向かう
        if (nearest + 1 < static_cast<int>(route.size())
            && DistXZ(route[nearest].pos, base) > DistXZ(m_self.pos, base)
            && PathClear(m_self.pos, route[nearest + 1].pos))
        {
            nearest++;
        }
        m_route = r;
        m_waypoint = nearest;
        return;
    }

    // どのルートにもまっすぐ行けない(壁の裏に押し込まれた等)時は、好みのルートの一番近い地点へ向かい、壁は避けながら進む
    m_route = preferredRoute;
    const auto& route = MapLayout::AttackRoute(m_route);
    float nearestDist = FLT_MAX;
    m_waypoint = 0;
    for (int i = 0; i < static_cast<int>(route.size()); i++)
    {
        const float d = DistXZ(route[i].pos, m_self.pos);
        if (d < nearestDist) { nearestDist = d; m_waypoint = i; }
    }
}

Vector3 DemoBotController::SteerAroundWalls(const Vector3& wish)
{
    const Vector3 flat = Flat(wish);
    const float len = flat.Length();
    if (len < 0.2f)
    {
        return wish;
    }
    const Vector3 dir = flat / len;
    if (PathClear(m_self.pos, m_self.pos + dir * kSteerProbe))
    {
        return wish;
    }

    // 前回うまくいった側から、30度ずつ角度を振って通れる向きを探す
    for (float deg : { 30.0f, 60.0f, 90.0f, 120.0f })
    {
        for (float sign : { m_steerSign, -m_steerSign })
        {
            const float a = DirectX::XMConvertToRadians(deg) * sign;
            const Vector3 d(dir.x * cosf(a) + dir.z * sinf(a), 0.0f, -dir.x * sinf(a) + dir.z * cosf(a));
            if (PathClear(m_self.pos, m_self.pos + d * kSteerProbe))
            {
                m_steerSign = sign;
                return d * len;
            }
        }
    }
    return wish;  // どこも塞がっている時はそのまま(詰まり対策に任せる)
}

Vector3 DemoBotController::AvoidHoles(const Vector3& wish) const
{
    // 進みたい向きの少し先が落とし穴なら、穴の中心から離れる向きへ曲げる(穴のふちを回り込む)
    const Vector3 flat = Flat(wish);
    const float len = flat.Length();
    if (len < 0.2f) return wish;
    const Vector3 ahead = m_self.pos + flat / len * 1.6f;  // 1.6m先を見る
    for (const auto& hole : MapLayout::Holes())
    {
        Vector3 away(ahead.x - hole.center.x, 0.0f, ahead.z - hole.center.z);  // 穴の中心から先の点への向き
        const float d = away.Length();
        const float keep = hole.radius + 1.0f;  // 穴のふちから1m離れる
        if (d >= keep) continue;
        if (d < 0.01f) away = Vector3(-flat.z, 0.0f, flat.x); else away = away / d;
        // 進みたい向きから、穴へ向かう成分を消して、離れる向きを足す
        Vector3 out = flat - away * std::min(0.0f, flat.Dot(away)) + away * (len * (1.0f - d / keep));
        if (out.LengthSquared() < 0.0001f) return wish;
        out.Normalize();
        return out * len;
    }
    return wish;
}

float DemoBotController::LobPitch(const Vector3& targetFoot) const
{
    // 曲射の弾(狙った向きにarcSpeed、上へarcLift、重力arcGravity)が、銃口から撃ってtargetFootの高さに落ちる距離を、
    // 上下の向きを少しずつ変えて求め、敵までの距離に一番近い向きを選ぶ(弾は目線ではなく銃口から出るので、銃口から求める)
    const float want = DistXZ(targetFoot, m_self.muzzle);  // 敵までの水平の距離
    const float h = m_self.muzzle.y - targetFoot.y;         // 銃口から敵の足元までの高さ
    const float g = std::max(0.1f, BalanceConfig::arcGravity);
    float best = 0.0f;
    float bestErr = FLT_MAX;
    for (int i = 0; i <= 40; i++)
    {
        const float pitch = m_self.pitchMin + (m_self.pitchMax - m_self.pitchMin) * static_cast<float>(i) / 40.0f;
        const float vh = BalanceConfig::arcSpeed * std::cos(pitch);                          // 水平の速さ
        const float vy = -BalanceConfig::arcSpeed * std::sin(pitch) + BalanceConfig::arcLift;  // 上向きの速さ(pitchはプラスで見下ろし)
        const float disc = vy * vy + 2.0f * g * h;
        if (disc < 0.0f) continue;
        const float t = (vy + std::sqrt(disc)) / g;  // 落ちるまでの時間
        const float err = std::fabs(vh * t - want);
        if (err < bestErr) { bestErr = err; best = pitch; }
    }
    return best;
}

bool DemoBotController::FindIncomingBlast(Vector3& landing, Vector3& from, float& timeToLand) const
{
    // 敵の曲射の弾が、今の速さと重さ(arcGravity)のまま飛んだら、自分の足元の高さのどこに落ちるかを求める。
    // 落ちる所が爆発の届く距離(半径+少しの余裕)なら、危ない弾として返す(一番早く落ちる物)
    const float g = std::max(0.1f, BalanceConfig::arcGravity);
    const float danger = BalanceConfig::arcBlastRadius + 0.8f;  // これより近くに落ちたら巻き込まれる
    bool found = false;
    float soonest = FLT_MAX;
    for (const auto& shot : m_shots)
    {
        if (!shot.arc) continue;
        const float h = shot.pos.y - m_self.pos.y;  // 弾の、自分の足元からの高さ
        const float disc = shot.vel.y * shot.vel.y + 2.0f * g * h;
        if (disc < 0.0f) continue;
        const float t = (shot.vel.y + std::sqrt(disc)) / g;  // 落ちるまでの秒
        if (t < 0.0f || t > 3.0f) continue;
        const Vector3 at(shot.pos.x + shot.vel.x * t, m_self.pos.y, shot.pos.z + shot.vel.z * t);
        if (DistXZ(at, m_self.pos) > danger) continue;
        if (t < soonest) { soonest = t; landing = at; from = shot.pos; found = true; }
    }
    timeToLand = soonest;
    return found;
}

bool DemoBotController::CanSee(const Vector3& from, const Vector3& to) const
{
    return MapLayout::FirstHitFraction(from, to, 0.0f) >= 1.0f;
}

int DemoBotController::PickTarget(float range) const
{
    // 見えている敵の中から、点の一番低い(=狙いたい)敵を選ぶ。点 = 距離 − %の分 − 落とせる場所にいる分 − 今狙っている分
    const Tuning& tu = GetTuning();
    int best = -1;
    float bestScore = FLT_MAX;
    for (int i = 0; i < static_cast<int>(m_others.size()); i++)
    {
        const OtherInfo& o = m_others[i];
        if (o.team == m_self.team || o.team == PlayerTeam::Neutral) continue;
        const float d = DistXZ(o.pos, m_self.pos);
        if (d >= range || !CanSee(m_self.eye, o.center)) continue;
        float score = d;
        score -= std::min(o.knockPct, 150.0f) / 150.0f * 5.0f;  // %が高いほど(150%で5m分)優先する。あと一押しで落ちる
        Vector3 drop;
        if (o.knockPct >= tu.finisherPct * 0.7f && RingOutPoint(o.pos, drop)) score -= 4.0f;  // 穴や柵のそばにいれば、さらに優先
        if (m_target >= 0 && DistXZ(o.pos, m_targetPos) < 2.5f) score -= 2.0f;  // 狙いをころころ変えないよう、今の相手を少し優先
        if (score < bestScore) { bestScore = score; best = i; }
    }
    return best;
}

bool DemoBotController::RingOutPoint(const Vector3& enemyPos, Vector3& drop) const
{
    const float reach = GetTuning().ringOutReach;
    float bestGap = reach;  // 敵から落ちる所(穴のふち・柵)までの距離
    bool found = false;
    for (const auto& hole : MapLayout::Holes())
    {
        const float gap = DistXZ(enemyPos, hole.center) - hole.radius;
        if (gap < bestGap) { bestGap = gap; drop = hole.center; found = true; }
    }
    // 外周の柵(東西と南北)。柵の上の、敵から一番近い点
    const float half = MapLayout::InteriorHalfWidth();
    const Vector3 fences[4] = {
        Vector3(-half, 0.0f, enemyPos.z), Vector3(half, 0.0f, enemyPos.z),
        Vector3(enemyPos.x, 0.0f, MapLayout::InteriorNorthZ()), Vector3(enemyPos.x, 0.0f, MapLayout::InteriorSouthZ()) };
    for (const Vector3& f : fences)
    {
        const float gap = DistXZ(enemyPos, f);
        if (gap < bestGap) { bestGap = gap; drop = f; found = true; }
    }
    return found;
}

bool DemoBotController::AlliesGathered() const
{
    // 仲間の攻め手のうち、拠点へ向かってきている人(拠点から遠すぎない人)が、みんな拠点の手前の輪か拠点の中にいるか
    const float scale = MapLayout::Scale();
    const Vector3 base = MapLayout::BaseCenter();
    const float ring = MapLayout::BaseRadius() + GetTuning().rallyRing * scale + 2.0f;  // ここまでに来ていれば「そろった」
    const float coming = ring + 18.0f * scale;                                        // これより遠い仲間は、待っていると遅すぎるので待たない
    for (const auto& o : m_others)
    {
        if (o.team != m_self.team) continue;
        const float d = DistXZ(o.pos, base);
        if (d > ring && d < coming) return false;  // まだ向かっている途中の仲間がいる
    }
    return true;
}

// 銃の陣営の考え。状態ごとの関数に分けてあり、部品はこの下に同じ順で並ぶ
Vector3 DemoBotController::UpdateGun(float dt, int target, bool& wantAim, bool& wantDash)
{
    const bool canShoot = (target >= 0) && !m_self.reloading;
    const Vector3 base = MapLayout::BaseCenter();
    const float baseDist = DistXZ(m_self.pos, base);  // 拠点の真ん中までの距離
    m_pushTimer = std::max(0.0f, m_pushTimer - dt);

    switch (m_state)
    {
    case State::Advance:   return GunAdvance(target, canShoot, baseDist, wantAim, wantDash);  // ルートに沿って前進
    case State::HoldCover: return GunHoldCover(canShoot, wantAim);                            // 遮蔽物の裏で顔を出す
    case State::Rally:     return GunRally(dt, canShoot, wantAim);                            // 拠点の手前で仲間を待つ
    case State::Capture:   return GunCapture(canShoot, wantAim);                              // 拠点に居座る
    default:
        m_state = State::Advance;
        return Vector3::Zero;
    }
}

// 攻め: ルートに沿って前進(拠点の手前では仲間を待つ状態へ、遮蔽物の裏では顔を出す状態へ)
Vector3 DemoBotController::GunAdvance(int target, bool canShoot, float baseDist, bool& wantAim, bool& wantDash)
{
    const Tuning& tu = GetTuning();  // 強さの調整値
    const auto& route = MapLayout::AttackRoute(m_route);  // 今のルート
    // せーので攻める: 拠点の手前の輪まで来たら、仲間がそろうまでそこで撃ち合いながら待つ
    if (!m_pushed && baseDist > MapLayout::BaseRadius() && baseDist < MapLayout::BaseRadius() + tu.rallyRing * MapLayout::Scale())
    {
        m_state = State::Rally;
        m_rallySpot = m_self.pos;
        m_stateTimer = 0.0f;  // 待った秒(Rallyでは増やしていく)
        m_strafeTimer = 0.0f;
        return Vector3::Zero;
    }
    // ルートに沿って前進。遮蔽物の裏の地点に着いたら一旦止まって撃ち合う
    if (m_waypoint >= static_cast<int>(route.size()))
    {
        m_state = State::Capture;
        return Vector3::Zero;
    }
    Vector3 toNext = Flat(route[m_waypoint].pos - m_self.pos);
    if (toNext.Length() < kWaypointReach)
    {
        const bool arrivedAtCover = route[m_waypoint].coverSpot;
        m_waypoint++;
        m_dashSegment = (Random::Float01() < kDashChance);
        m_stuckCount = 0;
        if (m_waypoint >= static_cast<int>(route.size()))
        {
            m_state = State::Capture;
            return Vector3::Zero;
        }
        if (arrivedAtCover)
        {
            m_state = State::HoldCover;
            m_stateTimer = 1.5f + Random::Float01() * 2.0f;
            m_strafeTimer = 0.0f;
            return Vector3::Zero;
        }
        toNext = Flat(route[m_waypoint].pos - m_self.pos);
    }
    const float len = toNext.Length();
    if (len < 0.001f) return Vector3::Zero;
    Vector3 forward = NavToward(route[m_waypoint].pos);  // 壁で切れていれば回り込む向き
    if (forward.LengthSquared() < 0.000001f) return Vector3::Zero;
    forward.Normalize();

    // 突入した直後は、目の前(5m以内)の敵でなければ撃ち合わずに走り込む(みんなで一気になだれ込む)
    if (m_pushTimer > 0.0f && !(canShoot && DistXZ(m_others[target].pos, m_self.pos) < 5.0f))
    {
        wantDash = true;
        return forward;
    }
    if (canShoot)
    {
        // 狙っている間は走らずに、左右に小刻みにステップしながら前へ詰める
        wantAim = true;
        if (m_strafeTimer <= 0.0f)
        {
            m_strafeSign = -m_strafeSign;
            m_strafeTimer = 0.7f + Random::Float01() * 0.6f;  // 短すぎると左右の切り返しでカメラが揺れる
        }
        const Vector3 side(-forward.z, 0.0f, forward.x);
        return forward * 0.7f + side * (m_strafeSign * 0.5f);
    }
    wantDash = m_dashSegment;
    return forward;
}

// 攻め: 遮蔽物の裏で顔を出す
Vector3 DemoBotController::GunHoldCover(bool canShoot, bool& wantAim)
{
    const auto& route = MapLayout::AttackRoute(m_route);  // 今のルート
    // 遮蔽物の裏(ひとつ前の経由地点)を中心に左右へ顔を出し、見えた敵を撃つ。リロード中は真後ろに隠れる
    const Vector3 spot = route[std::max(0, m_waypoint - 1)].pos;
    if (m_strafeTimer <= 0.0f)
    {
        m_strafeSign = -m_strafeSign;
        m_strafeTimer = 0.9f + Random::Float01() * 0.6f;
    }
    const float peek = m_self.reloading ? 0.0f : m_strafeSign * kPeekOffset;
    const Vector3 toPeek = NavToward(spot + Vector3(peek, 0.0f, 0.0f));
    wantAim = canShoot;
    if (m_stateTimer <= 0.0f && !m_self.reloading)
    {
        m_state = State::Advance;
    }
    return (toPeek.Length() > 0.3f) ? toPeek : Vector3::Zero;
}

// 攻め: 拠点の手前で仲間を待つ(せーので攻める)
Vector3 DemoBotController::GunRally(float dt, bool canShoot, bool& wantAim)
{
    const Tuning& tu = GetTuning();  // 強さの調整値
    const Vector3 base = MapLayout::BaseCenter();  // 拠点の真ん中
    // 拠点の手前で仲間を待つ。待っている間も、待っている場所の左右に揺れながら見えた敵を撃つ
    m_stateTimer += dt;
    const bool alone = std::none_of(m_others.begin(), m_others.end(), [&](const OtherInfo& o) { return o.team == m_self.team; });
    const float minWait = alone ? 0.6f : 1.2f;  // 一呼吸おいてから行く(一人でも、すぐ飛び込まない)
    // 仲間がそろった・待ちすぎた・仲間がもう拠点に入って取っている、のどれかで、一斉に突入する
    const bool allyInBase = std::any_of(m_others.begin(), m_others.end(), [&](const OtherInfo& o)
        { return o.team == m_self.team && DistXZ(o.pos, base) < MapLayout::BaseRadius(); });
    if (m_stateTimer >= minWait && (AlliesGathered() || allyInBase || m_stateTimer >= tu.rallyWaitMax))
    {
        m_pushed = true;
        m_pushTimer = tu.pushTime;
        m_state = State::Advance;
        m_dashSegment = true;
        return Vector3::Zero;
    }
    if (m_strafeTimer <= 0.0f)
    {
        m_strafeSign = -m_strafeSign;
        m_strafeTimer = 0.9f + Random::Float01() * 0.6f;
    }
    const Vector3 toBase = Flat(base - m_rallySpot);
    Vector3 side(-toBase.z, 0.0f, toBase.x);
    if (side.LengthSquared() > 0.0001f) side.Normalize();
    const Vector3 toSpot = NavToward(m_rallySpot + side * (m_strafeSign * 1.0f));
    wantAim = canShoot;
    return (toSpot.Length() > 0.3f) ? toSpot : Vector3::Zero;
}

// 攻め: 拠点に居座る
Vector3 DemoBotController::GunCapture(bool canShoot, bool& wantAim)
{
    // 拠点の中をゆっくり回りながら居座る(止まっていると狙われやすいため)
    Vector3 fromCenter = Flat(m_self.pos - MapLayout::BaseCenter());
    float r = fromCenter.Length();
    if (r < 0.01f) { fromCenter = Vector3(1.0f, 0.0f, 0.0f); r = 1.0f; }
    const Vector3 radial = fromCenter / r;
    const Vector3 tangent(-radial.z, 0.0f, radial.x);
    const float goal = MapLayout::BaseRadius() * 0.5f;
    wantAim = canShoot;
    return tangent * 0.6f + radial * std::clamp((goal - r) * 1.5f, -1.0f, 1.0f);
}

// 盾の陣営の考え。「弾への反応 → 近い攻め手を探す → 状態ごとの動き」の順で、部品はこの下に同じ順で並ぶ
Vector3 DemoBotController::UpdateShield(float dt, int target, bool& wantAim, bool& wantDash)
{
    const Tuning& tu = GetTuning();
    const float scale = MapLayout::Scale();
    const Vector3 baseCenter = MapLayout::BaseCenter();
    // 持ち場は拠点の中(真ん中から、攻め手が来る側へ少し出た所。何人かいる時は横に並ぶ)。
    // (拠点の外の出入口で見張ると、攻め手が近づいてから拠点へ走る途中で撃たれて吹っ飛ばされ、
    //  盾の陣営が試合の大半を拠点から遠い所で過ごして、攻める側に拠点へ居座られる)
    const float lookYaw = MapLayout::SpawnViewYaw(PlayerTeam::Shield);       // 盾の陣営が見張る向き(攻め手が来る方)
    const Vector3 lookDir(sinf(lookYaw), 0.0f, cosf(lookYaw));
    const Vector3 lookSide(cosf(lookYaw), 0.0f, -sinf(lookYaw));
    const float slotSide = static_cast<float>((m_self.spawnSlot % 3) - 1);  // -1・0・1で左右に並ぶ
    const Vector3 post = baseCenter + lookDir * (MapLayout::BaseRadius() * 0.3f) + lookSide * (slotSide * MapLayout::BaseRadius() * 0.35f);
    m_threatTimer -= dt;

    ReactToShots(target, dt);  // 弾に気付いたらガードする・撃ってきた方へ盾を向ける

    // 拠点に入り込んだ攻め手(一番近い人)。居座られると制圧されるので、見えていなくても詰め寄る
    const int inZone = ClosestEnemyTo(baseCenter, MapLayout::BaseRadius() + 1.0f);

    // 拠点に一番近づいている攻め手。拠点の縁からbaseDefendRange以内に来たら、持ち場・迎撃をやめて拠点を守りに行く。
    // 盾の陣営が1人でも拠点にいれば制圧はほぼ止まるため、持ち場で見張っているより効く(盾が壊れていても、立っているだけで止められる)
    const int approaching = ClosestEnemyTo(baseCenter, MapLayout::BaseRadius() + tu.baseDefendRange * scale);
    if (approaching >= 0)
    {
        m_state = State::HoldBase;
    }
    else if (m_state == State::HoldBase)
    {
        m_state = State::GuardPost;
    }

    switch (m_state)
    {
    case State::HoldBase:  return ShieldHoldBase(approaching, target, wantAim, wantDash);  // 拠点を守る
    case State::Intercept: return ShieldIntercept(inZone, wantAim);                      // 詰め寄る
    case State::GuardPost:
    default:               return ShieldGuardPost(post, inZone, target, wantAim);        // 持ち場で見張る
    }
}

// point から within(m)以内で一番近い敵(観戦は除く)。いなければ-1
int DemoBotController::ClosestEnemyTo(const Vector3& point, float within) const
{
    int found = -1;
    float best = within;
    for (int i = 0; i < static_cast<int>(m_others.size()); i++)
    {
        const OtherInfo& o = m_others[i];
        if (o.team == m_self.team || o.team == PlayerTeam::Neutral) continue;
        const float d = DistXZ(o.pos, point);
        if (d < best) { best = d; found = i; }
    }
    return found;
}

// 弾への反応(盾の陣営): 自分へ向かってくる敵の弾に気付いたら、少し遅れて(人の反応速度くらいで)ガードする。撃ってきた方へ盾を向ける
void DemoBotController::ReactToShots(int target, float dt)
{
    const Tuning& tu = GetTuning();
    const Vector3 myChest = m_self.pos + Vector3(0.0f, 1.2f, 0.0f);
    if (m_guardReact < 0.0f)
    {
        for (const auto& shot : m_shots)
        {
            const Vector3 toMe = myChest - shot.pos;
            const float dist = toMe.Length();
            if (dist > tu.threatRange || dist < 0.001f) continue;
            Vector3 dir = shot.vel;
            dir.Normalize();
            if (dir.Dot(toMe / dist) > 0.9f)
            {
                m_guardReact = 0.05f + Random::Float01() * 0.25f;
                m_threatPoint = shot.pos;
                m_threatTimer = 1.5f;
                break;
            }
        }
    }
    else
    {
        m_guardReact -= dt;
        if (m_guardReact <= 0.0f)
        {
            m_guardReact = -1.0f;
            m_guardHold = 0.9f + Random::Float01() * 0.5f;
        }
    }
    m_guardHold -= dt;
    // 敵が見えている間は、撃たれていなくても時々ガードしておく(射線を切って味方を守る見せ方)
    if (target >= 0 && m_guardHold <= 0.0f && Random::Float01() < dt * 0.8f)
    {
        m_guardHold = 0.8f + Random::Float01() * 0.6f;
    }
    if (m_self.shieldBroken)
    {
        m_guardHold = 0.0f;
    }
    // 撃ってきた方へ盾を向ける(迎撃中は下で詰め寄る相手の方に上書きする)
    m_hasFacePoint = (m_threatTimer > 0.0f);
    m_facePoint = m_threatPoint;
}

// 拠点を守る(HoldBase): 拠点に近づいてくる攻め手(approaching)に対して、拠点の中で壁になる・入ってきたら押し出す
Vector3 DemoBotController::ShieldHoldBase(int approaching, int target, bool& wantAim, bool& wantDash)
{
    const Vector3 baseCenter = MapLayout::BaseCenter();
    const float baseRadius = MapLayout::BaseRadius();
    Vector3 wish = Vector3::Zero;
    const OtherInfo& t = m_others[approaching];
    m_facePoint = t.center;
    m_hasFacePoint = true;

    const Vector3 threatFromCenter = Flat(t.pos - baseCenter);
    const float threatDist = threatFromCenter.Length();
    const bool threatInside = (threatDist < baseRadius + 1.0f);
    Vector3 goal;
    if (threatInside)
    {
        goal = t.pos;  // 拠点に入ってきた相手には詰め寄って、体で押し出す
    }
    else
    {
        // 相手が来る側の、真ん中寄りに立つ。何人かいる時は横に並んで壁になる(スポーン枠の番号で左右にずらす)。
        // (縁の近くに立つと、曲射や突進で簡単に拠点の外へ押し出される。真ん中寄りなら、押されても拠点の中に残りやすい)
        const Vector3 dir = (threatDist > 0.01f) ? threatFromCenter / threatDist : Vector3(0.0f, 0.0f, -1.0f);
        const Vector3 side(-dir.z, 0.0f, dir.x);
        const float spread = static_cast<float>((m_self.spawnSlot % 3) - 1) * 2.2f;  // (味方と間を空ける KeepApartFromAllies と同じ2.2mにして、押し合わないように)
        goal = baseCenter + dir * (baseRadius * 0.3f) + side * spread;
    }
    // 拠点の外へは出ない。盾で受ける役(スポーン枠が偶数)は、入ってきた相手を追いかけても真ん中の近くから離れない
    // (縁まで追いかけると、その間に押し出されて拠点が空になる。押し出すのは突進と撃ち返し役に任せる)
    const float keepR = baseRadius * (((m_self.spawnSlot % 2) == 0) ? 0.5f : 0.85f);
    const Vector3 goalFromCenter = Flat(goal - baseCenter);
    const float goalR = goalFromCenter.Length();
    if (goalR > keepR)
    {
        goal = baseCenter + goalFromCenter * (keepR / goalR);
    }

    const Vector3 toGoal = NavToward(goal);
    const float distToThreat = DistXZ(t.pos, m_self.pos);
    const bool stopAtThreat = threatInside && distToThreat < kStopDistance;
    if (toGoal.Length() > 0.4f && !stopAtThreat)
    {
        wish = toGoal;
    }

    // 拠点の外にいる間は、狙わず・ガードせずにダッシュで戻る。中に入ったら相手の方を向く(wantAim。走らなくなる)。
    // (ガードの間は移動が遅くダッシュもできないので、外で撃たれるたびにガードすると拠点に戻れなくなる)
    const bool insideBase = (DistXZ(m_self.pos, baseCenter) < baseRadius * 0.9f);
    m_rushingBack = !insideBase;
    if (insideBase)
    {
        wantAim = (target >= 0) || (m_guardHold > 0.0f) || (distToThreat < kRaiseShieldDist);
    }
    else
    {
        m_guardHold = 0.0f;
        m_guardReact = -1.0f;
        wantAim = false;
        wantDash = true;
    }
    return wish;
}

// 詰め寄る(Intercept): 拠点に入った攻め手・持ち場の近くまで来た攻め手の目の前に立って、進路を塞ぐ
Vector3 DemoBotController::ShieldIntercept(int inZone, bool& wantAim)
{
    Vector3 wish = Vector3::Zero;
    // 詰め寄っている相手を、前フレームの位置の近くから探し直す(拠点に入った人がいればそちらを優先)
    int enemy = inZone;
    if (enemy < 0)
    {
        enemy = ClosestEnemyTo(m_interceptPos, 3.0f);
    }
    const bool tooFar = (enemy >= 0) && (inZone < 0) && (DistXZ(m_others[enemy].pos, MapLayout::BaseCenter()) > MapLayout::BaseRadius() + 5.0f);  // 拠点から離れた相手は追わない
    const bool lostSight = (enemy >= 0) && (inZone < 0) && !CanSee(m_self.eye, m_others[enemy].center);
    if (enemy < 0 || tooFar || lostSight || m_self.shieldBroken)
    {
        m_state = State::GuardPost;  // 見失った・離れすぎた・盾が壊れた時は持ち場へ戻る(このフレームは止まる)
        return wish;
    }
    const OtherInfo& e = m_others[enemy];
    m_interceptPos = e.pos;
    m_facePoint = e.center;
    m_hasFacePoint = true;

    const Vector3 toEnemy = Flat(e.pos - m_self.pos);
    const float len = toEnemy.Length();
    // 近くまでは走って詰め、近づいたら走るのをやめ、相手の方を向いて目の前で進路を塞ぐ
    wantAim = (len < kRaiseShieldDist) || (m_guardHold > 0.0f);
    if (len > kStopDistance)
    {
        if (m_strafeTimer <= 0.0f)
        {
            m_strafeSign = -m_strafeSign;
            m_strafeTimer = 0.7f + Random::Float01() * 0.5f;
        }
        Vector3 forward = NavToward(e.pos) / len;
        const Vector3 side(-forward.z, 0.0f, forward.x);
        wish = forward + side * (m_strafeSign * 0.35f);  // 真っすぐ突っ込むと狙われやすいので左右に揺れながら
    }
    return wish;
}

// 持ち場で見張る(GuardPost): 持ち場の左右を行き来し、近くまで入ってきた攻め手がいたら詰め寄る状態へ
Vector3 DemoBotController::ShieldGuardPost(const Vector3& post, int inZone, int target, bool& wantAim)
{
    Vector3 wish = Vector3::Zero;
    m_state = State::GuardPost;
    // 持ち場の左右を行き来しながら見張る
    if (m_strafeTimer <= 0.0f)
    {
        m_strafeSign = -m_strafeSign;
        m_strafeTimer = 0.8f + Random::Float01() * 0.8f;
    }
    const Vector3 toPost = NavToward(post + Vector3(m_strafeSign * kPostPatrol, 0.0f, 0.0f));
    if (toPost.Length() > 0.3f) wish = toPost;
    wantAim = (target >= 0) || (m_guardHold > 0.0f);

    // 持ち場の近くまで入ってきた攻め手、または拠点に入った攻め手へ詰め寄る
    if (!m_self.shieldBroken)
    {
        if (inZone >= 0)
        {
            m_state = State::Intercept;
            m_interceptPos = m_others[inZone].pos;
        }
        else if (target >= 0 && DistXZ(m_others[target].pos, MapLayout::BaseCenter()) < MapLayout::BaseRadius() + 3.0f)  // 追いかけるのは拠点の縁から3m以内に来た相手だけ(持ち場を拠点の中にしたので)
        {
            m_state = State::Intercept;
            m_interceptPos = m_others[target].pos;
        }
    }
    return wish;
}

Vector3 DemoBotController::ApplyUnstick(float dt, const Vector3& wish)
{
    // 止まっているつもりの時は判定しない
    if (wish.LengthSquared() < 0.04f)
    {
        m_progressTimer = 0.0f;
        m_progressAnchor = m_self.pos;
        return wish;
    }

    if (m_sidestepTimer > 0.0f)
    {
        m_sidestepTimer -= dt;
        return m_sidestepDir + wish * 0.3f;
    }

    m_progressTimer += dt;
    if (m_progressTimer < kProgressCheck)
    {
        return wish;
    }

    const float moved = DistXZ(m_self.pos, m_progressAnchor);
    m_progressTimer = 0.0f;
    m_progressAnchor = m_self.pos;
    if (moved >= kProgressMin)
    {
        m_stuckCount = 0;
        return wish;
    }

    // 進めていない: まず横へ避ける。3回続いたら(攻め)、次の地点へまっすぐ行けるならそちらへ、
    // 行けなければ別のルートを選び直す(同じ壁に向かい続けないように)
    m_stuckCount++;
    if (m_stuckCount >= 3 && m_state == State::Advance)
    {
        const auto& route = MapLayout::AttackRoute(m_route);
        if (m_waypoint + 1 < static_cast<int>(route.size()) && PathClear(m_self.pos, route[m_waypoint + 1].pos))
        {
            m_waypoint++;
        }
        else
        {
            SelectRoute((m_route + 1) % MapLayout::kAttackRouteCount);
        }
        m_stuckCount = 0;
    }
    Vector3 dir = wish;
    dir.Normalize();
    const float sign = (Random::Float01() < 0.5f) ? -1.0f : 1.0f;
    m_sidestepDir = Vector3(-dir.z, 0.0f, dir.x) * sign;
    m_sidestepTimer = kSidestepTime;
    return m_sidestepDir;
}

// 1フレーム分の考え(Player::update が毎フレーム呼ぶ。delta はマイクロ秒)。見出しごとの関数に分けてあり、部品はこの下に同じ順で並ぶ
void DemoBotController::Update(uint64_t delta)
{
    const float dt = static_cast<float>(delta) / 1000000.0f;  // マイクロ秒→秒
    m_intent = PlayerIntent{};

    if (!m_active)
    {
        m_prevFireDown = m_prevReloadDown = false;
        return;
    }
    if (m_needsReset)
    {
        ResetForSpawn();
        m_needsReset = false;
    }

    if (m_state != State::Rally) m_stateTimer -= dt;  // Rallyでは待った秒としてGunRallyが増やすので、ここでは減らさない(打ち消し合って待ちが終わらなくなる)
    m_strafeTimer -= dt;
    m_fireTimer -= dt;
    m_aimErrTimer -= dt;
    m_navTimer -= dt;

    const Tuning& tu = GetTuning();

    // --- 索敵 ---
    UpdateTracks(dt);  // 見えている相手の動く速さを見積もり直す(偏差撃ちに使う)
    // 射程は小マップ基準の値にマップの倍率を掛ける(弾が届く距離は超えない)
    const float bulletRange = BalanceConfig::bulletSpeed * BalanceConfig::bulletLifeTime;
    const float range = std::min(tu.fireRange * MapLayout::Scale(), bulletRange * 0.9f);
    const int target = UpdateTarget(range, dt);  // 狙う相手(いなければ-1)

    // --- 判断(陣営ごとの状態) ---
    bool wantAim = false;
    bool wantDash = false;
    m_rushingBack = false;  // 盾の陣営が拠点へ急いで戻っている途中か(UpdateShieldが決める)
    Vector3 wish = (m_self.team == PlayerTeam::Gun)
        ? UpdateGun(dt, target, wantAim, wantDash)
        : UpdateShield(dt, target, wantAim, wantDash);
    SeekItem(target, wish);                                // 近くのアイテムを拾いに行く
    const bool finisher = SeekRingOut(target, wish);       // 場外へ落とせる場面か(落ちる所の反対側へ回り込む)
    WatchIncomingBlast(dt, wish);                          // 曲射の爆発への備え
    KeepApartFromAllies(wish);                             // 味方と間を空ける(押し合わないように)
    wish = SteerAroundWalls(wish);
    wish = AvoidHoles(wish);  // 落とし穴へ自分から歩いて落ちないように
    wish = ApplyUnstick(dt, wish);
    {
        // 進む向きをならす: 左右のステップで向きが真反対に変わる時も、一旦止まってから逆へ歩き出す
        // (その瞬間に逆へ入力すると、足元(とカメラ)がガクッと振られる)
        const Vector3 flat = Flat(wish);
        const float len = flat.Length();
        const Vector3 goal = (len > 0.2f) ? flat / len : Vector3::Zero;
        m_moveDir += (goal - m_moveDir) * (1.0f - std::exp(-dt / 0.1f));
    }

    WatchChargeThreat(target, range);                      // 溜め撃ちへの備え(盾の陣営)
    ChooseWeapon(target, dt, wantAim);                     // 武器の持ち替え
    float yawDelta = 0.0f;                                 // このフレームに回る左右の角度(移動の入力を直すのに使う)
    const float aimMiss = AimAt(target, wish, dt, yawDelta);  // 照準。回りきれずに残る差を返す
    WishToMoveAxis(m_moveDir, yawDelta);                   // 進みたい方向(ならした物)を、前後左右の入力に直す
    // 狙いを続けた秒を数える(銃を持っている間だけ。撃ち始めるまでの間合い kAimRaiseTime に使う)
    const bool aimingGun = wantAim && m_self.heldWeapon == 0 && !m_self.switching;
    m_aimHeld = aimingGun ? m_aimHeld + dt : 0.0f;
    m_aimRaised = m_aimHeld >= kAimRaiseTime;
    m_intent.dashDown = wantDash && !wantAim;  // 狙っている間は走らない(狙いがぶれないように)
    TryTackle(target, aimMiss);                            // 突進(盾の陣営)
    ChooseShotMode(target, dt);                            // 曲射(銃の陣営)
    PressButtons(target, finisher, aimMiss, dt);           // 撃つ・ガード・パリィ・リロード
    TestBumpIntoOthers(dt);                                // 確かめ用(PGS_TEST_BUMP=1 の時だけ)
}

// 確かめ用: 環境変数 PGS_TEST_BUMP=1 で起動したBotは、撃たずに、20m以内に見えた一番近い相手へダッシュで突っ込み続ける。
// 人どうしがぶつかって止まるか(すり抜けないか)を、Botの試合で何度も起こして確かめるのに使う(Botどうしでは、ふだんはめったにぶつからない)
void DemoBotController::TestBumpIntoOthers(float dt)
{
    static const bool testBump = []
        {
            char v[4] = {};  // 環境変数の値
            size_t n = 0;    // その長さ
            return getenv_s(&n, v, sizeof(v), "PGS_TEST_BUMP") == 0 && n > 0 && v[0] == '1';
        }();
    if (!testBump) return;
    int nearest = -1;
    float best = 20.0f;  // 遠い間はふだんの考えで近づく(まっすぐ向かうと壁に引っかかるため)。20m以内で見えたら突っ込む
    for (int i = 0; i < static_cast<int>(m_others.size()); i++)
    {
        if (m_others[i].team == PlayerTeam::Neutral) continue;
        const float d = DistXZ(m_others[i].pos, m_self.pos);
        if (d < best && CanSee(m_self.eye, m_others[i].center)) { best = d; nearest = i; }
    }
    m_intent.fireDown = false;  // 撃たない(吹っ飛ばして離れてしまうので)
    m_intent.tackleDown = false;
    if (nearest < 0) return;
    m_intent = PlayerIntent{};
    const Vector3 toward = Flat(m_others[nearest].pos - m_self.pos);  // 相手へ向かう向き
    m_hasFacePoint = false;
    m_blastWatchTimer = 0.0f;
    float yawDelta = 0.0f;
    AimAt(-1, toward, dt, yawDelta);  // 進む方(相手の方)を向く
    WishToMoveAxis(toward, yawDelta);
    m_intent.dashDown = true;
}

// 索敵: 射程の中で狙う相手を選び、新しく見つけた相手なら反応の遅れを入れる
int DemoBotController::UpdateTarget(float range, float dt)
{
    const Tuning& tu = GetTuning();  // 強さの調整値
    const int target = PickTarget(range);
    if (target >= 0)
    {
        // 新しく見つけた相手なら、撃ち始めるまで反応の遅れを入れる
        const bool sameTarget = (m_target >= 0) && (DistXZ(m_others[target].pos, m_targetPos) < 2.5f);
        if (!sameTarget)
        {
            m_reactTimer = tu.reactionTime * (0.7f + Random::Float01() * 0.6f);
            m_trackTime = 0.0f;
        }
        else
        {
            m_trackTime += dt;
        }
        m_targetPos = m_others[target].pos;
        m_reactTimer -= dt;
    }
    else
    {
        m_trackTime = 0.0f;
    }
    m_target = target;
    return target;
}

// 相手の動く速さの見積もり(偏差撃ち): 前のフレームの位置との差を、なめらかにならして速さにする
void DemoBotController::UpdateTracks(float dt)
{
    if (dt <= 0.0f) return;
    std::vector<Track> next;
    next.reserve(m_others.size());
    for (const OtherInfo& o : m_others)
    {
        if (o.id < 0) continue;
        Track t;
        t.id = o.id;
        t.lastPos = o.pos;
        const auto it = std::find_if(m_tracks.begin(), m_tracks.end(), [&](const Track& p) { return p.id == o.id; });
        if (it != m_tracks.end())
        {
            Vector3 inst = Flat(o.pos - it->lastPos) / dt;  // このフレームの速さ(水平だけ)
            if (inst.Length() > 14.0f) inst = Vector3::Zero;  // 復活・落下で場所が飛んだ時は速さに数えない
            const float k = 1.0f - std::exp(-dt / 0.12f);    // 0.12秒くらいでならす(受け取りの揺れで狙いが震えないように)
            t.vel = it->vel + (inst - it->vel) * k;
            t.seen = it->seen + dt;
        }
        next.push_back(t);
    }
    m_tracks = std::move(next);
}

// 見積もった相手の速さ(m/秒、水平)。見えたばかりで分からない時は0
Vector3 DemoBotController::VelocityOf(const OtherInfo& o) const
{
    for (const Track& t : m_tracks)
    {
        if (t.id == o.id) return (t.seen >= 0.1f) ? t.vel : Vector3::Zero;  // 見えたばかりの相手はまだ読めない
    }
    return Vector3::Zero;
}

// 偏差撃ち: 弾は秒速20m(BalanceConfig::bulletSpeed)ほどと遅く、動いている相手の「今いる所」を撃つと、届く頃には相手がもういない。
// 弾が届くまでの時間を求めて、その間に相手が動く先(胸の高さ)を狙う。人がやる「動く先を撃つ」と同じ
Vector3 DemoBotController::LeadPoint(int target) const
{
    const OtherInfo& o = m_others[target];
    const Vector3 vel = VelocityOf(o);
    float speed = BalanceConfig::bulletSpeed;
    if (m_chargeTimer > 0.0f) speed *= BalanceConfig::chargeSpeedMultiplier;  // 溜め撃ちの弾は速い
    if (m_self.arcMode) speed = std::max(1.0f, BalanceConfig::arcSpeed * 0.8f);  // 山なりは水平にはゆっくり進む(上へ打ち上げる分)
    speed = std::max(1.0f, speed);
    Vector3 aim = o.center;
    for (int i = 0; i < 3; i++)  // 届く時間 → 動く先 → 届く時間… を数回くり返すと落ち着く
    {
        const float t = std::min(1.5f, (aim - m_self.muzzle).Length() / speed);
        aim = o.center + vel * t;
    }
    return aim;
}

// アイテム: 8m以内にあって、近くの敵と撃ち合っていなければ拾いに行く
void DemoBotController::SeekItem(int target, Vector3& wish)
{
    float bestDist = 8.0f;
    const Vector3* best = nullptr;
    for (const auto& item : m_items)
    {
        const float d = DistXZ(item, m_self.pos);
        if (d < bestDist) { bestDist = d; best = &item; }
    }
    const bool busy = (target >= 0) && DistXZ(m_others[target].pos, m_self.pos) < 9.0f;  // 近くの敵と撃ち合っている
    // 拠点を守っている盾の陣営は、アイテムのために拠点を離れない
    const bool guardingBase = (m_self.team == PlayerTeam::Shield && m_state == State::HoldBase);
    if (best != nullptr && !busy && !guardingBase)
    {
        wish = NavToward(*best);  // 壁の向こうのアイテムは回り込んで取りに行く
    }
}

// 場外を狙う。落としにいく場面か(溜め撃ちを狙う)を返す
bool DemoBotController::SeekRingOut(int target, Vector3& wish)
{
    const Tuning& tu = GetTuning();  // 強さの調整値
    // 狙っている敵の%が高く、穴や柵のそばにいたら、敵を挟んで穴・柵の反対側へ回り込む(弾は撃った向きへ吹っ飛ばすので、
    // 自分→敵→穴が一直線になれば落とせる)。拠点に居座る・拠点を守る時は、持ち場を離れない
    bool finisher = false;  // 落としにいく場面か(溜め撃ちを狙う)
    if (target >= 0 && m_self.heldWeapon == 0 && m_state != State::Capture && m_state != State::HoldBase && m_pushTimer <= 0.0f)
    {
        const OtherInfo& e = m_others[target];
        Vector3 drop;
        if (e.knockPct >= tu.finisherPct && RingOutPoint(e.pos, drop))
        {
            finisher = true;
            Vector3 away = Flat(e.pos - drop);  // 落ちる所から敵へ向かう向き。この先に立てば、敵を落ちる所へ押し出せる
            if (away.LengthSquared() > 0.0001f)
            {
                away.Normalize();
                const Vector3 stand = e.pos + away * 6.0f;  // 敵から6m離れた、落ちる所の反対側
                if (!MapLayout::IsOverHole(stand, 1.0f) && !MapLayout::IsOutsideArena(stand, 1.0f) && PathClear(m_self.pos, stand))
                {
                    const Vector3 toStand = Flat(stand - m_self.pos);
                    if (toStand.Length() > 0.8f)
                    {
                        Vector3 dir = toStand;
                        dir.Normalize();
                        Vector3 cur = wish;
                        if (cur.LengthSquared() > 0.0001f) cur.Normalize();
                        wish = cur * 0.3f + dir;  // 今の動きを少し残しつつ、回り込む方を主に
                    }
                }
            }
        }
    }
    return finisher;
}

// 曲射の爆発への備え
void DemoBotController::WatchIncomingBlast(float dt, Vector3& wish)
{
    // まっすぐ自分へ向かってくる弾だけを見ていると、山なりに飛んでくる曲射に何もできず、盾の陣営が拠点を守り切れない。
    // 落ちる所を読んで、盾を持っていればそちらを向いてガードする(正面のガードで爆発を弱められる)。
    // 拠点を守っている盾の陣営は、そこを動かずに受ける(拠点の中では踏ん張れる)。それ以外は落ちる所から離れる
    m_blastWatchTimer -= dt;
    {
        Vector3 landing, from;
        float timeToLand = 0.0f;
        if (FindIncomingBlast(landing, from, timeToLand))
        {
            m_blastPoint = landing;
            m_blastFrom = from;
            m_blastWatchTimer = timeToLand + 0.3f;
        }
    }
    if (m_blastWatchTimer > 0.0f)
    {
        if (m_self.team == PlayerTeam::Shield && !m_rushingBack)  // 拠点へ急いで戻る途中はガードしない(遅くなるので)
        {
            m_guardHold = std::max(m_guardHold, m_blastWatchTimer);
        }
        const bool holdingBase = (m_self.team == PlayerTeam::Shield && m_state == State::HoldBase);
        const Vector3 away = Flat(m_self.pos - m_blastPoint);  // 落ちる所から離れる向き
        if (!holdingBase && away.LengthSquared() > 0.0001f)
        {
            wish = away;
        }
    }
}

// 味方と間を空ける。人どうしは陣営を問わず体がぶつかり、重なると毎フレーム押し返されるので、
// 味方と同じ所へ向かうと押し合いになり、体とカメラが小刻みに揺れる。人が自然にやるように、
// 味方に近づきすぎたら離れ、進む先に味方がいたら横へよけて回り込む
void DemoBotController::KeepApartFromAllies(Vector3& wish) const
{
    constexpr float kSpace = 2.2f;  // 味方とこれだけ間を空けたい(m。体の幅は1mくらい)
    Vector3 flat = Flat(wish);
    const float len = flat.Length();
    const Vector3 dir = (len > 0.001f) ? flat / len : Vector3::Zero;  // 進みたい向き
    Vector3 push = Vector3::Zero;  // 味方から離れる向き(近い味方ほど強く)
    bool nearAlly = false;  // 近くに味方がいるか
    for (const OtherInfo& o : m_others)
    {
        if (o.team != m_self.team) continue;
        Vector3 away = Flat(m_self.pos - o.pos);  // 味方から自分への向き
        const float d = away.Length();
        if (d >= kSpace) continue;
        nearAlly = true;
        // ぴったり重なっている時は向きが決まらないので、並び順で左右に分かれる
        away = (d > 0.01f) ? away / d : Vector3(((m_self.spawnSlot % 2) == 0) ? 1.0f : -1.0f, 0.0f, 0.0f);
        const float k = 1.0f - d / kSpace;  // 近いほど1に近い
        push += away * k;
        if (len > 0.001f)
        {
            const float toward = -away.Dot(dir);  // 進みたい向きが、どれだけ味方の方を向いているか(正なら味方が前にいる)
            if (toward > 0.0f)
            {
                // 味方へ向かう分を減らし、味方のいない側へよけて回り込む
                const float amount = toward * len * std::min(1.0f, k * 2.0f);
                Vector3 side(-dir.z, 0.0f, dir.x);
                if (side.Dot(away) < 0.0f) side = -side;
                flat += away * amount + side * amount;
            }
        }
    }
    if (!nearAlly) return;
    // 止まっている時は離れる向きだけで動く(近いほど強く。1.7mより離れると入力の遊びより小さくなり、止まる)
    wish = flat + push * std::max(1.0f, len);
}

// 溜め撃ちへの備え(盾の陣営)
void DemoBotController::WatchChargeThreat(int target, float range)
{
    // 見えている敵が溜め撃ちを溜めていたら、その敵の方へ盾を向けてガードを構え、パリィはその大きな弾のために取っておく
    m_chargeThreat = false;
    if (m_self.team == PlayerTeam::Shield)
    {
        for (const auto& o : m_others)
        {
            if (o.team == m_self.team || o.team == PlayerTeam::Neutral || !o.charging) continue;
            if (DistXZ(o.pos, m_self.pos) > range || !CanSee(m_self.eye, o.center)) continue;
            m_chargeThreat = true;
            if (!m_rushingBack) m_guardHold = std::max(m_guardHold, 0.6f);  // 拠点へ急いで戻る途中はガードしない
            m_threatPoint = o.pos;
            m_threatTimer = std::max(m_threatTimer, 0.6f);
            m_hasFacePoint = (target < 0);  // 狙う相手がいなければ、溜めている敵の方を向く
            m_facePoint = o.pos;
            break;
        }
        for (const auto& shot : m_shots)
        {
            if (shot.charged) m_chargeThreat = true;  // 大きな弾がもう飛んできている
        }
    }
}

// 武器の持ち替え。どちらの陣営も、得意な武器を基本に、場面に応じてもう一方へ持ち替える
void DemoBotController::ChooseWeapon(int target, float dt, bool& wantAim)
{
    const Tuning& tu = GetTuning();  // 強さの調整値
    m_weaponHoldTimer -= dt;
    int wantWeapon = m_self.heldWeapon;
    if (m_self.team == PlayerTeam::Shield)
    {
        // 盾の陣営: しばらく弾が飛んできていない(3秒)間に敵が見えたら、銃で撃ち返す。弾に気付いたら盾に戻す
        // (1.5秒で持ち替えると守りが手薄になり、Bot対戦で攻める側が1分ほどで制圧しきった。
        //  持ち替えないと、2分半たっても制圧ゲージは42%だった。今は3秒)
        const bool threatened = (m_guardHold > 0.0f) || (m_guardReact >= 0.0f);
        m_calmTimer = threatened ? 0.0f : m_calmTimer + dt;
        wantWeapon = (target >= 0 && m_calmTimer >= 3.0f) ? 0 : 1;
        // 撃ち返し役: 盾の陣営の半分(スポーン枠が奇数)は、拠点に入ってきた攻め手が見えていたら、
        // 銃で撃って拠点の外へ押し出す(撃てば相手を吹っ飛ばして、拠点から追い出せる)。
        // 撃たれている間ずっと盾を持ったままだと、拠点に居座る攻め手をどかせない。
        // 曲射が自分の近くに落ちてくる時だけは盾に戻して受ける
        if ((m_self.spawnSlot % 2) == 1 && target >= 0 && m_blastWatchTimer <= 0.0f && !m_rushingBack
            && DistXZ(m_others[target].pos, MapLayout::BaseCenter()) < MapLayout::BaseRadius() + 3.0f)
        {
            wantWeapon = 0;
        }
    }
    else
    {
        // 銃の陣営: ふっとび%が溜まっていて弾が飛んできている時だけ盾で守り、撃たれなくなったら銃に戻す
        const Vector3 myChest = m_self.pos + Vector3(0.0f, 1.2f, 0.0f);
        m_underFireTimer -= dt;
        for (const auto& shot : m_shots)
        {
            const Vector3 toMe = myChest - shot.pos;
            const float dist = toMe.Length();
            if (dist > tu.threatRange || dist < 0.001f) continue;
            Vector3 dir = shot.vel;
            dir.Normalize();
            if (dir.Dot(toMe / dist) > 0.9f)
            {
                m_underFireTimer = 1.0f;
                break;
            }
        }
        // ふっとび%が100%以上で吹っ飛ばされやすくなったら、撃たれている間は盾で身を守る
        const bool highKnock = (m_self.knockPct >= 100.0f);
        wantWeapon = (highKnock && m_underFireTimer > 0.0f && !m_self.shieldBroken) ? 1 : 0;
    }
    if (wantWeapon != m_self.heldWeapon && m_weaponHoldTimer <= 0.0f && !m_self.switching)
    {
        m_intent.selectWeapon = wantWeapon;
        m_weaponHoldTimer = 1.2f;  // 持ち替えたら、しばらくはそのまま使う
    }
    // 持ち替えた武器で相手に向くなら狙う(wantAim。盾の陣営が銃で撃ち返す時・銃の陣営が盾で守る時)
    if (m_self.heldWeapon == 0 && target >= 0 && !m_rushingBack) wantAim = true;  // (拠点へ急いで戻る途中は狙わない)
    if (m_self.heldWeapon == 1 && m_self.team == PlayerTeam::Gun) wantAim = true;
}

// 照準: 向きたい方向へ、1秒に回れる角度の上限で回る。回りきれずに残る差を返す(outYawDelta=このフレームに回る左右の角度)
float DemoBotController::AimAt(int target, const Vector3& wish, float dt, float& outYawDelta)
{
    const Tuning& tu = GetTuning();  // 強さの調整値
    float wantYaw = m_self.yaw;
    float wantPitch = 0.0f;
    float shotMiss = -1.0f;  // 弾の向きと、当てたい向きの差(相手を狙っている時だけ。撃つかどうかはこれで決める)
    m_lineBlocked = false;
    // 狙いのブレ: 時々ずらし直す先を決め、今のブレはそこへゆっくり寄せる(その瞬間に切り替えると、視点がカクッと跳ぶ)
    if (m_aimErrTimer <= 0.0f)
    {
        const float err = DirectX::XMConvertToRadians(tu.aimErrorDeg);
        m_aimErrYawGoal = (Random::Float01() * 2.0f - 1.0f) * err;
        m_aimErrPitchGoal = (Random::Float01() * 2.0f - 1.0f) * err * 0.5f;
        m_aimErrTimer = 0.4f + Random::Float01() * 0.5f;
    }
    {
        const float k = 1.0f - std::exp(-dt / 0.35f);
        m_aimErrYaw += (m_aimErrYawGoal - m_aimErrYaw) * k;
        m_aimErrPitch += (m_aimErrPitchGoal - m_aimErrPitch) * k;
    }
    // 進む向きをならした物(相手がいない時に見る向き。左右のステップのたびに真反対を向かないように)
    {
        const Vector3 flat = Flat(wish);
        const float len = flat.Length();
        if (len > 0.2f)
        {
            const float k = 1.0f - std::exp(-dt / 0.35f);
            m_faceDir += (flat / len - m_faceDir) * k;
        }
    }
    if (target >= 0)
    {
        // 同じ相手を狙い続けるほど、ブレが小さくなる(1.2秒で35%まで)。人も、見つけた瞬間より狙いを合わせた後の方が当たる
        const float settle = 1.0f - 0.65f * std::min(1.0f, m_trackTime / 1.2f);
        const float errYaw = m_aimErrYaw * settle;
        const float errPitch = m_aimErrPitch * settle;

        // 当てたい向き: 銃口から、相手が動く先(偏差撃ち)へ
        m_leadPoint = LeadPoint(target);
        const Vector3 to = m_leadPoint - m_self.muzzle;
        const float horiz = std::sqrt(to.x * to.x + to.z * to.z);
        const float needYaw = YawOf(to) + errYaw;
        float needPitch = atan2f(-to.y, horiz) + errPitch;  // pitchはプラスで見下ろし
        if (m_self.arcMode)
        {
            const Vector3 leadFoot(m_leadPoint.x, m_others[target].pos.y, m_leadPoint.z);
            needPitch = LobPitch(leadFoot) + errPitch * 0.5f;  // 曲射は、敵が動く先の足元に落ちる山なりの向きにする
        }
        m_lineBlocked = !m_self.arcMode && MapLayout::FirstHitFraction(m_self.muzzle, m_leadPoint, 0.0f) < 1.0f;

        // 肩越しのカメラでは、弾の向き(銃口→照準の先)は視点の向きと少し違う。その差(ずれ)を見込んで視点を向ける。
        // (差はカメラの位置で毎フレーム変わるので、毎フレームその差の分だけ回すと、視点が小刻みに行ったり来たりしてカメラがガクガクする。
        //  そこで、ずれを0.2秒くらいでならしてから引く)
        const Vector3& sd = m_self.shotDir;
        const float shotYaw = YawOf(sd);
        const float shotPitch = atan2f(-sd.y, std::sqrt(sd.x * sd.x + sd.z * sd.z));
        {
            const float k = 1.0f - std::exp(-dt / 0.2f);
            m_aimBiasYaw += WrapAngle(WrapAngle(shotYaw - m_self.yaw) - m_aimBiasYaw) * k;  // 弾の向き − 視点の向き(左右)
            m_aimBiasPitch += ((shotPitch - m_self.pitch) - m_aimBiasPitch) * k;            // (上下)
        }
        wantYaw = needYaw - m_aimBiasYaw;
        wantPitch = needPitch - m_aimBiasPitch;
        shotMiss = std::fabs(WrapAngle(needYaw - shotYaw)) + std::fabs(needPitch - shotPitch);  // 今撃ったら、当てたい向きとどれだけずれるか
    }
    else if (m_hasFacePoint)
    {
        wantYaw = YawOf(m_facePoint - m_self.pos);  // 迎撃中の相手・弾が飛んできた方
    }
    else if (m_faceDir.LengthSquared() > 0.09f)
    {
        wantYaw = YawOf(m_faceDir);  // 進む方を見る(ならした向き)
    }
    else if (m_self.team == PlayerTeam::Shield)
    {
        wantYaw = MapLayout::SpawnViewYaw(PlayerTeam::Shield);  // 持ち場では攻め手が来る方を見張る
    }
    // 曲射が落ちてくる時に盾を持っていれば、狙う相手より先に、落ちる所の方へ盾を向ける
    if (m_blastWatchTimer > 0.0f && m_self.heldWeapon == 1)
    {
        wantYaw = YawOf(m_blastFrom - m_self.pos);  // 飛んでくる弾の方(爆発の中心は、自分とその弾の間に来る)
    }
    wantPitch = std::clamp(wantPitch, m_self.pitchMin, m_self.pitchMax);

    // 回し方: 回る速さを急に変えない。目標までの差から「回りたい速さ」(差を0.12秒で詰める速さ。上限は振り向く速さ)を決め、
    // 今の速さを、0.2秒で最高速になるくらいの加速でそこへ寄せる。
    // (「最高速で回って、着いたらピタッと止まる」だと、狙いのブレの切り替え・弾の向きの直しと重なって、カメラがガクガクする)
    const float yawDiff = WrapAngle(wantYaw - m_self.yaw);
    const float pitchDiff = wantPitch - m_self.pitch;
    const float maxSpeed = DirectX::XMConvertToRadians(tu.turnSpeedDeg);  // 回る速さの上限(ラジアン/秒)
    const float maxAccel = maxSpeed / 0.2f;                                // 回る速さの変わり方の上限(ラジアン/秒²)
    auto smoothTurn = [&](float diff, float& vel)
        {
            const float want = std::clamp(diff / 0.12f, -maxSpeed, maxSpeed);
            vel += std::clamp(want - vel, -maxAccel * dt, maxAccel * dt);
            float delta = vel * dt;
            if (delta * diff >= 0.0f && std::fabs(delta) > std::fabs(diff))  // 行き過ぎない(着いたら速さを半分に落とす)
            {
                delta = diff;
                vel *= 0.5f;
            }
            return delta;
        };
    const float yawDelta = smoothTurn(yawDiff, m_yawVel);
    const float pitchDelta = smoothTurn(pitchDiff, m_pitchVel);
    m_intent.lookYawDelta = yawDelta;
    m_intent.lookPitchDelta = -pitchDelta;  // Player側はpitchから引く(マウスを上へ動かすと見上げる向き)ので符号を合わせる
    float aimMiss = std::fabs(yawDiff - yawDelta) + std::fabs(wantPitch - m_self.pitch - pitchDelta);  // 回りきれずに残る差
    if (shotMiss >= 0.0f && !(m_blastWatchTimer > 0.0f && m_self.heldWeapon == 1))
    {
        aimMiss = std::max(aimMiss, shotMiss);  // 相手を狙っている時は、弾の向きが本当に合っているかで決める
    }
    outYawDelta = yawDelta;
    return aimMiss;
}

// 移動: 進みたい方向を、このフレームで回った後の視点の向きで前後左右の入力に直す
void DemoBotController::WishToMoveAxis(const Vector3& wish, float yawDelta)
{
    if (wish.LengthSquared() > 0.04f)
    {
        const float y = m_self.yaw + yawDelta;
        const Vector3 forward(sinf(y), 0.0f, cosf(y));
        const Vector3 right(cosf(y), 0.0f, -sinf(y));
        Vector3 w = wish;
        w.Normalize();
        m_intent.moveAxis = Vector2(w.Dot(right), w.Dot(forward));
    }
}

// 突進(盾の陣営): 狙っている敵が正面の近く(3.5m以内)にいて、突進を出せる時は、突進のボタンを押して突っ込む
void DemoBotController::TryTackle(int target, float aimMiss)
{
    if (m_self.team == PlayerTeam::Shield && m_self.tackleReady && target >= 0
        && DistXZ(m_others[target].pos, m_self.pos) < 3.5f && aimMiss < DirectX::XMConvertToRadians(15.0f))
    {
        m_intent.tackleDown = !m_prevTackleDown;  // 押していたら1フレーム離し、次のフレームで押す(押した瞬間に出るため)
    }
    m_prevTackleDown = m_intent.tackleDown;
}

// 曲射: 盾を構えている敵が4〜15mにいたら、ガードの効かない曲射の爆発を狙う
void DemoBotController::ChooseShotMode(int target, float dt)
{
    m_arcWantTimer = std::max(0.0f, m_arcWantTimer - dt);
    if (m_self.team == PlayerTeam::Gun && m_self.heldWeapon == 0 && target >= 0 && m_others[target].guarding)
    {
        const float d = DistXZ(m_others[target].pos, m_self.pos);
        if (d > 4.0f && d < 15.0f) m_arcWantTimer = 2.0f;
    }
    const bool wantArc = (m_arcWantTimer > 0.0f) && m_self.heldWeapon == 0 && m_chargeTimer <= 0.0f;
    m_intent.shotModeDown = (wantArc != m_self.arcMode) && !m_prevShotModeDown;  // 今の向きと違えば切り替える(押した瞬間で切り替わる)
    m_prevShotModeDown = m_intent.shotModeDown;
}

// 撃つ・ガード・パリィ・リロード(どれも押した瞬間で発動するので、押しっぱなしにせず押し直す)
void DemoBotController::PressButtons(int target, bool finisher, float aimMiss, float dt)
{
    bool fireDown = false;
    bool reloadDown = false;
    // 陣営ではなく、今持っている武器で、撃つかガードするかを決める
    if (m_self.heldWeapon == 0)
    {
        PressGunButtons(target, finisher, aimMiss, dt, fireDown, reloadDown);
    }
    else
    {
        PressShieldButtons(fireDown);
    }
    m_intent.fireDown = fireDown;
    m_intent.reloadDown = reloadDown;
    m_prevFireDown = fireDown;
    m_prevReloadDown = reloadDown;
}

// 銃を持っている時: 撃つ・溜め撃ち・リロード
void DemoBotController::PressGunButtons(int target, bool finisher, float aimMiss, float dt, bool& fireDown, bool& reloadDown)
{
    const Tuning& tu = GetTuning();  // 強さの調整値
    const bool ready = (target >= 0) && (m_reactTimer <= 0.0f) && m_aimRaised && !m_self.reloading
        && (m_self.ammo > 0) && (aimMiss < DirectX::XMConvertToRadians(kFireAlignDeg))
        && !m_lineBlocked;  // 銃口から狙う点までに壁があれば撃たない(遮蔽物に弾を撃ち込むだけになる)
    if (m_chargeTimer > 0.0f)
    {
        // 溜め撃ちの途中: 溜めきるまで押し続け、時間が来たら離して放つ(狙うのをやめたら諦めて離す)
        m_chargeTimer -= dt;
        fireDown = (m_chargeTimer > 0.0f) && m_aimRaised;
        if (!fireDown)
        {
            m_chargeTimer = 0.0f;
            m_fireTimer = tu.fireIntervalMax;
        }
    }
    else if (ready && m_fireTimer <= 0.0f && !m_prevFireDown)
    {
        fireDown = true;
        const float interval = tu.fireIntervalMin + Random::Float01() * std::max(0.0f, tu.fireIntervalMax - tu.fireIntervalMin);
        m_fireTimer = std::max(BalanceConfig::fireCooldown, interval);
        // 銃の陣営(溜め撃ちが得意技)は、相手が盾を構えていて弾が足りる時、そのまま押し続けて溜め撃ちで盾を割りにいく
        const bool shieldUp = m_others[target].guarding;
        // 場外を狙える時: 半分くらいの確率で溜め撃ちを狙って、大きく吹っ飛ばす(いつもだと単調になるので、たまに普通の弾)
        const bool finisherCharge = finisher && Random::Float01() < 0.5f && DistXZ(m_others[target].pos, m_self.pos) < 14.0f;
        if (m_self.team == PlayerTeam::Gun && (shieldUp || finisherCharge) && !m_self.arcMode && m_self.ammo >= BalanceConfig::chargeAmmoCost + 1)
        {
            m_chargeTimer = BalanceConfig::chargeStartDelay + BalanceConfig::chargeTime + 0.08f;
        }
    }
    // 敵が見えていない間に弾が半分以下なら、先にリロードしておく
    if (target < 0 && !m_self.reloading && m_self.ammo <= BalanceConfig::magazineSize / 2 && !m_prevReloadDown)
    {
        reloadDown = true;
    }
}

// 盾を持っている時: ガード・パリィ
void DemoBotController::PressShieldButtons(bool& fireDown)
{
    const Tuning& tu = GetTuning();  // 強さの調整値
    // ガードは「押した瞬間」に出る。ガードしたいのに出ていなければ、1フレーム離して押し直す。
    // 盾の陣営は弾に気付いた時だけ、銃の陣営は追い込まれて盾を持っている間ずっとガードする
    const bool wantGuard = (m_self.team == PlayerTeam::Shield) ? (m_guardHold > 0.0f) : true;
    if (wantGuard)
    {
        fireDown = m_self.guarding || !m_prevFireDown;
    }
    // パリィ(ガードを出した瞬間に出る): パリィを出せる時(空振りの待ち時間が無い時)に、敵の弾がすぐ目の前まで来ていたら、
    // ガードを出し直してパリィの受付を開く。ガード中なら1フレーム離し(次のフレームで押し直す)、ガードしていなければその場で押す
    if (m_self.team == PlayerTeam::Shield && m_self.parryCharge >= 1.0f)
    {
        const Vector3 myChest = m_self.pos + Vector3(0.0f, 1.2f, 0.0f);
        bool shotClose = false;  // パリィで返せる距離まで来た敵の弾があるか
        for (const auto& shot : m_shots)
        {
            // 溜め撃ちの敵がいる間は、パリィを大きな弾のために取っておく(普通の弾はガードで受ける)
            if (m_chargeThreat && !shot.charged) continue;
            const Vector3 toMe = myChest - shot.pos;
            const float dist = toMe.Length();
            // 大きな弾は速いので、少し手前から構える
            const float reach = shot.charged ? tu.parryReach * BalanceConfig::chargeSpeedMultiplier : tu.parryReach;
            if (dist > reach || dist < 0.001f) continue;
            if (shot.vel.Dot(toMe) > 0.0f)
            {
                shotClose = true;
                break;
            }
        }
        if (shotClose && !m_self.parryWindow)
        {
            fireDown = !m_prevFireDown;
        }
    }
}

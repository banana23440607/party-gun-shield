// サーバーの審判(Referee)の中身。宣言と全体の説明は Referee.h。
// 上から順に: 受け取る(状態・発射・着地) → 時間を進める(1刻みの中身) → 爆発・合図を出す → 形の計算(当たり・巻き戻し)
#include "Referee.h"
#include "MapData.h"
#include "BalanceConfig.h"
#include <algorithm>
#include <cmath>

namespace
{
    using Pgs::V3;

    constexpr float kStep = 1.0f / 60.0f;          // 審判の1刻み(秒)
    constexpr float kBulletRadius = 0.25f;         // 弾の当たりの半径(m)。ゲームの普通の弾の大きさと同じ
    constexpr float kMaxRewind = 0.25f;            // 巻き戻しの上限(秒)。回線がとても悪い人だけが得をしないように
    constexpr float kMaxFastForward = 0.15f;       // 弾の先送りの上限(秒)
    constexpr float kMaxDefenderWait = 0.25f;      // 守る側への猶予の上限(秒)
    constexpr double kHistorySeconds = 1.0;        // 状態の記録を残す長さ(秒)。巻き戻しの上限より十分長くしておく

    // 体の向き(rotY、ラジアン)から、モデルの正面(rotY=0 で -Z)の水平の向き(長さ1)を求める
    V3 ForwardOf(float rotY) { return V3(-std::sin(rotY), 0.0f, -std::cos(rotY)); }

    // 角度 a から b へ、割合 t(0〜1)だけ進めた角度(ラジアン)。差を -π〜π に直してから補間するので、
    // 179度と -179度の間は、遠回りせず2度の差としてつなぐ
    float LerpAngle(float a, float b, float t)
    {
        float d = b - a;
        while (d > Pgs::kPi) d -= 2.0f * Pgs::kPi;
        while (d < -Pgs::kPi) d += 2.0f * Pgs::kPi;
        return a + d * t;
    }

    // 弾の種類ごとの、撃った瞬間の速さ(m/秒)。dir は長さ1の撃つ向き。ゲームの InitialBulletVelocity と同じ式
    V3 InitialVelocity(int kind, const V3& dir)
    {
        if (kind == 1) return dir * (BalanceConfig::bulletSpeed * BalanceConfig::chargeSpeedMultiplier);  // 溜め撃ちは速い
        if (kind == 2) return dir * BalanceConfig::arcSpeed + V3(0.0f, BalanceConfig::arcLift, 0.0f);       // 曲射は少し上へ打ち上げる
        return dir * BalanceConfig::bulletSpeed;
    }
}

namespace Pgs
{
    // ---------------------------------------------------------------- 受け取る

    void Referee::SetActive(bool active)
    {
        if (active == m_active) return;
        if (active) m_stats = Stats{};  // 1試合分の数は、試合の始まりで0に戻す
        m_active = active;
        ClearWorld();
        for (auto& [id, t] : m_players) { t.lastKnockBy = -1; t.tackleHits.clear(); t.wasTackling = false; }
    }

    void Referee::ClearWorld()
    {
        m_bullets.clear();
        m_pending.clear();
        ResetBombs();  // 爆弾積み木は元の置き場所に止めて置き直す(転がった先の位置も戻す)
        m_bombResyncTimer = 0.0f;
        m_items.clear();
        m_itemSpawnTimer = 6.0f;  // 最初のアイテムは試合に入ってから(開始待ちの時間も含めて)6秒後(ゲームと同じ)
        m_accum = 0.0f;
        m_captureProgress = 0.0f;
        m_captureDone = false;
        m_captureSendTimer = 0.0f;
        // 試合の時計も最初から。暗転と開始演出の分(kMatchStartWait)だけ待ってから動かす
        m_startWait = kMatchStartWait;
        m_timeRemaining = BalanceConfig::matchTimeLimit;
        m_result = 0;
    }

    void Referee::OnRulesApplied()
    {
        if (m_active && m_startWait > 0.0f) m_timeRemaining = BalanceConfig::matchTimeLimit;
    }

    void Referee::UpdatePlayer(int id, const RefPlayer& p, double now)
    {
        Track& t = m_players[id];
        t.latest = p;
        t.history.emplace_back(now, p);
        while (!t.history.empty() && t.history.front().first < now - kHistorySeconds) t.history.pop_front();  // 古い記録を捨てる
    }

    void Referee::RemovePlayer(int id) { m_players.erase(id); }

    void Referee::SetOneWayLatency(int id, float seconds)
    {
        auto it = m_players.find(id);
        if (it != m_players.end()) it->second.oneWay = std::max(0.0f, seconds);
    }

    void Referee::SetInterpDelay(int id, float seconds)
    {
        auto it = m_players.find(id);
        if (it != m_players.end()) it->second.interpDelay = std::clamp(seconds, 0.0f, 0.3f);
    }

    void Referee::OnFire(int shooterId, int seq, const V3& origin, const V3& dir, int kind, double now)
    {
        if (!m_active) return;
        auto it = m_players.find(shooterId);
        if (it == m_players.end() || !InMatch(it->second.latest)) return;

        Bullet b;
        b.netId = BulletNetId(shooterId, seq);
        b.owner = shooterId;
        b.ownerTeam = it->second.latest.team;
        b.kind = std::clamp(kind, 0, 2);
        b.pos = origin;
        b.vel = InitialVelocity(b.kind, dir.Normalized());
        m_stats.bullets++;

        // 先送り: 合図が届くまでの片道の遅れ(ff 秒)のぶん、1/120 秒ずつ弾を進めておく(撃った人の画面の弾とそろえる)。
        // 壁・爆弾積み木に当たったらそこで終わり。この間も人に当てる(当てないと、片道 50ms なら目の前1mの相手を弾がすり抜ける)。
        // 先送りの途中の弾は「今より、残りの先送りぶん前」の弾なので、相手もその分だけ余計に巻き戻した位置で見る
        float ff = std::clamp(it->second.oneWay, 0.0f, kMaxFastForward);
        const float r = BulletRadius(b.kind);
        const double rewind = Rewind(shooterId);
        while (ff > 0.0f)
        {
            const float dt = std::min(ff, 1.0f / 120.0f);
            ff -= dt;
            if (b.kind == 2) b.vel.y -= BalanceConfig::arcGravity * dt;
            b.pos += b.vel * dt;
            b.age += dt;
            const int bomb = SphereHitsBomb(b.pos, r);
            if (SphereHitsMap(b.pos, r) || bomb >= 0)
            {
                if (b.kind == 2) Explode(b.pos, BalanceConfig::arcBlastRadius, BalanceConfig::arcBlastAdd, BalanceConfig::arcBlastBase, b.owner, b.ownerTeam, -1);
                else if (bomb >= 0)
                {
                    // 撃たれた爆弾積み木は火が付き、弾の向きへ転がる
                    IgniteBomb(bomb, b.owner, b.ownerTeam, BalanceConfig::bombFuseTime);
                    KickBomb(bomb, b.vel, BalanceConfig::bombShotRollSpeed);
                }
                Emit({ EvBulletGone, b.owner, SeqOf(b.netId), 0.0f, b.pos, V3(), 0 });
                return;
            }
            if (HitPlayers(b, now - ff - rewind, now)) return;
        }
        m_bullets.push_back(b);
    }

    void Referee::OnSpringLand(int id, const V3& pos)
    {
        if (!m_active) return;
        auto it = m_players.find(id);
        if (it == m_players.end() || !InMatch(it->second.latest)) return;
        // 着地した所で爆発(跳ねた本人は巻き込まない)。ほかの人の画面にも爆発の見た目を出す(BlastFx の種類 2=ばね床)
        Explode(pos, BalanceConfig::springBlastRadius, BalanceConfig::springBlastAdd, BalanceConfig::springBlastBase, id, it->second.latest.team, id);
        Emit({ EvBlastFx, id, -1, BalanceConfig::springBlastRadius, pos, V3(), 2 });
    }

    std::vector<RefEvent> Referee::TakeEvents()
    {
        std::vector<RefEvent> out;
        out.swap(m_out);
        return out;
    }

    // ---------------------------------------------------------------- 時間を進める

    void Referee::Tick(double now)
    {
        if (m_lastTick < 0.0) m_lastTick = now;
        // 前に呼ばれてからの時間。サーバーが止まっていた時に一度に進めすぎないよう、0.25 秒(15刻み)までにする
        const float elapsed = static_cast<float>(std::clamp(now - m_lastTick, 0.0, 0.25));
        m_lastTick = now;
        if (!m_active) return;
        if (m_bombs.size() != MapData::Bombs().size()) ResetBombs();  // マップの大きさが変わって、爆弾積み木の数が変わった

        // 決まった長さ(kStep)の刻みで進める。刻みに満たない端数は m_accum に残して次へ持ち越す。
        // 各刻みの時刻は「now から、まだ残っている端数を引いた時刻」
        m_accum += elapsed;
        while (m_accum >= kStep)
        {
            m_accum -= kStep;
            Step(now - m_accum, kStep);
        }
    }

    void Referee::Step(double now, float dt)
    {
        StepBullets(now, dt);
        ResolvePending(now);
        StepBombs(dt);
        StepTackles();
        StepStars(dt);
        StepBowling(now, dt);
        StepItems(dt);
        StepCapture(dt);
    }

    // 拠点の制圧ゲージ・残り時間・決着を進め、1秒に10回、全員へ送る
    void Referee::StepCapture(float dt)
    {
        // 試合に入ってから、暗転と開始演出が終わる(全員が動けるようになる)まで、時間を止めておく
        if (m_startWait > 0.0f)
        {
            m_startWait = std::max(0.0f, m_startWait - dt);
            if (m_startWait <= 0.0f) m_captureSendTimer = 0.0f;  // 時間が動き出したことを、すぐ知らせる
        }
        const bool clockRunning = m_startWait <= 0.0f && m_result == 0;  // 時間が動いているか

        // 拠点の中にいる人数を、全員の今の位置(サーバーに届いた一番新しい位置)で数え、制圧ゲージを進める・戻す
        if (clockRunning && !m_captureDone)
        {
            const V3 center = MapData::BaseCenter();
            const float radius = MapData::BaseRadius();
            int gun = 0, shield = 0;  // 拠点の中の、銃の陣営・盾の陣営の人数
            for (const auto& [id, t] : m_players)
            {
                const RefPlayer& p = t.latest;
                if (!InMatch(p)) continue;
                // 盾の陣営の1人ずつが、落ちていた・拠点の中・近く(縁から5m)・遠くの、どこにいたかを数える(釣り合いを調べるため)
                if (p.team == 1)
                {
                    const float d = DistXZ(p.pos, center);
                    if (!p.alive) m_stats.shieldDown += dt;
                    else if (d <= radius) m_stats.shieldIn += dt;
                    else if (d <= radius + 5.0f) m_stats.shieldNear += dt;
                    else m_stats.shieldFar += dt;
                }
                if (!p.alive) continue;
                if (DistXZ(p.pos, center) > radius) continue;
                if (p.team == 0) gun++;
                else if (p.team == 1) shield++;
            }
            // 進め方はゲーム(審判なしの時のホスト)と同じ式。1秒あたりの量に、この刻みの時間(倍速込み)を掛ける
            const float step = dt * m_captureTimeScale;
            // 拠点の様子を数える(釣り合いを調べるため)
            if (gun > 0 && shield == 0) m_stats.zoneGunOnly += dt;
            else if (gun == 0 && shield > 0) m_stats.zoneShieldOnly += dt;
            else if (gun > 0 && shield > 0) m_stats.zoneBoth += dt;
            else m_stats.zoneEmpty += dt;
            if (shield == 0 && gun > 0)
            {
                // 銃の陣営だけ: 1人あたりの速さ × 人数(上限 baseCaptureMaxAttackers 人)で進む
                m_captureProgress += BalanceConfig::baseCaptureRatePerAttacker * static_cast<float>(std::min(gun, BalanceConfig::baseCaptureMaxAttackers)) * step;
            }
            else if (shield > 0 && gun >= shield)
            {
                // 押し合いで、銃の陣営が同じ人数以上: (人数の差+1) に比例した遅い速さで進む(上限 contestedCaptureRateMax)
                m_captureProgress += std::min(BalanceConfig::contestedCaptureRatePerExtra * static_cast<float>(gun - shield + 1), BalanceConfig::contestedCaptureRateMax) * step;
            }
            else
            {
                // 進まない時は戻る: 銃の陣営がいなければ少しずつ戻り、盾の陣営の方が多ければ押し戻される(両方なら足し合わせる)
                float down = 0.0f;  // 1秒あたりに戻る量
                if (gun == 0) down += BalanceConfig::baseCaptureDecayRate;
                if (shield > 0 && gun <= shield) down += BalanceConfig::defenderPushbackRate;
                m_captureProgress = std::max(0.0f, m_captureProgress - down * step);
            }
            if (m_captureProgress >= 100.0f)
            {
                m_captureProgress = 100.0f;
                m_captureDone = true;
                m_captureSendTimer = 0.0f;  // 制圧の完了はすぐ知らせる
            }
        }

        // 残り時間を減らし、決着を決める。制圧が完了したら銃の陣営、時間切れなら盾の陣営の勝ち
        if (clockRunning)
        {
            m_timeRemaining = std::max(0.0f, m_timeRemaining - dt * m_captureTimeScale);
            if (m_captureDone) m_result = 1;
            else if (m_timeRemaining <= 0.0f) m_result = 2;
            if (m_result != 0) m_captureSendTimer = 0.0f;  // 決着はすぐ知らせる
        }

        // 0.1 秒ごとに、制圧ゲージ・残り時間・決着・時間が動いているかを全員へ送る(CaptureState の欄の意味は GameEventType を見る)
        m_captureSendTimer -= dt;
        if (m_captureSendTimer <= 0.0f)
        {
            m_captureSendTimer = 0.1f;
            Emit({ EvCaptureState, -1, -1, m_captureProgress, V3(m_timeRemaining, static_cast<float>(m_result), clockRunning ? 1.0f : 0.0f), V3(), m_captureDone ? 1 : 0 });
        }
    }

    // 弾を1刻み進める: 撃ち落とし → 動かす → 地形・爆弾積み木 → 人、の順に見る
    void Referee::StepBullets(double now, float dt)
    {
        // 撃ち落とし: パリィ返しの弾と、パリィ返しでない弾(普通・溜め撃ち・曲射)が、この刻みの間に parryCancelRadius より近づいたら、両方消える。
        // 2つの弾の差 p と速さの差 v から、一番近づく時刻 t = -p·v / |v|²(0〜dt に収める)を求め、その時の距離 |p + v·t| で見る
        std::vector<bool> removed(m_bullets.size(), false);
        for (size_t i = 0; i < m_bullets.size(); i++)
        {
            if (removed[i] || !m_bullets[i].homing) continue;
            for (size_t j = 0; j < m_bullets.size(); j++)
            {
                if (j == i || removed[j] || m_bullets[j].homing) continue;
                const V3 p = m_bullets[i].pos - m_bullets[j].pos;
                const V3 v = m_bullets[i].vel - m_bullets[j].vel;
                const float vv = v.Dot(v);
                const float t = (vv > 1e-6f) ? std::clamp(-p.Dot(v) / vv, 0.0f, dt) : 0.0f;
                if ((p + v * t).LengthSq() > BalanceConfig::parryCancelRadius * BalanceConfig::parryCancelRadius) continue;
                removed[i] = removed[j] = true;
                Emit({ EvBulletGone, m_bullets[i].owner, SeqOf(m_bullets[i].netId), 0.0f, m_bullets[i].pos, V3(), 0 });
                Emit({ EvBulletGone, m_bullets[j].owner, SeqOf(m_bullets[j].netId), 0.0f, m_bullets[j].pos, V3(), 0 });
                break;
            }
        }

        std::vector<Bullet> next;  // この刻みの後も残る弾
        next.reserve(m_bullets.size());
        const size_t count = removed.size();  // パリィで途中に足された弾(m_bullets の後ろ)は、この刻みでは動かさない(次の刻みから)
        for (size_t i = 0; i < count; i++)
        {
            if (removed[i]) continue;
            Bullet b = m_bullets[i];
            const float r = BulletRadius(b.kind);

            // パリィ返しの弾は、撃った人の今の胸へ向き直りながら戻る(速さの大きさはそのまま)
            if (b.homing)
            {
                auto owner = m_players.find(b.owner);
                if (owner != m_players.end())
                {
                    const V3 to = ChestOf(owner->second.latest) - b.pos;
                    if (to.LengthSq() > 1e-4f) b.vel = to.Normalized() * b.vel.Length();
                }
            }
            if (b.kind == 2 && !b.homing) b.vel.y -= BalanceConfig::arcGravity * dt;  // 曲射は重力で落ちる
            b.pos += b.vel * dt;
            b.age += dt;
            if (b.age >= BalanceConfig::bulletLifeTime) continue;  // 寿命(ゲームも同じ時間で消す)

            const bool arcBlast = (b.kind == 2 && !b.homing);  // 当たった所で爆発する曲射の弾か

            // 地形・爆弾積み木
            const int bomb = SphereHitsBomb(b.pos, r);
            if (SphereHitsMap(b.pos, r) || bomb >= 0)
            {
                if (arcBlast) Explode(b.pos, BalanceConfig::arcBlastRadius, BalanceConfig::arcBlastAdd, BalanceConfig::arcBlastBase, b.owner, b.ownerTeam, -1);
                else if (bomb >= 0)
                {
                    // 撃たれた爆弾積み木は火が付き、弾の向きへ転がる(火が付いている物を撃つと、撃ち直した向きへ転がる)
                    IgniteBomb(bomb, b.owner, b.ownerTeam, BalanceConfig::bombFuseTime);
                    KickBomb(bomb, b.vel, BalanceConfig::bombShotRollSpeed);
                }
                Emit({ EvBulletGone, b.owner, SeqOf(b.netId), 0.0f, b.pos, V3(), 0 });
                continue;
            }

            // 人: 撃った人が見ていた時刻まで巻き戻した位置で見る
            if (!HitPlayers(b, now - Rewind(b.owner), now)) next.push_back(b);
        }
        // パリィで増えた弾(DecideBulletOnPlayer が m_bullets の後ろへ足した分)も残す
        for (size_t i = removed.size(); i < m_bullets.size(); i++) next.push_back(m_bullets[i]);
        m_bullets.swap(next);
    }

    bool Referee::HitPlayers(const Bullet& b, double seenAt, double now)
    {
        // 当たった人を1人探す(最初に見つかった人だけ)
        const float r = BulletRadius(b.kind);
        int hitId = -1;
        for (const auto& [id, track] : m_players)
        {
            if (!InMatch(track.latest)) continue;
            if (id == b.parriedBy) continue;  // 跳ね返した本人には当てない
            // 撃った本人には当てない(パリィ返しの弾だけは当たる)。撃った人の味方にも当てない
            if (id == b.owner ? !b.homing : track.latest.team == b.ownerTeam) continue;
            RefPlayer seen;  // 撃った人の画面に映っていた、その人の状態
            if (!StateAt(id, seenAt, seen)) seen = track.latest;
            if (!seen.alive || !track.latest.alive) continue;
            if (SphereHitsPlayer(b.pos, r, seen)) { hitId = id; break; }
        }
        if (hitId < 0) return false;

        Emit({ EvBulletGone, b.owner, SeqOf(b.netId), 0.0f, b.pos, V3(), 0 });
        const Track& target = m_players[hitId];
        if (b.kind == 2 && !b.homing && target.latest.heldWeapon != 1)
        {
            // 曲射は、盾を持っていない人に当たるとその場で爆発する。
            // 盾を持っている人は、下で結果を待ってから、パリィなら跳ね返す(曲射を防げるのはパリィだけ)
            Explode(b.pos, BalanceConfig::arcBlastRadius, BalanceConfig::arcBlastAdd, BalanceConfig::arcBlastBase, b.owner, b.ownerTeam, -1);
            return true;
        }
        // 守る側への猶予: 盾を持っている人には、パリィの操作が届くまで結果を待つ。
        // 待つ長さ = 片道の遅れ × 2(弾がその人の画面に映るまで+操作がサーバーに届くまで)+ 20ms(上限 kMaxDefenderWait)
        const float wait = (target.latest.heldWeapon == 1) ? std::clamp(target.oneWay * 2.0f + 0.02f, 0.0f, kMaxDefenderWait) : 0.0f;
        if (wait > 0.005f)
        {
            m_pending.push_back({ b, hitId, now, now + wait });
        }
        else
        {
            DecideBulletOnPlayer(b, hitId, now, false, now);
        }
        return true;
    }

    // 守る側への猶予が過ぎた当たりの結果を決める
    void Referee::ResolvePending(double now)
    {
        std::vector<PendingHit> keep;  // まだ待つ
        std::vector<PendingHit> due;   // 今決める
        for (auto& p : m_pending) (p.decideAt <= now ? due : keep).push_back(p);
        m_pending.swap(keep);
        for (const auto& p : due) DecideBulletOnPlayer(p.bullet, p.target, now, true, p.contactTime);
    }

    void Referee::DecideBulletOnPlayer(const Bullet& b, int targetId, double now, bool waited, double contactTime)
    {
        auto it = m_players.find(targetId);
        if (it == m_players.end()) return;
        const RefPlayer latest = it->second.latest;
        if (!latest.alive) return;  // 待っている間に落ちた
        RefPlayer seen;  // 撃った人の画面に映っていた、当たった時のその人の状態
        if (!StateAt(targetId, contactTime - Rewind(b.owner), seen)) seen = latest;

        // 盾の正面から来たか。撃った人が見ていた向きと今の向きの、どちらかで正面なら正面とする(守る側に寄せる)。
        // 正面 = 体の正面と「胸から弾への向き」の内積が guardArcCosThreshold 以上(0.5 なら左右60度ずつ)。
        // 曲射は上から落ちてくるので、高さの差は見ずに水平の向きだけで見る(真上から落ちてきた時は正面とみなす)
        const bool arc = (b.kind == 2 && !b.homing);  // 当たった所で爆発する曲射の弾か
        V3 toBullet = b.pos - ChestOf(seen);
        if (arc) toBullet = toBullet.Flat();
        const bool overhead = arc && toBullet.LengthSq() < 1e-4f;  // 真上から落ちてきた
        toBullet = toBullet.Normalized();
        const bool facing = overhead || std::max(ForwardOf(seen.rotY).Dot(toBullet), ForwardOf(latest.rotY).Dot(toBullet)) >= BalanceConfig::guardArcCosThreshold;
        // パリィ: 正面で、パリィの受付が(当たった時・今・その間のどこかで)開いていた。ブロック: パリィでなく、正面でガードしていた
        const bool parry = facing && (seen.parryWindow || latest.parryWindow || ParryWithin(targetId, contactTime, now));
        const bool block = !parry && facing && (seen.guarding || latest.guarding);
        if (waited) m_stats.waitedHits++;

        // 曲射はパリィでだけ跳ね返せる。パリィにならなければ、ガードしていてもその場で爆発する
        if (arc && !parry)
        {
            Explode(b.pos, BalanceConfig::arcBlastRadius, BalanceConfig::arcBlastAdd, BalanceConfig::arcBlastBase, b.owner, b.ownerTeam, -1);
            return;
        }

        if (parry)
        {
            // 盾の正面(fwd)を面の向きにして弾を跳ね返す: 反射 = in − 2(in·fwd)fwd。速さの大きさはそのまま。
            // 跳ね返した弾はパリィ返しの弾として撃った人へ向かう。全員の画面の弾をそろえる合図(BulletUpdate)と、パリィの合図を出す
            const V3 fwd = ForwardOf(latest.rotY);
            const float speed = b.vel.Length();
            const V3 in = b.vel.Normalized();
            Bullet r = b;
            r.vel = (in - fwd * (2.0f * in.Dot(fwd))).Normalized() * speed;
            r.homing = true;
            r.parriedBy = targetId;
            r.pos = b.pos + fwd * (BulletRadius(b.kind) + 0.2f);  // 盾から少し離して、すぐ同じ人に当たらないようにする
            r.age = 0.0f;
            m_bullets.push_back(r);
            Emit({ EvBulletUpdate, b.owner, SeqOf(r.netId), static_cast<float>(targetId), r.pos, r.vel, 1 });
            Emit({ EvParry, b.owner, targetId, 0.0f, b.pos, V3(), b.kind });
            m_stats.parries++;
            return;
        }
        if (block)
        {
            // ブロック: 盾の耐久を減らす合図と、ふっとび%を増やさずに少しだけ押す吹っ飛ばし(原因=ガード)を出す
            const bool charged = (b.kind == 1);
            const float shieldDamage = BalanceConfig::shieldBlockDamage * (charged ? BalanceConfig::chargeShieldDamageMultiplier : 1.0f);
            Emit({ EvShieldHit, b.owner, targetId, shieldDamage, b.pos, V3(), b.kind });
            const float base = charged ? BalanceConfig::chargedKnockBase : BalanceConfig::bulletKnockBase;
            EmitKnock(targetId, b.owner, b.vel, 0.0f, base * BalanceConfig::guardKnockScale, CauseGuard);
            m_stats.blocks++;
            return;
        }

        // ガード無しで当たった: パリィ返しの弾なら原因はパリィ返し(手柄は跳ね返した人)、溜め撃ちは重い一発
        int cause = CauseShot;
        int attacker = b.owner;
        float add = BalanceConfig::bulletKnockAdd;
        float base = BalanceConfig::bulletKnockBase;
        if (b.homing)
        {
            cause = CauseCounter;
            attacker = (b.parriedBy >= 0) ? b.parriedBy : b.owner;
            add = BalanceConfig::counterKnockAdd;
            base = BalanceConfig::counterKnockBase;
        }
        else if (b.kind == 1)
        {
            cause = CauseCharged;
            add = BalanceConfig::chargedKnockAdd;
            base = BalanceConfig::chargedKnockBase;
        }
        EmitKnock(targetId, attacker, b.vel, add, base, cause);
        m_stats.hits++;
    }

    // 爆弾積み木を1刻み進める。① 体で押して転がす → ② 爆弾積み木どうしを押し離す
    // → ③ 導火線・相手にぶつかった・位置を送る → ④ 止まっている物の位置を送り直す、の順
    void Referee::StepBombs(float dt)
    {
        constexpr float kSendInterval = 0.2f;  // 転がっている間に位置を送る間隔(秒)
        // ① 体で押して、転がす(落ちた物はここで片付ける)
        for (size_t i = 0; i < m_bombs.size(); i++)
        {
            BombState& s = m_bombs[i];
            if (s.state == 2)
            {
                s.timer -= dt;
                if (s.timer <= 0.0f)
                {
                    // 元の置き場所に戻す(ゲームも同じ時間で戻すので、合図は送らない)
                    s = BombState{};
                    if (i < MapData::Bombs().size()) s.body.pos = MapData::Bombs()[i];
                    s.body.angle = BombRoll::HomeAngle(i);
                }
                continue;
            }

            PushBombsByBodies(i);  // 体で押す(火は付けない)
            const bool fell = BombRoll::Step(s.body, dt);
            if (fell)
            {
                // 落とし穴・場外へ落ちた: 火が付いていればその場で爆発、付いていなければ消えて、しばらくして元の場所に戻る
                if (s.state == 1) { ExplodeBomb(i); continue; }
                s.state = 2;
                s.timer = BalanceConfig::bombRespawnTime;
                EmitBombMove(i, 1);
                continue;
            }
        }

        // ② 爆弾積み木どうしが重ならないように押し離す。ぶつかって速さが 0.5m/秒 より大きく変わった物は、すぐ全員へ知らせる
        {
            std::vector<BombRoll::Body*> bodies;  // 消えていない爆弾積み木
            std::vector<size_t> indices;          // その番号
            for (size_t i = 0; i < m_bombs.size(); i++)
            {
                if (m_bombs[i].state == 2) continue;
                bodies.push_back(&m_bombs[i].body);
                indices.push_back(i);
            }
            std::vector<V3> before;  // 押し離す前の速さ
            for (const auto* b : bodies) before.push_back(b->vel);
            if (BombRoll::SeparatePairs(bodies))
            {
                for (size_t k = 0; k < bodies.size(); k++)
                {
                    const float dvx = bodies[k]->vel.x - before[k].x, dvz = bodies[k]->vel.z - before[k].z;
                    if (dvx * dvx + dvz * dvz > 0.25f) { EmitBombMove(indices[k], 0); m_bombs[indices[k]].sendTimer = kSendInterval; }
                }
            }
        }

        // ③ 導火線・相手にぶつかった・位置を送る
        for (size_t i = 0; i < m_bombs.size(); i++)
        {
            BombState& s = m_bombs[i];
            if (s.state == 2) continue;
            if (s.state == 1)
            {
                s.timer -= dt;
                // 火が付いて転がっている爆弾積み木が相手にぶつかったら、導火線を待たずにその場で爆発する
                if (s.timer <= 0.0f || BombTouchesEnemy(s)) { ExplodeBomb(i); continue; }
            }

            // 転がっている間は 0.2 秒ごと、止まった時に1回、位置と速さを送る(ゲームは続きを同じ式で転がす)
            const bool rolling = BombRoll::IsRolling(s.body);
            if (rolling)
            {
                s.sendTimer -= dt;
                if (s.sendTimer <= 0.0f) { EmitBombMove(i, 0); s.sendTimer = kSendInterval; }
            }
            else if (s.wasRolling)
            {
                EmitBombMove(i, 0);
            }
            s.wasRolling = rolling;
        }

        // ④ 置き場所から動いて止まっている爆弾積み木の位置を、2秒ごとに全員へ送り直す。
        // 止まった時の知らせは1回だけなので、試合の途中で入った人・つなぎ直した人(試合に入る時に爆弾積み木を置き場所へ戻す)には
        // 転がった先が届かず、その人の画面だけ元の置き場所に見え続けてしまう(撃っても、サーバーでは当たらない)。
        // 自分の画面だけで「落ちた」と先に決めて消した人にも、サーバーではまだ残っていることがこれで届く
        constexpr float kResyncInterval = 2.0f;  // 送り直す間隔(秒)
        m_bombResyncTimer -= dt;
        if (m_bombResyncTimer <= 0.0f)
        {
            m_bombResyncTimer = kResyncInterval;
            const auto& home = MapData::Bombs();  // 元の置き場所
            for (size_t i = 0; i < m_bombs.size(); i++)
            {
                const BombState& s = m_bombs[i];
                if (s.state == 2 || BombRoll::IsRolling(s.body)) continue;  // 消えている・転がっている(転がっている間は 0.2 秒ごとに送っている)
                const bool atHome = (i < home.size()) && DistXZ(s.body.pos, home[i]) < 0.01f
                    && std::fabs(s.body.angle - BombRoll::HomeAngle(i)) < 0.001f;
                if (!atHome) EmitBombMove(i, 0);
            }
        }
    }

    void Referee::ResetBombs()
    {
        const auto& home = MapData::Bombs();  // 元の置き場所
        m_bombs.assign(home.size(), BombState{});
        for (size_t i = 0; i < home.size(); i++)
        {
            m_bombs[i].body.pos = home[i];
            m_bombs[i].body.angle = BombRoll::HomeAngle(i);  // 置き場所ごとに少し回してある(ゲームと同じ)
        }
    }

    void Referee::KickBomb(int index, const V3& dir, float speed)
    {
        if (index < 0 || index >= static_cast<int>(m_bombs.size()) || m_bombs[index].state == 2) return;
        BombRoll::Kick(m_bombs[index].body, dir, speed);
        EmitBombMove(static_cast<size_t>(index), 0);
        m_bombs[index].sendTimer = 0.2f;
        m_bombs[index].wasRolling = true;
    }

    void Referee::PushBombsByBodies(size_t index)
    {
        BombState& s = m_bombs[index];
        for (const auto& [id, t] : m_players)
        {
            const RefPlayer& p = t.latest;
            if (!InMatch(p) || !p.alive) continue;
            V3 pushDir;
            if (!BombRoll::BodyTouches(s.body, p.pos, p.rotY, BalanceConfig::BodyScaleFromFlags(p.weaponFlags), pushDir)) continue;
            // 速さが 1.5m/秒 より大きく変わった時だけ、すぐ知らせる(押し続けている間、毎刻み送らないように)
            const V3 before = s.body.vel;
            BombRoll::Kick(s.body, pushDir, BalanceConfig::bombPushRollSpeed);
            const float dvx = s.body.vel.x - before.x;
            const float dvz = s.body.vel.z - before.z;
            if (dvx * dvx + dvz * dvz > 1.5f * 1.5f) { EmitBombMove(index, 0); s.sendTimer = 0.2f; }
        }
    }

    bool Referee::BombTouchesEnemy(const BombState& s) const
    {
        // bombContactSpeed(m/秒)より遅い時は、ぶつかっても爆発しない(止まりかけの爆弾積み木に、相手が触れただけでは爆発させない)
        const float vx = s.body.vel.x, vz = s.body.vel.z;
        if (vx * vx + vz * vz < BalanceConfig::bombContactSpeed * BalanceConfig::bombContactSpeed) return false;
        for (const auto& [id, t] : m_players)
        {
            const RefPlayer& p = t.latest;
            if (!InMatch(p) || !p.alive || p.team == s.igniterTeam || p.team == 2) continue;
            V3 pushDir;
            if (BombRoll::BodyTouches(s.body, p.pos, p.rotY, BalanceConfig::BodyScaleFromFlags(p.weaponFlags), pushDir)) return true;
        }
        return false;
    }

    void Referee::ExplodeBomb(size_t index)
    {
        BombState& s = m_bombs[index];
        const V3 pos = s.body.pos;  // 爆発する場所(転がった先の足元)
        const int igniter = s.igniter;
        const int igniterTeam = s.igniterTeam;
        s.state = 2;
        s.timer = BalanceConfig::bombRespawnTime;
        s.body.vel = V3(0.0f, 0.0f, 0.0f);
        // 爆発した場所を全員へ知らせる(導火線より早く爆発した時も、全員の画面で同じ所・同じ時に爆発させる)
        EmitBombMove(index, 2);
        Explode(pos + V3(0.0f, MapData::kBombSize * 0.5f, 0.0f), BalanceConfig::bombBlastRadius,
            BalanceConfig::bombBlastAdd, BalanceConfig::bombBlastBase, igniter, igniterTeam, -1);
        // 拠点を揺らす: 盾の陣営が火を付けた爆弾積み木が拠点の中で爆発したら、制圧ゲージを bombBaseShake だけ戻す
        if (igniterTeam == 1 && !m_captureDone && m_result == 0
            && DistXZ(pos, MapData::BaseCenter()) <= MapData::BaseRadius())
        {
            m_captureProgress = std::max(0.0f, m_captureProgress - BalanceConfig::bombBaseShake);
            m_captureSendTimer = 0.0f;  // 戻った制圧ゲージを、すぐ全員へ知らせる
        }
    }

    void Referee::EmitBombMove(size_t index, int kind)
    {
        const BombState& s = m_bombs[index];
        Emit({ EvBombMove, -1, static_cast<int>(index), s.body.angle, s.body.pos, s.body.vel, kind });  // damage の欄に向き(ラジアン)を入れる
    }

    // 突進が当たったかを見る。突進中の人の前にいる相手に触れたら、1回だけ吹っ飛ばす
    void Referee::StepTackles()
    {
        for (auto& [id, t] : m_players)
        {
            const RefPlayer& me = t.latest;
            const bool tackling = (me.weaponFlags & WeaponFlag::Tackling) && me.alive && InMatch(me);
            if (tackling && !t.wasTackling) t.tackleHits.clear();  // 突進を出した瞬間に、当てた相手を空にする
            t.wasTackling = tackling;
            if (!tackling) continue;

            // 突進の向き: 最後の2つの記録から求めた速さが 2m/秒 より速ければ、動いている向き。止まって見える時は体の正面
            V3 dir = ForwardOf(me.rotY);
            if (t.history.size() >= 2)
            {
                const auto& a = t.history[t.history.size() - 2];
                const auto& b = t.history.back();
                const double span = b.first - a.first;
                if (span > 1e-3)
                {
                    const V3 v = (b.second.pos - a.second.pos).Flat() / static_cast<float>(span);
                    if (v.Length() > 2.0f) dir = v.Normalized();
                }
            }
            // 届く距離 = 自分の体の半径 + 相手の体の半径 + 0.5m(体の半径 = 幅と奥行の大きい方の半分 × 体の大きさの倍率)
            const float myRadius = std::max(BalanceConfig::playerWidth, BalanceConfig::playerDepth) * 0.5f * BalanceConfig::BodyScaleFromFlags(me.weaponFlags);
            for (const auto& [otherId, o] : m_players)
            {
                const RefPlayer& p = o.latest;
                if (otherId == id || !InMatch(p) || !p.alive || p.team == me.team || p.team == 2) continue;
                if (std::find(t.tackleHits.begin(), t.tackleHits.end(), otherId) != t.tackleHits.end()) continue;
                const V3 to = (p.pos - me.pos).Flat();
                const float dist = to.Length();
                const float reach = myRadius + std::max(BalanceConfig::playerWidth, BalanceConfig::playerDepth) * 0.5f * BalanceConfig::BodyScaleFromFlags(p.weaponFlags) + 0.5f;
                if (dist > reach) continue;
                if (dist > 0.01f && dir.Dot(to / dist) < 0.2f) continue;  // 前にいる相手だけ(突進の向きから左右約78度まで)
                const bool jumbo = (me.weaponFlags & WeaponFlag::Jumbo) != 0;  // ジャンボの突進は強い
                EmitKnock(otherId, id, dir, jumbo ? BalanceConfig::jumboTackleAdd : BalanceConfig::tackleKnockAdd,
                    jumbo ? BalanceConfig::jumboTackleBase : BalanceConfig::tackleKnockBase, CauseTackle);
                t.tackleHits.push_back(otherId);
                // 1刻みに当てるのは1人だけ。審判は突進を止めない(突進した人のゲームが、自分の突進が当たった合図を受けて止め、
                // 状態の Tackling の印が消えた時に終わる。合図が届くまでの間は、次の刻みで別の相手にも当たりうる)
                break;
            }
        }
    }

    // スター: スターが効いている人(WeaponFlag::Star)に触れた敵は、突進と同じ原因で吹っ飛ぶ。
    // 同じ相手には 0.6 秒あけてから(触れている間ずっと吹っ飛ばし続けないように)
    void Referee::StepStars(float dt)
    {
        for (auto& [id, t] : m_players)
        {
            for (auto& [otherId, cd] : t.starCooldown) cd = std::max(0.0f, cd - dt);
            const RefPlayer& me = t.latest;
            if (!(me.weaponFlags & WeaponFlag::Star) || !me.alive || !InMatch(me)) continue;
            const float myRadius = std::max(BalanceConfig::playerWidth, BalanceConfig::playerDepth) * 0.5f * BalanceConfig::BodyScaleFromFlags(me.weaponFlags);
            for (const auto& [otherId, o] : m_players)
            {
                const RefPlayer& p = o.latest;
                if (otherId == id || !InMatch(p) || !p.alive || p.team == me.team || p.team == 2) continue;
                auto cd = t.starCooldown.find(otherId);
                if (cd != t.starCooldown.end() && cd->second > 0.0f) continue;
                const V3 to = (p.pos - me.pos).Flat();
                const float dist = to.Length();
                const float reach = myRadius + std::max(BalanceConfig::playerWidth, BalanceConfig::playerDepth) * 0.5f * BalanceConfig::BodyScaleFromFlags(p.weaponFlags) + 0.3f;
                if (dist > reach) continue;
                const V3 dir = (dist > 0.01f) ? to / dist : ForwardOf(me.rotY);
                EmitKnock(otherId, id, dir, BalanceConfig::starKnockAdd, BalanceConfig::starKnockBase, CauseTackle);
                t.starCooldown[otherId] = 0.6f;
            }
        }
    }

    // 巻き込み: bowlingSpeed より速く吹っ飛んでいる人がぶつかったら、ぶつかられた人も吹っ飛ばす(同じ人が続けて起こすのは 0.6 秒あけて)
    void Referee::StepBowling(double now, float dt)
    {
        for (auto& [id, t] : m_players)
        {
            t.bowlCooldown = std::max(0.0f, t.bowlCooldown - dt);
            const RefPlayer& me = t.latest;
            if (!(me.weaponFlags & WeaponFlag::Flying) || !me.alive || !InMatch(me) || t.bowlCooldown > 0.0f || t.history.size() < 2) continue;

            // 吹っ飛んでいる速さを、約 60ms 以上前の記録との位置の差から求める(その記録が 0.3 秒より古ければ、求めない)
            const auto& last = t.history.back();
            const std::pair<double, RefPlayer>* past = nullptr;
            for (auto it = t.history.rbegin(); it != t.history.rend(); ++it)
            {
                if (it->first <= last.first - 0.06) { past = &*it; break; }
            }
            if (past == nullptr || last.first - past->first > 0.3) continue;
            const V3 vel = (last.second.pos - past->second.pos).Flat() / static_cast<float>(last.first - past->first);
            const float speed = vel.Length();
            if (speed <= BalanceConfig::bowlingSpeed) continue;
            (void)now;

            const float myRadius = std::max(BalanceConfig::playerWidth, BalanceConfig::playerDepth) * 0.5f * BalanceConfig::BodyScaleFromFlags(me.weaponFlags);
            for (const auto& [otherId, o] : m_players)
            {
                const RefPlayer& p = o.latest;
                if (otherId == id || !InMatch(p) || !p.alive || p.team == 2) continue;
                V3 to = (p.pos - me.pos).Flat();
                const float reach = myRadius + std::max(BalanceConfig::playerWidth, BalanceConfig::playerDepth) * 0.5f * BalanceConfig::BodyScaleFromFlags(p.weaponFlags) + 0.3f;
                if (to.Length() > reach || std::fabs(p.pos.y - me.pos.y) > 1.5f) continue;  // 横に届かない・高さが 1.5m より離れている
                const bool enemy = (p.team != me.team);
                // 強さの割合 share(0.3〜1)= 速さ / 14m/秒。増えるふっとび% = 4 + 8×share(味方は0、押されるだけ)、基本の距離 = 1.2 + 3.2×share(m)
                const float share = std::clamp(speed / 14.0f, 0.3f, 1.0f);
                V3 dir = vel.Normalized();
                if (to.LengthSq() > 1e-4f) dir = dir * 0.6f + to.Normalized() * 0.4f;  // 進む向きと、ぶつかった向きの間へはじく
                // 手柄は、ぶつかってきた人を吹っ飛ばした人(いなければ本人)。
                // EmitKnock を通さずに出すので、ダンベル(手柄の人の分なので掛けない)などの補正は掛からない
                const int credit = (t.lastKnockBy >= 0) ? t.lastKnockBy : id;
                RefEvent e{ EvKnock, credit, otherId, enemy ? (4.0f + 8.0f * share) : 0.0f, V3(1.2f + 3.2f * share, 0.0f, 0.0f), dir.Flat().Normalized(), CauseBowling };
                if (e.dir.LengthSq() < 1e-6f) continue;
                Emit(e);
                m_stats.knocks++;
                if (e.damage > 0.0f) m_players[otherId].lastKnockBy = credit;
                t.bowlCooldown = 0.6f;
                break;
            }
        }
    }

    // アイテム: 古い物を消す → 決まった間隔で出す → 触れた人が拾う
    void Referee::StepItems(float dt)
    {
        for (auto& item : m_items) item.age += dt;
        m_items.erase(std::remove_if(m_items.begin(), m_items.end(),
            [](const Item& i) { return i.age >= BalanceConfig::itemLifeTime; }), m_items.end());

        // itemSpawnInterval 秒ごとに、空いている置き場所(1.5m 以内にアイテムが無い所)へ1つ出す(同時に出ている数は itemMaxActive まで)
        m_itemSpawnTimer -= dt;
        if (m_itemSpawnTimer <= 0.0f)
        {
            m_itemSpawnTimer = BalanceConfig::itemSpawnInterval;
            const auto& spots = MapData::ItemSpots();
            if (static_cast<float>(m_items.size()) < BalanceConfig::itemMaxActive && !spots.empty())
            {
                std::vector<int> free;  // 空いている置き場所の番号
                for (int i = 0; i < static_cast<int>(spots.size()); i++)
                {
                    bool used = false;
                    for (const auto& item : m_items) if (DistXZ(item.pos, spots[i]) < 1.5f) used = true;
                    if (!used) free.push_back(i);
                }
                if (!free.empty())
                {
                    // 番号は 900000〜989999(サーバーが出したアイテムの番号)。種類の割合は BalanceConfig::PickItemKind
                    Item item{ 900000 + (++m_itemSerial % 90000), BalanceConfig::PickItemKind(static_cast<unsigned int>(m_rng())),
                         spots[free[m_rng() % free.size()]], 0.0f };
                    m_items.push_back(item);
                    Emit({ EvItemSpawn, -1, item.uid, 0.0f, item.pos, V3(), item.kind });
                }
            }
        }

        // 拾う: 誰かがアイテムに触れたら(水平 1.2m 以内・足元の高さ 2m 以下)、その人が拾ったことにする
        for (auto it = m_items.begin(); it != m_items.end(); )
        {
            int picker = -1;
            for (const auto& [id, t] : m_players)
            {
                const RefPlayer& p = t.latest;
                if (!InMatch(p) || !p.alive || p.team == 2) continue;
                if (DistXZ(p.pos, it->pos) <= 1.2f && p.pos.y <= 2.0f) { picker = id; break; }
            }
            if (picker >= 0)
            {
                Emit({ EvItemPickup, picker, it->uid, 0.0f, it->pos, V3(), it->kind });
                it = m_items.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    // ---------------------------------------------------------------- 爆発・合図

    void Referee::Explode(const V3& center, float radius, float addPct, float baseDist, int byId, int byTeam, int excludeId)
    {
        for (const auto& [id, t] : m_players)
        {
            const RefPlayer& p = t.latest;
            if (id == excludeId || !InMatch(p) || !p.alive) continue;
            const V3 d = (p.pos - center).Flat();
            const float dist = d.Length();
            if (dist > radius) continue;
            // 高く飛び越えている(足元が中心より radius 以上高い)・ずっと下にいる(下は頭の少し上まで届く)人には届かない。ゲームと同じ
            if (p.pos.y - center.y > radius || center.y - p.pos.y > BalanceConfig::playerHeight + 0.5f) continue;
            const float falloff = 1.0f - 0.5f * (dist / radius);                     // 真ん中で1、ふちで 0.5(真ん中ほど強い)
            const float add = (p.team != byTeam) ? addPct * falloff : 0.0f;          // 味方は押されるだけ(ふっとび%は増えない)
            // 押す向きは中心から外へ。ちょうど真ん中にいる時は、爆発を起こした人の ID から決めた向き(全員の画面で同じになる)
            const V3 dir = (dist > 0.05f) ? d / dist : V3(std::sin(static_cast<float>(byId) * 2.4f), 0.0f, std::cos(static_cast<float>(byId) * 2.4f));
            EmitKnock(id, byId, dir, add, baseDist * falloff, CauseBlast);
        }
        // 近くの置いてある爆弾積み木にも火を付ける(連鎖。連鎖した物は 0.35 秒で早く爆発する)。転がった先の位置で見る
        for (size_t i = 0; i < m_bombs.size(); i++)
        {
            if (m_bombs[i].state != 0) continue;
            if (DistXZ(m_bombs[i].body.pos, center) <= radius + MapData::kBombSize * 0.5f) IgniteBomb(static_cast<int>(i), byId, byTeam, 0.35f);
        }
    }

    void Referee::IgniteBomb(int index, int igniter, int igniterTeam, float fuse)
    {
        if (index < 0 || index >= static_cast<int>(m_bombs.size()) || m_bombs[index].state != 0) return;
        // 位置と速さ(転がっている途中)はそのまま残し、火の情報だけ書き換える
        BombState& s = m_bombs[index];
        s.state = 1;
        s.timer = fuse;
        s.igniter = igniter;
        s.igniterTeam = igniterTeam;
        Emit({ EvBombIgnite, igniter, index, 0.0f, V3(fuse, 0.0f, 0.0f), V3(), igniterTeam });
    }

    void Referee::EmitKnock(int target, int attacker, const V3& dirIn, float addPct, float baseDist, int cause)
    {
        const V3 dir = dirIn.Flat().Normalized();
        if (dir.LengthSq() < 1e-6f) return;
        // スターが効いている人は吹っ飛ばない
        {
            auto st = m_players.find(target);
            if (st != m_players.end() && (st->second.latest.weaponFlags & WeaponFlag::Star)) return;
        }
        // ダンベルを持っている人の吹っ飛ばしは遠くへ飛ぶ(基本の距離 × dumbbellKnockMul、ふっとび%も 1.2 倍。ゲームの QueueKnock と同じ)
        auto a = m_players.find(attacker);
        if (a != m_players.end() && (a->second.latest.weaponFlags & WeaponFlag::Dumbbell))
        {
            baseDist *= BalanceConfig::dumbbellKnockMul;
            addPct *= 1.2f;
        }
        // 守る側の補正(審判なしの時のゲームの GameScene::QueueKnock と同じ式)。ガードの上からの押しには掛けない
        auto t = m_players.find(target);
        if (t != m_players.end() && cause != CauseGuard)
        {
            const RefPlayer& tp = t->second.latest;
            // 拠点の中にいる盾の陣営は踏ん張れる(拠点を守る役なので、押し出されにくくする)
            if (tp.team == 1 && DistXZ(tp.pos, MapData::BaseCenter()) <= MapData::BaseRadius())
            {
                addPct *= BalanceConfig::defenderHoldAddScale;
                baseDist *= BalanceConfig::defenderHoldKnockScale;
            }
            // 爆発の方を向いてガードしていれば、弱められる(爆発は、押し出す向きの反対から来る)
            if (cause == CauseBlast && tp.guarding && ForwardOf(tp.rotY).Dot(dir * -1.0f) >= BalanceConfig::guardArcCosThreshold)
            {
                addPct *= BalanceConfig::blastGuardAddScale;
                baseDist *= BalanceConfig::blastGuardKnockScale;
            }
        }
        Emit({ EvKnock, attacker, target, addPct, V3(baseDist, 0.0f, 0.0f), dir, cause });
        m_stats.knocks++;
        if (addPct > 0.0f) m_players[target].lastKnockBy = attacker;
    }

    // ---------------------------------------------------------------- 形の計算(当たり・巻き戻し)

    bool Referee::InMatch(const RefPlayer& p) const
    {
        return !p.practicing && p.team != 2;
    }

    float Referee::Rewind(int shooter) const
    {
        auto it = m_players.find(shooter);
        const float oneWay = (it != m_players.end()) ? it->second.oneWay : 0.0f;
        // 補間の遅れは、撃った人が今使っている値(回線の揺れに合わせて変わる)。まだ届いていなければ BalanceConfig の値
        const float interp = (it != m_players.end() && it->second.interpDelay >= 0.0f) ? it->second.interpDelay : BalanceConfig::interpolationDelayMs / 1000.0f;
        // 撃った人の画面に映っていた相手は「サーバーに届いた時刻 − 撃った人への片道 − 補間の遅れ」の位置。
        // それに巻き戻しの効きを掛け、0〜kMaxRewind 秒に収める
        return std::clamp((oneWay + interp) * m_rewindScale, 0.0f, kMaxRewind);
    }

    bool Referee::StateAt(int id, double t, RefPlayer& out) const
    {
        auto it = m_players.find(id);
        if (it == m_players.end() || it->second.history.empty()) return false;
        const auto& h = it->second.history;
        // 記録より前・後の時刻なら、一番古い・一番新しい記録をそのまま使う
        if (t <= h.front().first) { out = h.front().second; return true; }
        if (t >= h.back().first) { out = h.back().second; return true; }
        // t をはさむ2つの記録 a・b の間を、割合 k で直線につなぐ(向きは LerpAngle で近い回り方につなぐ)
        for (size_t i = 1; i < h.size(); i++)
        {
            if (h[i].first < t) continue;
            const auto& a = h[i - 1];
            const auto& b = h[i];
            const float k = static_cast<float>((t - a.first) / std::max(1e-6, b.first - a.first));
            out = a.second;  // 位置と向き以外(ガード中など)は手前の記録のもの
            out.pos = a.second.pos + (b.second.pos - a.second.pos) * k;
            out.rotY = LerpAngle(a.second.rotY, b.second.rotY, k);
            return true;
        }
        out = h.back().second;
        return true;
    }

    bool Referee::ParryWithin(int id, double from, double to) const
    {
        auto it = m_players.find(id);
        if (it == m_players.end()) return false;
        for (const auto& [time, s] : it->second.history)
        {
            if (time >= from && time <= to && s.parryWindow) return true;
        }
        return false;
    }

    V3 Referee::ChestOf(const RefPlayer& p) const
    {
        // 足元 + (体の浮き + 背丈の半分)× 体の大きさの倍率(体の箱と頭の箱を合わせた高さの真ん中)
        const float s = BalanceConfig::BodyScaleFromFlags(p.weaponFlags);
        return p.pos + V3(0.0f, BalanceConfig::playerHover * s + BalanceConfig::playerHeight * s * 0.5f, 0.0f);
    }

    bool Referee::SphereHitsPlayer(const V3& c, float r, const RefPlayer& p) const
    {
        // 体の当たりは、体の向きに回した「体の箱」と「頭の箱」の2つ(BalanceConfig::BodyBoxes)。
        // 球の中心を箱の向きにそろえた座標へ直し、箱の中で一番近い点との距離が r 以下なら当たり(どちらかの箱に触れたら当たり)
        BalanceConfig::BodyBox boxes[2];
        BalanceConfig::BodyBoxes(boxes, BalanceConfig::BodyScaleFromFlags(p.weaponFlags));
        const float cs = std::cos(p.rotY);
        const float sn = std::sin(p.rotY);
        for (const auto& b : boxes)
        {
            const V3 d = c - (p.pos + V3(0.0f, b.centerY, 0.0f));  // 箱の真ん中から球の中心へ
            const float lx = d.x * cs - d.z * sn;  // 箱の横の向き(1,0,0)を回した向きの成分
            const float lz = d.x * sn + d.z * cs;  // 箱の奥の向き(0,0,1)を回した向きの成分
            const float hx = b.w * 0.5f;
            const float hy = b.h * 0.5f;
            const float hz = b.d * 0.5f;
            // 箱の外へはみ出している分(箱の中なら0)
            const float qx = lx - std::clamp(lx, -hx, hx);
            const float qy = d.y - std::clamp(d.y, -hy, hy);
            const float qz = lz - std::clamp(lz, -hz, hz);
            if (qx * qx + qy * qy + qz * qz <= r * r) return true;
        }
        return false;
    }

    bool Referee::SphereHitsMap(const V3& c, float r) const
    {
        if (c.y - r <= 0.0f) return true;  // 地面
        // 壁・遮蔽物の箱(回っていない)の中で、球の中心に一番近い点との距離で見る
        for (const auto& b : MapData::Blocks())
        {
            const float qx = c.x - std::clamp(c.x, b.center.x - b.size.x * 0.5f, b.center.x + b.size.x * 0.5f);
            const float qy = c.y - std::clamp(c.y, b.center.y - b.size.y * 0.5f, b.center.y + b.size.y * 0.5f);
            const float qz = c.z - std::clamp(c.z, b.center.z - b.size.z * 0.5f, b.center.z + b.size.z * 0.5f);
            if (qx * qx + qy * qy + qz * qz <= r * r) return true;
        }
        return false;
    }

    int Referee::SphereHitsBomb(const V3& c, float r) const
    {
        const float h = MapData::kBombSize * 0.5f;  // 爆弾積み木(立方体)の半分の大きさ
        for (size_t i = 0; i < m_bombs.size(); i++)
        {
            if (m_bombs[i].state == 2) continue;  // 爆発した・落ちて消えている
            const float angle = m_bombs[i].body.angle;  // 今の向き(置き場所ごとに少し回してあり、転がるとその分回る。ゲームと同じ)
            const V3 d = c - (m_bombs[i].body.pos + V3(0.0f, h, 0.0f));  // 転がった先の、箱の真ん中から球の中心へ
            const float cs = std::cos(angle);
            const float sn = std::sin(angle);
            const float lx = d.x * cs - d.z * sn;
            const float lz = d.x * sn + d.z * cs;
            const float qx = lx - std::clamp(lx, -h, h);
            const float qy = d.y - std::clamp(d.y, -h, h);
            const float qz = lz - std::clamp(lz, -h, h);
            if (qx * qx + qy * qy + qz * qz <= r * r) return static_cast<int>(i);
        }
        return -1;
    }

    float Referee::BulletRadius(int kind) const
    {
        return (kind == 1) ? kBulletRadius * BalanceConfig::chargeRadiusMultiplier : kBulletRadius;  // 溜め撃ちは大きい
    }
}

// TitleSceneの部品: 背景の模擬戦の Bot 1人の動き(考える・守る・立て直す・撃つ・よける・ぶつかる・吹っ飛ぶ・歩く・向く・アニメーション)。
// UpdateBackgroundDemo が毎フレーム、Botごとに UpdateDemoBot を呼び、全員が動いた後に CollideDemoBots を呼ぶ
#include "TitleScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
#include <assimp/anim.h>  // クリップの中身(aiAnimation の名前・長さ)

using namespace TitleSceneHelpers;  // このシーンだけで使う決まった値と小さな道具(TitleSceneHelpers.h)

// 体の真ん中(狙う所・弾の出る所・見えるかを調べる所)
Vector3 TitleScene::DemoBodyCenter(const DemoBot& b)
{
    return b.pos + Vector3(0.0f, b.groundOffset + b.bodyHeight * 0.5f, 0.0f);
}

// 撃ったり撃たれたり押し合ったりする相手になるか(参加していない・参加/退出の演出中・落ちた後(Down)は対象外)
bool TitleScene::IsDemoPresent(const DemoBot& b)
{
    return b.active && b.joinAnim <= 0.0f && b.leaveAnim <= 0.0f && b.state != DemoState::Down;
}

// from から to まで、壁に遮られずに見えるか
bool TitleScene::DemoCanSee(const Vector3& from, const Vector3& to)
{
    return MapLayout::FirstHitFraction(from, to, 0.0f) >= 1.0f;
}

// 壁に遮られずに見えている、上から見て range m より近い一番近い敵(m_demoBotsの番号。落ちた後などは除く)。見つからなければ-1
int TitleScene::NearestVisibleEnemy(size_t self, float range) const
{
    const DemoBot& me = *m_demoBots[self];
    const Vector3 eye = DemoBodyCenter(me);
    int best = -1;
    float bestDist = range;
    for (size_t j = 0; j < m_demoBots.size(); ++j)
    {
        const DemoBot& other = *m_demoBots[j];
        if (j == self || other.team == me.team || !IsDemoPresent(other)) continue;
        const float d = DistXZ(other.pos, me.pos);
        if (d >= bestDist || !DemoCanSee(eye, DemoBodyCenter(other))) continue;
        best = static_cast<int>(j);
        bestDist = d;
    }
    return best;
}

// Bot 1人を1フレーム動かす(i=m_demoBotsの番号、dt は秒)。考える → 守る → 立て直す → 撃つ → よける → 動く(吹っ飛ぶか歩く)
// → 向く → アニメーション の順
void TitleScene::UpdateDemoBot(size_t i, const ShowRule& rule, float dt)
{
    DemoBot& b = *m_demoBots[i];
    if (!b.active) return;  // まだ参加していない(または退出した)Bot
    const bool transitioning = (b.joinAnim > 0.0f || b.leaveAnim > 0.0f);  // 参加・退出の演出中はその場に留まり、撃たない
    b.stateTimer -= dt;
    b.strafeTimer -= dt;
    b.fireTimer -= dt;

    // 考える: 状態ごとに、向かいたい速度と体を向ける相手を決める(吹っ飛んでいる間・参加/退出の演出中は動けない)
    DemoIntent intent;
    if (!transitioning && !b.flying) intent = ThinkDemoBot(i, rule);
    Vector3 wish = intent.wish;          // このフレームで向かいたい速度
    int faceTarget = intent.faceTarget;  // 体を向ける相手(-1なら進行方向)

    UpdateDemoGuard(b, rule, transitioning, dt);             // 守り: ガードの構え直し・パリィの空振り
    UpdateDemoRecover(b, dt);                                // 拠点で立て直す(%が下がる)
    UpdateDemoFire(i, rule, transitioning, faceTarget, dt);  // 攻め: リロード・溜め撃ち・撃つ(撃った相手の方を向く)
    AvoidOtherDemoBots(i, wish);                             // 他のBotとぶつからないよう、間を空ける・横へよける
    if (b.flying) FlyDemoBot(b, dt);                         // 吹っ飛んでいる間は飛ぶだけ
    else          WalkDemoBot(b, wish, dt);                  // それ以外は歩く
    TurnDemoBot(b, faceTarget, dt);                          // 向き
    AnimateDemoBot(b, dt);                                   // アニメーション・手の位置・盾の構え
}

// 状態ごとの考え。落ちた後(Down)は、stateTimer(ringOutRespawnDelay 秒)が尽きたら自陣のスポーン地点から戻る
TitleScene::DemoIntent TitleScene::ThinkDemoBot(size_t i, const ShowRule& rule)
{
    DemoBot& b = *m_demoBots[i];
    switch (b.state)
    {
    case DemoState::Down:
        if (b.stateTimer <= 0.0f) RespawnDemoBot(b);
        return {};
    case DemoState::Advance:   return ThinkAdvance(i, rule);
    case DemoState::HoldCover: return ThinkHoldCover(i);
    case DemoState::Capture:   return ThinkCapture(i);
    case DemoState::GuardPost: return ThinkGuardPost(i);
    case DemoState::Intercept: return ThinkIntercept(i);
    }
    return {};
}

// 攻め: ルートに沿って前進
TitleScene::DemoIntent TitleScene::ThinkAdvance(size_t i, const ShowRule& rule)
{
    DemoBot& b = *m_demoBots[i];
    DemoIntent out;  // 向かいたい速度と向く相手(途中で決まったら、そこで返す)
    // ルートに沿って前進。遮蔽物の裏の地点に着いたら一旦止まって撃ち合い、区間ごとにたまにダッシュする。
    // 最後の地点(拠点)に着いたら拠点に居座る
    const auto& route = MapLayout::AttackRoute(b.route);
    Vector3 toNext = route[b.waypoint].pos - b.pos;
    toNext.y = 0.0f;
    if (toNext.Length() < kWaypointReach)
    {
        const bool arrivedAtCover = route[b.waypoint].coverSpot;
        if (b.waypoint + 1 >= static_cast<int>(route.size()))
        {
            b.state = DemoState::Capture;
            b.stateTimer = 5.0f + Random::Float01() * 3.0f;
            b.dashing = false;
            return out;
        }
        ++b.waypoint;
        b.dashing = (Random::Float01() < rule.dashChance);  // 出し物ごとのダッシュの確率
        if (arrivedAtCover)
        {
            b.state = DemoState::HoldCover;
            b.stateTimer = (1.5f + Random::Float01() * 2.0f) * rule.coverMul;  // 拠点ラッシュは粘らずすぐ出る
            b.strafeTimer = 0.0f;
            b.dashing = false;
            return out;
        }
        toNext = route[b.waypoint].pos - b.pos;
        toNext.y = 0.0f;
    }
    const float len = toNext.Length();
    out.faceTarget = NearestVisibleEnemy(i, kFireRange);  // 進みながら敵の方を向いて撃つ(TPSの横歩き撃ち)
    if (len > 0.001f)
    {
        const Vector3 forward = toNext / len;
        if (out.faceTarget >= 0 && b.reloadTimer <= 0.0f)
        {
            // 狙っている間は構えて減速し、左右に小刻みにステップしながら前へ詰める(実際のプレイヤーの撃ち方)
            if (b.strafeTimer <= 0.0f)
            {
                b.strafeSign = -b.strafeSign;
                b.strafeTimer = 0.35f + Random::Float01() * 0.45f;
            }
            const Vector3 side(-forward.z, 0.0f, forward.x);
            out.wish = (forward * 0.6f + side * (b.strafeSign * 0.8f)) * (BalanceConfig::moveSpeed * BalanceConfig::aimMoveSpeedMultiplier);
            b.dashing = false;
        }
        else
        {
            out.wish = forward * (BalanceConfig::moveSpeed * (b.dashing ? BalanceConfig::dashSpeedMultiplier : 1.0f));
        }
    }
    return out;
}

// 攻め: 遮蔽物の裏で顔を出す
TitleScene::DemoIntent TitleScene::ThinkHoldCover(size_t i)
{
    DemoBot& b = *m_demoBots[i];
    DemoIntent out;  // 向かいたい速度と向く相手(途中で決まったら、そこで返す)
    // 遮蔽物の裏(ひとつ前の経由地点)を中心に左右へ顔を出し、見えた敵を撃つ
    const Vector3 spot = MapLayout::AttackRoute(b.route)[b.waypoint - 1].pos;
    if (b.strafeTimer <= 0.0f)
    {
        b.strafeSign = -b.strafeSign;
        b.strafeTimer = 0.5f + Random::Float01() * 0.6f;
    }
    // リロード中は顔を出さず、遮蔽物の真後ろに隠れる
    const float peek = (b.reloadTimer > 0.0f) ? 0.0f : b.strafeSign * 1.2f;
    Vector3 toPeek = spot + Vector3(peek, 0.0f, 0.0f) - b.pos;
    toPeek.y = 0.0f;
    const float len = toPeek.Length();
    if (len > 0.1f) out.wish = toPeek * (BalanceConfig::moveSpeed * 0.7f / len);
    out.faceTarget = NearestVisibleEnemy(i, kFireRange);
    if (b.stateTimer <= 0.0f) b.state = DemoState::Advance;
    return out;
}

// 攻め: 拠点に居座る
TitleScene::DemoIntent TitleScene::ThinkCapture(size_t i)
{
    DemoBot& b = *m_demoBots[i];
    const Vector3 baseCenter = MapLayout::BaseCenter();  // 拠点の真ん中
    DemoIntent out;  // 向かいたい速度と向く相手(途中で決まったら、そこで返す)
    // 拠点の真ん中から約1.6mの円の上をゆっくり回りながら居座り(円より外なら内へ、内なら外へ寄せる)、
    // 居座る時間(5〜8秒)が尽きたら、自陣のスポーン地点から攻め直す
    Vector3 fromCenter = b.pos - baseCenter;
    fromCenter.y = 0.0f;
    float r = fromCenter.Length();
    if (r < 0.01f) { fromCenter = Vector3(1.0f, 0.0f, 0.0f); r = 1.0f; }
    const Vector3 radial = fromCenter / r;
    const Vector3 tangent(-radial.z, 0.0f, radial.x);
    out.wish = tangent * (BalanceConfig::moveSpeed * 0.5f) + radial * ((1.6f - r) * 2.0f);
    out.faceTarget = NearestVisibleEnemy(i, kFireRange);
    if (b.stateTimer <= 0.0f) RespawnDemoBot(b);
    return out;
}

// 守り: 持ち場を見張る
TitleScene::DemoIntent TitleScene::ThinkGuardPost(size_t i)
{
    DemoBot& b = *m_demoBots[i];
    const auto& posts = MapLayout::DefensePosts();  // 守りの持ち場
    DemoIntent out;  // 向かいたい速度と向く相手(途中で決まったら、そこで返す)
    // 持ち場の左右を行き来しながら見張り、持ち場の近くまで入ってきた攻め手がいたら詰め寄る
    const Vector3 post = posts[b.teamSlot % posts.size()];
    if (b.strafeTimer <= 0.0f)
    {
        b.strafeSign = -b.strafeSign;
        b.strafeTimer = 0.8f + Random::Float01() * 0.8f;
    }
    Vector3 toPost = post + Vector3(b.strafeSign * 1.5f, 0.0f, 0.0f) - b.pos;
    toPost.y = 0.0f;
    const float len = toPost.Length();
    if (len > 0.1f) out.wish = toPost * (BalanceConfig::moveSpeed * (len > 3.0f ? 1.0f : 0.5f) / len);

    out.faceTarget = NearestVisibleEnemy(i, kFireRange);  // 撃ってくる相手へ盾を向ける
    if (out.faceTarget >= 0 && DistXZ(m_demoBots[out.faceTarget]->pos, post) < kInterceptRange)
    {
        b.state = DemoState::Intercept;
        b.target = out.faceTarget;
    }
    return out;
}

// 守り: 近くに来た攻め手へ詰め寄る
TitleScene::DemoIntent TitleScene::ThinkIntercept(size_t i)
{
    DemoBot& b = *m_demoBots[i];
    const auto& posts = MapLayout::DefensePosts();  // 守りの持ち場
    DemoIntent out;  // 向かいたい速度と向く相手(途中で決まったら、そこで返す)
    // 相手の目の前まで詰めて進路を塞ぐ。相手がいなくなった(落ちた・退出した)・持ち場から離れすぎた・見えなくなった時は持ち場へ戻る
    const Vector3 post = posts[b.teamSlot % posts.size()];
    const bool lost = (b.target < 0) || !IsDemoPresent(*m_demoBots[b.target])
        || (DistXZ(m_demoBots[b.target]->pos, post) > kInterceptRange + 4.0f)
        || !DemoCanSee(DemoBodyCenter(b), DemoBodyCenter(*m_demoBots[b.target]));
    if (lost)
    {
        b.state = DemoState::GuardPost;
        b.target = -1;
        return out;
    }
    const DemoBot& enemy = *m_demoBots[b.target];
    Vector3 toEnemy = enemy.pos - b.pos;
    toEnemy.y = 0.0f;
    const float len = toEnemy.Length();
    const float stopDist = b.bodyRadius + enemy.bodyRadius + 0.6f;
    if (len > stopDist)
    {
        // 詰め寄る時は左右に揺れながら(真っすぐ突っ込むと狙われやすいため)
        if (b.strafeTimer <= 0.0f)
        {
            b.strafeSign = -b.strafeSign;
            b.strafeTimer = 0.4f + Random::Float01() * 0.4f;
        }
        const Vector3 forward = toEnemy / len;
        const Vector3 side(-forward.z, 0.0f, forward.x);
        out.wish = (forward + side * (b.strafeSign * 0.45f)) * BalanceConfig::moveSpeed;  // 本編の歩く速さ(本編より速くしない)
    }
    out.faceTarget = b.target;
    return out;
}

// 守り: ガードの構え直し(transitioning=参加・退出の演出中、dt は秒)。弾を受けた時の結果は UpdateDemoBullets が決める
void TitleScene::UpdateDemoGuard(DemoBot& b, const ShowRule& rule, bool transitioning, float dt)
{
    // 守り: ガードの構え直し。構えた直後(パリィ猶予)に正面から受けた弾は跳ね返し、それ以外のガード中は防ぐ。
    // 詰め寄っている時は構え直しの間隔を短くして、パリィの見せ場を増やす
    if (b.team == 1 && b.state != DemoState::Down && !transitioning && !b.flying)
    {
        // 自分へ向かってくる弾(kThreatRange m 以内で、向きが自分の方へ約25度以内)に気付いたら、
        // 少し遅れて(人の反応速度くらいで)構え直す。構え直した直後はパリィになる
        if (b.reactTimer < 0.0f)
        {
            const Vector3 me = DemoBodyCenter(b);
            for (const auto& bullet : m_demoBullets)
            {
                if (bullet.team == b.team) continue;
                const Vector3 toMe = me - bullet.pos;
                const float dist = toMe.Length();
                if (dist > kThreatRange || dist < 0.001f) continue;
                Vector3 dir = bullet.vel;
                dir.Normalize();
                if (dir.Dot(toMe / dist) > 0.9f)
                {
                    b.reactTimer = (0.05f + Random::Float01() * 0.25f) * rule.reactMul;  // パリィ祭りは反応が速い
                    break;
                }
            }
        }
        else
        {
            b.reactTimer -= dt;
            if (b.reactTimer <= 0.0f)
            {
                b.reactTimer = -1.0f;
                b.guarding = true;
                b.guardElapsed = (b.parryLock > 0.0f) ? 99.0f : 0.0f;  // 空振りの後で待っている間は、構えてもパリィにならない(本編と同じ)
                b.parriedThisGuard = false;
                b.guardTimer = 0.8f + Random::Float01() * 0.5f;
            }
        }

        b.guardTimer -= dt;
        if (b.guardTimer <= 0.0f)
        {
            b.guarding = !b.guarding;
            b.guardElapsed = (b.parryLock > 0.0f) ? 99.0f : 0.0f;  // 空振りの後で待っている間は、構えてもパリィにならない
            b.parriedThisGuard = false;
            const bool alert = (b.state == DemoState::Intercept);
            b.guardTimer = b.guarding ? (alert ? 1.0f : 1.4f) + Random::Float01() * 0.6f
                                      : (alert ? 0.35f : 0.8f) + Random::Float01() * 0.4f;
        }
        if (b.guarding)
        {
            // パリィの猶予(本編のparryWindow)が過ぎるまでに跳ね返せなかったら空振り。しばらく次のパリィが出ない(parryWhiffCooldown)
            const float was = b.guardElapsed;  // 前のフレームまでの構えていた秒
            b.guardElapsed += dt;
            if (!b.parriedThisGuard && was <= BalanceConfig::parryWindow && b.guardElapsed > BalanceConfig::parryWindow)
            {
                b.parryLock = BalanceConfig::parryWhiffCooldown;
            }
        }
    }
    else
    {
        b.guarding = false;  // 攻め・落ちた後・参加/退出の演出中・吹っ飛び中は、ガードを下ろす
    }
    b.parryLock = std::max(0.0f, b.parryLock - dt);  // 空振りの後に待つ残り秒
}

// 拠点で立て直す(dt は秒)
void TitleScene::UpdateDemoRecover(DemoBot& b, float dt)
{
    // 拠点で立て直す(本編と同じ): 盾の陣営は、拠点の中で defenderRecoverDelay 秒%を増やされずにいると、
    // %が1秒に defenderRecoverRate ずつ下がる
    b.sinceKnock += dt;
    if (b.team == 1 && b.state != DemoState::Down && !b.flying && b.sinceKnock >= BalanceConfig::defenderRecoverDelay)
    {
        const Vector3 base = MapLayout::BaseCenter();
        const float bx = b.pos.x - base.x, bz = b.pos.z - base.z;  // 拠点の真ん中からの差
        const float r = MapLayout::BaseRadius();                    // 拠点の半径
        if (bx * bx + bz * bz <= r * r) b.pct = std::max(0.0f, b.pct - BalanceConfig::defenderRecoverRate * dt);
    }
}

// 攻め: リロード・溜め撃ち・撃つ(transitioning=参加・退出の演出中、dt は秒)。
// 撃った・溜めている相手がいれば faceTarget をその相手にする(体をそちらへ向けるため)
void TitleScene::UpdateDemoFire(size_t i, const ShowRule& rule, bool transitioning, int& faceTarget, float dt)
{
    DemoBot& b = *m_demoBots[i];
    // 攻め: 見えている守りを撃つ(遮蔽物の裏で顔を出している時は連射気味に)
    // 攻め: リロード(本番と同じく、撃ち切ったら BalanceConfig::reloadTime 秒)
    if (b.reloadTimer > 0.0f)
    {
        b.reloadTimer -= dt;
        if (b.reloadTimer <= 0.0f) b.ammo = BalanceConfig::magazineSize;
    }
    const bool canFire = (b.state == DemoState::Advance || b.state == DemoState::HoldCover || b.state == DemoState::Capture)
        && b.reloadTimer <= 0.0f && !b.flying;
    if (b.team == 0 && b.chargeTimer > 0.0f)
    {
        // 溜め撃ちを溜めている途中(本編と同じく、押してから溜め始めまで+溜めきるまでの間は撃たない)
        const bool targetOk = b.chargeTarget >= 0 && IsDemoPresent(*m_demoBots[b.chargeTarget]);  // 狙っている相手がまだいるか
        if (!canFire || transitioning || !targetOk)
        {
            b.chargeTimer = 0.0f;  // 吹っ飛ばされた・相手がいなくなった時は溜めをやめる
        }
        else
        {
            faceTarget = b.chargeTarget;
            b.chargeTimer -= dt;
            if (b.chargeTimer <= 0.0f && static_cast<int>(m_demoBullets.size()) < kMaxBullets)
            {
                FireDemoBullet(i, b.chargeTarget, true);
                b.fireTimer = std::max(BalanceConfig::fireCooldown, 0.6f + Random::Float01() * 0.6f);
            }
        }
    }
    else if (b.team == 0 && canFire && !transitioning && b.fireTimer <= 0.0f)
    {
        const int enemy = (faceTarget >= 0) ? faceTarget : NearestVisibleEnemy(i, kFireRange);
        if (enemy >= 0 && static_cast<int>(m_demoBullets.size()) < kMaxBullets)
        {
            if (b.ammo >= BalanceConfig::chargeAmmoCost && Random::Float01() < rule.chargeChance)
            {
                // 溜め撃ちを選んだ: 本編と同じ時間だけ溜めてから撃つ
                b.chargeTimer = BalanceConfig::chargeStartDelay + BalanceConfig::chargeTime;
                b.chargeTarget = enemy;
            }
            else
            {
                FireDemoBullet(i, enemy, false);
            }
            // 次に撃つまで(パリィ祭りは連射気味。本編の発射間隔より短くはしない)
            b.fireTimer = std::max(BalanceConfig::fireCooldown,
                ((b.state == DemoState::HoldCover) ? 0.45f + Random::Float01() * 0.4f : 0.9f + Random::Float01() * 0.8f) * rule.fireMul);
            faceTarget = enemy;
        }
        else
        {
            b.fireTimer = 0.25f;  // 撃てる相手がいなければ少し後にまた探す
        }
    }
}

// 1発撃つ(i=撃つBot、enemy=狙う相手の番号)。体の真ん中から、相手の体の真ん中を少しぶらして狙う。
// 溜め撃ちは本編と同じく、弾を chargeAmmoCost 発分使い、大きく速い弾になる。弾倉が空になったらリロードを始める
void TitleScene::FireDemoBullet(size_t i, int enemy, bool charged)
{
    DemoBot& b = *m_demoBots[i];
    const Vector3 muzzle = DemoBodyCenter(b);  // 弾の出る所
    const Vector3 aim = DemoBodyCenter(*m_demoBots[enemy]) + Vector3((Random::Float01() - 0.5f) * 0.6f, (Random::Float01() - 0.5f) * 0.4f, 0.0f);  // 少しぶれる狙い
    Vector3 dir = aim - muzzle;
    const float dl = dir.Length();
    if (dl <= 0.001f) return;
    DemoBullet bullet;
    bullet.pos = muzzle;
    bullet.vel = dir * (BalanceConfig::bulletSpeed * (charged ? BalanceConfig::chargeSpeedMultiplier : 1.0f) / dl);
    bullet.team = b.team;
    bullet.owner = static_cast<int>(i);
    bullet.charged = charged;
    m_demoBullets.push_back(bullet);
    b.ammo -= charged ? BalanceConfig::chargeAmmoCost : 1;
    if (b.ammo <= 0) b.reloadTimer = BalanceConfig::reloadTime;
}

// 他のBotとぶつからないよう、AIとして気を付けて歩く(wish=このフレームで向かいたい速度。ここで書き足す)。
// 重なった時の押し戻しは体のぶつかり(CollideDemoBots)がするので、ここではぶつかる前に気を付ける:
//   ・近づきすぎたら離れる(味方とは体の幅+1m、敵とは体の幅+0.25m。敵の目の前で塞ぐ守りの動きは邪魔しない)
//   ・進む先に相手がいたら、相手へ向かう分を減らし、相手のいない側へよけて回り込む
void TitleScene::AvoidOtherDemoBots(size_t i, Vector3& wish) const
{
    const DemoBot& b = *m_demoBots[i];
    if (b.state == DemoState::Down) return;  // 落ちた後は動かない
    const float speed = Vector3(wish.x, 0.0f, wish.z).Length();  // 向かいたい速さ
    const Vector3 dir = (speed > 0.01f) ? Vector3(wish.x, 0.0f, wish.z) / speed : Vector3::Zero;
    for (size_t j = 0; j < m_demoBots.size(); ++j)
    {
        const DemoBot& other = *m_demoBots[j];
        if (j == i || !IsDemoPresent(other)) continue;
        Vector3 away = b.pos - other.pos;  // 相手から自分への向き
        away.y = 0.0f;
        const float d = away.Length();
        const float minDist = b.bodyRadius + other.bodyRadius;                   // 体が触れる距離
        const float space = minDist + ((other.team == b.team) ? 1.0f : 0.25f);  // これより近づかないようにする
        if (d >= space) continue;
        // ぴったり重なっている時は向きが決まらないので、番号で左右に分かれる
        away = (d > 0.001f) ? away / d : Vector3((i % 2 == 0) ? 1.0f : -1.0f, 0.0f, 0.0f);
        const float k = std::clamp(1.0f - (d - minDist) / (space - minDist), 0.0f, 1.0f);  // 触れていれば1
        if (speed > 0.01f)
        {
            const float toward = -away.Dot(dir);  // 進みたい向きが、どれだけ相手の方を向いているか(正なら相手が前にいる)
            if (toward > 0.0f)
            {
                Vector3 side(-dir.z, 0.0f, dir.x);
                if (side.Dot(away) < 0.0f) side = -side;  // 相手のいない側へ
                wish += (away + side) * (toward * speed * k);
            }
        }
        wish += away * (k * 2.5f);  // 止まっていても、近づきすぎたら離れる(m/秒)
    }
}

// 体のぶつかり: 全員が動いた後で、重なった2人を半分ずつ押し戻す(すり抜けない)。
// 吹っ飛んでいる人は、ぶつかった相手の方へ向かう勢いが跳ね返る(壁に当たった時と同じ。吹っ飛んで人に当たるのは仕方ない)。
// 歩いている人は、相手の方へ向かう速さを消す(押し続けない)。落ちた後・参加/退出の演出中の人とはぶつからない
void TitleScene::CollideDemoBots()
{
    for (int pass = 0; pass < 2; ++pass)  // 3人以上が重なった時に備えて2回
    {
        for (size_t i = 0; i < m_demoBots.size(); ++i)
        {
            DemoBot& a = *m_demoBots[i];
            if (!IsDemoPresent(a)) continue;
            for (size_t j = i + 1; j < m_demoBots.size(); ++j)
            {
                DemoBot& c = *m_demoBots[j];
                if (!IsDemoPresent(c)) continue;
                Vector3 delta = a.pos - c.pos;  // cからaへの向き
                delta.y = 0.0f;
                const float d = delta.Length();
                const float minDist = a.bodyRadius + c.bodyRadius;
                if (d >= minDist) continue;
                const Vector3 n = (d > 0.001f) ? delta / d : Vector3((i % 2 == 0) ? 1.0f : -1.0f, 0.0f, 0.0f);
                const float pen = minDist - d;  // めり込んだ深さ
                a.pos += n * (pen * 0.5f);
                c.pos -= n * (pen * 0.5f);
                // 相手へ向かう勢いを止める(吹っ飛んでいれば跳ね返る)
                auto stopToward = [](DemoBot& bot, const Vector3& outward)
                    {
                        Vector3& v = bot.flying ? bot.flyVel : bot.vel;
                        const float into = v.Dot(outward);  // 負なら相手の方へ向かっている
                        if (into < 0.0f) v -= outward * (into * (bot.flying ? 1.45f : 1.0f));
                    };
                stopToward(a, n);
                stopToward(c, -n);
                // 押し戻した先が壁の中にならないように(柵を越えて飛んでいる途中は除く)
                if (!a.hopping) a.pos = MapLayout::PushOutOfBlocks(a.pos, a.bodyRadius);
                if (!c.hopping) c.pos = MapLayout::PushOutOfBlocks(c.pos, c.bodyRadius);
                a.pos.y = 0.0f;
                c.pos.y = 0.0f;
            }
        }
    }
}

// 吹っ飛んでいる間の動き(dt は秒): 進む → 柵を越えるか → 壁・遮蔽物・柵で跳ね返る → 落とし穴・場外へ落ちるか、止まったらまた動ける
void TitleScene::FlyDemoBot(DemoBot& b, float dt)
{
    // 吹っ飛んでいる(本編と同じ動き): 勢いは少しずつ落ち、浮いた分は重力で下りてくる
    b.pos += b.flyVel * dt;
    b.flyVel *= std::exp(-BalanceConfig::knockDrag * dt);
    b.flyVy -= BalanceConfig::knockGravity * dt;
    b.flyHeight = std::max(0.0f, b.flyHeight + b.flyVy * dt);
    if (b.flyHeight <= 0.0f) b.flyVy = 0.0f;
    // 外周の柵(本編と同じ): 柵の外へ向かう速さがfenceHopSpeed以上なら、柵を越えて場外へ飛んでいく
    if (!b.hopping)
    {
        const Vector3 inside = MapLayout::ClampToInterior(b.pos, b.bodyRadius);  // 柵の内側に収めた位置
        Vector3 outward(b.pos.x - inside.x, 0.0f, b.pos.z - inside.z);            // 柵の外へ向かう向き
        if (outward.LengthSquared() > 1e-8f)
        {
            outward.Normalize();
            if (b.flyVel.Dot(outward) >= BalanceConfig::fenceHopSpeed)
            {
                b.hopping = true;
                b.flyVy = std::max(b.flyVy, 6.5f);  // 柵の上を越える(本編のPlayer::HopOverFenceと同じ)
            }
        }
    }
    if (!b.hopping)
    {
        // 壁・遮蔽物・柵に当たったら、跳ね返る(本編のPlayer::BounceOffWallと同じ強さ)
        const Vector3 pushed = MapLayout::PushOutOfBlocks(b.pos, b.bodyRadius);
        Vector3 normal = pushed - b.pos;
        normal.y = 0.0f;
        if (normal.LengthSquared() > 1e-6f)
        {
            normal.Normalize();
            const float into = b.flyVel.Dot(normal);
            if (into < 0.0f) b.flyVel -= normal * (into * 1.45f);
        }
        b.pos = pushed;
    }
    b.pos.y = 0.0f;
    // 低く(0.6mより下を)滑っている時に落とし穴の上に来たら、落ちる(本編と同じく、穴に少し吸い寄せられる高さ)。
    // 柵を越えて床の無い所(場外)まで飛んだ時も、同じく落ちる
    if (b.flyHeight < 0.6f && (MapLayout::IsOverHole(b.pos, 0.3f) || (b.hopping && MapLayout::IsOutsideArena(b.pos, 0.0f))))
    {
        RingOutDemoBot(b);  // 落ちた(文字・紙吹雪・ロゴが跳ねる)
    }
    else if (b.flyHeight <= 0.0f && b.flyVel.Length() < BalanceConfig::knockControlSpeed)  // 本編と同じ速さで、また動ける
    {
        b.flying = false;  // 止まったら、また動ける
        if (b.hopping)
        {
            b.hopping = false;                                           // 柵を越えきらずに止まった時は、柵の内側へ戻す
            b.pos = MapLayout::ClampToInterior(b.pos, b.bodyRadius);
        }
    }
}

// 落とし穴・場外に落ちた: Down にして、ringOutRespawnDelay 秒後に自陣のスポーン地点から戻す。
// ホームラン祭りなら「ホームラン!」の大きな文字と左右からの紙吹雪、それ以外は「ドボン!」と少しの紙吹雪
void TitleScene::RingOutDemoBot(DemoBot& b)
{
    b.flying = false;
    b.fell = true;
    b.state = DemoState::Down;
    b.stateTimer = BalanceConfig::ringOutRespawnDelay;
    m_logoHop = std::max(m_logoHop, 0.7f);  // 落ちたらロゴも跳ねる
    if (m_show == DemoShow::Homerun)
    {
        // ホームラン祭り: 大きな文字と、左右からの紙吹雪
        m_popups.push_back({ b.pos, "ホームラン!", PopUI::Lemon, 0.0f, 1.7f });
        BurstConfetti(0.02f, 0.3f, 30, 1.0f);
        BurstConfetti(0.98f, 0.3f, 30, -1.0f);
        m_logoHop = 1.0f;
    }
    else
    {
        m_popups.push_back({ b.pos, "ドボン!", PopUI::Lavender, 0.0f, 1.3f });
        BurstConfetti(0.5f, 0.08f, 25, 0.0f);   // ロゴのあたりから少し紙吹雪
    }
}

// 歩く(wish=向かいたい速度 m/秒、dt は秒): 速さを向かいたい速度へなめらかに寄せ(1フレームに差の dt×8 の割合。およそ1/8秒で寄り切る)、壁・遮蔽物・落とし穴をよける
void TitleScene::WalkDemoBot(DemoBot& b, const Vector3& wish, float dt)
{
    b.vel += (wish - b.vel) * std::min(1.0f, dt * 8.0f);
    b.vel.y = 0.0f;
    b.pos += b.vel * dt;
    b.pos = MapLayout::PushOutOfBlocks(b.pos, b.bodyRadius);  // 壁・遮蔽物にめり込まない
    // 歩いている時は落とし穴をよける(Botの通り道は落とし穴より前に作ったので、穴のふちの外へ押し出す)
    if (b.state != DemoState::Down)
    {
        for (const auto& hole : MapLayout::Holes())
        {
            Vector3 away(b.pos.x - hole.center.x, 0.0f, b.pos.z - hole.center.z);
            const float d = away.Length();
            const float keep = hole.radius + b.bodyRadius * 0.6f;
            if (d < keep && d > 0.001f) b.pos += away * ((keep - d) / d);
        }
    }
    b.pos.y = 0.0f;
}

// 向きを変える(faceTarget=向く相手の番号、-1 なら進む向き)
void TitleScene::TurnDemoBot(DemoBot& b, int faceTarget, float dt)
{
    // 向き: 狙っている相手 > 進行方向 > (持ち場で止まっている守りは)南
    if (b.state != DemoState::Down)
    {
        float wantYaw = b.yaw;
        if (faceTarget >= 0)
        {
            wantYaw = YawToward(m_demoBots[faceTarget]->pos - b.pos);
        }
        else if (b.vel.LengthSquared() > 0.05f)
        {
            wantYaw = YawToward(b.vel);
        }
        else if (b.team == 1)
        {
            wantYaw = 0.0f;
        }
        float diff = wantYaw - b.yaw;
        while (diff > DirectX::XM_PI)  diff -= DirectX::XM_2PI;
        while (diff < -DirectX::XM_PI) diff += DirectX::XM_2PI;
        b.yaw += diff * std::min(1.0f, dt * 12.0f);  // 振り向きは速めにして、きびきびした動きに見せる
    }
}

// アニメーション・持つ腕・手の位置・盾の構えを1フレーム進める(dt は秒)
void TitleScene::AnimateDemoBot(DemoBot& b, float dt)
{
    // アニメーション: 止まっている時は待機、歩くと歩き、ダッシュ中の前進は走り、吹っ飛び中は落ちる、
    // 落ちた後は撃破(1回再生して最後の姿勢で止める)。選ぶのは PickDemoAnim
    auto* mesh = MeshManager::getMesh<CAnimationMeshBlender>(b.modelId);
    if (mesh)
    {
        bool loop = true;                                 // 繰り返して流すか(撃破は1回きり)
        aiAnimation* anim = PickDemoAnim(b, mesh, loop);  // 今の状態で流すクリップ
        SwitchDemoAnim(b, mesh, anim, loop);              // クリップが変わった時は、前のクリップから混ぜ始める

        float tps = anim ? static_cast<float>(anim->mTicksPerSecond) : 0.0f;
        if (tps <= 0.0f) tps = 60.0f;
        // 持ち物を持つ腕は、歩き・走りの間も構えの姿勢に固定する(腕振りで銃・盾がブラブラしないように。試合と同じ)。
        // 腕は「構えのクリップで実際に上がる方」(ボーン名の左右がモデルの左右と逆だったため)
        const HeldItemView::HandRig& rig = HeldItemView::RigFor(b.modelId, mesh);
        if (rig.ok)
        {
            // 固定する・外すは0.15秒かけて少しずつ(試合と同じ)
            const float holdTarget = (b.state != DemoState::Down && !b.flying) ? 1.0f : 0.0f;
            b.holdWeight = (b.holdWeight < holdTarget) ? std::min(holdTarget, b.holdWeight + dt / 0.15f)
                                                       : std::max(holdTarget, b.holdWeight - dt / 0.15f);
            mesh->SetBoneOverride(mesh->FindAnimation(b.team == 1 ? "holding-left" : "holding-right"),
                b.team == 1 ? rig.shieldBone : rig.gunBone, b.holdWeight);
        }
        if (b.animBlend < 1.0f && b.fromAnim != nullptr && anim != nullptr)
        {
            b.animBlend = std::min(1.0f, b.animBlend + dt / std::max(0.01f, b.blendTime));  // 試合と同じ時間で混ぜる
            // メッシュは同じモデルのBotどうしで共有なので、元と先は毎フレーム設定し直す
            mesh->SetFromAnimation(b.fromAnim, b.fromLoop);
            mesh->SetToAnimation(anim, loop);
            mesh->SetBlendrate(b.animBlend);
            b.animator.BlendUpdate(dt * tps);
        }
        else
        {
            mesh->SetCurrentAnimation(anim, loop);
            b.animator.Update(dt * tps);
        }
        mesh->SetBoneOverride(nullptr, "");  // 同じメッシュを使う他のBot・他の処理に残さない

        // 手の位置。メッシュは同じモデルの人どうしで共有なので、この人の姿勢を計算した直後に読む
        // (handRight=銃を持つ手、handLeft=盾を持つ手)
        b.hasHands = false;
        Matrix4x4 gunArm, shieldArm;
        if (rig.ok && mesh->GetBoneModelMatrix(rig.gunBone, gunArm) && mesh->GetBoneModelMatrix(rig.shieldBone, shieldArm))
        {
            b.handRight = Vector3::Transform(rig.gunTip * 0.85f, gunArm);
            b.handLeft = Vector3::Transform(rig.shieldTip * 0.85f, shieldArm);
            b.hasHands = true;
        }
        // 盾を構える・下ろすのは0.1秒ほどかけて動かす(試合と同じ)
        const float guardTarget = (b.team == 1 && b.guarding) ? 1.0f : 0.0f;
        b.guardBlend = (b.guardBlend < guardTarget) ? std::min(guardTarget, b.guardBlend + dt / 0.1f)
                                                    : std::max(guardTarget, b.guardBlend - dt / 0.1f);
    }
}

// 今の状態で流すクリップ: 通常は待機、落ちた後は撃破(1回きり)、吹っ飛び中は落ちる、ダッシュ中は走る、歩いている時は歩く。
// loop には繰り返して流すかを返す
aiAnimation* TitleScene::PickDemoAnim(const DemoBot& b, CAnimationMeshBlender* mesh, bool& loop)
{
    aiAnimation* idleAnim = AnimClipFinder::FindIdle(mesh);
    aiAnimation* anim = idleAnim;
    loop = true;
    if (b.state == DemoState::Down)
    {
        if (aiAnimation* death = AnimClipFinder::FindDeath(mesh))
        {
            anim = death;
            loop = false;
        }
    }
    else if (b.flying && mesh->FindAnimation("fall"))
    {
        anim = mesh->FindAnimation("fall");  // 吹っ飛んでいる最中(Mini Characters の落ちるクリップ)
    }
    else if (b.state == DemoState::Advance && b.dashing)
    {
        anim = AnimClipFinder::FindDash(mesh);
    }
    else if (Vector3(b.vel.x, 0.0f, b.vel.z).Length() > 0.5f && AnimClipFinder::FindWalk(mesh))
    {
        anim = AnimClipFinder::FindWalk(mesh);  // 歩いている(上から見た速さが0.5m/秒より速い)
    }
    // (止まっている時は呼吸する待機のまま。持ち物を持つ腕は AnimateDemoBot の腕の固定で構えの姿勢になる)
    return anim;
}

// クリップが変わった時: 前のクリップから混ぜ始める(撃破へは0.1秒、それ以外は0.25秒)
void TitleScene::SwitchDemoAnim(DemoBot& b, CAnimationMeshBlender* mesh, aiAnimation* anim, bool loop)
{
    if (anim != b.lastAnim)
    {
        // すべての切り替えを混ぜる。撃破へは0.1秒で混ぜて先頭から流し、それ以外(歩く↔待機↔走る↔落ちる)は0.25秒。
        // パッと切り替えると、Mini Charactersの歩きと待機の行き来がカクッと見えるため
        if (b.lastAnim != nullptr)
        {
            // 混ぜる元は今の位置のまま、混ぜる先は元のクリップで何割進んでいたかを引き継ぐ(撃破へ・撃破から戻る時は先頭から)
            const bool fromDeath = (b.lastAnim == AnimClipFinder::FindDeath(mesh));
            b.animator.BeginBlend(static_cast<float>(b.lastAnim->mDuration), anim ? static_cast<float>(anim->mDuration) : 0.0f, !fromDeath && loop);
            if (fromDeath || !loop) b.animator.ResetFrame();
            b.fromAnim = b.lastAnim;
            b.fromLoop = !fromDeath;
            b.animBlend = 0.0f;
            b.blendTime = loop ? 0.25f : 0.1f;
        }
        else
        {
            b.animator.ResetFrame();  // 先頭から再生する(前のクリップの経過フレームを引き継がない)
            b.animBlend = 1.0f;
        }
        b.lastAnim = anim;
    }
}

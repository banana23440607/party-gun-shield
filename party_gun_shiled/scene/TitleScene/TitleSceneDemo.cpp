// TitleSceneの部品: 背景の模擬戦(Botの読み込み・出し物と参加/退出のサイクル・弾と吹っ飛ばし・カメラのカット・紙吹雪・見どころカメラ・描画)。
// Bot 1人ずつの動きは TitleSceneDemoBot.cpp
#include "TitleScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace TitleSceneHelpers;  // このシーンだけで使う決まった値と小さな道具(TitleSceneHelpers.h)

// 背景のBotを1体読む。タイトルの準備(CreateBackgroundWorld)が kTitleBotCount 回続けて呼ぶ
// (窓を出す前に読み終えるので、画面が出た後に引っかからない)。m_demoBotsLoaded 番目の Mini Characters を読み、
// 大きさ・体の高さと幅を本編の当たり判定から決めて m_demoBots に足す(参加するまでは出さない)
void TitleScene::LoadNextDemoBot()
{
    const int i = m_demoBotsLoaded++;  // 読むBotの番号
    if (i >= kTitleBotCount) return;
    {
        const char* modelId = kMiniModelIds[i];
        auto* mesh = ModelCatalog::EnsureLoaded(modelId);
        if (!mesh) return;

        m_demoBots.push_back(std::make_unique<DemoBot>());
        DemoBot& bot = *m_demoBots.back();
        bot.modelId = modelId;
        bot.animator.Init();
        bot.animator.SetAnimationMesh(mesh);
        bot.team = i % 2;  // 仮。参加する時にサイクルごとの陣営を決め直す
        bot.teamSlot = m_demoTeamCounts[bot.team]++;
        bot.active = false;  // 最初は誰もいない。StartDemoCycle()から順番に参加する

        // カメラを引いているので少し大きめ(全員の背丈は本編と同じくそろえてあるので、1.1倍にするだけ)。体の大きさ(狙う高さ・命中判定・
        // 壁との押し合い)は、本編と同じ当たり判定サイズをこの表示倍率に合わせて換算して使う
        const float catalogScale = ModelCatalog::ScaleForModel(modelId);
        bot.scale = catalogScale * 1.1f;
        const float toDisplay = (catalogScale > 0.0001f) ? bot.scale / catalogScale : 1.0f;
        const Vector3 bounds = ModelCatalog::BoundsForModel(modelId);
        bot.bodyHeight = bounds.y * toDisplay;
        bot.bodyRadius = std::clamp(std::max(bounds.x, bounds.z) * 0.5f * toDisplay, 0.4f, 1.0f);
        bot.groundOffset = ModelCatalog::GroundOffsetForModel(modelId) * toDisplay;
        bot.visualLift = ModelCatalog::VisualLiftForModel(modelId) * toDisplay;
        bot.outlinePivot = (catalogScale > 0.0001f) ? (bounds.y / catalogScale) * 0.5f : bounds.y * 0.5f;

    }
}

// 出し物の決まりを引く(人数・参加の間隔・見せる時間・カメラ・Botの動き方)
const TitleScene::ShowRule& TitleScene::RuleFor(DemoShow show)
{
    // 出し物ごとの決まり。並びはDemoShowと同じ。書いていない値はShowRuleの既定値(「次々参戦!」と同じ)
    static const ShowRule kRules[] = {
        // 次々参戦!: 1対1から3秒ごとに1人ずつ増えて4対4
        { .title = "次々参戦!",
          .joinInterval = kJoinInterval, .holdTime = kFullHoldTime },
        // 大乱闘!: 8人が次々と短い間隔で降ってきて、すぐに全員そろう。カメラは少し高く、速めに回る
        { .title = "大乱闘!",
          .joinInterval = 0.35f, .holdTime = 35.0f, .camRadius = 30.0f, .camHeight = 18.0f, .camSpeed = 0.09f,
          .highlightPct = 60.0f, .highlightCooldown = 7.0f },
        // タイマン!: 1対1だけ。カメラが2人に寄って回り、見どころカメラもよく寄る
        { .title = "タイマン!",
          .gunCount = 1, .shieldCount = 1, .joinInterval = 1.0f, .holdTime = 28.0f,
          .camRadius = 18.0f, .camHeight = 10.5f, .camSpeed = 0.12f, .camFollow = true,
          .highlightPct = 40.0f, .highlightCooldown = 5.0f },
        // 拠点ラッシュ!: 攻め4人が同じルートをダッシュで突っ込む。守りは2人。カメラは低めで速く回る
        { .title = "拠点ラッシュ!",
          .gunCount = 4, .shieldCount = 2, .joinInterval = 0.7f, .holdTime = 30.0f,
          .camRadius = 32.0f, .camHeight = 11.0f, .camSpeed = 0.08f,
          .dashChance = 0.9f, .coverMul = 0.35f, .sameRoute = true },
        // パリィ祭り!: 守り4人は弾によく気付いて構え直し(猶予は本編と同じ)、攻め3人は連射気味。跳ね返しが飛び交う
        { .title = "パリィ祭り!",
          .gunCount = 3, .shieldCount = 4, .joinInterval = 1.5f, .holdTime = 30.0f,
          .camRadius = 28.0f, .camHeight = 12.0f, .camSpeed = 0.06f,
          .chargeChance = 0.0f, .reactMul = 0.4f, .fireMul = 0.6f },
        // ホームラン祭り!: 攻めが溜め撃ちを多く使って、よく吹っ飛ばす(吹っ飛び方は本編と同じ)。カメラは高く引いて、飛んでいく様子を見せる
        { .title = "ホームラン祭り!",
          .joinInterval = 1.2f, .holdTime = 32.0f, .camRadius = 40.0f, .camHeight = 20.0f,
          .chargeChance = 0.6f, .highlightPct = 50.0f, .highlightCooldown = 6.0f },
    };
    static_assert(sizeof(kRules) / sizeof(kRules[0]) == static_cast<size_t>(DemoShow::Count), "DemoShowの数と決まりの数をそろえる");
    return kRules[static_cast<int>(show)];
}

// サイクルの始まり(init と、全員が退出し終えた時): 出し物と顔ぶれを選び直し、カメラを引きにして、1対1で始める
void TitleScene::StartDemoCycle()
{
    // 全員を退出済みにし、弾も消してから、今回の出し物と顔ぶれをランダムに選び直す
    for (auto& bp : m_demoBots)
    {
        bp->active = false;
        bp->joinAnim = 0.0f;
        bp->leaveAnim = 0.0f;
    }
    m_demoBullets.clear();

    PickDemoShow();                          // 今回の出し物を選ぶ(前と同じ物は続けない)
    const ShowRule& rule = RuleFor(m_show);
    PickDemoLineup(rule);                    // 顔ぶれ(銃の陣営・盾の陣営に入る人と順番)を選ぶ
    m_cycleJoinedGun = 0;
    m_cycleJoinedShield = 0;
    m_cycleLeaveOrder.clear();
    m_rushRoute = Random::Int(MapLayout::kAttackRouteCount);  // 拠点ラッシュで全員が通るルート

    // 出し物の始まり・終わりに文字は出さない(Bot対戦の画面に文字を増やさない)。
    // カメラは引きのカットから始めて、マップ全体を見せてから寄っていく
    PickCamShot(true);

    m_cyclePhase = CyclePhase::Joining;
    // 最初は1対1。両陣営から1人ずつすぐに参加させる
    if (!m_cycleGunOrder.empty())
    {
        m_cycleJoinedGun++;
        JoinDemoBot(m_cycleGunOrder[0], 0);
    }
    if (!m_cycleShieldOrder.empty())
    {
        m_cycleJoinedShield++;
        JoinDemoBot(m_cycleShieldOrder[0], 1);
    }
    m_cycleTimer = rule.joinInterval;
}

// 出し物を選ぶ(前と同じ物は続けない)。同じ物を引いたら、残りの中から選び直す
void TitleScene::PickDemoShow()
{
    const int showCount = static_cast<int>(DemoShow::Count);  // 出し物の数
    int pick = Random::Int(showCount);                            // 選んだ出し物
    if (pick == static_cast<int>(m_lastShow)) pick = (pick + 1 + Random::Int(showCount - 1)) % showCount;
    // 確認・動画撮り用: 環境変数 PGS_TITLE_SHOW=0〜5 で、最初の出し物を決められる(並びはDemoShowと同じ)
    if (m_showRound == 0)
    {
        char forced[8] = {};  // 環境変数の値
        size_t len = 0;       // その長さ
        if (getenv_s(&len, forced, sizeof(forced), "PGS_TITLE_SHOW") == 0 && len > 0)
        {
            const int f = atoi(forced);  // 決めた出し物の番号
            if (f >= 0 && f < showCount) pick = f;
        }
    }
    m_show = static_cast<DemoShow>(pick);
    m_lastShow = m_show;
    ++m_showRound;
}

// 顔ぶれ: Botの番号の並びをまぜて(Fisher-Yates)、先頭から銃の陣営の人数、続けて盾の陣営の人数を取る
void TitleScene::PickDemoLineup(const ShowRule& rule)
{
    std::vector<int> order(m_demoBots.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
    for (size_t i = order.size(); i > 1; --i)
    {
        std::swap(order[i - 1], order[Random::Int(static_cast<int>(i))]);
    }
    m_cycleGunOrder.clear();
    m_cycleShieldOrder.clear();
    const int gunWant = std::min(rule.gunCount, kCycleMaxPerTeam);        // 銃の陣営の人数
    const int shieldWant = std::min(rule.shieldCount, kCycleMaxPerTeam);  // 盾の陣営の人数
    for (size_t i = 0; i < order.size(); ++i)
    {
        if (static_cast<int>(m_cycleGunOrder.size()) < gunWant) m_cycleGunOrder.push_back(order[i]);
        else if (static_cast<int>(m_cycleShieldOrder.size()) < shieldWant) m_cycleShieldOrder.push_back(order[i]);
    }
}

// 1人を参加させる(index=m_demoBotsの番号、team=0 銃の陣営 / 1 盾の陣営)。光の柱と一緒に上から降りてくる演出を始め、
// 自陣のスポーン地点から動き出す。退出の順番のために、参加した順に覚えておく
void TitleScene::JoinDemoBot(int index, int team)
{
    DemoBot& bot = *m_demoBots[index];
    bot.team = team;
    // 呼び出し側は、この人を参加人数に数えてから呼ぶ。陣営の中で何人目か(0始まり)をスポーン地点・持ち場の割り当てに使う
    bot.teamSlot = std::max(0, ((team == 0) ? m_cycleJoinedGun : m_cycleJoinedShield) - 1);
    bot.active = true;
    bot.joinAnim = kJoinAnimTime;
    bot.leaveAnim = 0.0f;
    bot.lastAnim = nullptr;
    RespawnDemoBot(bot);  // 自陣のスポーン地点から、陣営に応じた行動で始める
    m_cycleLeaveOrder.push_back(index);

}

// 毎フレーム(UpdateBackgroundDemo から。dt は秒): 参加・退出の演出の時間を進め、次の参加・退出の時間が来たら進める。
// 段階は Joining(1人ずつ参加)→ Full(出し物の holdTime 秒見せる)→ Leaving(1人ずつ退出)→ 次のサイクル
void TitleScene::UpdateDemoCycle(float dt)
{
    // 参加・退出の演出の時間を進める(退出しきったBotはマップから外す)
    for (auto& bp : m_demoBots)
    {
        DemoBot& b = *bp;
        if (!b.active) continue;
        if (b.joinAnim > 0.0f) b.joinAnim = std::max(0.0f, b.joinAnim - dt);
        if (b.leaveAnim > 0.0f)
        {
            b.leaveAnim -= dt;
            if (b.leaveAnim <= 0.0f)
            {
                b.leaveAnim = 0.0f;
                b.active = false;
            }
        }
    }

    const ShowRule& rule = RuleFor(m_show);  // 今の出し物の決まり

    m_cycleTimer -= dt;
    if (m_cycleTimer > 0.0f) return;

    switch (m_cyclePhase)
    {
    case CyclePhase::Joining:
        JoinNextDemoBot(rule);
        break;
    case CyclePhase::Full:
        // 出し物の終わり: 文字は出さずに、1人ずつ退出させる
        m_cyclePhase = CyclePhase::Leaving;
        m_cycleTimer = 0.0f;
        break;
    case CyclePhase::Leaving:
        LeaveNextDemoBot();
        break;
    }
}

// 吹っ飛ばしの文字(「+10%」「ドボン!」など)を進め、時間が来たら消す
void TitleScene::AgeDemoPopups(float dt)
{
    for (auto& popup : m_popups) popup.age += dt;
    std::erase_if(m_popups, [](const DemoPopup& p) { return p.age >= kPopupLife; });
}

// 参加の順番が来た: 人数の少ない方から1人参加させ、全員そろったら「見せる時間」へ
void TitleScene::JoinNextDemoBot(const ShowRule& rule)
{
    // 人数の少ない方(同じなら銃の陣営)から1人参加させる。その陣営がもう出し物の人数に達していれば、もう一方から
    const bool gunTurn = (m_cycleJoinedGun <= m_cycleJoinedShield);
    if (gunTurn && m_cycleJoinedGun < static_cast<int>(m_cycleGunOrder.size()))
    {
        m_cycleJoinedGun++;
        JoinDemoBot(m_cycleGunOrder[m_cycleJoinedGun - 1], 0);
    }
    else if (m_cycleJoinedShield < static_cast<int>(m_cycleShieldOrder.size()))
    {
        m_cycleJoinedShield++;
        JoinDemoBot(m_cycleShieldOrder[m_cycleJoinedShield - 1], 1);
    }

    const bool full = (m_cycleJoinedGun >= static_cast<int>(m_cycleGunOrder.size()))
        && (m_cycleJoinedShield >= static_cast<int>(m_cycleShieldOrder.size()));
    if (full)
    {
        m_cyclePhase = CyclePhase::Full;
        m_cycleTimer = rule.holdTime;
    }
    else
    {
        m_cycleTimer = rule.joinInterval;
    }
}

// 退出の順番が来た: 後から来た人から1人ずつ退出させ、全員いなくなったら次のサイクルへ
void TitleScene::LeaveNextDemoBot()
{
    // 後から来た人から順に退出させる。全員いなくなったら、少し間を置いて次のサイクルへ
    if (!m_cycleLeaveOrder.empty())
    {
        DemoBot& b = *m_demoBots[m_cycleLeaveOrder.back()];
        m_cycleLeaveOrder.pop_back();
        if (b.active)
        {
            b.leaveAnim = kLeaveAnimTime;
        }
        m_cycleTimer = m_cycleLeaveOrder.empty() ? kLeaveAnimTime + kRestartDelay : kLeaveInterval;
    }
    else
    {
        StartDemoCycle();
    }
}

// Botの状態を戻し、自陣のスポーン地点から始めさせる。参加した時(JoinDemoBot)・落ちてから戻る時(ThinkDemoBot)・
// 拠点に居座り終えた時(ThinkCapture)に呼ぶ。攻めは攻めのルートを選び直して前進から、守りは持ち場の見張りから
void TitleScene::RespawnDemoBot(DemoBot& bot)
{
    bot.pct = 0.0f;        // 戻ってきたら%は0から(本編で落ちて戻った時と同じ)
    bot.flying = false;
    bot.flyVel = Vector3::Zero;
    bot.flyHeight = 0.0f;
    bot.flyVy = 0.0f;
    bot.fell = false;
    bot.hopping = false;      // 柵越えの途中だった時も解く
    bot.sinceKnock = 99.0f;   // 戻ったばかりは、立て直しをすぐ始めてよい
    bot.parryLock = 0.0f;
    bot.parriedThisGuard = false;
    bot.chargeTimer = 0.0f;
    bot.chargeTarget = -1;
    bot.vel = Vector3::Zero;
    bot.dashing = false;
    bot.target = -1;
    bot.guarding = false;
    bot.guardElapsed = 0.0f;
    bot.ammo = BalanceConfig::magazineSize;
    bot.reloadTimer = 0.0f;
    bot.reactTimer = -1.0f;

    if (bot.team == 0)
    {
        bot.pos = MapLayout::SpawnPosition(PlayerTeam::Gun, bot.teamSlot) + Vector3((Random::Float01() - 0.5f), 0.0f, 0.0f);
        bot.route = Random::Int(MapLayout::kAttackRouteCount);  // 毎回ルートを選び直して、攻め筋が固定されないようにする
        if (RuleFor(m_show).sameRoute) bot.route = m_rushRoute;  // 拠点ラッシュ: 全員同じルートで突っ込む
        bot.waypoint = 0;
        bot.state = DemoState::Advance;
        bot.yaw = DirectX::XM_PI;  // 北(拠点の方)を向く
        bot.fireTimer = 1.0f + Random::Float01();
    }
    else
    {
        bot.pos = MapLayout::SpawnPosition(PlayerTeam::Shield, bot.teamSlot);
        bot.state = DemoState::GuardPost;
        bot.yaw = 0.0f;  // 南(攻めてくる方)を向く
        bot.guardTimer = Random::Float01();
    }
}

// Botを吹っ飛ばす(dir=吹っ飛ぶ向き、addPct=増やす%、baseDist=基本の距離 m)。実際に増えた%を返す(文字に出すため)
float TitleScene::KnockDemoBot(DemoBot& bot, const Vector3& dir, float addPct, float baseDist)
{
    // 本編の Player::ApplyKnock と同じ式:
    // 吹っ飛ぶ距離 = 基本の距離 x (1 + %/knockPctScale) x knockScale。減速(knockDrag)で止まるまでに
    // ちょうどその距離を進む速さで飛び出し、距離に合わせて少し浮く。%の上限も本編と同じ(knockMaxPct)
    Vector3 d(dir.x, 0.0f, dir.z);
    if (d.LengthSquared() < 0.0001f) return 0.0f;
    d.Normalize();
    if (!bot.flying) bot.flyVel = Vector3::Zero;  // 止まっていた時の残りの勢いは使わない
    const bool scaleByPct = addPct > 0.0f;  // ガードの上から押されるだけの時(%が増えない)は、%に関係なく同じ距離(本編と同じ)
    if (scaleByPct && bot.team == 1)
    {
        // 拠点の中の盾の陣営は踏ん張れる(増える%と距離が減る。本編・サーバーの審判と同じ倍率)
        const Vector3 base = MapLayout::BaseCenter();
        const float bx = bot.pos.x - base.x, bz = bot.pos.z - base.z;  // 拠点の真ん中からの差
        const float r = MapLayout::BaseRadius();                          // 拠点の半径
        if (bx * bx + bz * bz <= r * r)
        {
            addPct *= BalanceConfig::defenderHoldAddScale;
            baseDist *= BalanceConfig::defenderHoldKnockScale;
        }
    }
    const float before = bot.pct;  // 増える前の%(実際に増えた量を返すため)
    bot.pct = std::min(BalanceConfig::knockMaxPct, bot.pct + std::max(0.0f, addPct));
    const float pctMul = scaleByPct ? (1.0f + bot.pct / std::max(1.0f, BalanceConfig::knockPctScale)) : 1.0f;  // %が多いほど遠くへ
    const float dist = std::max(0.0f, baseDist) * pctMul * BalanceConfig::knockScale;  // 吹っ飛ぶ距離(m)
    bot.flying = true;
    bot.flyVel += d * (dist * BalanceConfig::knockDrag);  // 本編と同じく、今の勢いに足す
    bot.flyVy = std::max(bot.flyVy, std::min(5.0f, dist * 0.35f));
    bot.vel = Vector3::Zero;
    bot.guarding = false;
    bot.target = -1;
    bot.chargeTimer = 0.0f;  // 溜めている途中なら解く(本編と同じ)
    if (scaleByPct) bot.sinceKnock = 0.0f;
    return bot.pct - before;
}

// 背景の模擬戦を1フレーム進める(update から。モデル選びを開いていない時だけ)。
// delta はマイクロ秒で、見どころカメラの間はスローを掛けた後の時間が来る
void TitleScene::UpdateBackgroundDemo(uint64_t delta)
{
    const float dt = static_cast<float>(delta) / 1000000.0f;  // マイクロ秒→秒
    if (dt <= 0.0f) return;

    // (背景のBotと選べるモデルは、タイトルの準備(CreateBackgroundWorld)でまとめて読んである)
    UpdateDemoCycle(dt);  // 参加・退出のサイクルを進める
    AgeDemoPopups(dt);    // 吹っ飛ばしの文字を進めて、時間が来たら消す
    const ShowRule& rule = RuleFor(m_show);  // 今の出し物の決まり(動き・カメラを変える)

    // --- Bot: 陣営ごとの行動パターン(1人ずつ。TitleSceneDemoBot.cpp) ---
    for (size_t i = 0; i < m_demoBots.size(); ++i) UpdateDemoBot(i, rule, dt);
    CollideDemoBots();  // 体のぶつかり: 動いた後で重なった2人を押し戻す(すり抜けない)

    UpdateDemoBullets(rule, dt);  // 弾を進め、壁・Bot・ガードに当てる
    UpdateDemoCamera(rule, dt);   // カメラのカットを選び、拠点のまわりを回す
}

// --- 弾: 毎フレーム進める。飛べる時間(bulletLifeTime)を過ぎるか、壁に当たると消える。敵に当たると%が増えて吹っ飛ぶ。
//     守りのガードに正面から当たると防がれ(弾は消え、少し押される)、構えた直後(パリィの猶予の間)なら跳ね返されて、
//     撃った本人へ向き直りながら戻っていく(本編のパリィと同じ見せ方)。
//     弾は1フレームで0.3m以上進むので、このフレームに通った線分と体の真ん中の距離で当たりを調べる ---
void TitleScene::UpdateDemoBullets(const ShowRule& rule, float dt)
{
    for (auto it = m_demoBullets.begin(); it != m_demoBullets.end(); )
    {
        it->age += dt;
        if (it->age >= BalanceConfig::bulletLifeTime)
        {
            it = m_demoBullets.erase(it);
            continue;
        }

        // パリィ返しの弾は、毎フレーム撃った本人の体の真ん中へ向き直る(速さは BalanceConfig::bulletSpeed。溜め撃ちを跳ね返した時もこの速さ)
        if (it->reflected && it->owner >= 0 && IsDemoPresent(*m_demoBots[it->owner]))
        {
            Vector3 toOwner = DemoBodyCenter(*m_demoBots[it->owner]) - it->pos;
            const float len = toOwner.Length();
            if (len > 0.001f) it->vel = toOwner * (BalanceConfig::bulletSpeed / len);
        }

        const Vector3 prev = it->pos;
        const Vector3 next = it->pos + it->vel * dt;
        if (MapLayout::FirstHitFraction(prev, next, 0.0f) < 1.0f)
        {
            it = m_demoBullets.erase(it);
            continue;
        }

        bool consumed = false;
        bool parried = false;
        for (auto& victimPtr : m_demoBots)
        {
            DemoBot& victim = *victimPtr;
            if (!IsDemoPresent(victim) || victim.team == it->team) continue;
            const float bulletRadius = kBulletHitRadius * (it->charged ? BalanceConfig::chargeRadiusMultiplier : 1.0f);  // 弾の当たりの半径(溜め撃ちは大きい)
            if (DistPointSegment(DemoBodyCenter(victim), prev, next) > victim.bodyRadius + bulletRadius) continue;

            Vector3 dir = it->vel;
            dir.Normalize();
            if (victim.team == 1 && victim.guarding && dir.Dot(ForwardFromYaw(victim.yaw)) <= -BalanceConfig::guardArcCosThreshold)  // 盾が防げる範囲は本編と同じ
            {
                if (victim.guardElapsed <= BalanceConfig::parryWindow)  // パリィになる猶予は本編と同じ(出し物ごとに変えない)
                {
                    ParryDemoBullet(*it, victim);  // 跳ね返して、撃った本人へ戻す
                    parried = true;
                }
                else
                {
                    consumed = true;  // ガードで防いだ(弾は消え、ガードの上から少しだけ押される。%は増えない)
                    KnockDemoBot(victim, dir, 0.0f, (it->charged ? BalanceConfig::chargedKnockBase : BalanceConfig::bulletKnockBase) * BalanceConfig::guardKnockScale);
                }
                break;
            }

            HitDemoBotWithBullet(*it, victim, dir, rule);  // 当たった: %が増えて吹っ飛ぶ
            consumed = true;
            break;
        }

        if (consumed)
        {
            it = m_demoBullets.erase(it);
            continue;
        }
        if (!parried) it->pos = next;
        ++it;
    }
}

// パリィ: ガードを構えた直後に正面から受けた弾を跳ね返す。弾は守りの陣営の弾になり、撃った本人へ向き直りながら戻る。
// 「パリィ!」の文字を出す(パリィ祭りでは大きく出して、ロゴも弾ませる)
void TitleScene::ParryDemoBullet(DemoBullet& bullet, DemoBot& victim)
{
    bullet.reflected = true;
    bullet.team = victim.team;
    bullet.age = 0.0f;
    bullet.vel = -bullet.vel;
    victim.parriedThisGuard = true;  // この構えではパリィが決まった(空振りにしない)
    m_popups.push_back({ bullet.pos, "パリィ!", PopUI::Lemon, 0.0f, m_show == DemoShow::ParryFest ? 1.3f : 1.0f });
    if (m_show == DemoShow::ParryFest) m_logoHop = std::max(m_logoHop, 0.35f);  // パリィ祭りはパリィのたびにロゴが弾む
}

// 弾が当たった(dir=弾の進む向き): %を増やして吹っ飛ばし、増えた%の文字を出す。大きく吹っ飛んだら見どころカメラで寄る
void TitleScene::HitDemoBotWithBullet(DemoBullet& bullet, DemoBot& victim, const Vector3& dir, const ShowRule& rule)
{
    // 本編と同じく%が増えて、弾の向きへ吹っ飛ぶ。パリィ返しの弾は反撃なので、強く吹っ飛ばす
    const float add = bullet.reflected ? BalanceConfig::counterKnockAdd : (bullet.charged ? BalanceConfig::chargedKnockAdd : BalanceConfig::bulletKnockAdd);  // 増える%(本編と同じ)
    const float base = bullet.reflected ? BalanceConfig::counterKnockBase : (bullet.charged ? BalanceConfig::chargedKnockBase : BalanceConfig::bulletKnockBase);  // 基本の距離(m)
    const float added = KnockDemoBot(victim, dir, add, base);  // 実際に増えた%(拠点で踏ん張った時・上限の時は少ない)
    if (victim.pct >= rule.highlightPct || bullet.reflected) StartHighlight(victim);  // %が溜まった人(出し物ごとの%以上)か、パリィ返しで吹っ飛んだ人に寄る
    char text[16];
    snprintf(text, sizeof(text), "+%.0f%%", added);
    m_popups.push_back({ DemoBodyCenter(victim), text, PopUI::HeatColor(std::clamp(victim.pct / 150.0f, 0.0f, 1.0f)), 0.0f, bullet.reflected ? 1.25f : 1.0f });
}

// --- カメラ: 毎フレーム、拠点のまわりを、ジオラマを眺めるような斜め上から回る。
//     回る速さ・半径・高さの基準は出し物ごと。その上で数秒ごとにカット(引き・低め・俯瞰・寄り)を変える。
//     どのカットも同じ角度で回り続け、半径・高さ・中心・速さだけを、ばねのように動き出しも止まり際もなめらかに寄せる
//     (急に切り替えると酔うのと、同じ速さで同じ円をずっと回ると機械的に見えるため) ---
void TitleScene::UpdateDemoCamera(const ShowRule& rule, float dt)
{
    m_camTime += dt;
    // 今のカットの時間が来たら次のカットへ(寄りで追っている人がいなくなった時も)
    m_camShotTimer -= dt;
    const bool starLost = (m_camShot == CamShot::Close)
        && (m_camStar < 0 || m_camStar >= static_cast<int>(m_demoBots.size()) || !m_demoBots[m_camStar]->active);
    if (m_camShotTimer <= 0.0f || starLost) PickCamShot(false);
    // 入力欄を開いている間は、引きのまま静かに回す(入力のじゃまにならないように)
    const CamShot shot = (m_titleStage != 0) ? CamShot::Wide : m_camShot;

    // 戦っている所: 参加している人たちの真ん中と、そこから一番遠い人までの距離
    Vector3 action{};     // 戦っている所の真ん中
    float spread = 0.0f;  // 一番遠い人までの距離
    FindDemoAction(action, spread);

    // カットごとの撮り方(この値へ、下でばねのように寄せる)
    const DemoCamWant want = MakeDemoCamWant(shot, rule, action, spread);
    const Vector3 focusWant = want.focus;  // 回る中心にしたい所
    const float radiusWant = want.radius;  // 回る半径にしたい長さ
    const float heightWant = want.height;  // 高さにしたい長さ
    const float speedWant = want.speed;    // 回る速さの倍率にしたい値

    if (!m_camFocusReady)
    {
        m_camFocus = focusWant;  // 最初は一気に合わせる
        m_camRadius = radiusWant;
        m_camHeight = heightWant;
        m_camSpeedMul = speedWant;
        m_camFocusReady = true;
    }
    // ばねで寄せる(数字はおよその寄り切るまでの秒。中心は人を追うので少し速め)
    m_camFocus = SmoothDamp(m_camFocus, focusWant, m_camFocusVel, 1.3f, dt);
    m_camRadius = SmoothDamp(m_camRadius, radiusWant, m_camRadiusVel, 2.0f, dt);
    m_camHeight = SmoothDamp(m_camHeight, heightWant, m_camHeightVel, 2.0f, dt);
    m_camSpeedMul = SmoothDamp(m_camSpeedMul, speedWant, m_camSpeedVel, 2.5f, dt);
    m_demoCamSway += dt * rule.camSpeed * m_camSpeedMul;

    const Vector3 center = m_camFocus;
    const float a = m_demoCamSway;
    m_orbitPos = center + Vector3(std::sin(a) * m_camRadius, m_camHeight + std::sin(a * 2.3f) * 1.5f, -std::cos(a) * m_camRadius);
    // 少し上を見て、空とロゴの下にマップが収まるようにする(近くを回る時は見る高さを下げて、体の真ん中を見る)
    const float lookUp = 1.2f + 1.3f * std::clamp((m_camRadius - 18.0f) / 18.0f, 0.0f, 1.0f);
    m_orbitLook = center + Vector3(0.0f, lookUp, 0.0f);
    m_camera.SetPosition(m_orbitPos);
    m_camera.SetLookat(m_orbitLook);
}

// 戦っている所: 参加している人たちの真ん中(action)と、そこから一番遠い人までの距離(spread)
void TitleScene::FindDemoAction(Vector3& action, float& spread) const
{
    action = MapLayout::BaseCenter();  // 誰もいなければマップの真ん中
    spread = 0.0f;
    Vector3 sum{};  // 参加している人の位置の合計
    int n = 0;      // その人数
    for (const auto& bp : m_demoBots)
    {
        if (!bp->active) continue;
        sum += bp->pos;
        ++n;
    }
    if (n > 0) action = sum / static_cast<float>(n);
    action.y = 0.0f;
    for (const auto& bp : m_demoBots)
    {
        if (bp->active) spread = std::max(spread, DistXZ(bp->pos, action));
    }
}

// カットごとの撮り方(半径・高さは出し物の基準からの倍率。中心は「マップの真ん中」と「戦っている所」の間のどこか)
TitleScene::DemoCamWant TitleScene::MakeDemoCamWant(CamShot shot, const ShowRule& rule, const Vector3& action, float spread) const
{
    const Vector3 mapCenter = MapLayout::BaseCenter();  // マップの真ん中
    float focusMix = 0.3f;                              // 戦っている所へ寄せる割合(0=マップの真ん中、1=戦っている所)
    float radiusWant = rule.camRadius;                  // 回る半径にしたい長さ
    float heightWant = rule.camHeight;                  // 高さにしたい長さ
    float speedWant = 1.0f;                             // 回る速さの倍率にしたい値
    Vector3 focusWant{};                                // 回る中心にしたい所
    switch (shot)
    {
    case CamShot::Low:
        // 低め: 戦っている所の近くを、低い所から速めに流す(壁に隠れない高さは残す)
        focusMix = 0.75f;
        // (タイマンは元から近くを回るので、それ以上は寄せずに高さだけ下げる。寄せると壁に2人が隠れる)
        radiusWant = rule.camRadius * (rule.camFollow ? 0.9f : 0.65f);
        heightWant = std::max(10.0f, rule.camHeight * 0.6f);
        speedWant = 1.9f;
        break;
    case CamShot::Bird:
        // 俯瞰: 高い所から、ゆっくり回りながら見下ろす
        focusMix = 0.5f;
        radiusWant = rule.camRadius * 0.6f;
        heightWant = rule.camHeight * 1.7f;
        speedWant = 0.5f;
        break;
    case CamShot::Close:
        // 寄り: 1人のまわりを回る(下のfocusWantで、その人を中心にする)
        radiusWant = 14.0f;
        heightWant = 9.5f;
        speedWant = 1.3f;
        break;
    default:
        break;
    }
    focusWant = mapCenter + (action - mapCenter) * focusMix;
    if (shot == CamShot::Close && m_camStar >= 0 && m_camStar < static_cast<int>(m_demoBots.size()))
    {
        focusWant = m_demoBots[m_camStar]->pos;
        focusWant.y = 0.0f;
    }
    if (rule.camFollow && shot != CamShot::Close)
    {
        // タイマン: いつも2人の真ん中を中心にし、2人が離れている間は2人とも画面に入るよう引いて高くする
        focusWant = action;
        const float pull = std::clamp((spread - 5.0f) / 15.0f, 0.0f, 1.0f);  // 引く割合(0〜1)
        radiusWant += pull * 14.0f;
        heightWant += pull * 7.0f;
    }
    // 半径は少しだけ呼吸するように伸び縮みさせる(ずっと同じ円だと機械的に見える)
    radiusWant *= 1.0f + 0.06f * std::sin(m_camTime * 0.37f);
    return { focusWant, radiusWant, heightWant, speedWant };
}

// 次のカットを選ぶ(今のカットの時間が来た時・寄りで追う人がいなくなった時・出し物の始まり)。
// establishing=true なら引きから始める。寄りを選んだ時は、%が一番溜まっている人(少しまぜる)を追う
void TitleScene::PickCamShot(bool establishing)
{
    // 1カットの長さ(秒)。短すぎるとせわしなく、長すぎると前と同じ単調さになる
    m_camShotTimer = 6.0f + Random::Float01() * 3.0f;
    if (establishing)
    {
        m_camShot = CamShot::Wide;  // 出し物の始まりは引きで、マップ全体を見せる
        m_camStar = -1;
        return;
    }
    // 寄りで追う候補: 参加している人のうち、%が一番溜まっている人(吹っ飛びそうな人を追うと見どころに当たりやすい)
    int star = -1;         // 追う人の番号
    float bestPct = -1.0f; // その人の%
    for (size_t i = 0; i < m_demoBots.size(); ++i)
    {
        const DemoBot& b = *m_demoBots[i];
        if (!b.active || b.leaveAnim > 0.0f) continue;
        const float score = b.pct + Random::Float01() * 20.0f;  // 少しまぜて、毎回同じ人にならないようにする
        if (score > bestPct) { bestPct = score; star = static_cast<int>(i); }
    }
    // 次のカット: 今と違うものから選ぶ。追う人がいなければ寄りは選ばない
    CamShot next = m_camShot;  // 次のカット
    for (int tries = 0; tries < 8 && next == m_camShot; ++tries)
    {
        next = static_cast<CamShot>(Random::Int(static_cast<int>(CamShot::Count)));
        if (next == CamShot::Close && star < 0) next = m_camShot;
    }
    m_camShot = next;
    m_camStar = (next == CamShot::Close) ? star : -1;
    if (next == CamShot::Close) m_camShotTimer = 4.5f + Random::Float01() * 2.0f;  // 寄りは少し短め
}

// ===== ワクワクさせる演出(紙吹雪・見どころカメラ) =====

// (x,y)=画面の割合の位置から、紙吹雪を count 枚吹き出す。dirX は横へ飛ぶ向き(-1〜1)。
// ロゴが落ち切った時・Botが落ちた時に出す。多すぎる時は古い物から捨てる
void TitleScene::BurstConfetti(float x, float y, int count, float dirX)
{
    static const unsigned int kColors[] = { PopUI::Pink, PopUI::Lemon, PopUI::Mint, PopUI::Sky, PopUI::Peach, PopUI::Lavender };  // ロゴと同じキャンディ色
    // 1枚ずつ、向き・速さ・回転・大きさ・残りの秒・色を乱数で少しずつ変える
    for (int i = 0; i < count; ++i)
    {
        Confetti c;
        c.x = x;
        c.y = y;
        c.vx = dirX * (0.15f + Random::Float01() * 0.35f) + (Random::Float01() - 0.5f) * 0.25f;  // 横へ散る
        c.vy = -(0.35f + Random::Float01() * 0.55f);                                // 上へ吹き上がってから落ちる
        c.rot = Random::Float01() * 6.28f;
        c.spin = (Random::Float01() - 0.5f) * 14.0f;
        c.size = 0.7f + Random::Float01() * 0.7f;
        c.life = 2.6f + Random::Float01() * 1.6f;
        c.color = kColors[Random::Int(6)];
        m_confetti.push_back(c);
    }
    // 出しすぎて重くならないよう、古い物から捨てる
    constexpr size_t kMaxConfetti = 400;  // 一度に画面にある紙吹雪の上限
    if (m_confetti.size() > kMaxConfetti) m_confetti.erase(m_confetti.begin(), m_confetti.begin() + (m_confetti.size() - kMaxConfetti));
}

// 毎フレーム(update から。dt は秒): 紙吹雪を重力と空気の抵抗で落とし、左右に揺らし、時間が来た物・画面の下へ出た物を消す
void TitleScene::UpdateConfetti(float dt)
{
    constexpr float kGravity = 0.9f;  // 落ちる速さが増える量(画面の割合/秒²)
    constexpr float kDrag = 1.6f;     // 空気の抵抗(紙なので、すぐにゆっくり舞う速さになる)
    for (auto& c : m_confetti)
    {
        c.vy += kGravity * dt;
        c.vx -= c.vx * std::min(1.0f, kDrag * dt);
        c.vy -= (c.vy > 0.12f ? (c.vy - 0.12f) : 0.0f) * std::min(1.0f, kDrag * 2.0f * dt);  // 落ちる速さは一定以上にならない
        c.x += (c.vx + std::sin(c.rot * 0.7f) * 0.03f) * dt;  // ひらひら左右に揺れる
        c.y += c.vy * dt;
        c.rot += c.spin * dt;
        c.life -= dt;
    }
    std::erase_if(m_confetti, [](const Confetti& c) { return c.life <= 0.0f || c.y > 1.1f; });
}

// 見どころカメラを始める: 吹っ飛んだ bot へ1.8秒寄って、スローにする。ロゴも跳ねる。
// 待ち時間中・もう寄っている間・接続フォームやモデル選びを開いている間は何もしない
void TitleScene::StartHighlight(DemoBot& bot)
{
    if (m_highlightCooldown > 0.0f || m_highlightTimer > 0.0f) return;
    // フォームの入力中・モデル選択中はカメラを動かさない(入力のじゃまにならないように)
    if (m_titleStage != 0 || m_modelSelectOpen) return;
    m_highlightBot = &bot;
    m_highlightTimer = 1.8f;
    m_highlightCooldown = RuleFor(m_show).highlightCooldown;  // 寄る間隔は出し物ごと(タイマンなどはよく寄る)
    m_logoHop = 1.0f;  // ロゴも一緒に跳ねる
}

// 今の時間の速さの倍率(update が背景の模擬戦の時間に掛ける)。見どころカメラの間だけ1より小さい
float TitleScene::HighlightTimeScale() const
{
    if (m_highlightTimer <= 0.0f) return 1.0f;
    const float elapsed = 1.8f - m_highlightTimer;  // 寄り始めてからの秒
    // 寄った直後の1秒はぐっとスロー、残りで元の速さへ戻す
    if (elapsed < 1.0f) return 0.3f;
    return 0.3f + 0.7f * std::min(1.0f, (elapsed - 1.0f) / 0.8f);
}

// 毎フレーム(update から。dt はスローを掛けない本当の時間の秒): 見どころカメラの待ち時間とロゴの跳ねを減らし、
// 寄っている間は、普段のカメラ(UpdateDemoCamera が置いた位置)と寄るカメラを混ぜて置き直す
void TitleScene::ApplyHighlightCamera(float dt)
{
    m_highlightCooldown = std::max(0.0f, m_highlightCooldown - dt);
    m_logoHop = std::max(0.0f, m_logoHop - dt * 1.4f);
    if (m_highlightTimer <= 0.0f || m_highlightBot == nullptr) return;
    m_highlightTimer = std::max(0.0f, m_highlightTimer - dt);
    const float elapsed = 1.8f - m_highlightTimer;
    // 寄る強さ(0=普段のカメラ、1=寄り切り)。0.35秒で寄って、最後の0.5秒で戻る
    auto smooth = [](float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); };
    const float w = smooth(elapsed / 0.35f) * smooth(m_highlightTimer / 0.5f);
    const DemoBot& b = *m_highlightBot;
    const Vector3 target = b.pos + Vector3(0.0f, b.flyHeight + b.bodyHeight * 0.6f, 0.0f);  // 吹っ飛んでいる体の真ん中
    Vector3 away = m_orbitPos - target;  // 今のカメラの側から寄る(急に反対側へ回らない)
    away.y = 0.0f;
    if (away.LengthSquared() < 0.01f) away = Vector3(0.0f, 0.0f, -1.0f);
    away.Normalize();
    const Vector3 closePos = target + away * 9.0f + Vector3(0.0f, 4.5f, 0.0f);  // 斜め上9mから
    m_camera.SetPosition(m_orbitPos + (closePos - m_orbitPos) * w);
    m_camera.SetLookat(m_orbitLook + (target - m_orbitLook) * w);
    if (m_highlightTimer <= 0.0f) m_highlightBot = nullptr;
}

// 背景の模擬戦を描く(draw から毎フレーム)。描く物ごとの関数を、この順に呼ぶ(部品はこの下に同じ順で並ぶ)
void TitleScene::DrawBackgroundDemo(uint64_t delta)
{
    (void)delta;

    DrawDemoShadowPass();  // 本物の影: 太陽から見た深度に、マップとBotを描いておく
    m_camera.Draw();       // カメラのビュー・投影行列をGPUに反映
    DrawDemoArena();       // 空・マップ・空の飾り・足元の丸い影
    DrawDemoBullets();     // 弾(飴玉)
    DrawDemoBots();        // Bot(陣営の色の輪郭線と本体)
    DrawDemoHeldItems();   // 手に持った銃・盾
    DrawDemoPillars();     // 参加・退出の光の柱(加算合成。一番最後)
}

// Bot1体の描く位置・向き・大きさ(参加は上から降りてきて、退出はその場で縮む。吹っ飛んでいる間は浮き、
// 落とし穴・場外へ落ちたら沈んで縮む)。描かない時(参加していない・沈みきった)はfalse。影・本体・持ち物の描画で使う
bool TitleScene::DemoBotWorld(const DemoBot& b, Matrix4x4& out)
{
    if (!b.active) return false;
    float drop = 0.0f;
    float shrink = 1.0f;
    if (b.joinAnim > 0.0f)
    {
        const float k = b.joinAnim / kJoinAnimTime;  // 1→0
        drop = kJoinDropHeight * k * k;
    }
    if (b.leaveAnim > 0.0f) shrink = b.leaveAnim / kLeaveAnimTime;  // 1→0
    if (b.fell)
    {
        // 落とし穴・場外: 最初の0.6秒で下へ沈みながら縮む(その後は見えないまま、自陣のスポーン地点から戻るのを待つ)
        const float k = std::clamp((BalanceConfig::ringOutRespawnDelay - b.stateTimer) / 0.6f, 0.0f, 1.0f);  // 0→1
        drop -= 3.0f * k * k;
        shrink *= 1.0f - k;
        if (shrink <= 0.01f) return false;
    }
    SRT srt{};
    srt.pos = b.pos + Vector3(0.0f, drop + b.flyHeight + b.visualLift, 0.0f);  // 体の下端を全員同じ高さへそろえる
    srt.rot.y = b.yaw;
    srt.scale = Vector3(b.scale, b.scale, b.scale) * shrink;
    out = srt.GetMatrix();
    return true;
}

// 本物の影(試合と同じ): 太陽から見た深度に、マップとBotを描いておく
void TitleScene::DrawDemoShadowPass()
{
    if (m_arena.BeginShadowPass({}))
    {
        ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();
        Renderer::GetDeviceContext()->PSSetShader(nullptr, nullptr, 0);
        for (auto& bp : m_demoBots)
        {
            Matrix4x4 world;
            if (!DemoBotWorld(*bp, world)) continue;
            Renderer::SetWorldMatrix(&world);
            bp->animator.Draw();
        }
        Renderer::EndShadowPass();
    }
}

// 空と、試合と同じマップ(ポップ柄の壁・遮蔽物・拠点・落とし穴・爆弾積み木・ばね床)・空の飾り・足元の丸い影
void TitleScene::DrawDemoArena()
{
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    m_groundMaterial.SetGPU();
    m_sky.Draw(m_camera.GetPosition());
    m_arena.DrawWorld(0.0f);
    m_arena.DrawContactShadows();  // 壁・遮蔽物の根元の影(置いてある感じを出す)
    m_arena.DrawHoles();
    m_arena.DrawProps({}, {}, static_cast<float>(ImGui::GetTime()));  // 爆弾積み木・ばね床(最初の置き方のまま)
    m_arena.DrawBackdrop(static_cast<float>(ImGui::GetTime()));  // 空の飾り(試合と同じ)

    // 足元の丸い影(吹っ飛んで浮いているほど小さく。落ちた人は出さない)
    for (const auto& bp : m_demoBots)
    {
        const DemoBot& b = *bp;
        if (!b.active || b.fell || b.joinAnim > 0.0f) continue;
        m_arena.DrawBlobShadow(b.pos + Vector3(0.0f, b.flyHeight, 0.0f), 0.28f);
    }
    // 飛んでいる弾の真下の小さな影(本編と同じ)
    for (const auto& bullet : m_demoBullets)
    {
        const float radius = kBulletHitRadius * (bullet.charged ? BalanceConfig::chargeRadiusMultiplier : 1.0f);  // 弾の半径(DrawDemoBullets と同じ)
        m_arena.DrawBulletShadow(bullet.pos, radius, 0.28f);
    }
}

// 弾(本編と同じ飴玉の見た目・大きさ。BulletLook。普通の弾はピンク、パリィ返しの弾は水色、溜め撃ちは黄色で大きい)
void TitleScene::DrawDemoBullets()
{
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    const Vector3 cameraPos = m_camera.GetPosition();  // つやをカメラ側に乗せる
    for (const auto& bullet : m_demoBullets)
    {
        const BulletLook::Kind kind = bullet.reflected ? BulletLook::Kind::Reflected
                                    : bullet.charged ? BulletLook::Kind::Charged : BulletLook::Kind::Normal;  // 飴の色
        const float radius = kBulletHitRadius * (bullet.charged ? BalanceConfig::chargeRadiusMultiplier : 1.0f);  // 弾の半径(当たりと同じ)
        BulletLook::Draw(bullet.pos, bullet.vel, radius, kind, cameraPos, bullet.age);
    }
}

// Bot(陣営の色の輪郭線と本体)。Botキャラクターはボーンスキニング方式なので、専用のスキンシェーダーに切り替える。
// 輪郭線はGameSceneと同じインバーテッドハル方式(体の真ん中の高さを中心に僅かに拡大した単色を裏面だけ描いてから、本体を重ねる)
void TitleScene::DrawDemoBots()
{
    ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();
    for (auto& bp : m_demoBots)
    {
        DemoBot& b = *bp;
        Matrix4x4 worldmtx;
        if (!DemoBotWorld(b, worldmtx)) continue;

        const Matrix4x4 grow = Matrix4x4::CreateTranslation(0.0f, -b.outlinePivot, 0.0f)
            * Matrix4x4::CreateScale(1.022f)  // 輪郭線の太さ(試合のおもちゃ箱風と同じ)
            * Matrix4x4::CreateTranslation(0.0f, b.outlinePivot, 0.0f);
        Matrix4x4 shellWorld = grow * worldmtx;
        Renderer::SetCullFrontOutline();  // CULL_FRONT + 深度バイアス
        Renderer::SetWorldMatrix(&shellWorld);
        b.animator.DrawFlatColor(b.team == 0 ? m_gunOutlineMaterial : m_shieldOutlineMaterial);
        Renderer::SetCullMode(D3D11_CULL_BACK);

        Renderer::SetWorldMatrix(&worldmtx);
        b.animator.Draw();
    }
}

// 手に持った銃・盾(試合と同じ。攻めは銃、守りは盾を持つ)。スキン無しのモデルなので、Shader3Dに戻してから描く。
// 守りのBotがガードしている時は、盾を体の正面の胸の高さに出す。落ちた後・参加/退出の演出中・手の位置が取れない時は描かない
void TitleScene::DrawDemoHeldItems()
{
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    HeldItemView::Init();
    for (auto& bp : m_demoBots)
    {
        DemoBot& b = *bp;
        Matrix4x4 worldmtx;
        if (!b.hasHands || b.state == DemoState::Down || b.joinAnim > 0.0f || b.leaveAnim > 0.0f || !DemoBotWorld(b, worldmtx)) continue;
        const Vector3 forward = ForwardFromYaw(b.yaw);
        const float height = b.bodyHeight;
        Vector3 hand = Vector3::Transform(b.team == 1 ? b.handLeft : b.handRight, worldmtx);
        if (b.team == 1 && b.guardBlend > 0.0f)
        {
            // 構えた盾は体の正面の胸の高さへ。手の位置から、構える途中の割合だけ寄せる
            const Vector3 center = Vector3::Transform(Vector3::Zero, worldmtx);
            const Vector3 guardPos = center + forward * (height * 0.32f) + Vector3(0.0f, height * 0.45f, 0.0f);
            const float k = b.guardBlend * b.guardBlend * (3.0f - 2.0f * b.guardBlend);
            hand = hand + (guardPos - hand) * k;
        }
        HeldItemView::Draw(b.team == 1 ? HeldItemView::Kind::Shield : HeldItemView::Kind::Gun, hand, forward, height);
    }
}

// 参加・退出の光の柱(陣営色、加算合成)。参加は降りてくる間に少しずつ細く・薄くなり、着地で消える。退出は縮むのに合わせて消える
void TitleScene::DrawDemoPillars()
{
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    Renderer::SetBlendState(BS_ADDITIVE);
    // 柱は一番最後に描くので、通常の深度テストのまま(壁の向こうの柱は隠れる)
    for (auto& bp : m_demoBots)
    {
        const DemoBot& b = *bp;
        if (!b.active) continue;
        float intensity = 0.0f;
        float width = 1.0f;
        if (b.joinAnim > 0.0f)
        {
            intensity = std::min(1.0f, b.joinAnim / kJoinAnimTime + 0.3f);
            width = 0.6f + 0.4f * (b.joinAnim / kJoinAnimTime);
        }
        else if (b.leaveAnim > 0.0f)
        {
            intensity = b.leaveAnim / kLeaveAnimTime;
            width = 0.4f + 0.6f * intensity;
        }
        if (intensity <= 0.0f) continue;

        const Color teamCol = (b.team == 0) ? Color(1.0f, 0.55f, 0.15f, 1.0f) : Color(0.25f, 0.6f, 1.0f, 1.0f);
        MATERIAL m{};
        m.Emission = Color(teamCol.x * intensity * 0.8f, teamCol.y * intensity * 0.8f, teamCol.z * intensity * 0.8f, 1.0f);
        m.TextureEnable = FALSE;
        m_pillarMaterial.SetMaterial(m);
        m_pillarMaterial.SetGPU();

        SRT srt{};
        srt.pos = b.pos;
        srt.scale = Vector3(width * b.bodyRadius * 1.4f, 1.0f, width * b.bodyRadius * 1.4f);
        Matrix4x4 worldmtx = srt.GetMatrix();
        Renderer::SetWorldMatrix(&worldmtx);
        m_pillarRenderer->Draw();
    }
    Renderer::SetBlendState(BS_ALPHABLEND);
}

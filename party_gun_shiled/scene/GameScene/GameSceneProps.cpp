// GameSceneの部品: 置いてある物。爆弾積み木(体で押す・転がす・導火線・爆発・連鎖・元に戻る)・ばね床(板の動き・跳ねる・着地の爆発)・
// 爆発の吹っ飛ばしと見た目と、それらの合図(制圧ゲージ・アイテム・弾の跳ね返し/消滅など、物の合図)を受け取る所を受け持つ。
// 転がり方は shared\BombRoll.h の式を審判と共有し、どの画面でも同じように転がす。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../../shared/Referee.h"                   // サーバーの審判と同じ式(弾の番号など)

using namespace GameSceneHelpers;

// 爆弾積み木の今の見た目(描くのは ArenaView)。地面を描く時と影を描く時に呼ぶ。
// 爆発した・落ちた後は消え、火が付いている間は爆発が近づくほど速く点滅する
std::vector<ArenaView::BombLook> GameScene::BombLooks() const
{
    const float now = static_cast<float>(ImGui::GetTime());
    std::vector<ArenaView::BombLook> looks(m_bombStates.size());
    for (size_t i = 0; i < m_bombStates.size(); i++)
    {
        const BombState& b = m_bombStates[i];
        looks[i].visible = (b.state != 2);
        looks[i].hasPos = true;  // 置き場所ではなく、転がった先へ描く
        looks[i].pos = BombPos(i);
        looks[i].spin = b.body.angle - Pgs::BombRoll::HomeAngle(i);  // 置き場所の向きから、転がって回った分
        if (b.state == 1)
        {
            // 点滅の速さ: 火が付いた直後は 10、爆発の直前は 40(sin に掛ける角速度、ラジアン/秒)
            const float speed = 10.0f + 30.0f * (1.0f - std::clamp(b.timer / std::max(0.01f, BalanceConfig::bombFuseTime), 0.0f, 1.0f));
            looks[i].blink = 0.5f + 0.5f * std::sin(now * speed);
        }
    }
    return looks;
}

// 置いてある物と、試合ごとに届き直す物を最初に戻す。フェーズが変わる時(ResetMatchProgress)に呼ぶ。
// 爆弾積み木はすべて元の置き場所に、ばね床・爆発の見た目・アイテム・サーバーの制圧ゲージと時計の値も最初に戻す
void GameScene::ResetProps()
{
    ResetBombs();  // 転がった爆弾積み木も、元の置き場所・向きへ戻す
    m_springSquash.assign(MapLayout::Springs().size(), 0.0f);
    m_blastFx.clear();
    m_springCooldown = 0.0f;
    m_fieldItems.clear();         // アイテムも、試合・練習の始まりで全部消す
    ClearMyItems();
    m_itemSpawnTimer = 6.0f;      // 最初のアイテムは始まってから6秒後(審判の ClearWorld と同じ)
    m_serverCaptureSeen = false;  // サーバーの制圧ゲージも、試合ごとに届き直すのを待つ
    m_serverCaptureProgress = 0.0f;
    m_serverCaptureDone = false;
    m_serverTimeRemaining = BalanceConfig::matchTimeLimit;  // サーバーの時計も、試合ごとに届き直すのを待つ
    m_serverResult = 0;
}

// 爆発の見た目だけを出す(吹っ飛ばしは決めない): 広がって消える半透明の球と、火花・音。
// 近く(半径の3倍以内)で起きた爆発は、近いほど画面を強く揺らす。center=爆発の真ん中、radius=爆発の半径(m)、kind=爆発の種類(色が変わる)
void GameScene::AddBlastFx(const Vector3& center, float radius, BlastKind kind)
{
    m_blastFx.push_back({ center, radius, 0.0f, static_cast<int>(kind) });
    if (m_blastFx.size() > 24) m_blastFx.erase(m_blastFx.begin());  // 出しすぎないよう、古いものから捨てる
    SoundManager::PlayAt(Se::Blast, center, kind == BlastKind::Spring ? 0.8f : 1.0f);
    SpawnParryBurst(center + Vector3(0.0f, 0.4f, 0.0f));
    SpawnParryBurst(center + Vector3(0.0f, 1.0f, 0.0f));
    const Vector3 me = m_player->getSRT().pos;
    const float distToMe = Vector3(me.x - center.x, 0.0f, me.z - center.z).Length();
    if (distToMe < radius * 3.0f)
    {
        m_shakeTimer = m_shakeDuration;
        m_shakeAmplitudeDeg = std::max(m_shakeAmplitudeDeg, 2.5f * (1.0f - distToMe / (radius * 3.0f)) + 0.5f);
    }
}

// 爆発する: 見た目を出し、decide なら範囲の人を吹っ飛ばして、近くの爆弾積み木に火を付ける(審判の Referee::Explode と同じ式)。
// center=爆発の真ん中、radius=半径(m)、addPct=真ん中で増えるふっとび%、baseDist=真ん中での基本の距離(m)、
// byId・byTeam=爆発を起こした人とその陣営(手柄と、味方かの見分けに使う)、
// decide=吹っ飛ぶ人をこの画面で決めるか(審判なしの時の、爆発を起こした人の画面だけ true)、hitSelf=自分も巻き込むか
void GameScene::Explode(const Vector3& center, float radius, float addPct, float baseDist, int byId, int byTeam, bool decide, BlastKind kind, bool hitSelf)
{
    AddBlastFx(center, radius, kind);
    if (!decide)
    {
        return;  // 吹っ飛ぶ人を決めるのは爆発を起こした人(審判ありならサーバー)。ここでは見た目だけ
    }

    // 足元footの人が、この爆発でどれだけ・どちらへ吹っ飛ぶか。範囲の外ならfalse(真ん中ほど強く、ふちでは半分)
    auto knockFor = [&](const Vector3& foot, int team, float& add, float& base, Vector3& dir) -> bool
        {
            Vector3 d(foot.x - center.x, 0.0f, foot.z - center.z);
            const float dist = d.Length();  // 爆発の真ん中からの水平の距離(m)
            if (dist > radius) return false;
            // 高く飛び越えている(足元が真ん中より radius 以上高い)・ずっと下にいる人には届かない。
            // 下は「頭の少し上」(背丈 + 0.5m)まで届く(曲射が胸や頭に当たって爆発した時も、当たった本人を吹っ飛ばすため)
            if (foot.y - center.y > radius || center.y - foot.y > BalanceConfig::playerHeight + 0.5f) return false;
            const float falloff = 1.0f - 0.5f * (dist / radius);  // 真ん中で1、ふちで 0.5
            add = (team != byTeam) ? addPct * falloff : 0.0f;  // 味方は押されるだけ
            base = baseDist * falloff;
            // 押す向きは真ん中から外へ。ちょうど真ん中にいる時は、爆発を起こした人の ID から決めた向き(全員の画面で同じになる)
            dir = (dist > 0.05f) ? d / dist : Vector3(std::sin(static_cast<float>(byId) * 2.4f), 0.0f, std::cos(static_cast<float>(byId) * 2.4f));
            return true;
        };

    // 相手(見えていて生きている人)
    for (const auto& [id, s] : RemotePlayers())
    {
        if (s.team == static_cast<int>(PlayerTeam::Neutral) || !s.isAlive || !ShouldShowRemotePlayer(s)) continue;
        float add = 0.0f, base = 0.0f;
        Vector3 dir;
        if (knockFor(Vector3(s.posX, s.posY, s.posZ), s.team, add, base, dir))
        {
            QueueKnock(id, dir, add, base, KnockCause::Blast);
        }
    }
    // 自分(合図は自分には戻らないので、ここで直接吹っ飛ぶ。%が増えない時は手柄の人を付けない)
    if (hitSelf && m_player->IsAlive() && m_player->GetTeam() != PlayerTeam::Neutral)
    {
        float add = 0.0f, base = 0.0f;
        Vector3 dir;
        if (knockFor(m_player->getSRT().pos, static_cast<int>(m_player->GetTeam()), add, base, dir))
        {
            KnockMe(dir, add, base, (add > 0.0f) ? byId : -1, KnockCause::Blast);
        }
    }
    // 近くの置いてある爆弾積み木にも火を付ける(連鎖。連鎖した物は 0.35秒で早く爆発する)。転がった先の位置で、
    // 爆発の半径 + 積み木の半分の大きさまで届く(審判と同じ)
    for (size_t i = 0; i < m_bombStates.size(); i++)
    {
        if (m_bombStates[i].state != 0) continue;
        const Vector3 bp = BombPos(i);
        const Vector3 d(bp.x - center.x, 0.0f, bp.z - center.z);
        if (d.Length() <= radius + MapLayout::kBombSize * 0.5f)
        {
            IgniteBomb(static_cast<int>(i), byId, byTeam, true, 0.35f);
        }
    }
}

// 爆弾積み木(index 番)に火を付ける。igniterId・igniterTeam=火を付けた人とその陣営(爆発の手柄と、味方かの見分けに使う)、
// sendEvent=火を付けた合図を全員へ送るか(自分の画面で決めた時だけ true)、fuse=爆発までの秒(導火線)。
// 位置と速さ(転がっている途中)はそのまま残し、火の情報だけ書き換える
void GameScene::IgniteBomb(int index, int igniterId, int igniterTeam, bool sendEvent, float fuse)
{
    if (index < 0 || index >= static_cast<int>(m_bombStates.size())) return;
    BombState& b = m_bombStates[index];  // state: 0=置いてある, 1=火が付いている, 2=爆発した・落ちて消えている
    if (b.state == 1)
    {
        // 2人がほぼ同時に火を付けた: 番号の小さい人を火を付けた人にそろえる(全員が同じ決め方をするので、吹っ飛ばすのは1人だけになる)
        if (igniterId >= 0 && (b.igniterId < 0 || igniterId < b.igniterId))
        {
            b.igniterId = igniterId;
            b.igniterTeam = igniterTeam;
        }
        return;
    }
    if (b.state != 0) return;  // 爆発した後で、まだ元に戻っていない
    b.state = 1;
    b.timer = fuse;
    b.igniterId = igniterId;
    b.igniterTeam = igniterTeam;
    SoundManager::PlayAt(Se::Fuse, BombPos(static_cast<size_t>(index)) + Vector3(0.0f, 0.6f, 0.0f));
    if (sendEvent)
    {
        GameEventPacket ev{};
        ev.senderId = m_myPlayerId;
        ev.type = static_cast<int>(GameEventType::BombIgnite);
        ev.targetId = index;
        ev.originX = fuse;          // 爆発までの時間(秒)
        ev.shotKind = igniterTeam;  // 火を付けた人の陣営
        m_pendingEvents.push_back(ev);
    }
}

// 届いた物の合図を反映する(制圧ゲージ・爆弾積み木・アイテム・弾の跳ね返し/消滅・爆発の見た目)。
// 毎フレーム、届いた吹っ飛ばしを反映した後に update から呼ぶ。合図の欄の意味は種類ごとに違う(NetworkTypes.h の GameEventType)
void GameScene::ApplyBombAndBlastEvents()
{
    for (const auto& ev : m_network.GetAndClearPropEvents())
    {
        if (ev.type == static_cast<int>(GameEventType::CaptureState))
        {
            // サーバーが全員の位置から計算した制圧ゲージ(damage、0〜100。0.1秒ごとに届く)。審判ありの試合中は、ホストの計算の代わりにこれを使う
            if (m_phase != GamePhase::Match) continue;
            m_serverCaptureSeen = true;
            m_serverCaptureProgress = std::clamp(ev.damage, 0.0f, 100.0f);
            m_serverCaptureDone = m_serverCaptureDone || (ev.shotKind == 1);  // shotKind=1 なら制圧が完了した
            // 残り時間(originX、秒)と決着(originY: 0=まだ, 1=銃の陣営の勝ち, 2=盾の陣営の勝ち)もサーバーが決める。決着は一度決まったら戻さない
            m_serverTimeRemaining = std::max(0.0f, ev.originX);
            const int result = static_cast<int>(ev.originY + 0.5f);
            if (result == 1 || result == 2) m_serverResult = result;
            continue;
        }
        if (ev.type == static_cast<int>(GameEventType::BombIgnite))
        {
            // だれか(審判ありならサーバー)が爆弾積み木に火を付けた。導火線(originX、秒)が 0〜5秒の外なら、ふつうの導火線にする
            const float fuse = (ev.originX > 0.0f && ev.originX < 5.0f) ? ev.originX : BalanceConfig::bombFuseTime;
            IgniteBomb(ev.targetId, ev.senderId, ev.shotKind, false, fuse);
        }
        else if (ev.type == static_cast<int>(GameEventType::BombMove))
        {
            ApplyBombMove(ev);  // 爆弾積み木が転がった・落ちた・爆発した
        }
        else if (ev.type == static_cast<int>(GameEventType::ItemSpawn))
        {
            // アイテムが出た(審判なしならホスト、審判ありならサーバーが出す): 同じ番号の物がまだ無ければ置く(試合中だけ)
            if (m_phase != GamePhase::Match) continue;
            bool exists = false;
            for (const auto& item : m_fieldItems) if (item.uid == ev.targetId) exists = true;
            if (!exists)
            {
                m_fieldItems.push_back({ ev.targetId, std::clamp(ev.shotKind, 0, static_cast<int>(ItemKind::Count) - 1), Vector3(ev.originX, ev.originY, ev.originZ), 0.0f });
            }
        }
        else if (ev.type == static_cast<int>(GameEventType::BulletUpdate))
        {
            // サーバーの審判が弾を跳ね返した(パリィ): 自分の画面の弾も同じ位置・速さにそろえる(見当たらなければ作る)。
            // 合図には撃った人(senderId)と通し番号(targetId)が入っているので、弾の番号に戻して探す。
            // shotKind の一番下のビット(shotKind & 1)=パリィ返しの弾か、damage=跳ね返した人の ID
            const long long netId = Pgs::Referee::BulletNetId(ev.senderId, ev.targetId);
            Bullet* b = FindBulletByNetId(netId);
            if (b == nullptr)
            {
                Bullet nb{};
                nb.netId = netId;
                nb.ownerId = ev.senderId;  // 撃った人
                nb.ownerTeam = (nb.ownerId == m_myPlayerId) ? static_cast<int>(m_player->GetTeam()) : -1;  // 他の人の弾の陣営は分からないので -1(見た目だけの弾)
                m_bullets.push_back(nb);
                b = &m_bullets.back();
            }
            b->position = Vector3(ev.originX, ev.originY, ev.originZ);
            b->velocity = Vector3(ev.dirX, ev.dirY, ev.dirZ);
            b->isReflectedHoming = (ev.shotKind & 1) != 0;
            b->parriedById = static_cast<int>(ev.damage);
            b->age = 0.0f;
            b->serverGone = false;  // サーバーは当たった時に先に「消えた」を送り、パリィならその後に跳ね返しを送るので、消す印を外す
            SpawnParryBurst(b->position);  // 跳ね返した所の火花
            SoundManager::PlayAt(Se::Parry, b->position);
        }
        else if (ev.type == static_cast<int>(GameEventType::BulletGone))
        {
            // サーバーの審判で、弾が何かに当たって消えた。すぐには消さず、この画面でも当たる所まで少しだけ飛ばす。
            // この画面の弾はサーバーの弾より少し後ろにあるので、すぐ消すと、当たった人の目の前(0.3mほど手前)で消えて見えるため
            constexpr float kGoneGraceSeconds = 0.12f;  // 消すまで飛ばす長さ(秒。弾速20m/秒で2.4m。ずれの大きい時でも人に届く長さ)
            const long long netId = Pgs::Referee::BulletNetId(ev.senderId, ev.targetId);  // 撃った人と通し番号から、弾の番号に戻す
            if (Tracing()) NetTrace::Gone(m_myPlayerId, netId);  // 計測: どの弾が当たったとサーバーが決めたか
            for (auto& b : m_bullets)
            {
                if (b.netId >= 0 && b.netId == netId && !b.serverGone)
                {
                    b.serverGone = true;
                    b.goneTimer = kGoneGraceSeconds;
                }
            }
        }
        else if (ev.type == static_cast<int>(GameEventType::ItemPickup))
        {
            // 自分が拾ったとサーバーが決めた(審判あり): 効き目を受け取る
            if (ev.senderId == m_myPlayerId && RefereeOn())
            {
                const int kind = std::clamp(ev.shotKind, 0, static_cast<int>(ItemKind::Count) - 1);
                ApplyItemPickup(kind);  // 効き目を受け取り、音・振動・画面の演出
            }
            // 誰かが拾った: そのアイテムを消す
            m_fieldItems.erase(std::remove_if(m_fieldItems.begin(), m_fieldItems.end(),
                [&](const FieldItem& item) { return item.uid == ev.targetId; }), m_fieldItems.end());
        }
        else if (ev.type == static_cast<int>(GameEventType::BlastFx))
        {
            // 爆発の見た目だけの合図(ばね床の着地など。damage=半径 m、shotKind=爆発の種類)
            if (ev.senderId == m_myPlayerId) continue;  // 自分のばね床の着地は、自分の画面でもう出している
            const int kind = std::clamp(ev.shotKind, 0, 2);
            AddBlastFx(Vector3(ev.originX, ev.originY, ev.originZ), std::clamp(ev.damage, 0.5f, 8.0f), static_cast<BlastKind>(kind));
        }
    }
}

// 爆弾積み木とばね床を毎フレーム進める(update から、物の合図を反映した後に呼ぶ)。
// 「爆発の見た目 → 爆弾積み木 → ばね床の板 → 自分が跳ねる → 着地の爆発」の順。部品はこの下に同じ順で並ぶ
void GameScene::UpdateBombsAndSprings(float deltaSeconds)
{
    AgeBlastFx(deltaSeconds);        // 爆発の見た目を進める
    UpdateBombBlocks(deltaSeconds);  // 爆弾積み木: 押す・転がす・導火線が燃え尽きたら爆発し、しばらくしたら元に戻る
    UpdateSpringPads(deltaSeconds);  // ばね床の板: 誰かが乗っている間は沈め、離れたらぽんと飛び出す

    if (!m_player->IsAlive() || m_player->GetTeam() == PlayerTeam::Neutral) return;
    if (m_phase != GamePhase::Match && m_phase != GamePhase::Practice) return;

    const Vector3 pos = m_player->getSRT().pos;  // 自分の足元
    TryMySpringLaunch(pos);           // 自分がばね床に乗ったら跳ねる
    MySpringLandingBlast(pos);        // ばね床で跳ねて着地したら、着地した所で爆発する
}

// 爆発の見た目の経過秒を進め、0.4秒たった物を消す(描く時の広がり方も 0.4秒で1周する。DrawBlastFx)
void GameScene::AgeBlastFx(float deltaSeconds)
{
    for (auto& fx : m_blastFx) fx.age += deltaSeconds;
    m_blastFx.erase(std::remove_if(m_blastFx.begin(), m_blastFx.end(), [](const BlastFx& fx) { return fx.age >= 0.4f; }), m_blastFx.end());
}

// 爆弾積み木: 体で押す → 転がす → 落ちた・相手にぶつかった・導火線が燃え尽きたら爆発 → しばらくしたら元に戻る。
// 転がり方・押し離し方は審判の StepBombs と同じ式(shared\BombRoll.h)。マップの大きさが変わって数が合わなければ作り直す
void GameScene::UpdateBombBlocks(float deltaSeconds)
{
    if (m_bombStates.size() != MapLayout::Bombs().size()) ResetBombs();
    if (m_phase == GamePhase::Match || m_phase == GamePhase::Practice) PushBombsWithMyBody();

    // ① 転がす(落ちた物はここで片付ける)。向きは転がった道のりの分だけ回り、止まっても直さない(当たりの箱も同じ向き)
    for (size_t i = 0; i < m_bombStates.size(); i++)
    {
        BombState& b = m_bombStates[i];
        if (b.state == 2)
        {
            b.timer -= deltaSeconds;
            if (b.timer <= 0.0f)  // bombRespawnTime 秒たったら、元に戻す(審判も同じ時間で戻すので、合図は無い)
            {
                b = BombState{};
                b.body.pos = MapData::Bombs()[i];               // 元の置き場所に戻る
                b.body.angle = Pgs::BombRoll::HomeAngle(i);      // 元の向き
            }
            continue;
        }
        const bool fell = Pgs::BombRoll::Step(b.body, deltaSeconds);
        if (fell)
        {
            // 落とし穴・場外へ落ちた: 火が付いていればその場で爆発、付いていなければ消えて、しばらくして元の場所に戻る。
            // 審判ありで、この画面だけで「落ちた」と決めた物には印(fellHere)を付ける(サーバーでは落ちていなかった時に戻すため。ApplyBombMove)
            if (b.state == 1) ExplodeBombLocal(i, b.igniterId == m_myPlayerId && !RefereeOn());
            else { b.state = 2; b.timer = BalanceConfig::bombRespawnTime; b.body.vel = Pgs::V3(0.0f, 0.0f, 0.0f); b.fellHere = RefereeOn(); }
        }
    }

    // ② 爆弾積み木どうしが重ならないように押し離す(サーバーの審判と同じ式。どの画面でも同じように起きるので、知らせない)
    {
        std::vector<Pgs::BombRoll::Body*> bodies;  // 消えていない爆弾積み木
        for (auto& b : m_bombStates)
        {
            if (b.state != 2) bodies.push_back(&b.body);
        }
        Pgs::BombRoll::SeparatePairs(bodies);
    }

    // ③ 導火線・相手にぶつかった
    for (size_t i = 0; i < m_bombStates.size(); i++)
    {
        BombState& b = m_bombStates[i];
        if (b.state == 2) continue;
        // 吹っ飛ぶ人を決めるのは、審判なしの時の、火を付けた人の画面だけ(審判ありならサーバーが決めるので見た目だけ)
        const bool decide = (b.igniterId == m_myPlayerId && !RefereeOn());
        if (b.state == 1)
        {
            b.timer -= deltaSeconds;
            // 火が付いて転がっている爆弾積み木が相手にぶつかったら、導火線を待たずに爆発する。
            // 審判なしなら火を付けた人の画面で見て、全員へ知らせる(審判ありなら、サーバーが決めた爆発が BombMove で届く)
            const bool contact = decide && BombTouchesEnemyOfIgniter(b);
            if (b.timer <= 0.0f || contact)
            {
                if (contact) SendBombMove(static_cast<int>(i), 2);  // 2=この位置で爆発した(導火線より早いので、全員の画面で同じ所・同じ時に爆発させる)
                ExplodeBombLocal(i, decide);
            }
        }
    }
}

// 爆弾積み木(index 番)の今の足元の位置(転がった先。高さは床の 0)。まだ作っていなければ元の置き場所
Vector3 GameScene::BombPos(size_t index) const
{
    if (index >= m_bombStates.size())
    {
        return (index < MapLayout::Bombs().size()) ? MapLayout::Bombs()[index] : Vector3();
    }
    const Pgs::V3& p = m_bombStates[index].body.pos;
    return Vector3(p.x, 0.0f, p.z);
}

// 爆弾積み木を全部、元の置き場所・向きに火の付いていない状態で置き直す(審判の ResetBombs と同じ)
void GameScene::ResetBombs()
{
    const auto& home = MapData::Bombs();  // 元の置き場所
    m_bombStates.assign(home.size(), BombState{});
    for (size_t i = 0; i < home.size(); i++)
    {
        m_bombStates[i].body.pos = home[i];
        m_bombStates[i].body.angle = Pgs::BombRoll::HomeAngle(i);  // 置き場所ごとに少し回してある(サーバーと同じ)
    }
}

// 爆弾積み木(index 番)を dir の水平の向きへ、速さ speed(m/秒)で転がし始める。send なら転がり出した位置と速さを全員へ知らせる。
// 弾が当たった時(GameSceneBullets)に呼ぶ
void GameScene::KickBombLocal(int index, const Vector3& dir, float speed, bool send)
{
    if (index < 0 || index >= static_cast<int>(m_bombStates.size()) || m_bombStates[index].state == 2) return;
    Pgs::BombRoll::Kick(m_bombStates[index].body, Pgs::V3(dir.x, 0.0f, dir.z), speed);
    if (send) SendBombMove(index, 0);
}

// 爆弾積み木(index 番)の今の位置・速さ・向きを、BombMove の合図で全員へ送る(審判なしの時)。
// kind: 0=転がっている・止まった, 1=落ちて消えた, 2=この位置で爆発した(審判の EmitBombMove と同じ欄の使い方)
void GameScene::SendBombMove(int index, int kind)
{
    if (index < 0 || index >= static_cast<int>(m_bombStates.size())) return;
    const Pgs::BombRoll::Body& body = m_bombStates[index].body;
    GameEventPacket ev{};
    ev.senderId = m_myPlayerId;
    ev.type = static_cast<int>(GameEventType::BombMove);
    ev.targetId = index;
    ev.originX = body.pos.x;
    ev.originY = 0.0f;
    ev.originZ = body.pos.z;
    ev.dirX = body.vel.x;
    ev.dirZ = body.vel.z;
    ev.damage = body.angle;  // 向き(ラジアン)。damage の欄を借りて送る
    ev.shotKind = kind;
    m_pendingEvents.push_back(ev);
}

// 自分の体で触れている爆弾積み木を、自分から離れる向きへ bombPushRollSpeed(m/秒)で押す(火は付けない)。毎フレーム、試合・練習の間だけ呼ぶ。
// 審判なしなら全員へ知らせる。審判ありなら、サーバーが同じように押して知らせてくるので、自分の画面で先に転がし始めるだけ
void GameScene::PushBombsWithMyBody()
{
    if (!m_player->IsAlive() || m_player->GetTeam() == PlayerTeam::Neutral) return;
    const Vector3 me = m_player->getSRT().pos;  // 自分の足元
    for (size_t i = 0; i < m_bombStates.size(); i++)
    {
        BombState& b = m_bombStates[i];
        if (b.state == 2) continue;
        Pgs::V3 pushDir;
        // 体の大きさ(ジャンボの間は大きい)も掛けて、サーバーの審判と同じ幅で触れたかを見る
        if (!Pgs::BombRoll::BodyTouches(b.body, Pgs::V3(me.x, me.y, me.z), m_player->getSRT().rot.y, g_selfBodyScale, pushDir)) continue;
        // 速さが 1.5m/秒 より大きく変わった時だけ知らせる(押し続けている間、毎フレーム送らないように。審判の PushBombsByBodies と同じ)
        const Pgs::V3 before = b.body.vel;
        Pgs::BombRoll::Kick(b.body, pushDir, BalanceConfig::bombPushRollSpeed);
        const float dvx = b.body.vel.x - before.x;
        const float dvz = b.body.vel.z - before.z;
        if (!RefereeOn() && dvx * dvx + dvz * dvz > 1.5f * 1.5f) SendBombMove(static_cast<int>(i), 0);
    }
}

// 火が付いて転がっている爆弾積み木 b が、火を付けた人の敵(見えていて生きている人・自分)に触れたか(審判の BombTouchesEnemy と同じ決め方)。
// bombContactSpeed(m/秒)より遅い時は、触れても爆発させない(止まりかけの物に、相手が触れただけでは爆発しないように)
bool GameScene::BombTouchesEnemyOfIgniter(const BombState& b)
{
    const float vx = b.body.vel.x, vz = b.body.vel.z;
    if (vx * vx + vz * vz < BalanceConfig::bombContactSpeed * BalanceConfig::bombContactSpeed) return false;
    Pgs::V3 pushDir;
    for (const auto& [id, s] : RemotePlayers())
    {
        if (s.team == static_cast<int>(PlayerTeam::Neutral) || s.team == b.igniterTeam || !s.isAlive || !ShouldShowRemotePlayer(s)) continue;
        if (Pgs::BombRoll::BodyTouches(b.body, Pgs::V3(s.posX, s.posY, s.posZ), s.rotY, BalanceConfig::BodyScaleFromFlags(s.weaponFlags), pushDir)) return true;
    }
    // 自分が火を付けた人の敵なら、自分にぶつかっても爆発する(練習で自分の弾で転がした爆弾積み木は、自分の陣営なので爆発しない)
    if (m_player->IsAlive() && static_cast<int>(m_player->GetTeam()) != b.igniterTeam && m_player->GetTeam() != PlayerTeam::Neutral)
    {
        const Vector3 me = m_player->getSRT().pos;
        if (Pgs::BombRoll::BodyTouches(b.body, Pgs::V3(me.x, me.y, me.z), m_player->getSRT().rot.y, g_selfBodyScale, pushDir)) return true;  // 自分の体の大きさも掛ける
    }
    return false;
}

// 爆弾積み木(index 番)をこの画面で爆発させる: 消えた状態にし(bombRespawnTime 秒で元に戻る)、箱の真ん中の高さで爆発する。
// decide=吹っ飛ぶ人をこの画面で決めるか(Explode へ渡す)。審判の ExplodeBomb と同じ半径・強さ
void GameScene::ExplodeBombLocal(size_t index, bool decide)
{
    BombState& b = m_bombStates[index];
    const Vector3 pos = BombPos(index);  // 爆発する場所(転がった先の足元)
    const int igniterId = b.igniterId;
    const int igniterTeam = b.igniterTeam;
    b.state = 2;
    b.timer = BalanceConfig::bombRespawnTime;
    b.body.vel = Pgs::V3(0.0f, 0.0f, 0.0f);
    Explode(pos + Vector3(0.0f, MapLayout::kBombSize * 0.5f, 0.0f), BalanceConfig::bombBlastRadius,
        BalanceConfig::bombBlastAdd, BalanceConfig::bombBlastBase, igniterId, igniterTeam, decide, BlastKind::Bomb, true);
    // 拠点を揺らす: 盾の陣営が火を付けた爆弾積み木が拠点の中で爆発したら、制圧ゲージを bombBaseShake だけ戻す
    // (審判なしの試合で、ホストが制圧ゲージを数えている時だけ。審判ありならサーバーが戻す)
    const Vector3 base = MapLayout::BaseCenter();
    const bool inBase = Vector3(pos.x - base.x, 0.0f, pos.z - base.z).Length() <= MapLayout::BaseRadius();
    if (inBase && igniterTeam == static_cast<int>(PlayerTeam::Shield) && m_phase == GamePhase::Match && !RefereeOn() && IsLocalHost())
    {
        m_baseCaptureProgress = std::max(0.0f, m_baseCaptureProgress - BalanceConfig::bombBaseShake);
    }
}

// 届いた「爆弾積み木が転がった」の合図(BombMove): 自分の画面の積み木を、その位置・速さ・向きにそろえる(続きは同じ式で転がす)。
// 落ちて消えた(shotKind=1)・その位置で爆発した(shotKind=2)、の知らせも受け取る(もう自分の画面で爆発していれば何もしない)
void GameScene::ApplyBombMove(const GameEventPacket& ev)
{
    if (ev.targetId < 0 || ev.targetId >= static_cast<int>(m_bombStates.size())) return;
    if (m_phase != GamePhase::Match && m_phase != GamePhase::Practice) return;
    BombState& b = m_bombStates[ev.targetId];
    if (b.state == 2)
    {
        // もう爆発・落下して消えている。ただし、この画面だけで「落ちた」と先に決めて消した爆弾積み木が、
        // サーバーでは落ちずに止まっていた(止まった位置が届いた)なら、その位置に戻す。
        // 転がっている途中の知らせでは戻さない(サーバーでもこの後に落ちることが多く、戻すと一瞬だけ見えてまた消える)
        const bool stoppedOnServer = (ev.shotKind == 0) && (ev.dirX * ev.dirX + ev.dirZ * ev.dirZ
            <= Pgs::BombRoll::kStopSpeed * Pgs::BombRoll::kStopSpeed);
        if (!b.fellHere || !stoppedOnServer) return;
        b = BombState{};  // 置いてある(火の付いていない)状態に戻す(この画面で落ちたと決めるのは、火の付いていない物だけ)
    }
    b.body.pos = Pgs::V3(ev.originX, 0.0f, ev.originZ);
    b.body.vel = Pgs::V3(ev.dirX, 0.0f, ev.dirZ);
    if (std::isfinite(ev.damage)) b.body.angle = ev.damage;  // 向きもそろえる(見た目と当たりの箱)
    if (ev.shotKind == 1)
    {
        b.state = 2;
        b.timer = BalanceConfig::bombRespawnTime;
        b.body.vel = Pgs::V3(0.0f, 0.0f, 0.0f);
    }
    else if (ev.shotKind == 2)
    {
        ExplodeBombLocal(static_cast<size_t>(ev.targetId), false);  // 吹っ飛ばしは、知らせた側(サーバーか火を付けた人)が決めて送ってくる
    }
}

// ばね床の板の見た目: 誰か(自分でも相手でも)が乗っている間は板を沈め(m_springSquash を負の値に)、離れたらぽんと飛び出す(0.3秒→0)。
// 自分が跳ねた時だけでなく、相手が乗った時も板を動かす(相手が跳ねても板が動かないと不自然に見えるため)。
// 跳ねた後の待ち時間(m_springCooldown)もここで減らす
void GameScene::UpdateSpringPads(float deltaSeconds)
{
    const auto& springs = MapLayout::Springs();
    if (m_springSquash.size() != springs.size()) m_springSquash.assign(springs.size(), 0.0f);
    // 乗っている人がいるか(足元が板の丸の中で、高さが 0.35m 以下)
    std::vector<char> pressed(springs.size(), 0);
    auto press = [&](const Vector3& foot)
        {
            if (foot.y > 0.35f) return;
            for (size_t i = 0; i < springs.size(); i++)
            {
                const float dx = foot.x - springs[i].center.x, dz = foot.z - springs[i].center.z;
                if (dx * dx + dz * dz <= springs[i].radius * springs[i].radius) pressed[i] = 1;
            }
        };
    const bool inPlay = (m_phase == GamePhase::Match || m_phase == GamePhase::Practice);
    if (inPlay && m_player->IsAlive() && m_player->GetTeam() != PlayerTeam::Neutral) press(m_player->getSRT().pos);
    for (const auto& [id, state] : RemotePlayers())
    {
        if (!inPlay || state.team == static_cast<int>(PlayerTeam::Neutral) || !state.isAlive || !ShouldShowRemotePlayer(state)) continue;
        press(Vector3(state.posX, state.posY, state.posZ));
    }
    for (size_t i = 0; i < springs.size(); i++)
    {
        float& s = m_springSquash[i];
        if (pressed[i])      s = -1.0f;                             // 沈めたまま
        else if (s < 0.0f)   s = 0.3f;                              // 離れた瞬間: 飛び出し始める
        else                 s = std::max(0.0f, s - deltaSeconds);  // 飛び出して、元の高さへ戻る
    }
    m_springCooldown = std::max(0.0f, m_springCooldown - deltaSeconds);
}

// 自分がばね床に乗ったら跳ねる(地面に立っていて、吹っ飛んでいない・跳ねている途中でない時だけ)。
// pos=自分の足元。跳ねたら 0.8秒は跳ねない(着地した瞬間にすぐ跳ね直さないように)
void GameScene::TryMySpringLaunch(const Vector3& pos)
{
    const auto& springs = MapLayout::Springs();
    if (pos.y < 0.05f && !m_player->IsFlying() && !m_player->IsSpringJumping() && m_springCooldown <= 0.0f)
    {
        for (size_t i = 0; i < springs.size(); i++)
        {
            const Vector3 d(pos.x - springs[i].center.x, 0.0f, pos.z - springs[i].center.z);
            if (d.Length() > springs[i].radius) continue;
            m_player->SpringLaunch(BalanceConfig::springLaunchSpeed);
            m_springCooldown = 0.8f;
            m_springSquash[i] = 0.3f;  // (すぐ飛び上がるので、沈んだ所から飛び出す見た目を始める)
            SoundManager::Play(Se::Spring);
            PadRumble(0.3f, 0.6f, 0.1f);
            break;
        }
    }
}

// ばね床で跳ねて着地した: 着地した所で爆発して、周りの人を吹っ飛ばす(自分は巻き込まない)。他の人には爆発の見た目を知らせる
void GameScene::MySpringLandingBlast(const Vector3& pos)
{
    // 着地したか(ConsumeSpringLanding は true を1回だけ返し、読んだら消える)。
    // 読むと消えるので、ここで1回だけ読んで、その値で審判あり・なしを分ける(分かれ道ごとに読むと、2回目は必ず false になる)
    const bool landed = m_player->ConsumeSpringLanding();
    if (!landed)
    {
        return;
    }
    if (RefereeOn())
    {
        // 審判あり: 着地した所をサーバーへ知らせ、周りの吹っ飛ばしはサーバーが決める。自分の画面には見た目だけ出す
        AddBlastFx(pos, BalanceConfig::springBlastRadius, BlastKind::Spring);
        GameEventPacket ev{};
        ev.senderId = m_myPlayerId;
        ev.type = static_cast<int>(GameEventType::SpringLand);
        ev.targetId = -1;
        ev.originX = pos.x;
        ev.originY = pos.y;
        ev.originZ = pos.z;
        m_pendingEvents.push_back(ev);
        PadRumble(0.7f, 0.4f, 0.15f);
    }
    else
    {
        // 審判なし: 自分の画面で吹っ飛ばす人を決め、他の人には爆発の見た目だけ知らせる
        const int myTeam = static_cast<int>(m_player->GetTeam());
        Explode(pos, BalanceConfig::springBlastRadius, BalanceConfig::springBlastAdd, BalanceConfig::springBlastBase,
            m_myPlayerId, myTeam, true, BlastKind::Spring, false);
        GameEventPacket ev{};
        ev.senderId = m_myPlayerId;
        ev.type = static_cast<int>(GameEventType::BlastFx);
        ev.targetId = -1;
        ev.originX = pos.x;
        ev.originY = pos.y;
        ev.originZ = pos.z;
        ev.damage = BalanceConfig::springBlastRadius;
        ev.shotKind = static_cast<int>(BlastKind::Spring);
        m_pendingEvents.push_back(ev);
        PadRumble(0.7f, 0.4f, 0.15f);
    }
}

// 爆発の見た目を描く: 半透明の球がぽよんと広がって薄くなる。種類ごとに色を変える(曲射=ピンク、爆弾積み木=オレンジ、ばね床=水色)。
// 3Dを描く最後(弾の後)に呼ぶ。球は弾の共有メッシュ(半径 m_bulletRadius)を大きくして使う
void GameScene::DrawBlastFx()
{
    if (m_blastFx.empty() || !m_bulletRenderer) return;
    Renderer::SetDepthReadOnly();
    Renderer::SetBlendState(BS_ALPHABLEND);
    for (const auto& fx : m_blastFx)
    {
        const float t = std::clamp(fx.age / 0.4f, 0.0f, 1.0f);  // 0→1(0.4秒で消える)
        const float grow = 1.0f - (1.0f - t) * (1.0f - t);                       // 速く広がって、だんだんゆっくりに
        const float squash = 1.0f + 0.15f * std::sin(t * DirectX::XM_PI * 3.0f);  // ぽよんと揺れる
        const float r = fx.radius * (0.3f + 0.75f * grow);  // 見た目の半径: 爆発の半径の 0.3倍から 1.05倍へ広がる
        Color c = (fx.kind == 0) ? Color(1.0f, 0.62f, 0.9f, 1.0f) : (fx.kind == 1) ? Color(1.0f, 0.6f, 0.3f, 1.0f) : Color(0.55f, 0.9f, 1.0f, 1.0f);
        MATERIAL m{};
        m.Diffuse = Color(c.x, c.y, c.z, 0.55f * (1.0f - t));
        m.Ambient = m.Diffuse;
        m.Emission = Color(c.x * 0.7f, c.y * 0.7f, c.z * 0.7f, 1.0f);
        m.TextureEnable = FALSE;
        m_blastMaterial.SetMaterial(m);
        m_blastMaterial.SetGPU();
        SRT srt{};
        srt.pos = fx.pos;
        const float s = r / std::max(0.01f, m_bulletRadius);  // 弾の球を何倍にすれば半径 r になるか
        srt.scale = Vector3(s * squash, s * 0.75f / squash, s * squash);  // 縦は 0.75倍の平たい球にし、横に広がると縦が縮む
        Matrix4x4 world = srt.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        m_bulletRenderer->Draw();
    }
    Renderer::SetDepthEnable(true);
}

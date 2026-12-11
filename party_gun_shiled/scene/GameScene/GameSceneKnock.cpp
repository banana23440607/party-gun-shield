// GameSceneの部品: 吹っ飛ばし。自分の突進(狙いアシストと当たり)・吹っ飛ばしの合図を送る/受け取る・自分を吹っ飛ばす・
// 頭の上の「+8%」の文字・巻き込み・落とし穴と場外へ落ちる(落ち方の見た目も)・盾の陣営が拠点で立て直す、を受け持つ。
// ふっとび%は自分の画面だけが持つ。だれかを吹っ飛ばす時は合図を送り、受け取った本人が自分の%を増やして吹っ飛ぶ。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// 自分の突進を毎フレーム進める(自分のキャラを動かした直後に UpdateMyCharacter から呼ぶ)。
// 出した瞬間の手応え → 狙いアシスト → 当たったか、の順。部品はこの下に同じ順で並ぶ
void GameScene::UpdateMyTackle(float deltaSeconds)
{
    const bool tackling = m_player->IsTackling();
    if (tackling && !m_wasTackling)
    {
        m_tackleHitIds.clear();  // 突進を出した瞬間に、当てた相手の一覧を空にする
        PadRumble(0.3f, 0.5f, 0.12f);  // 踏み出した手応え
        SoundManager::Play(Se::TackleStart);
        TriggerOneShot(m_myPlayerId, 2);  // 体ごとぶつかるモーション
    }
    const bool tackleStarted = tackling && !m_wasTackling;  // このフレームで突進を出したか
    m_wasTackling = tackling;
    if (!tackling)
    {
        m_tackleTargetId = -1;
        return;
    }

    SteerTackleAssist(tackleStarted, deltaSeconds);  // 狙いアシスト: 前方の近い敵を選び、その敵へ向ける

    // サーバーが審判をしている試合中は、突進が当たったかはサーバーが決める(当たった合図が届いたら、ApplyKnockEvents で手応えを出して止まる)
    if (RefereeOn())
    {
        return;
    }
    CheckMyTackleHits();  // 当たった敵へ吹っ飛ばしの合図を送り、手応えを出して止まる
}

// 突進の狙いアシスト: 敵の方へ正確に向けて出すのは難しいので、
// 出した瞬間に前方の近い敵(左右45度・8m以内)を選び、その敵へ向けて出す。遠い敵には届くよう進む距離を伸ばし、途中も追いかける。
// tackleStarted=このフレームで突進を出したか。選んだ敵は m_tackleTargetId(いなければ -1)
void GameScene::SteerTackleAssist(bool tackleStarted, float deltaSeconds)
{
    const Vector3 myPos = m_player->getSRT().pos;
    const int myTeam = static_cast<int>(m_player->GetTeam());
    const auto& remotes = RemotePlayers();
    auto isTargetable = [&](const PlayerState& s)  // 狙える敵か(見えていて生きている、別の陣営の人)
        {
            return s.team != static_cast<int>(PlayerTeam::Neutral) && s.team != myTeam && s.isAlive && ShouldShowRemotePlayer(s);
        };
    if (tackleStarted)
    {
        constexpr float kAssistRange = 8.0f;      // 狙う敵までの距離の上限(m)
        constexpr float kAssistCos = 0.707f;      // 狙う敵の向きの範囲(cos45度)
        const Vector3 aimDir = m_player->GetTackleDirection();  // 出した瞬間の視点の向き
        float bestScore = FLT_MAX;
        m_tackleTargetId = -1;
        for (const auto& [id, s] : remotes)
        {
            if (!isTargetable(s)) continue;
            Vector3 to(s.posX - myPos.x, 0.0f, s.posZ - myPos.z);
            const float dist = to.Length();
            if (dist < 0.01f || dist > kAssistRange) continue;
            const float facing = aimDir.Dot(to / dist);
            if (facing < kAssistCos) continue;
            // 近くて、視点の真ん中に近い敵ほど選ばれやすくする(点数 = 距離 × (2 − 向きの cos)。小さいほど良い)
            const float score = dist * (2.0f - facing);
            if (score < bestScore) { bestScore = score; m_tackleTargetId = id; }
        }
    }
    // 選んだ敵へ向きを寄せる(出した瞬間はまっすぐその敵へ、途中は1秒あたり約230度まで。真横より後ろへ逃げられたら諦める)
    const auto target = remotes.find(m_tackleTargetId);
    if (m_tackleTargetId >= 0 && target != remotes.end() && isTargetable(target->second))
    {
        Vector3 to(target->second.posX - myPos.x, 0.0f, target->second.posZ - myPos.z);
        if (to.LengthSquared() > 0.0001f)
        {
            to.Normalize();
            Vector3 current = m_player->GetTackleDirection();
            const float cosAngle = std::clamp(current.Dot(to), -1.0f, 1.0f);
            if (tackleStarted)
            {
                m_player->SetTackleDirection(to);
                // 遠めの敵にも届くよう、進む距離を「体が触れる距離の少し先」まで伸ばす(最大7m。いつもは4m)
                const float dist = Vector3(target->second.posX - myPos.x, 0.0f, target->second.posZ - myPos.z).Length();
                const float contact = (std::max(SelfBounds().x, SelfBounds().z) + std::max(RemoteBounds(target->second).x, RemoteBounds(target->second).z)) * 0.5f;
                m_player->ExtendTackleDistance(dist - contact + 0.8f, 7.0f);
            }
            else if (cosAngle < 0.0f)
            {
                m_tackleTargetId = -1;  // 真横より後ろへ逃げられた: 追いかけるのをやめて、まっすぐ進む
            }
            else
            {
                const float angle = std::acos(cosAngle);
                const float maxStep = 4.0f * deltaSeconds;  // このフレームで曲がれる角度(ラジアン。1秒あたり約230度)
                const float t = (angle > 0.0001f) ? std::min(1.0f, maxStep / angle) : 1.0f;  // 敵の向きへ寄せる割合(届く角度なら一度に向く)
                m_player->SetTackleDirection(current + (to - current) * t);
            }
        }
    }
    else
    {
        m_tackleTargetId = -1;
    }
}

// 突進が当たったか(サーバーが審判をしていない時だけ、自分の画面で決める)。当たったら相手へ吹っ飛ばしの合図を送り、突進を止める。
// 届く距離・前にいるかの決め方は、審判の StepTackles とそろえてある(届く距離 = 自分の体の半径 + 相手の体の半径 + 0.5m、
// 突進の向きとの cos が 0.2 以上 = 左右約78度まで。体の半径はここではモデルの大きさ、審判は BalanceConfig の体の大きさで見る)
void GameScene::CheckMyTackleHits()
{
    const Vector3 dir = m_player->GetTackleDirection();
    const Vector3 myPos = m_player->getSRT().pos;
    const Vector3 myBounds = SelfBounds();
    const Vector3 myCenter = myPos + Vector3(0.0f, SelfGroundOffset() + myBounds.y * 0.5f, 0.0f);
    const float myRadius = std::max(myBounds.x, myBounds.z) * 0.5f;  // 自分の体の半径(横幅の半分)
    const int myTeam = static_cast<int>(m_player->GetTeam());

    for (const auto& [id, state] : RemotePlayers())
    {
        // 当てるのは、このフェーズで見えていて生きている敵だけ(同じ突進で同じ相手には1回だけ)
        if (state.team == static_cast<int>(PlayerTeam::Neutral) || state.team == myTeam || !state.isAlive) continue;
        if (!ShouldShowRemotePlayer(state)) continue;
        if (std::find(m_tackleHitIds.begin(), m_tackleHitIds.end(), id) != m_tackleHitIds.end()) continue;

        const Vector3 theirBounds = RemoteBounds(state);
        const Vector3 theirCenter(state.posX, state.posY + RemoteGroundOffset(state) + theirBounds.y * 0.5f, state.posZ);
        Vector3 to = theirCenter - myCenter;  // 自分から相手への水平の向き
        to.y = 0.0f;
        const float dist = to.Length();
        const float reach = myRadius + std::max(theirBounds.x, theirBounds.z) * 0.5f + 0.5f;  // 体と体が触れる距離に、少し余裕を足す
        if (dist > reach) continue;
        if (dist > 0.01f && dir.Dot(to / dist) < 0.2f) continue;  // 前にいる相手だけ(横・後ろをかすめた相手には当てない)

        // 当たった: 相手へ吹っ飛ばしの合図を送る(%を増やして吹っ飛ぶのは、受け取った相手が自分に反映する)
        const bool jumbo = HasMyItem(ItemKind::Jumbo);  // ジャンボの突進は、もっと強い
        QueueKnock(id, dir, jumbo ? BalanceConfig::jumboTackleAdd : BalanceConfig::tackleKnockAdd,
            jumbo ? BalanceConfig::jumboTackleBase : BalanceConfig::tackleKnockBase, KnockCause::Tackle);
        m_tackleHitIds.push_back(id);

        // 当てた側の手応え: 強い振動・画面の揺れ・ヒットマーカー・当たった所の火花。ぶつかった所で突進を止める
        PadRumble(0.9f, 0.7f, 0.22f);
        SoundManager::Play(Se::TackleHit);
        m_shakeTimer = m_shakeDuration;
        m_shakeAmplitudeDeg = 2.5f;
        ShowOutcomeBanner("スマッシュ!", 0.55f, 0.8f, 1.0f);
        SpawnParryBurst((myCenter + theirCenter) * 0.5f);
        m_player->EndTackle();
        printf("[Tackle] プレイヤー%d を突き飛ばした\n", id);
        break;
    }
}

// 落とし穴・場外へ落ちている人(自分と相手)を見つけて、倒れる向きと落ち始めた時刻を m_holeDives に覚える。
// 毎フレーム、アニメを進める前に update から呼ぶ(アニメの選び方と、ApplyHoleDive の体の傾きに使う)
void GameScene::UpdateHoleDives()
{
    const float now = static_cast<float>(ImGui::GetTime());  // 今の時刻(秒)
    // 1人分: 生きていなくて、足元が落とし穴の上か柵の外なら「落ちている」
    auto check = [&](int id, bool alive, const Vector3& foot, float rotY)
        {
            const bool falling = !alive && (MapLayout::IsOverHole(foot, 0.3f) || MapLayout::IsOutsideArena(foot, 0.0f));
            if (!falling)
            {
                m_holeDives.erase(id);  // 生きている(復活して戻ってきた)・落とし穴や場外の上ではない
                return;
            }
            if (m_holeDives.count(id)) return;  // 落ちている途中(向きは落ち始めで決めたまま。沈みながら流されても向きが変わらないように)

            // 倒れる向き: 落とし穴なら一番近い穴の真ん中の方、柵の外へ落ちた時は遊び場の真ん中から外の方。
            // その向きが短すぎる(穴の真ん中のすぐ上など)時は、今の体の正面
            Vector3 dir(0.0f, 0.0f, 0.0f);
            if (MapLayout::IsOutsideArena(foot, 0.0f))
            {
                dir = Vector3(foot.x, 0.0f, foot.z - (MapLayout::InteriorNorthZ() + MapLayout::InteriorSouthZ()) * 0.5f);  // 遊び場の真ん中から外へ
            }
            else
            {
                float best = 1e9f;
                for (const auto& h : MapLayout::Holes())
                {
                    const Vector3 d(h.center.x - foot.x, 0.0f, h.center.z - foot.z);
                    if (d.Length() < best) { best = d.Length(); dir = d; }
                }
            }
            if (dir.Length() < 0.3f)
            {
                dir = Vector3(-std::sin(rotY), 0.0f, -std::cos(rotY));  // 体の正面(rot.y=0で-Z)
            }
            dir.Normalize();
            m_holeDives[id] = HoleDive{ std::atan2(-dir.x, -dir.z), dir, now };  // 向き(rotY = atan2(-x, -z) で dir の方を向く)・倒れる向き・落ち始めた時刻
        };

    if (m_player->GetTeam() != PlayerTeam::Neutral)
    {
        check(m_myPlayerId, m_player->IsAlive(), m_player->getSRT().pos, m_player->getSRT().rot.y);
    }
    for (const auto& [id, state] : RemotePlayers())
    {
        check(id, state.isAlive, Vector3(state.posX, state.posY, state.posZ), state.rotY);
    }
}

// 落とし穴・場外へ落ちている人(playerId)の描画の行列 world を、落ちる姿(縮こまる → 伸びて倒れる向きへ傾く)に置き換える。
// 倒れる向きは UpdateHoleDives で決めた物(落とし穴なら穴の真ん中の方、場外なら外の方)。落ちていなければ何もしない。
// srt=その人の今の位置・大きさ。キャラと影を描く時(GameSceneDraw)に1人ずつ呼ぶ
void GameScene::ApplyHoleDive(int playerId, const SRT& srt, Matrix4x4& world) const
{
    const auto it = m_holeDives.find(playerId);
    if (it == m_holeDives.end()) return;
    const HoleDive& dive = it->second;
    const float t = static_cast<float>(ImGui::GetTime()) - dive.startTime;  // 落ち始めてからの秒

    // 落ち方(落とし穴のふちで小刻みに揺れたり、走るモーションのまま頭から倒れたりすると不自然に見えるので、
    // アニメの「落ちる前の一瞬」のように、次の順に動かす):
    //   1) 落とし穴の上(場外なら床の無い所)で止まっている間(0.5秒): まっすぐ立ったまま、縮こまる(落ちる前のため)。
    //      浮かせはしない(ばね床から落ちてきた時に、はねたように見えるため)
    //   2) 落ち始め: 縦にびよーんと伸びて、少しだけ倒れる向きへ傾きながら、すとんと落ちる(落ちる速さはPlayer側で重力のように速くなる)
    auto smooth = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); };  // 0〜1 を、始めと終わりがゆっくりな 0〜1 にする
    constexpr float kHang = 0.5f;  // 止まっている秒(Player::kFallHangTimeと同じ)
    float lift = 0.0f;     // 浮かせる高さ(m。今は浮かせないので 0 のまま)
    float stretchY = 1.0f; // 縦の伸び
    float angle = 0.0f;    // 倒れる向き(dive.dir)への傾き(ラジアン)
    if (t < kHang)
    {
        const float k = t / kHang;                        // 止まっている間の割合(0→1)
        stretchY = 1.0f - 0.12f * smooth((k - 0.6f) / 0.4f);  // 最後の方で、ぎゅっと縮こまる
    }
    else
    {
        const float k = smooth((t - kHang) / 0.15f);  // 落ち始めてからの割合(0.15秒で伸び切る)
        stretchY = 0.88f + (1.25f - 0.88f) * k;       // 縮こまった 0.88 倍から 1.25 倍へ伸びる
        angle = 0.3f * k;                             // 倒れる向きへ最大 0.3 ラジアン(約17度)傾く
    }
    const float stretchXZ = 1.0f / std::sqrt(stretchY);  // 伸びた分だけ細くする(体の大きさは変わらないように見せる)

    SRT faced = srt;
    faced.rot.y = dive.yaw;  // 倒れる向き(落とし穴の方・場外なら外の方)を向かせる
    world = faced.GetMatrix();
    // 足元を支点に、伸び縮み → 倒れる向きへ傾ける → 浮かせる(MotionWorldの傾きと同じ作り)
    Vector3 axis = Vector3(0.0f, 1.0f, 0.0f).Cross(dive.dir);  // 傾ける回転の軸(上の向きと倒れる向きの両方に直角)
    axis.Normalize();
    Matrix4x4 tilt = Matrix4x4::CreateFromAxisAngle(axis, angle);
    if (Vector3::TransformNormal(Vector3(0.0f, 1.0f, 0.0f), tilt).Dot(dive.dir) < 0.0f)  // 回した頭が倒れる向きと反対へ倒れたら、逆に回す
    {
        tilt = Matrix4x4::CreateFromAxisAngle(axis, -angle);
    }
    world = world * Matrix4x4::CreateTranslation(-srt.pos)
        * Matrix4x4::CreateScale(stretchXZ, stretchY, stretchXZ)
        * tilt
        * Matrix4x4::CreateTranslation(srt.pos + Vector3(0.0f, lift, 0.0f));
}

// 相手(targetId)へ吹っ飛ばしの合図を送る(審判なしの時、自分が当てた時に呼ぶ: 弾・突進・巻き込み・爆発・スター)。
// dir=吹っ飛ばす向き(水平だけを使う)、addPct=増やすふっとび%、baseDist=基本の距離(m)、cause=吹っ飛ばした原因。
// 当たったかは当てた側の画面で決め、%を増やして吹っ飛ぶのは受け取った本人が行う(KnockMe)。
// ダンベル・守る側の補正はここで掛けてから送る(審判の EmitKnock と同じ式)
void GameScene::QueueKnock(int targetId, const Vector3& dir, float addPct, float baseDist, KnockCause cause)
{
    if (HasMyItem(ItemKind::Dumbbell))
    {
        baseDist *= BalanceConfig::dumbbellKnockMul;  // ダンベル: 遠くへ吹っ飛ばす(%も 1.2 倍に増える)
        addPct *= 1.2f;
    }
    Vector3 d(dir.x, 0.0f, dir.z);
    if (d.LengthSquared() < 0.0001f) return;
    d.Normalize();
    // 守る側の補正(ガードの上からの押しには掛けない)。拠点の中の盾の陣営は踏ん張れ(押し出されにくい)、
    // 爆発の方を向いてガードしていれば弱められる(爆発は、押し出す向き d の反対から来る)
    if (cause != KnockCause::Guard)
    {
        const auto& remotesNow = RemotePlayers();
        const auto t = remotesNow.find(targetId);
        if (t != remotesNow.end())
        {
            const PlayerState& s = t->second;
            const float bx = s.posX - m_baseCenter.x, bz = s.posZ - m_baseCenter.z;  // 拠点の真ん中からの差
            if (s.team == static_cast<int>(PlayerTeam::Shield) && bx * bx + bz * bz <= m_baseRadius * m_baseRadius)
            {
                addPct *= BalanceConfig::defenderHoldAddScale;
                baseDist *= BalanceConfig::defenderHoldKnockScale;
            }
            const Vector3 forward(-std::sin(s.rotY), 0.0f, -std::cos(s.rotY));  // モデルの正面(-Z)
            if (cause == KnockCause::Blast && s.isGuarding && forward.Dot(-d) >= BalanceConfig::guardArcCosThreshold)
            {
                addPct *= BalanceConfig::blastGuardAddScale;
                baseDist *= BalanceConfig::blastGuardKnockScale;
            }
        }
    }
    GameEventPacket ev{};
    ev.senderId = m_myPlayerId;
    ev.type = static_cast<int>(GameEventType::Knock);
    ev.targetId = targetId;
    ev.damage = addPct;      // 増えるふっとび%
    ev.originX = baseDist;   // 基本の距離(ふっとび%が0の時に吹っ飛ぶ距離、m)
    ev.dirX = d.x;
    ev.dirZ = d.z;
    ev.shotKind = static_cast<int>(cause);  // 吹っ飛ばした原因(KnockCause)
    m_pendingEvents.push_back(ev);
    if (Tracing()) NetTrace::Decision(m_myPlayerId, ev.type, m_myPlayerId, targetId, ev.shotKind);  // 計測: 自分の画面で当たりを決めた

    // 合図は自分には戻らないので、当てた側の画面の「+8%」はここで出す
    const auto& remotes = RemotePlayers();
    const auto target = remotes.find(targetId);
    if (target != remotes.end())
    {
        const PlayerState& s = target->second;
        ShowKnockPopup(Vector3(s.posX, s.posY + RemoteGroundOffset(s) + RemoteBounds(s).y, s.posZ), addPct, cause);
    }
}

// 自分を吹っ飛ばす。ふっとび%は自分の画面だけが持っているので、%が増えるのはここだけ。
// dir=吹っ飛ぶ向き、addPct=増やす%、baseDist=基本の距離(m)、byId=手柄の人(いなければ -1)、cause=原因。
// 吹っ飛ばしの合図が自分宛てに届いた時(ApplyKnockEvents)と、自分の画面で決めた爆発(GameSceneProps.cpp)、
// 練習ダミーの弾・審判なしで跳ね返ってきた自分の弾が当たった時(BulletHitsSelf。ガードした時の少しの押されも)から呼ぶ
void GameScene::KnockMe(const Vector3& dir, float addPct, float baseDist, int byId, KnockCause cause)
{
    if (!m_player->IsAlive()) return;
    if (HasMyItem(ItemKind::Star)) return;  // スター: 吹っ飛ばない
    if (HasMyItem(ItemKind::Jumbo)) baseDist *= BalanceConfig::jumboKnockTaken;  // ジャンボ: 重くて吹っ飛びにくい
    const bool wasFlying = m_player->IsFlying();
    // ガードの上から押された時は、%に関係なく少しだけ押される(%が多い時にガードしても吹っ飛ばされて、守りが解けてしまわないように)
    const float dist = m_player->ApplyKnock(dir, addPct, baseDist, byId, static_cast<int>(cause), cause != KnockCause::Guard);  // 実際に吹っ飛ぶ距離(m)
    if (dist <= 0.0f) return;

    const Vector3 head = m_player->getSRT().pos + Vector3(0.0f, SelfGroundOffset() + SelfBounds().y, 0.0f);
    ShowKnockPopup(head, addPct, cause);
    if (cause == KnockCause::Guard)
    {
        return;  // ガードの上から押されただけ(音と演出は、ブロックの方で出している)
    }

    // 手応え: 強く飛ぶほど大きく揺らし、震わせる
    const float strength = std::clamp(dist / 8.0f, 0.2f, 1.0f);  // 強さ 0.2〜1(8m 以上飛ぶ時に一番強い)
    PadRumble(0.5f + 0.5f * strength, 0.4f, 0.12f + 0.2f * strength);
    m_shakeTimer = m_shakeDuration;
    m_shakeAmplitudeDeg = 1.5f + 3.5f * strength;
    SoundManager::Play(cause == KnockCause::Tackle ? Se::TackleHit : Se::Hurt);
    TriggerOneShot(m_myPlayerId, 1);  // 被弾のモーションを一瞬流す
    if (!wasFlying && m_player->IsFlying() && dist > 6.0f)  // 吹っ飛んでいない時に、6m より遠くへ飛ばされた時だけ大きな文字を出す
    {
        ShowOutcomeBanner("ぶっ飛んだ!", 1.0f, 0.45f, 0.3f);
    }
    printf("[Knock] +%.0f%%(%d)で%.1fm吹っ飛ぶ。今%.0f%%\n", addPct, static_cast<int>(cause), dist, m_player->GetKnockPct());
}

// 届いた吹っ飛ばしの合図(Knock)を反映する。毎フレーム、届いた合図を反映する所(ApplyReceivedEvents)から呼ぶ。
// 自分宛てなら自分を吹っ飛ばす(KnockMe)。他の人宛てなら、その人の場所に文字と音を出す
// (審判ありで自分が当てた分なら、当てた手応えもここで出す)
void GameScene::ApplyKnockEvents()
{
    const auto& remotePlayers = RemotePlayers();  // 他の人どうしの吹っ飛ばしの演出を、当たった人の場所に出すのに使う
    for (const auto& ev : m_network.GetAndClearKnockEvents())
    {
        if (Tracing()) NetTrace::Decision(m_myPlayerId, ev.type, ev.senderId, ev.targetId, ev.shotKind);  // 計測: 決まった吹っ飛ばしが届いた
        const KnockCause cause = static_cast<KnockCause>(std::clamp(ev.shotKind, 0, static_cast<int>(KnockCause::Blast)));  // 原因(知らない番号は範囲に収める)
        if (ev.targetId != m_myPlayerId)
        {
            // 他の人どうしの吹っ飛ばしは、その人の画面で処理される。ここでは文字と音だけ、当たった人の場所に出す
            const auto target = remotePlayers.find(ev.targetId);
            // 審判ありなら、自分が当てた分もサーバーから届くので、ここで文字を出す(審判なしなら、当てた時にQueueKnockで出している)
            if ((ev.senderId != m_myPlayerId || RefereeOn()) && target != remotePlayers.end() && ShouldShowRemotePlayer(target->second))
            {
                const PlayerState& s = target->second;
                const Vector3 at(s.posX, s.posY + RemoteGroundOffset(s) + RemoteBounds(s).y, s.posZ);
                ShowKnockPopup(at, ev.damage, cause);
                if (cause == KnockCause::Tackle) SoundManager::PlayAt(Se::TackleHit, at, 0.8f);
                if (cause != KnockCause::Guard) TriggerOneShot(ev.targetId, 1);

                // 自分の攻撃が当たったとサーバーが決めた: 当てた手応えを出す(審判なしなら、当てた瞬間に自分の画面で出している)
                if (ev.senderId == m_myPlayerId && RefereeOn())
                {
                    if (cause == KnockCause::Tackle)
                    {
                        PadRumble(0.9f, 0.7f, 0.22f);
                        m_shakeTimer = m_shakeDuration;
                        m_shakeAmplitudeDeg = 2.5f;
                        ShowOutcomeBanner("スマッシュ!", 0.55f, 0.8f, 1.0f);
                        SpawnParryBurst(at);
                        m_player->EndTackle();  // ぶつかった所で突進を止める
                    }
                    else if (cause == KnockCause::Shot || cause == KnockCause::Charged || cause == KnockCause::Counter)
                    {
                        OnMyBulletResult("Hit");
                    }
                }
            }
            continue;
        }
        // 自分宛て: damage=増える%、originX=基本の距離(m)、senderId=手柄の人
        KnockMe(Vector3(ev.dirX, 0.0f, ev.dirZ), ev.damage, ev.originX, ev.senderId, cause);
        if (cause == KnockCause::Tackle) ShowOutcomeBanner("スマッシュされた!", 1.0f, 0.4f, 0.3f);
        else if (cause != KnockCause::Guard && cause != KnockCause::Bowling) ShowOutcomeBanner("ヒット!", 1.0f, 0.3f, 0.3f);
    }
}

// 吹っ飛ばされた人の頭の上(pos)に出す文字を m_knockPopups に足す。描くのは DrawKnockOverlay。
// %が増えた時は「+8%」、何で飛んだかが面白い時(巻き込み・突進・パリィ返し・爆発)は大きな掛け声を足す
void GameScene::ShowKnockPopup(const Vector3& pos, float addPct, KnockCause cause)
{
    KnockPopup p{};
    p.pos = pos + Vector3(0.0f, 0.4f, 0.0f);
    p.age = 0.0f;
    p.scale = 1.0f;
    if (addPct > 0.0f)
    {
        char buf[16];
        snprintf(buf, sizeof(buf), "+%.0f%%", addPct);
        p.text = buf;
        p.color = IM_COL32(255, 236, 120, 255);
        p.scale = 0.9f + std::min(addPct, 30.0f) / 30.0f * 0.5f;  // 大きく増えたほど大きな文字(0.9倍〜、30%以上で 1.4倍)
        m_knockPopups.push_back(p);
    }
    const char* shout = nullptr;  // 掛け声(無ければ出さない)
    ImU32 shoutColor = IM_COL32(255, 255, 255, 255);
    switch (cause)
    {
    case KnockCause::Bowling: shout = "ストライク!"; shoutColor = IM_COL32(120, 230, 255, 255); break;
    case KnockCause::Tackle:  shout = "ドーン!";     shoutColor = IM_COL32(150, 205, 255, 255); break;
    case KnockCause::Counter: shout = "おかえし!";   shoutColor = IM_COL32(255, 215, 90, 255); break;
    case KnockCause::Blast:   shout = "ドカーン!";   shoutColor = IM_COL32(255, 150, 90, 255); break;
    default: break;
    }
    if (shout != nullptr)
    {
        KnockPopup s = p;
        s.pos = p.pos + Vector3(0.0f, 0.6f, 0.0f);
        s.text = shout;
        s.color = shoutColor;
        s.scale = 1.25f;
        m_knockPopups.push_back(s);
    }
    if (m_knockPopups.size() > 40)
    {
        m_knockPopups.erase(m_knockPopups.begin(), m_knockPopups.begin() + (m_knockPopups.size() - 40));  // 出しすぎないよう、古いものから捨てる
    }
}

// 吹っ飛びの文字(ShowKnockPopup で足した物)を、出した場所から少し浮き上がらせながら描く(最初にぽんと大きくなり、最後に薄くなって消える)。
// 毎フレーム、名前の札を描く所(GameSceneNameTags)から、一番手前の描き先 dl へ描く。古くなった文字もここで消す
void GameScene::DrawKnockOverlay(ImDrawList* dl)
{
    constexpr float kLife = 0.9f;  // 文字1つを出しておく時間(秒)
    const float dt = ImGui::GetIO().DeltaTime;
    for (auto& p : m_knockPopups) p.age += dt;
    m_knockPopups.erase(std::remove_if(m_knockPopups.begin(), m_knockPopups.end(),
        [](const KnockPopup& p) { return p.age >= kLife; }), m_knockPopups.end());
    if (m_knockPopups.empty()) return;

    const Matrix4x4 viewProj = m_camera.GetViewMatrix() * m_camera.GetProjMatrix();
    const float W = ImGui::GetIO().DisplaySize.x;
    const float H = ImGui::GetIO().DisplaySize.y;
    ImFont* font = ImGui::GetFont();
    for (const auto& p : m_knockPopups)
    {
        const float t = p.age / kLife;  // 0→1
        const Vector3 at = p.pos + Vector3(0.0f, 0.9f * t, 0.0f);  // 少しずつ浮き上がる
        const Vector4 clip = Vector4::Transform(Vector4(at.x, at.y, at.z, 1.0f), viewProj);  // 画面へ写す(w はカメラからの奥行き)
        if (clip.w <= 0.05f) continue;  // カメラの後ろ
        const float sx = (clip.x / clip.w * 0.5f + 0.5f) * W;  // 画面のピクセル位置
        const float sy = (0.5f - clip.y / clip.w * 0.5f) * H;
        const float pop = (t < 0.15f) ? (0.6f + 0.6f * t / 0.15f) : (1.2f - 0.2f * std::min(1.0f, (t - 0.15f) / 0.2f));  // ぽんと大きくなって落ち着く
        const float distMul = std::clamp(14.0f / std::max(4.0f, clip.w), 0.6f, 1.3f);  // 遠いほど小さく
        const float fs = ImGui::GetFontSize() * 1.6f * p.scale * pop * distMul;
        const int alpha = static_cast<int>(255.0f * std::clamp((1.0f - t) / 0.35f, 0.0f, 1.0f));  // 最後の35%で薄くなる
        const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, p.text.c_str());
        const ImVec2 pos(sx - ts.x * 0.5f, sy - ts.y * 0.5f);
        // ステッカー風の文字(白とぶどう色の二重の縁取り。ポップなUIにそろえる)
        PopUI::StickerText(dl, DebugUI::GetDisplayFont(), fs, pos, p.color | IM_COL32_A_MASK, p.text.c_str(), alpha / 255.0f);
    }
}

// 自分のキャラについて、巻き込み・落とし穴への吸い込み・落とし穴と場外へ落ちる、を調べる。
// 毎フレーム、届いた合図を反映した後に update から呼ぶ(試合・練習の間だけ。落ちている間と観戦の人は調べない)
void GameScene::UpdateKnockWorld(float deltaSeconds)
{
    // 巻き込みの待ち時間(同じ相手を続けて巻き込まないための残り秒)を減らし、0 になった相手を消す
    for (auto it = m_bowlingCooldown.begin(); it != m_bowlingCooldown.end(); )
    {
        it->second -= deltaSeconds;
        it = (it->second <= 0.0f) ? m_bowlingCooldown.erase(it) : std::next(it);
    }
    if (!m_player->IsAlive() || m_player->GetTeam() == PlayerTeam::Neutral) return;
    if (m_phase != GamePhase::Match && m_phase != GamePhase::Practice) return;

    // 巻き込み: 自分が bowlingSpeed(m/秒)より速く吹っ飛んでいる時に人へぶつかったら、その人も巻き込んで吹っ飛ばす。
    // 敵なら%も増やす。味方は押すだけ(%は増えない)。ぶつかった自分は勢いが落ちる。
    // 強さは審判の StepBowling と同じ式(share = 速さ / 14m/秒 を 0.3〜1 に収め、増える% = 4 + 8×share、基本の距離 = 1.2 + 3.2×share m)。
    // 審判と違う所: 合図は QueueKnock で送るので手柄(送り主)は自分になり、ダンベル・守る側の補正も掛かる
    // (審判は「自分を吹っ飛ばした人」の手柄にし、補正は掛けない)。待ち時間 0.6秒も、審判は巻き込んだ人ごと、ここは相手ごとに数える
    const Vector3 flyVel = m_player->GetFlyVelocity();
    const float speed = Vector3(flyVel.x, 0.0f, flyVel.z).Length();  // 吹っ飛んでいる水平の速さ(m/秒)
    if (speed > BalanceConfig::bowlingSpeed && !RefereeOn())  // 審判ありなら巻き込みもサーバーが決める
    {
        const Vector3 myPos = m_player->getSRT().pos;
        const float myRadius = std::max(SelfBounds().x, SelfBounds().z) * 0.5f;
        const int myTeam = static_cast<int>(m_player->GetTeam());
        for (const auto& [id, s] : RemotePlayers())
        {
            if (s.team == static_cast<int>(PlayerTeam::Neutral) || !s.isAlive || !ShouldShowRemotePlayer(s)) continue;
            if (m_bowlingCooldown.count(id) != 0) continue;
            Vector3 to(s.posX - myPos.x, 0.0f, s.posZ - myPos.z);
            const float reach = myRadius + std::max(RemoteBounds(s).x, RemoteBounds(s).z) * 0.5f + 0.3f;  // 体と体が触れる距離 + 0.3m
            if (to.Length() > reach) continue;
            if (std::abs(s.posY - myPos.y) > 1.5f) continue;  // 高さが離れている(上を飛び越えた)
            const bool enemy = (s.team != myTeam);
            const float share = std::clamp(speed / 14.0f, 0.3f, 1.0f);  // 速くぶつかるほど強く巻き込む
            Vector3 dir = flyVel;
            dir.y = 0.0f;
            dir.Normalize();
            if (to.LengthSquared() > 0.0001f)
            {
                to.Normalize();
                dir = dir * 0.6f + to * 0.4f;  // 進む向きと、ぶつかった向きの間へはじく
            }
            QueueKnock(id, dir, enemy ? (4.0f + 8.0f * share) : 0.0f, 1.2f + 3.2f * share, KnockCause::Bowling);
            m_bowlingCooldown[id] = 0.6f;  // この相手は 0.6秒あけてから(触れている間、毎フレーム巻き込まないように)
            m_player->ScaleFlyVelocity(0.55f);  // 自分はぶつかった分だけ勢いが落ちる(速さが 0.55倍)
            SoundManager::PlayAt(Se::TackleHit, Vector3(s.posX, s.posY + 1.0f, s.posZ), 0.9f);
            SpawnParryBurst(Vector3((s.posX + myPos.x) * 0.5f, myPos.y + 1.0f, (s.posZ + myPos.z) * 0.5f));
            break;
        }
    }

    // 落とし穴の吸い込み: 吹っ飛んで低く(足元が 0.8m より下)滑っている時に穴のそばを通ると、穴の方へ少し引き寄せられる(落ちる場面を増やすため)
    const Vector3 pos = m_player->getSRT().pos;
    const bool flying = m_player->IsFlying();
    if (flying && pos.y < 0.8f)
    {
        for (const auto& hole : MapLayout::Holes())
        {
            Vector3 to(hole.center.x - pos.x, 0.0f, hole.center.z - pos.z);
            const float d = to.Length();
            const float reach = hole.radius + 1.5f;  // 落とし穴のふちから1.5m以内
            if (d < 0.01f || d > reach) continue;
            m_player->AddFlyVelocity(to / d * (30.0f * (1.0f - d / reach) * deltaSeconds));  // 落とし穴の真ん中への向きに、近いほど強く速さを足す(真ん中で1秒あたり30m/秒、届く範囲のふちで0)
        }
    }

    // 落とし穴・場外: 足元が穴の上か、外周の柵より外(床の無い所)に来たら落ちる。
    // 足元の高さが 0.25m(吹っ飛んでいる時は 0.6m)より低い時だけ(穴の上を高く飛び越えている時は落ちない)。
    // 最後に%を増やした人が knockCreditTime 秒以内にいれば、その人の撃破(手柄)にする
    if (pos.y < (flying ? 0.6f : 0.25f) && (MapLayout::IsOverHole(pos, 0.3f) || MapLayout::IsOutsideArena(pos, 0.0f)))
    {
        const int by = m_player->GetLastKnockBy();  // 最後に%を増やした人(いなければ -1)
        const bool credited = (by >= 0) && (m_player->GetSinceLastKnock() <= BalanceConfig::knockCreditTime);
        const bool counter = (m_player->GetLastKnockCause() == static_cast<int>(KnockCause::Counter));  // パリィ返しで落とされたか(撃破の種類を分ける)
        // 落ちた先の落とし穴の真ん中(柵の外へ落ちた時は無し)。落ちながら真ん中へ寄せて、くぼみの中を落ちていくように見せる
        const MapLayout::Hole* fellHole = nullptr;
        for (const auto& h : MapLayout::Holes())
        {
            if (!fellHole || (h.center - pos).LengthSquared() < (fellHole->center - pos).LengthSquared()) fellHole = &h;
        }
        const bool inHole = MapLayout::IsOverHole(pos, 0.3f) && fellHole != nullptr;
        m_player->FallIntoHole(inHole ? &fellHole->center : nullptr);
        m_selfRingOut = true;  // 復活する時は自分の陣営のスポーン地点から(UpdateArrivals)
        ClearMyItems();        // 落ちたらアイテムも無くなる
        PadRumble(1.0f, 0.8f, 0.4f);
        SoundManager::Play(Se::Down);
        ShowOutcomeBanner("落ちた!", 1.0f, 0.4f, 0.6f);
        m_outcomeBannerTimer = std::max(m_outcomeBannerTimer, BalanceConfig::ringOutRespawnDelay);  // 復活するまで出しておく(下に復活までの数字を並べるため)
        for (int i = 0; i < 3; i++) SpawnParryBurst(pos + Vector3(0.0f, 0.3f + 0.4f * i, 0.0f));
        if (credited)
        {
            ReportMyLoss(counter ? GameEventType::CounterKill : GameEventType::Kill, by);  // 落とした人の手柄として全員へ知らせる
        }
        printf("[Knock] 落とし穴に落ちた(手柄: %d)\n", credited ? by : -1);
    }
}

// 拠点で立て直す: 盾の陣営は、拠点の中で defenderRecoverDelay 秒以上%を増やされずにいると、
// ふっとび%が1秒に defenderRecoverRate ずつ下がる(試合中だけ。毎フレーム update から呼ぶ)。
// %は自分の画面が持っているので、自分のキャラだけを見る(他の人の%は状態で届く)
void GameScene::UpdateDefenderRecover(float deltaSeconds)
{
    if (m_matchStarted && !m_matchOver && m_player && m_player->IsAlive() && m_player->GetTeam() == PlayerTeam::Shield
        && m_player->GetSinceLastKnock() >= BalanceConfig::defenderRecoverDelay)
    {
        const Vector3 p = m_player->getSRT().pos;
        const float bx = p.x - m_baseCenter.x, bz = p.z - m_baseCenter.z;  // 拠点の真ん中からの差
        if (bx * bx + bz * bz <= m_baseRadius * m_baseRadius)
        {
            m_player->ReduceKnockPct(BalanceConfig::defenderRecoverRate * deltaSeconds);
        }
    }
}

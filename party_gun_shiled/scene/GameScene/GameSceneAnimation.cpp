// GameSceneの部品: キャラのアニメーション。位置の動きから求める「動きの様子」(速さ・傾き・伸び縮み)と、
// 1人ずつのクリップ(待機・歩き・走り・撃破など)の選び方・切り替えの混ぜ方・持ち物を持つ腕の固定・手の位置の読み出しを受け持つ。
// 同じモデルの人どうしは1つのメッシュ(CAnimationMeshBlender)を共有し、再生位置は1人ずつのアニメーター(PlayerAnimSlot)が持つ。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../system/Animation/AnimClipFinder.h"     // モデルごとに名前の違うクリップを探す
#include <assimp/anim.h>                               // クリップの中身(aiAnimation の名前・長さ)
#include "../../system/GameSystems/meshmanager.h"      // 読み込んだメッシュとシェーダーの置き場(MeshManager / ShaderManager)
#include "../../system/GameSystems/HeldItemView.h"     // 手に持たせる銃と盾

using namespace GameSceneHelpers;

namespace
{
    // このフレームにクリップを進める tick(クリップの時間の単位)の数。人のアニメと練習ダミーで使う。
    // deltaSeconds=経過秒、rate は再生の速さの倍率(移動の速さに合わせて、足が滑って見えないようにする)
    float AnimAdvance(const aiAnimation* anim, float deltaSeconds, float rate)
    {
        if (!anim) return 0.0f;
        float ticksPerSecond = static_cast<float>(anim->mTicksPerSecond);
        if (ticksPerSecond <= 0.0f) ticksPerSecond = 60.0f;  // データに1秒あたりの tick 数が無いクリップは、60として扱う
        return deltaSeconds * ticksPerSecond * rate;  // 秒を tick に直す
    }

    // value を target へ step だけ近づける(行き過ぎない)。腕の固定・盾の構えを少しずつ動かすのに使う
    float StepToward(float value, float target, float step)
    {
        return (value < target) ? std::min(target, value + step) : std::max(target, value - step);
    }
}

// 被弾(kind=1)・突進(kind=2)の瞬間のモーションを、少しの間だけ流す(被弾0.35秒・突進0.45秒)。
// 吹っ飛ばされた時・弾が当たった時・突進を始めた時に呼ぶ。撃破されている間は撃破のモーションが優先される
void GameScene::TriggerOneShot(int playerId, int kind)
{
    PlayerAnimSlot& slot = m_playerAnimators[playerId];
    slot.oneShotKind = kind;
    slot.oneShotTimer = (kind == 2) ? 0.45f : 0.35f;
}

// 1人分の「動きの様子」(速さ・加速度・動いているか・ダッシュ中か・伸び縮み・傾き)を、今の位置から更新する。
// 毎フレーム、アニメを選ぶ前に UpdateAnimations から呼ぶ。pos=足元の位置(m)、
// dashHint: 1=ダッシュ中, 0=していない, -1=分からない(速さで見分ける)、deltaSeconds=倍速・ヒットストップを掛けた後の秒
void GameScene::UpdateMotion(int playerId, const Vector3& pos, int dashHint, float deltaSeconds)
{
    MotionState& m = m_motion[playerId];
    if (deltaSeconds <= 0.0f)
    {
        return;  // ヒットストップ中は、傾きも伸び縮みも止める
    }
    const Vector3 flatPos(pos.x, 0.0f, pos.z);  // 傾きは水平の動きだけで決める
    if (!m.hasPrev || (flatPos - m.prevPos).Length() > 3.0f)
    {
        // 最初のフレームと、1フレームで3mより大きく動いた時(復活・試合開始などの瞬間移動)は数え直す(大きな速さが出て、急に傾かないように)
        m = MotionState{};
        m.prevPos = flatPos;
        m.hasPrev = true;
        return;
    }

    // 速さ: このフレームに動いた量から求め、なめらかにする(相手の位置は補間で少しガタつくため)。
    // 1 - exp(-dt/τ) を掛けて近づけると、フレームの長さによらず、およそ τ 秒(0.06秒)で追いつく
    const Vector3 rawVelocity = (flatPos - m.prevPos) / deltaSeconds;
    m.prevPos = flatPos;
    m.velocity += (rawVelocity - m.velocity) * (1.0f - std::exp(-deltaSeconds / 0.06f));
    // 加速度: 速さの変わり方。動き出しは前、止まる時は後ろ、曲がる時は内側を向く(同じ形で、τ=0.08秒でなめらかにする)
    const Vector3 rawAccel = (m.velocity - m.prevVelocity) / deltaSeconds;
    m.prevVelocity = m.velocity;
    m.accel += (rawAccel - m.accel) * (1.0f - std::exp(-deltaSeconds / 0.08f));

    // 動いているか・ダッシュしているか。境目で行ったり来たりしないよう、始める速さと止める速さに差をつける
    // (動く: 0.6m/秒を超えたら始め、0.35m/秒を下回ったら止める)
    const float speed = m.velocity.Length();
    const float walkSpeed = std::max(0.5f, BalanceConfig::moveSpeed);  // 普通に歩く速さ(m/秒)
    const bool wasMoving = m.moving;
    const bool wasDashing = m.dashing;
    if (!m.moving && speed > 0.6f) m.moving = true;
    else if (m.moving && speed < 0.35f) m.moving = false;
    if (dashHint >= 0)
    {
        m.dashing = (dashHint == 1) && m.moving;  // 自分(と突進中の相手)は、本当にダッシュしているかが分かる
    }
    else
    {
        // 相手のダッシュは送られてこないので、歩きより明らかに速いかで見分ける(歩きの1.35倍を超えたら始め、1.15倍を下回ったら止める)
        if (!m.dashing && speed > walkSpeed * 1.35f) m.dashing = true;
        else if (m.dashing && speed < walkSpeed * 1.15f) m.dashing = false;
    }

    // 伸び縮み(トゥーンらしい「ぷにっ」とした動き): 動き出しは縦に伸び、止まると縦に縮み、ダッシュの出だしは大きく伸びる。
    // 切り替わった瞬間に、伸び縮みの速さ(squashVel)へ勢いを足す。ばねで戻すので、少し行き過ぎてから元に戻る
    if (m.moving && !wasMoving) m.squashVel += 1.4f;
    if (!m.moving && wasMoving) m.squashVel -= 1.6f;
    if (m.dashing && !wasDashing)
    {
        m.squashVel += 1.8f;
        // ダッシュの出だしに、足元から土煙をぱっと出して勢いを見せる(突進の土煙と同じもの)
        Vector3 dir = m.velocity;
        dir.Normalize();
        for (int i = 0; i < 3; i++) SpawnTackleDust(pos, dir);
    }
    // ばね: 0へ戻す力(強さ260)と、揺れを止める力(16)。伸び縮みは ±16% まで
    m.squashVel += (-260.0f * m.squash - 16.0f * m.squashVel) * deltaSeconds;
    m.squash = std::clamp(m.squash + m.squashVel * deltaSeconds, -0.16f, 0.16f);

    // 体の傾き: 進む向きへ傾け(歩きで約6度、ダッシュで約10度)、加速度の向きにも少し傾ける(動き出しは前のめり・止まる時は後ろ・曲がる時は内側)。
    // こちらもばねで追いかけて、少し行き過ぎてから落ち着く柔らかい揺れにする。
    // target は「傾ける向き × 角度(ラジアン)」の水平ベクトル。歩きの速さで 0.10 ラジアン(約6度)
    Vector3 target = m.velocity / walkSpeed * 0.10f + m.accel * 0.003f;
    const float targetAngle = target.Length();
    if (targetAngle > 0.3f) target *= 0.3f / targetAngle;  // 傾きすぎない(最大0.3ラジアン=約17度)
    m.leanVel += ((target - m.lean) * 90.0f - m.leanVel * 12.0f) * deltaSeconds;  // ばね: 引き戻す強さ90、揺れを止める力12
    m.lean += m.leanVel * deltaSeconds;
}

// 描く時のワールド行列を作る: srt(位置・向き・大きさ)の行列に、UpdateMotion で求めた伸び縮みと傾き、盾の構えを足す。
// 自分と相手のキャラを描く時(GameSceneDraw)に毎フレーム呼ぶ。動きの様子がまだ無い人は srt の行列のまま
Matrix4x4 GameScene::MotionWorld(int playerId, const SRT& srt) const
{
    Matrix4x4 world = srt.GetMatrix();
    const auto it = m_motion.find(playerId);
    if (it == m_motion.end())
    {
        return world;
    }
    const MotionState& m = it->second;

    // 盾を構えている時の踏ん張る構え(ガードしている感じを出す): 少し縮こまって、体の正面へ少し前のめりになる。
    // 見た目だけで、動く速さは変えない
    float guardK = 0.0f;  // 構えている割合(0〜1)
    {
        const auto slot = m_playerAnimators.find(playerId);
        if (slot != m_playerAnimators.end())
        {
            const float g = slot->second.guardBlend;
            guardK = g * g * (3.0f - 2.0f * g);  // smoothstep(始めと終わりをゆっくりにする)
        }
    }
    const float squash = m.squash - 0.06f * guardK;  // 縦の伸び縮み(構えると縮む)

    // 伸び縮み: 足元(モデルの原点)を中心に、縦に伸ばした分だけ横を細くする(体の量が変わって見えないように)
    if (std::fabs(squash) > 0.0005f)
    {
        world = Matrix4x4::CreateScale(1.0f - squash * 0.5f, 1.0f + squash, 1.0f - squash * 0.5f) * world;
    }

    // 傾き: 足元を支点に、傾ける向きへ倒す。軸は「真上 × 傾ける向き」。
    // 回す向き(右回り・左回り)は、回した後の真上が傾ける向きへ倒れる方を選ぶ。
    // 足元を原点へ動かす → 回す → 元の位置へ戻す、の順に掛けて、足元を動かさずに倒す
    const Vector3 bodyForward(-std::sin(srt.rot.y), 0.0f, -std::cos(srt.rot.y));  // 体の正面(-Z)
    const Vector3 lean = m.lean + bodyForward * (0.1f * guardK);                     // 構えると正面へ0.1ラジアン(約6度)
    const float angle = lean.Length();
    if (angle > 0.0005f)
    {
        const Vector3 dir = lean / angle;
        Vector3 axis = Vector3(0.0f, 1.0f, 0.0f).Cross(dir);
        axis.Normalize();
        Matrix4x4 tilt = Matrix4x4::CreateFromAxisAngle(axis, angle);
        if (Vector3::TransformNormal(Vector3(0.0f, 1.0f, 0.0f), tilt).Dot(dir) < 0.0f)
        {
            tilt = Matrix4x4::CreateFromAxisAngle(axis, -angle);
        }
        world = world * Matrix4x4::CreateTranslation(-srt.pos) * tilt * Matrix4x4::CreateTranslation(srt.pos);
    }
    return world;
}

// 自分と相手全員のアニメーションを進める(動きの様子 → 1人ずつクリップを選んで進める → 練習ダミー)。
// 毎フレーム update から呼ぶ。animDeltaSecondsは倍速・ヒットストップをかけた後の秒
void GameScene::UpdateAnimations(float animDeltaSeconds)
{
    // 動きの様子(速さ・傾き・伸び縮み)を、自分と見えている相手の分だけ進める(アニメの選び方にも使うので先に)。
    // 自分はダッシュ中かが分かる。相手は突進中だけ分かり、それ以外は速さで見分ける
    UpdateMotion(m_myPlayerId, m_player->getSRT().pos, (m_player->IsDashing() || m_player->IsTackling()) ? 1 : 0, animDeltaSeconds);
    for (const auto& [id, state] : RemotePlayers())
    {
        // 観戦の人は飛ばす。この画面に出ている人と、ロビーのステージに並ぶ人(位置はステージの立ち位置)だけ進める
        if (state.team == static_cast<int>(PlayerTeam::Neutral) || (!ShouldShowRemotePlayer(state) && !ShowInLobby(state))) continue;
        UpdateMotion(id, ShowInLobby(state) ? LobbySlotOf(id) : Vector3(state.posX, state.posY, state.posZ), (state.weaponFlags & WeaponFlag::Tackling) ? 1 : -1, animDeltaSeconds);
    }

    DriveOneAnimation(m_myPlayerId, GameSession::GetModelId(), m_player->IsAlive(), true, m_player->IsHoldingShield() ? 1 : 0, m_player->IsFlying(), m_player->IsGuarding(), animDeltaSeconds);

    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral))
        {
            continue;  // 観戦の人はキャラを描かないので対象外
        }
        if (!ShouldShowRemotePlayer(state) && !ShowInLobby(state))  // ロビーのステージに並ぶ人はアニメを回す
        {
            continue;  // この画面に出ない相手(自分と違う場面にいる人。例: 自分が試合中に練習している人)はアニメも回さない
        }
        // 相手が選んだモデルIDを使う。空(モデルIDを送らない古いバージョンのゲームなど)か、この手元で読めないモデルなら陣営ごとの決まったモデルを使う
        std::string remoteModelId = ExtractModelId(state.modelId, sizeof(state.modelId));
        if (remoteModelId.empty() || ModelCatalog::EnsureLoaded(remoteModelId) == nullptr)
        {
            PlayerTeam remoteTeam = (state.team == static_cast<int>(PlayerTeam::Shield)) ? PlayerTeam::Shield : PlayerTeam::Gun;
            remoteModelId = ModelCatalog::DefaultForTeam(remoteTeam);
        }
        DriveOneAnimation(id, remoteModelId, state.isAlive, false, state.heldWeapon, (state.weaponFlags & WeaponFlag::Flying) != 0, state.isGuarding, animDeltaSeconds);
    }

    // 練習のダミーは、自分と同じモデルの待機のクリップをいつも流す(浮いているモデルなので、待機のまま自然に見える)
    if (m_practiceModeEnabled)
    {
        auto* selfMesh = MeshManager::getMesh<CAnimationMeshBlender>(GameSession::GetModelId());
        if (selfMesh)
        {
            aiAnimation* idleAnim = AnimClipFinder::FindIdle(selfMesh);
            selfMesh->SetCurrentAnimation(idleAnim, true);
            m_dummyAnimator.Update(AnimAdvance(idleAnim, animDeltaSeconds, 1.0f));
        }
    }
}

// 1人分のアニメーションのクリップを選んで進める(UpdateAnimations から、自分と見えている相手1人ずつに呼ぶ)。
// modelIdはその人が選んだモデル("カテゴリ/名前")。相手のモデルは初めて見た時にここで読み込む。
// isAlive=生きているか、isSelf=自分か、heldWeapon=持っている武器(0=銃, 1=盾)、flying=吹っ飛んでいる最中か、guarding=ガード中か。
// 「選ぶ → 切り替える → 腕を固定 → 進める → 手の位置」の順に進める。部品はこの下に同じ順で並ぶ
void GameScene::DriveOneAnimation(int playerId, const std::string& modelId, bool isAlive, bool isSelf, int heldWeapon, bool flying, bool guarding, float animDeltaSeconds)
{
    auto* animMesh = ModelCatalog::EnsureLoaded(modelId);
    if (!animMesh) return;
    PlayerAnimSlot& slot = AnimSlotFor(playerId, animMesh);  // この人専用のアニメーター一式

    // 流すクリップを選ぶ: 落とし穴・場外へ落ちる・撃破・デバッグの窓で選んだ物・一瞬のモーションが先。どれでもなければ、止まる・歩く・走る
    slot.oneShotTimer = std::max(0.0f, slot.oneShotTimer - animDeltaSeconds);
    AnimChoice pick = PickEventAnim(playerId, animMesh, isAlive, isSelf, slot);
    if (!pick.anim) pick = PickMoveAnim(playerId, animMesh, flying);
    const float advance = AnimAdvance(pick.anim, animDeltaSeconds, pick.playRate);  // このフレームに進めるキーの数

    if (pick.anim != slot.lastAnim)
    {
        SwitchAnimClip(slot, animMesh, pick);  // クリップが切り替わった瞬間(混ぜ始める)
    }

    // 持ち物を持つ腕を構えの姿勢に固定 → 姿勢を進める → 固定を外す(メッシュは同じモデルの人どうしで共有のため)
    const HeldItemView::HandRig& rig = HeldItemView::RigFor(modelId, animMesh);
    HoldItemArm(slot, animMesh, rig, isAlive && !flying && !pick.oneShot, heldWeapon, animDeltaSeconds);
    PlayAnimFrame(slot, animMesh, pick, advance, animDeltaSeconds);
    animMesh->SetBoneOverride(nullptr, "");  // 同じメッシュを使う他の人・他の処理に残さない

    ReadHandPositions(slot, animMesh, rig);  // この人の姿勢を計算した直後に、手の位置を読む
    // 盾を構える・下ろすのは0.1秒ほどかけて動かす(ガードのON/OFFで盾が手と体の正面をパッと行き来しないように)
    const float guardTarget = (guarding && heldWeapon == 1) ? 1.0f : 0.0f;
    slot.guardBlend = StepToward(slot.guardBlend, guardTarget, animDeltaSeconds / 0.1f);
}

// この人専用のアニメーター一式を返す(無ければ初回だけ作って Init() する)。
// CAnimationObjectはコピーもムーブもできない(内部のBoneCombMatrixがデストラクタを宣言しているので、
// ムーブが自動で作られない)ため、emplaceではなくtry_emplace(引数無し)でその場に
// 直接デフォルト構築する(ムーブ/コピーが一切起きない)
GameScene::PlayerAnimSlot& GameScene::AnimSlotFor(int playerId, CAnimationMeshBlender* animMesh)
{
    auto it = m_playerAnimators.find(playerId);
    if (it == m_playerAnimators.end())
    {
        it = m_playerAnimators.try_emplace(playerId).first;
        it->second.animator.Init();
    }
    PlayerAnimSlot& slot = it->second;
    slot.animator.SetAnimationMesh(animMesh);  // ロビーでモデルを選び直すこともあるので毎回セットし直す(ポインタを入れるだけで軽い)
    return slot;
}

// 出来事のクリップを、優先の高い順に選ぶ: 落とし穴・場外へ落ちる → 撃破 → デバッグの窓(Animation Test)で選んだ物(自分だけ) → 被弾・突進の一瞬。
// どれでもなければ anim は nullptr(DriveOneAnimation がいつもの動きのクリップを選ぶ)
GameScene::AnimChoice GameScene::PickEventAnim(int playerId, CAnimationMeshBlender* animMesh, bool isAlive, bool isSelf, PlayerAnimSlot& slot)
{
    AnimChoice pick;
    if (!isAlive && IsHoleDiving(playerId))
    {
        // 落とし穴・場外へ落ちている間: 撃破のモーション(後ろへ倒れる)ではなく、落ちるモーションで落ちていく。
        // 落ちるモーションが無いモデルは、被弾のモーション → 待機の順に代わりを探す
        // (走りのモーションで手足をばたつかせると、横倒しで走っているように見えて不自然なので使わない)
        pick.anim = animMesh->FindAnimation("fall");
        if (!pick.anim) pick.anim = AnimClipFinder::FindHitReact(animMesh);
        if (!pick.anim) pick.anim = AnimClipFinder::FindIdle(animMesh);
        pick.loop = true;
        slot.oneShotTimer = 0.0f;
    }
    else if (!isAlive)
    {
        // 撃破されている間は、Animation Testパネルで選んだクリップ(選んだまま忘れて残っている場合も含む)
        // より優先して撃破のモーションを1回流し、最後の姿勢で止めておく(自分・相手共通)
        pick.anim = AnimClipFinder::FindDeath(animMesh);
        pick.loop = false;
        slot.oneShotTimer = 0.0f;
    }
    else if (isSelf && m_animTestSelectedIndex >= 0 && m_animTestSelectedIndex < static_cast<int>(m_myModelAnimations.size()))
    {
        // デバッグパネルで手動選択中(自分のみ)はそちらを優先する
        pick.anim = m_myModelAnimations[m_animTestSelectedIndex];
        pick.loop = m_animTestLoop;
    }
    else if (slot.oneShotTimer > 0.0f)
    {
        // 被弾・突進の瞬間のモーション(モデルに無ければ、いつもの動きのまま)
        pick.anim = (slot.oneShotKind == 2) ? AnimClipFinder::FindAttack(animMesh) : AnimClipFinder::FindHitReact(animMesh);
        pick.loop = false;
        pick.oneShot = (pick.anim != nullptr);
    }
    return pick;
}

// いつもの動きのクリップを選ぶ: 吹っ飛んでいる → 落ちる(あれば) / 止まっている → 待機 / 歩いている → 歩き / ダッシュ → 走り。
// 再生の速さ(playRate)は移動の速さに合わせ、足が滑って見えないようにする。
// 歩きが無いモデル(Flying)は、速く飛ぶモーションを遅めに流して歩きの代わりにする
GameScene::AnimChoice GameScene::PickMoveAnim(int playerId, CAnimationMeshBlender* animMesh, bool flying) const
{
    // 動きの様子(速さ・ダッシュ中か)。UpdateMotionで、このフレームの分を求めてある
    const auto motionIt = m_motion.find(playerId);
    const bool moving = (motionIt != m_motion.end()) && motionIt->second.moving;
    const bool dashing = (motionIt != m_motion.end()) && motionIt->second.dashing;
    const float speed = (motionIt != m_motion.end()) ? motionIt->second.velocity.Length() : 0.0f;

    AnimChoice pick;
    const float walkSpeed = std::max(0.5f, BalanceConfig::moveSpeed);  // 歩きのモーションが1倍の速さで合う移動の速さ(m/秒)
    // 吹っ飛んでいる最中は、落ちるモーションがあるモデル(Mini Characters)ならそれ(走りのまま飛ぶと不自然)
    aiAnimation* fallAnim = flying ? animMesh->FindAnimation("fall") : nullptr;
    if (fallAnim)
    {
        pick.anim = fallAnim;
    }
    else if (dashing)
    {
        pick.anim = AnimClipFinder::FindDash(animMesh);
        pick.playRate = std::clamp(speed / (walkSpeed * BalanceConfig::dashSpeedMultiplier), 0.7f, 1.4f);
    }
    else if (moving)
    {
        pick.anim = AnimClipFinder::FindWalk(animMesh);
        pick.playRate = std::clamp(speed / walkSpeed, 0.6f, 1.4f);
        if (!pick.anim)
        {
            pick.anim = AnimClipFinder::FindDash(animMesh);
            pick.playRate *= 0.7f;  // 速く飛ぶモーションは、歩きの代わりにはゆっくり流す
        }
    }
    else
    {
        // 止まっている時は、呼吸するように揺れる待機(止まった1コマの構えのポーズでは棒立ちに見えるため)。
        // 持ち物を持つ腕は、HoldItemArm の腕の固定で構えの姿勢になる
        pick.anim = AnimClipFinder::FindIdle(animMesh);
    }
    pick.loop = true;
    return pick;
}

// クリップが切り替わった瞬間の処理。どの切り替えも、前のクリップと新しいクリップを少しの間混ぜてつなぐ。
// - 撃破・被弾・突進のモーションへは、短く(0.1秒)混ぜて、先頭から流す
// - 撃破の姿勢から戻る時(復活)は kDeathToIdleBlendDuration(0.4秒)かけて混ぜ、先頭から流す
// - それ以外(待機・歩き・走りの切り替え、一瞬のモーションから戻る時)は、0.25秒かけて混ぜる
// 最初の1回(前のクリップが無い時)は混ぜずに先頭から流す
void GameScene::SwitchAnimClip(PlayerAnimSlot& slot, CAnimationMeshBlender* animMesh, const AnimChoice& pick)
{
    aiAnimation* deathAnim = AnimClipFinder::FindDeath(animMesh);
    const bool toSudden = (pick.anim == deathAnim) || pick.oneShot;  // 一瞬の出来事のクリップか
    if (slot.lastAnim != nullptr)
    {
        const bool fromDeath = (slot.lastAnim == deathAnim);
        slot.fromAnim = slot.lastAnim;
        slot.fromLoop = !fromDeath && slot.lastAnim != AnimClipFinder::FindHitReact(animMesh) && slot.lastAnim != AnimClipFinder::FindAttack(animMesh);  // 撃破・被弾・突進は1回きりのクリップ
        // 混ぜる時間(秒)。ふつうの切り替えを0.25秒と長めにしているのは、ちびキャラの歩き↔走り↔構えの切り替えが短いとカクッと見えるため
        slot.blendDuration = toSudden ? 0.1f : (fromDeath ? kDeathToIdleBlendDuration : 0.25f);
        slot.resetAfterBlend = false;
        slot.isBlending = true;
        slot.blendTimer = 0.0f;
        // 混ぜる元は今の再生位置のまま続け、混ぜる先は元のクリップで何割進んでいたかを引き継ぐ(keepPhase)。
        // 同じ再生位置(tick)をそのまま使うと、長さの違うクリップ(歩き40tick→走り30tickなど)で足の運びがずれ、ダッシュの出だしが不自然になる。
        // 撃破の姿勢から戻る時と、一瞬のモーションへ移る時は、混ぜる先を先頭から流す
        const bool keepPhase = !fromDeath && !toSudden && slot.fromLoop && pick.loop;
        slot.animator.BeginBlend(slot.fromAnim ? static_cast<float>(slot.fromAnim->mDuration) : 0.0f,
            pick.anim ? static_cast<float>(pick.anim->mDuration) : 0.0f, keepPhase);
        if (fromDeath || toSudden) slot.animator.ResetFrame();  // 撃破・一瞬のモーションは先頭から流す
    }
    else
    {
        slot.animator.ResetFrame();  // 戻さないと直前のクリップの経過フレーム数を引き継ぎ、いきなり終盤の姿勢から始まって見える
        slot.isBlending = false;
    }
    slot.lastAnim = pick.anim;
}

// 持ち物(銃・盾)を持つ腕だけ、歩き・走りの間も構えの姿勢に固定する(構えのクリップ holding-left/right の腕の姿勢で上書きする)。
// 腕振りのままだと、盾・銃が体の前後にブラブラして不自然に見えるため。撃破・吹っ飛び・一瞬のモーションの間は固定しない(wantHold=false)
// (腕は「構えのクリップで実際に上がる方」。ボーン名の左右がモデルの左右と逆のモデルがあるので、名前で決め打ちしない)
void GameScene::HoldItemArm(PlayerAnimSlot& slot, CAnimationMeshBlender* animMesh, const HeldItemView::HandRig& rig, bool wantHold, int heldWeapon, float animDeltaSeconds)
{
    if (!rig.ok) return;  // 腕のボーンと構えのクリップが無いモデル(モンスター)
    // 固定する・外すは0.15秒かけて少しずつ(腕がパッと上がったり下がったりしないように)
    slot.holdWeight = StepToward(slot.holdWeight, wantHold ? 1.0f : 0.0f, animDeltaSeconds / 0.15f);
    // 銃と盾を持ち替えた時は、持つ腕が替わるので、新しい腕で始め直す
    if (slot.holdArm != heldWeapon) { slot.holdArm = heldWeapon; slot.holdWeight = 0.0f; }
    animMesh->SetBoneOverride(animMesh->FindAnimation(heldWeapon == 1 ? "holding-left" : "holding-right"),
        heldWeapon == 1 ? rig.shieldBone : rig.gunBone, slot.holdWeight);
}

// 姿勢を1フレーム分進める。混ぜている間は元と先を混ぜ、混ぜ終わったら普通に進める
void GameScene::PlayAnimFrame(PlayerAnimSlot& slot, CAnimationMeshBlender* animMesh, const AnimChoice& pick, float advance, float animDeltaSeconds)
{
    if (slot.isBlending)
    {
        slot.blendTimer += animDeltaSeconds;
        float rate = slot.blendTimer / std::max(0.01f, slot.blendDuration);
        if (rate >= 1.0f)
        {
            rate = 1.0f;
            slot.isBlending = false;  // 混ぜ終わり。次のフレームからは通常のUpdate()に戻る
            if (slot.resetAfterBlend) slot.animator.ResetFrame();
        }
        // メッシュは同じモデルの人どうしで共有なので、元と先は毎フレーム設定し直す
        animMesh->SetFromAnimation(slot.fromAnim, slot.fromLoop);
        animMesh->SetToAnimation(pick.anim, pick.loop);
        animMesh->SetBlendrate(rate);
        slot.animator.BlendUpdate(advance);
    }
    else
    {
        animMesh->SetCurrentAnimation(pick.anim, pick.loop);
        slot.animator.Update(advance);
    }
}

// 手の位置(モデルの中の座標)を読んで slot に入れる。銃・盾を手に持たせて描くのに使う。
// メッシュは同じモデルの人どうしで共有なので、この人の姿勢を計算した直後に読む
void GameScene::ReadHandPositions(PlayerAnimSlot& slot, CAnimationMeshBlender* animMesh, const HeldItemView::HandRig& rig)
{
    slot.hasHands = false;
    Matrix4x4 gunArm, shieldArm;
    if (rig.ok && animMesh->GetBoneModelMatrix(rig.gunBone, gunArm) && animMesh->GetBoneModelMatrix(rig.shieldBone, shieldArm))
    {
        // 腕の先の少し手前を握る所にする(handRight=銃を持つ手、handLeft=盾を持つ手)
        slot.handRight = Vector3::Transform(rig.gunTip * 0.85f, gunArm);
        slot.handLeft = Vector3::Transform(rig.shieldTip * 0.85f, shieldArm);
        slot.hasHands = true;
    }
}

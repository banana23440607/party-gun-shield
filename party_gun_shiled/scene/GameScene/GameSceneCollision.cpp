// GameSceneの部品: 自分の体と壁・遮蔽物・爆弾積み木・他の人の当たり判定と押し出し、F2で出す当たり判定の箱。
// 押し出すのは自分だけ(相手は相手の画面で自分を押し出すので、両方が自然に離れる)。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../system/GameSystems/HeldItemView.h"     // 手に持たせる銃と盾

using namespace GameSceneHelpers;

// F2で出す当たり判定の箱(ワイヤーフレーム)の描画担当を返す。モデルIDごとに初めて頼まれた時に作って取っておく
CMeshRenderer* GameScene::GetCollisionBoxVisual(const std::string& modelId)
{
    auto it = m_collisionBoxVisuals.find(modelId);
    if (it != m_collisionBoxVisuals.end())
    {
        return it->second.renderer.get();
    }

    // このモデルIDを見るのが初めてなら、実測サイズ(ModelCatalog::BoundsForModel)で箱を作ってキャッシュする。
    // "#body" "#head" は体の当たり判定の箱(倍率1の大きさ)
    Vector3 bounds = ModelCatalog::BoundsForModel(modelId);
    if (modelId == "#body" || modelId == "#head")
    {
        BalanceConfig::BodyBox boxes[2];
        BalanceConfig::BodyBoxes(boxes, 1.0f);
        const auto& b = boxes[modelId == "#body" ? 0 : 1];
        bounds = Vector3(b.w, b.h, b.d);
    }
    // "#wallhead|モデルID" は壁とぶつける頭の箱(倍率1の大きさ)
    if (modelId.rfind("#wallhead|", 0) == 0)
    {
        Vector3 local;
        WallHeadShape(modelId.substr(10), 1.0f, local, bounds);
    }

    CollisionBoxVisual visual;
    visual.mesh = std::make_unique<CBoxMesh>();
    const bool wallHead = modelId.rfind("#wallhead|", 0) == 0;  // 壁用の頭の箱は水色で、弾の当たり(黄色)と見分ける
    visual.mesh->Init(bounds.x, bounds.y, bounds.z, wallHead ? Color(0.2f, 0.9f, 1.0f, 1.0f) : Color(1.0f, 1.0f, 0.0f, 1.0f));  // 可視化用
    visual.renderer = std::make_unique<CMeshRenderer>();
    visual.renderer->Init(*visual.mesh);

    CMeshRenderer* result = visual.renderer.get();
    m_collisionBoxVisuals[modelId] = std::move(visual);
    return result;
}

// 毎フレーム: 自分の体と、マップ・ほかの人・爆弾積み木との当たり判定と押し出し(ぶつかる相手ごとの関数を順に呼ぶ)。
// 押し出すたびに自分の位置が変わるので、判定のたびに自分の箱を今の位置から作り直す
void GameScene::CheckCollision()
{
    m_collidingNames.clear();  // 今フレームの判定結果をリセット
    m_fenceHopTimer = std::max(0.0f, m_fenceHopTimer - static_cast<float>(ImGui::GetIO().DeltaTime));

    CollideWithWorldObjects();   // 地面・壁・遮蔽物・外周の柵
    CollideWithRemotePlayers();  // ほかの人(押し返すのは自分だけ)
    CollideWithBombs();          // 爆弾積み木
    KeepInsideArena();           // 最後の保険: 外周の内側に収める
}

// 自分の体全体の箱(ほかの人とぶつかる時に使う)。体の回転を反映し、posを足元とみなして高さの半分だけ中心を上にずらす。
// GroundOffsetでオブジェクト原点と実際の足元とのズレも補正する。ResolvePushBack()はm_playerのSRTを
// その場で書き換えるため、1フレーム中に複数回押し返しが起きるケース(壁と相手プレイヤーに同時に
// 重なる等)に備えて、判定のたびに現在位置から作り直す(使い回すと直前の押し返し結果が反映されず、
// 2回目以降の押し出し方向・量がズレる)
Collision::BoundingBoxOBB GameScene::SelfWholeOBB()
{
    SRT playerSrt = m_player->getSRT();
    const Vector3 selfBoundsForWorld = SelfBounds();
    Vector3 playerCenter = playerSrt.pos + Vector3(0.0f, SelfGroundOffset() + selfBoundsForWorld.y * 0.5f, 0.0f);
    return Collision::SetOBB(playerSrt.rot, playerCenter, selfBoundsForWorld.x, selfBoundsForWorld.y, selfBoundsForWorld.z);
}

// 壁・遮蔽物・爆弾積み木とは、体と頭の2つの箱で当たる。頭が大きいモデルが多いので、体全体を1つの箱にすると頭が壁にめり込む。
// 低い遮蔽物には、細い体の箱だけが当たるので、頭が上へはみ出して近くまで寄れる(見た目どおり)。part: 0=体, 1=頭
Collision::BoundingBoxOBB GameScene::SelfPartOBB(int part)
{
    const SRT playerSrt = m_player->getSRT();
    // 頭は、モデルを測った実際の形(帽子のつばなどまで含む)
    if (part == 1) return WallHeadOBB(GameSession::GetModelId(), playerSrt.pos, playerSrt.rot.y, g_selfBodyScale);
    return BodyPartOBB(part, playerSrt.pos, playerSrt.rot.y, g_selfBodyScale);
}

// 持ち物(銃・盾)を囲む箱。手に持った物は体の横や前に出ているので、体と頭の箱だけでは壁にめり込む。
// 壁・遮蔽物・爆弾積み木だけにぶつける(柵・地面・人どうしには使わない)。持っていない・撃破中なら false
bool GameScene::SelfItemOBB(Collision::BoundingBoxOBB& out)
{
    if (m_myItemKind < 0 || !m_player->IsAlive()) return false;
    const SRT srt = m_player->getSRT();
    const Vector3 hand = srt.pos + Vector3::TransformNormal(m_myItemHandLocal, Matrix4x4::CreateRotationY(srt.rot.y));  // 今の位置・向きで置き直す
    const Vector3 forward(-std::sin(srt.rot.y), 0.0f, -std::cos(srt.rot.y));  // 体の正面(持ち物を描く時と同じ式)
    Vector3 center, size;
    if (!HeldItemView::ItemWorldBox(m_myItemKind == 1 ? HeldItemView::Kind::Shield : HeldItemView::Kind::Gun, hand, forward, m_myItemHeight, center, size)) return false;
    out = Collision::SetOBB(Vector3(0.0f, 0.0f, 0.0f), center, size.x, size.y, size.z);
    return true;
}

// 全オブジェクト(地面含む)を判定し、当たったものは全部リストアップする。
// 体の箱・頭の箱・持ち物の箱の順に当て、壁・遮蔽物なら押し出す(地面は押し出さない)
void GameScene::CollideWithWorldObjects()
{
    for (const auto& obj : m_worldObjects)
    for (int part = 0; part < 3; part++)  // 体の箱・頭の箱・持ち物の箱の順に
    {
        Collision::BoundingBoxOBB playerOBB{};  // 押し出すたびに位置が変わるので、毎回作り直す
        if (part < 2) playerOBB = SelfPartOBB(part);
        else if (obj.skipPushBack || obj.isFence || !SelfItemOBB(playerOBB)) continue;
        Collision::BoundingBoxOBB objOBB = Collision::SetOBB(Vector3(0.0f, 0.0f, 0.0f), obj.position, obj.size.x, obj.size.y, obj.size.z);

        if (Collision::CollisionOBB(playerOBB, objOBB))
        {
            m_collidingNames.push_back(obj.name);  // F1の「当たり判定」タブで1行ずつ出す

            if (obj.isFence && PassThroughFence(obj)) continue;  // 柵を越えている途中・越え始めた時は押し出さない

            if (!obj.skipPushBack)
            {
                ResolvePushBack(playerOBB, objOBB, true);  // 地面は押し返さない。壁・遮蔽物に吹っ飛んでぶつかったら跳ね返る
            }
        }
    }
}

// 外周の柵: 歩いては越えられないが、勢いよく吹っ飛んできた時は柵の上を越えて場外へ落ちる。
// 押し出さずに通す時(越えている途中・越え始めた時)は true
bool GameScene::PassThroughFence(const WorldObject& obj)
{
    if (!m_player->IsAlive()) return false;
    if (m_fenceHopTimer > 0.0f) return true;  // 越えている途中
    // 柵の外へ向かう向き(柵の薄い方の向きで、マップの真ん中から離れる側)
    const float midZ = (MapLayout::InteriorNorthZ() + MapLayout::InteriorSouthZ()) * 0.5f;
    const Vector3 outward = (obj.size.x < obj.size.z) ? Vector3(obj.position.x >= 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f)
                                                      : Vector3(0.0f, 0.0f, obj.position.z >= midZ ? 1.0f : -1.0f);
    if (m_player->IsFlying() && m_player->GetFlyVelocity().Dot(outward) >= BalanceConfig::fenceHopSpeed)
    {
        m_fenceHopTimer = 0.5f;
        m_player->HopOverFence();
        SoundManager::Play(Se::Spring, 0.7f, 0.8f);  // 「ぼよん」と柵を越える
        return true;
    }
    return false;
}

// プレイヤー同士も陣営を問わず(味方とも)物理的にぶつかって止まる(すり抜けは見ていて気持ち悪いため)。
// 観戦の人はモデルを持たず実体が無いので対象外、撃破中(復活待ち)の相手も
// 弾の命中判定と同じ理由で対象外にする。押し返しは自分側だけ行う(各クライアントが自分の位置だけ
// 権威を持つ設計のため、相手を動かすことはしない。同じ状況を見ている相手クライアント側でも
// 同様に自分を押し返すので、両者とも自然に離れ合う形になる)。
// 他のフェーズの相手は見えない(ShouldShowRemotePlayer)ので、ここでも同じ判定をかけて
// 物理的にもすり抜けさせる(見えない相手に押されないように)。
// 味方と押し合ってカメラが揺れないよう、デモBotの方が味方と間を空けて動く(DemoBotController::KeepApartFromAllies)
void GameScene::CollideWithRemotePlayers()
{
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral) || !state.isAlive || !ShouldShowRemotePlayer(state))
        {
            continue;
        }

        Collision::BoundingBoxOBB playerOBB = SelfWholeOBB();
        const Vector3 remoteBoundsForCollision = RemoteBounds(state);
        Vector3 remoteCenter = Vector3(state.posX, state.posY + RemoteGroundOffset(state) + remoteBoundsForCollision.y * 0.5f, state.posZ);
        Collision::BoundingBoxOBB remoteOBB = Collision::SetOBB(Vector3(0.0f, state.rotY, 0.0f), remoteCenter,
            remoteBoundsForCollision.x, remoteBoundsForCollision.y, remoteBoundsForCollision.z);

        if (Collision::CollisionOBB(playerOBB, remoteOBB))
        {
            m_collidingNames.push_back("プレイヤー");
            ResolvePushBack(playerOBB, remoteOBB);  // 相手の向きも考慮したSAT方式の押し出し
        }
    }
}

// 爆弾積み木にもぶつかって止まる(吹っ飛んでぶつかったら跳ね返る。爆発した後で消えている物は通れる)
void GameScene::CollideWithBombs()
{
    for (size_t i = 0; i < m_bombStates.size(); i++)
    {
        if (m_bombStates[i].state == 2) continue;  // 2=爆発した後で消えている
        for (int part = 0; part < 3; part++)  // 体の箱・頭の箱・持ち物の箱
        {
            Collision::BoundingBoxOBB playerOBB{};  // 押し出すたびに位置が変わるので、毎回作り直す
            if (part < 2) playerOBB = SelfPartOBB(part);
            else if (!SelfItemOBB(playerOBB)) continue;
            const Collision::BoundingBoxOBB bombOBB = Collision::SetOBB(Vector3(0.0f, m_bombStates[i].body.angle, 0.0f),  // 今の向き
                BombPos(i) + Vector3(0.0f, MapLayout::kBombSize * 0.5f, 0.0f), MapLayout::kBombSize, MapLayout::kBombSize, MapLayout::kBombSize);  // 転がった先
            if (Collision::CollisionOBB(playerOBB, bombOBB))
            {
                ResolvePushBack(playerOBB, bombOBB, true);
            }
        }
    }
}

// 最後の保険: 外周の内側に収める。押し合いで外周の壁の中まで押し込まれると、壁からの押し出しが
// 「近い側=外側」を選んで壁の外へ出てしまうことがあるため(複数起動時に、外周の外にスポーンしたことがある)。
// ただし柵を越えて吹っ飛んでいる途中・場外へ落ちている間・撃破中・ロビーでは戻さない
void GameScene::KeepInsideArena()
{
    const bool leavingArena = m_fenceHopTimer > 0.0f || !m_player->IsAlive() || m_phase == GamePhase::LobbyMenu  // (ロビーはステージに立つので戻さない)
        || (m_player->IsFlying() && MapLayout::IsOutsideArena(m_player->getSRT().pos, -1.0f));
    if (leavingArena)
    {
        return;
    }
    const Vector3 bounds = SelfBounds();
    const float radius = std::max(bounds.x, bounds.z) * 0.5f;
    SRT srt = m_player->getSRT();
    const Vector3 clamped = MapLayout::ClampToInterior(srt.pos, radius);
    if (clamped.x != srt.pos.x || clamped.z != srt.pos.z)
    {
        srt.pos = clamped;
        m_player->setSRT(srt);
    }
}

// 重なっている自分(moverOBB)を相手(blockOBB)から押し出し、自分の位置を書き換える。
// isWall=true(壁・遮蔽物・爆弾積み木)なら横へだけ押し出し、吹っ飛んでぶつかった時は跳ね返す
void GameScene::ResolvePushBack(const Collision::BoundingBoxOBB& moverOBB, const Collision::BoundingBoxOBB& blockOBB, bool isWall)
{
    // 最小分離軸(SAT)に沿った押し出しベクトルを求める。相手が回転していても正しく扱える
    // (壁は回転が無いOBBとして渡ってくるので、このロジック1本で壁・プレイヤー両方に対応できる)
    Vector3 push{};
    // 壁・遮蔽物・爆弾積み木は、上に乗せずに横へ弾き出す(上へ押し出すと、上から重なった時に箱の上に立ててしまうため)
    if (!ComputeOBBPushOut(moverOBB, blockOBB, push, !isWall))
    {
        return;  // 実際には重なっていなかった(CollisionOBBとの誤差などの保険)
    }

    SRT srt = m_player->getSRT();
    srt.pos += push;
    m_player->setSRT(srt);

    // 吹っ飛んで壁にぶつかったら跳ね返る。強くぶつかった時(壁へ向かう速さが4m/秒を超えた時)は音と火花を出す
    if (isWall && push.LengthSquared() > 0.000001f)
    {
        const float into = m_player->BounceOffWall(push);
        if (into > 4.0f)
        {
            SoundManager::Play(Se::Block, 0.8f);
            m_shakeTimer = m_shakeDuration;
            m_shakeAmplitudeDeg = std::min(4.0f, 1.0f + into * 0.2f);
            SpawnParryBurst(srt.pos + Vector3(0.0f, 1.0f, 0.0f));
        }
    }
}

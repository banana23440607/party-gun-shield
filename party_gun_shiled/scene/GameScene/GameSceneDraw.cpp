// GameSceneの部品: 3Dの描画。毎フレームの draw() と、その段階(空・マップ・影・キャラ・手に持つ銃と盾・当たりの箱・パーティクル・弾)、
// キャラに重ねる殻(陣営の色の縁取り・パリィの光・アイテムの光)、見た目のプリセット(輪郭線の色など)を受け持つ。
// ここは描くだけで、ゲームの状態は変えない。例外は、描いた姿から自分の手の様子を覚える所だけ
// (撃つ時に使う銃を持つ手の位置 m_hasMyHand・m_myHandLocal・m_myHandHeight と、壁とぶつける持ち物の置き方 m_myItemKind・m_myItemHandLocal・m_myItemHeight)。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../system/GameSystems/meshmanager.h"      // 読み込んだメッシュとシェーダーの置き場(MeshManager / ShaderManager)
#include "../../system/GameSystems/HeldItemView.h"     // 手に持たせる銃と盾
#include "../../system/GameSystems/BulletLook.h"       // 弾の見た目
#include "../../system/Rendering/CShader.h"            // シェーダー

using namespace GameSceneHelpers;

// 輪郭線の色(m_gunOutlineColor・m_shieldOutlineColor)を、陣営ごとのマテリアルへ送り直す。
// 見た目のプリセットを切り替えた時と、F1 で色を変えた時に呼ぶ(色は光を受けない発光色だけに入れる)
void GameScene::UpdateOutlineMaterials()
{
    MATERIAL gun{};
    gun.Emission = m_gunOutlineColor;
    gun.TextureEnable = FALSE;
    m_gunOutlineMaterial.SetMaterial(gun);
    MATERIAL shield{};
    shield.Emission = m_shieldOutlineColor;
    shield.TextureEnable = FALSE;
    m_shieldOutlineMaterial.SetMaterial(shield);
}

// 見た目のプリセットを切り替える(preset: 0=素の見た目、1=おもちゃ箱・ジオラマ風。既定は1)。
// 陰影・空・模様・ライト・足元の影・輪郭線をまとめて変える。F1「見た目」のボタンから呼び、2つを一発で見比べるために使う
void GameScene::ApplyLookPreset(int preset)
{
    // 細かい値は、切り替えた後にスライダーで調整し、「調整値を保存」で既定にできる
    m_lookPreset = preset;
    STYLE style = Renderer::GetStyle();
    LIGHT light = Renderer::GetLight();
    if (preset == 1)
    {
        // おもちゃ箱・ジオラマ風: パステル寄りのやさしい色・青紫の影・雲の浮かぶ空・陣営ごとの色分け・足元の影・太めの輪郭線。
        // 空・光・模様の値はタイトルと共通(ArenaView::ApplyToyBoxStyle)
        ArenaView::ApplyToyBoxStyle();
        style = Renderer::GetStyle();
        light = Renderer::GetLight();
        m_blobShadowEnabled = true;
        m_blobShadowAlpha = 0.28f;
        m_outlineGrow = 1.022f;
        m_gunOutlineColor = Color(0.85f, 0.33f, 0.05f, 1.0f);
        m_shieldOutlineColor = Color(0.10f, 0.42f, 0.90f, 1.0f);
    }
    else
    {
        // 素の見た目: おもちゃ箱・ジオラマ風の飾り(色分け・パステル・雲・足元の影)を入れない、普通の陰影の見た目
        style.SkyTop = Color(0.3f, 0.62f, 1.0f, 1.0f);
        style.SkyHorizon = Color(0.78f, 0.9f, 1.0f, 1.0f);
        style.HemiSky = Color(0.62f, 0.7f, 0.85f, 1.0f);
        style.HemiGround = Color(0.42f, 0.36f, 0.3f, 1.0f);
        style.FogStart = 35.0f;
        style.FogEnd = 120.0f;
        style.FogMax = 0.55f;
        style.ToonSteps = 3.0f;
        style.ToonSoftness = 0.08f;
        style.ToonShadowFloor = 0.45f;
        style.RimStrength = 0.2f;
        style.PatternMode = 4.0f;
        style.PatternScale = 0.75f;
        style.PatternStrength = 0.6f;
        style.ShadowTint = Color(1.0f, 1.0f, 1.0f, 0.0f);
        style.GunSideTint = Color(1.0f, 1.0f, 1.0f, 0.0f);
        style.ShieldSideTint = Color(1.0f, 1.0f, 1.0f, 0.0f);
        style.Pastel = 0.0f;
        style.WallAO = 0.0f;
        style.Clouds = 0.0f;
        style.SideTintRange = 0.0f;
        light.Diffuse = Color(1.5f, 1.5f, 1.5f, 1.0f);
        m_blobShadowEnabled = false;
        m_blobShadowAlpha = 0.3f;
        m_outlineGrow = 1.011f;
        m_gunOutlineColor = Color(1.0f, 0.42f, 0.06f, 1.0f);
        m_shieldOutlineColor = Color(0.16f, 0.55f, 1.0f, 1.0f);
    }
    Renderer::SetStyle(style);
    Renderer::SetLight(light);
    UpdateOutlineMaterials();
}

// 1人分の持ち物(銃・盾)を、このフレームに描く物として m_heldItemDraws に積む(描くのは DrawHeldItems)。
// 銃は右手、盾は左手。盾を構えている(ガード中)時は、体の正面の胸の高さに出す(どこを守っているか分かるように)。
// world=キャラの描画の行列、rotY=体の向き(ラジアン)、weapon=0銃/1盾、bodyHeight=体の高さ(m)。キャラを描きながら1人ずつ呼ぶ
void GameScene::QueueHeldItem(int playerId, const Matrix4x4& world, float rotY, int weapon, bool guarding, float bodyHeight)
{
    auto it = m_playerAnimators.find(playerId);
    if (it == m_playerAnimators.end() || !it->second.hasHands) return;  // 腕のボーンが無いモデル(モンスター)は持たない
    const PlayerAnimSlot& slot = it->second;
    HeldItemDraw d;
    d.kind = (weapon == 1) ? 1 : 0;
    d.forward = Vector3(-std::sin(rotY), 0.0f, -std::cos(rotY));  // モデルの正面(-Z)。プレイヤーの向きと同じ式
    d.height = bodyHeight;
    (void)guarding;  // 構えているかは、なめらかに動かした slot.guardBlend で見る
    d.hand = Vector3::Transform((d.kind == 1) ? slot.handLeft : slot.handRight, world);  // 手のボーンの位置(モデルの空間)をワールドへ
    if (d.kind == 1 && slot.guardBlend > 0.0f)
    {
        // 構えた盾: 足元から体の高さの45%の高さで、体の高さの32%だけ前。手の位置から、構える途中の割合だけ寄せる(なめらかに出し入れする)
        const Vector3 center = Vector3::Transform(Vector3::Zero, world);
        const Vector3 guardPos = center + d.forward * (bodyHeight * 0.32f) + Vector3(0.0f, bodyHeight * 0.45f, 0.0f);
        const float k = slot.guardBlend * slot.guardBlend * (3.0f - 2.0f * slot.guardBlend);  // 始めと終わりをゆっくりに
        d.hand = d.hand + (guardPos - d.hand) * k;
        // ガードしている感: 構えた盾は2割大きくして、白いふちで光らせる(全員の画面で)
        d.height = bodyHeight * (1.0f + 0.2f * k);
        d.glow = k;
        // 自分の盾は、弾を受けた瞬間に体の方へぐっと押し込まれて、戻る
        if (playerId == m_myPlayerId) d.hand = d.hand - d.forward * (bodyHeight * 0.14f * m_guardImpact);
    }
    // 自分の持ち物の置き方を、体の向きを戻した空間で覚えておく(壁にめり込まないよう、次のフレームの当たり判定に使う)
    if (playerId == m_myPlayerId)
    {
        m_myItemKind = d.kind;
        m_myItemHandLocal = Vector3::TransformNormal(d.hand - m_player->getSRT().pos, Matrix4x4::CreateRotationY(-rotY));
        m_myItemHeight = d.height;
    }
    // 自分の銃を持つ手を覚えておく(次のフレームに撃つ時、ComputeMuzzle が銃口の位置を求める。体の向きを戻した空間で持つ)
    if (playerId == m_myPlayerId && d.kind == 0)
    {
        m_myHandLocal = Vector3::TransformNormal(d.hand - m_player->getSRT().pos, Matrix4x4::CreateRotationY(-rotY));
        m_myHandHeight = bodyHeight;
        m_hasMyHand = true;
    }
    m_heldItemDraws.push_back(d);
}

// 本物の影のための、太陽から見た深度(シャドウマップ)を描く。draw の最初に、影を使う設定の時だけ呼ぶ
void GameScene::DrawShadowMap()
{
    // 太陽から見た深度を描き始める(壁・遮蔽物・爆弾積み木はArenaViewが描く)。影を使わない設定なら何もしない
    if (!m_arena.BeginShadowPass(BombLooks())) return;
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();

    // キャラ(自分と、見えている相手)。普段の描画と同じ位置・大きさ・傾きで描く
    ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();
    context->PSSetShader(nullptr, nullptr, 0);
    if (m_player->GetTeam() != PlayerTeam::Neutral)
    {
        float dropY = 0.0f;
        bool hidden = false;
        GetSpawnFxPose(m_myPlayerId, dropY, hidden);
        auto it = m_playerAnimators.find(m_myPlayerId);
        if (!hidden && it != m_playerAnimators.end())
        {
            SRT srt = m_player->getSRT();
            srt.pos.y += dropY + ModelCatalog::VisualLiftForModel(GameSession::GetModelId()) * m_selfBodyScale;
            const float scale = ModelCatalog::ScaleForModel(GameSession::GetModelId()) * m_selfBodyScale;
            srt.scale = Vector3(scale, scale, scale);
            Matrix4x4 world = MotionWorld(m_myPlayerId, srt);
            ApplyHoleDive(m_myPlayerId, srt, world);  // 影も、落とし穴・場外へ落ちている間は前のめりに倒した姿で
            Renderer::SetWorldMatrix(&world);
            it->second.animator.Draw();
        }
    }
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral) || !ShouldShowRemotePlayer(state)) continue;
        float dropY = 0.0f;
        bool hidden = false;
        GetSpawnFxPose(id, dropY, hidden);
        auto it = m_playerAnimators.find(id);
        if (hidden || it == m_playerAnimators.end()) continue;
        const std::string modelId = ExtractModelId(state.modelId, sizeof(state.modelId));
        SRT srt{};
        srt.pos = Vector3(state.posX, state.posY + dropY + ModelCatalog::VisualLiftForModel(modelId) * BalanceConfig::BodyScaleFromFlags(state.weaponFlags), state.posZ);
        srt.rot.y = state.rotY;
        const float scale = ModelCatalog::ScaleForModel(modelId) * BalanceConfig::BodyScaleFromFlags(state.weaponFlags);
        srt.scale = Vector3(scale, scale, scale);
        Matrix4x4 world = MotionWorld(id, srt);
        ApplyHoleDive(id, srt, world);
        Renderer::SetWorldMatrix(&world);
        it->second.animator.Draw();
    }

    Renderer::EndShadowPass();
}

// 1人分の足元(foot)の丸い影を描く(描き方はArenaView。タイトルと同じ物)。足元の影を使う見た目の時だけ描く
void GameScene::DrawBlobShadow(const Vector3& foot)
{
    if (m_blobShadowEnabled) m_arena.DrawBlobShadow(foot, m_blobShadowAlpha);
}

// 3Dを毎フレーム描く(update の後にシーンの仕組みから呼ばれる。delta は使わない)。ここには描く順番だけを書き、中身は段階ごとの関数にある。
// 順番に意味がある:
//   空(深度を書かない) → 地面・壁・置いてある物 → 足元の影 → キャラ → 半透明の物(光の柱・パーティクル・弾・爆発)。
//   半透明の物は、後ろにある物を描き終わってから重ねないと、後ろが透けて見えない。
//   キャラはスキン(ボーン)用のシェーダー、それ以外はスキン無しのシェーダーで描く
void GameScene::draw(uint64_t delta)
{
    // 本物の影: 先に太陽から見た深度(シャドウマップ)を描いておく(設定で切っている時は描かない=影なし)
    if (Renderer::ShadowsWanted())
    {
        DrawShadowMap();
    }

    m_camera.Draw();  // カメラのビュー・投影行列をGPUに反映

    ShaderManager::Get<CShader>("Shader3D")->SetGPU();

    DrawArena();           // 空・マップ・空の飾り・ロビーのステージ・置いてあるアイテム
    DrawBlobShadows();     // キャラの足元の丸い影
    DrawCharacters();      // 自分・相手・練習のダミー(スキン用のシェーダー)

    // 登場の演出の光の柱(加算合成。キャラの後に描いて、柱越しにもキャラが見えるようにする)
    DrawSpawnPillars();

    // 以降(当たり判定ワイヤーフレーム・パーティクル・弾)はスキン無しのShader3Dに戻す
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();

    DrawHeldItems();       // 手に持った銃・盾
    DrawCollisionBoxes();  // F2: 当たり判定の箱
    DrawParticles();       // パーティクル(加算合成)
    DrawBullets();         // 弾(飴玉)
    DrawBlastFx();         // 爆発の球(半透明なので、弾の後に描く)
}

// 空・マップ(地面・壁・遮蔽物・拠点・落とし穴・爆弾積み木・ばね床)・空の飾り・ロビーのステージ・置いてあるアイテム
void GameScene::DrawArena()
{
    // 空(深度を書かずに一番最初に描く)
    m_worldMaterial.SetGPU();
    m_sky.Draw(m_camera.GetPosition());

    // マップ(地面・壁・遮蔽物・拠点・落とし穴・爆弾積み木・ばね床)。描き方はタイトルと共通のArenaView。
    // 拠点の柄に、制圧の進み(0〜1。試合中だけ)を出す
    m_arena.DrawWorld((m_phase == GamePhase::Match) ? m_baseCaptureProgress / 100.0f : 0.0f);
    m_arena.DrawContactShadows();  // 壁・遮蔽物の根元の影(置いてある感じを出す)
    m_arena.DrawHoles();  // 落とし穴はキャラの影より先に描く
    m_arena.DrawProps(BombLooks(), m_springSquash, static_cast<float>(ImGui::GetTime()));
    // ロビーの間は、ステージとカメラのまわり(ステージの6m南を中心に、ステージの半径 + 14m)に空の飾り(風船・気球・雲の海・浮島)を置かない。
    // ステージは風船の昇る帯の中にあり、そのままだと風船が下から昇ってきてステージを突き抜けて見えるため(半径 -1 = よけない)
    if (m_phase == GamePhase::LobbyMenu) m_arena.SetBackdropAvoid(LobbyStageCenter() + Vector3(0.0f, 0.0f, -6.0f), LobbyStageRadius() + 14.0f);
    else                                 m_arena.SetBackdropAvoid(Vector3(0.0f, 0.0f, 0.0f), -1.0f);
    m_arena.DrawBackdrop(static_cast<float>(ImGui::GetTime()));  // 空の飾り(雲の海・風船・浮島・飛行機)
    if (m_phase == GamePhase::LobbyMenu)
    {
        m_arena.DrawLobbyStage(LobbyStageCenter(), LobbyStageRadius(), static_cast<float>(ImGui::GetTime()));  // ロビーのステージ(参加者が並ぶ丸い台)
    }
    DrawItems();  // 置いてあるアイテム
}

// キャラの足元の丸い影(本物の影とは別。浮いているキャラが地面の上にいるように見せる)と、飛んでいる弾の真下の影
void GameScene::DrawBlobShadows()
{
    // キャラの足元の丸い影(おもちゃ箱・ジオラマ風の見た目の時だけ)。自分・見えている相手・練習のダミーの分
    if (m_blobShadowEnabled)
    {
        if (m_player->GetTeam() != PlayerTeam::Neutral)
        {
            DrawBlobShadow(m_player->getSRT().pos);
        }
        for (const auto& [id, state] : RemotePlayers())
        {
            if (state.team == static_cast<int>(PlayerTeam::Neutral) || !ShouldShowRemotePlayer(state)) continue;
            DrawBlobShadow(Vector3(state.posX, state.posY, state.posZ));
        }
        if (m_practiceModeEnabled)
        {
            DrawBlobShadow(m_practiceDummyPos);
        }
    }

    // 飛んでいる弾の真下の小さな影(影が無いと、弾がどの高さを飛んでいるか分かりにくい)。
    // 弾は本物の影(シャドウマップ)にも入っていないので、見た目のプリセットに関係なく描く
    for (const auto& bullet : m_bullets)
    {
        m_arena.DrawBulletShadow(bullet.position, BulletRadius(bullet), m_blobShadowAlpha);
    }
}

// キャラを描く: 自分・相手・練習のダミー。手に持たせる銃・盾は、描きながら m_heldItemDraws に集める(描くのは DrawHeldItems)
void GameScene::DrawCharacters()
{
    // キャラはボーンで動かす(スキニング)ので、専用のスキンシェーダーに切り替える
    // (地面・拠点はスキン無しのShader3Dのままでよい。この後の弾などのために、draw の側で Shader3D へ戻す)
    ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();
    m_heldItemDraws.clear();  // このフレームに持たせる銃・盾(キャラを描きながら集める)
    m_myItemKind = -1;        // 自分の持ち物も、描く時に覚え直す(落ちている間などで描かなければ、壁とぶつけない)

    DrawSelf();
    DrawRemotePlayers();
    DrawPracticeDummy();
}

// 自分のキャラを描く(体の殻・持ち物も)。描かないのは、観戦の時(試合に出ないのでモデルが無い)・
// 盾越しの一人称の時や壁際でカメラが寄りすぎた時(カメラが体にめり込むので。m_selfModelHidden)・登場の演出で降りてくる前
void GameScene::DrawSelf()
{
    // 落ちている(生きていない)間も描画は続ける(自分の落ちる姿・倒れる動きが自分に見えないと不自然なため)
    float selfDropY = 0.0f;
    bool selfFxHidden = false;
    GetSpawnFxPose(m_myPlayerId, selfDropY, selfFxHidden);
    if (m_player->GetTeam() != PlayerTeam::Neutral && !m_selfModelHidden && !selfFxHidden)
    {
        SRT srt = m_player->getSRT();
        srt.pos.y += selfDropY;  // 登場の演出で降りてくる途中
        srt.pos.y += ModelCatalog::VisualLiftForModel(GameSession::GetModelId()) * m_selfBodyScale;  // 体の下端を、モデルが違っても同じ高さへそろえる
        const float selfScale = ModelCatalog::ScaleForModel(GameSession::GetModelId()) * m_selfBodyScale;  // モデルごとの表示スケール補正(ジャンボの間は大きく)
        srt.scale = Vector3(selfScale, selfScale, selfScale);
        Matrix4x4 worldmtx = MotionWorld(m_myPlayerId, srt);  // 進む向きへの傾き・動き出しと止まる時の伸び縮みを足す
        ApplyHoleDive(m_myPlayerId, srt, worldmtx);            // 落とし穴・場外へ落ちている間は、落ちる方へ前のめりに倒す

        // 自分専用のアニメーター(CAnimationObject)が、キャッシュ済みメッシュのボーン姿勢を
        // 定数バッファへ反映して描画する(ワールド行列は事前にセットしておく必要がある)
        auto selfIt = m_playerAnimators.find(m_myPlayerId);
        if (selfIt != m_playerAnimators.end())
        {
            Renderer::SetDither(m_selfDither);  // カメラが寄っている時は、網目で透かして描く
            DrawParryAura(selfIt->second.animator, worldmtx, m_myPlayerId, SelfBounds().y, selfScale);
            DrawItemAura(selfIt->second.animator, worldmtx, MyItemFlags(), m_myItemTimers, SelfBounds().y, selfScale);  // アイテムの光
            DrawTeamOutline(selfIt->second.animator, worldmtx, static_cast<int>(m_player->GetTeam()), SelfBounds().y, selfScale);
            Renderer::SetWorldMatrix(&worldmtx);
            selfIt->second.animator.Draw();
            Renderer::SetDither(0.0f);  // ほかの物は透かさない
            if (m_player->IsAlive() && !(m_player->IsHoldingShield() && m_player->IsShieldBroken()))  // 盾が壊れている間は盾を持たない
            {
                QueueHeldItem(m_myPlayerId, worldmtx, m_player->getSRT().rot.y, m_player->IsHoldingShield() ? 1 : 0,
                    m_player->IsGuarding(), SelfBounds().y);
                if (!m_heldItemDraws.empty()) m_heldItemDraws.back().dither = m_selfDither;  // 手に持った物も体と同じだけ透かす
            }
        }
    }
}

// 状態が届いている他の人を、補間した位置に描く(体の殻・持ち物も)。ロビーでは、ステージの並び順の場所に立たせる
void GameScene::DrawRemotePlayers()
{
    // 観戦の人はモデルが無いので描画しない。
    // 落ちている(isAlive=false)間も描画は続ける(落ちる姿を見せるため。描かないと、落とした相手が一瞬で消えて見える)
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral))
        {
            continue;
        }
        if (!ShouldShowRemotePlayer(state) && !ShowInLobby(state))  // ロビーのステージに並ぶ人は出す
        {
            continue;  // ロビーメニュー中は相手を出さない / 練習中は練習中の相手だけ / 試合中は試合中の相手だけ
        }

        float remoteDropY = 0.0f;
        bool remoteFxHidden = false;
        GetSpawnFxPose(id, remoteDropY, remoteFxHidden);
        if (remoteFxHidden)
        {
            continue;  // 登場の演出で、まだ降りてくる前
        }

        SRT srt{};
        srt.pos = Vector3(state.posX, state.posY + remoteDropY + ModelCatalog::VisualLiftForModel(ExtractModelId(state.modelId, sizeof(state.modelId))) * BalanceConfig::BodyScaleFromFlags(state.weaponFlags), state.posZ);  // 下端を同じ高さへそろえる
        srt.rot.y = state.rotY;
        if (ShowInLobby(state))
        {
            // ロビーのステージ: 並び順の場所に、カメラの方(南)を向けて立たせる(相手の実際の位置は使わない)
            const Vector3 slot = LobbySlotOf(id);
            srt.pos = Vector3(slot.x, ModelCatalog::VisualLiftForModel(ExtractModelId(state.modelId, sizeof(state.modelId))) * BalanceConfig::BodyScaleFromFlags(state.weaponFlags), slot.z);
            srt.rot.y = 0.0f;
        }
        const float remoteScale = ModelCatalog::ScaleForModel(ExtractModelId(state.modelId, sizeof(state.modelId))) * BalanceConfig::BodyScaleFromFlags(state.weaponFlags);  // ジャンボの間は大きく
        srt.scale = Vector3(remoteScale, remoteScale, remoteScale);  // 相手が選んだモデルに応じた表示スケール補正
        Matrix4x4 worldmtx = MotionWorld(id, srt);  // 相手も、傾き・伸び縮みを足す
        ApplyHoleDive(id, srt, worldmtx);            // 落とし穴・場外へ落ちている間は、落ちる方へ前のめりに倒す

        // このプレイヤー専用のアニメーターを使う(update()側で、このidを見た時点で必ず作られている前提)
        auto remoteIt = m_playerAnimators.find(id);
        if (remoteIt == m_playerAnimators.end())
        {
            continue;  // 通常は起きない想定(念のためのガード)
        }
        DrawParryAura(remoteIt->second.animator, worldmtx, id, RemoteBounds(state).y, remoteScale);
        DrawItemAura(remoteIt->second.animator, worldmtx, state.weaponFlags, nullptr, RemoteBounds(state).y, remoteScale);  // 相手のアイテムの光
        DrawTeamOutline(remoteIt->second.animator, worldmtx, state.team, RemoteBounds(state).y, remoteScale);
        Renderer::SetWorldMatrix(&worldmtx);
        remoteIt->second.animator.Draw();
        if (state.isAlive)
        {
            QueueHeldItem(id, worldmtx, state.rotY, state.heldWeapon, state.isGuarding, RemoteBounds(state).y);
        }
    }
}

// 練習モードのダミーを描く(練習モードが入っている時だけ)
void GameScene::DrawPracticeDummy()
{
    // 自分が選んだモデルをそのまま流用し、1色(m_practiceDummyMaterial)で塗って本物のプレイヤーと見分ける
    if (m_practiceModeEnabled)
    {
        // プレイヤーの方を向かせる(モデルの正面は-Z基準のため、"自分から見てダミーへ向かう方向"を基準に計算する)
        Vector3 awayFromPlayer = m_practiceDummyPos - m_player->getSRT().pos;
        float dummyYaw = (awayFromPlayer.LengthSquared() > 0.0001f)
            ? atan2f(awayFromPlayer.x, awayFromPlayer.z)
            : 0.0f;

        SRT dummySrt{};
        dummySrt.pos = m_practiceDummyPos + Vector3(0.0f, ModelCatalog::VisualLiftForModel(GameSession::GetModelId()), 0.0f);  // 下端を同じ高さへそろえる
        dummySrt.rot.y = dummyYaw;
        const float dummyScale = ModelCatalog::ScaleForModel(GameSession::GetModelId());  // ダミーは自分のモデルを流用するので同じスケール
        dummySrt.scale = Vector3(dummyScale, dummyScale, dummyScale);
        Matrix4x4 dummyWorldMtx = dummySrt.GetMatrix();

        Renderer::SetWorldMatrix(&dummyWorldMtx);
        m_dummyAnimator.DrawFlatColor(m_practiceDummyMaterial);
    }
}

// 陣営の色の縁取りや光る縁を出すか(試合・練習の間だけ。ロビーでは出さない)
bool GameScene::CharacterShellsVisible() const
{
    return m_phase == GamePhase::Match || m_phase == GamePhase::Practice;
}

// ---- キャラに重ねる「一回り大きい殻」(縁取り・パリィの光・アイテムの光) ----
// どれも「キャラのモデルを少しだけ大きくして、裏面だけを1色で描く」(インバーテッドハル)。
// 本体を後から重ねると、はみ出した外側だけが縁として残る。
// 大きくする時は、足元ではなく体の真ん中を中心にふくらませないと、殻が上へずれる。
// modelHeight はワールドでの高さ(ScaleForModel を掛けた後)、modelScale は表示の倍率。
// ふくらませるのは倍率を掛ける前のモデルの空間なので、真ん中の高さは「ワールドの高さ ÷ 倍率 ÷ 2」で求める。
// grow=ふくらませる倍率。返すのは殻を描く行列(縁取り・パリィの光・アイテムの光の3つで使う)
Matrix4x4 GameScene::ShellWorld(const Matrix4x4& baseWorld, float modelHeight, float modelScale, float grow)
{
    const float halfH = (modelScale > 0.0001f) ? (modelHeight / modelScale) * 0.5f : modelHeight * 0.5f;  // モデルの空間での体の真ん中の高さ
    return Matrix4x4::CreateTranslation(0.0f, -halfH, 0.0f)  // 真ん中を原点へ
        * Matrix4x4::CreateScale(grow)                        // ふくらませる
        * Matrix4x4::CreateTranslation(0.0f, halfH, 0.0f)     // 元の高さへ戻す
        * baseWorld;                                          // 傾き・伸び縮み込みの行列に重ねる(本体とずれないように)
}

// 光る殻(パリィ・アイテム): 加算合成(色を足して明るくする)で、emission の色の殻を重ねる
void GameScene::DrawGlowShell(CAnimationObject& anim, const Matrix4x4& shellWorld, const Color& emission)
{
    Renderer::SetBlendState(BS_ADDITIVE);
    Renderer::SetCullFrontOutline();  // 裏面だけ + 深度バイアス
    MATERIAL m{};
    m.Emission = emission;
    m.TextureEnable = FALSE;
    m_parryAuraMaterial.SetMaterial(m);
    Matrix4x4 world = shellWorld;  // SetWorldMatrix は const でない行列を受け取るので、写してから渡す
    Renderer::SetWorldMatrix(&world);
    anim.DrawFlatColor(m_parryAuraMaterial);
    Renderer::SetCullMode(D3D11_CULL_BACK);
    Renderer::SetBlendState(BS_ALPHABLEND);
}

// 陣営色アウトライン(インバーテッドハル): 試合・練習中だけ、陣営の色の細い縁取りを付ける。
// 深度バイアスで「モデルと僅かに重なる部分(翼など)」はモデルに負けて隠れ、シルエットの外側だけに
// 陣営色の細い縁取りが残る(バイアス無しだと翼の面に色がめり込んで見える)
void GameScene::DrawTeamOutline(CAnimationObject& anim, const Matrix4x4& baseWorld, int team, float modelHeight, float modelScale)
{
    if (!CharacterShellsVisible()) return;
    CMaterial* mat = (team == static_cast<int>(PlayerTeam::Gun)) ? &m_gunOutlineMaterial
        : (team == static_cast<int>(PlayerTeam::Shield)) ? &m_shieldOutlineMaterial : nullptr;
    if (!mat) return;

    Matrix4x4 shellWorld = ShellWorld(baseWorld, modelHeight, modelScale, m_outlineGrow);  // 輪郭線の太さ(調整値。見た目のプリセットで変わる)
    Renderer::SetCullFrontOutline();  // CULL_FRONT + 深度バイアス
    Renderer::SetWorldMatrix(&shellWorld);
    anim.DrawFlatColor(*mat);
    Renderer::SetCullMode(D3D11_CULL_BACK);
}

// パリィ受付中の縁の光。明るさは ParryAuraIntensity(受付中は最大、受付が終わると少しずつ消える)。
// 脈打たない白金色の薄い縁1枚にする(大きさを脈打たせると回復の演出に見えるので、「構えて光った」見え方にする)
void GameScene::DrawParryAura(CAnimationObject& anim, const Matrix4x4& baseWorld, int playerId, float modelHeight, float modelScale)
{
    const float intensity = ParryAuraIntensity(playerId);
    if (!CharacterShellsVisible() || intensity <= 0.0f) return;

    DrawGlowShell(anim, ShellWorld(baseWorld, modelHeight, modelScale, 1.0f + m_parryAuraGrow),
        Color(1.0f * intensity, 0.92f * intensity, 0.7f * intensity, 1.0f));
}

// アイテムが効いている間の光。アイテムの色の縁を、ゆっくり脈打たせて重ねる(加算合成)。
// 相手のアイテムも状態のビット(weaponFlags)で分かるので、「あいつダンベル持ってる!」が見て分かる。切れる2秒前からは速く点滅する
// remainsは自分の時だけ、種類ごとの残り秒(相手はnullptr)
void GameScene::DrawItemAura(CAnimationObject& anim, const Matrix4x4& baseWorld, int weaponFlags, const float* remains, float modelHeight, float modelScale)
{
    const float time = static_cast<float>(ImGui::GetTime());
    // スターが効いていれば虹色が一番。それ以外は、効いている色を0.8秒ずつ順に出す(アイテムは別の種類と重ねて効くため)
    int kind = -1;
    if (weaponFlags & WeaponFlag::Star)
    {
        kind = static_cast<int>(ItemKind::Star);
    }
    else
    {
        int kinds[4]; int n = 0;  // 効いている種類
        if (weaponFlags & WeaponFlag::Dumbbell)  kinds[n++] = static_cast<int>(ItemKind::Dumbbell);
        if (weaponFlags & WeaponFlag::Jumbo)  kinds[n++] = static_cast<int>(ItemKind::Jumbo);
        if (weaponFlags & WeaponFlag::Sneaker) kinds[n++] = static_cast<int>(ItemKind::Sneaker);
        if (weaponFlags & WeaponFlag::Magnet)  kinds[n++] = static_cast<int>(ItemKind::Magnet);
        if (n > 0) kind = kinds[static_cast<int>(time / 0.8f) % n];
    }
    if (kind < 0) return;
    const float remain = remains ? remains[kind] : -1.0f;
    const bool ending = (remain >= 0.0f && remain < 2.0f);  // 自分の時だけ残り時間が分かる
    const bool star = (kind == static_cast<int>(ItemKind::Star));
    const float pulse = 0.5f + 0.5f * std::sin(time * (ending ? 18.0f : (star ? 12.0f : 5.0f)));  // 脈打ち 0〜1(切れそう・スターは速く)
    const float intensity = star ? (0.8f + 0.2f * pulse) : (0.55f + 0.45f * pulse);  // はっきり見えるように(パリィの光より強め)
    const ImU32 c = ItemColor(kind, 255);
    float r = ((c >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f, g = ((c >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f, b = ((c >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f;  // ImGui の色(0〜255)を 0〜1 の赤・緑・青へ
    if (star)
    {
        // スターは虹色にくるくる変わる(無敵だと一目で分かるように)。色相を 1秒に 1.5周回し、6つの区間ごとに赤・緑・青を決める
        const float h = std::fmod(time * 1.5f, 1.0f) * 6.0f;  // 色相(0〜6)
        const float x = 1.0f - std::fabs(std::fmod(h, 2.0f) - 1.0f);
        const int seg = static_cast<int>(h);
        r = (seg == 0 || seg == 5) ? 1.0f : (seg == 1 || seg == 4) ? x : 0.0f;
        g = (seg == 1 || seg == 2) ? 1.0f : (seg == 0 || seg == 3) ? x : 0.0f;
        b = (seg == 3 || seg == 4) ? 1.0f : (seg == 2 || seg == 5) ? x : 0.0f;
    }

    DrawGlowShell(anim, ShellWorld(baseWorld, modelHeight, modelScale, 1.08f + 0.03f * pulse),  // パリィの光より一回り外
        Color(r * intensity, g * intensity, b * intensity, 1.0f));
}

// 手に持った銃・盾(QueueHeldItem で積んだ物)を描く。スキン無しのモデルなので、キャラを描き終えてシェーダーを戻してからまとめて描く
void GameScene::DrawHeldItems()
{
    HeldItemView::Init();  // 銃・盾のモデルを用意する(用意済みなら何もしない)
    for (const auto& h : m_heldItemDraws)
    {
        Renderer::SetDither(h.dither);  // 自分の持ち物は、体と同じだけ透かす
        HeldItemView::Draw(h.kind == 1 ? HeldItemView::Kind::Shield : HeldItemView::Kind::Gun, h.hand, h.forward, h.height);
        if (h.kind == 1 && h.glow > 0.02f)
        {
            // ガード中の盾の光るふち(構える途中の割合だけ太く)
            HeldItemView::DrawGlow(HeldItemView::Kind::Shield, h.hand, h.forward, h.height, 0.0f, m_shieldGlowMaterial, 1.0f + 0.12f * h.glow);
        }
    }
    Renderer::SetDither(0.0f);
}

// F2: 当たり判定の箱をワイヤーフレームで重ねる(地面・壁と、自分・相手の体と頭)
void GameScene::DrawCollisionBoxes()
{
    if (m_showCollisionBoxes)
    {
        Renderer::SetFillMode(D3D11_FILL_WIREFRAME);

        m_arena.DrawCollisionBoxes();  // 地面・壁・遮蔽物の箱(見た目と同じ箱をArenaViewが持っている)

        // 体の当たり判定(弾の当たりの体の箱・頭の箱)を、足元・向き・大きさの倍率から描く
        auto drawBody = [this](const Vector3& foot, float rotY, float scale, const std::string& modelId)
            {
                // 壁とぶつける頭の箱(モデルを測った実際の形)
                {
                    Vector3 local, size;
                    if (WallHeadShape(modelId, 1.0f, local, size))
                    {
                        SRT srt{};
                        srt.pos = foot + Vector3::TransformNormal(local * scale, Matrix4x4::CreateRotationY(rotY));
                        srt.rot.y = rotY;
                        srt.scale = Vector3(scale, scale, scale);
                        Matrix4x4 mtx = srt.GetMatrix();
                        Renderer::SetWorldMatrix(&mtx);
                        GetCollisionBoxVisual("#wallhead|" + modelId)->Draw();
                    }
                }
                BalanceConfig::BodyBox boxes[2];
                BalanceConfig::BodyBoxes(boxes, scale);
                for (int part = 0; part < 2; part++)
                {
                    SRT srt{};
                    srt.pos = foot + Vector3(0.0f, boxes[part].centerY, 0.0f);
                    srt.rot.y = rotY;  // OBBなので回転も反映する
                    srt.scale = Vector3(scale, scale, scale);  // 箱は倍率1の大きさで作ってあるので、ジャンボの間は広げる
                    Matrix4x4 mtx = srt.GetMatrix();
                    Renderer::SetWorldMatrix(&mtx);
                    GetCollisionBoxVisual(part == 0 ? "#body" : "#head")->Draw();
                }
            };
        drawBody(m_player->getSRT().pos, m_player->getSRT().rot.y, g_selfBodyScale, GameSession::GetModelId());

        // 相手の当たり判定も重ねて表示する(弾の当たりと同じ位置・大きさで、当たる所を確かめられるように)
        for (const auto& [id, state] : RemotePlayers())
        {
            if (state.team == static_cast<int>(PlayerTeam::Neutral) || !state.isAlive)
            {
                continue;  // 観戦・落ちている人は当たり判定の対象外(弾の当たり BulletHitsRemotePlayers と同じ条件)
            }
            drawBody(Vector3(state.posX, state.posY, state.posZ), state.rotY, RemoteBodyScale(state), ExtractModelId(state.modelId, sizeof(state.modelId)));
        }

        Renderer::SetFillMode(D3D11_FILL_SOLID);  // 通常描画に戻す
    }
}

// パーティクル(パリィや撃ち落としの火花・突進とダッシュの土煙・切断の時のはじけ)を1粒ずつ、その色で描く。加算合成で描画する(発光っぽく見せるため)
void GameScene::DrawParticles()
{
    if (!m_particles.empty())
    {
        Renderer::SetBlendState(BS_ADDITIVE);

        for (const auto& particle : m_particles)
        {
            MATERIAL mtrl{};
            mtrl.Diffuse = particle.GetColor();
            mtrl.Ambient = particle.GetColor();
            mtrl.TextureEnable = FALSE;
            m_particleMaterial.SetMaterial(mtrl);

            SRT srt{};
            srt.pos = particle.GetPosition();
            Matrix4x4 worldmtx = srt.GetMatrix();
            Renderer::SetWorldMatrix(&worldmtx);
            m_particleRenderer->Draw();
        }

        Renderer::SetBlendState(BS_ALPHABLEND);  // 通常描画用のブレンドに戻す
    }
}

// 飛んでいる弾を、つやとしっぽの付いた飴玉の形で描く(BulletLook。大きさは当たりの半径と同じ)
void GameScene::DrawBullets()
{
    if (!m_bullets.empty())
    {
        const Vector3 cameraPos = m_camera.GetPosition();  // つやをカメラ側に乗せる
        for (const auto& bullet : m_bullets)
        {
            BulletLook::Kind kind = BulletLook::Kind::Normal;  // 種類で飴の色を変える
            if (bullet.isReflectedHoming) kind = BulletLook::Kind::Reflected;
            else if (bullet.kind == static_cast<int>(Player::ShotKind::Charged)) kind = BulletLook::Kind::Charged;
            else if (bullet.kind == static_cast<int>(Player::ShotKind::Arc)) kind = BulletLook::Kind::Arc;
            BulletLook::Draw(bullet.position, bullet.velocity, BulletRadius(bullet), kind, cameraPos, bullet.age);
        }
    }
}

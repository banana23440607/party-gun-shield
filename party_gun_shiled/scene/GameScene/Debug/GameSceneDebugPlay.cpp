// GameSceneの部品(F1): 遊びを確かめるタブ。カメラ・当たり判定・弾の見た目・練習ダミー・手応え・アニメーション
// F1 の「Debug Tools」の中身は、このフォルダ(scene/GameScene/Debug)の6つのファイルに、タブの種類ごとに分けてある。
// どの関数もタブが開いている間、毎フレーム呼ばれ、中身だけを描く(ImGui::Begin/Endは呼ばない)。登録は GameScene::init() の DebugUI::RegisterDebugFunction
#include "../GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include <assimp/anim.h>  // クリップの中身(aiAnimation の名前・長さ)
#include "../../../system/GameSystems/meshmanager.h"   // 読み込んだメッシュとシェーダーの置き場(MeshManager / ShaderManager)

using namespace GameSceneHelpers;

// カメラのタブ: マウスの感度・反転・カメラの距離・壁をよける動き・上下の向きの制限・体の向きをその場で調整する
void GameScene::DebugTabCamera()
{
    // マウス感度をリアルタイム調整して手触りを確認する
    float sensitivity = m_humanController->GetMouseSensitivity();
    if (ImGui::SliderFloat("Mouse Sensitivity", &sensitivity, 0.0005f, 0.01f, "%.4f"))
    {
        m_humanController->SetMouseSensitivity(sensitivity);
    }

    // マウスの反転設定(左右・上下)をリアルタイムで切り替える
    bool invertX = m_humanController->IsInvertX();
    if (ImGui::Checkbox("Invert Horizontal (X)", &invertX))
    {
        m_humanController->SetInvertX(invertX);
    }
    bool invertY = m_humanController->IsInvertY();
    if (ImGui::Checkbox("Invert Vertical (Y)", &invertY))
    {
        m_humanController->SetInvertY(invertY);
    }

    // カメラの距離・高さをリアルタイム調整して手触りを確認する
    ImGui::SliderFloat("Camera Distance", &m_cameraDistance, 2.0f, 15.0f);
    ImGui::SliderFloat("Camera Height", &m_cameraHeight, 0.0f, 5.0f);
    ImGui::SliderFloat("Camera Wall Margin", &m_cameraWallMargin, 0.05f, 1.0f, "%.2f m");
    ImGui::SliderFloat("Camera Return Speed", &m_cameraReturnSpeed, 0.5f, 20.0f, "%.1f");
    ImGui::SliderFloat("Camera Pull-in Time", &m_cameraPullInTime, 0.01f, 0.3f, "%.2f s");    // 壁に当たった時に、カメラが寄り切るまでの秒
    ImGui::SliderFloat("Camera Return Delay", &m_cameraReturnDelay, 0.0f, 1.0f, "%.2f s");   // 壁が外れてから戻り始めるまで
    ImGui::TextDisabled("  (壁が外れた後に元の距離へ戻る速さ。大きいほど速く戻る)");
    ImGui::SliderFloat("Pitch Limit Down", &m_pitchLimitDownDeg, 0.0f, 80.0f, "%.0f deg");
    ImGui::SliderFloat("Pitch Limit Up", &m_pitchLimitUpDeg, 0.0f, 60.0f, "%.0f deg");
    ImGui::TextDisabled("  (見下ろし/見上げの上限。見下ろしすぎると壁越しに隣のレーンが、見上げすぎると地面の下が映る)");
    // 三人称の時の体の向き(ガード中・撃つ時は常にカメラの方向)
    {
        const char* items[] = { "常にカメラの方向", "移動中は進む方向、止まるとカメラの方向", "移動中は進む方向、止まると維持(既定)" };
        int facing = static_cast<int>(m_bodyFacing);
        ImGui::SetNextItemWidth(320.0f);
        if (ImGui::Combo("Body Facing", &facing, items, IM_ARRAYSIZE(items)))
        {
            m_bodyFacing = static_cast<Player::BodyFacing>(facing);
        }
        ImGui::TextDisabled("  (三人称の時の体の向き。ガード中・撃つ時は常にカメラの方向を向く)");
    }
    ImGui::SliderFloat("Hide Self Within", &m_cameraHideSelfDistance, 0.0f, 3.0f, "%.2f m");
    ImGui::TextDisabled("  (カメラが自分の体からこの距離以内に寄ったら自分を隠す。今: %.2f m%s)",
        m_cameraToSelfDistance, m_selfModelHidden ? " / 非表示中" : "");

    ImGui::Text("Yaw: %.1f deg / Pitch: %.1f deg",
        DirectX::XMConvertToDegrees(m_player->GetYaw()),
        DirectX::XMConvertToDegrees(m_player->GetPitch()));
}

// 当たり判定のタブ: 当たり判定の箱の表示切替・今触れている物・ほかの人の受信状況と補間の効き方・自分のふっとび%と盾の状態
void GameScene::DebugTabCollision()
{
    // 当たり判定箱のワイヤーフレーム表示切り替え
    ImGui::Checkbox("Show Collision Boxes", &m_showCollisionBoxes);

    // 今フレーム当たっているオブジェクトを名前で列挙表示
    if (m_collidingNames.empty())
    {
        ImGui::Text("Collision: none");
    }
    else
    {
        for (const auto& name : m_collidingNames)
        {
            ImGui::Text("%sとHIT", name.c_str());
        }
    }

    // 受信できている相手の人数・生データを表示する(相手が描かれない時に、届いていないのか描いていないのかを切り分けるため)
    {
        const auto& remotePlayersDebug = RemotePlayers();
        ImGui::Text("Remote Players: %d", (int)remotePlayersDebug.size());
        for (const auto& [id, state] : remotePlayersDebug)
        {
            ImGui::Text("  id=%d team=%d alive=%d pos=(%.1f,%.1f,%.1f)",
                id, state.team, state.isAlive ? 1 : 0, state.posX, state.posY, state.posZ);
        }

        // 補間の遅れが実際に効いているかを数値で確かめるための表示。
        // 「補間後(描画・判定に使っている位置)」と「受信した中で一番新しい生の位置」を並べて、
        // その差(m)を出す。相手が動いていれば、interpolationDelayMsを上げるほどこの差が開く
        auto remotePlayersRaw = m_network.GetLatestRawRemotePlayers(m_myPlayerId);
        ImGui::Spacing();
        ImGui::Text("-- 補間遅延バッファの効果(delayMs=%.0f) --", BalanceConfig::interpolationDelayMs);
        for (const auto& [id, interp] : remotePlayersDebug)
        {
            auto rawIt = remotePlayersRaw.find(id);
            if (rawIt == remotePlayersRaw.end()) continue;
            const PlayerState& raw = rawIt->second;
            const float gap = Vector3(interp.posX - raw.posX, interp.posY - raw.posY, interp.posZ - raw.posZ).Length();
            ImGui::Text("  id=%d 補間後=(%.2f,%.2f) 生の最新=(%.2f,%.2f) 差=%.2fm",
                id, interp.posX, interp.posZ, raw.posX, raw.posZ, gap);
        }
    }

    // 自分の弾が何かに当たった数(累計)と、最後に当たった物・結果を表示する
    ImGui::Text("Bullet Hits: %d", m_bulletHitCount);
    if (!m_lastBulletHitName.empty())
    {
        ImGui::Text("Last Bullet Hit: %sとHIT (%s)", m_lastBulletHitName.c_str(), m_lastBulletOutcome.c_str());
    }

    // ふっとび%・吹っ飛び中か・目を回している残り秒・復活までの秒を表示する(観戦の人は当たらないので出さない)
    if (m_player->GetTeam() != PlayerTeam::Neutral)
    {
        ImGui::Text("ふっとび: %.0f%%  吹っ飛び中: %s  目回し: %.2f秒", m_player->GetKnockPct(), m_player->IsFlying() ? "はい" : "いいえ", m_player->GetDizzyRemaining());
        if (!m_player->IsAlive())
        {
            ImGui::Text("撃破された！ 復活まで: %.1f秒", m_player->GetRespawnTimeRemaining());
        }
    }

    // 自分が盾の陣営なら、ガード中か・盾の耐久・壊れているか・パリィできる間かを表示する
    if (m_player->GetTeam() == PlayerTeam::Shield)
    {
        ImGui::Text("ガード中: %s", m_player->IsGuarding() ? "はい" : "いいえ");
        ImGui::Text("耐久値: %.0f", m_player->GetShieldDurability());
        ImGui::Text("盾破壊中: %s", m_player->IsShieldBroken() ? "はい" : "いいえ");
        ImGui::Text("パリィチェック: %s", m_player->IsParryWindow() ? "はい" : "いいえ");
    }
}

// 弾の見た目のタブ: 弾の大きさ・色をその場で調整する。銃の陣営の時だけ操作できる
void GameScene::DebugTabBulletLook()
{
    if (m_player->GetTeam() != PlayerTeam::Gun)
    {
        ImGui::TextDisabled("銃の陣営の時だけ調整できます");
        return;
    }

    // 大きさは球メッシュの頂点の位置そのものに入っているため、変えた時はメッシュとGPUのバッファを作り直す(球の分割は縦横8)
    if (ImGui::SliderFloat("Bullet Size", &m_bulletRadius, 0.05f, 1.0f))
    {
        m_bulletMesh->Init(m_bulletRadius, Color(1.0f, 1.0f, 1.0f, 1.0f), 8, 8);
        m_bulletRenderer->Init(*m_bulletMesh);
    }

    // 色はマテリアルの定数バッファを差し替えるだけなので、メッシュの再生成は不要
    float bulletColor[3] = { m_bulletColor.x, m_bulletColor.y, m_bulletColor.z };
    if (ImGui::ColorEdit3("Bullet Color", bulletColor))
    {
        m_bulletColor = Vector3(bulletColor[0], bulletColor[1], bulletColor[2]);

        MATERIAL mtrl{};
        mtrl.Diffuse = Color(m_bulletColor.x, m_bulletColor.y, m_bulletColor.z, 1.0f);
        mtrl.Ambient = mtrl.Diffuse;  // 環境光も同じ色にして、光の当たらない側も暗くならないようにする
        mtrl.TextureEnable = FALSE;
        m_bulletMaterial.Create(mtrl);
    }
}


// 練習ダミーのタブ(ガードを確かめる用)。相手がいなくても、決まった位置のダミーが一定の間隔で自分に撃ってくるので、
// このexe1台だけでパリィ/ブロックのタイミングを試せる
void GameScene::DebugTabPracticeDummy()
{
    // 観戦の人には弾が当たらないので、ガードを試せない
    if (m_player->GetTeam() == PlayerTeam::Neutral)
    {
        ImGui::TextDisabled("銃の陣営・盾の陣営の時だけ使えます");
        return;
    }

    ImGui::TextWrapped("相手が居なくても1人でガード判定を試せる練習モード。ONにすると今いる場所の少し前にダミーが固定され、一定間隔で自分に撃ってくる。");

    bool enabled = m_practiceModeEnabled;
    if (ImGui::Checkbox("Practice Mode (Dummy Auto-Fire)", &enabled))
    {
        m_practiceModeEnabled = enabled;
        if (enabled)
        {
            // 入れた瞬間に、今向いている方向の8m前をダミーの位置に決める(足元の位置。プレイヤーの座標と同じ扱い)
            Matrix4x4 rot = Matrix4x4::CreateFromYawPitchRoll(m_player->GetYaw(), 0.0f, 0.0f);
            Vector3 forward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), rot);
            // 前方8mの間に壁があれば、壁の手前(ダミーの体が埋まらない距離)に置く。
            // 調べる線は足元から1m上を通す。t は線のどこで壁に当たったかの割合(当たらなければ1)
            const Vector3 eye = m_player->getSRT().pos + Vector3(0.0f, 1.0f, 0.0f);
            constexpr float kDummyWallMargin = 1.0f;  // 壁から離す距離(m)
            const float t = MapLayout::FirstHitFraction(eye, eye + forward * 8.0f, kDummyWallMargin);
            m_practiceDummyPos = m_player->getSRT().pos + forward * (8.0f * t);
            m_practiceFireTimer = 1.0f;  // 入れた直後は1秒待ってから最初の一発を撃つ
        }
    }

    if (m_practiceModeEnabled)
    {
        ImGui::SliderFloat("Dummy Fire Rate (interval sec)", &m_practiceFireInterval, 0.2f, 5.0f);
        ImGui::Text("ダミー位置: (%.1f, %.1f, %.1f)", m_practiceDummyPos.x, m_practiceDummyPos.y, m_practiceDummyPos.z);
        ImGui::Text("次の発射まで: %.1f秒", m_practiceFireTimer);
        // どちらの陣営も盾を持ってブロックできる。パリィだけは盾の陣営の得意技(CanParry)
        if (m_player->CanParry())
        {
            ImGui::TextColored(ImVec4(0.7f, 0.9f, 1.0f, 1.0f), "盾(2キー)を持って左クリック長押しでブロック。弾が来る直前にガードを出すとパリィ");
        }
        else
        {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.4f, 1.0f), "盾(2キー)を持って左クリック長押しでブロック(パリィは盾の陣営だけ)");
        }
    }
}


// 手応えのタブ: 攻防の手応え(画面の揺れ・反動・ヒットマーカー・火花・パリィの一時停止)の強さを実機で調整し、ボタンで試す
void GameScene::DebugTabFeel()
{
    ImGui::SeparatorText("盾の陣営(ブロック/パリィした時)");
    ImGui::SliderFloat("Block Shake", &m_blockShakeDeg, 0.0f, 5.0f, "%.2f deg");
    ImGui::SliderFloat("Parry Shake", &m_parryShakeDeg, 0.0f, 5.0f, "%.2f deg");
    ImGui::SliderFloat("Shake Duration", &m_shakeDuration, 0.05f, 1.0f, "%.2f sec");
    ImGui::SliderInt("Spark Count", &m_sparkCount, 0, 60);
    ImGui::SliderFloat("Shield Raise Speed", &m_shieldRaiseSpeed, 2.0f, 40.0f, "%.1f");
    ImGui::TextDisabled("  (画面下の盾がガードでせり上がる/下がる速さ)");
    ImGui::SliderFloat("Parry Rim Linger", &m_parryAuraLinger, 0.0f, 1.0f, "%.2f sec");
    ImGui::TextDisabled("  (パリィ受付中のキャラの白金色の縁が、受付が終わってから消えるまでの時間)");
    ImGui::SliderFloat("Parry Rim Size", &m_parryAuraGrow, 0.0f, 0.15f, "%.3f");
    ImGui::SliderFloat("Parry Hit Stop", &m_parryHitStop, 0.0f, 0.4f, "%.2f sec");
    ImGui::TextDisabled("  (パリィが決まった瞬間に、パリィした本人の画面のゲームの進みを止める長さ)");
    if (ImGui::Button("ブロックを試す")) OnGuardImpact(false);
    ImGui::SameLine();
    if (ImGui::Button("パリィを試す")) OnGuardImpact(true);

    ImGui::SeparatorText("銃の陣営(撃った時・当たった時)");
    ImGui::SliderFloat("Recoil", &m_recoilDeg, 0.0f, 5.0f, "%.2f deg");
    ImGui::SliderFloat("Recoil Recover Speed", &m_recoilRecoverSpeed, 1.0f, 40.0f, "%.1f");
    ImGui::SliderFloat("Hit Marker Duration", &m_hitMarkerDuration, 0.05f, 1.0f, "%.2f sec");
    if (ImGui::Button("被弾させた")) OnMyBulletResult("Hit");
    ImGui::SameLine();
    if (ImGui::Button("ブロックされた")) OnMyBulletResult("Block");
    ImGui::SameLine();
    if (ImGui::Button("パリィされた")) OnMyBulletResult("Parry");
    ImGui::TextDisabled("(一人称の盾・ヒットマーカーの表示と大きさは「HUD」タブ)");
}


// アニメーションのタブ: 自分のモデルのクリップの一覧。チェックを入れている間、そのクリップを流し続ける
// (選んだ番号 m_animTestSelectedIndex は、PickEventAnim が自分のクリップを選ぶ時に優先する)
void GameScene::DebugTabAnimation()
{
    // 自分が選んだモデルのアニメーション一覧を使う。クリップの切り替えは、アニメーター(CAnimationObject)ではなく
    // それが参照している元のメッシュ(CAnimationMeshBlender、MeshManagerが持ち、同じモデルの人で共有)に対して行う
    const std::string myModelId = GameSession::GetModelId();
    std::vector<aiAnimation*>& animations = m_myModelAnimations;
    auto* animMesh = MeshManager::getMesh<CAnimationMeshBlender>(myModelId);
    if (!animMesh)
    {
        // ふつうは起きない(init()で読み込み済み)が、モデルを変えた直後などでまだ読み込んでいなければ何も出さない
        ImGui::Text("モデル未読み込み: %s", myModelId.c_str());
        return;
    }

    ImGui::Text("%s : %d 種類", myModelId.c_str(), (int)animations.size());

    // 描く時の大きさの倍率はModelCatalog::ScaleForModelが持つ(モデルごと)。ここで動かすと実行中だけ上書きされ、
    // 良い値が見つかったらModelCatalog.cppのカテゴリごとの既定値・モデルごとの分岐へ手で書き写す
#ifdef _DEBUG
    // (自分のモデルだけ大きさを変えると自分の画面の見通しが良くなって有利なので、配る Release ビルドでは出さない)
    float modelScale = ModelCatalog::ScaleForModel(myModelId);
    if (ImGui::SliderFloat("Model Scale", &modelScale, 0.001f, 3.0f, "%.4f"))
    {
        ModelCatalog::SetRuntimeScaleOverride(myModelId, modelScale);
    }
#endif

    // 撃破のモーションなど、最後の姿勢を確かめたい1回きりのアニメーションはOFFにする
    // (既定はONでくり返し流す。切り替えたら流しているモーションへすぐ効かせる)
    if (ImGui::Checkbox("ループ再生", &m_animTestLoop))
    {
        if (m_animTestSelectedIndex >= 0)
        {
            animMesh->SetCurrentAnimation(animations[m_animTestSelectedIndex], m_animTestLoop);
        }
    }

    // デバッグ用: 描く時に使う大きさと行列をそのまま表示する(大きさの倍率が本当に効いているか確かめるため)
    {
        const float modelScale = ModelCatalog::ScaleForModel(myModelId);  // (上のスライダーは Debug ビルドだけにあるので、ここで読み直す)
        SRT debugSrt = m_player->getSRT();
        debugSrt.scale = Vector3(modelScale, modelScale, modelScale);
        Matrix4x4 debugWorldMtx = debugSrt.GetMatrix();
        ImGui::Text("DEBUG scale=%.5f playerPos=(%.2f,%.2f,%.2f)", modelScale, debugSrt.pos.x, debugSrt.pos.y, debugSrt.pos.z);
        ImGui::Text("DEBUG worldMtx row0=(%.4f,%.4f,%.4f,%.4f)", debugWorldMtx._11, debugWorldMtx._12, debugWorldMtx._13, debugWorldMtx._14);
        ImGui::Text("DEBUG worldMtx row1=(%.4f,%.4f,%.4f,%.4f)", debugWorldMtx._21, debugWorldMtx._22, debugWorldMtx._23, debugWorldMtx._24);
    }

    for (int i = 0; i < (int)animations.size(); i++)
    {
        bool checked = (m_animTestSelectedIndex == i);
        std::string label = std::string(animations[i]->mName.C_Str()) + "##anim" + std::to_string(i);

        if (ImGui::Checkbox(label.c_str(), &checked))
        {
            if (checked)
            {
                // 他のチェックが入っていても1つに絞る(同時に複数のモーションは再生できないため)
                m_animTestSelectedIndex = i;
                animMesh->SetCurrentAnimation(animations[i], m_animTestLoop);
            }
            else if (m_animTestSelectedIndex == i)
            {
                m_animTestSelectedIndex = -1;  // チェックを外したら、いつものクリップ選びに戻す
                animMesh->SetCurrentAnimation(nullptr);  // アニメーションを解除し、基準姿勢(バインドポーズ)に戻す
            }
        }
    }
}



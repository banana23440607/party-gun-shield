#include <cstdio>
#include <filesystem>
#include <fstream>
#include "ModelViewerScene.h"
#include "../system/Animation/AnimClipFinder.h"
#include <assimp/anim.h>  // クリップの中身(aiAnimation の名前・長さ)
#include "../system/SceneCore/SceneClassFactory.h"
#include "../system/SceneCore/scenemanager.h"
#include "../system/UI/DebugUI.h"
#include "../system/Input/Inputmanager.h"
#include "../system/Input/CDirectInput.h"
#include "../system/GameSystems/meshmanager.h"
#include "../system/Rendering/CShader.h"
#include "../system/Rendering/renderer.h"
#include "../system/GameSystems/ModelCatalog.h"
#include "../../shared/BalanceConfig.h"
#include "../Application.h"

namespace fs = std::filesystem;

namespace
{
    // モンスターパックの置き場所(Quaternius "Ultimate Monsters"、CC0。同梱のLicense.txt参照)
    constexpr const char* kPoolRoot = "Assets/models/monster_pool";
    const char* kCategories[] = { "Big", "Blob", "Flying" };

    constexpr float kMoveSpeed = 6.0f;           // フリーカメラの移動速度(m/秒)
    constexpr float kMouseSensitivity = 0.003f;  // 右ドラッグ時の視点回転感度
    constexpr float kFavoriteSpacing = 3.0f;     // お気に入り一覧表示時の横並び間隔(m)
    constexpr float kPitchLimit = 1.5f;          // 視点の上下限(ラジアン。真上/真下手前で止める)
}

void ModelViewerScene::init()
{
    printf("[ModelViewerScene] init : モデル確認用の一時シーン(ESCでタイトルへ戻る)\n");

    m_camera.Init();
    m_camera.SetUP(Vector3(0.0f, 1.0f, 0.0f));

    // ボーンで動くモデル用のシェーダー(ボーンの行列で頂点を動かす toonSkinVS.hlsl)を、まだ無ければ登録する。
    // GameSceneの"Shader3D"はスキニング無しの物(地面・弾など用)なので、別の名前"Shader3DSkin"で持つ(GameScene が先に作っていれば、それを使う)
    if (!ShaderManager::Get<CShader>("Shader3DSkin"))
    {
        auto shader = std::make_unique<CShader>();
        shader->Create("shader/toonSkinVS.hlsl", "shader/toonPS.hlsl");  // トゥーン調
        ShaderManager::Register<CShader>("Shader3DSkin", std::move(shader));
    }

    ScanModelList();
    LoadFavorites();

    m_debugFunctionId = DebugUI::RegisterDebugFunction("モデルビューア", [this]() { DrawGui(); });
}

// monster_pool配下の3カテゴリ(Big/Blob/Flying)を走査してファイル一覧だけ集める(まだfbxは読まない)
void ModelViewerScene::ScanModelList()
{
    for (const char* category : kCategories)
    {
        ScanCategory(category);
    }
    printf("[ModelViewerScene] %zu体のモデルを検出しました(表示時に順次読み込みます)\n", m_monsters.size());
}

void ModelViewerScene::ScanCategory(const std::string& category)
{
    std::string folder = std::string(kPoolRoot) + "/" + category + "/FBX";

    if (!fs::exists(folder))
    {
        printf("[ModelViewerScene] フォルダが見つかりません: %s\n", folder.c_str());
        return;
    }

    for (const auto& dirEntry : fs::directory_iterator(folder))
    {
        if (!dirEntry.is_regular_file()) continue;
        if (dirEntry.path().extension() != ".fbx") continue;

        MonsterEntry m;
        m.displayName = dirEntry.path().stem().generic_string();  // 拡張子抜きのファイル名
        m.category = category;
        m.filePath = dirEntry.path().generic_string();            // 既存コードの慣例に合わせスラッシュ区切りにする
        // mesh/animObjはここでは作らない(EnsureLoaded()で実際に表示される時に初めて読み込む)

        m_monsters.push_back(std::move(m));
    }
}

// entry.meshがまだ無ければ、この時点で実際にfbxを読み込む(遅延ロード本体)。
// 50体を起動時に一括ロードすると1体あたり1〜2秒×50で数十秒フリーズしていたため、
// 表示が必要になった瞬間にだけ読み込む方式にした(読み込み済みのものは再読み込みしない)
void ModelViewerScene::EnsureLoaded(MonsterEntry& entry)
{
    if (entry.mesh) return;  // 読み込み済み

    // 原因調査用: どのファイルの読み込み中に問題が起きたか特定できるよう、開始時点でログを出す
    printf("[ModelViewerScene] 読込開始: [%s] %s\n", entry.category.c_str(), entry.displayName.c_str());
    fflush(stdout);

    std::string folder = std::string(kPoolRoot) + "/" + entry.category + "/FBX";

    entry.mesh = std::make_unique<CAnimationMeshBlender>();
    if (!entry.mesh->Load(entry.filePath, folder))
    {
        // 読めなかった。mesh は残して読み直さないようにし、animObj を作らない(下の UpdateAndDrawMonster が飛ばす)
        printf("[ModelViewerScene] 読み込み失敗: %s\n", entry.filePath.c_str());
        return;
    }

    entry.animObj = std::make_unique<CAnimationObject>();
    entry.animObj->Init();
    entry.animObj->SetAnimationMesh(entry.mesh.get());

    const auto& animations = entry.mesh->GetAnimations();
    if (!animations.empty())
    {
        // 先頭クリップだと Flying カテゴリでは Death(倒れた姿)になってしまうため、
        // ファジーマッチで待機モーションを選んでプレビューする(見比べやすいように)
        aiAnimation* previewAnim = AnimClipFinder::FindIdle(entry.mesh.get());
        if (!previewAnim) previewAnim = animations[0];
        entry.mesh->SetCurrentAnimation(previewAnim);
        entry.hasAnimation = true;
        entry.ticksPerSecond = (previewAnim->mTicksPerSecond > 0.0) ?
            static_cast<float>(previewAnim->mTicksPerSecond) : 30.0f;
    }
    else
    {
        entry.hasAnimation = false;
        printf("[ModelViewerScene] %s にはアニメーションが1つもありません\n", entry.displayName.c_str());
    }

    printf("[ModelViewerScene] 読込完了: [%s] %s\n", entry.category.c_str(), entry.displayName.c_str());
    fflush(stdout);
}

void ModelViewerScene::update(uint64_t delta)
{
    float deltaSeconds = static_cast<float>(delta) / 1000000.0f;  // マイクロ秒→秒

    UpdateFreeCamera(deltaSeconds);

#ifdef _DEBUG
    // このシーンへ来る専用の導線がまだ無いため、抜けるためのショートカットだけ用意しておく
    if (CInputManager::GetInstance().IsKeyTriggered(DIK_ESCAPE))
    {
        SceneManager::SetCurrentScene("TitleScene");  // 呼んだ瞬間にthisが破棄されるため、これが最後の一文であること
    }
#endif
}

// WASD+右ドラッグの簡易フリーカメラ(左クリックはGUI操作に譲るため、視点回転には使わない)
void ModelViewerScene::UpdateFreeCamera(float deltaSeconds)
{
    auto& input = CInputManager::GetInstance();

    if (input.IsMousePressed(CInputManager::MOUSE_RIGHT))
    {
        m_camYaw += static_cast<float>(input.GetMouseDeltaX()) * kMouseSensitivity;
        m_camPitch -= static_cast<float>(input.GetMouseDeltaY()) * kMouseSensitivity;

        if (m_camPitch > kPitchLimit) m_camPitch = kPitchLimit;
        if (m_camPitch < -kPitchLimit) m_camPitch = -kPitchLimit;
    }

    // yaw/pitchから前方・右方向ベクトルを作る
    Vector3 forward(
        cosf(m_camPitch) * sinf(m_camYaw),
        sinf(m_camPitch),
        cosf(m_camPitch) * cosf(m_camYaw));
    Vector3 right(cosf(m_camYaw), 0.0f, -sinf(m_camYaw));

    Vector3 moveDir{};
    if (input.IsKeyPressed(DIK_W)) moveDir += forward;
    if (input.IsKeyPressed(DIK_S)) moveDir -= forward;
    if (input.IsKeyPressed(DIK_D)) moveDir += right;
    if (input.IsKeyPressed(DIK_A)) moveDir -= right;
    if (input.IsKeyPressed(DIK_E)) moveDir += Vector3(0.0f, 1.0f, 0.0f);  // 上昇
    if (input.IsKeyPressed(DIK_Q)) moveDir -= Vector3(0.0f, 1.0f, 0.0f);  // 下降

    if (moveDir.LengthSquared() > 0.0001f)
    {
        moveDir.Normalize();
        m_camPos += moveDir * kMoveSpeed * deltaSeconds;
    }

    m_camera.SetPosition(m_camPos);
    m_camera.SetLookat(m_camPos + forward);
}

void ModelViewerScene::draw(uint64_t delta)
{
    m_camera.Draw();  // カメラのビュー・投影行列をGPUへ反映

    if (m_monsters.empty()) return;

    ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();

    float deltaSeconds = static_cast<float>(delta) / 1000000.0f;

    if (!m_favoritesMode)
    {
        // 通常モード: 現在選んでいる1体だけを原点に表示
        UpdateAndDrawMonster(m_monsters[m_currentIndex], Vector3(0.0f, 0.0f, 0.0f), deltaSeconds);
    }
    else
    {
        // お気に入りモード: お気に入り登録した全モデルを横一列に並べて表示
        std::vector<MonsterEntry*> favorites;
        for (auto& m : m_monsters)
        {
            if (m.favorite) favorites.push_back(&m);
        }

        float startX = -(static_cast<float>(favorites.size()) - 1) * kFavoriteSpacing * 0.5f;
        for (size_t i = 0; i < favorites.size(); i++)
        {
            Vector3 pos(startX + static_cast<float>(i) * kFavoriteSpacing, 0.0f, 0.0f);
            UpdateAndDrawMonster(*favorites[i], pos, deltaSeconds);
        }
    }
}

// 1体分の(必要なら読み込み→)更新+描画(ワールド位置を指定できる。お気に入り一覧の横並び表示にも使う)
void ModelViewerScene::UpdateAndDrawMonster(MonsterEntry& entry, const Vector3& position, float deltaSeconds)
{
    EnsureLoaded(entry);  // 初めて表示される時はここで読み込む(2回目以降は何もしない)
    if (!entry.animObj) return;  // 読めなかったモデルは描かない

    if (entry.hasAnimation)
    {
        // BuildLocalPoseMap()側がフレーム番号をキー配列の添字としてそのまま使う簡易実装のため、
        // 経過秒数をそのまま渡すと極端なスローモーションになる。ticksPerSecond倍してキー単位に変換する
        entry.animObj->Update(deltaSeconds * entry.ticksPerSecond);
    }

    Matrix4x4 world = Matrix4x4::CreateTranslation(position);
    Renderer::SetWorldMatrix(&world);

    entry.animObj->Draw();
}

void ModelViewerScene::DrawGui()
{
    ImGui::TextDisabled("移動:WASD  上下:Q/E  視点:右ドラッグ  戻る:ESC");
    ImGui::Separator();

    ImGui::Checkbox("お気に入りだけ並べて表示", &m_favoritesMode);
    ImGui::Separator();

    if (m_monsters.empty())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "モデルが1つも見つかっていません(Assets/models/monster_poolを確認)");
        return;
    }

    if (!m_favoritesMode)
    {
        MonsterEntry& current = m_monsters[m_currentIndex];
        int total = static_cast<int>(m_monsters.size());

        if (ImGui::Button("◀ 前へ"))
        {
            m_currentIndex = (m_currentIndex - 1 + total) % total;
        }
        ImGui::SameLine();
        if (ImGui::Button("次へ ▶"))
        {
            m_currentIndex = (m_currentIndex + 1) % total;
        }

        ImGui::Text("[%s] %s  (%d / %d)",
            current.category.c_str(), current.displayName.c_str(), m_currentIndex + 1, total);

        bool fav = current.favorite;
        if (ImGui::Checkbox("★ お気に入りに登録", &fav))
        {
            current.favorite = fav;
            SaveFavorites();
        }

        if (!current.hasAnimation)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "(このモデルにはアニメーションがありません)");
        }

        // このモデル固有の当たり判定トリム率(翼が特に大きい/小さい個体の調整用)。
        // 実際の見た目との一致確認は、ゲーム本編(GameScene)のF2デバッグ表示で行う想定
        {
            ImGui::Separator();
            ImGui::Text("当たり判定トリム率(このモデルだけ上書き)");

            const std::string modelId = current.category + "/" + current.displayName;

            // 表示中のモデルが切り替わったら、今の上書き値(無ければ全体既定値)をスライダーへ読み込み直す
            if (m_trimEditModelId != modelId)
            {
                m_trimEditModelId = modelId;
                m_trimEditXZ = BalanceConfig::modelBoundsTrimXZ;
                m_trimEditY = BalanceConfig::modelBoundsTrimY;
            }

            ImGui::SliderFloat("Trim X/Z##override", &m_trimEditXZ, 0.0f, 0.6f, "%.2f");
            ImGui::SliderFloat("Trim Y##override", &m_trimEditY, 0.0f, 0.6f, "%.2f");

            if (ImGui::Button("このモデルへ適用"))
            {
                ModelCatalog::SetRuntimeTrimOverride(modelId, m_trimEditXZ, m_trimEditY);
                ModelCatalog::ClearBoundsCacheFor(modelId);  // 次回BoundsForModel()呼び出し時に新しい値で再計算させる
            }
            ImGui::SameLine();
            if (ImGui::Button("上書きを解除"))
            {
                ModelCatalog::ClearRuntimeTrimOverride(modelId);
                ModelCatalog::ClearBoundsCacheFor(modelId);
                m_trimEditXZ = BalanceConfig::modelBoundsTrimXZ;
                m_trimEditY = BalanceConfig::modelBoundsTrimY;
            }
            ImGui::TextDisabled("(見た目との一致確認はゲーム本編のF2デバッグ表示で)");
        }
    }
    else
    {
        ImGui::Text("お気に入り一覧");
        int favCount = 0;
        for (auto& m : m_monsters)
        {
            if (!m.favorite) continue;
            favCount++;
            ImGui::BulletText("[%s] %s", m.category.c_str(), m.displayName.c_str());
        }
        if (favCount == 0)
        {
            ImGui::TextDisabled("まだお気に入りが登録されていません");
        }
    }
}

std::string ModelViewerScene::GetFavoritesFilePath() const
{
    return std::string(kPoolRoot) + "/favorites.txt";
}

// favorites.txtを読み込み、該当するモデルのfavoriteフラグを立てる(1行1件、"カテゴリ/モデル名"の形式)
void ModelViewerScene::LoadFavorites()
{
    std::ifstream ifs(GetFavoritesFilePath());
    if (!ifs) return;  // まだ一度も保存していない場合は何もしない(初回起動時など)

    std::string line;
    while (std::getline(ifs, line))
    {
        if (line.empty()) continue;
        for (auto& m : m_monsters)
        {
            if (line == (m.category + "/" + m.displayName))
            {
                m.favorite = true;
                break;
            }
        }
    }
}

// 現在お気に入りになっているモデル一覧をfavorites.txtへ書き出す(アプリを閉じても消えないように)
void ModelViewerScene::SaveFavorites()
{
    std::ofstream ofs(GetFavoritesFilePath(), std::ios::trunc);
    if (!ofs) return;

    for (auto& m : m_monsters)
    {
        if (m.favorite)
        {
            ofs << m.category << "/" << m.displayName << "\n";
        }
    }
}

void ModelViewerScene::dispose()
{
    DebugUI::RemoveDebugFunction(m_debugFunctionId);
    m_monsters.clear();  // 各モデルのGPUリソースはCAnimationMeshBlender/CAnimationObjectのデストラクタで解放される
}

REGISTER_CLASS(ModelViewerScene)

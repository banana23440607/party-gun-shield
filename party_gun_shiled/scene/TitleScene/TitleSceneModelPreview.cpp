// TitleSceneの部品: モデル選びの見本(候補の一覧と、回して見せるキャラ)。
// モデル選びを開いている間は、背景の模擬戦の代わりに、選んでいるモデル1体を床の上で回して見せる
#include "TitleScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
#include <assimp/anim.h>  // クリップの中身(aiAnimation の名前・長さ)

using namespace TitleSceneHelpers;  // このシーンだけで使う決まった値と小さな道具(TitleSceneHelpers.h)

// モデル選びの候補一覧を作る(init から1回)
void TitleScene::LoadModelCandidates()
{
    // 選べるモデルの一覧は、ロビーと同じ物(ModelCatalog::SelectableModels)を使う
    // (★登録した物が先、残りの Mini Characters が後ろ)
    m_modelCandidates = ModelCatalog::SelectableModels();
}

// モデル選択中に毎フレーム(update から): 選んでいるモデルを1体読み、待機のクリップを流しながら回し、カメラをその正面に固定する
void TitleScene::UpdateModelPreview(uint64_t delta)
{
    float deltaSeconds = static_cast<float>(delta) / 1000000.0f;

    if (m_modelCandidates.empty()) return;
    const std::string& current = m_modelCandidates[
        (m_modelSelectIndex < 0 || m_modelSelectIndex >= static_cast<int>(m_modelCandidates.size())) ? 0 : m_modelSelectIndex];

    // 選択が変わったら、そのモデルをアニメーターに差し替える(選べるモデルは CreateBackgroundWorld で読み済みなので、ここでは止まらない)
    if (current != m_modelPreviewLoadedId)
    {
        auto* mesh = ModelCatalog::EnsureLoaded(current);
        if (mesh)
        {
            m_modelPreviewAnimator.SetAnimationMesh(mesh);
            m_modelPreviewLoadedId = current;
            m_modelPreviewSpin = 0.0f;  // 新しいモデルはまず正面から見せる
        }
    }

    // 正面向きから、ゆっくり1周ぐるっと回して全方向を見せる(そのままループさせて回し続ける)
    m_modelPreviewSpin += deltaSeconds * 0.9f;  // 約7秒で1周
    if (m_modelPreviewSpin > 6.2831853f) m_modelPreviewSpin -= 6.2831853f;

    auto* mesh = MeshManager::getMesh<CAnimationMeshBlender>(current);
    if (mesh)
    {
        aiAnimation* idleAnim = AnimClipFinder::FindIdle(mesh);
        mesh->SetCurrentAnimation(idleAnim, true);
        float ticksPerSecond = idleAnim ? static_cast<float>(idleAnim->mTicksPerSecond) : 0.0f;
        if (ticksPerSecond <= 0.0f) ticksPerSecond = 60.0f;
        m_modelPreviewAnimator.Update(deltaSeconds * ticksPerSecond);
    }

    // カメラはモデルをほぼ正面から見る固定視点。やや見上げ気味にして背景に青空を多めに入れ、
    // モデルが明るく見えるようにする。注視点をモデルより左に取ると、モデルが画面右側へ寄る
    Vector3 focus(3.6f, 2.2f, 0.0f);
    m_camera.SetPosition(focus + Vector3(0.0f, -0.3f, -9.5f));
    m_camera.SetLookat(focus);
}

// モデル選択中に毎フレーム(draw から): 明るいライトで、空・床・選んでいるモデルを描き、ライトを元へ戻す
void TitleScene::DrawModelPreview()
{
    m_camera.Draw();

    // モデル選択中だけライトを明るめに差し替える(選んでいるキャラをはっきり見せるため)。
    // 描画が終わったら元の全体ライトへ戻す
    LIGHT savedLight = Renderer::GetLight();
    {
        LIGHT bright = savedLight;
        bright.Enable = TRUE;
        bright.Direction = Vector4(0.25f, -0.55f, 1.0f, 0.0f);  // カメラ側(-Z)の逆=+Zから当てて正面・顔を照らす
        bright.Direction.Normalize();
        bright.Ambient = Color(0.85f, 0.85f, 0.9f, 1.0f);       // 影側も沈まないよう底上げ
        bright.Diffuse = Color(2.1f, 2.1f, 2.1f, 1.0f);
        Renderer::SetLight(bright);
    }

    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    m_groundMaterial.SetGPU();
    m_sky.Draw(m_camera.GetPosition());
    Renderer::SetDrawMode(1.0f);  // 床にも試合画面と同じ模様を付ける
    {
        SRT srt{};
        srt.pos = Vector3(0.0f, -0.1f, 0.0f);  // 上面がy=0になるよう半分沈める(足元が地面にめり込まないように)
        Matrix4x4 worldmtx = srt.GetMatrix();
        Renderer::SetWorldMatrix(&worldmtx);
        m_groundRenderer->Draw();
    }
    Renderer::SetDrawMode(0.0f);

    ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();
    if (!m_modelPreviewLoadedId.empty())
    {
        const float s = ModelCatalog::ScaleForModel(m_modelPreviewLoadedId);
        SRT srt{};
        srt.pos = Vector3(4.6f, ModelCatalog::VisualLiftForModel(m_modelPreviewLoadedId), 0.0f);  // 画面右寄りに立たせる(注視点3.6より右)。下端は本編と同じ高さ
        srt.rot.y = m_modelPreviewSpin;               // rot.y=0=正面(-Z=カメラの方)を起点に、ぐるっと回転させる
        srt.scale = Vector3(s, s, s);
        Matrix4x4 worldmtx = srt.GetMatrix();
        Renderer::SetWorldMatrix(&worldmtx);
        m_modelPreviewAnimator.Draw();
    }

    Renderer::SetLight(savedLight);  // 全体ライトを元へ
}

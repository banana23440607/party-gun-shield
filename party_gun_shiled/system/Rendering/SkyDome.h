#pragma once
#include <memory>
#include "CSphereMesh.h"
#include "CMeshRenderer.h"
#include "renderer.h"

// 空。カメラを囲む大きな球の内側に
// 地平線→天頂のグラデーションと太陽の光を描く。色はトゥーン調シェーダー(toonPS)のDrawMode=2で方向から計算するので、
// 球の頂点の色は使わない。深度を書かずに一番最初に描き、その後の地形やキャラが必ず手前に来るようにする
class SkyDome
{
public:
    void Init()
    {
        m_mesh = std::make_unique<CSphereMesh>();
        m_mesh->Init(50.0f, Color(1.0f, 1.0f, 1.0f, 1.0f), 32, 16);
        m_renderer = std::make_unique<CMeshRenderer>();
        m_renderer->Init(*m_mesh);
    }

    // Shader3D(トゥーン調・スキン無し)をセットした状態で、カメラの描画(ビュー行列の反映)の直後に呼ぶ
    void Draw(const Vector3& cameraPos)
    {
        if (!m_renderer) return;

        Renderer::SetDrawMode(2.0f);
        Renderer::SetDepthEnable(false);
        Renderer::SetCullMode(D3D11_CULL_FRONT);  // 球の内側から見るので裏面を描く

        Matrix4x4 world = Matrix4x4::CreateTranslation(cameraPos);
        Renderer::SetWorldMatrix(&world);
        m_renderer->Draw();

        Renderer::SetCullMode(D3D11_CULL_BACK);
        Renderer::SetDepthEnable(true);
        Renderer::SetDrawMode(0.0f);
    }

private:
    std::unique_ptr<CSphereMesh> m_mesh;
    std::unique_ptr<CMeshRenderer> m_renderer;
};

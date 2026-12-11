#include "BulletLook.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include "renderer.h"
#include "transform.h"
#include "CSphereMesh.h"
#include "CMeshRenderer.h"
#include "CMaterial.h"

namespace
{
    std::unique_ptr<CSphereMesh>   g_sphere;    // 半径1の丸(大きさは描く時に掛ける。なめらかに見えるよう細かめに割る)
    std::unique_ptr<CMeshRenderer> g_renderer;  // その丸を描く道具
    std::unique_ptr<CMaterial>     g_material;  // 色(描くたびに中身を入れ替える)

    // 飴の色(体の色)。どれもパステルで、少し光らせてマップの上で沈まないようにする
    Color BodyColor(BulletLook::Kind kind)
    {
        switch (kind)
        {
        case BulletLook::Kind::Charged:   return Color(1.00f, 0.82f, 0.20f, 1.0f);  // レモン
        case BulletLook::Kind::Arc:       return Color(0.62f, 0.42f, 1.00f, 1.0f);  // ぶどう
        case BulletLook::Kind::Reflected: return Color(0.25f, 0.70f, 1.00f, 1.0f);  // ソーダ
        default:                          return Color(1.00f, 0.32f, 0.52f, 1.0f);  // いちご
        }
    }

    // 色を決めて、丸を1つ描く(glowは自分で光る強さ。1で塗った色のまま光る)
    void Ball(const Vector3& pos, float radius, const Color& color, float glow)
    {
        MATERIAL m{};
        m.Diffuse = color;
        m.Ambient = color;
        m.Emission = Color(color.x * glow, color.y * glow, color.z * glow, 1.0f);
        m.TextureEnable = FALSE;
        g_material->SetMaterial(m);
        SRT srt{};
        srt.pos = pos;
        srt.scale = Vector3(radius, radius, radius);
        Matrix4x4 world = srt.GetMatrix();  // この丸の置き場所と大きさ
        Renderer::SetWorldMatrix(&world);
        g_renderer->Draw();
    }

    // 白に寄せた色(しっぽの泡を、先へ行くほど淡くする)
    Color Toward(const Color& c, const Color& to, float t)
    {
        return Color(c.x + (to.x - c.x) * t, c.y + (to.y - c.y) * t, c.z + (to.z - c.z) * t, 1.0f);
    }
}

namespace BulletLook
{
    void Init()
    {
        if (g_sphere) return;
        g_sphere = std::make_unique<CSphereMesh>();
        g_sphere->Init(1.0f, Color(1.0f, 1.0f, 1.0f, 1.0f), 16, 12);
        g_renderer = std::make_unique<CMeshRenderer>();
        g_renderer->Init(*g_sphere);
        MATERIAL m{};
        m.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
        m.Ambient = m.Diffuse;
        m.TextureEnable = FALSE;
        g_material = std::make_unique<CMaterial>();
        g_material->Create(m);
    }

    void Draw(const Vector3& pos, const Vector3& vel, float radius, Kind kind, const Vector3& cameraPos, float age)
    {
        if (!g_sphere) Init();
        const Color body = BodyColor(kind);                  // 体の色
        const Color white(1.0f, 1.0f, 1.0f, 1.0f);           // つやの色
        const float wobble = 1.0f + 0.07f * std::sin(age * 22.0f);  // ぷるぷる(体の大きさを少しだけ揺らす)

        // 向き: 飛んでいる向き(しっぽは逆へ伸ばす)と、カメラの方(つやを乗せる側)
        Vector3 dir = vel;
        if (dir.LengthSquared() < 1e-6f) dir = Vector3(0.0f, 0.0f, 1.0f);
        dir.Normalize();
        Vector3 toCam = cameraPos - pos;
        if (toCam.LengthSquared() < 1e-6f) toCam = Vector3(0.0f, 1.0f, 0.0f);
        toCam.Normalize();
        Vector3 side = Vector3(0.0f, 1.0f, 0.0f).Cross(toCam);  // 画面の横向き(つやを左上へずらすため)
        if (side.LengthSquared() < 1e-6f) side = Vector3(1.0f, 0.0f, 0.0f);
        side.Normalize();
        const Vector3 up = toCam.Cross(side);                    // 画面の上向き

        // しっぽ: 後ろに小さな泡を3つ(先へ行くほど小さく、淡く)
        const float tailGap[3] = { 1.45f, 2.35f, 3.1f };   // 体の中心からの距離(体の半径の何倍か)
        const float tailSize[3] = { 0.52f, 0.38f, 0.26f };  // 泡の大きさ(体の半径の何倍か)
        for (int k = 0; k < 3; k++)
        {
            Ball(pos - dir * (radius * tailGap[k]), radius * tailSize[k], Toward(body, white, 0.25f + 0.2f * k), 0.25f);
        }

        // 体: 丸い飴
        Ball(pos, radius * wobble, body, 0.15f);

        // つや: カメラ側の左上に、大きめと小さめの白い丸
        const Vector3 face = pos + toCam * (radius * 0.62f);     // 体の手前の面のあたり
        Ball(face + (up * 0.38f - side * 0.30f) * radius, radius * 0.26f, white, 1.0f);
        Ball(face + (up * 0.05f - side * 0.48f) * radius, radius * 0.12f, white, 1.0f);
    }
}

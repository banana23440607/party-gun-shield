#include "ItemLook.h"
#include <cmath>
#include <memory>
#include <vector>
#include "renderer.h"
#include "CBoxMesh.h"
#include "CSphereMesh.h"
#include "CCylinderMesh.h"
#include "CMeshRenderer.h"
#include "CMaterial.h"

namespace
{
    // 部品の形
    enum class Shape { Box, Ball, Tube };

    // 1つの部品(大きさ・向き・置き場所はアイテムの真ん中から見た値。向きはラジアン)
    struct Part
    {
        Shape   shape;
        Vector3 size;   // 箱: 幅・高さ・奥行 / 丸: 半径(x・y・z) / 円柱: 半径・長さ・半径(長さは真ん中から両側へ半分ずつ)
        Vector3 rot;    // x=前後に倒す, y=左右に回す, z=横に倒す
        Vector3 pos;    // 置き場所
        Color   color;  // 色
    };

    // 部品を描く道具(どれも大きさ1で作り、描く時に大きさを掛ける)
    struct Kit
    {
        std::unique_ptr<CBoxMesh>      box;       // 1×1×1の箱(真ん中が原点)
        std::unique_ptr<CSphereMesh>   ball;      // 半径1の丸
        std::unique_ptr<CCylinderMesh> tube;      // 半径1・長さ1の円柱(下の面が原点。描く時に半分下げて真ん中にする)
        std::unique_ptr<CMeshRenderer> boxR, ballR, tubeR;  // それぞれを描く道具
        std::unique_ptr<CMaterial>     material;  // 色(描くたびに中身を入れ替える)
    };
    std::unique_ptr<Kit> g_kit;  // 作った道具(Initで1回だけ作る)

    constexpr float kPi = 3.14159265f;
    constexpr float kQuarter = kPi * 0.5f;  // 90度

    const Color kWhite(1.0f, 1.0f, 1.0f, 1.0f);
    const Color kInk(0.16f, 0.12f, 0.22f, 1.0f);  // 目などの濃い色

    // アイテムごとの部品(大きさは全体でおよそ0.7m。前の玉の直径0.76mと同じくらい)
    std::vector<Part> PartsFor(int kind)
    {
        switch (kind)
        {
        case 0:  // ダンベル: 棒を横に寝かせ、両端に赤いおもりを2枚ずつ
        {
            const Color bar(0.62f, 0.64f, 0.72f, 1.0f), red(1.0f, 0.36f, 0.38f, 1.0f), deep(0.85f, 0.22f, 0.28f, 1.0f);
            return {
                { Shape::Tube, Vector3(0.05f, 0.86f, 0.05f), Vector3(0, 0, kQuarter), Vector3(0, 0, 0), bar },
                { Shape::Tube, Vector3(0.21f, 0.13f, 0.21f), Vector3(0, 0, kQuarter), Vector3(-0.33f, 0, 0), red },
                { Shape::Tube, Vector3(0.21f, 0.13f, 0.21f), Vector3(0, 0, kQuarter), Vector3(0.33f, 0, 0), red },
                { Shape::Tube, Vector3(0.15f, 0.08f, 0.15f), Vector3(0, 0, kQuarter), Vector3(-0.22f, 0, 0), deep },
                { Shape::Tube, Vector3(0.15f, 0.08f, 0.15f), Vector3(0, 0, kQuarter), Vector3(0.22f, 0, 0), deep },
            };
        }
        case 2:  // ジャンボ: 牛乳びん(白いびんに緑のふたとラベル。飲むと大きくなる)
        {
            const Color green(0.43f, 0.84f, 0.47f, 1.0f), milk(0.98f, 0.98f, 0.95f, 1.0f);
            return {
                { Shape::Tube, Vector3(0.2f, 0.46f, 0.2f), Vector3(0, 0, 0), Vector3(0, -0.08f, 0), milk },
                { Shape::Ball, Vector3(0.2f, 0.09f, 0.2f), Vector3(0, 0, 0), Vector3(0, 0.15f, 0), milk },       // 肩の丸み
                { Shape::Tube, Vector3(0.12f, 0.14f, 0.12f), Vector3(0, 0, 0), Vector3(0, 0.24f, 0), milk },     // 首
                { Shape::Tube, Vector3(0.14f, 0.07f, 0.14f), Vector3(0, 0, 0), Vector3(0, 0.33f, 0), green },    // ふた
                { Shape::Tube, Vector3(0.205f, 0.17f, 0.205f), Vector3(0, 0, 0), Vector3(0, -0.1f, 0), green },  // ラベル
                { Shape::Box,  Vector3(0.05f, 0.11f, 0.03f), Vector3(0, 0, 0), Vector3(0, -0.1f, 0.2f), kWhite },  // ラベルの「↑」の棒
                { Shape::Box,  Vector3(0.1f, 0.03f, 0.03f), Vector3(0, 0, kPi / 4), Vector3(-0.03f, -0.06f, 0.2f), kWhite },  // 矢じり
                { Shape::Box,  Vector3(0.1f, 0.03f, 0.03f), Vector3(0, 0, -kPi / 4), Vector3(0.03f, -0.06f, 0.2f), kWhite },
            };
        }
        case 3:  // スニーカー: 白い靴底の上に水色の靴、つま先は丸く、白いひも
        {
            const Color sky(0.36f, 0.76f, 1.0f, 1.0f), deep(0.22f, 0.56f, 0.9f, 1.0f);
            return {
                { Shape::Box,  Vector3(0.3f, 0.08f, 0.66f), Vector3(0, 0, 0), Vector3(0, -0.17f, 0), kWhite },   // 靴底
                { Shape::Box,  Vector3(0.28f, 0.2f, 0.4f), Vector3(0, 0, 0), Vector3(0, -0.04f, -0.1f), sky },   // かかと側
                { Shape::Ball, Vector3(0.14f, 0.11f, 0.17f), Vector3(0, 0, 0), Vector3(0, -0.08f, 0.14f), sky }, // つま先
                { Shape::Box,  Vector3(0.24f, 0.12f, 0.2f), Vector3(0, 0, 0), Vector3(0, 0.1f, -0.2f), deep },   // 足を入れる所
                { Shape::Box,  Vector3(0.2f, 0.025f, 0.035f), Vector3(0.4f, 0, 0), Vector3(0, 0.07f, -0.04f), kWhite },  // ひも
                { Shape::Box,  Vector3(0.2f, 0.025f, 0.035f), Vector3(0.4f, 0, 0), Vector3(0, 0.04f, 0.04f), kWhite },
                { Shape::Box,  Vector3(0.2f, 0.025f, 0.035f), Vector3(0.4f, 0, 0), Vector3(0, 0.0f, 0.11f), kWhite },
            };
        }
        case 4:  // スター: 腕5本の星と、にっこりした目
        {
            const Color gold(1.0f, 0.83f, 0.22f, 1.0f);
            std::vector<Part> parts;
            for (int k = 0; k < 5; k++)
            {
                const float a = kPi * 2.0f * k / 5.0f;  // 腕の向き(上から時計回り)
                const Vector3 out(-std::sin(a), std::cos(a), 0.0f);  // 腕の向き
                // 根元は太く、先は細く(2つの箱を重ねて、とがって見せる)
                parts.push_back({ Shape::Box, Vector3(0.19f, 0.2f, 0.13f), Vector3(0, 0, a), out * 0.19f, gold });
                parts.push_back({ Shape::Box, Vector3(0.1f, 0.16f, 0.1f), Vector3(0, 0, a), out * 0.33f, gold });
            }
            parts.push_back({ Shape::Ball, Vector3(0.2f, 0.2f, 0.11f), Vector3(0, 0, 0), Vector3(0, 0, 0), gold });          // 真ん中
            parts.push_back({ Shape::Ball, Vector3(0.03f, 0.05f, 0.02f), Vector3(0, 0, 0), Vector3(-0.06f, 0.03f, 0.1f), kInk });  // 目(表)
            parts.push_back({ Shape::Ball, Vector3(0.03f, 0.05f, 0.02f), Vector3(0, 0, 0), Vector3(0.06f, 0.03f, 0.1f), kInk });
            parts.push_back({ Shape::Ball, Vector3(0.03f, 0.05f, 0.02f), Vector3(0, 0, 0), Vector3(-0.06f, 0.03f, -0.1f), kInk });  // 目(裏)
            parts.push_back({ Shape::Ball, Vector3(0.03f, 0.05f, 0.02f), Vector3(0, 0, 0), Vector3(0.06f, 0.03f, -0.1f), kInk });
            return parts;
        }
        case 5:  // ばんそうこう: 立てたテープ(両はしは丸い)の真ん中に、ピンクのガーゼ
        {
            const Color tape(0.93f, 0.66f, 0.42f, 1.0f), pad(1.0f, 0.5f, 0.62f, 1.0f), dot(0.7f, 0.45f, 0.28f, 1.0f);
            std::vector<Part> parts = {
                { Shape::Box,  Vector3(0.56f, 0.22f, 0.05f), Vector3(0, 0, 0), Vector3(0, 0, 0), tape },
                { Shape::Tube, Vector3(0.11f, 0.05f, 0.11f), Vector3(kQuarter, 0, 0), Vector3(-0.28f, 0, 0), tape },  // 左のはし
                { Shape::Tube, Vector3(0.11f, 0.05f, 0.11f), Vector3(kQuarter, 0, 0), Vector3(0.28f, 0, 0), tape },   // 右のはし
                { Shape::Box,  Vector3(0.2f, 0.17f, 0.07f), Vector3(0, 0, 0), Vector3(0, 0, 0), pad },                // ガーゼ
            };
            for (int k = 0; k < 2; k++)
            {
                const float x = (k == 0) ? -0.24f : 0.24f;  // 通気の穴の点(左右に2つずつ)
                parts.push_back({ Shape::Ball, Vector3(0.018f, 0.018f, 0.01f), Vector3(0, 0, 0), Vector3(x, 0.045f, 0.03f), dot });
                parts.push_back({ Shape::Ball, Vector3(0.018f, 0.018f, 0.01f), Vector3(0, 0, 0), Vector3(x, -0.045f, 0.03f), dot });
            }
            return parts;
        }
        default:
            return {};
        }
    }

    // 部品を1つ描く(parentはアイテム全体の置き場所と向き)
    void DrawPart(const Part& p, const Matrix4x4& parent, float glow)
    {
        MATERIAL m{};
        m.Diffuse = p.color;
        m.Ambient = p.color;
        m.Emission = Color(p.color.x * glow, p.color.y * glow, p.color.z * glow, 1.0f);
        m.TextureEnable = FALSE;
        g_kit->material->SetMaterial(m);
        // 大きさ → 向き → 置き場所 → 全体(円柱は下の面が原点なので、先に半分下げて真ん中にする)
        Matrix4x4 world = Matrix4x4::CreateScale(p.size) * Matrix4x4::CreateFromYawPitchRoll(p.rot.y, p.rot.x, p.rot.z)
            * Matrix4x4::CreateTranslation(p.pos) * parent;
        if (p.shape == Shape::Tube) world = Matrix4x4::CreateTranslation(0.0f, -0.5f, 0.0f) * world;
        Renderer::SetWorldMatrix(&world);
        switch (p.shape)
        {
        case Shape::Box:  g_kit->boxR->Draw(); break;
        case Shape::Ball: g_kit->ballR->Draw(); break;
        case Shape::Tube: g_kit->tubeR->Draw(); break;
        }
    }
}

namespace ItemLook
{
    void Init()
    {
        if (g_kit) return;
        g_kit = std::make_unique<Kit>();
        g_kit->box = std::make_unique<CBoxMesh>();
        g_kit->box->Init(1.0f, 1.0f, 1.0f, kWhite);
        g_kit->ball = std::make_unique<CSphereMesh>();
        g_kit->ball->Init(1.0f, kWhite, 16, 12);
        g_kit->tube = std::make_unique<CCylinderMesh>();
        g_kit->tube->Init(20, 1.0f, 1.0f, kWhite);
        g_kit->boxR = std::make_unique<CMeshRenderer>();
        g_kit->boxR->Init(*g_kit->box);
        g_kit->ballR = std::make_unique<CMeshRenderer>();
        g_kit->ballR->Init(*g_kit->ball);
        g_kit->tubeR = std::make_unique<CMeshRenderer>();
        g_kit->tubeR->Init(*g_kit->tube);
        MATERIAL m{};
        m.Diffuse = kWhite;
        m.Ambient = kWhite;
        m.TextureEnable = FALSE;
        g_kit->material = std::make_unique<CMaterial>();
        g_kit->material->Create(m);
    }

    void Draw(int kind, const Vector3& pos, float yaw, float glow, const Color& color)
    {
        if (!g_kit) Init();
        const Matrix4x4 parent = Matrix4x4::CreateRotationY(yaw) * Matrix4x4::CreateTranslation(pos);  // 全体の置き場所と向き
        std::vector<Part> parts = PartsFor(kind);
        if (parts.empty())
        {
            // じしゃく・知らない番号は、種類の色の玉
            parts.push_back({ Shape::Ball, Vector3(0.36f, 0.36f, 0.36f), Vector3(0, 0, 0), Vector3(0, 0, 0), color });
        }
        for (const Part& p : parts) DrawPart(p, parent, glow);
    }
}

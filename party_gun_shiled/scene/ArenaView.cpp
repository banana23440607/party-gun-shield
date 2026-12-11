#include "ArenaView.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include "../system/Rendering/renderer.h"
#include "../system/Rendering/CShader.h"
#include "../system/GameSystems/meshmanager.h"
#include "../system/GameSystems/MapLayout.h"
#include "../../shared/BalanceConfig.h"
#include "../system/Network/GameSession.h"   // PlayerTeam(銃の陣営がマップのどちら側か)

// マップの見た目を作って描く所。試合(GameScene)とタイトル(TitleScene)の両方で、同じ物を同じように描くためにここへまとめてある

namespace
{
    // 落とし穴のくぼみの形。ワールド座標のまま作る(穴ごとに1つ)。
    // withPit=true: 内向きの筒の壁(上から下へ暗くなる)と、一番下の暗い底。 false: 床の上のふちの輪(穴の半径から外へwidth)
    // (三角形の表は、頂点を時計回りに並べた側。CCylinderMeshと同じ決まり)
    class CPitMesh : public CMesh
    {
    public:
        void Build(const Vector3& center, float radius, bool withPit, float depth, float rimWidth)
        {
            m_vertices.clear();
            m_indices.clear();
            constexpr int kDiv = 40;  // 円周の分け方
            auto add = [&](const Vector3& p, const Vector3& n, const Color& c)
                {
                    VERTEX_3D v{};
                    v.Position = p;
                    v.Normal = n;
                    v.Diffuse = c;
                    m_vertices.push_back(v);
                    return static_cast<uint32_t>(m_vertices.size() - 1);
                };
            auto ringPos = [&](int i, float r, float y)
                {
                    const float a = 6.2831853f * static_cast<float>(i) / kDiv;
                    return Vector3(center.x + std::cos(a) * r, y, center.z + std::sin(a) * r);
                };
            auto inward = [&](int i)
                {
                    const float a = 6.2831853f * static_cast<float>(i) / kDiv;
                    return Vector3(-std::cos(a), 0.0f, -std::sin(a));
                };

            if (!withPit)
            {
                // ふちの輪(上向き)。床とZファイティングしないよう少しだけ浮かせる
                constexpr float kRimY = 0.025f;  // 輪の高さ
                const Color cream(1.0f, 1.0f, 1.0f, 1.0f);  // 色はマテリアル(光るクリーム色)で付ける
                const uint32_t start = static_cast<uint32_t>(m_vertices.size());
                for (int i = 0; i <= kDiv; i++)
                {
                    add(ringPos(i, radius, kRimY), Vector3(0.0f, 1.0f, 0.0f), cream);             // 内側
                    add(ringPos(i, radius + rimWidth, kRimY), Vector3(0.0f, 1.0f, 0.0f), cream);  // 外側
                }
                for (int i = 0; i < kDiv; i++)
                {
                    const uint32_t i0 = start + i * 2, o0 = i0 + 1, i1 = i0 + 2, o1 = i0 + 3;
                    m_indices.insert(m_indices.end(), { i0, o1, o0, i0, i1, o1 });
                }
                return;
            }

            // 筒の壁: パステルの虹の帯を上から順に重ねる(キャンディの筒のように。暗い穴だと怖く見えるため)。
            // 下の帯ほど少しだけ暗くして、深さは分かるようにする。帯の境目はくっきり(帯ごとに頂点を分ける)
            static const Color kBands[] = {
                Color(1.00f, 0.62f, 0.76f, 1.0f),  // ピンク
                Color(1.00f, 0.78f, 0.55f, 1.0f),  // ピーチ
                Color(1.00f, 0.93f, 0.55f, 1.0f),  // レモン
                Color(0.62f, 0.92f, 0.74f, 1.0f),  // ミント
                Color(0.58f, 0.80f, 1.00f, 1.0f),  // 空色
                Color(0.76f, 0.64f, 1.00f, 1.0f),  // ラベンダー
            };
            constexpr int kBandCount = sizeof(kBands) / sizeof(kBands[0]);  // 帯の数
            const float bandH = depth / static_cast<float>(kBandCount);     // 帯1本の高さ
            for (int k = 0; k < kBandCount; k++)
            {
                const float shade = 1.0f - 0.07f * static_cast<float>(k);  // 下の帯ほど少し暗く
                const Color col(kBands[k].x * shade, kBands[k].y * shade, kBands[k].z * shade, 1.0f);
                const uint32_t top = static_cast<uint32_t>(m_vertices.size());
                for (int i = 0; i <= kDiv; i++) add(ringPos(i, radius, -bandH * k), inward(i), col);
                const uint32_t bot = static_cast<uint32_t>(m_vertices.size());
                for (int i = 0; i <= kDiv; i++) add(ringPos(i, radius, -bandH * (k + 1)), inward(i), col);
                for (int i = 0; i < kDiv; i++)
                {
                    const uint32_t t0 = top + i, t1 = t0 + 1;  // 帯の上のふち
                    const uint32_t b0 = bot + i, b1 = b0 + 1;  // 帯の下のふち
                    m_indices.insert(m_indices.end(), { b0, b1, t1, b0, t1, t0 });  // 内側が表
                }
            }
            // 底(上向き): 真ん中は明るいピンク、ふちはラベンダー(床の裏側は見せず、ふわっとした明るい底にする)
            const uint32_t c = add(Vector3(center.x, -depth, center.z), Vector3(0.0f, 1.0f, 0.0f), Color(1.0f, 0.80f, 0.92f, 1.0f));
            const uint32_t ring = static_cast<uint32_t>(m_vertices.size());
            for (int i = 0; i <= kDiv; i++) add(ringPos(i, radius, -depth), Vector3(0.0f, 1.0f, 0.0f), Color(0.62f, 0.52f, 0.90f, 1.0f));
            for (int i = 0; i < kDiv; i++)
            {
                m_indices.insert(m_indices.end(), { c, ring + i + 1, ring + i });
            }
        }
    };
}

// マップの見た目を作る(作る物ごとの部品の関数は、この下に同じ順で並ぶ)
void ArenaView::Build(float wallHeightScale, float outerWallHeightScale)
{
    m_pieces.clear();
    CreateWorldMaterial();                              // 地面・壁の共通の色
    BuildGround();                                      // 地面と、その下の土台
    BuildWalls(wallHeightScale, outerWallHeightScale);  // 壁・遮蔽物
    FitShadowBounds();                                  // 本物の影で囲む範囲
    BuildBaseZone();                                    // 拠点の円盤
    BuildSharedShapes();                                // 使い回す形(円盤・箱・球)
    CreatePropMaterials();                              // 足元の影・落とし穴・爆弾・ばね床の色
    BuildPits();                                        // 落とし穴のくぼみ
}

// 箱1つ分の部品(形・描く物・置く所)を作る。size・柄・色は呼んだ側が入れる
ArenaView::Piece ArenaView::MakeBoxPiece(float width, float height, float depth, const Color& color, const Vector3& center)
{
    Piece piece;
    piece.mesh = std::make_unique<CBoxMesh>();
    piece.mesh->Init(width, height, depth, color);
    piece.renderer = std::make_unique<CMeshRenderer>();
    piece.renderer->Init(*piece.mesh);
    piece.center = center;
    return piece;
}

// マップの共通マテリアル: テクスチャ無し、頂点カラーをそのまま使う(ポップ柄の種類と色は、描く時に物ごとに入れる)
void ArenaView::CreateWorldMaterial()
{
    MATERIAL mtrl{};
    mtrl.Ambient = Color(0.5f, 0.5f, 0.5f, 1.0f);
    mtrl.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    mtrl.Specular = Color(0.0f, 0.0f, 0.0f, 1.0f);
    mtrl.Emission = Color(0.0f, 0.0f, 0.0f, 1.0f);
    mtrl.TextureEnable = FALSE;
    m_worldMaterial.Create(mtrl);
    m_worldMaterialDesc = mtrl;
}

// 地面(外周の柵の外側の端まで。空に浮かぶ遊び場に見せるため、床は遊び場の分だけにし、
// その下に厚い土台を付けて「浮かんでいる板」に見せる)
void ArenaView::BuildGround()
{
    const float halfW = MapLayout::InteriorHalfWidth() + 1.0f;                           // 柵の外側の端まで(東西の半幅)
    const float north = MapLayout::InteriorNorthZ() + 1.0f;                              // 北の端
    const float south = MapLayout::InteriorSouthZ() - 1.0f;                              // 南の端
    const float midZ = (north + south) * 0.5f;                                            // 南北の真ん中
    Piece ground = MakeBoxPiece(halfW * 2.0f, 0.2f, north - south, Color(0.3f, 0.5f, 0.3f, 1.0f),
        Vector3(0.0f, -0.1f, midZ));  // 上面がy=0になるよう半分沈める
    ground.isGround = true;
    m_pieces.push_back(std::move(ground));

    // 土台: 床の下の厚い箱(おもちゃの台のように、外周の柵と同じ柄)
    constexpr float kBaseDepth = 5.0f;  // 土台の厚さ(m)
    Piece base = MakeBoxPiece(halfW * 2.0f - 0.4f, kBaseDepth, north - south - 0.4f, Color(0.72f, 0.66f, 0.90f, 1.0f),  // 明るいラベンダー(暗い灰色だと重たく見えた)
        Vector3(0.0f, -0.2f - kBaseDepth * 0.5f, midZ));
    base.size = Vector3(halfW * 2.0f - 0.4f, kBaseDepth, north - south - 0.4f);
    base.isGround = true;   // 影を落とす側・接地の影には入れない
    base.lookKind = 1;      // 外周の柵と同じ柄
    m_pieces.push_back(std::move(base));
}

// 壁・遮蔽物。ポップ柄の種類は名前から決める(外周・拠点の壁や柱・その他の壁・遮蔽物)
void ArenaView::BuildWalls(float wallHeightScale, float outerWallHeightScale)
{
    for (const auto& block : MapLayout::Blocks())
    {
        const std::string name = block.name ? block.name : "";
        const bool outer = (name.find("外周") != std::string::npos);
        const float heightScale = (outer && outerWallHeightScale >= 0.0f) ? outerWallHeightScale : wallHeightScale;  // 見た目の高さの倍率
        Piece wall = MakeBoxPiece(block.size.x, block.size.y * heightScale, block.size.z, block.color,
            Vector3(block.center.x, block.center.y * heightScale, block.center.z));  // 足元は地面に付けたまま
        wall.size = Vector3(block.size.x, block.size.y * heightScale, block.size.z);
        if (name.find("遮蔽") != std::string::npos)      wall.lookKind = 4;
        else if (name.find("外周") != std::string::npos) wall.lookKind = 1;
        else if (name.find("拠点") != std::string::npos) wall.lookKind = 3;
        else                                              wall.lookKind = 2;
        if (wall.lookKind == 4)
        {
            // 遮蔽物は積み木のように、箱ごとに違うパステル色にする(置き場所から決めるので、誰の画面でも同じ色)
            static const Color kToyColors[] = {
                Color(1.0f, 0.72f, 0.60f, 1.0f),   // もも
                Color(0.62f, 0.90f, 0.75f, 1.0f),  // ミント
                Color(1.0f, 0.90f, 0.55f, 1.0f),   // レモン
                Color(0.80f, 0.70f, 1.0f, 1.0f),   // ライラック
                Color(0.62f, 0.82f, 1.0f, 1.0f),   // 空色
            };
            const int pick = static_cast<int>(std::fabs(block.center.x * 7.13f + block.center.z * 3.71f)) % 5;
            wall.lookTint = kToyColors[pick];
        }
        m_pieces.push_back(std::move(wall));
    }
}

// 本物の影で囲む範囲: 壁・遮蔽物を全部囲む円(地面は外まで広いので数えない)
void ArenaView::FitShadowBounds()
{
    Vector3 minP(FLT_MAX, FLT_MAX, FLT_MAX);
    Vector3 maxP(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (const auto& block : MapLayout::Blocks())
    {
        minP = Vector3::Min(minP, block.center - block.size * 0.5f);
        maxP = Vector3::Max(maxP, block.center + block.size * 0.5f);
    }
    if (minP.x <= maxP.x)
    {
        m_shadowCenter = (minP + maxP) * 0.5f;
        m_shadowRadius = (maxP - minP).Length() * 0.5f + 2.0f;
    }
}

// 拠点の円盤(金色の薄いディスク)
void ArenaView::BuildBaseZone()
{
    m_zoneCenter = MapLayout::BaseCenter();
    m_zoneRadius = MapLayout::BaseRadius();
    m_zoneMesh = std::make_unique<CCylinderMesh>();
    m_zoneMesh->Init(24, m_zoneRadius, 0.06f, Color(1.0f, 0.85f, 0.2f, 1.0f));
    m_zoneRenderer = std::make_unique<CMeshRenderer>();
    m_zoneRenderer->Init(*m_zoneMesh);
    MATERIAL m{};
    m.Diffuse = Color(1.0f, 0.85f, 0.2f, 1.0f);
    m.Ambient = m.Diffuse;  // 光源の影響を受けず、常に発色するようにする
    m.TextureEnable = FALSE;
    m_zoneMaterial.Create(m);
}

// 使い回す形(円盤・箱・球)。大きさと色は描く時に変える
void ArenaView::BuildSharedShapes()
{
    m_discMesh = std::make_unique<CCylinderMesh>();
    m_discMesh->Init(32, 1.0f, 0.01f, Color(0.0f, 0.0f, 0.0f, 1.0f));
    m_discRenderer = std::make_unique<CMeshRenderer>();
    m_discRenderer->Init(*m_discMesh);
    // ばね床は白い円盤に色を付ける(足元の影と同じ黒い円盤だと、色を掛けても水色の台と黄色の板がほぼ黒に見えるため)
    m_springDiscMesh = std::make_unique<CCylinderMesh>();
    m_springDiscMesh->Init(32, 1.0f, 0.01f, Color(1.0f, 1.0f, 1.0f, 1.0f));
    m_springDiscRenderer = std::make_unique<CMeshRenderer>();
    m_springDiscRenderer->Init(*m_springDiscMesh);
    m_boxMesh = std::make_unique<CBoxMesh>();
    m_boxMesh->Init(1.0f, 1.0f, 1.0f, Color(1.0f, 1.0f, 1.0f, 1.0f));
    m_boxRenderer = std::make_unique<CMeshRenderer>();
    m_boxRenderer->Init(*m_boxMesh);
    m_ballMesh = std::make_unique<CSphereMesh>();
    m_ballMesh->Init(1.0f, Color(1.0f, 1.0f, 1.0f, 1.0f), 12, 8);
    m_ballRenderer = std::make_unique<CMeshRenderer>();
    m_ballRenderer->Init(*m_ballMesh);
    m_smoothBallMesh = std::make_unique<CSphereMesh>();
    m_smoothBallMesh->Init(1.0f, Color(1.0f, 1.0f, 1.0f, 1.0f), 24, 16);
    m_smoothBallRenderer = std::make_unique<CMeshRenderer>();
    m_smoothBallRenderer->Init(*m_smoothBallMesh);
    MATERIAL m{};
    m.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    m.Ambient = m.Diffuse;
    m.TextureEnable = FALSE;
    m_backdropMaterial.Create(m);  // 空の飾りの色(SetDecorColor で物ごとに入れ直す)
}

// 色(光を受けない色・受ける色): 足元の影・落とし穴・くぼみ・爆弾積み木・導火線・ばね床
void ArenaView::CreatePropMaterials()
{
    {
        MATERIAL m{};
        m.Diffuse = Color(0.0f, 0.0f, 0.0f, 0.3f);  // 足元の影(黒い半透明。濃さは描く時のアルファで決める)
        m.TextureEnable = FALSE;
        m_blobMaterial.Create(m);
    }
    {
        // 落とし穴は青紫がかった暗い色、ふちはクリーム色の明るい輪
        MATERIAL m{};
        m.Diffuse = Color(0.0f, 0.0f, 0.0f, 1.0f);
        m.Emission = Color(0.10f, 0.07f, 0.18f, 1.0f);
        m.TextureEnable = FALSE;
        m_holeMaterial.Create(m);
        m.Emission = Color(1.0f, 0.93f, 0.78f, 1.0f);
        m_holeRimMaterial.Create(m);

        // くぼみの壁と底: 日差しでは明るくせず、頂点の色をそのまま出す(まわりからの光で、ほぼ頂点の色の明るさになる)
        MATERIAL pit{};
        pit.Diffuse = Color(0.0f, 0.0f, 0.0f, 1.0f);
        pit.Ambient = Color(1.9f, 1.9f, 1.9f, 1.0f);  // 影の色が乗ってもくすまないよう、少し強め
        pit.TextureEnable = FALSE;
        m_pitMaterial.Create(pit);
    }
    {
        MATERIAL m{};
        m.TextureEnable = FALSE;
        m.Diffuse = Color(0.95f, 0.36f, 0.42f, 1.0f);   // 爆弾積み木(キャンディ色。点滅は描く時に足す)
        m.Ambient = m.Diffuse;
        m_bombMaterial.Create(m);
        m.Diffuse = Color(0.22f, 0.18f, 0.28f, 1.0f);   // 導火線の玉(こげ茶がかった紫)
        m.Ambient = m.Diffuse;
        m_fuseMaterial.Create(m);
        m.Diffuse = Color(0.45f, 0.8f, 0.95f, 1.0f);    // ばね床の台(水色)
        m.Ambient = m.Diffuse;
        m_springMaterial.Create(m);
        m.Diffuse = Color(1.0f, 0.88f, 0.35f, 1.0f);    // ばね床の板(黄色)
        m.Ambient = m.Diffuse;
        m.Emission = Color(0.15f, 0.12f, 0.02f, 1.0f);
        m_springTopMaterial.Create(m);
    }
}

// 落とし穴のくぼみ: 穴ごとに、筒の壁と底・ふちの輪を作る。深さ3m(土台の厚さ5mの中に収まる)
void ArenaView::BuildPits()
{
    m_pitMeshes.clear();
    m_pitRenderers.clear();
    for (const auto& hole : MapLayout::Holes())
    {
        for (int part = 0; part < 2; part++)  // 0=壁と底 1=ふちの輪
        {
            auto mesh = std::make_unique<CPitMesh>();
            mesh->Build(hole.center, hole.radius, part == 0, 3.0f, 0.25f);
            auto renderer = std::make_unique<CMeshRenderer>();
            renderer->Init(*mesh);
            m_pitMeshes.push_back(std::move(mesh));
            m_pitRenderers.push_back(std::move(renderer));
        }
    }
}

void ArenaView::ApplyToyBoxStyle()
{
    // おもちゃ箱・ジオラマ風: パステル寄りのやさしい色・青紫の影・雲の浮かぶ空・陣営ごとの色分け・ポップ柄
    STYLE style = Renderer::GetStyle();
    LIGHT light = Renderer::GetLight();
    // (地平線の色はうすい青。空が広く見え、遠くの物もこの色へ霧で溶かすので、ほぼ白だと画面全体が白飛びしてまぶしいため)
    style.SkyTop = Color(0.34f, 0.60f, 0.97f, 1.0f);
    style.SkyHorizon = Color(0.70f, 0.82f, 0.98f, 1.0f);
    style.HemiSky = Color(0.62f, 0.66f, 0.85f, 1.0f);
    style.HemiGround = Color(0.46f, 0.40f, 0.52f, 1.0f);   // 下からの照り返しを、茶色ではなく薄い紫に
    style.FogStart = 40.0f;
    style.FogEnd = 140.0f;
    style.FogMax = 0.35f;
    style.ToonSteps = 3.0f;
    style.ToonSoftness = 0.12f;
    style.ToonShadowFloor = 0.5f;
    style.RimStrength = 0.35f;
    style.PatternMode = 6.0f;                               // ポップ柄(物の種類ごとに違う柄)
    style.PatternScale = 2.0f;
    style.PatternStrength = 0.7f;
    style.ShadowTint = Color(0.80f, 0.76f, 1.0f, 1.0f);     // 影を青紫寄りに
    style.GunSideTint = Color(1.0f, 0.75f, 0.55f, 0.35f);   // 銃の陣営の側はオレンジ寄り
    style.ShieldSideTint = Color(0.60f, 0.80f, 1.0f, 0.35f); // 盾の陣営の側は水色寄り
    style.Pastel = 0.08f;
    style.WallAO = 0.35f;
    style.Clouds = 0.6f;
    style.SideTintRange = 18.0f;
    light.Diffuse = Color(1.38f, 1.30f, 1.15f, 1.0f);       // 日差しを少し暖かく
    Renderer::SetStyle(style);
    Renderer::SetLight(light);
}

void ArenaView::DrawWorld(float captureProgress)
{
    // マップの陣営ごとの色分けで、どちら側が銃の陣営の側かをシェーダーへ伝える(銃の陣営のスポーン地点がz+かz-か)
    const float gunSideSign = (MapLayout::SpawnPosition(PlayerTeam::Gun, 0).z >= 0.0f) ? 1.0f : -1.0f;
    if (Renderer::GetStyle().GunSideSign != gunSideSign)
    {
        STYLE style = Renderer::GetStyle();
        style.GunSideSign = gunSideSign;
        Renderer::SetStyle(style);
    }

    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    m_worldMaterial.SetMaterial(m_worldMaterialDesc);
    m_worldMaterial.SetGPU();

    // 地面・壁・遮蔽物。マップだけ、シェーダー側で格子やタイルの模様を付ける(床のうち落とし穴の円の中は描かない)
    SetHoleCutout(true);
    Renderer::SetDrawMode(1.0f);
    const bool popPattern = (static_cast<int>(Renderer::GetStyle().PatternMode + 0.5f) == 6);  // ポップ柄(物の種類ごとに違う柄)か
    for (const auto& piece : m_pieces)
    {
        SRT srt{};
        srt.pos = piece.center;
        Matrix4x4 world = srt.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        // ポップ柄の時は、物の種類と色をマテリアルのSpecularに入れて送る(シェーダーが種類ごとに違う柄を描く)
        if (popPattern)
        {
            MATERIAL m = m_worldMaterialDesc;
            m.Specular = Color(piece.lookTint.x, piece.lookTint.y, piece.lookTint.z, static_cast<float>(piece.lookKind));
            m_worldMaterial.SetMaterial(m);
            m_worldMaterial.SetGPU();
        }
        piece.renderer->Draw();
    }
    Renderer::SetDrawMode(0.0f);
    SetHoleCutout(false);  // ほかの床(タイトルのモデル選択の床など)は抜かない

    // 拠点の円盤。ポップ柄の時は拠点専用の柄(放射状のしま・破線の縁・制圧の進み)で描く。
    // 中心・半径・制圧の進みはマテリアルのSpecularに入れて送る(色の計算には使わない値なので、そこを借りる)
    if (popPattern)
    {
        MATERIAL m{};
        m.Diffuse = Color(1.0f, 0.85f, 0.2f, 1.0f);
        m.Ambient = m.Diffuse;
        m.Specular = Color(m_zoneCenter.x, m_zoneCenter.z, m_zoneRadius, std::clamp(captureProgress, 0.0f, 1.0f));
        m.TextureEnable = FALSE;
        m_zoneMaterial.SetMaterial(m);
        Renderer::SetDrawMode(3.0f);
    }
    m_zoneMaterial.SetGPU();
    SRT srt{};
    srt.pos = m_zoneCenter + Vector3(0.0f, 0.02f, 0.0f);  // 地面とのZファイティングを避けて少し浮かせる
    Matrix4x4 world = srt.GetMatrix();
    Renderer::SetWorldMatrix(&world);
    m_zoneRenderer->Draw();
    Renderer::SetDrawMode(0.0f);
}

void ArenaView::DrawHoles()
{
    // 落とし穴: 床の穴の中を抜いて(DrawWorld)、内向きの筒の壁と暗い底でくぼみを描く。深度も書くので、落ちていく人は
    // 穴の中に見え、底より下へ行くと底に隠れる(床の裏側の何も無い所は見えない)。ふちには明るい輪を描く
    // (床の上に暗い円を描くだけだと、落ちた人が固い床へ沈んでいくように見えるため)
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    Renderer::SetDepthEnable(true);
    const Matrix4x4 identity = Matrix4x4::Identity;  // 形はワールド座標のまま作ってある
    Renderer::SetWorldMatrix(const_cast<Matrix4x4*>(&identity));
    for (size_t i = 0; i < m_pitRenderers.size(); i++)
    {
        CMaterial& mat = (i % 2 == 0) ? m_pitMaterial : m_holeRimMaterial;  // 偶数=壁と底、奇数=ふちの輪
        mat.SetGPU();
        m_pitRenderers[i]->Draw();
    }
}

void ArenaView::SetHoleCutout(bool on)
{
    STYLE style = Renderer::GetStyle();
    const auto& holes = MapLayout::Holes();
    const int count = on ? static_cast<int>(std::min<size_t>(holes.size(), 8)) : 0;  // シェーダーへ送る穴の数(8個まで)
    if (style.HoleInfo.x == static_cast<float>(count) && (count == 0 || style.Holes[0].x == holes[0].center.x)) return;  // 同じなら送り直さない
    for (int i = 0; i < count; i++)
    {
        style.Holes[i] = Vector4(holes[i].center.x, holes[i].radius, holes[i].center.z, 0.0f);
    }
    style.HoleInfo = Vector4(static_cast<float>(count), 0.0f, 0.0f, 0.0f);
    Renderer::SetStyle(style);
}

void ArenaView::DrawProps(const std::vector<BombLook>& bombs, const std::vector<float>& springSquash, float timeSeconds)
{
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();

    // 爆弾積み木: キャンディ色の箱と、上に導火線の玉。火が付いたら、爆発が近づくほど速く白く点滅してふくらむ
    const auto& bombPos = MapLayout::Bombs();
    for (size_t i = 0; i < bombPos.size(); i++)
    {
        const BombLook look = (i < bombs.size()) ? bombs[i] : BombLook{};
        if (!look.visible) continue;  // 爆発した後は、元に戻るまで消えている
        const float blink = look.blink;
        MATERIAL m{};
        m.Diffuse = Color(0.95f, 0.36f + 0.5f * blink, 0.42f + 0.5f * blink, 1.0f);
        m.Ambient = m.Diffuse;
        m.Emission = Color(0.25f * blink + 0.05f, 0.18f * blink, 0.12f * blink, 1.0f);
        m.TextureEnable = FALSE;
        m_bombMaterial.SetMaterial(m);
        m_bombMaterial.SetGPU();
        const float size = MapLayout::kBombSize * (1.0f + 0.12f * blink);
        const Vector3 foot = look.hasPos ? look.pos : bombPos[i];  // 転がった先。無ければ置き場所
        SRT srt{};
        srt.pos = foot + Vector3(0.0f, size * 0.5f, 0.0f);
        srt.rot = Vector3(0.0f, 0.35f * static_cast<float>(i) + look.spin, 0.0f);  // 置き場所ごとに少し回して、並べた感じを出す(転がるとくるくる回る)
        srt.scale = Vector3(size, size, size);
        Matrix4x4 world = srt.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        m_boxRenderer->Draw();

        m_fuseMaterial.SetGPU();
        SRT fuse{};
        const float fuseR = 0.14f + 0.05f * blink;  // 導火線の玉の半径(m)
        fuse.pos = foot + Vector3(0.0f, size + fuseR * 0.6f, 0.0f);
        fuse.scale = Vector3(fuseR, fuseR, fuseR);
        world = fuse.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        m_ballRenderer->Draw();
    }

    // ばね床: 水色の台と、黄色い板。誰かが乗っている間は板が沈み、離れるとぽんと飛び出して戻る。
    // (台は薄く、板の上面は0.08m。待っている間は上下に揺らさず、板をゆっくり光らせる。
    //  板が上下すると、乗った時の足のめり込み方と、足元の丸い影(0.1m)が板の上に出るか下に隠れるかが、その時々で変わるため)
    const auto& springs = MapLayout::Springs();
    for (size_t i = 0; i < springs.size(); i++)
    {
        const float state = (i < springSquash.size()) ? springSquash[i] : 0.0f;  // 負=乗っている、0.3→0=飛び出している途中
        constexpr float kRestY = 0.05f;   // 板の下の面の、普段の高さ(台の上面)
        constexpr float kPressY = 0.02f;  // 沈んだ時の高さ
        float plateY = kRestY;
        if (state < 0.0f)
        {
            plateY = kPressY;
        }
        else if (state > 0.0f)
        {
            const float u = 1.0f - state / 0.3f;  // 0→1(飛び出してから戻るまで)
            plateY = kRestY + 0.10f * std::sin(u * 3.14159f) - (kRestY - kPressY) * (1.0f - u);  // 沈んだ所から飛び出し、元の高さへ
        }
        m_springMaterial.SetGPU();
        SRT base{};
        base.pos = springs[i].center;
        base.scale = Vector3(springs[i].radius, 5.0f, springs[i].radius);  // 円盤(高さ0.01m)を5倍して0.05mの台にする
        Matrix4x4 world = base.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        m_springDiscRenderer->Draw();

        // 板: 黄色。待っている間はゆっくり明るくなったり暗くなったりする(踏めることが分かるように)
        const float glow = 0.5f + 0.5f * std::sin(timeSeconds * 3.0f + static_cast<float>(i));
        MATERIAL m{};
        m.TextureEnable = FALSE;
        m.Diffuse = Color(1.0f, 0.88f, 0.35f, 1.0f);
        m.Ambient = m.Diffuse;
        m.Emission = Color(0.10f + 0.12f * glow, 0.08f + 0.10f * glow, 0.02f, 1.0f);
        m_springTopMaterial.SetMaterial(m);
        m_springTopMaterial.SetGPU();
        SRT top{};
        top.pos = springs[i].center + Vector3(0.0f, plateY, 0.0f);
        top.scale = Vector3(springs[i].radius * 0.78f, 3.0f, springs[i].radius * 0.78f);  // 厚さ0.03m
        world = top.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        m_springDiscRenderer->Draw();
    }
}

void ArenaView::DrawBlobShadow(const Vector3& foot, float alpha)
{
    // 足元の丸い影。外側に薄く大きい円、内側に少し濃い小さい円を重ねて、ふちがぼやけた影に見せる
    // 落とし穴の上(くぼみの中へ落ちていく途中など)では描かない(穴の上に影が浮いて見えるため)
    if (MapLayout::IsOverHole(foot, 0.0f)) return;
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    Renderer::SetDepthReadOnly();  // 深度は書かない(書くと、仕上げの輪郭線が影のふちに輪を描いてしまう)
    const float radii[2] = { 0.95f, 0.62f };                     // 外側・内側の半径(m)
    const float alphas[2] = { alpha * 0.55f, alpha * 0.6f };     // 重なった所が一番濃くなる
    for (int i = 0; i < 2; i++)
    {
        MATERIAL m{};
        m.Diffuse = Color(0.0f, 0.0f, 0.0f, alphas[i]);
        m.TextureEnable = FALSE;
        m_blobMaterial.SetMaterial(m);
        m_blobMaterial.SetGPU();
        // 影はいつも地面に置き、吹っ飛んで高く浮いているほど小さくする(高さが分かるように)
        const float liftY = std::max(0.0f, foot.y);
        const float shrink = 1.0f / (1.0f + liftY * 0.25f);
        SRT srt{};
        srt.pos = Vector3(foot.x, 0.1f + 0.006f * static_cast<float>(i), foot.z);  // 内側の円は少しだけ上に置く(ちらつき防止)
        srt.scale = Vector3(radii[i] * shrink, 1.0f, radii[i] * shrink);
        Matrix4x4 world = srt.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        m_discRenderer->Draw();
    }
    Renderer::SetDepthEnable(true);
}

// 飛んでいる弾の真下の地面の、小さな丸い影(影が無いと、弾が少し浮いて見えるため)。
// 足元の影(DrawBlobShadow)と同じく、薄く大きい円と少し濃い小さい円を重ねる。高く飛んでいるほど小さく・薄くして、
// 影と弾の離れ方で高さが分かるようにする(山なりの弾が上がっていく時も、どこに落ちるかの目安になる)
void ArenaView::DrawBulletShadow(const Vector3& pos, float radius, float alpha)
{
    if (MapLayout::IsOverHole(pos, 0.0f)) return;  // 落とし穴の上では描かない(穴の上に影が浮いて見えるため)
    const float height = std::max(0.0f, pos.y);
    const float fade = std::clamp(1.0f - height / 14.0f, 0.0f, 1.0f);  // 14mより高い所では見えなくなる
    if (fade <= 0.0f) return;
    const float shrink = 1.0f / (1.0f + height * 0.08f);               // 高いほど小さく
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    Renderer::SetDepthReadOnly();  // 深度は書かない(書くと、仕上げの輪郭線が影のふちに輪を描いてしまう)
    // 弾は小さいので、足元の影と同じ濃さ・大きさの割合では、ほとんど見えなかった(止めた弾を出して確かめた)。
    // 弾より一回り大きく、足元の影より濃くする
    const float radii[2] = { radius * 2.4f, radius * 1.5f };                  // 外側・内側の半径(弾の大きさに合わせる)
    const float alphas[2] = { alpha * 0.8f * fade, alpha * 0.9f * fade };     // 重なった所が一番濃くなる
    for (int i = 0; i < 2; i++)
    {
        MATERIAL m{};
        m.Diffuse = Color(0.0f, 0.0f, 0.0f, alphas[i]);
        m.TextureEnable = FALSE;
        m_blobMaterial.SetMaterial(m);
        m_blobMaterial.SetGPU();
        SRT srt{};
        srt.pos = Vector3(pos.x, 0.1f + 0.012f + 0.006f * static_cast<float>(i), pos.z);  // 足元の影より少しだけ上(重なった時のちらつき防止)
        srt.scale = Vector3(radii[i] * shrink, 1.0f, radii[i] * shrink);
        Matrix4x4 world = srt.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        m_discRenderer->Draw();
    }
    Renderer::SetDepthEnable(true);
}

// 壁・遮蔽物の根元の、地面へのやわらかい影。講評で「タイトルのズームで、ブロックが少し浮いて見える
// (座標のずれではない)」と言われたため。太陽がほぼ真上で本物の影が根元に隠れ、色も薄いので、床に置かれているより
// 上に貼り付けたように見える。箱の足元に、少し大きい薄い黒の板を、広い順に3枚重ねて、ふちがぼやけた影にする
void ArenaView::DrawContactShadows()
{
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    Renderer::SetDepthReadOnly();  // 深度は書かない(輪郭線が影のふちに輪を描かないように)
    constexpr float kSpread[3] = { 0.55f, 0.32f, 0.12f };  // 箱のふちから外へ広げる量(m)。外ほど広く薄い
    constexpr float kAlpha[3] = { 0.07f, 0.09f, 0.12f };   // 重なった所(根元)ほど濃くなる
    for (const auto& piece : m_pieces)
    {
        if (piece.isGround) continue;
        for (int i = 0; i < 3; i++)
        {
            MATERIAL m{};
            m.Diffuse = Color(0.12f, 0.08f, 0.22f, kAlpha[i]);  // 真っ黒ではなく、床に合うぶどう色がかった影
            m.TextureEnable = FALSE;
            m_blobMaterial.SetMaterial(m);
            m_blobMaterial.SetGPU();
            SRT srt{};
            srt.pos = Vector3(piece.center.x, 0.012f + 0.004f * static_cast<float>(i), piece.center.z);  // 地面のすぐ上(ちらつかないよう少しずつずらす)
            srt.scale = Vector3(piece.size.x + kSpread[i] * 2.0f, 0.002f, piece.size.z + kSpread[i] * 2.0f);
            Matrix4x4 world = srt.GetMatrix();
            Renderer::SetWorldMatrix(&world);
            m_boxRenderer->Draw();
        }
    }
    Renderer::SetDepthEnable(true);
}

void ArenaView::DrawCollisionBoxes()
{
    // 呼び出し側がワイヤーフレームにしてから呼ぶ。地面・壁・遮蔽物の箱をそのまま描く
    for (const auto& piece : m_pieces)
    {
        SRT srt{};
        srt.pos = piece.center;
        Matrix4x4 world = srt.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        piece.renderer->Draw();
    }
}

// ---- 空の飾り・ロビーのステージの両方で使う物 ----
namespace
{
    constexpr float kTau = 6.2831853f;  // 1周の角度(ラジアン)

    // パステルの色(風船・積み木・旗・ステージの水玉)
    const Color kPastel[] = {
        Color(1.0f, 0.55f, 0.72f, 1.0f),   // ピンク
        Color(1.0f, 0.86f, 0.35f, 1.0f),   // レモン
        Color(0.45f, 0.90f, 0.72f, 1.0f),  // ミント
        Color(0.45f, 0.75f, 1.0f, 1.0f),   // 空色
        Color(1.0f, 0.65f, 0.40f, 1.0f),   // ピーチ
        Color(0.75f, 0.62f, 1.0f, 1.0f),   // ラベンダー
    };

    // 置き場所を決める乱数(番号と種類から毎回同じ値。誰の画面でも同じ所に置く)
    float DecorRand(int i, int k)
    {
        const float x = std::sin(static_cast<float>(i) * 12.9898f + static_cast<float>(k) * 78.233f) * 43758.5453f;
        return x - std::floor(x);
    }
}

// 色を入れる(emitは自分で光る強さ。遠くの物も、霧に溶ける前に色が分かるよう少し光らせる)
void ArenaView::SetDecorColor(const Color& c, float emit)
{
    MATERIAL m{};
    m.Diffuse = c;
    m.Ambient = c;
    m.Emission = Color(c.x * emit, c.y * emit, c.z * emit, 1.0f);
    m.TextureEnable = FALSE;
    m_backdropMaterial.SetMaterial(m);
    m_backdropMaterial.SetGPU();
}

// 決まった形(球・円盤・箱)を、world の置き方で描く
void ArenaView::DrawDecorMesh(CMeshRenderer& renderer, Matrix4x4 world)
{
    Renderer::SetWorldMatrix(&world);
    renderer.Draw();
}

// なめらかな球を、pos に scale の大きさで描く(雲・風船・玉)
void ArenaView::DecorBall(const Vector3& pos, const Vector3& scale)
{
    DrawDecorMesh(*m_smoothBallRenderer, Matrix4x4::CreateScale(scale) * Matrix4x4::CreateTranslation(pos));
}

// 白い円盤(高さ0.01m)を伸ばして円柱にする。bottom は底の真ん中
void ArenaView::DecorCylinder(const Vector3& bottom, float radius, float height)
{
    DrawDecorMesh(*m_springDiscRenderer, Matrix4x4::CreateScale(radius, height / 0.01f, radius) * Matrix4x4::CreateTranslation(bottom));
}

// 置かない円(ロビーのステージとカメラのまわり)にかかる物か。extraはその物の大きさ(m)
bool ArenaView::BackdropAvoided(const Vector3& p, float extra) const
{
    if (m_avoidRadius < 0.0f) return false;
    const float dx = p.x - m_avoidCenter.x, dz = p.z - m_avoidCenter.z;
    return dx * dx + dz * dz < (m_avoidRadius + extra) * (m_avoidRadius + extra);
}

// 空の飾り(飾りごとの部品の関数は、この下に描く順で並ぶ)
void ArenaView::DrawBackdrop(float timeSeconds)
{
    if (!m_smoothBallRenderer) return;
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    Renderer::SetDrawMode(0.0f);

    // 遊び場の真ん中と大きさ(飾りは遊び場の外に置く)
    const float halfW = MapLayout::InteriorHalfWidth() + 1.0f;
    const float north = MapLayout::InteriorNorthZ() + 1.0f;
    const float south = MapLayout::InteriorSouthZ() - 1.0f;
    const Vector3 center(0.0f, 0.0f, (north + south) * 0.5f);
    const float reach = std::max(halfW, (north - south) * 0.5f) + 15.0f;  // ここより外に置く(m)

    DrawCloudSea(center, reach, timeSeconds);         // 雲の海
    DrawRisingBalloons(center, reach, timeSeconds);   // 昇る風船
    DrawFloatingIslands(center, reach, timeSeconds);  // 浮島
    DrawRainbow(center, reach);                       // 虹
    DrawHotAirBalloons(center, reach, timeSeconds);   // 気球
    DrawFenceBunting(timeSeconds);                    // 柵の飾り
    DrawAirplane(center, reach, timeSeconds);         // 飛行機
}

// 雲の海: 遊び場の下と、そのまわりに、もこもこの雲(球を4つ重ねた塊)をゆっくり流す
void ArenaView::DrawCloudSea(const Vector3& center, float reach, float timeSeconds)
{
    SetDecorColor(Color(0.93f, 0.94f, 1.0f, 1.0f), 0.12f);  // (自分で光る強さを0.35→0.12に。白く光りすぎてまぶしかった)
    for (int i = 0; i < 40; i++)
    {
        const float angle = kTau * static_cast<float>(i) / 40.0f + DecorRand(i, 1) * 0.4f;
        const float dist = reach * (0.2f + DecorRand(i, 2) * 1.9f);                       // 遊び場の真下から、ずっと外まで
        const float drift = std::sin(timeSeconds * 0.05f + static_cast<float>(i)) * 4.0f;  // ゆっくり行ったり来たり
        const Vector3 c = center + Vector3(std::cos(angle) * dist + drift, -12.0f - DecorRand(i, 3) * 10.0f, std::sin(angle) * dist);
        const float r = 4.0f + DecorRand(i, 4) * 4.0f;                                    // 塊の大きさ
        if (BackdropAvoided(c, r * 2.0f)) continue;
        DecorBall(c, Vector3(r * 1.4f, r * 0.8f, r));
        DecorBall(c + Vector3(r * 0.9f, r * 0.25f, r * 0.3f), Vector3(r * 0.9f, r * 0.7f, r * 0.8f));
        DecorBall(c + Vector3(-r * 0.8f, r * 0.15f, -r * 0.2f), Vector3(r * 0.8f, r * 0.6f, r * 0.75f));
        DecorBall(c + Vector3(r * 0.1f, r * 0.45f, -r * 0.4f), Vector3(r * 0.7f, r * 0.65f, r * 0.7f));
    }
}

// 風船: 遊び場のまわりを、ゆらゆら揺れながらゆっくり昇る(上まで行ったら、下からまた出てくる)
void ArenaView::DrawRisingBalloons(const Vector3& center, float reach, float timeSeconds)
{
    for (int i = 0; i < 32; i++)  // 風船は32個(少ないと寂しいので、にぎやかに)
    {
        const float angle = kTau * static_cast<float>(i) / 32.0f + DecorRand(i, 5) * 0.3f;
        const float dist = reach + 8.0f + DecorRand(i, 6) * 40.0f;
        const float speed = 0.8f + DecorRand(i, 7) * 1.2f;                                  // 昇る速さ(m/秒)
        const float y = -25.0f + std::fmod(timeSeconds * speed + DecorRand(i, 8) * 80.0f, 80.0f);  // -25m〜55mをくり返す
        const float sway = std::sin(timeSeconds * 0.7f + static_cast<float>(i) * 1.7f) * 1.5f;  // 左右の揺れ
        const Vector3 p = center + Vector3(std::cos(angle) * dist + sway, y, std::sin(angle) * dist);
        const float r = 1.4f + DecorRand(i, 9) * 1.2f;                                     // 風船の半径
        if (BackdropAvoided(p, r + 2.0f)) continue;                                         // ステージを突き抜けないように
        const Color& col = kPastel[i % 6];
        SetDecorColor(col, 0.25f);
        DecorBall(p, Vector3(r, r * 1.18f, r));                                            // 少し縦長
        DecorBall(p + Vector3(0.0f, -r * 1.18f, 0.0f), Vector3(r * 0.16f, r * 0.16f, r * 0.16f));  // 結び目
        SetDecorColor(Color(0.95f, 0.95f, 0.98f, 1.0f), 0.3f);
        DecorCylinder(p + Vector3(0.0f, -r * 1.18f - 3.0f, 0.0f), 0.04f, 3.0f);         // ひも
    }
}

// 浮島: 遠くに浮かぶ小さな島(草の円盤・土の下側・木・積み木)。ゆっくり上下する
void ArenaView::DrawFloatingIslands(const Vector3& center, float reach, float timeSeconds)
{
    for (int i = 0; i < 8; i++)  // 浮島は8個
    {
        const float angle = kTau * static_cast<float>(i) / 8.0f + 0.6f;
        const float dist = reach + 35.0f + DecorRand(i, 10) * 25.0f;
        const float r = 5.0f + DecorRand(i, 11) * 3.0f;                                     // 島の半径
        const Vector3 top = center + Vector3(std::cos(angle) * dist, 3.0f + DecorRand(i, 12) * 10.0f + std::sin(timeSeconds * 0.4f + static_cast<float>(i)) * 0.8f,
                                             std::sin(angle) * dist);                // 草の上面
        if (BackdropAvoided(top, r + 3.0f)) continue;
        SetDecorColor(Color(0.55f, 0.85f, 0.55f, 1.0f), 0.15f);
        DecorCylinder(top - Vector3(0.0f, 1.0f, 0.0f), r, 1.0f);                          // 草
        SetDecorColor(Color(0.85f, 0.62f, 0.52f, 1.0f), 0.12f);
        DecorCylinder(top - Vector3(0.0f, 3.5f, 0.0f), r * 0.75f, 2.5f);                 // 土
        DecorCylinder(top - Vector3(0.0f, 5.5f, 0.0f), r * 0.4f, 2.0f);                  // 土の先
        SetDecorColor(Color(0.70f, 0.48f, 0.36f, 1.0f), 0.1f);
        DecorCylinder(top + Vector3(r * 0.3f, 0.0f, 0.0f), 0.35f, 2.2f);                 // 木の幹
        SetDecorColor(Color(0.45f, 0.82f, 0.50f, 1.0f), 0.15f);
        DecorBall(top + Vector3(r * 0.3f, 3.0f, 0.0f), Vector3(1.7f, 1.5f, 1.7f));       // 木の葉
        SetDecorColor(kPastel[(i + 2) % 6], 0.2f);
        DrawDecorMesh(*m_boxRenderer, Matrix4x4::CreateScale(1.6f) * Matrix4x4::CreateRotationY(0.5f * static_cast<float>(i))
            * Matrix4x4::CreateTranslation(top + Vector3(-r * 0.35f, 0.8f, r * 0.2f)));  // 積み木
    }
}

// 虹: 盾の陣営の側(北)の遠くに、6色の帯の大きな半円。帯は平たい球を並べて作る
void ArenaView::DrawRainbow(const Vector3& center, float reach)
{
    static const Color kRainbow[] = {
        Color(1.0f, 0.45f, 0.50f, 1.0f), Color(1.0f, 0.68f, 0.38f, 1.0f), Color(1.0f, 0.90f, 0.40f, 1.0f),
        Color(0.50f, 0.88f, 0.55f, 1.0f), Color(0.45f, 0.70f, 1.0f, 1.0f), Color(0.72f, 0.55f, 1.0f, 1.0f),
    };
    const Vector3 arcCenter = center + Vector3(0.0f, -18.0f, reach + 95.0f);  // 半円の中心(雲の海の中から立ち上がる)
    constexpr int kSteps = 40;                                                 // 1本の帯の球の数
    for (int band = 0; band < 6; band++)
    {
        SetDecorColor(kRainbow[band], 0.35f);
        const float radius = 62.0f - static_cast<float>(band) * 3.2f;          // 外側が赤
        for (int k = 0; k <= kSteps; k++)
        {
            const float t = 3.14159265f * static_cast<float>(k) / kSteps;     // 0→πで左から右へ
            DecorBall(arcCenter + Vector3(std::cos(t) * radius, std::sin(t) * radius, 0.0f), Vector3(2.6f, 2.6f, 1.0f));
        }
    }
}

// 気球: しま模様の大きな気球が、遊び場のまわりをゆっくり回る
void ArenaView::DrawHotAirBalloons(const Vector3& center, float reach, float timeSeconds)
{
    for (int i = 0; i < 3; i++)
    {
        const float a = timeSeconds * 0.03f + kTau * static_cast<float>(i) / 3.0f + 0.9f;  // 回っている角度
        const float dist = reach + 22.0f + 10.0f * static_cast<float>(i);
        const Vector3 p = center + Vector3(std::cos(a) * dist, 16.0f + 7.0f * static_cast<float>(i) + std::sin(timeSeconds * 0.3f + i) * 1.5f, std::sin(a) * dist);
        if (BackdropAvoided(p, 8.0f)) continue;
        const Color& c1 = kPastel[(i * 2) % 6];
        const Color& c2 = kPastel[(i * 2 + 3) % 6];
        SetDecorColor(c1, 0.2f);
        DecorBall(p, Vector3(4.5f, 5.2f, 4.5f));                                           // 風船の部分
        SetDecorColor(c2, 0.25f);
        DecorBall(p + Vector3(0.0f, 0.4f, 0.0f), Vector3(4.65f, 1.0f, 4.65f));             // 横じま(少し大きい平たい球を重ねる)
        DecorBall(p + Vector3(0.0f, 2.8f, 0.0f), Vector3(3.9f, 0.8f, 3.9f));
        SetDecorColor(Color(0.95f, 0.95f, 0.98f, 1.0f), 0.2f);
        DecorCylinder(p + Vector3(0.0f, -7.2f, 0.0f), 0.08f, 2.6f);                        // つり下げるひも
        SetDecorColor(Color(0.78f, 0.55f, 0.38f, 1.0f), 0.12f);
        DrawDecorMesh(*m_boxRenderer, Matrix4x4::CreateScale(1.6f, 1.1f, 1.6f) * Matrix4x4::CreateTranslation(p + Vector3(0.0f, -7.6f, 0.0f)));  // かご
    }
}

// 柵の飾り: 柵の上に、しまの入った柱と丸い玉を立て、柱の間に三角の旗(ひし形)を連ねる
void ArenaView::DrawFenceBunting(float timeSeconds)
{
    const float fx = MapLayout::InteriorHalfWidth() + 0.5f;  // 柵の厚みの真ん中(東西)
    const float fn = MapLayout::InteriorNorthZ() + 0.5f;     // 同じく北
    const float fs = MapLayout::InteriorSouthZ() - 0.5f;     // 同じく南
    // 柵の4辺の角(北東→北西→南西→南東→北東の順にたどる)
    const Vector3 corners[5] = { Vector3(fx, 0.0f, fn), Vector3(-fx, 0.0f, fn), Vector3(-fx, 0.0f, fs), Vector3(fx, 0.0f, fs), Vector3(fx, 0.0f, fn) };
    constexpr float kSpan = 6.0f;        // 柱の間(m)
    constexpr float kPostTop = 1.75f;    // 柱のてっぺんの高さ(m)
    int postIndex = 0;                   // 色を順に替えるための番号
    for (int side = 0; side < 4; side++)
    {
        const Vector3 a = corners[side], b = corners[side + 1];
        const Vector3 along = b - a;
        const float length = along.Length();
        const int spans = std::max(1, static_cast<int>(std::round(length / kSpan)));
        Vector3 dir = along / length;
        // 旗の面を柵の向きにそろえる回転(ローカルのXを柵の向きへ。回した結果を確かめ、合わなければもう一方の向き)
        float yaw = std::atan2(-dir.z, dir.x);
        if (std::fabs(Vector3::TransformNormal(Vector3(1.0f, 0.0f, 0.0f), Matrix4x4::CreateRotationY(yaw)).Dot(dir)) < 0.9f) yaw = std::atan2(dir.z, dir.x);
        const Matrix4x4 flagTurn = Matrix4x4::CreateRotationZ(0.785398f) * Matrix4x4::CreateRotationY(yaw);  // ひし形にして、柵の向きへ
        for (int k = 0; k < spans; k++, postIndex++)
        {
            const Vector3 p0 = a + along * (static_cast<float>(k) / spans);
            const Vector3 p1 = a + along * (static_cast<float>(k + 1) / spans);
            // 柱: 白い柱に、色の帯と、てっぺんの玉
            SetDecorColor(Color(1.0f, 0.98f, 0.95f, 1.0f), 0.2f);
            DecorCylinder(p0, 0.16f, kPostTop);
            const Color& stripe = kPastel[postIndex % 6];
            SetDecorColor(stripe, 0.25f);
            DecorCylinder(p0 + Vector3(0.0f, 1.1f, 0.0f), 0.18f, 0.25f);
            DecorBall(p0 + Vector3(0.0f, kPostTop + 0.2f, 0.0f), Vector3(0.3f, 0.3f, 0.3f));
            // 旗: 柱のてっぺんの間に、少したるんだ線に沿って5枚。風でゆらゆら
            for (int f = 1; f <= 5; f++)
            {
                const float u = static_cast<float>(f) / 6.0f;                               // 柱の間のどこか(0〜1)
                const float sag = 0.35f * 4.0f * u * (1.0f - u);                            // たるみ
                const float flutter = std::sin(timeSeconds * 3.0f + static_cast<float>(postIndex * 5 + f)) * 0.04f;
                const Vector3 pos = p0 + (p1 - p0) * u + Vector3(0.0f, kPostTop - 0.25f - sag + flutter, 0.0f);
                SetDecorColor(kPastel[(postIndex + f) % 6], 0.3f);
                DrawDecorMesh(*m_boxRenderer, Matrix4x4::CreateScale(0.32f, 0.32f, 0.03f) * flagTurn * Matrix4x4::CreateTranslation(pos));
            }
        }
    }
}

// 飛行機: 遊び場のまわりを、高い所でぐるっと回る(胴・主翼・尾翼・回るプロペラ)
void ArenaView::DrawAirplane(const Vector3& center, float reach, float timeSeconds)
{
    const float a = timeSeconds * 0.1f;                                           // 回っている角度
    const float radius = reach + 14.0f;
    const Vector3 pos = center + Vector3(std::cos(a) * radius, 24.0f + std::sin(timeSeconds * 0.5f) * 1.5f, std::sin(a) * radius);
    const Vector3 tangent(-std::sin(a), 0.0f, std::cos(a));                      // 進む向き
    // 体の前(ローカルの+Z)が進む向きを向く回転。向きの決まりに頼らないよう、回した前を確かめて合わなければ反対にする
    float yaw = std::atan2(tangent.x, tangent.z);
    Matrix4x4 rot = Matrix4x4::CreateFromYawPitchRoll(yaw, 0.0f, 0.12f);         // 内側へ少し傾けて旋回している感じに
    if (Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), rot).Dot(tangent) < 0.0f)
    {
        yaw += 3.14159265f;
        rot = Matrix4x4::CreateFromYawPitchRoll(yaw, 0.0f, 0.12f);
    }
    const Matrix4x4 body = rot * Matrix4x4::CreateTranslation(pos);
    auto part = [&](const Vector3& local, const Vector3& size)  // 飛行機の中の位置と大きさで箱を描く
        {
            DrawDecorMesh(*m_boxRenderer, Matrix4x4::CreateScale(size) * Matrix4x4::CreateTranslation(local) * body);
        };
    SetDecorColor(Color(1.0f, 0.45f, 0.45f, 1.0f), 0.2f);
    part(Vector3(0.0f, 0.0f, 0.0f), Vector3(1.1f, 1.1f, 4.2f));     // 胴
    SetDecorColor(Color(1.0f, 0.95f, 0.85f, 1.0f), 0.25f);
    part(Vector3(0.0f, 0.1f, 0.4f), Vector3(6.5f, 0.18f, 1.2f));    // 主翼
    part(Vector3(0.0f, 0.2f, -1.8f), Vector3(2.4f, 0.15f, 0.6f));   // 水平尾翼
    part(Vector3(0.0f, 0.8f, -1.8f), Vector3(0.15f, 1.0f, 0.7f));   // 垂直尾翼
    SetDecorColor(Color(0.35f, 0.35f, 0.45f, 1.0f), 0.1f);
    DrawDecorMesh(*m_boxRenderer, Matrix4x4::CreateScale(1.8f, 0.18f, 0.08f) * Matrix4x4::CreateRotationZ(timeSeconds * 25.0f)
        * Matrix4x4::CreateTranslation(Vector3(0.0f, 0.0f, 2.2f)) * body);  // プロペラ(くるくる回る)
}

void ArenaView::DrawLobbyStage(const Vector3& center, float radius, float timeSeconds)
{
    if (!m_smoothBallRenderer) return;
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    Renderer::SetDrawMode(0.0f);
    // (色・球・円柱・パステルの色は、空の飾りと同じ物を使う)

    // 台: ケーキのように、下の段(ピンク)・上の段(クリーム)・ふちのレモン色の帯。下には小さな雲
    SetDecorColor(Color(1.0f, 0.70f, 0.80f, 1.0f), 0.15f);
    DecorCylinder(center - Vector3(0.0f, 1.6f, 0.0f), radius * 0.92f, 1.0f);          // 下の段
    SetDecorColor(Color(0.95f, 0.62f, 0.76f, 1.0f), 0.0f);  // (白・うすいピンクだと日差しで白く飛んだので、はっきりしたピンク)
    DecorCylinder(center - Vector3(0.0f, 0.6f, 0.0f), radius, 0.6f);                   // 上の段(上面がy=0)
    SetDecorColor(Color(1.0f, 0.86f, 0.35f, 1.0f), 0.2f);
    DecorCylinder(center - Vector3(0.0f, 0.36f, 0.0f), radius + 0.05f, 0.12f);         // ふちの帯
    // 上面の水玉(ふちに沿って、色とりどりの小さな丸)
    for (int k = 0; k < 24; k++)
    {
        const float a = kTau * static_cast<float>(k) / 24.0f;
        SetDecorColor(kPastel[k % 6], 0.25f);
        DecorCylinder(center + Vector3(std::cos(a) * radius * 0.86f, 0.0f, std::sin(a) * radius * 0.86f), 0.22f, 0.02f);
    }
    // (台の下に雲は置かない。画面の下半分が白い雲で埋まって、見にくくなるため)

    // 後ろのアーチ: 台の奥(北)に、風船を並べた半円(カメラは南から北を向く)
    {
        const float archR = radius * 0.95f;
        const Vector3 archC = center + Vector3(0.0f, 0.0f, radius * 0.75f);
        constexpr int kSteps = 22;
        for (int k = 0; k <= kSteps; k++)
        {
            const float t = 3.14159265f * static_cast<float>(k) / kSteps;
            const float bob = std::sin(timeSeconds * 2.0f + static_cast<float>(k)) * 0.05f;  // ゆらゆら
            SetDecorColor(kPastel[k % 6], 0.3f);
            DecorBall(archC + Vector3(std::cos(t) * archR, std::sin(t) * archR * 0.85f + 0.2f + bob, 0.0f), Vector3(0.42f, 0.48f, 0.42f));
        }
    }
}

bool ArenaView::BeginShadowPass(const std::vector<BombLook>& bombs)
{
    if (!Renderer::ShadowsWanted()) return false;

    // 太陽から見た行列: 太陽の向きにマップの真ん中を見下ろす、平行な(遠近の無い)カメラ。範囲はマップ全体を囲む円
    Vector3 dir(Renderer::GetLight().Direction.x, Renderer::GetLight().Direction.y, Renderer::GetLight().Direction.z);  // 光が進む向き
    if (dir.LengthSquared() < 0.0001f) return false;
    dir.Normalize();
    const float r = m_shadowRadius;
    const Vector3 eye = m_shadowCenter - dir * (r * 2.0f);
    const Vector3 up = (std::fabs(dir.y) > 0.99f) ? Vector3(0.0f, 0.0f, 1.0f) : Vector3(0.0f, 1.0f, 0.0f);  // 真上からの光の時は上向きを変える
    const Matrix4x4 lightView = DirectX::XMMatrixLookAtLH(DirectX::XMVectorSet(eye.x, eye.y, eye.z, 1.0f),
        DirectX::XMVectorSet(m_shadowCenter.x, m_shadowCenter.y, m_shadowCenter.z, 1.0f), DirectX::XMVectorSet(up.x, up.y, up.z, 0.0f));
    const Matrix4x4 lightProj = DirectX::XMMatrixOrthographicLH(r * 2.0f, r * 2.0f, 0.1f, r * 4.0f);

    Renderer::BeginShadowPass(lightView, lightProj);
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();

    // 壁・遮蔽物(地面は影を落とす相手なので描かない)。深度だけ描くので、ピクセルシェーダーは外す
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    context->PSSetShader(nullptr, nullptr, 0);
    for (const auto& piece : m_pieces)
    {
        if (piece.isGround) continue;
        SRT srt{};
        srt.pos = piece.center;
        Matrix4x4 world = srt.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        piece.renderer->Draw();
    }
    // 爆弾積み木も影を落とす(爆発した後で消えている物は描かない)
    const auto& bombPos = MapLayout::Bombs();
    for (size_t i = 0; i < bombPos.size(); i++)
    {
        if (i < bombs.size() && !bombs[i].visible) continue;
        const bool rolled = (i < bombs.size() && bombs[i].hasPos);  // 転がった先へ描くか
        SRT srt{};
        srt.pos = (rolled ? bombs[i].pos : bombPos[i]) + Vector3(0.0f, MapLayout::kBombSize * 0.5f, 0.0f);
        srt.rot = Vector3(0.0f, 0.35f * static_cast<float>(i) + (rolled ? bombs[i].spin : 0.0f), 0.0f);
        srt.scale = Vector3(MapLayout::kBombSize, MapLayout::kBombSize, MapLayout::kBombSize);
        Matrix4x4 world = srt.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        m_boxRenderer->Draw();
    }
    return true;
}

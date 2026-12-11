#pragma once
#include <memory>
#include <vector>
#include "../system/Core/transform.h"   // Vector3
#include "../system/Rendering/CBoxMesh.h"
#include "../system/Rendering/CSphereMesh.h"
#include "../system/Rendering/CCylinderMesh.h"
#include "../system/Rendering/CMeshRenderer.h"
#include "../system/Rendering/CMaterial.h"

// 試合のマップの見た目(地面・壁・遮蔽物・拠点・落とし穴・爆弾積み木・ばね床・足元の丸い影・本物の影)。
// 試合(GameScene)とタイトル(TitleScene)が同じ物を同じように描くための共通部品。
// タイトルが別のマップを描くと、試合の見た目(ポップ柄・落とし穴・影)とずれるので、同じ物を使う。
// 置き場所はMapLayoutから読む。当たり判定はMapLayoutの幾何クエリで別に行うので、ここは見た目だけ
class ArenaView
{
public:
    // 爆弾積み木1個の見た目の状態(試合では火が付くと点滅し、爆発した後は消えている)
    struct BombLook
    {
        bool  visible = true;  // 描くか(爆発した後で消えている時はfalse)
        float blink = 0.0f;    // 点滅の明るさ(0〜1)
        // 転がる爆弾。hasPos=trueなら置き場所の代わりにposへ描き、spin(ラジアン)だけ余計に回す(転がるとくるくる回る)
        bool    hasPos = false;
        Vector3 pos;
        float   spin = 0.0f;
    };

    // MapLayoutの今の配置から作り直す。wallHeightScaleは壁の見た目の高さの倍率、outerWallHeightScaleは外周の壁の倍率(負なら同じ)。
    // タイトルは外から斜めに見るので、外周を低いふちにして、手前の壁で画面がふさがらないようにする
    void Build(float wallHeightScale = 1.0f, float outerWallHeightScale = -1.0f);

    // おもちゃ箱・ジオラマ風の見た目(空・光・トゥーン・ポップ柄・影の色)を描画の設定に入れる。
    // 試合のF1の「A案」と同じ値。タイトルも試合と同じ見た目にするため、ここに置いた
    static void ApplyToyBoxStyle();

    // 地面・壁・遮蔽物(ポップ柄の時は物の種類ごとに違う柄)と拠点の円盤。captureProgressは拠点の柄に出す制圧の進み(0〜1)
    void DrawWorld(float captureProgress);
    void DrawHoles();                                   // 落とし穴のくぼみ(筒の壁・底・ふちの輪。キャラの影より先に描く)
    // 爆弾積み木とばね床。bombsはMapLayout::Bombs()と同じ順、springSquashは跳ねた瞬間からの残り(0〜0.3秒。無ければ0扱い)
    void DrawProps(const std::vector<BombLook>& bombs, const std::vector<float>& springSquash, float timeSeconds);
    void DrawBlobShadow(const Vector3& foot, float alpha);  // 足元の丸い影(高く浮いているほど小さく)
    void DrawBulletShadow(const Vector3& pos, float radius, float alpha);  // 飛んでいる弾の真下の小さな丸い影(高いほど小さく・薄く)
    void DrawContactShadows();  // 壁・遮蔽物の根元の、地面へのやわらかい影(置いてある感じを出す)
    void DrawCollisionBoxes();                          // 当たり判定の箱をそのまま描く(デバッグのワイヤーフレーム用)

    // 遊び場のまわりの空の飾り: 下に広がる雲の海・ゆっくり昇っていく風船・遠くの浮島・ぐるっと回る飛行機。
    // 外周を低い柵にして外が見えるようになったので、空だけだと寂しくならないように置く。当たり判定は無い(見た目だけ)
    void DrawBackdrop(float timeSeconds);
    // 空の飾り(風船・気球・雲の海)を置かない所(XZの円)。radiusが負なら無し。
    // ロビーのステージとカメラのまわりに使う(風船が下から昇ってきて、ステージを突き抜けないように)
    void SetBackdropAvoid(const Vector3& center, float radius) { m_avoidCenter = center; m_avoidRadius = radius; }

    // ロビーのステージ。遊び場の南の空に浮かぶ丸い台。ロビーにいる人を横一列に並べて見せる。
    // centerは台の上面の真ん中(y=0)、radiusは台の半径
    void DrawLobbyStage(const Vector3& center, float radius, float timeSeconds);

    // 本物の影: 太陽から見た深度を描き始める(壁・遮蔽物・爆弾積み木はここで描く)。キャラは呼び出し側が続けて描き、
    // 最後に Renderer::EndShadowPass() を呼ぶ。影を使わない設定・光の向きが無い時はfalse(何もしない)
    bool BeginShadowPass(const std::vector<BombLook>& bombs);

private:
    struct Piece
    {
        std::unique_ptr<CBoxMesh>      mesh;
        std::unique_ptr<CMeshRenderer> renderer;
        Vector3 center;                                  // 箱の真ん中(見た目の高さの倍率を掛けた後)
        bool    isGround = false;                        // 地面(影を落とす側には入れない)
        Vector3 size;                                    // 箱の大きさ(見た目の高さの倍率を掛けた後。足元の接地の影の広さに使う)
        int     lookKind = 0;                            // ポップ柄の種類(0=床 1=外周の壁 2=中の壁 3=拠点の壁 4=遮蔽物)
        Color   lookTint = Color(1.0f, 1.0f, 1.0f, 1.0f); // 遮蔽物の色(積み木のように箱ごとに違うパステル色)
    };
    std::vector<Piece> m_pieces;      // 地面・壁・遮蔽物
    CMaterial m_worldMaterial;        // マップの共通マテリアル(ポップ柄の種類と色は、物ごとにSpecularへ入れて送り直す)
    MATERIAL  m_worldMaterialDesc{};  // その中身

    // ---- Build の部品(作る物ごと。呼ぶ順は Build を見る) ----
    Piece MakeBoxPiece(float width, float height, float depth, const Color& color, const Vector3& center);  // 箱1つ分の部品
    void CreateWorldMaterial();                                          // 地面・壁の共通の色
    void BuildGround();                                                  // 地面と土台
    void BuildWalls(float wallHeightScale, float outerWallHeightScale);  // 壁・遮蔽物
    void FitShadowBounds();                                              // 本物の影で囲む範囲
    void BuildBaseZone();                                                // 拠点の円盤
    void BuildSharedShapes();                                            // 使い回す形(円盤・箱・球)
    void CreatePropMaterials();                                          // 足元の影・落とし穴・爆弾・ばね床の色
    void BuildPits();                                                    // 落とし穴のくぼみ

    std::unique_ptr<CCylinderMesh> m_zoneMesh;      // 拠点の円盤
    std::unique_ptr<CMeshRenderer> m_zoneRenderer;
    CMaterial m_zoneMaterial;
    Vector3 m_zoneCenter;
    float   m_zoneRadius = 1.0f;

    std::unique_ptr<CCylinderMesh> m_discMesh;      // 半径1mの薄い円盤(足元の影・落とし穴・ばね床に使い回す)
    std::unique_ptr<CMeshRenderer> m_discRenderer;
    std::unique_ptr<CCylinderMesh> m_springDiscMesh;  // ばね床用の白い円盤(黒い円盤だと、色を掛けても黒く見えてしまうため)
    std::unique_ptr<CMeshRenderer> m_springDiscRenderer;
    std::unique_ptr<CBoxMesh>      m_boxMesh;       // 一辺1mの箱(爆弾積み木)
    std::unique_ptr<CMeshRenderer> m_boxRenderer;
    std::unique_ptr<CSphereMesh>   m_ballMesh;      // 半径1mの球(爆弾の導火線の玉)
    std::unique_ptr<CMeshRenderer> m_ballRenderer;
    std::unique_ptr<CSphereMesh>   m_smoothBallMesh;  // 半径1mのなめらかな球(雲・風船。大きく描くので細かく分ける)
    std::unique_ptr<CMeshRenderer> m_smoothBallRenderer;
    CMaterial m_backdropMaterial;                      // 空の飾りの色(物ごとに入れ直す)
    Vector3 m_avoidCenter;                             // 空の飾りを置かない円の真ん中
    float   m_avoidRadius = -1.0f;                     // その半径(負なら無し)
    // ---- 空の飾り・ロビーのステージの部品(飾りごと) ----
    void SetDecorColor(const Color& c, float emit);                          // 色を入れる(emit=自分で光る強さ)
    void DrawDecorMesh(CMeshRenderer& renderer, Matrix4x4 world);            // 決まった形を world の置き方で描く
    void DecorBall(const Vector3& pos, const Vector3& scale);                // なめらかな球
    void DecorCylinder(const Vector3& bottom, float radius, float height);   // 円柱(bottom=底の真ん中)
    bool BackdropAvoided(const Vector3& p, float extra) const;               // 置かない円にかかるか
    // 飾りごと(center=遊び場の真ん中、reach=ここより外に置く距離(m)、timeSeconds=動かすための時刻)
    void DrawCloudSea(const Vector3& center, float reach, float timeSeconds);         // 雲の海
    void DrawRisingBalloons(const Vector3& center, float reach, float timeSeconds);   // 昇る風船
    void DrawFloatingIslands(const Vector3& center, float reach, float timeSeconds);  // 浮島
    void DrawRainbow(const Vector3& center, float reach);                             // 虹
    void DrawHotAirBalloons(const Vector3& center, float reach, float timeSeconds);   // 気球
    void DrawFenceBunting(float timeSeconds);                                         // 柵の上の柱と旗
    void DrawAirplane(const Vector3& center, float reach, float timeSeconds);         // 飛行機
    CMaterial m_blobMaterial, m_bombMaterial;
    CMaterial m_holeMaterial, m_holeRimMaterial, m_fuseMaterial, m_springMaterial, m_springTopMaterial;

    // 落とし穴のくぼみ: 穴ごとに、内向きの筒の壁・暗い底・ふちの輪を1つの形にまとめて作る(置き場所はワールド座標のまま)。
    // 床はシェーダーで穴の中を抜くので、落ちていく人は穴の中へ沈んで見え、底より下(床の裏側)は壁と底に隠れて見えない
    std::vector<std::unique_ptr<CMesh>>         m_pitMeshes;
    std::vector<std::unique_ptr<CMeshRenderer>> m_pitRenderers;
    CMaterial m_pitMaterial;  // 頂点の色(上は明るい紫、下ほど暗い)をそのまま使う、光をあまり受けない色
    void SetHoleCutout(bool on);  // マップの床を描く間だけ、穴の円をシェーダーへ送る(onでなければ0個にする)

    Vector3 m_shadowCenter;           // 本物の影で囲む範囲(壁・遮蔽物を全部囲む円)
    float   m_shadowRadius = 40.0f;
};

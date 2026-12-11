#pragma once

/**
 * @file Renderer.h
 * @brief DirectXレンダリングで使用する各種構造体とRendererクラスの宣言
 */

#include "CommonTypes.h"
#include "NonCopyable.h"
#include <d3d11.h>
#include <io.h>
#include <string>
#include <vector>
#include <wrl/client.h>

 // リンクすべき外部ライブラリ
// directxtk.lib はリンクしない。DirectXTKから使うのは数学の型(SimpleMath)だけで、ヘッダーで足りる。
// ライブラリにしか無い定数(Vector3::Zero など)は system/Core/SimpleMathConstants.cpp に置いている
#pragma comment(lib,"d3d11.lib")

/**
 * @struct WEIGHT
 * @brief ボーンの影響情報を保持する構造体
 */
struct WEIGHT {
    std::string bonename;   ///< ボーン名
    std::string meshname;   ///< メッシュ名
    float weight;           ///< ウェイト値
    int vertexindex;        ///< 頂点インデックス
};

/**
 * @struct BONE
 * @brief ボーン1本の情報(assimpの形を、DirectXの行列の形にした物)
 */
struct BONE
{
    std::string bonename;          ///< ボーン名
    std::string meshname;          ///< メッシュ名
    std::string armaturename;      ///< アーマチュア名
    Matrix4x4 Matrix{};            ///< 親子関係を考慮した行列
    Matrix4x4 AnimationMatrix{};   ///< 自分の変形のみを考慮した行列
    Matrix4x4 OffsetMatrix{};      ///< ボーンオフセット行列
    int idx=0;                     ///< 配列中のインデックス
    std::vector<WEIGHT> weights;   ///< このボーンが影響を与える頂点とウェイト値のリスト
};

/**
 * @struct VERTEX_3D
 * @brief ３次元頂点データを格納する構造体
 */
struct VERTEX_3D
{
    Vector3 Position;            ///< 頂点の座標
    Vector3 Normal;              ///< 法線ベクトル
    Color Diffuse;               ///< 拡散反射色
    Vector2 TexCoord;            ///< テクスチャ座標
    int BoneIndex[4];            ///< ボーンインデックス（最大4つ）
    float BoneWeight[4];         ///< 各ボーンのウェイト値
    std::string BoneName[4];     ///< 各ボーンの名前
    int bonecnt = 0;             ///< 影響を与えるボーン数
};

/**
 * @struct MATERIAL
 * @brief マテリアル情報を保持する構造体
 */
struct MATERIAL
{
    Color Ambient;         ///< アンビエント色
    Color Diffuse;         ///< 拡散反射色
    Color Specular;        ///< 鏡面反射色
    Color Emission;        ///< 自己発光色
    float Shiness=0.0f;    ///< 光沢度
    BOOL TextureEnable=FALSE;    ///< テクスチャ使用フラグ
    float Dummy[2]{};      ///< 予備領域
};

/**
 * @struct LIGHT
 * @brief 平行光源の情報を保持する構造体
 */
struct LIGHT
{
    BOOL Enable;           ///< ライトの有効/無効フラグ
    BOOL Dummy[3];         ///< パディング用（ダミー）
    Vector4 Direction;     ///< 光の方向
    Color Diffuse;         ///< 拡散光の色
    Color Ambient;         ///< 環境光の色
};

/**
 * @struct STYLE
 * @brief 画面全体の見た目(トゥーン調の陰影・空・霧・マップの模様)の設定。シェーダーのb7に送る
 * @details HLSL側(toonCommon.hlsl)と並び順を揃えること(16バイト区切り)
 */
struct STYLE
{
    Vector4 CameraPos;         ///< カメラの位置(霧・リムライト・空の方向の計算に使う)
    Color   SkyTop;            ///< 空の天頂の色
    Color   SkyHorizon;        ///< 空の地平線の色(遠くの霧の色も兼ねる。地面と空の境目がなじむように)
    Color   HemiSky;           ///< 環境光のうち、上(空)から当たる色
    Color   HemiGround;        ///< 環境光のうち、下(地面)から当たる色
    float   FogStart;          ///< 霧がかかり始める距離(m)
    float   FogEnd;            ///< 霧が最大になる距離(m)。FogStart以下なら霧なし
    float   FogMax;            ///< 霧の最大の濃さ(0〜1)
    float   ToonSteps;         ///< 陰影の段数(2〜4程度)
    float   ToonSoftness;      ///< 段の境目のぼかし(0でくっきり)
    float   ToonShadowFloor;   ///< 一番暗い段の明るさ(0〜1)
    float   RimStrength;       ///< 輪郭の縁を明るくする強さ(キャラの見やすさ用)
    float   PatternMode;       ///< マップの模様(0=なし 1=格子 2=市松 3=タイル 4=レンガ/タイル)
    float   PatternScale;      ///< 模様1マスの大きさ(m)
    float   PatternStrength;   ///< 模様の濃さ(0〜1)
    float   DrawMode;          ///< 今描いている物の種類(0=通常 1=マップ(模様を付ける) 2=空)
    float   Time;              ///< 経過時間(秒)。空の雲を流すのに使う

    // 「おもちゃ箱・ジオラマ風」の見た目の設定。強さを0にすると、その効果は付かない
    Color   ShadowTint;        ///< 影の色(rgb)と強さ(a)。影を灰色ではなく青紫寄りにして、トゥーンらしくする
    Color   GunSideTint;       ///< マップの銃の陣営の側の半分にかける色(rgb)と強さ(a)。どちら側にいるか分かるように
    Color   ShieldSideTint;    ///< マップの盾の陣営の側の半分にかける色(rgb)と強さ(a)
    float   Pastel;            ///< マップの色を白に寄せる量(0〜1)。パステル調のやさしい色にする
    float   WallAO;            ///< 壁の根元を暗くする強さ(0〜1)。地面との境目に陰ができて立体的に見える
    float   Clouds;            ///< 空の雲の量(0〜1)
    float   SideTintRange;     ///< マップの真ん中から、陣営の色が最大になるまでの距離(m)
    float   GunSideSign;       ///< 銃の陣営の側がz+側なら1、z-側なら-1(銃の陣営のスポーン地点の位置から決める)
    float   Padding2[3];       ///< 16バイト区切りに揃えるための詰め物

    // 落とし穴のくぼみ: マップの床(DrawMode=1)のうち、この円の中は描かない(穴の中にArenaViewが筒の壁と底を描く)
    Vector4 Holes[8];          ///< 落とし穴(x,z=中心 y=半径)。並びはMapLayout::Holes()と同じ
    Vector4 HoleInfo;          ///< x=穴の数(0なら床を抜かない。ArenaViewがマップの床を描く間だけ入れる)
    // 網目で透かす: カメラが自分のキャラに寄った時、パッと消さずに、細かい網目で間引いて半透明に見せる
    Vector4 Dither;            ///< x=間引く割合(0=そのまま、1=全部消す)。自分のキャラを描く間だけ入れる
};

/**
 * @struct POSTFX
 * @brief 仕上げ(画面全体の輪郭線)の設定。postPS.hlslのb9と並び順を揃えること
 */
struct POSTFX
{
    float   OutlineEnable = 1.0f;     ///< 画面全体の輪郭線を引くか(0/1)
    float   OutlineDarkness = 0.5f;   ///< 線の所の明るさ(0で真っ黒、1で線なし)
    float   DepthThreshold = 0.06f;   ///< 外側の輪郭とみなす、隣との距離の差(割合)
    float   CreaseThreshold = 2.0f;   ///< 折れ目とみなす曲がり具合(キャラのなめらかな面の継ぎ目には線を出さず、壁の角のようなはっきりした角だけに出す)
    float   FadeStart = 35.0f;        ///< この距離(m)から線を薄くし始める
    float   FadeEnd = 90.0f;          ///< この距離(m)で線が消える
    float   Near = 0.1f;              ///< カメラのニアクリップ(m)。カメラが毎フレーム入れる
    float   Far = 1000.0f;            ///< カメラのファークリップ(m)
    float   Width = 1.0f;             ///< 画面の幅(ピクセル)
    float   Height = 1.0f;            ///< 画面の高さ(ピクセル)
    float   PixelAngle = 0.001f;      ///< 1ピクセルぶんの視野の角度(ラジアン)。カメラが毎フレーム入れる
    float   Padding = 0.0f;
    // かわいく見せる線。3つとも別々にチェックで入れ切りできる(既定は3つとも入り)
    float   ThickEnable = 1.0f;       ///< ① 外側は太く・内側は薄く(0/1)。既定で入り
    float   ThickWidth = 2.5f;        ///< ① 外側の線の太さ(ピクセル。物の内側と外側に半分ずつ)
    float   InnerStrength = 0.3f;     ///< ① 内側(折れ目)の線の濃さ(0で消す、1で今と同じ)
    float   ColorEnable = 1.0f;       ///< ② 線を色のある濃い色にする(0/1)。既定で入り
    float   ColorSaturation = 1.8f;   ///< ② 線の色の鮮やかさ(1で下の色のまま、大きいほど鮮やか)
    float   SoftEnable = 1.0f;        ///< ③ 線のふちをぼかす(0/1)。既定で入り
    float   SoftWidth = 1.2f;         ///< ③ ぼかす幅(ピクセル)
    float   Padding2 = 0.0f;
    Vector4 LineTint = Vector4(0.30f, 0.22f, 0.55f, 0.25f);  ///< ② 線に混ぜる色(rgb)と混ぜる割合(a)。紺紫寄り
};

/**
 * @struct SHADOWSETTINGS
 * @brief 本物の影(シャドウマップ)の設定。toonPS.hlslのb8と並び順を揃えること
 */
struct SHADOWSETTINGS
{
    Matrix4x4 LightViewProj;          ///< ワールド座標 → 太陽から見た画面の座標(転置して送る)
    float   Enable = 0.0f;            ///< 影を付けるか(シャドウマップを描いた場面だけ1にする)
    float   Strength = 1.0f;          ///< 影の濃さ(0〜1)
    float   Bias = 0.0015f;           ///< 自分自身の影でまだらにならないよう、深度を少し手前にずらす量
    float   Texel = 1.0f / 2048.0f;   ///< シャドウマップ1マスの大きさ(0〜1の座標で)
};

/**
 * @struct SUBSET
 * @brief メッシュのサブセット（マテリアル毎）情報を保持する構造体
 */
struct SUBSET {
    std::string MtrlName;      ///< マテリアル名
    unsigned int IndexNum = 0; ///< インデックス数
    unsigned int VertexNum = 0;///< 頂点数
    unsigned int IndexBase = 0;///< 開始インデックス
    unsigned int VertexBase = 0;///< 頂点ベース
    unsigned int MaterialIdx = 0;///< マテリアルインデックス
    std::string MeshName;      ///< このサブセットの元になったノード名(パーツ剛体アニメーション用。頭/腕/胴体等の部位名)
};

/**
 * @enum EBlendState
 * @brief ブレンドステートの種類
 */
enum EBlendState {
    BS_NONE = 0,      ///< 半透明合成無し
    BS_ALPHABLEND,    ///< 半透明合成
    BS_ADDITIVE,      ///< 加算合成
    BS_SUBTRACTION,   ///< 減算合成
    MAX_BLENDSTATE    ///< ブレンドステートの最大値
};

/**
 * @struct CBBoneCombMatrix
 * @brief ボーンコンビネーション行列を保持する構造体(シェーダーのb5へ送る)。MAX_BONEは1つのモデルで使えるボーンの数の上限
 */
constexpr int MAX_BONE = 400;
struct CBBoneCombMatrix {
    DirectX::XMFLOAT4X4 BoneCombMtx[MAX_BONE];  ///< ボーンコンビネーション行列の配列
};

/**
 * @class Renderer
 * @brief DirectXレンダリング処理を管理するレンダラクラス
 *
 * Direct3Dのデバイス・コンテキスト・スワップチェーンなどを持ち、描画の準備・始め・終わりと、
 * シェーダーへ送る値(行列・ライト・見た目)の設定をする。全部 static で、ゲームに1つだけ
 */
class Renderer : NonCopyable
{
private:
    static D3D_FEATURE_LEVEL m_FeatureLevel;

    static ComPtr<ID3D11Device> m_Device;
    static ComPtr<ID3D11DeviceContext> m_DeviceContext;
    static ComPtr<IDXGISwapChain> m_SwapChain;
    static ComPtr<ID3D11RenderTargetView> m_RenderTargetView;
    static ComPtr<ID3D11DepthStencilView> m_DepthStencilView;

    static ComPtr<ID3D11Buffer> m_WorldBuffer;
    static ComPtr<ID3D11Buffer> m_ViewBuffer;
    static ComPtr<ID3D11Buffer> m_ProjectionBuffer;
    static ComPtr<ID3D11Buffer> m_MaterialBuffer;
    static ComPtr<ID3D11Buffer> m_LightBuffer;
    static ComPtr<ID3D11Buffer> m_StyleBuffer;  // STYLE(b7)

    static ComPtr<ID3D11DepthStencilState> m_DepthStateEnable;
    static ComPtr<ID3D11DepthStencilState> m_DepthStateDisable;
    static ComPtr<ID3D11DepthStencilState> m_DepthStateReadOnly;  // 深度は比べるが書かない

    // SetCullMode用の遅延生成キャッシュ。添字は D3D11_CULL_MODE - 1 (NONE=0, FRONT=1, BACK=2)
    static ComPtr<ID3D11RasterizerState> m_CullStates[3];
    static ComPtr<ID3D11RasterizerState> m_OutlineRasterState;  // CULL_FRONT + 深度バイアス

    static ComPtr<ID3D11BlendState> m_BlendState[MAX_BLENDSTATE];

    static LIGHT m_Light;
    static STYLE m_Style;

    // --- 場面の描き方(MSAA・仕上げ・本物の影) ---
    // 画面へ直接描かず、一度「別の画像(MSAAでなめらかにする)」に描いてから、仕上げ(輪郭線)をしながら画面へ写す
    static UINT m_SampleCount;                                  ///< MSAAのサンプル数(使えなければ1)
    static ComPtr<ID3D11Texture2D> m_SceneColorTex;             ///< 場面を描く画像(MSAA)
    static ComPtr<ID3D11RenderTargetView> m_SceneRTV;
    static ComPtr<ID3D11Texture2D> m_SceneDepthTex;             ///< 場面の深度(MSAA。仕上げで輪郭線を求めるのに読む)
    static ComPtr<ID3D11ShaderResourceView> m_SceneDepthSRV;
    static ComPtr<ID3D11Texture2D> m_ResolvedTex;               ///< MSAAを1枚にまとめた画像(仕上げで読む)
    static ComPtr<ID3D11ShaderResourceView> m_ResolvedSRV;
    static ComPtr<ID3D11VertexShader> m_PostVS;                 ///< 仕上げのシェーダー
    static ComPtr<ID3D11PixelShader> m_PostPS;
    static ComPtr<ID3D11Buffer> m_PostBuffer;
    static POSTFX m_PostFx;
    // 本物の影: 太陽から見た深度(シャドウマップ)
    static constexpr UINT kShadowMapSize = 2048;                ///< シャドウマップの大きさ(ピクセル)
    static ComPtr<ID3D11Texture2D> m_ShadowTex;
    static ComPtr<ID3D11DepthStencilView> m_ShadowDSV;
    static ComPtr<ID3D11ShaderResourceView> m_ShadowSRV;
    static ComPtr<ID3D11SamplerState> m_ShadowSampler;          ///< 深度を比べて読むサンプラー
    static ComPtr<ID3D11RasterizerState> m_ShadowRaster;        ///< シャドウマップを描く時の設定(傾きに合わせて深度をずらす)
    static ComPtr<ID3D11Buffer> m_ShadowBuffer;
    static SHADOWSETTINGS m_Shadow;
    static bool m_ShadowsWanted;                                ///< 影を使う設定か(調整値)
    static void CreateSceneTargets(UINT width, UINT height);   ///< 場面を描く画像と深度を作る(起動時とリサイズ時)
    static void CreatePostAndShadow();                          ///< 仕上げのシェーダーとシャドウマップを作る(起動時)
    static void UploadShadow();                                 ///< 影の設定をシェーダーへ送る
    // ---- Init の部品(呼ぶ順は Init を見る) ----
    static void CreateDeviceAndSwapChain();                     ///< デバイス・スワップチェーン・画面のレンダーターゲット
    static void SetFullViewport(uint32_t width, uint32_t height);  ///< 画面全体を描く範囲にする(起動時とリサイズ時)
    static void CreateRasterAndBlendStates();                   ///< 裏面を描かない設定・混ぜ方
    static void CreateDepthStates();                            ///< 深度を使う・使わない・比べるだけ
    static void CreateDefaultSampler();                         ///< テクスチャの読み方
    static void CreateConstantBuffers();                        ///< 行列・マテリアル・ライト・見た目の入れ物
    static void InitLightAndMaterial();                         ///< 最初のライトとマテリアル
    static STYLE DefaultStyle();                                ///< 見た目の既定(おもちゃ箱・ジオラマ風)

public:
    static void Init();       // 起動時に1回。描くための物を全部作る
    static void Resize(uint32_t width, uint32_t height);  // ウィンドウの大きさが変わった時に、画面の画像と深度を作り直す

    static void Dispose();    // 終了時に、作った物を全部手放す
    static void Begin();      // 1フレームの描画を始める(場面の画像と深度をクリアする)
    static void End();        // 画面に出す
    static void SetDepthEnable(bool Enable);
    static void SetDepthReadOnly();  // 深度は比べるが書かない(地面に重ねる薄い物用。輪郭線の計算に混ざらないように)
    static void SetWorldMatrix(Matrix4x4* WorldMatrix);
    static void SetViewMatrix(Matrix4x4* ViewMatrix);
    static void SetProjectionMatrix(Matrix4x4* ProjectionMatrix);
    static void SetMaterial(MATERIAL Material);  // 起動時に既定のマテリアルを入れるのに使う(描く物ごとのマテリアルはCMaterialが送る)
    static void SetLight(LIGHT Light);
    // 見た目の設定(STYLE)。GetStyle()で取った値を書き換えてSetStyle()で送る。DrawModeだけ変えたい時はSetDrawModeを使う
    static void SetStyle(const STYLE& style);
    static const STYLE& GetStyle() { return m_Style; }
    // 調整値の保存・読み込み(TuningStore)用に、設定の実体へのアドレスを渡す。値を書き換えた後はSetStyle/SetLightで送り直すこと
    static STYLE& EditStyle() { return m_Style; }
    static LIGHT& EditLight() { return m_Light; }
    static void SetDrawMode(float drawMode);
    static void SetDither(float amount);  ///< 網目で間引く割合(0=そのまま、1=全部消す)を入れる。描き終わったら0に戻す
    static ID3D11Device* GetDevice(void) { return m_Device.Get(); }
    static ID3D11DeviceContext* GetDeviceContext(void) { return m_DeviceContext.Get(); }
    static void SetBlendState(int nBlendState);
    static void SetCullMode(D3D11_CULL_MODE mode);  // カリング面を切り替える(アウトライン描画で表裏を反転させる用)。ステートは遅延生成してキャッシュする
    static void SetCullFrontOutline();              // インバーテッドハル用: CULL_FRONT + 深度バイアス(僅かな重なりを奥へ逃がす)。呼び出し後はSetCullMode(D3D11_CULL_BACK)で戻すこと
    static void SetFillMode(D3D11_FILL_MODE FillMode);

    static LIGHT GetLight();  // 最後に送ったライト

    // --- 場面の描き方(MSAA・仕上げ・本物の影) ---
    // 場面を描き終えた後、画面へ写しながら輪郭線を足す(ImGuiより前に呼ぶ。ImGuiは画面に直接描く)
    static void PostProcess();
    static POSTFX& EditPostFx() { return m_PostFx; }  // 輪郭線の設定(F1「見た目」・調整値の保存用)
    // カメラの深度の範囲と視野角(輪郭線の計算に使う)。カメラが毎フレーム入れる
    static void SetCameraDepthInfo(float nearPlane, float farPlane, float fovYRadians);
    // 本物の影: シャドウマップを描き始める(太陽から見た行列をセットし、深度だけを描く)。描き終えたらEndShadowPassを呼ぶ
    static void BeginShadowPass(const Matrix4x4& lightView, const Matrix4x4& lightProj);
    static void EndShadowPass();
    static bool ShadowsWanted() { return m_ShadowsWanted; }
    static bool* ShadowsWantedPtr() { return &m_ShadowsWanted; }  // 調整値の保存用
    static SHADOWSETTINGS& EditShadow() { return m_Shadow; }     // 影の濃さ・ずらす量(F1「見た目」・調整値の保存用)
    static UINT GetSampleCount() { return m_SampleCount; }
};

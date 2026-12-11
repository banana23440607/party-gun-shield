// トゥーン調(ポップなおもちゃ風)の描画で使う共通定義。
// 明るさはピクセルごとに計算する。頂点ごとに計算すると、大きな壁や地面で陰影がのっぺりし、
// 明暗を段階に分けるトゥーン調もきれいに出せないため。そのために、ワールド座標と法線をピクセルシェーダーへ渡す
#include "common.hlsl"

// 画面全体の見た目の設定(C++側のSTYLE構造体と並び順を揃えること)
struct STYLE
{
    float4 CameraPos;
    float4 SkyTop;
    float4 SkyHorizon;
    float4 HemiSky;
    float4 HemiGround;
    float  FogStart;
    float  FogEnd;
    float  FogMax;
    float  ToonSteps;
    float  ToonSoftness;
    float  ToonShadowFloor;
    float  RimStrength;
    float  PatternMode;
    float  PatternScale;
    float  PatternStrength;
    float  DrawMode;      // 0=通常 1=マップ(模様を付ける) 2=空
    float  Time;          // 経過時間(秒)。雲を流す

    // 「おもちゃ箱・ジオラマ風」用(C++側のSTYLEと並び順を揃えること)。強さ0ならその効果は掛からない
    float4 ShadowTint;      // 影の色(rgb)と強さ(a)
    float4 GunSideTint;     // マップの銃の陣営の側の半分にかける色(rgb)と強さ(a)
    float4 ShieldSideTint;  // マップの盾の陣営の側の半分にかける色(rgb)と強さ(a)
    float  Pastel;          // マップの色を白に寄せる量
    float  WallAO;          // 壁の根元を暗くする強さ
    float  Clouds;          // 空の雲の量
    float  SideTintRange;   // 真ん中から、陣営の色が最大になるまでの距離(m)
    float  GunSideSign;     // 銃の陣営の側がz+なら1、z-なら-1
    float3 Padding2;

    // 落とし穴のくぼみ(C++側のSTYLEと並び順を揃えること)
    float4 Holes[8];   // 落とし穴(x,z=中心 y=半径)
    float4 HoleInfo;   // x=穴の数(0なら床を抜かない)
    float4 Dither;     // x=網目で間引く割合(0=そのまま、1=全部消す)
};

cbuffer StyleBuffer : register(b7)
{
    STYLE Style;
}

struct TOON_PS_IN
{
    float4 Position    : SV_POSITION;
    float4 Diffuse     : COLOR0;
    float2 TexCoord    : TEXCOORD0;
    float3 WorldPos    : TEXCOORD1;
    float3 WorldNormal : TEXCOORD2;
};

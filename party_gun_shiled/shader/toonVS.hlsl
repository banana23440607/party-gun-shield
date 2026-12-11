// トゥーン調の頂点シェーダー(スキン無し。地面・壁・拠点・弾・空の球など)。
// 明るさの計算はピクセルシェーダー(toonPS)で行うので、ここではワールド座標と法線を渡すだけにする
#include "toonCommon.hlsl"

TOON_PS_IN main(in VS_IN In)
{
    TOON_PS_IN Out;

    matrix wvp = mul(World, View);
    wvp = mul(wvp, Projection);

    // 法線は拡大縮小の影響を取り除くため、ワールド行列の逆転置で変換する(箱を引き伸ばした壁でも法線が歪まないように)
    float3x3 normalMatrix = transpose(Inverse3x3(float3x3(
        World._11, World._12, World._13,
        World._21, World._22, World._23,
        World._31, World._32, World._33)));

    Out.Position = mul(In.Position, wvp);
    Out.WorldPos = mul(In.Position, World).xyz;
    Out.WorldNormal = normalize(mul(In.Normal.xyz, normalMatrix));
    Out.Diffuse = In.Diffuse;
    Out.TexCoord = In.TexCoord;
    return Out;
}

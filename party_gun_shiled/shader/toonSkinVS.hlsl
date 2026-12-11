// トゥーン調の頂点シェーダー(ボーンスキニング用。プレイヤーのキャラクター用)。
// 法線にもボーンの変形を掛ける(掛けないと、腕を振るなどでポーズが変わっても陰影が付いてこない)
#include "toonCommon.hlsl"

TOON_PS_IN main(in VSONESKIN_IN In)
{
    TOON_PS_IN Out;

    // 4本までのボーンを重みで混ぜた変形行列
    float4x4 comb = (float4x4)0;
    for (int i = 0; i < 4; i++)
    {
        comb += BoneMatrix[In.BoneIndex[i]] * In.BoneWeight[i];
    }

    float4 skinnedPos = mul(In.Position, comb);
    float3 skinnedNormal = mul(float4(In.Normal.xyz, 0.0), comb).xyz;

    matrix wvp = mul(World, View);
    wvp = mul(wvp, Projection);

    Out.Position = mul(skinnedPos, wvp);
    Out.WorldPos = mul(skinnedPos, World).xyz;
    Out.WorldNormal = normalize(mul(float4(skinnedNormal, 0.0), World).xyz);  // キャラは等倍拡大なのでワールド行列そのままで良い
    Out.Diffuse = In.Diffuse;
    Out.TexCoord = In.TexCoord;
    return Out;
}

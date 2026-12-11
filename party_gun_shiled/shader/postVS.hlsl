// 仕上げ: 画面全体を覆う大きな三角形を1枚描く頂点シェーダー。
// 頂点データは使わず、頂点番号(0,1,2)から画面の外まではみ出す三角形を作る(四角形2枚より継ぎ目が無く軽い)
struct POST_PS_IN
{
    float4 Position : SV_POSITION;
    float2 TexCoord : TEXCOORD0;
};

POST_PS_IN main(uint id : SV_VertexID)
{
    POST_PS_IN Out;
    float2 uv = float2((id << 1) & 2, id & 2);  // (0,0) (2,0) (0,2)
    Out.Position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    Out.TexCoord = uv;
    return Out;
}

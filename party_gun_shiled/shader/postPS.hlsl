// 仕上げ: 一度別の画像に描いた画面を、画面へ写しながら輪郭線を足すピクセルシェーダー。
// 輪郭線は深度(カメラからの距離)だけから求める:
// - 物の外側の輪郭: 隣のピクセルの方がずっと遠い(=こちらが手前の物の端)なら線を引く。手前の物の側にだけ引くので、線が太りすぎない
// - 折れ目(壁の角・箱と床の境目など): 平らな面なら「距離の逆数」は画面上でまっすぐ変わる。その曲がり具合が大きい所に線を引く
// 線は黒ではなく、下の色を暗くした色にする(色付きの線で、絵本・アニメのようなやさしい見た目にする)
// かわいく見せる線: 次の3つを別々に入れ切りできる。3つとも切りなら、ふつうの輪郭線
// ① 外側は太く・内側(折れ目)は薄く  ② 線を色のある濃い色にする  ③ 線のふちをぼかす

struct POST_PS_IN
{
    float4 Position : SV_POSITION;
    float2 TexCoord : TEXCOORD0;
};

cbuffer PostBuffer : register(b9)
{
    float  OutlineEnable;    // 輪郭線を引くか(0/1)
    float  OutlineDarkness;  // 線の所の明るさ(0で真っ黒、1で線なし)
    float  DepthThreshold;   // 外側の輪郭とみなす距離の差(割合)
    float  CreaseThreshold;  // 折れ目とみなす曲がり具合
    float  FadeStart;        // この距離(m)から線を薄くし始める
    float  FadeEnd;          // この距離(m)で線が消える
    float  Near;             // カメラのニアクリップ(m)
    float  Far;              // カメラのファークリップ(m)
    float2 Size;             // 画面の大きさ(ピクセル)
    float  PixelAngle;       // 1ピクセルぶんの視野の角度(ラジアン。距離によらず折れ目の強さを揃えるのに使う)
    float  Padding;
    float  ThickEnable;      // ① 外側は太く・内側は薄く(0/1)
    float  ThickWidth;       // ① 外側の線の太さ(ピクセル。物の内側と外側に半分ずつ)
    float  InnerStrength;    // ① 内側(折れ目)の線の濃さ(0で消す、1で今と同じ)
    float  ColorEnable;      // ② 線を色のある濃い色にする(0/1)
    float  ColorSaturation;  // ② 線の色の鮮やかさ(1で下の色のまま)
    float  SoftEnable;       // ③ 線のふちをぼかす(0/1)
    float  SoftWidth;        // ③ ぼかす幅(ピクセル)
    float  Padding2;
    float4 LineTint;         // ② 線に混ぜる色(rgb)と混ぜる割合(a)
};

Texture2D g_Scene : register(t0);           // 描き終えた画面(なめらかにした後)
Texture2DMS<float> g_Depth : register(t1);  // 深度(なめらかにする前の、ピクセルごとの値)

// 深度バッファの値(0〜1)を、カメラからの距離(m)に直す
float LinearZ(float d)
{
    return Near * Far / (Far - d * (Far - Near));
}

float DepthAt(int2 p)
{
    p = clamp(p, int2(0, 0), int2(Size) - 1);
    return g_Depth.Load(p, 0);
}

// 折れ目(壁の角など)の線の強さ。上下左右の距離から求める
// 距離の逆数の2階差分(平らな面では0)。z/ピクセル角を掛けて、遠くでも近くでも同じ曲がりなら同じ強さにする
float CreaseAt(float zc, float zl, float zr, float zu, float zd)
{
    float farthest = max(max(zl, zr), max(zu, zd));  // 上下左右で一番遠い距離
    float nearest = min(min(zl, zr), min(zu, zd));   // 上下左右で一番近い距離
    float wc = 1.0 / zc;
    float lap = abs(1.0 / zl + 1.0 / zr - 2.0 * wc) + abs(1.0 / zu + 1.0 / zd - 2.0 * wc);
    float crease = saturate((lap * zc / max(PixelAngle, 1e-6) - CreaseThreshold) * 2.0);
    // 外側の輪郭の所(隣との距離の差が大きい所)では数えない(奥側にも線が出て太くなるのを防ぐ)
    float steady = 1.0 - saturate(((max(farthest - zc, zc - nearest)) / zc - DepthThreshold) * 12.0);
    return crease * steady;
}

// 線の色を決める。base = 線を引く物の色。
// ②が切りなら「暗くするだけ」。入りなら鮮やかさを上げてから暗くし、紺紫を少し混ぜる(灰色にくすまない)
float3 LineColor(float3 base)
{
    if (ColorEnable < 0.5)
    {
        return base * OutlineDarkness;
    }
    float luma = dot(base, float3(0.299, 0.587, 0.114));             // 明るさ
    float3 vivid = saturate(lerp(luma.xxx, base, ColorSaturation));  // 鮮やかにした色
    float3 dark = vivid * OutlineDarkness;                           // それを暗くした色
    return lerp(dark, LineTint.rgb, LineTint.a);                     // 紺紫を少し混ぜる
}

// 太い線・ぼかした線(①か③が入りの時)。周りの円の中を調べ、物の端からの近さで線の濃さを決める。
// ①が入りなら、物の内側と外側に半分ずつ線を伸ばす(外側に伸びた分は手前の物の色で塗るので、ステッカーのふちのように見える)
// 戻り値: xy = 線を引く物(手前側)のピクセル、z = その物の距離、w = 線の濃さ
float4 WideEdge(int2 p, float zc)
{
    float reach = (ThickEnable > 0.5) ? ThickWidth * 0.5 : 1.0;  // 内側: 端からこの距離までは濃さ1(①が切りなら今と同じ1ピクセル)
    float outReach = (ThickEnable > 0.5) ? ThickWidth * 0.5 : 0.0;  // 外側(奥の物の上)に伸ばす距離。①が切りなら伸ばさない
    float soft = (SoftEnable > 0.5) ? SoftWidth : 0.0;          // ③: その先、この幅で薄くなって消える
    int r = min((int)ceil(max(reach, outReach) + soft), 4);      // 調べる円の半径(重くならないよう4ピクセルまで)

    float best = 0.0;          // 一番強い線の濃さ
    float2 nearPos = float2(p); // その線を引く物(手前側)のピクセル
    float nearZ = zc;          // その物の距離(遠くの線を薄くするのに使う)
    [loop] for (int y = -r; y <= r; y++)
    {
        [loop] for (int x = -r; x <= r; x++)
        {
            float d = length(float2(x, y));  // 調べるピクセルまでの距離
            if (d < 0.5 || d > r + 0.01) continue;
            int2 q = p + int2(x, y);
            float zq = LinearZ(DepthAt(q));
            // 内側: 隣の方が遠い → こちらは手前の物の端の内側
            float inner = saturate(((zq - zc) / zc - DepthThreshold) * 12.0);
            float covIn = (soft > 0.0) ? 1.0 - smoothstep(reach, reach + soft, d) : (d <= reach + 0.01 ? 1.0 : 0.0);
            float sIn = inner * covIn;
            if (sIn > best) { best = sIn; nearPos = float2(p); nearZ = zc; }
            // 外側: 隣の方が手前 → こちらは手前の物の端のすぐ外(奥の物や空の上)
            if (outReach > 0.0)
            {
                float outer = saturate(((zc - zq) / zq - DepthThreshold) * 12.0);
                float covOut = (soft > 0.0) ? 1.0 - smoothstep(outReach, outReach + soft, d) : (d <= outReach + 0.01 ? 1.0 : 0.0);
                float sOut = outer * covOut;
                if (sOut > best) { best = sOut; nearPos = float2(q); nearZ = zq; }
            }
        }
    }
    return float4(nearPos, nearZ, best);
}

float4 main(in POST_PS_IN In) : SV_Target
{
    int2 p = int2(In.Position.xy);
    float3 color = g_Scene.Load(int3(p, 0)).rgb;
    if (OutlineEnable < 0.5)
    {
        return float4(color, 1.0);
    }

    float dc = DepthAt(p);
    bool sky = dc >= 0.99999;                           // 空(何も描かれていない所)
    bool wide = ThickEnable > 0.5 || SoftEnable > 0.5;  // ①か③が入り = 太い線・ぼかした線の計算をする
    if (sky && !wide)
    {
        return float4(color, 1.0);  // ①③が切り: 空には線を引かない
    }
    float zc = LinearZ(dc);  // このピクセルの距離(m)

    if (wide)
    {
        // 外側の輪郭(太い・ぼかした線)。外側へ伸ばす時は、空の上にも線が出る
        float4 w = WideEdge(p, zc);
        float3 base = g_Scene.Load(int3(int2(w.xy), 0)).rgb;  // 線を引く物(手前側)の色
        float sEdge = w.w * (1.0 - smoothstep(FadeStart, FadeEnd, w.z));  // 遠くの物の線は薄く
        // 内側(折れ目)の線: ①が入りなら薄くする
        float crease = 0.0;
        if (!sky)
        {
            float zl = LinearZ(DepthAt(p + int2(-1, 0)));
            float zr = LinearZ(DepthAt(p + int2(1, 0)));
            float zu = LinearZ(DepthAt(p + int2(0, -1)));
            float zd = LinearZ(DepthAt(p + int2(0, 1)));
            crease = CreaseAt(zc, zl, zr, zu, zd) * ((ThickEnable > 0.5) ? InnerStrength : 1.0);
            crease *= 1.0 - smoothstep(FadeStart, FadeEnd, zc);
        }
        // 強い方の線を引く(外側の線は手前の物の色から、折れ目の線はこのピクセルの色から作る)
        float3 lineCol = (sEdge >= crease) ? LineColor(base) : LineColor(color);
        float edge = max(sEdge, crease);
        return float4(lerp(color, lineCol, edge), 1.0);
    }

    // ここから下は細い線(①③が切りの時)
    float zl = LinearZ(DepthAt(p + int2(-1, 0)));
    float zr = LinearZ(DepthAt(p + int2(1, 0)));
    float zu = LinearZ(DepthAt(p + int2(0, -1)));
    float zd = LinearZ(DepthAt(p + int2(0, 1)));

    // 外側の輪郭: 隣の方が十分遠ければ、こちら(手前の物の端)に線
    float farthest = max(max(zl, zr), max(zu, zd));
    float silhouette = saturate(((farthest - zc) / zc - DepthThreshold) * 12.0);

    // 折れ目
    float crease = CreaseAt(zc, zl, zr, zu, zd);

    // 遠くの線は薄くして消す(遠くが線だらけでうるさくならないように)
    float fade = 1.0 - smoothstep(FadeStart, FadeEnd, zc);
    float edge = max(silhouette, crease) * fade;
    // ②が切りなら color * Darkness と同じ
    return float4(lerp(color, LineColor(color), edge), 1.0);
}

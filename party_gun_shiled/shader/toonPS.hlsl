// トゥーン調のピクセルシェーダー。
// - 陰影: 平行光源の当たり具合を数段階に分けてアニメ調にする(段の境目は少しだけぼかす)
// - 環境光: 上からは空の色、下からは地面の色で照らす(影側がのっぺり灰色にならない)
// - リムライト: 視線とほぼ直角の面(輪郭付近)を少し明るくし、キャラを背景から浮かせる
// - 霧: 遠くほど地平線の色に溶かして奥行きを出す
// - マップの模様(DrawMode=1): 画像を使わず、ワールド座標から格子・市松・タイル・レンガを描く。
//   箱をどの大きさに引き伸ばしても模様の大きさが揃う
// - 空(DrawMode=2): カメラから見た方向で、地平線→天頂へ色を変え、太陽のまわりを明るくする
#include "toonCommon.hlsl"

Texture2D g_Texture : register(t0);
SamplerState g_SamplerState : register(s0);

// 本物の影: 太陽から見た深度(シャドウマップ)と比べて、日なたか影かを決める
cbuffer ShadowBuffer : register(b8)
{
    matrix LightViewProj;  // ワールド座標 → 太陽から見た画面の座標
    float  ShadowEnable;   // 影を付けるか(0/1。シャドウマップを描いた場面だけ1になる)
    float  ShadowStrength; // 影の濃さ(0〜1)
    float  ShadowBias;     // 自分自身の影でまだらにならないよう、深度を少し手前にずらす量
    float  ShadowTexel;    // シャドウマップ1マスの大きさ(0〜1の座標で)
};
Texture2D<float> g_ShadowMap : register(t1);
SamplerComparisonState g_ShadowSampler : register(s1);

// 日なたなら1、影なら0。ふちは周り3×3マスを平均して少しぼかす
float ShadowVisibility(float3 worldPos)
{
    if (ShadowEnable < 0.5)
    {
        return 1.0;
    }
    float4 lp = mul(float4(worldPos, 1.0), LightViewProj);
    float3 ndc = lp.xyz / lp.w;
    float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    if (any(uv < 0.0) || any(uv > 1.0) || ndc.z > 1.0)
    {
        return 1.0;  // シャドウマップの範囲の外は日なた扱い
    }
    float sum = 0.0;
    [unroll]
    for (int y = -1; y <= 1; y++)
    {
        [unroll]
        for (int x = -1; x <= 1; x++)
        {
            sum += g_ShadowMap.SampleCmpLevelZero(g_ShadowSampler, uv + float2(x, y) * ShadowTexel, ndc.z - ShadowBias);
        }
    }
    return sum / 9.0;
}

// 格子の線の濃さ(0=線の上、1=線から離れている)。画面上の線の太さが距離で変わらないよう、fwidthで太さを揃える
float GridLine(float2 uv, float width)
{
    float2 d = abs(frac(uv - 0.5) - 0.5) / max(fwidth(uv), 1e-4);
    return saturate(min(d.x, d.y) - width);
}

float Hash(float2 c)
{
    return frac(sin(dot(c, float2(12.9898, 78.233))) * 43758.5453);
}

// なめらかな乱数(格子の角に乱数を置き、間をなめらかにつなぐ)。雲の形に使う
float ValueNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    float a = Hash(i);
    float b = Hash(i + float2(1.0, 0.0));
    float c = Hash(i + float2(0.0, 1.0));
    float d = Hash(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

// マップの模様。返り値は色に掛ける明るさ(1で模様なし)
float PatternValue(float3 worldPos, float3 normal)
{
    // 面の向きに合わせて、模様を貼る平面を選ぶ(床はxz、東西向きの壁はzy、南北向きの壁はxy)
    float3 an = abs(normal);
    bool isFloor = (an.y >= an.x && an.y >= an.z);
    float2 uv = isFloor ? worldPos.xz : (an.x >= an.z ? worldPos.zy : worldPos.xy);
    uv /= max(Style.PatternScale, 0.01);

    int mode = (int)(Style.PatternMode + 0.5);
    float v = 1.0;
    if (mode == 1)
    {
        // 格子: 細い線だけを暗くする
        v = lerp(0.6, 1.0, GridLine(uv, 0.5));
    }
    else if (mode == 2)
    {
        // 市松: マスごとに明るさを交互に変える
        float2 c = floor(uv);
        v = (fmod(abs(c.x + c.y), 2.0) < 0.5) ? 0.82 : 1.0;
    }
    else if (mode == 3)
    {
        // タイル: 目地の線 + マスごとに少しだけ明るさをばらつかせる
        float2 c = floor(uv);
        v = (0.88 + 0.12 * Hash(c)) * lerp(0.65, 1.0, GridLine(uv, 0.8));
    }
    else if (mode == 4)
    {
        // 壁はレンガ(横長で段ごとに半分ずらす)、床はタイル
        if (!isFloor)
        {
            uv.x *= 0.5;
            float row = floor(uv.y);
            uv.x += fmod(abs(row), 2.0) * 0.5;
        }
        float2 c = floor(uv);
        v = (0.88 + 0.12 * Hash(c)) * lerp(0.6, 1.0, GridLine(uv, 0.8));
    }
    else if (mode == 5)
    {
        // やさしい模様(おもちゃ箱・ジオラマ風): 床は大きめのマスを薄く交互に、壁は横長の板を薄い目地で区切る。
        // どちらも明暗の差を小さくし、線もぼかして、リアルなレンガより「おもちゃのブロック」に見せる
        if (isFloor)
        {
            float2 c = floor(uv);
            float checker = (fmod(abs(c.x + c.y), 2.0) < 0.5) ? 0.95 : 1.0;
            v = checker * lerp(0.9, 1.0, GridLine(uv, 2.5));
        }
        else
        {
            uv.x *= 0.35;
            v = lerp(0.9, 1.0, GridLine(uv, 2.5));
        }
    }
    return lerp(1.0, v, saturate(Style.PatternStrength));
}

// 丸の濃さ(1=丸の中、0=外)。画面上で縁がギザギザにならないよう、fwidthで縁を少しぼかす
float Disc(float2 p, float2 c, float r)
{
    float d = length(p - c);
    float w = max(fwidth(d), 1e-4);
    return 1.0 - smoothstep(r - w, r + w, d);
}

// ポップ柄(おもちゃ箱・ジオラマ風): 無地だと味気ないので、物の種類ごとに違う柄を描く。
// kind: 0=床 1=外周の壁 2=中の壁 3=拠点の壁 4=遮蔽物(C++側で物ごとに決め、マテリアルのSpecular.aで渡す)
// tint: 遮蔽物の色(積み木のように箱ごとに違うパステル色。Specular.rgbで渡す)
float3 PopPattern(float3 base, float3 wp, float3 N, int kind, float3 tint)
{
    float3 an = abs(N);
    bool isTop = (an.y >= an.x && an.y >= an.z);  // 上を向いた面か
    float along = (an.x >= an.z) ? wp.z : wp.x;    // 壁の横方向の位置
    float h = wp.y;                                 // 高さ

    if (kind == 4)
    {
        // 遮蔽物: 積み木のように箱ごとに違うパステル色 + 段ごとに半分ずらした水玉
        float3 col = tint;
        float2 uv = (isTop ? wp.xz : float2(along, h)) / 0.5;
        uv.x += fmod(abs(floor(uv.y)), 2.0) * 0.5;
        col = lerp(col, lerp(col, float3(1.0, 1.0, 1.0), 0.5), Disc(frac(uv), float2(0.5, 0.5), 0.17));
        return col;
    }
    if (kind == 0 || isTop)
    {
        // 床(と壁の上面): 2mの大きなマスを2色で交互 + 明るいマスの真ん中に水玉 + ところどころに小さな花
        float2 uv = wp.xz / 2.0;
        float2 c = floor(uv);
        float2 f = frac(uv);
        bool odd = fmod(abs(c.x + c.y), 2.0) > 0.5;
        float3 col = odd ? base * 0.92 : lerp(base, float3(1.0, 1.0, 1.0), 0.06);
        col *= lerp(0.9, 1.0, GridLine(uv, 1.5));  // マスの目地(ぼかした細い線)
        if (!odd)
        {
            col = lerp(col, lerp(base, float3(1.0, 1.0, 1.0), 0.35), Disc(f, float2(0.5, 0.5), 0.11) * 0.8);
        }
        // 花: 床のマスのうち2割くらい、マスの中のばらばらな位置に、5枚の花びらと黄色い真ん中
        float flowerHash = Hash(c + 7.3);
        if (kind == 0 && flowerHash > 0.8)
        {
            float2 fc = float2(0.2 + 0.6 * Hash(c + 1.1), 0.2 + 0.6 * Hash(c + 2.2));
            float petals = 0.0;
            [unroll]
            for (int i = 0; i < 5; i++)
            {
                float a = (float)i * 1.2566 + flowerHash * 6.28;
                petals = max(petals, Disc(f, fc + float2(cos(a), sin(a)) * 0.045, 0.034));
            }
            float3 petalColor = (Hash(c + 3.3) > 0.5) ? float3(1.0, 0.82, 0.9) : float3(1.0, 1.0, 0.95);
            col = lerp(col, petalColor, petals);
            col = lerp(col, float3(1.0, 0.82, 0.3), Disc(f, fc, 0.026));
        }
        return col;
    }
    if (kind == 1)
    {
        // 外周の壁: 子ども部屋の壁紙のように、明るいしまに白い水玉を並べた縦じま。
        // 下の方は濃い色の腰板で、その上の縁を丸い波(フリル)にして、白いふち取りを付ける
        float stripe = frac(along / 1.0);
        bool lightStripe = stripe < 0.5;
        float3 col = lightStripe ? lerp(base, float3(1.0, 1.0, 1.0), 0.22) : base;
        if (lightStripe)
        {
            // 明るいしま(幅0.5m)の真ん中に、0.5mおきの白い水玉(位置はm単位。しまの中の横位置と、0.5mごとの高さ)
            float2 cell = float2(stripe, frac(h / 0.5) * 0.5);
            col = lerp(col, float3(1.0, 1.0, 1.0), Disc(cell, float2(0.25, 0.25), 0.09) * 0.85);
        }
        // 腰板のフリル: 0.4mごとに半円が上へふくらむ縁
        const float skirt = 0.6;                         // 腰板の高さ(m)
        float seg = frac(along / 0.4) - 0.5;             // 半円の真ん中からの横のずれ(-0.5〜0.5)
        float bump = sqrt(max(0.0, 0.25 - seg * seg)) * 0.4;  // その位置での半円の高さ(最大0.2m)
        float edge = skirt + bump;                       // 腰板の上の縁の高さ
        float aa = max(fwidth(h), 1e-4) * 1.5;
        float skirtMix = 1.0 - smoothstep(edge - aa, edge + aa, h);
        col = lerp(col, base * 0.8, skirtMix);
        col = lerp(col, float3(1.0, 1.0, 1.0), (1.0 - smoothstep(0.025, 0.025 + aa, abs(h - edge))) * 0.9);  // 白いふち取り
        return col;
    }
    // 中の壁・拠点の壁: 角の丸いおもちゃのレンガ。レンガごとに、もも・ミント・レモンのどれかを少し混ぜて色をばらつかせ、
    // 上の方を明るくしてぷっくり見せる。レンガの間(目地)は少し暗くする
    const float2 brickSize = float2(1.2, 0.6);           // レンガ1個の幅と高さ(m)
    float2 uv = float2(along, h) / brickSize;
    uv.x += fmod(abs(floor(uv.y)), 2.0) * 0.5;           // 段ごとに半分ずらす
    float2 c = floor(uv);
    float2 p = (frac(uv) - 0.5) * brickSize;             // レンガの真ん中からの位置(m)
    float2 halfSize = brickSize * 0.5 - 0.045;           // 目地の分だけ小さく
    const float corner = 0.14;                           // 角の丸み(m)
    float2 q = abs(p) - (halfSize - corner);
    float sdf = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - corner;  // レンガの縁からの距離(内側がマイナス)
    float aa = max(fwidth(sdf), 1e-4);
    float inside = 1.0 - smoothstep(-aa, aa, sdf);

    float pick = Hash(c + 4.7);
    float3 candy = (pick < 0.33) ? float3(1.0, 0.78, 0.82) : (pick < 0.66) ? float3(0.75, 0.95, 0.82) : float3(1.0, 0.95, 0.7);
    float3 brick = lerp(base, base * candy * 1.15, 0.45);
    brick *= lerp(1.0, 1.12, smoothstep(0.0, halfSize.y, p.y));  // 上の方を明るく(ぷっくり)
    float3 mortar = base * 0.72;
    return lerp(mortar, brick, inside);
}

float3 SkyColor(float3 dir)
{
    float up = dir.y;
    float3 sky = lerp(Style.SkyHorizon.rgb, Style.SkyTop.rgb, pow(saturate(up), 0.55));
    if (up < 0.0)
    {
        // 地平線より下: 外周の柵が低く、足元の下まで見えるので、暗くせず、
        // 下ほど白っぽいラベンダーにして雲の海の上に浮かんでいるように見せる
        sky = lerp(Style.SkyHorizon.rgb, float3(0.70, 0.74, 0.96), saturate(-up * 2.5));  // (白に寄せるとまぶしかったので、少し濃いラベンダー)
    }

    // 空の水玉: 壁と同じポップな水玉を、空にもうっすら散らす(空だけだと寂しかったため)。
    // 空を平らな天井に見立てて、そこに並べた丸をゆっくり流す。地平線の近くは消す
    if (Style.Clouds > 0.001 && up > 0.0)
    {
        float2 q = dir.xz / (up + 0.25) * 1.4 + float2(Style.Time * 0.01, Style.Time * 0.006);
        float2 cell = floor(q);
        float2 f = frac(q) - 0.5 + (float2(Hash(cell), Hash(cell + 3.1)) - 0.5) * 0.3;  // 並びを少しずらして、手で描いた感じに
        float d = length(f);
        float aa = max(fwidth(d), 1e-4);
        float dotMask = 1.0 - smoothstep(0.16 - aa, 0.16 + aa, d);
        float3 dotColor = (Hash(cell + 7.7) < 0.5) ? float3(1.0, 1.0, 1.0) : float3(1.0, 0.86, 0.95);  // 白と、うすいピンク
        sky = lerp(sky, dotColor, dotMask * 0.22 * smoothstep(0.05, 0.35, up));
    }

    // 太陽: ぼんやりした光の輪と、小さくはっきりした円盤
    float3 toSun = -normalize(Light.Direction.xyz);
    float s = saturate(dot(dir, toSun));
    sky += float3(1.0, 0.95, 0.8) * (pow(s, 48.0) * 0.35 + smoothstep(0.9985, 0.9992, s) * 0.9);

    // 雲: 空を平らな天井に見立てて、そこに貼った模様(なめらかな乱数を重ねたもの)をゆっくり流す。
    // ふちをくっきりさせて、丸っこいアニメ調の雲にする。地平線の近くは薄くして消す
    if (Style.Clouds > 0.001 && up > 0.0)
    {
        float2 p = dir.xz / (up + 0.12) * 0.55 + float2(Style.Time * 0.012, Style.Time * 0.004);
        float n = 0.0;
        float amp = 0.5;
        for (int i = 0; i < 4; i++)
        {
            n += ValueNoise(p) * amp;
            p = p * 2.03 + 17.0;
            amp *= 0.5;
        }
        float cloud = smoothstep(0.62 - Style.Clouds * 0.25, 0.70 - Style.Clouds * 0.25, n) * smoothstep(0.02, 0.25, up);
        float3 cloudColor = lerp(float3(0.86, 0.88, 0.97), float3(1.0, 1.0, 1.0), saturate((n - 0.55) * 3.0));  // 雲の中ほど白く、ふちは少し青み
        sky = lerp(sky, cloudColor, cloud * 0.92);
    }
    return sky;
}

float4 main(in TOON_PS_IN In) : SV_Target
{
    // 網目で透かす: 画面の4×4の点ごとの決まった順番(ベイヤー配列)で、間引く割合の分だけ点を描かない。
    // 半透明の合成と違って深度もそのまま書けるので、体の奥の面が透けて見えることがない
    if (Style.Dither.x > 0.001)
    {
        static const float kBayer[16] = { 0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0 };
        uint2 cell = uint2(In.Position.xy) % 4;                  // 4×4のどの点か
        float threshold = (kBayer[cell.y * 4 + cell.x] + 0.5) / 16.0;  // この点が消え始める割合
        if (threshold < Style.Dither.x) discard;
    }

    // 落とし穴のくぼみ: マップの床と土台の上面のうち、穴の円の中は描かない(穴の中には筒の壁と底を別に描く)。
    // 床の上面(y=0)と土台の上面(y=-0.2)だけを抜くので、壁などには影響しない
    if (Style.DrawMode > 0.5 && Style.DrawMode < 1.5 && Style.HoleInfo.x > 0.5 && In.WorldPos.y > -0.25 && In.WorldPos.y < 0.02)
    {
        int holeCount = min((int)(Style.HoleInfo.x + 0.5), 8);  // 穴の数
        for (int h = 0; h < holeCount; h++)
        {
            float2 d = In.WorldPos.xz - Style.Holes[h].xz;
            if (dot(d, d) < Style.Holes[h].y * Style.Holes[h].y) discard;
        }
    }

    // 拠点(DrawMode=3、ポップ柄): ゆっくり回る放射状のしま・オレンジと白の破線の縁・真ん中の印。
    // 銃の陣営が制圧した分だけ、真ん中からオレンジに塗られていく(どこまで取られたかが地面を見ても分かる)。
    // Material.Specularに x,y=拠点の中心(x,z) z=半径 w=制圧の進み(0〜1) を入れて送ってもらう
    if (Style.DrawMode > 2.5)
    {
        float2 d = In.WorldPos.xz - Material.Specular.xy;
        float r = length(d) / max(Material.Specular.z, 0.01);  // 0=真ん中 1=縁
        float turn = atan2(d.y, d.x) / 6.2832;                  // 角度(1周で1)
        float aa = max(fwidth(r), 1e-4);                        // 縁をなめらかにする幅
        float aaTurn = max(fwidth(turn * 16.0), 1e-3);

        // 放射状のしま(レモン色とクリーム色を交互に。ゆっくり回る)
        float stripe = frac(turn * 16.0 + Style.Time * 0.03);
        float stripeMix = smoothstep(0.5 - aaTurn, 0.5 + aaTurn, stripe) - smoothstep(1.0 - aaTurn, 1.0, stripe);
        float3 col = lerp(float3(1.0, 0.86, 0.42), float3(1.0, 0.97, 0.84), stripeMix);

        // 制圧の進み: 真ん中から、銃の陣営の色(やさしいオレンジ)で塗られていく
        float progress = saturate(Material.Specular.w);
        col = lerp(col, col * float3(1.0, 0.72, 0.55), 1.0 - smoothstep(progress - aa, progress + aa, r));

        // 縁: 白い帯の上に、オレンジと白の破線がゆっくり回る
        float dash = frac(turn * 28.0 - Style.Time * 0.08);
        float aaDash = max(fwidth(turn * 28.0), 1e-3);
        float dashMix = smoothstep(0.5 - aaDash, 0.5 + aaDash, dash) - smoothstep(1.0 - aaDash, 1.0, dash);
        float3 rimColor = lerp(float3(1.0, 0.55, 0.32), float3(1.0, 1.0, 1.0), dashMix);
        col = lerp(col, float3(1.0, 1.0, 1.0), smoothstep(0.86 - aa, 0.86 + aa, r));  // 白い帯
        col = lerp(col, rimColor, smoothstep(0.9 - aa, 0.9 + aa, r));                   // 破線

        // 真ん中の白い丸と、その周りの細い輪
        col = lerp(col, float3(1.0, 1.0, 1.0), 1.0 - smoothstep(0.07 - aa, 0.07 + aa, r));
        col = lerp(col, float3(1.0, 0.7, 0.4), (1.0 - smoothstep(0.012, 0.012 + aa, abs(r - 0.12))));

        // 本物の影(物の影が陣地にも落ちる。影の色も地面と同じ青紫寄りにする)
        float zoneSun = lerp(1.0, ShadowVisibility(In.WorldPos), saturate(ShadowStrength));
        col *= lerp(lerp(float3(1.0, 1.0, 1.0), Style.ShadowTint.rgb, Style.ShadowTint.a) * Style.ToonShadowFloor * 1.3, float3(1.0, 1.0, 1.0), zoneSun);

        // 霧(遠いほど地平線の色へ溶かす)
        if (Style.FogEnd > Style.FogStart)
        {
            float dist = length(In.WorldPos - Style.CameraPos.xyz);
            col = lerp(col, Style.SkyHorizon.rgb, saturate((dist - Style.FogStart) / (Style.FogEnd - Style.FogStart)) * Style.FogMax);
        }
        return float4(col, 1.0);
    }

    // 空
    if (Style.DrawMode > 1.5)
    {
        float3 dir = normalize(In.WorldPos - Style.CameraPos.xyz);
        return float4(SkyColor(dir), 1.0);
    }

    float4 base = In.Diffuse;
    if (Material.TextureEnable)
    {
        base *= g_Texture.Sample(g_SamplerState, In.TexCoord);
    }

    float3 N = normalize(In.WorldNormal);
    if (Style.DrawMode > 0.5)
    {
        // マップの箱は角で頂点を共有していて、頂点の法線が面の中で斜めに補間される。そのまま使うと面の対角線の所で
        // 模様を貼る向きや陰影が切り替わり、壁に「×」の形の筋が出てしまう。箱の面は平らなので、
        // 画面上の隣のピクセルとの位置の差から面そのものの向きを求め、それを使う(カメラの側を向くように符号を揃える)
        float3 faceN = normalize(cross(ddx(In.WorldPos), ddy(In.WorldPos)));
        if (dot(faceN, Style.CameraPos.xyz - In.WorldPos) < 0.0)
        {
            faceN = -faceN;
        }
        N = faceN;
        if ((int)(Style.PatternMode + 0.5) == 6)
        {
            // ポップ柄: 物の種類ごとに違う柄(種類と遮蔽物の色は、C++側が物ごとにSpecularへ入れて送ってくる)
            base.rgb = PopPattern(base.rgb, In.WorldPos, N, (int)(Material.Specular.a + 0.5), Material.Specular.rgb);
        }
        else
        {
            base.rgb *= PatternValue(In.WorldPos, N);
        }

        // パステル調: 色を白に寄せて、やさしい色にする
        base.rgb = lerp(base.rgb, float3(1.0, 1.0, 1.0), saturate(Style.Pastel));

        // 陣営の色: マップの真ん中から離れるほど、銃の陣営の側はその色・盾の陣営の側はその色に寄せる(自分がどちら側にいるか分かるように)
        if (Style.SideTintRange > 0.01)
        {
            float side = In.WorldPos.z * Style.GunSideSign;  // +なら銃の陣営の側、-なら盾の陣営の側
            float amount = smoothstep(Style.SideTintRange * 0.15, Style.SideTintRange, abs(side));
            float4 tint = (side > 0.0) ? Style.GunSideTint : Style.ShieldSideTint;
            base.rgb = lerp(base.rgb, base.rgb * tint.rgb * 1.25, saturate(tint.a * amount));
        }

        // 壁の根元を暗くする(地面との境目に陰ができ、ブロックが地面に置かれているように見える)。床には付けない
        if (abs(N.y) < 0.5)
        {
            base.rgb *= lerp(1.0 - saturate(Style.WallAO), 1.0, smoothstep(0.0, 1.3, In.WorldPos.y));
        }
    }

    // トゥーン調の陰影。ハーフランバート(0〜1)を段数で区切り、段の境目だけToonSoftnessの幅でなめらかにつなぐ
    float3 L = -normalize(Light.Direction.xyz);
    float halfLambert = dot(N, L) * 0.5 + 0.5;
    float steps = max(Style.ToonSteps, 1.0);
    float x = halfLambert * steps;
    float band = floor(x);
    float edge = smoothstep(1.0 - max(Style.ToonSoftness, 0.001), 1.0, x - band);
    float toon = saturate((band + edge) / steps);
    // 本物の影: 物の影に入っている所は、陰影の一番暗い段まで落とす(影の色もこの後で同じように付く)
    // キャラ(マップ以外)は半分の濃さにする: シャドウマップは細かい所が粗いので、キャラが自分自身に落とす影がまだらに見えるため
    float shadowWeight = (Style.DrawMode > 0.5) ? 1.0 : 0.5;
    float sunVisible = lerp(1.0, ShadowVisibility(In.WorldPos), saturate(ShadowStrength) * shadowWeight);
    toon *= sunVisible;
    toon = lerp(Style.ToonShadowFloor, 1.0, toon);

    // 環境光(上=空の色、下=地面の色)。ライトのAmbient(既定0.5)で全体の強さを調整できるようにしておく
    // (タイトルのモデル選択はAmbientを上げて影側を明るくしている)
    float3 hemi = lerp(Style.HemiGround.rgb, Style.HemiSky.rgb, N.y * 0.5 + 0.5) * Light.Ambient.rgb * 2.0;

    // リムライト(日向側だけに付ける。Diffuseを持たない単色描画(縁取り・オーラ)には付かない)
    float3 V = normalize(Style.CameraPos.xyz - In.WorldPos);
    float rim = pow(1.0 - saturate(dot(N, V)), 3.0) * Style.RimStrength * smoothstep(0.35, 0.7, halfLambert) * sunVisible;  // 影の中では縁を光らせない

    float3 color = base.rgb * Material.Diffuse.rgb * Light.Diffuse.rgb * toon
                 + base.rgb * Material.Ambient.rgb * hemi
                 + rim * Material.Diffuse.rgb;

    // 影の色: 影になっている所ほど、影の色(青紫寄り)を掛ける。灰色にくすむより、アニメ調の色の影になる
    float shadowAmount = 1.0 - saturate((toon - Style.ToonShadowFloor) / max(1.0 - Style.ToonShadowFloor, 0.001));
    color *= lerp(float3(1.0, 1.0, 1.0), Style.ShadowTint.rgb, saturate(Style.ShadowTint.a * shadowAmount));
    color += Material.Emission.rgb;

    // 霧(遠いほど地平線の色へ溶かす)
    if (Style.FogEnd > Style.FogStart)
    {
        float dist = length(In.WorldPos - Style.CameraPos.xyz);
        float fog = saturate((dist - Style.FogStart) / (Style.FogEnd - Style.FogStart)) * Style.FogMax;
        color = lerp(color, Style.SkyHorizon.rgb, fog);
    }

    // 透明度は以前のシェーダーと同じ決め方にする(縁取り・加算合成の見え方を変えないため)
    return float4(color, In.Diffuse.a * Material.Diffuse.a);
}

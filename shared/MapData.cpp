// 試合のマップの配置データの中身(宣言と座標の決まりは MapData.h)。
// 上半分は「小」の配置の表(壁・遮蔽物・ルート・落とし穴など)、下半分は今の大きさに広げて作り直す処理と、外から使う関数
#include "MapData.h"
#include "BalanceConfig.h"  // 移動の速さ・弾の寿命を大きさに合わせて書き換える(DirectX を使わないヘッダー)
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace
{
    using MapData::V3;

    // 外周の柵の高さ(m)。腰くらいの低い柵にして、空に浮かぶ遊び場に見せる(高い壁だと閉じ込められた感じになる)。
    // 歩いては越えられず、勢いよく吹っ飛ばされた時だけ越えて場外へ落ちる(ゲームの GameScene が判定する)
    constexpr float kBoundaryHeight = 1.0f;
    constexpr float kWallHeight = 5.0f;       // レーンの壁・拠点の壁・フランクの柱の高さ(m。視線も弾も完全に遮る)
    constexpr float kCoverHeight = 2.5f;      // 遮蔽物の高さ(m。後ろからのカメラなら奥が見えるが、弾は遮る)

    // 色(RGBA)。描くのはゲームだけだが、配置と一緒に持っておく
    constexpr float kBoundaryColor[4] = { 0.32f, 0.34f, 0.40f, 1.0f };
    constexpr float kLaneWallColor[4] = { 0.58f, 0.58f, 0.62f, 1.0f };
    constexpr float kBaseWallColor[4] = { 0.35f, 0.47f, 0.75f, 1.0f };  // 盾の陣営の陣地だと分かるよう青みを付ける
    constexpr float kCoverColor[4] = { 0.72f, 0.62f, 0.44f, 1.0f };

    // 以下の座標・大きさ(m)は全て「小」マップ(倍率1.0)のもの。今の大きさに合わせて Rebuild() で広げる。
    // 小の外周の柵の内側は X:-18〜18、Z:-31〜37。
    // 北側を広めに取ってあるのは、盾の陣営のスポーン地点を拠点から離すため(近すぎると、落ちても数秒で拠点に戻れて、
    // 銃の陣営が拠点へ入り込む時間が取れない)
    constexpr float kInteriorHalfWidth = 18.0f;
    constexpr float kInteriorNorthZ = 37.0f;
    constexpr float kInteriorSouthZ = -31.0f;

    constexpr V3 kBaseCenter(0.0f, 0.0f, 16.0f);         // 拠点の真ん中
    constexpr V3 kGunSpawnCenter(0.0f, 0.0f, -24.0f);    // 銃の陣営のスポーン地点の真ん中
    constexpr V3 kShieldSpawnCenter(0.0f, 0.0f, 31.5f);  // 盾の陣営のスポーン地点の真ん中。拠点の真ん中から 15.5m 後ろで、2列並べても北の柵から離れる位置
    constexpr float kSpawnSlotSpacingX = 2.5f;  // スポーン地点の枠の左右の間隔(m。倍率に関係なく一定)
    constexpr float kSpawnRowSpacing = 2.5f;    // 2列の前後の間隔(m)

    // 足元(y=0)を底にした箱を作る。x・z は箱の真ん中、w・h・d は幅・高さ・奥行(m)
    MapData::Block MakeBlock(float x, float z, float w, float h, float d, const float (&color)[4], const char* name)
    {
        return { V3(x, h * 0.5f, z), V3(w, h, d), { color[0], color[1], color[2], color[3] }, name };
    }

    // どの大きさでも置く壁・遮蔽物(小の座標)
    const std::vector<MapData::Block>& BaseBlocks()
    {
        // 拠点エリアの南壁はZ=8.5(厚み1m)で、出入口はX:-14〜-10.5(西)・-1.75〜1.75(中央)・10.5〜14(東)の3か所(各3.5m幅)。
        // 中央レーンは内幅8m(X:-4〜4)、Z=-16から拠点壁まで。レーン内の遮蔽物は西寄り・東寄りを互い違いに置き、
        // 南の入口から拠点の出入口まで一直線に狙い撃ちできないようにする
        static const std::vector<MapData::Block> blocks = {
            // 外周
            MakeBlock(  0.0f,  37.5f, 38.0f, kBoundaryHeight,  1.0f, kBoundaryColor, "外周(北)"),
            MakeBlock(  0.0f, -31.5f, 38.0f, kBoundaryHeight,  1.0f, kBoundaryColor, "外周(南)"),
            MakeBlock( 18.5f,   3.0f,  1.0f, kBoundaryHeight, 70.0f, kBoundaryColor, "外周(東)"),
            MakeBlock(-18.5f,   3.0f,  1.0f, kBoundaryHeight, 70.0f, kBoundaryColor, "外周(西)"),

            // 拠点エリアの南壁(出入口3か所の間を埋める4枚)
            MakeBlock(-16.0f,   8.5f, 4.0f,  kWallHeight, 1.0f, kBaseWallColor, "拠点壁(西端)"),
            MakeBlock(-6.125f,  8.5f, 8.75f, kWallHeight, 1.0f, kBaseWallColor, "拠点壁(西)"),
            MakeBlock( 6.125f,  8.5f, 8.75f, kWallHeight, 1.0f, kBaseWallColor, "拠点壁(東)"),
            MakeBlock( 16.0f,   8.5f, 4.0f,  kWallHeight, 1.0f, kBaseWallColor, "拠点壁(東端)"),

            // 拠点エリア内の遮蔽物(左右の出入口から入った先。守る側・攻め込んだ側どちらも使える)
            MakeBlock(-9.0f, 13.0f, 2.5f, kCoverHeight, 2.5f, kCoverColor, "拠点内遮蔽(西)"),
            MakeBlock( 9.0f, 13.0f, 2.5f, kCoverHeight, 2.5f, kCoverColor, "拠点内遮蔽(東)"),

            // 拠点の後ろ(北側を広げた分)の遮蔽物。スポーン地点から拠点へ戻る道の左右に置き、中央の道は空けておく
            MakeBlock(-8.0f, 25.0f, 3.0f, kCoverHeight, 1.0f, kCoverColor, "拠点後方の遮蔽(西)"),
            MakeBlock( 8.0f, 25.0f, 3.0f, kCoverHeight, 1.0f, kCoverColor, "拠点後方の遮蔽(東)"),

            // 中央レーンの両側の壁(南端Z=-16から拠点壁の手前Z=8まで)
            MakeBlock(-4.5f, -4.0f, 1.0f, kWallHeight, 24.0f, kLaneWallColor, "中央レーン壁(西)"),
            MakeBlock( 4.5f, -4.0f, 1.0f, kWallHeight, 24.0f, kLaneWallColor, "中央レーン壁(東)"),

            // 中央レーン内の遮蔽物(東寄り・西寄り・東寄りの互い違い。脇はそれぞれ4m空けて通れるようにする)
            MakeBlock( 2.0f, -10.0f, 4.0f, kCoverHeight, 1.0f, kCoverColor, "中央遮蔽(南)"),
            MakeBlock(-2.0f,  -3.0f, 4.0f, kCoverHeight, 1.0f, kCoverColor, "中央遮蔽(中)"),
            MakeBlock( 2.0f,   3.0f, 4.0f, kCoverHeight, 1.0f, kCoverColor, "中央遮蔽(北)"),

            // 東西フランクの柱(遠回りだが身を隠しながら進めるルート)
            MakeBlock( 11.0f, -11.0f, 2.5f, kWallHeight, 2.5f, kCoverColor, "東フランク柱(南)"),
            MakeBlock(  7.5f,  -4.0f, 2.5f, kWallHeight, 2.5f, kCoverColor, "東フランク柱(中)"),
            MakeBlock( 14.0f,   1.0f, 2.5f, kWallHeight, 2.5f, kCoverColor, "東フランク柱(北)"),
            MakeBlock(-11.0f, -11.0f, 2.5f, kWallHeight, 2.5f, kCoverColor, "西フランク柱(南)"),
            MakeBlock( -7.5f,  -4.0f, 2.5f, kWallHeight, 2.5f, kCoverColor, "西フランク柱(中)"),
            MakeBlock(-14.0f,   1.0f, 2.5f, kWallHeight, 2.5f, kCoverColor, "西フランク柱(北)"),

            // 銃の陣営の集合エリア(スポーン地点のまわり)の遮蔽物(スポーン地点が拠点側から丸見えにならないように)
            MakeBlock(  0.0f, -19.5f, 5.0f, kCoverHeight, 1.0f, kCoverColor, "集合エリア遮蔽(中央)"),
            MakeBlock( 10.0f, -20.0f, 4.0f, kCoverHeight, 1.0f, kCoverColor, "集合エリア遮蔽(東)"),
            MakeBlock(-10.0f, -20.0f, 4.0f, kCoverHeight, 1.0f, kCoverColor, "集合エリア遮蔽(西)"),
        };
        return blocks;
    }

    // 中マップ以上で足す遮蔽物(小の座標)。広げると遮蔽物と遮蔽物の間が開いて、撃たれっぱなしの区間が長くなるため
    const std::vector<MapData::Block>& MediumExtraBlocks()
    {
        static const std::vector<MapData::Block> blocks = {
            // フランクの外側寄りの低い遮蔽物(柱と柱の間の空白を埋める。デモBotの攻めルートからは外してある)。
            // 外周の柵にくっつけ、北の落とし穴と重ならない位置に置く
            MakeBlock( 17.0f, -9.0f, 2.0f, kCoverHeight, 2.0f, kCoverColor, "東フランク遮蔽"),
            MakeBlock(-17.0f, -9.0f, 2.0f, kCoverHeight, 2.0f, kCoverColor, "西フランク遮蔽"),
            // 拠点の左右後方の遮蔽物(人数が多い時に、守る側が拠点の近くで身を隠せる場所)。
            // 中マップで拠点の斜め後ろの落とし穴と重ならないよう、内側に寄せてある
            MakeBlock(  3.5f, 20.0f, 2.0f, kCoverHeight, 2.0f, kCoverColor, "拠点後方遮蔽(東)"),
            MakeBlock( -3.5f, 20.0f, 2.0f, kCoverHeight, 2.0f, kCoverColor, "拠点後方遮蔽(西)"),
        };
        return blocks;
    }

    // 大マップで更に足す遮蔽物(小の座標)
    const std::vector<MapData::Block>& LargeExtraBlocks()
    {
        static const std::vector<MapData::Block> blocks = {
            // 集合エリアからフランクへ出るまでの中継(集合エリア遮蔽とフランク柱(南)の間)
            MakeBlock(  8.0f, -15.5f, 3.0f, kCoverHeight, 1.0f, kCoverColor, "東中継遮蔽"),
            MakeBlock( -8.0f, -15.5f, 3.0f, kCoverHeight, 1.0f, kCoverColor, "西中継遮蔽"),
            // 拠点エリアの東西の隅の柱(東西の出入口から入った先の、守りの足場)
            MakeBlock( 15.5f, 11.0f, 2.0f, kWallHeight, 2.0f, kCoverColor, "拠点隅柱(東)"),
            MakeBlock(-15.5f, 11.0f, 2.0f, kWallHeight, 2.0f, kCoverColor, "拠点隅柱(西)"),
        };
        return blocks;
    }

    // 東フランクの攻めルート(小の座標)。西フランクはこれをX反転して作る
    const std::vector<MapData::Waypoint> kEastRoute = {
        { V3(10.0f, 0.0f, -21.5f), true  },  // 集合エリアの遮蔽(東)の裏
        { V3(13.8f, 0.0f, -21.2f), false },
        { V3(13.8f, 0.0f, -15.0f), false },
        { V3(11.0f, 0.0f, -13.4f), true  },  // フランク柱(南)の裏
        { V3(14.6f, 0.0f, -13.4f), false },
        { V3(14.6f, 0.0f,  -8.0f), false },
        { V3( 8.5f, 0.0f,  -6.4f), true  },  // フランク柱(中)の裏
        { V3(10.4f, 0.0f,  -6.4f), false },
        { V3(11.5f, 0.0f,   4.0f), false },
        { V3(12.25f, 0.0f,  6.8f), false },  // 東出入口の手前
        { V3(12.25f, 0.0f, 11.5f), false },  // 東出入口を抜けた所
        { V3(12.0f, 0.0f,  17.5f), false },
        { V3( 2.5f, 0.0f,  16.5f), false },  // 拠点
    };

    // 中央レーンの攻めルート(小の座標)。遮蔽物との間には、デモBotの体の半径(約0.8m)ぶんの余裕を持たせて経路を引いている
    const std::vector<MapData::Waypoint> kCenterRoute = {
        { V3( 0.0f, 0.0f, -21.4f), true  },  // 集合エリアの遮蔽(中央)の裏
        { V3(-4.0f, 0.0f, -21.2f), false },
        { V3(-3.0f, 0.0f, -17.5f), false },  // 中央レーンの入口
        { V3( 2.0f, 0.0f, -11.5f), true  },  // 中央遮蔽(南)の裏
        { V3(-2.0f, 0.0f, -11.5f), false },
        { V3(-2.0f, 0.0f,  -4.5f), true  },  // 中央遮蔽(中)の裏
        { V3( 2.0f, 0.0f,  -4.5f), false },
        { V3( 2.0f, 0.0f,   1.5f), true  },  // 中央遮蔽(北)の裏
        { V3(-2.0f, 0.0f,   1.5f), false },
        { V3(-2.0f, 0.0f,   5.5f), false },
        { V3( 0.0f, 0.0f,   6.8f), false },  // 中央出入口の手前
        { V3( 0.0f, 0.0f,  11.5f), false },  // 中央出入口を抜けた所
        { V3( 0.0f, 0.0f,  16.0f), false },  // 拠点
    };

    // 盾の陣営の守りの持ち場(小の座標。デモBot が使う)
    const std::vector<V3> kDefensePosts = {
        V3(  0.0f,  0.0f, 10.8f),  // 中央出入口の内側
        V3(-12.25f, 0.0f, 10.8f),  // 西出入口の内側
        V3( 12.25f, 0.0f, 10.8f),  // 東出入口の内側
        V3( -4.5f,  0.0f, 15.0f),  // 拠点の西脇
        V3(  4.5f,  0.0f, 15.0f),  // 拠点の東脇
    };

    // 落とし穴(小の座標。{ 真ん中, 半径 m })。どれもスポーン地点・攻めルート・遮蔽物から離してある。
    // 拠点(半径3m)のすぐ斜め後ろ: 拠点の取り合いで押し出すと落ちる(盾の陣営が戻る中央の道は空けておく)
    // 拠点エリアの東西の奥・フランクの外側・集合エリアの東西: 回り込む道の脇で、押し合いになった時に狙える
    const MapData::Hole kHoles[] = {
        { V3(  6.5f, 0.0f,  19.5f), 1.8f },
        { V3( -6.5f, 0.0f,  19.5f), 1.8f },
        { V3( 14.0f, 0.0f,  20.5f), 1.7f },
        { V3(-14.0f, 0.0f,  20.5f), 1.7f },
        { V3( 15.8f, 0.0f,  -5.0f), 1.6f },
        { V3(-15.8f, 0.0f,  -5.0f), 1.6f },
        { V3( 16.2f, 0.0f, -17.0f), 1.4f },
        { V3(-16.2f, 0.0f, -17.0f), 1.4f },
    };

    // 爆弾積み木(小の座標)。拠点の中央出入口の内側の左右・中央レーンの中・フランクの落とし穴の近く。
    // どれも攻めルートから体1つ分以上離してある(Botが引っかからないように)
    const V3 kBombs[] = {
        V3(  3.2f, 0.0f,  11.0f),
        V3( -3.2f, 0.0f,  11.0f),
        V3(  3.2f, 0.0f,  -7.5f),
        V3( -3.4f, 0.0f,  -1.2f),
        V3( 13.5f, 0.0f,  -2.6f),
        V3(-13.5f, 0.0f,  -2.6f),
    };

    // 中マップ以上で足す爆弾積み木とばね床(小の座標)。広げると物と物の間が空いて、何も無い所が目立つため。
    // どれもスポーン枠・攻めルート・遮蔽物・落とし穴から2m以上離してある。爆弾は今ある並びの後ろに足す(番号を変えない)
    const V3 kMediumExtraBombs[] = {
        V3( 16.3f, 0.0f,  15.5f),   // 拠点エリアの東西の奥(柵のそば。爆発で柵の外へ飛ばせる)
        V3(-16.3f, 0.0f,  15.5f),
        V3( 16.0f, 0.0f, -26.0f),   // 銃の陣営の集合エリアの東西の隅
        V3(-16.0f, 0.0f, -26.0f),
    };
    const MapData::Spring kMediumExtraSprings[] = {
        { V3( 10.0f, 0.0f,  31.0f), 1.0f },  // 盾の陣営のスポーン地点の左右(拠点へ跳んで戻れる)
        { V3(-10.0f, 0.0f,  31.0f), 1.0f },
        { V3(  7.0f, 0.0f, -27.0f), 1.0f },  // 銃の陣営のスポーン地点の左右(前へ跳んで攻め込める)
        { V3( -7.0f, 0.0f, -27.0f), 1.0f },
    };

    // ばね床(小の座標。{ 真ん中, 半径 m })。フランクの内側(中央レーンの壁の外)と、拠点の後ろの左右(落とし穴の近く)
    const MapData::Spring kSprings[] = {
        { V3(  7.0f, 0.0f,   3.0f), 1.0f },
        { V3( -7.0f, 0.0f,   3.0f), 1.0f },
        { V3( 11.0f, 0.0f,  23.5f), 1.0f },
        { V3(-11.0f, 0.0f,  23.5f), 1.0f },
    };

    // アイテムが出る場所(小の座標)。取りに行くと少し危ない所(撃ち合いの間・落とし穴の近く)に置いて、取り合いを起こす
    const V3 kItemSpots[] = {
        V3(  0.0f, 0.0f,  -7.0f),
        V3( 10.5f, 0.0f,  -1.0f),
        V3(-10.5f, 0.0f,  -1.0f),
        V3( 12.5f, 0.0f,  15.5f),
        V3(-12.5f, 0.0f,  15.5f),
        V3(  0.0f, 0.0f,  22.0f),
        V3(  0.0f, 0.0f, -14.5f),
    };

    // 大きさごとの設定 { 表示名, 英字, 倍率, 拠点の半径 m, 移動の速さ m/秒, 弾の寿命 秒 }。
    // 移動の速さと弾の寿命は、広くなった分だけ移動の時間・射程が足りなくなるのを補う
    std::array<MapData::SizeInfo, static_cast<size_t>(MapData::MapSize::Count)> g_sizes = { {
        { "小", "SMALL MAP",  1.0f, 3.0f, 3.0f, 2.0f },
        { "中", "MEDIUM MAP", 1.5f, 4.0f, 4.0f, 3.0f },
        { "大", "LARGE MAP",  2.0f, 4.5f, 4.8f, 4.0f },
    } };
    int g_smallMaxPlayers = 3;   // この人数までは小
    // この人数までは中。4対4(8人)で試すと大(2.0倍)は広すぎたので、8人まで中にしている。
    // 大のデータは残してあり、F1 の「マップ」タブから試せる
    int g_mediumMaxPlayers = 8;

    // 拠点の人数での倍率の指数と上限。上限 1.5 倍は、中マップで拠点の真ん中から約 6.9m にある守りの持ち場を、円の外に残すため(中で最大 6m。
    // 拠点の後ろの遮蔽物は、角が真ん中から約 5.9m なので少し円にかかる)
    float g_baseRadiusExponent = 0.5f;
    float g_baseRadiusMaxScale = 1.5f;
    int g_baseRadiusPlayers = 0;  // 拠点を広げる元にする合計人数(0なら広げない)

    // 今の大きさで広げた後の配置(SetSize で作り直す)
    MapData::MapSize g_current = MapData::MapSize::Medium;  // 今の大きさ
    bool g_built = false;  // 配置を作ったか(初めて使う時に作る)
    int g_revision = 0;    // 作り直した回数(Revision)
    std::vector<MapData::Block> g_blocks;
    std::vector<MapData::Waypoint> g_routes[MapData::kAttackRouteCount];
    std::vector<V3> g_defensePosts;
    std::vector<MapData::Hole> g_holes;
    std::vector<V3> g_bombs;
    std::vector<MapData::Spring> g_springs;
    std::vector<V3> g_itemSpots;

    // 今の大きさの倍率
    float CurrentScale()
    {
        return g_sizes[static_cast<size_t>(g_current)].scale;
    }

    // 位置を、高さはそのままで水平だけ s 倍に広げる(原点を中心に)
    V3 ScalePos(const V3& p, float s)
    {
        return V3(p.x * s, p.y, p.z * s);
    }

    // 箱を倍率で広げる。位置は倍率どおり、1mより大きい辺(長い壁・柱)は倍率どおりに伸ばし、
    // 1m以下の辺(薄い壁・遮蔽物の厚み)と高さは据え置く(壁が分厚くなって通路が狭くならないように)
    MapData::Block ScaleBlock(const MapData::Block& b, float s)
    {
        MapData::Block out = b;
        out.center = ScalePos(b.center, s);
        out.size.x = (b.size.x > 1.0f) ? b.size.x * s : b.size.x;
        out.size.z = (b.size.z > 1.0f) ? b.size.z * s : b.size.z;
        return out;
    }

    // 小でくっついていた面どうしを、広げた後もくっつけたままにする。
    // 広げる時、薄い辺(壁の厚み)は伸ばさないので、壁と壁・壁と遮蔽物の間に 0.25m(中)・0.5m(大)のすき間ができてしまう。
    // そこで、くっついていた側の長い辺だけを、相手の面まで伸ばす(外周の柵は動かさない)。
    // src=広げる前(小)の箱、out=広げた後の箱(src と同じ並び。ここで書き換える)
    void KeepContacts(const std::vector<MapData::Block>& src, std::vector<MapData::Block>& out)
    {
        constexpr float kTouch = 0.01f;  // これより近ければ「くっついている」
        auto axisOf = [](const V3& v, int a) { return (a == 0) ? v.x : v.z; };  // 0=X、1=Z
        // 外周の柵か(名前で見る。柵は低いので、高さでは見分けられない)
        auto isBoundary = [](const MapData::Block& b) { return b.name && std::string(b.name).rfind("外周", 0) == 0; };
        for (size_t i = 0; i < src.size(); i++)
        {
            if (isBoundary(src[i])) continue;
            for (int a = 0; a < 2; a++)
            {
                if (axisOf(src[i].size, a) <= 1.0f) continue;  // 薄い辺(厚み)は伸ばさない
                const int o = 1 - a;                           // もう一方の向き
                for (int side = -1; side <= 1; side += 2)
                {
                    const float edge = axisOf(src[i].center, a) + side * axisOf(src[i].size, a) * 0.5f;  // この箱の端(小)
                    for (size_t j = 0; j < src.size(); j++)
                    {
                        if (j == i) continue;
                        const float face = axisOf(src[j].center, a) - side * axisOf(src[j].size, a) * 0.5f;  // 相手の向かい合う面(小)
                        // もう一方の向きで重なっている(=本当に向かい合っている)か
                        const float lo = std::max(axisOf(src[i].center, o) - axisOf(src[i].size, o) * 0.5f, axisOf(src[j].center, o) - axisOf(src[j].size, o) * 0.5f);
                        const float hi = std::min(axisOf(src[i].center, o) + axisOf(src[i].size, o) * 0.5f, axisOf(src[j].center, o) + axisOf(src[j].size, o) * 0.5f);
                        if (std::fabs(edge - face) > kTouch || hi - lo < kTouch) continue;
                        // 広げた後の、この箱の端と相手の面。すき間があれば、この箱を相手の面まで伸ばす
                        const float target = axisOf(out[j].center, a) - side * axisOf(out[j].size, a) * 0.5f;
                        const float minE = axisOf(out[i].center, a) - axisOf(out[i].size, a) * 0.5f;
                        const float maxE = axisOf(out[i].center, a) + axisOf(out[i].size, a) * 0.5f;
                        const float newMin = (side < 0) ? std::min(minE, target) : minE;
                        const float newMax = (side > 0) ? std::max(maxE, target) : maxE;
                        if (a == 0) { out[i].center.x = (newMin + newMax) * 0.5f; out[i].size.x = newMax - newMin; }
                        else        { out[i].center.z = (newMin + newMax) * 0.5f; out[i].size.z = newMax - newMin; }
                    }
                }
            }
        }
    }

    // 外周の柵を、広げた後の場の端にぴったり沿わせる(柵の内側の面 = 場の端。厚みは広げない)。
    // 真ん中の位置だけを倍率で広げると、厚み(1m)の半分の分だけ外へずれ、中・大で柵が床の端からはみ出すため。
    // 長さも、向かいの柵の外側の面までにそろえる(小では元の値と同じになる)
    void FitBoundary(MapData::Block& b, float s)
    {
        if (b.name == nullptr) return;
        const std::string name = b.name;
        const float halfWidth = kInteriorHalfWidth * s;  // 場の東西の半分の幅
        const float northZ = kInteriorNorthZ * s;        // 場の北の端
        const float southZ = kInteriorSouthZ * s;        // 場の南の端
        if (name == "外周(北)" || name == "外周(南)")
        {
            b.center.x = 0.0f;
            b.center.z = (name == "外周(北)") ? northZ + b.size.z * 0.5f : southZ - b.size.z * 0.5f;
            b.size.x = (halfWidth + 1.0f) * 2.0f;  // 東西の柵の外側の面まで
        }
        else if (name == "外周(東)" || name == "外周(西)")
        {
            b.center.x = (name == "外周(東)") ? halfWidth + b.size.x * 0.5f : -halfWidth - b.size.x * 0.5f;
            b.center.z = (northZ + southZ) * 0.5f;
            b.size.z = northZ - southZ + 2.0f;     // 南北の柵の外側の面まで
        }
    }

    // 今の大きさ(g_current)で、全部の配置を作り直す
    void Rebuild()
    {
        const float s = CurrentScale();

        g_blocks.clear();
        std::vector<MapData::Block> src;  // 広げる前(小)の箱。g_blocksと同じ並び
        for (const auto& b : BaseBlocks()) src.push_back(b);
        if (g_current != MapData::MapSize::Small)
        {
            for (const auto& b : MediumExtraBlocks()) src.push_back(b);
        }
        if (g_current == MapData::MapSize::Large)
        {
            for (const auto& b : LargeExtraBlocks()) src.push_back(b);
        }
        for (const auto& b : src) g_blocks.push_back(ScaleBlock(b, s));
        KeepContacts(src, g_blocks);
        for (auto& b : g_blocks) FitBoundary(b, s);

        // ルートを広げる(mirrorX=true なら東西を反転して、西のルートを作る)
        auto scaleRoute = [s](const std::vector<MapData::Waypoint>& route, bool mirrorX)
            {
                std::vector<MapData::Waypoint> out = route;
                for (auto& wp : out)
                {
                    wp.pos = ScalePos(wp.pos, s);
                    if (mirrorX) wp.pos.x = -wp.pos.x;
                }
                return out;
            };
        g_routes[0] = scaleRoute(kEastRoute, true);   // 西フランク
        g_routes[1] = scaleRoute(kCenterRoute, false);
        g_routes[2] = scaleRoute(kEastRoute, false);  // 東フランク

        // 持ち場・落とし穴・爆弾積み木・ばね床・アイテムは、位置だけ広げる(落とし穴・ばね床の半径は変えない)
        g_defensePosts.clear();
        for (const auto& p : kDefensePosts) g_defensePosts.push_back(ScalePos(p, s));
        g_holes.clear();
        for (const auto& h : kHoles) g_holes.push_back({ ScalePos(h.center, s), h.radius });
        g_bombs.clear();
        for (const auto& b : kBombs) g_bombs.push_back(ScalePos(b, s));
        g_springs.clear();
        for (const auto& sp : kSprings) g_springs.push_back({ ScalePos(sp.center, s), sp.radius });
        if (g_current != MapData::MapSize::Small)
        {
            for (const auto& b : kMediumExtraBombs) g_bombs.push_back(ScalePos(b, s));
            for (const auto& sp : kMediumExtraSprings) g_springs.push_back({ ScalePos(sp.center, s), sp.radius });
        }
        g_itemSpots.clear();
        for (const auto& p : kItemSpots) g_itemSpots.push_back(ScalePos(p, s));

        g_built = true;
        g_revision++;
    }

    void EnsureBuilt()
    {
        if (!g_built) Rebuild();
    }
}

namespace MapData
{
    SizeInfo& Size(MapSize size) { return g_sizes[static_cast<size_t>(size)]; }

    void SetSize(MapSize size)
    {
        g_current = size;
        Rebuild();
        const SizeInfo& info = Size(size);
        BalanceConfig::moveSpeed = info.moveSpeed;
        BalanceConfig::bulletLifeTime = info.bulletLifeTime;
    }

    MapSize CurrentSize() { return g_current; }
    float Scale() { return CurrentScale(); }
    int Revision() { EnsureBuilt(); return g_revision; }

    MapSize SizeForPlayerCount(int totalPlayers)
    {
        if (totalPlayers <= g_smallMaxPlayers) return MapSize::Small;
        if (totalPlayers <= g_mediumMaxPlayers) return MapSize::Medium;
        return MapSize::Large;
    }

    int& SmallMaxPlayers() { return g_smallMaxPlayers; }
    int& MediumMaxPlayers() { return g_mediumMaxPlayers; }

    const std::vector<Block>& Blocks() { EnsureBuilt(); return g_blocks; }
    const std::vector<Hole>& Holes() { EnsureBuilt(); return g_holes; }
    const std::vector<V3>& Bombs() { EnsureBuilt(); return g_bombs; }
    const std::vector<Spring>& Springs() { EnsureBuilt(); return g_springs; }
    const std::vector<V3>& ItemSpots() { EnsureBuilt(); return g_itemSpots; }
    const std::vector<V3>& DefensePosts() { EnsureBuilt(); return g_defensePosts; }

    const std::vector<Waypoint>& AttackRoute(int routeIndex)
    {
        EnsureBuilt();
        const int i = std::clamp(routeIndex, 0, kAttackRouteCount - 1);
        return g_routes[i];
    }

    V3 BaseCenter() { return ScalePos(kBaseCenter, CurrentScale()); }

    float BaseRadius()
    {
        return Size(g_current).baseRadius * BaseRadiusScaleFor(g_current, g_baseRadiusPlayers);
    }

    float& BaseRadiusExponent() { return g_baseRadiusExponent; }
    float& BaseRadiusMaxScale() { return g_baseRadiusMaxScale; }

    int BaseRadiusBasePlayers(MapSize size)
    {
        switch (size)
        {
        case MapSize::Small:  return 2;  // 1対1
        case MapSize::Medium: return g_smallMaxPlayers + 1;
        default:              return g_mediumMaxPlayers + 1;
        }
    }

    float BaseRadiusScaleFor(MapSize size, int totalPlayers)
    {
        if (totalPlayers <= 0) return 1.0f;
        const float ratio = static_cast<float>(totalPlayers) / static_cast<float>(std::max(BaseRadiusBasePlayers(size), 1));
        // 基準人数より少なくても、基準の大きさより小さくはしない
        return std::clamp(std::pow(ratio, g_baseRadiusExponent), 1.0f, std::max(g_baseRadiusMaxScale, 1.0f));
    }

    void SetBaseRadiusPlayers(int totalPlayers) { g_baseRadiusPlayers = totalPlayers; }

    V3 SpawnPosition(bool shieldTeam, int slot)
    {
        // 4人ずつ2列。前の列(敵に近い側)から埋める。枠の間隔は倍率に関係なく一定で、陣営のスポーン地点の真ん中の位置だけ広げる。
        // 列の中の左右は、真ん中から (列の中の番号 − 1.5) × 間隔
        const int s = ((slot % kSpawnSlots) + kSpawnSlots) % kSpawnSlots;  // 範囲外の番号でも安全な剰余
        const int column = s % 4;
        const int row = s / 4;
        const float offsetX = (static_cast<float>(column) - 1.5f) * kSpawnSlotSpacingX;
        const V3 center = ScalePos(shieldTeam ? kShieldSpawnCenter : kGunSpawnCenter, CurrentScale());
        const float towardEnemy = shieldTeam ? -1.0f : 1.0f;  // 盾の陣営の敵は南、銃の陣営の敵は北
        const float offsetZ = (row == 0 ? 0.5f : -0.5f) * kSpawnRowSpacing * towardEnemy;
        return center + V3(offsetX, 0.0f, offsetZ);
    }

    float InteriorHalfWidth() { return kInteriorHalfWidth * CurrentScale(); }
    float InteriorNorthZ() { return kInteriorNorthZ * CurrentScale(); }
    float InteriorSouthZ() { return kInteriorSouthZ * CurrentScale(); }

    bool IsOverHole(const V3& pos, float margin)
    {
        for (const auto& h : Holes())
        {
            const float dx = pos.x - h.center.x;
            const float dz = pos.z - h.center.z;
            if (dx * dx + dz * dz < (h.radius - margin) * (h.radius - margin)) return true;
        }
        return false;
    }

    bool IsOutsideArena(const V3& pos, float margin)
    {
        // 柵(内側の端から1mの厚み)の外側より外か。床は柵の外側の端までしか無い
        const float halfWidth = InteriorHalfWidth() + 1.0f + margin;
        return std::fabs(pos.x) > halfWidth || pos.z > InteriorNorthZ() + 1.0f + margin || pos.z < InteriorSouthZ() - 1.0f - margin;
    }
}

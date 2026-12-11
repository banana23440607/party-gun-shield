#pragma once
#include <vector>
#include "PgsMath.h"

// 試合のマップの配置データ。壁・遮蔽物・拠点・スポーン地点・落とし穴・爆弾積み木・ばね床・アイテムの置き場所と、
// マップの大きさ(小・中・大)の切り替えを受け持つ。ゲームとサーバーの審判が同じ配置を使う。
// DirectX に頼らない型(Pgs::V3)だけで書き、Windows のゲームと、Linux でも動くサーバーの両方でビルドする。
// ゲームの描画・当たり判定用の形(SimpleMath の Vector3)へは、ゲームの MapLayout が変換する。
//
// 座標: +Z が北(拠点・盾の陣営)、-Z が南(銃の陣営)、+X が東。単位は m。
// 「小」の配置を基準に、位置と長さを倍率で広げる(厚さ 1m 以下の薄い壁の厚さと、高さは変えない)。中・大では遮蔽物などを足す
namespace MapData
{
    using Pgs::V3;

    // 壁・遮蔽物1つ分(回っていない箱)
    struct Block
    {
        V3          center;    // 箱の真ん中(足元ではなく真ん中。m)
        V3          size;      // 幅(X)・高さ(Y)・奥行(Z)(m)
        float       color[4];  // 色(RGBA。ゲームの描画用)
        const char* name;      // 名前(デバッグの表示用。「外周」で始まる物は外周の柵として見分ける)
    };
    struct Hole   { V3 center; float radius; };   // 落とし穴(真ん中 y=0、半径 m)
    struct Spring { V3 center; float radius; };   // ばね床(真ん中 y=0、半径 m)
    struct Waypoint { V3 pos; bool coverSpot; };  // デモBot の攻めルートの1点(coverSpot=遮蔽物の真後ろで、身を隠せる所)

    // --- マップの大きさ ---
    enum class MapSize { Small, Medium, Large, Count };
    struct SizeInfo
    {
        const char* label;       // F1 での表示名
        const char* tag;         // 試合開始の暗転に出す英字
        float scale;             // 小(基準)に対する倍率
        float baseRadius;        // 拠点の半径(m。人数での倍率を掛ける前)
        float moveSpeed;         // 移動の速さ(m/秒)
        float bulletLifeTime;    // 弾の寿命(秒)。射程 = 弾の速さ × 寿命
    };
    SizeInfo& Size(MapSize size);          // その大きさの設定。F1 から値を変えられるよう参照で返す(変えたら SetSize で作り直す)
    void      SetSize(MapSize size);       // 今の大きさを切り替え、配置を作り直し、移動の速さ・弾の寿命を BalanceConfig へ反映する
    MapSize   CurrentSize();               // 今の大きさ
    float     Scale();                     // 今の倍率
    MapSize   SizeForPlayerCount(int totalPlayers);  // 試合に出る合計人数に合う大きさ(SmallMaxPlayers 人までは小、MediumMaxPlayers 人までは中、それより多ければ大)
    int&      SmallMaxPlayers();           // 小にする人数の上限(F1 から変えられる)
    int&      MediumMaxPlayers();          // 中にする人数の上限(F1 から変えられる)
    int       Revision();                  // 配置を作り直すたびに1増える(変換した形を持っている側が、作り直しに気付くため)

    constexpr int   kSpawnSlots = 8;            // 陣営ごとのスポーン地点の枠の数
    constexpr int   kAttackRouteCount = 3;      // 攻めルートの数(0=西フランク(脇道), 1=中央レーン, 2=東フランク)
    constexpr float kBombSize = 0.9f;           // 爆弾積み木(立方体)の一辺(m)
    constexpr float kGroundSize = 200.0f;       // 地面の見た目(正方形)の一辺(m)。歩ける床は外周の柵まで

    // --- 今の大きさで広げた配置(まだ作っていなければ、初めて使う時に作る) ---
    const std::vector<Block>&    Blocks();
    const std::vector<Hole>&     Holes();
    const std::vector<V3>&       Bombs();      // 爆弾積み木の置き場所(足元)。並びの番号が爆弾積み木の番号
    const std::vector<Spring>&   Springs();
    const std::vector<V3>&       ItemSpots();  // アイテムが出る場所
    const std::vector<Waypoint>& AttackRoute(int routeIndex);  // デモBot の攻めルート(範囲外の番号は端の番号に寄せる)
    const std::vector<V3>&       DefensePosts();               // デモBot(盾の陣営)の守りの持ち場

    // --- 拠点 ---
    V3     BaseCenter();          // 拠点の真ん中(m)
    float  BaseRadius();          // 拠点の半径(m)。大きさごとの半径に、人数での倍率を掛けたもの
    // 人数での倍率 = (合計人数 ÷ 基準の人数)^指数 を、1〜上限に収めた物。人数が多いほど拠点を広くする
    float& BaseRadiusExponent();  // 指数(F1 から変えられる)
    float& BaseRadiusMaxScale();  // 倍率の上限(F1 から変えられる)
    int    BaseRadiusBasePlayers(MapSize size);                // その大きさの基準の人数(中・大はその大きさになる一番少ない人数。小は1対1の2人)
    float  BaseRadiusScaleFor(MapSize size, int totalPlayers); // その大きさ・人数での倍率
    void   SetBaseRadiusPlayers(int totalPlayers);             // 倍率の元にする合計人数を決める(0 なら広げない)

    // --- スポーン地点・外周 ---
    V3    SpawnPosition(bool shieldTeam, int slot);  // 陣営の中での並び順 slot(0〜kSpawnSlots−1)のスポーン地点(足元)
    float InteriorHalfWidth();  // 外周の柵の内側の、東西の半分の幅(m)
    float InteriorNorthZ();     // 外周の柵の内側の、北の端の Z(m)
    float InteriorSouthZ();     // 外周の柵の内側の、南の端の Z(m)

    // 点(足元)が落とし穴の上か。縁から margin(m)内側に入ったら落ちる
    bool IsOverHole(const V3& pos, float margin);
    // 点(足元)が外周の柵より外(床の無い所)か。margin(m)だけ外へ広げて見る
    bool IsOutsideArena(const V3& pos, float margin);
}

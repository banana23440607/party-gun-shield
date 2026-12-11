#pragma once
#include <vector>
#include "commontypes.h"
#include "GameSession.h"  // PlayerTeam
#include "../../../shared/MapData.h"  // 配置のデータ本体(サーバーと共有する)

// 試合のマップ(壁・遮蔽物・拠点・スポーン地点・落とし穴など)の配置と、それを使う形の計算をまとめたもの。
// 配置のデータ本体はサーバーと共有する shared/MapData が持ち、ここはそれをクライアントの形(SimpleMathのVector3・Color)に直して渡す。
// 描画用のメッシュや当たり判定は、各シーン(GameScene・タイトルの裏の試合)がここのデータから組み立てる。
//
// 座標: +Zが北(拠点・盾の陣営)、-Zが南(銃の陣営)、+Xが東。単位はm。
// 作り: 南の銃の陣営の集合エリア → 3レーン(中央レーン+東西フランク) → 北の拠点エリア(盾の陣営)。
// 拠点エリアは南側の壁で区切り、出入口を3か所(中央・東・西)に絞っている。拠点の周りが全方位に開けていると
// 盾の陣営が体で進路を塞ぐ(プレイヤーどうしがぶつかって止める)ことができないため、守る場所を出入口に集める狙い。
// 外周は腰くらいの低い柵。遊び場は空に浮かんでいて、勢いよく吹っ飛ばされて柵を越えると場外へ落ちる
//
// マップの大きさ: 最大8人で遊ぶため、試合開始時の合計人数で小・中・大の3段階を選ぶ。
// 小の配置を元に、位置と長さを倍率で広げ(厚さ1m以下の薄い壁の厚さと高さはそのまま)、中・大では遮蔽物を足す。
// 拠点の半径・移動速度・弾の射程も大きさごとに持つ。今の大きさを切り替えると、配置・攻めルート・持ち場も作り直される
namespace MapLayout
{
    // 壁・遮蔽物1つ分(回転無しの箱)
    struct Block
    {
        Vector3     center;  // 箱の中心(足元ではなく中心)
        Vector3     size;    // 幅(X)・高さ(Y)・奥行(Z)
        Color       color;   // 色
        const char* name;    // 名前(HIT表示・デバッグ用)
    };

    // --- マップの大きさ(本体はshared/MapData) ---
    using MapSize = MapData::MapSize;
    using SizeInfo = MapData::SizeInfo;
    SizeInfo& Size(MapSize size);          // F1から値を変えられるよう参照で返す(変えたらSetSizeで作り直す)
    void      SetSize(MapSize size);       // 今の大きさを切り替え、配置を作り直し、移動速度・弾の寿命をBalanceConfigへ反映する
    MapSize   CurrentSize();               // 今の大きさ
    float     Scale();                     // 今の倍率
    // 合計人数からマップの大きさを決める(小: smallMax人以下、中: mediumMax人以下、それより多ければ大)
    MapSize   SizeForPlayerCount(int totalPlayers);
    int&      SmallMaxPlayers();           // 小の人数の上限(F1から変えられるよう参照で返す)
    int&      MediumMaxPlayers();          // 中の人数の上限(同上)

    const std::vector<Block>& Blocks();    // 壁・遮蔽物の一覧(今の大きさの物)

    constexpr float kGroundSize = MapData::kGroundSize;  // 地面(正方形)の一辺。大マップ(外周の内側72×136m)の外まで十分に敷く

    float   BaseRadius();  // 拠点の半径(m)。大きさごとの半径に、人数での倍率を掛けたもの
    Vector3 BaseCenter();  // 拠点の真ん中

    // 拠点の人数補正。8人の試合で拠点が狭かったため、人数が多いほど拠点を広げる。
    // 倍率 = (合計人数 ÷ 基準人数)^指数 を1〜上限で切る。基準人数はその大きさで一番少ない人数(小は2人、中・大は1つ下の上限+1人)。
    // 指数0.5なら拠点の面積が人数に比例し、1人あたりの広さが変わらない
    float& BaseRadiusExponent();   // 指数(F1から変えられるよう参照で返す。試合のルールとして配る)
    float& BaseRadiusMaxScale();   // 倍率の上限(同上)
    int    BaseRadiusBasePlayers(MapSize size);                 // その大きさの基準人数
    float  BaseRadiusScaleFor(MapSize size, int totalPlayers);  // その大きさ・人数での拠点の倍率
    // 拠点を広げる元にする合計人数(0以下なら広げない。試合だけ人数を入れる)。次にBaseRadius()を読んだ時から効く
    void   SetBaseRadiusPlayers(int totalPlayers);

    // 陣営別スポーン地点。slotは陣営の中での並び順(0〜kSpawnSlots-1)。4人ずつ2列に並べる。
    // 呼び出し側は、同じ陣営のプレイヤーを接続した順に並べた時の自分の順番を渡す(全員が同じ情報から同じ結果を出せ、重ならない)
    constexpr int kSpawnSlots = MapData::kSpawnSlots;
    Vector3 SpawnPosition(PlayerTeam team, int slot);

    // 試合・練習の始まりに向く水平の角度(Player::FaceViewへ渡す視点のyaw。ラジアン)。銃の陣営は北(拠点)、盾の陣営は南(攻め手の来る方)
    float SpawnViewYaw(PlayerTeam team);

    // 外周の内側に、半径radiusの円が収まるよう座標を押し戻す(人どうしの押し合いで外周の柵の外へ抜けてしまうのを防ぐ最後の保険)
    Vector3 ClampToInterior(const Vector3& pos, float radius);
    float   InteriorHalfWidth();  // 外周の内側の東西の半幅(m)
    float   InteriorNorthZ();     // 外周の内側の北端のZ
    float   InteriorSouthZ();     // 外周の内側の南端のZ

    // from→toの線分が最初に壁へ当たる位置を、fromを0・toを1とした割合で返す(どの壁にも当たらなければ1)。
    // marginは壁の各面をどれだけ外側へ膨らませて判定するか(カメラが壁に近づきすぎないようにする余白等)。
    // fromが膨らませた範囲の内側(壁のすぐそば)にある場合は、その壁だけ本体の大きさで判定する
    float FirstHitFraction(const Vector3& from, const Vector3& to, float margin);

    // 半径radiusの円(XZ平面)が壁にめり込んでいたら、めり込まない位置まで押し出した座標を返す。
    // 当たり判定の仕組みを持たない簡単な動く物(タイトルの裏の試合のデモBotなど)用
    Vector3 PushOutOfBlocks(const Vector3& pos, float radius);

    // 点(カメラ)と一番近い壁の面との距離がclearance未満なら、その面から離れる向きへ押し出した座標を返す(高さも含めた3次元)。
    // FirstHitFractionは注視点→カメラの線の向きにしか余白を取らないため、壁と平行に近い向きで寄った時に
    // 横や上下の壁へ近づきすぎ、ニアクリップの面の端が壁にめり込んで向こうが透けることがあるので、これで離す
    Vector3 KeepPointOffBlocks(const Vector3& pos, float clearance);

    // マップのレーンに沿った代表的な攻めルート(南の集合エリア→拠点)。デモBotが使う。
    // coverSpotがtrueの地点は遮蔽物の真後ろで、そこで一旦止まって撃ち合う想定
    struct Waypoint
    {
        Vector3 pos;        // 通る点
        bool    coverSpot;  // 遮蔽物の真後ろの点か
    };
    constexpr int kAttackRouteCount = MapData::kAttackRouteCount;  // 0=西フランク, 1=中央レーン, 2=東フランク
    const std::vector<Waypoint>& AttackRoute(int routeIndex);

    // 盾の陣営の守りの持ち場(3か所の出入口の内側と、拠点の左右)。デモBotが使う
    const std::vector<Vector3>& DefensePosts();

    // 落とし穴。吹っ飛ばされて落ちると、少しして自陣のスポーン地点から戻ってくる(復活)。
    // 拠点エリアの左右(守る側を落とせる・攻め込んだ側も落とされる)と、銃の陣営の集合エリアからフランクへ出る所の左右に置く。
    // 位置はマップの倍率で広げ、半径はそのまま
    struct Hole
    {
        Vector3 center;  // 穴の真ん中(y=0)
        float   radius;  // 半径(m)
    };
    const std::vector<Hole>& Holes();
    // 点(足元)が落とし穴の上か(縁から少し内側に入ったら落ちる)
    bool IsOverHole(const Vector3& pos, float margin);
    // 点(足元)が外周の柵より外(床の無い所)か(柵を越えて吹っ飛んだら場外へ落ちる)
    bool IsOutsideArena(const Vector3& pos, float margin);

    // 爆弾積み木。弾を当てると火が付いて転がり、少しして爆発して周りの人を吹っ飛ばす。しばらくすると元に戻る。
    // 位置はマップの倍率で広げる(大きさはそのまま)
    constexpr float kBombSize = MapData::kBombSize;  // 爆弾積み木の一辺(m)
    const std::vector<Vector3>& Bombs();            // 爆弾積み木の置き場所(足元の真ん中、y=0)

    // ばね床。乗ると高く跳ね、着地した所で周りの人を吹っ飛ばす
    struct Spring
    {
        Vector3 center;  // 真ん中(y=0)
        float   radius;  // 半径(m)
    };
    const std::vector<Spring>& Springs();

    // アイテムが出る場所。ホスト(審判ありの時は審判)が空いている所から選んで出す
    const std::vector<Vector3>& ItemSpots();}

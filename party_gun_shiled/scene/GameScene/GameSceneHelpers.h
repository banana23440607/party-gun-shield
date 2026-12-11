#pragma once
// GameSceneの中だけで使う小さな道具(決まった値・当たり判定の箱・カメラ・カーソル・描く道具)。
// GameScene*.cpp のどれからも使えるよう、名前の無い名前空間(そのファイルの中からしか使えない)ではなく
// 名前空間 GameSceneHelpers に置く。ここに宣言(関数の頭だけ)を置き、中身は GameSceneHelpers.cpp に置く。
#include "../../system/Network/NetworkClient.h"  // PlayerState(WinSock2.hを他のWindows系ヘッダーより先に読み込むため、一番先に)
#include <string>
#include "../../system/Core/commontypes.h"        // Vector2・Vector3
#include "../../system/GameSystems/collision.h"   // 当たり判定の箱と球
#include "../../system/imgui/imgui.h"             // ImVec2・ImDrawList・ImFont
#include "../../system/Audio/SoundManager.h"      // Se(効果音の種類)

namespace Collision = PGS::GE::Collision;  // 長い名前空間のエイリアス(同じ名前空間を指す別名は、ほかのファイルで何度書いてもよい)

namespace GameSceneHelpers
{
    // ---- 決まった値 ----
    constexpr float kDeathToIdleBlendDuration = 0.4f;  // 復活でデス→アイドルへ切り替わる時のクロスフェード時間(秒)
    constexpr float kFirstPersonDistance = 0.1f;       // 一人称時のカメラ距離(m。注視点にほぼ密着させ、自分の目から見た視点に見せる)
    // カメラと壁の面の最小の間隔(m)。ニアクリップ(0.1m)の面の四隅は画面の端の向きへ0.12mほど広がるので、それより少し余裕を取る
    constexpr float kCameraSurfaceClearance = 0.25f;
    // 登場の演出(光の柱と一緒に降り立つ。タイトル背景の参加演出と同じ見せ方)
    constexpr float kSpawnDropTime = 0.7f;       // 上から降りてくる時間(秒)
    constexpr float kSpawnDropHeight = 7.0f;     // 降りてくる高さ(m)
    constexpr float kSpawnPillarLinger = 0.9f;   // 着地(復活は出現)してから光の柱が消えるまで(秒)
    constexpr float kSpawnPillarHeight = 12.0f;  // 光の柱の高さ(m)
    constexpr float kMatchSpawnDelay = 0.5f;     // 試合開始の暗転が明け始めてから、最初の1人が降りてくるまで(秒)
    constexpr float kMatchSpawnStagger = 0.18f;  // 同じ陣営の次の1人が降りてくるまでの間隔(秒)
    constexpr float kCameraBlendSpeed = 8.0f;    // 三人称⇔一人称の切り替え速度(1秒あたりのブレンド量。瞬時切り替えで視界が飛ばないようにする)

    // 盾の輪郭(上辺が少し山なりで下が尖った凸多角形。-1〜1の範囲)。HUDの盾アイコンと一人称の盾で共用する
    constexpr ImVec2 kShieldOutline[] = {
        { -0.75f, -0.72f }, { 0.0f, -0.92f }, { 0.75f, -0.72f }, { 0.72f, 0.05f },
        { 0.45f, 0.55f }, { 0.0f, 0.95f }, { -0.45f, 0.55f }, { -0.72f, 0.05f } };
    constexpr int kShieldOutlineCount = static_cast<int>(sizeof(kShieldOutline) / sizeof(kShieldOutline[0]));

    // 切断演出の弾ける形の種類
    enum class BurstShapeType
    {
        Ring,    // 球形(円形)
        Heart,   // ハート型
        Star,    // 星型
        Flower,  // 花びら型(バラ曲線)
        Cross,   // 十字型
    };

    // 自分の体の大きさの倍率(アイテムの「ジャンボ」の間は大きい。GameScene::UpdateItems から毎フレーム入れる)。
    // SelfBounds など、GameScene の外の道具からも見られるように、ここに置く
    // 中身は GameSceneHelpers.cpp に1つだけある(extern = 「別の所に本物がある」という宣言)
    extern float g_selfBodyScale;

    // ---- ロビー・接続 ----
    // ホストを決める並び順。接続した時刻が早い方、同じ時刻(ミリ秒まで同じ)ならプレイヤーIDの小さい方を先にする
    bool ConnectedEarlier(long long epochA, int idA, long long epochB, int idB);
    // "host:port" 形式の文字列をホストとポートに分解する(ポート省略時はdefaultPortを使う)
    void ParseHostPort(const std::string& input, std::string& outHost, int& outPort, int defaultPort);
    // PlayerStateの固定長の文字の配列を、ヌル終端が無くても安全にstd::stringへ変換する
    std::string ExtractNickname(const char* nickname, size_t bufSize);
    std::string ExtractModelId(const char* modelId, size_t bufSize);

    // ---- 体の大きさと当たり判定 ----
    Vector3 SelfBounds();                                 // 自分のモデルの当たり判定の大きさ(幅・高さ・奥行)
    Vector3 RemoteBounds(const PlayerState& state);       // 相手のモデルの当たり判定の大きさ
    float RemoteBodyScale(const PlayerState& state);      // 相手の体の大きさの倍率(ジャンボの間は大きい)
    // 体の当たり判定の箱(part 0=体, 1=頭)を、足元の位置・向き・大きさの倍率から作る。サーバーの審判と同じ形
    Collision::BoundingBoxOBB BodyPartOBB(int part, const Vector3& foot, float rotY, float scale);
    // 壁・遮蔽物とぶつける頭の箱の形(モデルの頭を実際に測った形)。測れないモデルはfalse(弾と同じ箱を返す)
    bool WallHeadShape(const std::string& modelId, float scale, Vector3& outLocalCenter, Vector3& outSize);
    Collision::BoundingBoxOBB WallHeadOBB(const std::string& modelId, const Vector3& foot, float rotY, float scale);
    // 球(弾・爆発)が、体か頭の箱のどちらかに触れたか
    bool SphereHitsBody(const Collision::BoundingSphere& sphere, const Vector3& foot, float rotY, float scale);
    float SelfGroundOffset();                         // 自分のモデルの足元のずれ(原点が足元ちょうどに無いモデルの補正)
    float RemoteGroundOffset(const PlayerState& state);  // 相手のモデルの足元のずれ
    // OBB同士のめり込みから、押し出すベクトルを求める(重なっていればtrue)。allowVertical=falseなら高さ方向へは押し出さない
    bool ComputeOBBPushOut(const Collision::BoundingBoxOBB& mover, const Collision::BoundingBoxOBB& block, Vector3& outPush, bool allowVertical = true);

    // ---- カメラ ----
    // 注視点→カメラの線分上に壁があれば、壁の手前(margin分離した位置)までカメラを引き寄せる
    Vector3 ClipCameraToWalls(const Vector3& focus, const Vector3& desiredCameraPos, float margin);

    // ---- 入力・カーソル・振動・音 ----
    void ConfineCursorToWindow();                       // マウスカーソルをゲームの窓の中に閉じ込める(手前の窓だけ)
    void SetCursorShown(bool shown);                    // カーソルの表示を「絶対値」で決める(ShowCursorの数え方のずれを防ぐ)
    void PadRumble(float low, float high, float seconds);  // パッドを震わせる(オプションの振動の強さを掛ける)
    Se ShotSound(int kind);                             // 弾の種類(普通・溜め撃ち・曲射)ごとの発射の音

    // ---- 描く道具 ----
    // 文字の見た目の中心がcenterに来る描画位置(字形の外形で中央に置く)
    ImVec2 InkCenteredTextPos(ImFont* font, float size, const ImVec2& center, const char* text);
    // 指定した形の輪郭方向を、パラメータt(0~1)から求める(切断演出の形)
    Vector2 ShapeDir(BurstShapeType shape, float t);
    // 中心c・横半径rx・縦半径ryの盾の形を、塗り+縁取りで描く
    void DrawShieldShape(ImDrawList* dl, ImVec2 c, float rx, float ry, ImU32 fill, ImU32 rim, float rimThickness);
    // 画面下に出す一人称の盾の配置。raise01は0=構えただけ、1=ガード中
    struct ShieldOverlayGeom { ImVec2 center; float halfW; float halfH; };
    ShieldOverlayGeom ComputeShieldOverlay(float raise01);
}

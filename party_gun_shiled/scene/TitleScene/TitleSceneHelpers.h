#pragma once
// TitleSceneの中だけで使う決まった値と小さな道具(つなぎ先・Botのモデルと名前・背景の模擬戦の調整値・向きと距離の計算・ばねの寄せ方)。
// 文字の並び(モデルIDの一覧など)は constexpr、関数は inline にしてあるので、どのファイルから読んでも同じ物が1つあるのと同じに扱われる
#include <algorithm>
#include <cmath>
#include "../../system/Core/commontypes.h"  // Vector3

namespace TitleSceneHelpers
{
    // Azureで常駐しているサーバー。タイトルの「Azureのサーバーにつなぐ」ボタンとF3キーで、入力せずにつなぐ
    constexpr const char* kAzureHost = "20.194.224.87";  // AzureのVM(partygun-server)の公開IP
    constexpr const char* kAzureRoom = "PGS2";           // そのサーバーの合言葉
    constexpr int kAzurePort = 12346;                    // そのサーバーのポート(ゲームの通信のポート GAME_PORT と同じ)。「部屋をさがす」で問い合わせる先
    constexpr const char* kAzureLabel = "Azureのサーバーにつなぐ (F3)";

    // Kenneyの「Mini Characters」(CC0)。ポップなUIに合う、頭の大きいちびキャラ。
    // 待機・歩き・走り・ジャンプ・倒れる・撃つ などの動きが全員そろっている。背景の模擬戦のBotと、ランチャーのデモ起動のモデルに使う
    constexpr const char* kMiniModelIds[] = {
        "Mini/character-soldier",  "Mini/character-knight",   "Mini/character-female-a", "Mini/character-male-a",
        "Mini/character-robot",    "Mini/character-alien",    "Mini/character-female-b", "Mini/character-male-b",
        "Mini/character-raider",   "Mini/character-zombie",   "Mini/character-female-c", "Mini/character-male-c",
        "Mini/character-female-d", "Mini/character-male-d",   "Mini/character-female-e", "Mini/character-male-e",
        "Mini/character-female-f", "Mini/character-male-f",   "Mini/character-male-g",   "Mini/character-worker",
    };
    constexpr int kTitleBotCount = 10;  // 背景の模擬戦に出す人数(Mini Charactersの先頭から)

    // 背景の模擬戦の調整値。試合のルールに関わる値(移動の速さ・弾倉・リロード・弾の速さと寿命・
    // 増える%・吹っ飛ぶ距離・パリィの猶予・落ちてから戻るまで)は、本編と同じに見せるため BalanceConfig の値をそのまま使う。
    // ここに置くのはBotの動き方だけ
    constexpr float kThreatRange    = 8.0f;   // 守り: この距離以内で自分へ向かってくる弾に気付いてガードを構える
    constexpr float kWaypointReach  = 0.6f;   // 経由地点にこの距離まで近づいたら到着扱い
    constexpr int   kMaxBullets     = 40;     // 同時に飛ばしておく弾の数の上限(描く量を抑えるため)
    constexpr float kFireRange      = 22.0f;  // 攻め: この距離以内の見えている守りを狙う
    constexpr float kInterceptRange = 10.0f;  // 守り: 持ち場からこの距離以内に入ってきた攻め手へ詰め寄る
    constexpr float kBulletHitRadius = 0.25f; // 弾の当たりの半径(m。本編の弾の見た目の半径と同じ。溜め撃ちはchargeRadiusMultiplier倍)
    constexpr float kPopupLife      = 0.9f;   // 「+8%」などの文字を出しておく秒数

    // 参加・退出のサイクル。「次々にプレイヤーが接続してくる」様子を見せる
    constexpr int   kCycleMaxPerTeam   = 4;     // 1陣営の最大人数(本番の最大8人=4対4に合わせる)
    constexpr float kJoinInterval      = 3.0f;  // 「次々参戦!」で、次の1人が参加するまでの間隔(秒)
    constexpr float kFullHoldTime      = 45.0f; // 「次々参戦!」で、4対4になってから撃ち合いを見せる時間(秒)。吹っ飛ばし合いが見どころなので長め
    constexpr float kLeaveInterval     = 0.6f;  // 退出していく間隔(秒)
    constexpr float kRestartDelay      = 1.5f;  // 全員いなくなってから次のサイクルを始めるまで(秒)
    constexpr float kJoinAnimTime      = 0.7f;  // 参加演出(上から降りてくる)の長さ(秒)
    constexpr float kLeaveAnimTime     = 0.6f;  // 退出演出(縮んで消える)の長さ(秒)
    constexpr float kJoinDropHeight    = 7.0f;  // 参加時に降りてくる高さ(m)
    constexpr float kPillarHeight      = 12.0f; // 光の柱の高さ(m)

    // タイトルは全体を見渡すカメラなので、壁の見た目の高さを実際の約4割に下げる(Botの視線・弾が遮られる判定は本番と同じ)
    constexpr float kTitleWallHeightScale = 0.4f;
    // 外周の柵の見た目の高さの倍率。柵は1mと低く、外から斜めに見ても画面をふさがないので、そのままの高さで描く
    constexpr float kTitleOuterWallHeightScale = 1.0f;



    // モデルの正面は-Z基準なので、向きたい方向Dに対するyaw(ラジアン)は atan2(-D.x, -D.z)(GameSceneと同じ流儀)
    inline float YawToward(const Vector3& dir) { return atan2f(-dir.x, -dir.z); }
    // yaw(ラジアン)の向きの、水平な長さ1の前向き(YawToward の逆)
    inline Vector3 ForwardFromYaw(float yaw) { return Vector3(-sinf(yaw), 0.0f, -cosf(yaw)); }

    // 上から見た2点の距離(m。高さの差は数えない)
    inline float DistXZ(const Vector3& a, const Vector3& b)
    {
        const float dx = a.x - b.x;
        const float dz = a.z - b.z;
        return sqrtf(dx * dx + dz * dz);
    }

    // ばねのように目標へ寄せる(動き出しも止まり際もなめらか。行き過ぎない)。velは呼ぶ側が持ち続ける速さ、
    // smoothTimeはおよそ寄り切るまでの秒、dtはこのフレームの秒。タイトルのカメラのカットを切り替える時に使う。
    // 減り方 e^(-omega×dt) を3次の式で近くした値を、毎フレームの残る割合にしている
    inline float SmoothDamp(float cur, float target, float& vel, float smoothTime, float dt)
    {
        const float omega = 2.0f / std::max(0.0001f, smoothTime);                   // ばねの強さ
        const float x = omega * dt;
        const float decay = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);  // このフレームで残る割合
        const float change = cur - target;                                          // 目標までの差
        const float temp = (vel + omega * change) * dt;
        vel = (vel - omega * temp) * decay;
        return target + (change + temp) * decay;
    }
    // 上の SmoothDamp を x・y・z それぞれに掛ける
    inline Vector3 SmoothDamp(const Vector3& cur, const Vector3& target, Vector3& vel, float smoothTime, float dt)
    {
        return Vector3(SmoothDamp(cur.x, target.x, vel.x, smoothTime, dt),
                       SmoothDamp(cur.y, target.y, vel.y, smoothTime, dt),
                       SmoothDamp(cur.z, target.z, vel.z, smoothTime, dt));
    }

    // 点pから線分abまでの最短距離(このフレームで弾が通過した区間とBotの体の中心との距離に使う。
    // 弾は1フレームで0.3m以上進むので、端点だけで判定するとすり抜けることがある)
    inline float DistPointSegment(const Vector3& p, const Vector3& a, const Vector3& b)
    {
        const Vector3 ab = b - a;
        const float lenSq = ab.LengthSquared();
        const float t = (lenSq > 1e-8f) ? std::clamp((p - a).Dot(ab) / lenSq, 0.0f, 1.0f) : 0.0f;
        return (a + ab * t - p).Length();
    }
}

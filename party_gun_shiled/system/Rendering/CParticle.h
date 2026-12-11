#pragma once
#include "commontypes.h"

// 1粒のパーティクル：初速で飛び出し、重力で落下し、空気抵抗で減速しながら色がフェードして消えていく
class CParticle
{
public:
    // 出す時に1回呼ぶ(位置・初速・寿命(秒)・始めと終わりの色・空気抵抗・重力)
    void Init(
        const Vector3& position,
        const Vector3& velocity,
        float lifeTime,
        const Color& colorStart,
        const Color& colorEnd,
        float resistance,
        float gravity = 9.8f);

    void Update(float deltaSeconds);  // 経った時間・速さ・位置をdeltaSeconds(秒)だけ進める

    bool IsAlive() const { return m_age < m_lifeTime; }  // 寿命が残っているか
    Vector3 GetPosition() const { return m_position; }
    Color GetColor() const;  // 経過時間に応じてcolorStart~colorEndを補間した色を返す

private:
    Vector3 m_position{};   // 現在位置
    Vector3 m_velocity{};   // 現在の速度
    float   m_lifeTime = 1.0f;   // 生存時間(秒)
    float   m_age = 0.0f;        // 生成からの経過時間(秒)
    float   m_resistance = 1.0f; // 空気抵抗(速度の減衰率)
    Color   m_colorStart{};      // 開始色
    Color   m_colorEnd{};        // 終了色(αを0にすると消えるように見える)
    float   m_gravity = 9.8f;    // 重力加速度(0にすると落下せず、その場で弾けて消える)
};

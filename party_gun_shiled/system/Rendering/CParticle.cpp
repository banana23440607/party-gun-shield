#include "CParticle.h"

void CParticle::Init(
    const Vector3& position,
    const Vector3& velocity,
    float lifeTime,
    const Color& colorStart,
    const Color& colorEnd,
    float resistance,
    float gravity)
{
    m_position = position;
    m_velocity = velocity;
    m_lifeTime = lifeTime;
    m_age = 0.0f;
    m_resistance = resistance;
    m_colorStart = colorStart;
    m_colorEnd = colorEnd;
    m_gravity = gravity;
}

void CParticle::Update(float deltaSeconds)
{
    m_age += deltaSeconds;  // 生存時間を進める

    // 空気抵抗で速度を減衰させる
    float damping = 1.0f - m_resistance * deltaSeconds;
    if (damping < 0.0f) damping = 0.0f;
    m_velocity *= damping;

    // 重力で下方向へ加速させる(0なら落下せず、その場で減速して弾ける)
    m_velocity.y -= m_gravity * deltaSeconds;

    // 速度を積分して位置を更新する
    m_position += m_velocity * deltaSeconds;
}

Color CParticle::GetColor() const
{
    float t = m_lifeTime > 0.0f ? m_age / m_lifeTime : 1.0f;  // 経過時間の割合(0~1)
    if (t > 1.0f) t = 1.0f;

    Color result;
    result.x = m_colorStart.x + (m_colorEnd.x - m_colorStart.x) * t;
    result.y = m_colorStart.y + (m_colorEnd.y - m_colorStart.y) * t;
    result.z = m_colorStart.z + (m_colorEnd.z - m_colorStart.z) * t;
    result.w = m_colorStart.w + (m_colorEnd.w - m_colorStart.w) * t;
    return result;
}

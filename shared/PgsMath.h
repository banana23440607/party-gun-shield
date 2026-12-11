#pragma once
#include <cmath>

// ゲームとサーバーで共有するコード用の、小さな3次元ベクトル型と道具。
// ゲームは DirectXTK の SimpleMath を使っているが、サーバーは Linux(Azure)でも動かすので、
// 共有するコード(マップのデータ・審判・爆弾積み木の転がり)は DirectX に頼らないこの型で書く
namespace Pgs
{
    // 位置・向き・速さに使う3つの数(x=東, y=上, z=北。単位は使う所による。位置なら m)
    struct V3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;

        constexpr V3() = default;
        constexpr V3(float ax, float ay, float az) : x(ax), y(ay), z(az) {}

        V3 operator+(const V3& o) const { return V3(x + o.x, y + o.y, z + o.z); }
        V3 operator-(const V3& o) const { return V3(x - o.x, y - o.y, z - o.z); }
        V3 operator*(float s) const { return V3(x * s, y * s, z * s); }
        V3 operator/(float s) const { return V3(x / s, y / s, z / s); }
        V3& operator+=(const V3& o) { x += o.x; y += o.y; z += o.z; return *this; }
        V3& operator-=(const V3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
        V3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }

        float Dot(const V3& o) const { return x * o.x + y * o.y + z * o.z; }  // 内積(長さ1どうしなら、間の角度の cos)
        float LengthSq() const { return Dot(*this); }
        float Length() const { return std::sqrt(LengthSq()); }
        // 長さ1にした向き(長さがほぼ0なら0のまま)
        V3 Normalized() const
        {
            const float len = Length();
            return (len > 1e-6f) ? (*this / len) : V3();
        }
        V3 Flat() const { return V3(x, 0.0f, z); }  // 水平だけ(高さを0に)
    };

    constexpr float kPi = 3.14159265358979f;

    // 上から見た水平の距離(高さの差は見ない)
    inline float DistXZ(const V3& a, const V3& b)
    {
        const float dx = a.x - b.x;
        const float dz = a.z - b.z;
        return std::sqrt(dx * dx + dz * dz);
    }
}

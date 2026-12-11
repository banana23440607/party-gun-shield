// SimpleMath(DirectXTKの数学の型)の定数の中身。
// DirectXTKから使うのは数学の型だけで、ほとんどはヘッダーで足りる。ライブラリ(directxtk.lib、41MB)にしか無いのが
// この定数だけなので、ここに置いてライブラリをつながずに済ませている。値はDirectXTKの SimpleMath.cpp と同じ(右手系で、前は-Z)
#include <SimpleMath.h>

namespace DirectX
{
    namespace SimpleMath
    {
        const Vector2 Vector2::Zero = { 0.f, 0.f };    // すべて0
        const Vector2 Vector2::One = { 1.f, 1.f };     // すべて1
        const Vector2 Vector2::UnitX = { 1.f, 0.f };   // X向きの長さ1
        const Vector2 Vector2::UnitY = { 0.f, 1.f };   // Y向きの長さ1

        const Vector3 Vector3::Zero = { 0.f, 0.f, 0.f };       // すべて0
        const Vector3 Vector3::One = { 1.f, 1.f, 1.f };        // すべて1
        const Vector3 Vector3::UnitX = { 1.f, 0.f, 0.f };      // X向きの長さ1
        const Vector3 Vector3::UnitY = { 0.f, 1.f, 0.f };      // Y向きの長さ1
        const Vector3 Vector3::UnitZ = { 0.f, 0.f, 1.f };      // Z向きの長さ1
        const Vector3 Vector3::Up = { 0.f, 1.f, 0.f };         // 上
        const Vector3 Vector3::Down = { 0.f, -1.f, 0.f };      // 下
        const Vector3 Vector3::Right = { 1.f, 0.f, 0.f };      // 右
        const Vector3 Vector3::Left = { -1.f, 0.f, 0.f };      // 左
        const Vector3 Vector3::Forward = { 0.f, 0.f, -1.f };   // 前(右手系なので-Z)
        const Vector3 Vector3::Backward = { 0.f, 0.f, 1.f };   // 後ろ

        const Vector4 Vector4::Zero = { 0.f, 0.f, 0.f, 0.f };   // すべて0
        const Vector4 Vector4::One = { 1.f, 1.f, 1.f, 1.f };    // すべて1
        const Vector4 Vector4::UnitX = { 1.f, 0.f, 0.f, 0.f };  // X向きの長さ1
        const Vector4 Vector4::UnitY = { 0.f, 1.f, 0.f, 0.f };  // Y向きの長さ1
        const Vector4 Vector4::UnitZ = { 0.f, 0.f, 1.f, 0.f };  // Z向きの長さ1
        const Vector4 Vector4::UnitW = { 0.f, 0.f, 0.f, 1.f };  // W向きの長さ1

        // 単位行列(何も変えない行列)
        const Matrix Matrix::Identity = { 1.f, 0.f, 0.f, 0.f,
                                          0.f, 1.f, 0.f, 0.f,
                                          0.f, 0.f, 1.f, 0.f,
                                          0.f, 0.f, 0.f, 1.f };

        const Quaternion Quaternion::Identity = { 0.f, 0.f, 0.f, 1.f };  // 回転していない向き
    }
}

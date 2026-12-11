#pragma once
#include "commontypes.h"

// 弾の見た目(かわいい「飴玉」)。
// 丸い飴の体に、白いつやを2つ乗せ、後ろに小さな泡を3つ並べてしっぽにする。少しぷるぷる揺れる。
// 当たり判定には関わらない(見た目だけ)。本編(GameScene)とタイトルの裏の試合で同じ物を使う
namespace BulletLook
{
    // 弾の種類で色を変える(どれも同じ形)
    enum class Kind
    {
        Normal,     // 普通の弾: いちごの飴(ピンク)
        Charged,    // 溜め撃ち: レモンの飴(黄色。体は大きく描く)
        Arc,        // 曲射の弾: ぶどうの飴(紫)
        Reflected,  // パリィ返しの弾: ソーダの飴(水色)
    };

    // 球のメッシュと色の入れ物を作る(何度呼んでもよい。2回目からは何もしない)
    void Init();

    // 1発を描く。radiusは体の半径(m)、velは飛んでいる向きと速さ(しっぽの向きに使う)、
    // cameraPosはカメラの位置(つやをカメラ側に乗せる)、ageは弾が出てからの秒(ぷるぷる揺れる速さに使う)。
    // 呼ぶ前に、ふつうの3Dのシェーダー(Shader3D)を使う状態にしておく
    void Draw(const Vector3& pos, const Vector3& vel, float radius, Kind kind, const Vector3& cameraPos, float age);
}

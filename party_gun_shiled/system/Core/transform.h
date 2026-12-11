#pragma once
#include	"CommonTypes.h"

/**
 * @struct SRT
 * @brief 大きさ(Scale)・回転(Rotation)・位置(Translation)をまとめた構造体。GetMatrix() で1つの行列にする
 */
struct SRT {
	Vector3 scale = { 1.0f,1.0f,1.0f };  ///< 大きさの倍率(1で元の大きさ)
	Vector3 rot = { 0.0f,0.0f,0.0f };    ///< 回転(ラジアン。x=X軸まわり、y=Y軸まわり(左右の向き)、z=Z軸まわり)
	Vector3 pos = { 0.0f,0.0f,0.0f };    ///< 位置(m)
	Vector3 pivot = { 0.0f,0.0f,0.0f };	 ///< 回転の中心(この点を中心に回す)


	Matrix4x4 GetMatrix() const {
		// 大きさ → 回転(pivot を中心に) → 位置、の順に掛けた行列を作って返す

		// 平行移動
		Matrix4x4 tmtx;
		tmtx = Matrix4x4::CreateTranslation(pos.x, pos.y, pos.z);

		// 回転
		Matrix4x4 rmtx;
		rmtx = Matrix4x4::CreateFromYawPitchRoll(rot.y,rot.x,rot.z);

		// ピボット処理
		Matrix4x4 pivotmtx1;
		Matrix4x4 pivotmtx2;
		pivotmtx1 = Matrix4x4::CreateTranslation(-pivot.x, -pivot.y, -pivot.z);
		pivotmtx2 = Matrix4x4::CreateTranslation(pivot.x, pivot.y, pivot.z);

		// 拡大縮小
		Matrix4x4 smtx;
		smtx = Matrix4x4::CreateScale(scale.x, scale.y, scale.z);

		// 合成
		Matrix4x4 mtx = smtx * pivotmtx1 * rmtx * pivotmtx2 * tmtx;

		return mtx;
	}
};

/**
 * @struct SRTQ
 * @brief SRT に回転のクオータニオン(quat)を足したもの。アニメーションの骨の姿勢などで使う
 */
struct SRTQ :public SRT{
	Quaternion	quat = { 0.0f,0.0f,0.0f,1.0f };

	SRTQ(){
		scale = Vector3(1, 1, 1);		// scale
		pos = Vector3(0, 0, 0);			// pos
		rot = Vector3(0, 0, 0);			// rot
		quat = Quaternion(0, 0, 0, 1);	// quat
	};
};

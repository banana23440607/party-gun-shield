#pragma once
#include	"CommonTypes.h"
#include	<algorithm>

// 当たり判定の形(球・線分・AABB・OBB)と、それらが重なっているかを調べる関数
namespace PGS {namespace GE {
	namespace Collision {
		// 球(中心と半径。m)
		struct BoundingSphere {
			Vector3	center;
			float	radius;
		};

		// 線分
		struct Segment {
			Vector3		startpoint;				// 開始点
			Vector3		endpoint;				// 終了点
		};

		// ワールドの軸にそろえた箱(AABB)。minとmaxは両端の角
		struct BoundingBoxAABB {
			Vector3 min;
			Vector3 max;
		};

		// 回せる箱(OBB)。SetOBBで作る。min・maxは回す前の箱(AABB)の両端
		struct BoundingBoxOBB : public BoundingBoxAABB {
			Vector3 worldcenter;	// 箱の真ん中(ワールド)

			// 箱の向きを表す3つの軸(X・Y・Z。長さ1)
			Vector3 axisX;
			Vector3 axisY;
			Vector3 axisZ;

			// 箱の幅・高さ・奥行(m。軸ごとの全長)
			float	lengthx;
			float	lengthy;
			float	lengthz;
		};

		// 真ん中と幅・高さ・奥行からAABBを作る(負の大きさは正にして使う)
		BoundingBoxAABB SetAABB(Vector3 centerposition, float width, float height, float depth);

		// OBBの上で点に一番近い点を求めて、answerへ入れる
		void ClosestPtPointOBB(Vector3 point, BoundingBoxOBB obb, Vector3& answer);

		// OBBと点の距離(m)を求める。点が箱の中なら0
		float DistPointOBB(Vector3 point, BoundingBoxOBB obb);

		// 回転・真ん中・大きさからOBBを作る
		BoundingBoxOBB SetOBB(
			Vector3 rot,					// 向き(回転の角度。ラジアン。x・y・zの軸まわり)
			Vector3 pos,					// 真ん中の位置(ワールド)
			float width,					// 幅
			float height,					// 高さ
			float depth);					// 奥行き

		// 球とOBBが重なっていればtrue(OBBと球の中心の距離が半径より短い)
		bool CollisionSphereOBB(
			BoundingSphere sphere,
			BoundingBoxOBB obb);

		// OBBどうしが重なっていればtrue(分離軸判定)
		bool CollisionOBB(
			const BoundingBoxOBB& obbA,
			const BoundingBoxOBB& obbB);

		// 線分とAABBの交差判定(スラブ法)。交差していればtrueを返し、線分上で最初に箱へ入る位置を
		// 始点0〜終点1の割合でoutTEnterへ入れる(始点が箱の内側にある場合は0)
		bool IntersectSegmentAABB(const Segment& seg, const BoundingBoxAABB& box, float& outTEnter);

	} // namespace Collision
}}// namespace PGS::GE::Collision

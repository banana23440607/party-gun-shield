#include    "commontypes.h"
#include	"collision.h"

namespace PGS {
	namespace GE {
		namespace Collision {

			// 分離軸1本について、2つのOBBをその軸へ写した影が重なっているかを調べる(重なっていればtrue)
			bool CompareLengthOBB(
				const BoundingBoxOBB& ObbA,		// OBB-A
				const BoundingBoxOBB& ObbB,		// OBB-B
				const Vector3& vecSeparate,		// 分離軸
				const Vector3& vecDistance)		// 中心座標を結んだベクトル
			{
				// 中心間ベクトルを分離軸に射影した長さ
				float centerDist = std::abs(vecDistance.Dot(vecSeparate));

				// OBB-Aを分離軸に射影した長さの1/2
				float rA = std::abs(ObbA.axisX.Dot(vecSeparate)) * ObbA.lengthx * 0.5f
					+ std::abs(ObbA.axisY.Dot(vecSeparate)) * ObbA.lengthy * 0.5f
					+ std::abs(ObbA.axisZ.Dot(vecSeparate)) * ObbA.lengthz * 0.5f;

				// OBB-Bを分離軸に射影した長さの1/2
				float rB = std::abs(ObbB.axisX.Dot(vecSeparate)) * ObbB.lengthx * 0.5f
					+ std::abs(ObbB.axisY.Dot(vecSeparate)) * ObbB.lengthy * 0.5f
					+ std::abs(ObbB.axisZ.Dot(vecSeparate)) * ObbB.lengthz * 0.5f;

				// centerDist > rA + rB なら分離している
				return centerDist <= rA + rB;
			}

			// 分離軸判定: どれか1本の軸で影が離れていれば重なっていない。全部の軸で重なっていれば重なっている
			bool CollisionOBB(
				const BoundingBoxOBB& obbA,
				const BoundingBoxOBB& obbB) {
				// 中心間ベクトル
				Vector3 vecD = obbB.worldcenter - obbA.worldcenter;

				// 15本の分離軸(2つの箱の3軸ずつで6本と、その組み合わせの外積で9本)
				Vector3 axes[15];
				axes[0] = obbA.axisX; axes[1] = obbA.axisY; axes[2] = obbA.axisZ;
				axes[3] = obbB.axisX; axes[4] = obbB.axisY; axes[5] = obbB.axisZ;
				axes[6]  = obbA.axisX.Cross(obbB.axisX);
				axes[7]  = obbA.axisX.Cross(obbB.axisY);
				axes[8]  = obbA.axisX.Cross(obbB.axisZ);
				axes[9]  = obbA.axisY.Cross(obbB.axisX);
				axes[10] = obbA.axisY.Cross(obbB.axisY);
				axes[11] = obbA.axisY.Cross(obbB.axisZ);
				axes[12] = obbA.axisZ.Cross(obbB.axisX);
				axes[13] = obbA.axisZ.Cross(obbB.axisY);
				axes[14] = obbA.axisZ.Cross(obbB.axisZ);

				for (int i = 0; i < 15; i++) {
					float len = axes[i].Length();
					if (len < 1e-6f) continue;  // 平行な軸どうしの外積(長さ0)は飛ばす
					axes[i] = axes[i] * (1.0f / len);
					if (!CompareLengthOBB(obbA, obbB, axes[i], vecD))
						return false;
				}

				return true;
			}


			// 真ん中と幅・高さ・奥行からAABBを作る
			BoundingBoxAABB SetAABB(Vector3 centerposition, float width, float height, float depth) {

				BoundingBoxAABB aabb{};

				width = fabs(width);
				height = fabs(height);
				depth = fabs(depth);

				aabb.min.x = centerposition.x - width / 2.0f;
				aabb.min.y = centerposition.y - height / 2.0f;
				aabb.min.z = centerposition.z - depth / 2.0f;

				aabb.max.x = centerposition.x + width / 2.0f;
				aabb.max.y = centerposition.y + height / 2.0f;
				aabb.max.z = centerposition.z + depth / 2.0f;

				return aabb;
			}

			// OBBの上で点に一番近い点を求めて、answerへ入れる
			void ClosestPtPointOBB(Vector3 point, BoundingBoxOBB obb, Vector3& answer)
			{
				// OBBの真ん中から点へのベクトル
				Vector3 diff = point - obb.worldcenter;

				answer = obb.worldcenter;

				// OBBの軸ごとの成分に直す(軸の長さは1の前提)
				float obbaxisx = diff.Dot(obb.axisX);
				float obbaxisy = diff.Dot(obb.axisY);
				float obbaxisz = diff.Dot(obb.axisZ);

				// 軸ごとに、箱の範囲の中へ収める
				obbaxisx = std::clamp(obbaxisx, -0.5f * obb.lengthx, 0.5f * obb.lengthx);
				obbaxisy = std::clamp(obbaxisy, -0.5f * obb.lengthy, 0.5f * obb.lengthy);
				obbaxisz = std::clamp(obbaxisz, -0.5f * obb.lengthz, 0.5f * obb.lengthz);

				// ワールド座標に変換
				answer = obb.worldcenter + obb.axisX * obbaxisx + obb.axisY * obbaxisy + obb.axisZ * obbaxisz;
			}

			// OBBと点の距離を求める
			float DistPointOBB(Vector3 point, BoundingBoxOBB obb)
			{
				Vector3 answer{};

				// OBBの上で点に一番近い点
				ClosestPtPointOBB(point, obb, answer);
				// 距離を求める
				float length = (answer - point).Length();

				return length;
			}

			// 回転・真ん中・大きさからOBBを作る
			BoundingBoxOBB SetOBB(
				Vector3 rot,					// 向き(回転の角度。ラジアン)
				Vector3 pos,					// 真ん中の位置(ワールド)
				float width,					// 幅
				float height,					// 高さ
				float depth)					// 奥行
			{
				BoundingBoxOBB obb{};

				BoundingBoxAABB aabb = SetAABB(pos, width, height, depth);
				obb.max = aabb.max;
				obb.min = aabb.min;

				Matrix4x4 mtx = Matrix4x4::CreateFromYawPitchRoll(rot.y, rot.x, rot.z);  // 回転の行列の1〜3行目が、箱のX・Y・Z軸

				obb.axisX = Vector3(mtx._11, mtx._12, mtx._13);
				obb.axisY = Vector3(mtx._21, mtx._22, mtx._23);
				obb.axisZ = Vector3(mtx._31, mtx._32, mtx._33);

				obb.lengthx = width;
				obb.lengthy = height;
				obb.lengthz = depth;

				obb.worldcenter = pos;

				return obb;
			}

			// OBBと球の当たり判定
			bool CollisionSphereOBB(
				BoundingSphere sphere,
				BoundingBoxOBB obb)
			{
				// OBBと点の距離を求める
				float lng = DistPointOBB(sphere.center, obb);

				if (lng < sphere.radius)
				{
					return true;
				}

				return false;
			}

			bool IntersectSegmentAABB(const Segment& seg, const BoundingBoxAABB& box, float& outTEnter)
			{
				// スラブ法: X/Y/Zそれぞれの軸で「線分が箱の厚みの内側にいる区間[t1,t2]」を求め、
				// 3軸の区間の共通部分が空でなければ交差している
				const Vector3 d = seg.endpoint - seg.startpoint;
				const float start[3] = { seg.startpoint.x, seg.startpoint.y, seg.startpoint.z };
				const float dir[3] = { d.x, d.y, d.z };
				const float bmin[3] = { box.min.x, box.min.y, box.min.z };
				const float bmax[3] = { box.max.x, box.max.y, box.max.z };

				float tEnter = 0.0f;
				float tExit = 1.0f;
				for (int axis = 0; axis < 3; axis++)
				{
					if (std::fabs(dir[axis]) < 1e-6f)
					{
						// この軸方向に動かない線分は、始点がスラブの外なら絶対に交差しない
						if (start[axis] < bmin[axis] || start[axis] > bmax[axis]) return false;
						continue;
					}

					const float inv = 1.0f / dir[axis];
					float t1 = (bmin[axis] - start[axis]) * inv;
					float t2 = (bmax[axis] - start[axis]) * inv;
					if (t1 > t2) std::swap(t1, t2);

					tEnter = (std::max)(tEnter, t1);
					tExit = (std::min)(tExit, t2);
					if (tEnter > tExit) return false;
				}

				outTEnter = tEnter;
				return true;
			}
		}
	}
}

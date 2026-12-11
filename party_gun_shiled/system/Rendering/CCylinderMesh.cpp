#include	<iostream>
#include	"CCylinderMesh.h"

/**
 * @brief 円柱メッシュの初期化処理
 *
 * 指定された分割数・半径・高さ・色で、円柱の頂点とインデックスを作る。
 *
 * @param divx 円周方向の分割数
 * @param radius 円柱の半径
 * @param height 円柱の高さ
 * @param color 頂点カラー
 */
void CCylinderMesh::Init(
	int		divx,
	float	radius,
	float	height,
	Color color)
{
	// 大きさを覚える
	m_height = height;
	m_radius = radius;

	// 分割数
	m_division_x = divx;

	// 頂点カラー
	m_color = color;

	// 頂点データ生成
	CreateVertex();
}

/**
 * @brief 円柱メッシュの頂点とインデックスデータを生成する
 *
 * 側面、上面、底面を構成するすべての頂点・インデックスを計算し、
 * m_vertices と m_indices に入れる。
 *
 * @note
 * 側面・上面・底面では法線方向が異なるため、
 * 同じ座標でも頂点を共有しない。
 */
void CCylinderMesh::CreateVertex()
{
	// 頂点・インデックスデータクリア
	m_vertices.clear();
	m_indices.clear();

	// 分割数の安全対策
	if (m_division_x < 3) {
		m_division_x = 3;
	}

	// 半径・高さの安全対策
	if (m_radius <= 0.0f) {
		m_radius = 1.0f;
	}

	if (m_height <= 0.0f) {
		m_height = 1.0f;
	}

	const unsigned int div = static_cast<unsigned int>(m_division_x);

	// ------------------------------------------------------------
	// 1. 側面用の頂点を作成
	//    側面の法線は、中心軸から外側へ向かうベクトル(Y成分は0。横方向だけを見る)
	// ------------------------------------------------------------
	const unsigned int sideBottomStart = AddRing(0.0f, nullptr);     // 側面 下リング
	const unsigned int sideTopStart = AddRing(m_height, nullptr);    // 側面 上リング

	// ------------------------------------------------------------
	// 2. 側面インデックスを作成
	//    三角形リスト
	// ------------------------------------------------------------
	for (unsigned int i = 0; i < div; ++i)
	{
		const unsigned int bottom0 = sideBottomStart + i;
		const unsigned int bottom1 = sideBottomStart + i + 1;
		const unsigned int top0 = sideTopStart + i;
		const unsigned int top1 = sideTopStart + i + 1;

		// 1枚目
		m_indices.emplace_back(bottom0);
		m_indices.emplace_back(top1);
		m_indices.emplace_back(bottom1);

		// 2枚目
		m_indices.emplace_back(bottom0);
		m_indices.emplace_back(top0);
		m_indices.emplace_back(top1);
	}

	// ------------------------------------------------------------
	// 3. 底面(法線はすべて下向き) 4. 上面(法線はすべて上向き)
	// ------------------------------------------------------------
	AddCap(0.0f, Vector3(0.0f, -1.0f, 0.0f), false);
	AddCap(m_height, Vector3(0.0f, 1.0f, 0.0f), true);
}

/**
 * @brief 頂点を1つ足す(法線は長さ1にそろえ、色は円柱の色)
 */
void CCylinderMesh::AddVertex(const Vector3& position, const Vector3& normal)
{
	VERTEX_3D v{};

	v.Position = position;

	v.Normal = normal;
	v.Normal.Normalize();

	v.Diffuse = m_color;

	m_vertices.emplace_back(v);
}

/**
 * @brief 高さ y に、円周の点を1周(最初と最後は同じ場所。分割数+1個)並べる
 *
 * @param y 並べる高さ
 * @param fixedNormal 法線。nullptr なら側面用に、中心軸から外側へ向かう向きにする
 * @return 並べた最初の頂点の番号
 */
unsigned int CCylinderMesh::AddRing(float y, const Vector3* fixedNormal)
{
	const unsigned int start = static_cast<unsigned int>(m_vertices.size());
	const unsigned int div = static_cast<unsigned int>(m_division_x);
	for (unsigned int i = 0; i <= div; ++i)
	{
		const float azimuth =
			(2.0f * PI * static_cast<float>(i)) /
			static_cast<float>(div);

		const float c = cosf(azimuth);
		const float s = sinf(azimuth);

		Vector3 position(
			m_radius * c,
			y,
			m_radius * s
		);

		AddVertex(position, fixedNormal ? *fixedNormal : Vector3(c, 0.0f, s));
	}
	return start;
}

/**
 * @brief ふたの面(底面・上面)を作る: 真ん中の頂点・外周の1周・扇形の三角形
 *
 * @param y 面の高さ
 * @param normal 面の法線(底面は下向き、上面は上向き。外周の頂点も同じ向き)
 * @param top 上面か(三角形の頂点の回る向きを、底面と逆にする)
 */
void CCylinderMesh::AddCap(float y, const Vector3& normal, bool top)
{
	const unsigned int centerIndex = static_cast<unsigned int>(m_vertices.size());
	AddVertex(Vector3(0.0f, y, 0.0f), normal);
	const unsigned int ringStart = AddRing(y, &normal);

	const unsigned int div = static_cast<unsigned int>(m_division_x);
	for (unsigned int i = 0; i < div; ++i)
	{
		m_indices.emplace_back(centerIndex);
		m_indices.emplace_back(ringStart + (top ? i + 1 : i));
		m_indices.emplace_back(ringStart + (top ? i : i + 1));
	}
}
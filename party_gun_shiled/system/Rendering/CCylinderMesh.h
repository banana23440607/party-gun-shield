#pragma once
#include	"CommonTypes.h"
#include	"CMesh.h"

/**
 * @brief 円柱メッシュを生成・管理するクラス
 *
 * 指定された分割数、半径、高さで、円柱の頂点・インデックスを作る。
 * 底面が y=0、上面が y=高さ(原点は底面の真ん中)
 */
class CCylinderMesh : public CMesh {
public:
	/**
	 * @brief 円柱メッシュの初期化を行う
	 *
	 * @param divx 円周方向の分割数
	 * @param radius 円柱の半径
	 * @param height 円柱の高さ
	 * @param color 頂点の描画色
	 */
	void Init(
		int		divx,
		float	radius,
		float	height,
		Color color);

	/**
	 * @brief 頂点データを生成する
	 *
	 * 円柱の側面と、上下のふたの頂点・インデックスを作る。
	 */
	void CreateVertex();

private:
	// ---- CreateVertex の部品 ----
	void AddVertex(const Vector3& position, const Vector3& normal);         // 頂点を1つ足す(法線は長さ1に)
	unsigned int AddRing(float y, const Vector3* fixedNormal);              // 高さ y に円周の点を1周並べる(最初の番号を返す)
	void AddCap(float y, const Vector3& normal, bool top);                  // ふたの面(底面・上面)

	/**
	 * @brief 円周方向の分割数
	 */
	unsigned int m_division_x = 1;

	/**
	 * @brief 円柱の半径
	 */
	float  m_radius = 100.0f;

	/**
	 * @brief 円柱の高さ
	 */
	float  m_height = 100.0f;

	/**
	 * @brief 頂点カラー
	 */
	Color m_color;
};

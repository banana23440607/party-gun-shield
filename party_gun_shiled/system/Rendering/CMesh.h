#pragma once
#include	<vector>
#include	"renderer.h"

// メッシュ(頂点とインデックス)の元になるクラス。形を作るのは子のクラス(箱・球・円柱・モデルのファイル)
class CMesh {
protected:
	std::vector<VERTEX_3D>	m_vertices;		// 頂点
	std::vector<uint32_t>	m_indices;		// インデックス(3つで三角形1枚)
public:
	virtual ~CMesh() {

	}
	// 頂点データ取得
	const std::vector<VERTEX_3D>& GetVertices() const{
		return m_vertices;
	}

	// インデックスデータ取得
	const std::vector<unsigned int>& GetIndices() const {
		return m_indices;
	}
};


#pragma once
#include	"CommonTypes.h"
#include	"CMesh.h"


// 箱(直方体)のメッシュ。原点が箱の真ん中。角の8つの頂点を全部の面で共有するので、
// 法線は真ん中から角への向きになる(面ごとにくっきりした陰にはならない)
class CBoxMesh : public CMesh {
	// 頂点の位置を長さ1にして、法線にする(真ん中から角への向き)
	void Normalize(
		Vector3 vec, 
		Vector3& Normal) {

		vec.Normalize();
		Normal = vec;

	}

public:
	void Init(float width,
		float height,
		float depth,
		Color color)
	{
		// サイズを保存
		m_lengthx = width;
		m_lengthy = height;
		m_lengthz = depth;


		// カラー値を保存
		m_color = color;

		// 箱のインデックスデータを作成
		CreateIndex();

		// 箱の頂点データを作成
		CreateVertex();
	}

	// 頂点データ生成
	void CreateVertex() {
		// 頂点クリア
		m_vertices.clear();

		m_vertices.resize(12);	// 使うのは0〜7の8つ(8〜11は使わない)
		m_vertices[0].Position.x = -(m_lengthx / 2.0f);
		m_vertices[0].Position.y = (m_lengthy / 2.0f);
		m_vertices[0].Position.z = -(m_lengthz / 2.0f);

		m_vertices[1].Position.x = (m_lengthx / 2.0f);
		m_vertices[1].Position.y = (m_lengthy / 2.0f);
		m_vertices[1].Position.z = -(m_lengthz / 2.0f);

		m_vertices[2].Position.x = (m_lengthx / 2.0f);
		m_vertices[2].Position.y = -(m_lengthy / 2.0f);
		m_vertices[2].Position.z = -(m_lengthz / 2.0f);

		m_vertices[3].Position.x = -(m_lengthx / 2.0f);
		m_vertices[3].Position.y = -(m_lengthy / 2.0f);
		m_vertices[3].Position.z = -(m_lengthz / 2.0f);

		m_vertices[4].Position.x = -(m_lengthx / 2.0f);
		m_vertices[4].Position.y = (m_lengthy / 2.0f);
		m_vertices[4].Position.z = (m_lengthz / 2.0f);

		m_vertices[5].Position.x = (m_lengthx / 2.0f);
		m_vertices[5].Position.y = (m_lengthy / 2.0f);
		m_vertices[5].Position.z = (m_lengthz / 2.0f);

		m_vertices[6].Position.x = (m_lengthx / 2.0f);
		m_vertices[6].Position.y = -(m_lengthy / 2.0f);
		m_vertices[6].Position.z = (m_lengthz / 2.0f);

		m_vertices[7].Position.x = -(m_lengthx / 2.0f);
		m_vertices[7].Position.y = -(m_lengthy / 2.0f);
		m_vertices[7].Position.z = (m_lengthz / 2.0f);

		for (int i = 0; i < 8; i++) {
			// 頂点カラー設定
			m_vertices[i].Diffuse = m_color;

			// ノーマライズ
			Normalize(
				m_vertices[i].Position,
				m_vertices[i].Normal);
		}
	}

	// インデックス生成
	void CreateIndex() {
		struct FACE {
			unsigned int idx[3];
		};

		// インデックスデータクリア
		m_indices.clear();

		// インデックスを生成
		FACE faces[12];

		faces[0].idx[0] = 0;		// 手前(z-)
		faces[0].idx[1] = 1;
		faces[0].idx[2] = 2;

		faces[1].idx[0] = 2;
		faces[1].idx[1] = 3;
		faces[1].idx[2] = 0;

		faces[2].idx[0] = 5;		// 奥(z+)
		faces[2].idx[1] = 4;
		faces[2].idx[2] = 7;

		faces[3].idx[0] = 7;
		faces[3].idx[1] = 6;
		faces[3].idx[2] = 5;

		faces[4].idx[0] = 4;		// 左側(x-)
		faces[4].idx[1] = 0;
		faces[4].idx[2] = 7;

		faces[5].idx[0] = 0;
		faces[5].idx[1] = 3;
		faces[5].idx[2] = 7;

		faces[6].idx[0] = 1;		// 右側(x+)
		faces[6].idx[1] = 5;
		faces[6].idx[2] = 6;

		faces[7].idx[0] = 1;
		faces[7].idx[1] = 6;
		faces[7].idx[2] = 2;

		faces[8].idx[0] = 0;		// 上側(y+)
		faces[8].idx[1] = 4;
		faces[8].idx[2] = 1;

		faces[9].idx[0] = 4;
		faces[9].idx[1] = 5;
		faces[9].idx[2] = 1;

		faces[10].idx[0] = 3;		// 下側(y-)
		faces[10].idx[1] = 2;
		faces[10].idx[2] = 7;

		faces[11].idx[0] = 6;
		faces[11].idx[1] = 7;
		faces[11].idx[2] = 2;

		// インデックス登録
		for (int i = 0; i < 12; i++) {
			m_indices.emplace_back(faces[i].idx[0]);
			m_indices.emplace_back(faces[i].idx[1]);
			m_indices.emplace_back(faces[i].idx[2]);
		}

	}


private:
	Color m_color;
	float m_lengthx = 0.0f;
	float m_lengthy = 0.0f;
	float m_lengthz = 0.0f;
};
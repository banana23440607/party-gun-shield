#include	<memory>
#include    "commontypes.h"
#include	"CStaticMesh.h"
#include	"AssimpPerse.h"

bool CStaticMesh::Load(std::string filename, std::string texturedirectory)
{
	std::vector<PGS::GE::myAssimp::SUBSET> subsets{};					// サブセット情報
	std::vector<std::vector<PGS::GE::myAssimp::VERTEX>> vertices{};	// 頂点データ（メッシュ単位）
	std::vector<std::vector<unsigned int>> indices{};					// インデックスデータ（メッシュ単位）
	std::vector<PGS::GE::myAssimp::MATERIAL> materials{};				// マテリアル

	// assimpを使用してモデルデータを取得
	if (!PGS::GE::myAssimp::GetModelData(filename, texturedirectory)) return false;  // 読めなかった(中身は空のまま)

	subsets = PGS::GE::myAssimp::GetSubsets();							// サブセット情報取得
	vertices = PGS::GE::myAssimp::GetVertices();						// 頂点データ（メッシュ単位）
	indices = PGS::GE::myAssimp::GetIndices();							// インデックスデータ（メッシュ単位）
	materials = PGS::GE::myAssimp::GetMaterials();						// マテリアル情報取得

	m_diffusetextures = PGS::GE::myAssimp::GetDiffuseTextures();		// ディフューズのテクスチャ(中身を受け取る)	

	// 頂点データ作成(メッシュごとの頂点を1本につなげる。どこからどこまでかはサブセットが持つ)

	for (const auto& mv : vertices)
	{
		for (auto& v : mv)
		{
			VERTEX_3D vertex{};
			vertex.Position = Vector3(v.pos.x, v.pos.y, v.pos.z);
			vertex.Normal = Vector3(v.normal.x, v.normal.y, v.normal.z);
			vertex.TexCoord = Vector2(v.texcoord.x, v.texcoord.y);
			vertex.Diffuse = Color(v.color.r, v.color.g, v.color.b, v.color.a);

			vertex.bonecnt = v.bonecnt;
			for (int i = 0; i < 4; i++)
			{
				vertex.BoneIndex[i] = 0;
				vertex.BoneWeight[i] = 0.0f;
				vertex.BoneName[i] = "";
			}

			for (int i = 0; i < v.bonecnt; i++) 
			{
				vertex.BoneIndex[i] = v.BoneIndex[i];
				vertex.BoneWeight[i] = v.BoneWeight[i];
				vertex.BoneName[i] = v.BoneName[i];
			}

			m_vertices.emplace_back(vertex);
		}
	}

	// インデックスデータ作成
	for (const auto& mi : indices)
	{
		for (auto& index : mi)
		{
			m_indices.emplace_back(index);
		}
	}

	// サブセットデータ作成
	for (const auto& sub : subsets)
	{
		SUBSET subset{};
		subset.VertexBase = sub.VertexBase;
		subset.VertexNum = sub.VertexNum;
		subset.IndexBase = sub.IndexBase;
		subset.IndexNum = sub.IndexNum;
		subset.MtrlName = sub.mtrlname;
		subset.MaterialIdx = sub.materialindex;					//	マテリアル配列のインデックス
		subset.MeshName = sub.meshname;							//	パーツ剛体アニメーション用のノード名
		m_subsets.emplace_back(subset);
	}

	// マテリアルデータ作成(表示のための)
	for (const auto& m : materials)
	{
		MATERIAL material{};
		material.Ambient = Color(m.Ambient.r, m.Ambient.g, m.Ambient.b, m.Ambient.a);
		material.Diffuse = Color(m.Diffuse.r, m.Diffuse.g, m.Diffuse.b, m.Diffuse.a);
		material.Specular = Color(m.Specular.r, m.Specular.g, m.Specular.b, m.Specular.a);
		material.Emission = Color(m.Emission.r, m.Emission.g, m.Emission.b, m.Emission.a);
		material.Shiness = m.Shiness;
		if (m.diffusetexturename.empty())
		{
			material.TextureEnable = FALSE;
		}
		else
		{
			material.TextureEnable = TRUE;
		}

		m_materials.emplace_back(material);
	}
	return true;
}

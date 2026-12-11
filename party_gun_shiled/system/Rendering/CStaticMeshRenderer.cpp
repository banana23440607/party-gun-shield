#include "CStaticMeshRenderer.h"

void CStaticMeshRenderer::Init(CStaticMesh& mesh)
{
	// 頂点バッファとインデックスバッファを生成
	CMeshRenderer::Init(mesh);

	// サブセット情報取得
	m_Subsets = mesh.GetSubsets();

	// diffuseテクスチャ情報取得
	m_DiffuseTextures = mesh.GetDiffuseTextures();

	// マテリアル情報取得	
	std::vector<MATERIAL> materials;
	materials = mesh.GetMaterials();

	// マテリアル数分ループしてマテリアルデータを生成
	for (int i = 0; i < materials.size(); i++)
	{
		// マテリアルオブジェクト生成
		std::unique_ptr<CMaterial> m = std::make_unique<CMaterial>();

		// マテリアル情報をセット
		m->Create(materials[i]);

		// マテリアルオブジェクトを配列に追加
		m_Materiales.push_back(std::move(m));
	}
}

void CStaticMeshRenderer::Draw()
{
	// インデックスバッファ・頂点バッファをセット
	BeforeDraw();

	// サブセットの数だけ繰り返す
	for (int i = 0; i < m_Subsets.size(); i++)
	{
		// マテリアルをセット(サブセットが持つマテリアルの番号を使う)
		m_Materiales[m_Subsets[i].MaterialIdx]->SetGPU();

		// マテリアルは「テクスチャあり」のつもりでも、実際のテクスチャ読み込みに失敗していて
		// nullptrのままのことがある(元データ側の問題。AssimpPerse.cpp参照)。ここでnullチェックせず
		// SetGPU()を呼ぶとnullptr参照でクラッシュするため、無ければテクスチャ無しとして扱う
		if (m_Materiales[m_Subsets[i].MaterialIdx]->isDiffuseTextureEnable() &&
			m_DiffuseTextures[m_Subsets[i].MaterialIdx])
		{
			m_DiffuseTextures[m_Subsets[i].MaterialIdx]->SetGPU();
		}

		// サブセットの描画
		DrawSubset(
			m_Subsets[i].IndexNum,							// 描画するインデックス数
			m_Subsets[i].IndexBase,							// 最初のインデックスバッファの位置
			m_Subsets[i].VertexBase);						// このサブセットの頂点の開始位置
	}
}

void CStaticMeshRenderer::DrawFlatColor(CMaterial& overrideMaterial)
{
	// インデックスバッファ・頂点バッファをセット
	BeforeDraw();

	// 全サブセット共通で、渡された単色マテリアルを使う(元のFBXマテリアル・テクスチャは一切参照しない)
	overrideMaterial.SetGPU();

	for (int i = 0; i < m_Subsets.size(); i++)
	{
		DrawSubset(
			m_Subsets[i].IndexNum,
			m_Subsets[i].IndexBase,
			m_Subsets[i].VertexBase);
	}
}

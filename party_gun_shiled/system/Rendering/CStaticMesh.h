#pragma once

#include	<string>
#include	<vector>
#include	<memory>
#include	"CTexture.h"
#include	"CMesh.h"
#include	"renderer.h"

// モデルのファイル(FBXなど)を読んだメッシュ。メッシュごとの頂点・インデックスを1本につなげ、
// サブセット(メッシュ1つ分の範囲とマテリアル)で分けて描く
class CStaticMesh : public CMesh {
public:
	// ファイルを読み込む(texturedirectoryはテクスチャのあるフォルダ)。読めなかった時は false(中身は空のまま)
	bool Load(std::string filename, std::string texturedirectory="");

	const std::vector<MATERIAL>& GetMaterials() {
		return m_materials;
	}

	const std::vector<SUBSET>& GetSubsets() {
		return m_subsets;
	}


	// ディフューズのテクスチャを渡す(中身を渡すので、2回目からは空)
	std::vector<std::unique_ptr<CTexture>> GetDiffuseTextures() {
		return std::move(m_diffusetextures);
	}

private:

	std::vector<MATERIAL> m_materials;					// マテリアル情報
	std::vector<SUBSET> m_subsets;						// サブセット情報

	std::vector<std::unique_ptr<CTexture>>	m_diffusetextures;	// ディフューズテクスチャ群
};

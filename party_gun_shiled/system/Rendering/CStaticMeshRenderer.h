#pragma once

#include	<unordered_map>
#include	"CStaticMesh.h"
#include	"CMeshRenderer.h"
#include	"CTexture.h"
#include    "CMaterial.h"

// モデルのファイルのメッシュ(CStaticMesh)を、サブセットごとにマテリアルとテクスチャを替えて描く道具
class CStaticMeshRenderer : public CMeshRenderer
{
	std::vector<SUBSET> m_Subsets;							// サブセット(メッシュ1つ分の範囲とマテリアルの番号)
	std::vector<std::unique_ptr<CTexture>> m_DiffuseTextures;	// マテリアルごとのテクスチャ(テクスチャの無い所・読めなかった所はnullptr)
	std::vector<std::unique_ptr<CMaterial>> m_Materiales;		// マテリアル

public:
	void Init(CStaticMesh& mesh);	// バッファ・マテリアルを作り、テクスチャを受け取る(meshのテクスチャは空になる)
	void Draw();					// 元のマテリアル・テクスチャで描く(ワールド行列は呼ぶ側がセットしておく)

	// 元のFBXマテリアル/テクスチャは使わず、渡された単色マテリアルで一律に塗りつぶして描画する。
	// ワールド行列は(パーツ変換が無いDraw()と同じく)呼び出し側が事前にRenderer::SetWorldMatrix()で
	// セットしておく前提(練習モードのダミー等、既存モデルを色替えして「別キャラ」に見せたい時に使う)
	void DrawFlatColor(CMaterial& overrideMaterial);
};

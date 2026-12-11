#pragma once
#include	<assimp/scene.h>  // 頂点・色・行列・クリップの型(aiVector3D・aiColor4D・aiMatrix4x4・aiAnimation)
#include	"CTexture.h"
#include	"CTreeNode.h"
#include	"transform.h"

// assimpでモデルのファイル(FBXなど)を読み、頂点・インデックス・マテリアル・テクスチャ・ボーン・クリップを取り出す。
// GetModelDataで読んだ結果をこのファイルの中の変数に置き、Get〜で受け取る(読むたびに上書きされるので、1つずつ読んで受け取る)
namespace PGS {namespace GE {namespace {}
namespace myAssimp
{
	// 読み込んだ頂点1つ
	struct VERTEX {
		std::string meshname;				// メッシュ名
		aiVector3D	pos;					// 位置
		aiVector3D	normal;					// 法線
		aiColor4D	color;					// 頂点カラー	
		aiVector3D	texcoord;				// テクスチャ座標	
		int			materialindex;			// マテリアルインデックス
		std::string mtrlname;				// マテリアル名

		int			BoneIndex[4];			// ボーンインデックス
		float		BoneWeight[4];			// ボーンウェイト
		std::string	BoneName[4];			// ボーン名
		int			bonecnt = 0;			// ボーン数
	};

	// メッシュ1つ分(頂点・インデックスの範囲とマテリアル)
	struct SUBSET {
		std::string meshname;				// メッシュ名
		int materialindex;					// マテリアルインデックス
		unsigned int VertexBase;			// 頂点バッファのベース
		unsigned int VertexNum;				// 頂点数
		unsigned int IndexBase;				// インデックスバッファのベース
		unsigned int IndexNum;				// インデックス数
		std::string	 mtrlname;				// マテリアル名
	};

	// マテリアル1つ
	struct MATERIAL {
		std::string mtrlname;					// マテリアル名
		aiColor4D	Ambient;					// アンビエント
		aiColor4D	Diffuse;					// ディフューズ
		aiColor4D	Specular;					// スペキュラ
		aiColor4D	Emission;					// エミッション
		float		Shiness;					// シャイネス
		std::string diffusetexturename;			// ディフューズテクスチャ名
	};

	// ウェイト情報
	struct WEIGHT {
		std::string bonename;						// ボーン名
		std::string meshname;						// メッシュ名
		float weight;								// ウェイト値
		int	vertexindex;							// 頂点インデックス
	};

	//ボーン構造体
	struct BONE
	{
		std::string bonename;						// ボーン名
		std::string meshname;						// メッシュ名(今は入れていない。空のまま)
		std::string armaturename;					// アーマチュア名(同じく空のまま)
		aiMatrix4x4 Matrix{};						// 親子関係を考慮した行列
		aiMatrix4x4 AnimationMatrix{};				// 自分の事だけを考えた行列
		aiMatrix4x4 OffsetMatrix{};					// ボーンオフセット行列
		int			idx;							// 配列の何番目か			
		std::vector<WEIGHT> weights;				// このボーンが影響を与える頂点インデックス・ウェイト値
	};

	// ファイルを読み込み、下のGet〜で受け取れる形にする。読めなかった時は false を返し、Get〜は空を返す
	bool GetModelData(std::string filename, std::string texturedirectory);

	std::vector<SUBSET> GetSubsets();

	std::vector<std::vector<VERTEX>> GetVertices();

	std::vector<std::vector<unsigned int>> GetIndices();

	std::vector<MATERIAL> GetMaterials();

	std::vector<std::unique_ptr<CTexture>> GetDiffuseTextures();	// 中身を渡すので、2回目からは空

	std::unordered_map<std::string, BONE> GetBoneDictionary();

	CTreeNode<std::string> GetBoneNameTree();	// ノードの名前の木。中身を渡すので、2回目からは空

	// 直近のGetModelData()で読み込んだシーンに含まれるアニメーション一覧を返す
	// (シーンの実体(Importer)はGetModelData内で破棄されずに保持し続けるため、ここで返すポインタは有効なまま)
	std::vector<aiAnimation*> GetAnimations();

	// 各ノード名の基準姿勢(アニメーションされてない時のローカル変換行列)を返す
	// (Kenney Blocky Charactersのような「パーツ剛体アニメーション」方式のモデルで、
	//  アニメーションチャンネルを持たない中間ノード(root等)の姿勢を補うために使う)
	std::unordered_map<std::string, Matrix4x4> GetNodeRestTransforms();
}
}	
} // namespace PGS::GE::myAssimp
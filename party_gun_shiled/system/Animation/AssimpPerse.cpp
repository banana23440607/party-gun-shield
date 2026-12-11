	#include	<vector>
#include	<iostream>
#include	<unordered_map>
#include	<cassert>
#include	<filesystem>
#include	"CTexture.h"
#include	"AssimpPerse.h"
#include	<assimp/Importer.hpp>     // ファイルを読む係(Assimp::Importer)
#include	<assimp/postprocess.h>    // 読む時の下ごしらえの指定(aiProcess_〜)
#include	"CTreeNode.h"
#include	"utility.h"

#ifdef _DEBUG
// Debug: 同梱のassimp(DLL を使う形。assimp-vc143-mtd.dll のインポートライブラリ)
#pragma comment(lib, "assimp-vc143-mtd.lib")
#endif
// Release: vcpkgの静的assimp一式を .vcxproj の AdditionalDependencies(Release|x64)で指定してリンクする

namespace PGS {namespace GE {namespace {}
namespace myAssimp{
	std::vector<std::vector<VERTEX>> g_vertices{};				// 頂点データ（メッシュ単位）

	std::vector<std::vector<unsigned int>> g_indices{};			// インデックスデータ（メッシュ単位）

	std::vector<SUBSET> g_subsets{};							// サブセット情報

	std::vector<MATERIAL> g_materials{};						// マテリアル

	std::vector<std::unique_ptr<CTexture>> g_diffuseTextures;	// ディフューズテクスチャ群

	std::unordered_map<std::string, BONE> g_BoneDictionary;		// ボーン辞書（キー：ボーン名）
	
	std::vector<std::vector<BONE>>	g_BonesPerMeshes;			// メッシュ単位でボーン情報を集めたもの

	CTreeNode<std::string>	g_AssimpNodeNameTree;				// assimpノード名ツリー

	std::vector<aiAnimation*> g_animations;						// 直近読み込んだシーンのアニメーション一覧
	std::unordered_map<std::string, aiMatrix4x4> g_nodeRestTransforms;	// ノード名ごとの基準ローカル変換行列
	std::unordered_map<unsigned int, std::string> g_meshIndexToNodeName;	// メッシュ配列の何番目がどのノードに属すか
	std::vector<std::unique_ptr<Assimp::Importer>> g_importers;	// 読み込んだシーンをずっと保持しておく置き場
	// (Importerはデストラクタでシーンを解放してしまうため、GetModelData内のローカル変数のままだと
	//  関数を抜けた瞬間にaiAnimation*が全部ダングリングポインタになる。プログラム終了まで持ち続けることで回避する)

	// ノードの名前の木を作る(親子関係をそのまま写す)
	void CreateNodeTree(aiNode* node, CTreeNode<std::string>* ptree) {

		ptree->m_nodedata = std::string(node->mName.C_Str());

		for (unsigned int n = 0; n < node->mNumChildren; n++)
		{
			std::unique_ptr<CTreeNode<std::string>> pchild = std::make_unique<CTreeNode<std::string>>();
			pchild->m_parent = ptree;
			ptree->Addchild(std::move(pchild));
			CreateNodeTree(node->mChildren[n], ptree->m_children.back().get());  // 今足した子へ進む
		}
	}

	CTreeNode<std::string> GetBoneNameTree()
	{
		return std::move(g_AssimpNodeNameTree);
	}

	// ノードを再帰で辿り、各ノードの基準姿勢と「このメッシュ番号はどのノードに属すか」を記録する
	// (Kenney Blocky Charactersのような「パーツ剛体アニメーション」方式のモデルで、
	//  頭・腕・胴体などパーツごとに個別のワールド行列を組み立てるために必要)
	void CollectNodeInfo(aiNode* node)
	{
		g_nodeRestTransforms[node->mName.C_Str()] = node->mTransformation;

		for (unsigned int m = 0; m < node->mNumMeshes; m++)
		{
			g_meshIndexToNodeName[node->mMeshes[m]] = node->mName.C_Str();
		}

		for (unsigned int n = 0; n < node->mNumChildren; n++)
		{
			CollectNodeInfo(node->mChildren[n]);
		}
	}

	// ボーン辞書を返す	
	std::unordered_map<std::string, BONE> GetBoneDictionary()
	{
		return g_BoneDictionary;
	}

	// 空のボーン辞書（キーはボーン名）を作成する（ノードを再帰で辿り空の辞書を作成する）
	void CreateEmptyBoneDictionary(aiNode* node)
	{
		BONE bone{};

		// ボーン名で参照できるように空のボーン情報をセットする
		g_BoneDictionary[node->mName.C_Str()] = bone;

		for (unsigned int n = 0; n < node->mNumChildren; n++)
		{
			CreateEmptyBoneDictionary(node->mChildren[n]);
		}
	}

	// サブセットに紐づいているボーン情報を取得する
	std::vector<BONE> GetBonesPerMesh(const aiMesh* mesh)
	{
		std::vector<BONE> bones;		// このサブセットメッシュで使用されているボーンコンテナ

		// ボーン数分ループ
		for (unsigned int bidx = 0; bidx < mesh->mNumBones; bidx++) {

			BONE bone{};

			// ボーン名取得
			bone.bonename = std::string(mesh->mBones[bidx]->mName.C_Str());

			// メッシュノード名・アーマチュアノード名は取っていない(bone.meshname・armaturename は空のまま)

			// ボーンオフセット行列取得
			bone.OffsetMatrix = mesh->mBones[bidx]->mOffsetMatrix;

			// ウェイト情報抽出
			bone.weights.clear();
			for (unsigned int widx = 0; widx < mesh->mBones[bidx]->mNumWeights; widx++) {

				WEIGHT w;
				w.meshname = bone.meshname;										// メッシュ名
				w.bonename = bone.bonename;										// ボーン名

				w.weight = mesh->mBones[bidx]->mWeights[widx].mWeight;			// 重み
				w.vertexindex = mesh->mBones[bidx]->mWeights[widx].mVertexId;	// 頂点インデックス
				bone.weights.emplace_back(w);
			}

			// コンテナに登録
			bones.emplace_back(bone);

			// ボーン辞書にも反映させる
			g_BoneDictionary[mesh->mBones[bidx]->mName.C_Str()].OffsetMatrix = mesh->mBones[bidx]->mOffsetMatrix;
		}

		return bones;
	}

	// ボーン名・ボーンの番号・ボーンの重みを頂点にセットする(1つの頂点に4つまで)
	void SetBoneDataToVertices() {

		// ボーンインデックスを初期化
		for (auto& vtbl : g_vertices) {
			for (auto& v : vtbl) {
				v.bonecnt = 0;
				for (int b = 0; b < 4; b++) {
					v.BoneIndex[b] = -1;
					v.BoneWeight[b] = 0.0f;
					v.BoneName[b] = "";
				}
			}
		}

		// メッシュ毎のボーンコンテナ
		int subsetid = 0;
		for (auto& bones : g_BonesPerMeshes) {

			// このサブセット内のボーンをひとつづつ取り出す
			for (auto& bone : bones)
			{
				for (auto& w : bone.weights) {
					int& idx = g_vertices[subsetid][w.vertexindex].bonecnt;

					g_vertices[subsetid][w.vertexindex].BoneName[idx] = w.bonename;	// ボーン名をセット
					g_vertices[subsetid][w.vertexindex].BoneWeight[idx] = w.weight;	// weight値をセット
					g_vertices[subsetid][w.vertexindex].BoneIndex[idx] = g_BoneDictionary[w.bonename].idx;

					//ボーンの配列番号をセット
					idx++;
					assert(idx <= 4);
				}
			}
			subsetid++;				// 次のメッシュへ
		}
	}

	// ボーン情報を取得する（ノードを再帰で辿りボーン情報を取得する）
	void GetBone(const aiScene* pScene)
	{
		// 空のボーン辞書を作成する（キー（ボーン名）だけの取り出し）
		CreateEmptyBoneDictionary(pScene->mRootNode);

		// ボーンの配列位置（インデックス値）を格納する
		unsigned int num = 0;						
		for (auto& data : g_BoneDictionary) 
		{											
			data.second.idx = num;					
			num++;									
		}					

		// メッシュ数分ループ
		for (unsigned int m = 0; m < pScene->mNumMeshes; m++)
		{
			aiMesh* mesh = pScene->mMeshes[m];

			// サブセットに紐づいているボーン情報を取得する
			std::vector<BONE> BonesPerMesh = GetBonesPerMesh(mesh);
			g_BonesPerMeshes.emplace_back(BonesPerMesh);
		}

		// 頂点データにボーン情報をセットする
		SetBoneDataToVertices();

		// ボーンのノード名ツリーを生成する
		g_AssimpNodeNameTree = CTreeNode<std::string>{};  // 前に読んだモデルの木を残さない(受け取らない読み方もあるので、毎回空から作る)
		CreateNodeTree(pScene->mRootNode, &g_AssimpNodeNameTree);
	}

	// ディフューズのテクスチャの一覧を渡す(中身を渡すので、2回目からは空)
	std::vector<std::unique_ptr<CTexture>> GetDiffuseTextures()
	{
		return std::move(g_diffuseTextures);
	}

	// マテリアルの色とディフューズのテクスチャを取り出す
	void GetMaterialData(const aiScene* pScene,std::string texturedirectory)
	{
		// マテリアル数分テクスチャ格納エリアを用意する
		g_diffuseTextures.resize(pScene->mNumMaterials);

		// マテリアルの数だけ繰り返す
		for (unsigned int m = 0; m < pScene->mNumMaterials; m++)
		{
			aiMaterial* material = pScene->mMaterials[m];

			// マテリアル名取得
			std::string mtrlname = std::string(material->GetName().C_Str());

			// マテリアル情報
			aiColor4D ambient;
			aiColor4D diffuse;
			aiColor4D specular;
			aiColor4D emission;
			float shiness;

			// ディフューズ
			if (AI_SUCCESS == aiGetMaterialColor(material, AI_MATKEY_COLOR_DIFFUSE, &diffuse)) {
			}
			else {
					diffuse = aiColor4D(1.0f, 1.0f, 1.0f, 1.0f);
			}

			// アンビエント(FBXは未定義のことが多く、その場合0,0,0のままだと光が当たらない面が真っ黒になるため、
			// ディフューズと同じ色にフォールバックする)
			if (AI_SUCCESS == aiGetMaterialColor(material, AI_MATKEY_COLOR_AMBIENT, &ambient)) {
			}
			else {
					ambient = diffuse;
			}

			// スペキュラ
			if (AI_SUCCESS == aiGetMaterialColor(material, AI_MATKEY_COLOR_SPECULAR, &specular)) {
			}
			else {
					specular = aiColor4D(0.0f, 0.0f, 0.0f, 0.0f);
			}

			// エミッション
			if (AI_SUCCESS == aiGetMaterialColor(material, AI_MATKEY_COLOR_EMISSIVE, &emission)) {
			}
			else {
					emission = aiColor4D(0.0f, 0.0f, 0.0f, 0.0f);
			}

			// シャイネス
			if (AI_SUCCESS == aiGetMaterialFloat(material, AI_MATKEY_SHININESS, &shiness)) {
			}
			else {
					shiness = 0.0f;
			}

			// このマテリアルに紐づいているディフューズテクスチャ数分ループ
			std::vector<std::string> texpaths{};

			for (unsigned int t = 0; t < material->GetTextureCount(aiTextureType_DIFFUSE); t++)
			{
				aiString path{};

				// t番目のテクスチャパス取得
				if (AI_SUCCESS == material->Get(AI_MATKEY_TEXTURE(aiTextureType_DIFFUSE, t), path))
				{
					// テクスチャパス取得
					std::string texpath = std::string(path.C_Str());

					texpaths.push_back(texpath);
					// 内蔵テクスチャかどうかを判断する
					if (auto tex = pScene->GetEmbeddedTexture(path.C_Str())) {

						std::unique_ptr<CTexture> texture =std::make_unique<CTexture>();

						// 内蔵テクスチャの場合
						bool sts = texture->LoadFromFemory(
							(unsigned char*)tex->pcData,			// 先頭アドレス
							tex->mWidth);			// テクスチャサイズ（メモリにある場合幅がサイズ）	
						if (sts) {
							g_diffuseTextures[m] = std::move(texture);
						}
						else {
							std::cout << "[GetMaterialData] 内蔵テクスチャ読み込み失敗: " << texpath << std::endl;
						}

					}
					else {
						// 外部テクスチャファイルの場合
						std::unique_ptr<CTexture>	texture;
						texture = std::make_unique<CTexture>();

						// texpathはFBX内に記録された参照パスをそのまま使うが、モデル制作者の環境の
						// 絶対パス(例: "C:\Users\Usuario\...\Atlas_Monsters.png")がそのまま埋め込まれて
						// いるファイルがある(モンスターのパックの一部のモデル)。
						// texturedirectoryと単純結合すると開けないパスになるため、ファイル名部分だけを
						// 取り出して結合する(「テクスチャはモデルと同じフォルダに置く」という
						// このプロジェクトの規約と合わせれば、ファイル名さえ合っていれば解決する)
						std::string texfilename = std::filesystem::path(texpath).filename().string();
						std::string texname = texturedirectory + "/" + texfilename;

						bool sts=texture->Load(texname);
						if (sts) {
							g_diffuseTextures[m] = std::move(texture);
						}
						else {
							// 読み込み失敗時、g_diffuseTextures[m]はnullptrのまま残る(描く側 CStaticMeshRenderer は、
							// nullptr ならテクスチャ無しとして描く)。どのファイルが無いか分かるよう、実際に試したパスを出力しておく
							std::cout << "[GetMaterialData] テクスチャ読み込み失敗: " << texname
								<< " (元のtexpath: " << texpath << ")" << std::endl;
						}

					}
				}
				// テクスチャのパスを取れなかった場合は、空のテクスチャを入れておく
				else
				{
					std::unique_ptr<CTexture>	texture;
					texture = std::make_unique<CTexture>();
					g_diffuseTextures[m] = std::move(texture);
				}
			}

			// マテリアル情報を保存
			MATERIAL mtrl{};

			mtrl.mtrlname = mtrlname;
			mtrl.Ambient = ambient;
			mtrl.Diffuse = diffuse;
			mtrl.Specular = specular;
			mtrl.Emission = emission;
			mtrl.Shiness = shiness;

			if (texpaths.size() == 0)
				mtrl.diffusetexturename = "";
			else
				mtrl.diffusetexturename = texpaths[0];

			g_materials.push_back(mtrl);
		}

	}

	bool GetModelData(std::string filename,std::string texturedirectory)
	{
		// 日本語のパスでも読めるよう、UTF-8の文字列にして渡す
		const std::string srcUtf8 = utility::PathToUtf8String(filename);

		// シーン情報構築
		// (ローカル変数のImporterだと関数を抜けた瞬間にシーンが破棄され、アニメーションデータが無効になってしまうため、
		//  ヒープに確保してg_importersで保持し続ける。破棄はプログラム終了時でよい)
		auto importer = std::make_unique<Assimp::Importer>();

		// シーン情報を構築
		const aiScene* pScene = importer->ReadFile(
			srcUtf8.c_str(),
			aiProcessPreset_TargetRealtime_MaxQuality |
			aiProcess_ConvertToLeftHanded |
			aiProcess_PopulateArmatureData);

		// 読み込み領域をクリア(読めなかった時も、前のモデルの物を受け取らないよう空にする)
		g_vertices.clear();
		g_indices.clear();
		g_materials.clear();
		g_diffuseTextures.clear();
		g_subsets.clear();
		g_BoneDictionary.clear();
		g_BonesPerMeshes.clear();
		g_nodeRestTransforms.clear();
		g_meshIndexToNodeName.clear();
		g_animations.clear();
		g_AssimpNodeNameTree = CTreeNode<std::string>{};

		if (pScene == nullptr || pScene->mRootNode == nullptr)
		{
			// 読めなかった(ファイルが無い・壊れている)。落とさず、空のまま返す(呼ぶ側が何も描かない)
			std::cout << "[GetModelData] 読み込み失敗: " << filename << " (" << importer->GetErrorString() << ")" << std::endl;
			return false;
		}

		// ノード情報(基準姿勢・メッシュ番号→ノード名)を収集しておく
		CollectNodeInfo(pScene->mRootNode);

		// マテリアル情報取得
		GetMaterialData(pScene,texturedirectory);

		g_vertices.resize(pScene->mNumMeshes);

		for (unsigned int m = 0; m < pScene->mNumMeshes; m++)
		{
			aiMesh* mesh = pScene->mMeshes[m];

			// メッシュ名取得
			std::string meshname = std::string(mesh->mName.C_Str());

			//　頂点数分ループ
			for (unsigned int vidx = 0; vidx < mesh->mNumVertices; vidx++)
			{
				// 頂点データ
				VERTEX	v{};
				v.meshname = meshname;		// メッシュ名セット

				// 座標		
				v.pos = mesh->mVertices[vidx];

				// この頂点が使用しているマテリアルのインデックス番号（メッシュ内の）
				// を使用してマテリアル名をセット
				v.materialindex = mesh->mMaterialIndex;

				v.mtrlname = g_materials[mesh->mMaterialIndex].mtrlname;

				// 法線あり？
				if (mesh->HasNormals()) {
					v.normal = mesh->mNormals[vidx];
				}
				else
				{
					v.normal = aiVector3D(0.0f, 0.0f, 0.0f);
				}

				// 頂点カラー？（０番目）
				if (mesh->HasVertexColors(0)) {
					v.color = mesh->mColors[0][vidx];
				}
				else
				{
					v.color = aiColor4D(1.0f, 1.0f, 1.0f, 1.0f);
				}

				// テクスチャあり？（０番目）
				if (mesh->HasTextureCoords(0)) {
					v.texcoord = mesh->mTextureCoords[0][vidx];
				}
				else
				{
					v.texcoord = aiVector3D(0.0f, 0.0f, 0.0f);
				}

				// 頂点データを追加
				g_vertices[m].push_back(v);
			}
		}

		// メッシュの数だけ繰り返す
		// インデックスデータ作成
		g_indices.resize(pScene->mNumMeshes);
		for (unsigned int m = 0; m < pScene->mNumMeshes; m++)
		{
			aiMesh* mesh = pScene->mMeshes[m];

			// メッシュ名取得
			std::string meshname = std::string(mesh->mName.C_Str());

			// インデックス数分ループ
			for (unsigned int fidx = 0; fidx < mesh->mNumFaces; fidx++)
			{
				aiFace face = mesh->mFaces[fidx];

 				assert(face.mNumIndices <= 3);	// 三角形以下であればOK（縮退ポリゴン）

				// インデックスデータを追加
				for (unsigned int i = 0; i < face.mNumIndices; i++)
				{
					g_indices[m].push_back(face.mIndices[i]);
				}
			}
		}

		// サブセット情報を生成
		g_subsets.resize(pScene->mNumMeshes);
		for (unsigned int m = 0; m < g_subsets.size(); m++)
		{
			g_subsets[m].IndexNum = static_cast<unsigned int>(g_indices[m].size());
			g_subsets[m].VertexNum = static_cast<unsigned int>(g_vertices[m].size());
			g_subsets[m].VertexBase = 0;
			g_subsets[m].IndexBase = 0;
			// メッシュ自体の名前(mesh->mName)は"Scene"等の意味の無い名前になっていることが多いため、
			// 代わりに「このメッシュを持っているノードの名前」(torso/arm-left等)を優先して使う
			if (g_meshIndexToNodeName.count(m))
			{
				g_subsets[m].meshname = g_meshIndexToNodeName[m];
			}
			else if (!g_vertices[m].empty())
			{
				g_subsets[m].meshname = g_vertices[m][0].meshname;
			}
			// 頂点の無いメッシュでも落ちないよう、マテリアルはメッシュから直接取る
			const unsigned int materialIndex = pScene->mMeshes[m]->mMaterialIndex;
			g_subsets[m].materialindex = materialIndex;
			g_subsets[m].mtrlname = (materialIndex < g_materials.size()) ? g_materials[materialIndex].mtrlname : std::string();
		}

		// メッシュごとの頂点・インデックスの開始位置(それより前のメッシュの、頂点・インデックスの数の合計)を求める	
		for (int m = 0; m < g_subsets.size(); m++)
		{
			// 頂点バッファのベースを計算
			g_subsets[m].VertexBase = 0;
			for (int i = m - 1; i >= 0; i--) {
				g_subsets[m].VertexBase += g_subsets[i].VertexNum;
			}

			// インデックスバッファのベースを計算
			g_subsets[m].IndexBase = 0;
			for (int i = m - 1; i >= 0; i--) {
				g_subsets[m].IndexBase += g_subsets[i].IndexNum;
			}
		}

		// ボーン情報取得
		GetBone(pScene);

		// アニメーション一覧を取得
		for (unsigned int a = 0; a < pScene->mNumAnimations; a++)
		{
			g_animations.push_back(pScene->mAnimations[a]);
		}

		// シーンの実体をここで手放さず保持し続ける(上のg_animationsのポインタを有効なままにするため)
		g_importers.push_back(std::move(importer));
		return true;
	}

	std::vector<SUBSET> GetSubsets() 
	{
		return g_subsets;
	}

	// 頂点データ(メッシュごと)の写しを返す
	std::vector<std::vector<VERTEX>> GetVertices() 
	{
		return g_vertices;		// 頂点データ（メッシュ単位）
	}

	std::vector<std::vector<unsigned int>> GetIndices() 
	{
		return g_indices;		// インデックスデータ（メッシュ単位）
	}

	std::vector<MATERIAL> GetMaterials()
	{
		return g_materials;		// マテリアル
	}

	std::vector<aiAnimation*> GetAnimations()
	{
		return g_animations;		// 直近読み込んだシーンのアニメーション一覧
	}

	std::unordered_map<std::string, Matrix4x4> GetNodeRestTransforms()
	{
		std::unordered_map<std::string, Matrix4x4> result;
		for (const auto& pair : g_nodeRestTransforms)
		{
			result[pair.first] = utility::aiMtxToDxMtx(pair.second);
		}
		return result;
	}
}
}
}
#pragma once

#include "transform.h"
#include "CStaticMesh.h"
#include "CTreeNode.h"	
#include "renderer.h"
#include "BoneCombMatrix.h"
#include "CStaticMeshRenderer.h"
#include <string>
#include <unordered_map>
#include <vector>

// assimp のクリップの型。ここではポインタで持つだけなので、名前だけを知らせる(中身は CAnimationMesh.cpp と、
// クリップの名前・長さを読む .cpp が <assimp/anim.h> で読む。assimp の重いヘッダーを、アニメを使う全部のファイルへ広げないため)
struct aiAnimation;
struct aiNodeAnim;

// ボーンで動くメッシュ(スキンメッシュ)。FBXをassimpで読み、クリップの再生位置からボーンの行列を求める。
// 1つのモデル(ファイル)につき1つ作り、同じモデルの人どうしで共有する(再生位置は CAnimationObject が1体ごとに持つ)
class CAnimationMesh : public CStaticMesh
{
protected:
	// ボーン辞書(ボーンの名前 → ボーンの情報)
	std::unordered_map<std::string, BONE> m_BoneDictionary{};

	// 今のクリップ(SetCurrentAnimationで選ぶ。nullptrなら動かさない)
	aiAnimation* m_CurrentAnimation{};

	// 1本のボーンだけ、別のクリップの姿勢で上書きする。銃・盾を持つ腕を、歩き・走りの間も
	// 構えの姿勢(holding-right/left)に固定して、持ち物が腕振りでブラブラしないようにする。
	// メッシュは同じモデルの人どうしで共有なので、呼ぶ側が毎回のUpdateの直前に設定し直す
	const aiAnimation* m_OverrideAnimation = nullptr;
	std::string        m_OverrideBone;           // 上書きするボーンの名前
	float              m_OverrideWeight = 1.0f;  // 上書きの強さ(0〜1)

	// どれかのクリップで動くボーンの、基準の姿勢(FBXのノードの元の変換)。
	// クリップにキーが無いボーン(Kenneyの待機には足と体の中心(root)のキーが無い)は、この姿勢を使う
	// (使わないと、ほかの人の姿勢や、両足が真ん中に重なって1本に見える姿が残ってしまう)
	std::unordered_map<std::string, SRTQ> m_RestPose;
	// 大きさのキーを使うか(どのキーも0.5〜2倍の範囲に収まるモデルだけ。Kenneyは伸び縮みに使っている。
	// 単位の換算で100倍などが入っているモデルは、大きさを1のままにする)
	bool m_UseScaleKeys = false;

	// 上書きの設定があれば、localposemap のそのボーンを上書きクリップの先頭の姿勢に替える
	void ApplyBoneOverride(std::unordered_map<std::string, SRTQ>& localposemap);

	// ---- Load の部品(呼ぶ順は Load を見る) ----
	void CopyBoneDictionary();		// ボーン辞書を assimp の形から DirectX の形へ写す
	void FixRotationKeyJumps();		// 回転のキーの「飛び」(約180°回ったキー)を、前後の正しいキーの補間に置き換える
	void PrepareRestPose();			// 動くボーンの基準の姿勢と、大きさのキーを使うか

	// trueならキー数を超えたら先頭へ戻ってループ再生、falseなら最後のキーで止まったままにする
	// (倒れるモーションなど、1回きりで最後の姿勢を見せたいクリップのため)
	bool m_CurrentAnimationLoop = true;

	// このメッシュ(ファイル)に含まれる全アニメーション一覧(Load()時に取得)
	std::vector<aiAnimation*> m_Animations{};

	// assimpのノードの名前の木(親子関係が分かる。ボーンの行列を親から順に求めるのに使う)
	CTreeNode<std::string>	m_AssimpNodeNameTree{};

	// 描く道具
	CStaticMeshRenderer m_StaticMeshRenderer{};

	// クリップの再生位置CurrentFrame(tick)での、ボーンごとのローカルの姿勢を作る。loopは引数で渡す
	// (混ぜる元と先で、別々のループの有無を使えるようにするため。m_CurrentAnimationLoopとは別)
	void BuildLocalPoseMap(
		const aiAnimation* animationdata,
		float CurrentFrame,
		bool loop,
		std::unordered_map<std::string, SRTQ>& localposemap);
	// ボーン1本の、再生位置 t(tick)の姿勢を、前後のキーの間を補間して求める
	SRTQ SampleChannel(const aiNodeAnim* nodeAnim, double t, bool loop, double duration) const;

public:
	// loop=falseにすると、最後のキーまで進んだ後ループせずそこで止まる(倒れるモーションなど)
	void SetCurrentAnimation(aiAnimation* currentanimation, bool loop = true);

	// 現在選択中のアニメーションを読み取る(このメッシュは同じモデルを使う全プレイヤーで共有されるため、
	// 一時的に別のクリップへ切り替えて何か計算した後、元の状態へ戻したい呼び出し元向け)
	aiAnimation* GetCurrentAnimation() const { return m_CurrentAnimation; }
	bool GetCurrentAnimationLoop() const { return m_CurrentAnimationLoop; }

	// FBXを読み込み、メッシュ・ボーン・クリップを用意する(texturedirectoryはテクスチャのあるフォルダ)。読めなかった時は false
	bool Load(std::string filename, std::string texturedirectory = "");

	// このメッシュに含まれる全アニメーション一覧(名前・長さ確認用。UIのチェックリスト等に使う)
	const std::vector<aiAnimation*>& GetAnimations() const { return m_Animations; }

	// 名前でアニメーションを検索する(見つからなければnullptr)
	aiAnimation* FindAnimation(const std::string& name) const;

	// 1本のボーン(boneName)だけ、anim の姿勢で上書きする。nullptrで上書きしない(持つ腕を構えに固定するのに使う)。
	// weight は上書きの強さ(0〜1)。固定する・外すを少しずつ切り替えて、腕がパッと動かないようにする
	void SetBoneOverride(const aiAnimation* anim, const std::string& boneName, float weight = 1.0f)
	{
		m_OverrideAnimation = (weight > 0.001f) ? anim : nullptr;
		m_OverrideBone = (m_OverrideAnimation != nullptr) ? boneName : std::string();
		m_OverrideWeight = weight;
	}

	// boneA と boneB のうち、clip の先頭の姿勢で rest(基準のクリップ。無ければ回転なし)から大きく回っている方の名前。
	// 「右手で構える」クリップで実際に上がる腕を見つけるのに使う(ボーンの左右の名前がモデルの左右と逆のことがあるため)
	std::string MoreRotatedBone(const aiAnimation* clip, const aiAnimation* rest, const std::string& boneA, const std::string& boneB);

	// 名前のボーンの、今のポーズでのモデル空間の行列(手に銃・盾を持たせるのに使う)。
	// メッシュは同じモデルの人どうしで共有なので、その人のUpdate()の直後に呼ぶ。無ければfalse
	bool GetBoneModelMatrix(const std::string& name, Matrix4x4& out) const
	{
		auto it = m_BoneDictionary.find(name);
		if (it == m_BoneDictionary.end()) return false;
		// Matrix = オフセット × (自分のアニメ × 親までのアニメ)。オフセットを外すと、ボーンそのものの姿勢になる
		out = it->second.OffsetMatrix.Invert() * it->second.Matrix;
		return true;
	}

	// 名前のボーンに一番強く付いている頂点のうち、ボーンの原点から一番遠い点(ボーンの空間)。腕なら手の先
	bool GetBoneTipLocal(const std::string& name, Vector3& out) const
	{
		auto it = m_BoneDictionary.find(name);
		if (it == m_BoneDictionary.end()) return false;
		const int idx = it->second.idx;
		float best = -1.0f;
		for (const auto& v : GetVertices())
		{
			// 一番重みの大きいボーンがこのボーンの頂点だけを見る
			int top = -1;
			float topW = 0.0f;
			for (int i = 0; i < v.bonecnt && i < 4; i++)
			{
				if (v.BoneWeight[i] > topW) { topW = v.BoneWeight[i]; top = v.BoneIndex[i]; }
			}
			if (top != idx) continue;
			const Vector3 p = Vector3::Transform(v.Position, it->second.OffsetMatrix);  // ボーンの空間へ
			const float d = p.LengthSquared();
			if (d > best) { best = d; out = p; }
		}
		return best >= 0.0f;
	}

	// 親から順に、ボーンごとの最終の行列(ボーンコンビネーション行列)を求める(木を再帰でたどる)
	void UpdateBoneMatrix(CTreeNode<std::string>* ptree, Matrix4x4 matrix);

	// 今のクリップの再生位置での姿勢を求め、ボーンの行列をbonecombarrayへ入れる
	void Update(BoneCombMatrix& bonecombarray, float CurrentFrame);  // CurrentFrameは再生位置(tick。小数のまま、キーの間を補間する)

	// 描画
	void Draw();

	// 元のFBXマテリアル/テクスチャを使わず単色で描画する(練習モードのダミー等に使う)
	void DrawFlatColor(CMaterial& overrideMaterial) { m_StaticMeshRenderer.DrawFlatColor(overrideMaterial); }
};

#include	<iostream>
#include	<algorithm>
#include	<cmath>
#include	"CAnimationMesh.h"
#include	"AssimpPerse.h"  // assimp で読んだクリップ(aiAnimation)の中身
#include	"utility.h"

// 名前でクリップを探す(見つからなければnullptr)
aiAnimation* CAnimationMesh::FindAnimation(const std::string& name) const
{
	for (aiAnimation* anim : m_Animations)
	{
		if (name == anim->mName.C_Str())
		{
			return anim;
		}
	}
	return nullptr;
}

// boneA と boneB のうち、clip の先頭の姿勢で rest(基準のクリップ。無ければ回転なし)から大きく回っている方の名前
std::string CAnimationMesh::MoreRotatedBone(const aiAnimation* clip, const aiAnimation* rest, const std::string& boneA, const std::string& boneB)
{
	std::unordered_map<std::string, SRTQ> poseClip, poseRest;
	BuildLocalPoseMap(clip, 0.0f, false, poseClip);
	if (rest != nullptr) BuildLocalPoseMap(rest, 0.0f, false, poseRest);
	auto turned = [&](const std::string& name)
		{
			auto c = poseClip.find(name);
			if (c == poseClip.end()) return 0.0f;
			Quaternion r(0.0f, 0.0f, 0.0f, 1.0f);
			auto rr = poseRest.find(name);
			if (rr != poseRest.end()) r = rr->second.quat;
			const float d = std::fabs(c->second.quat.Dot(r));  // 1に近いほど同じ向き
			return 1.0f - (std::min)(1.0f, d);
		};
	return (turned(boneA) >= turned(boneB)) ? boneA : boneB;
}

void CAnimationMesh::SetCurrentAnimation(aiAnimation * currentanimation, bool loop) {
	m_CurrentAnimation = currentanimation;
	m_CurrentAnimationLoop = loop;
}

void CAnimationMesh::Draw()
{
	// メッシュ描画
	m_StaticMeshRenderer.Draw();
}


// モデルを読み込み、アニメーションに使う物を用意する(部品の関数は、この下に呼ぶ順で並ぶ)
bool CAnimationMesh::Load(std::string filename, std::string texturedirectory) 
{
	// メッシュ読み込み(読めなかった時は、ここから先を用意しない)
	if (!CStaticMesh::Load(filename, texturedirectory)) return false;

	CopyBoneDictionary();		// アニメーションデータ: ボーン辞書を assimp の形から DirectX の形へ写す

	// ボーン名ツリー取得
	m_AssimpNodeNameTree = PGS::GE::myAssimp::GetBoneNameTree();

	// アニメーション一覧取得(名前でループ再生できるように、後から検索できる形で保持しておく)
	m_Animations = PGS::GE::myAssimp::GetAnimations();

	FixRotationKeyJumps();		// 回転のキーの「飛び」を直す
	PrepareRestPose();			// 動くボーンの基準の姿勢と、大きさのキーを使うか

	// レンダラ初期化
	m_StaticMeshRenderer.Init(*this);
	return true;
}

// アニメーションデータ(ASSIMP用): ボーン辞書(ボーン名をキーにしてボーン情報が取れる)を、DirectX の行列の形へ写す
void CAnimationMesh::CopyBoneDictionary()
{
	std::unordered_map<std::string, PGS::GE::myAssimp::BONE> assimp_BoneDictionary{};

	// ボーン辞書を取る(ボーンの名前をキーにしてボーンの情報が取れる)
	assimp_BoneDictionary = PGS::GE::myAssimp::GetBoneDictionary();

	for (auto& asimpbone : assimp_BoneDictionary) {
		BONE dxbone;

		dxbone.meshname = asimpbone.second.meshname;
		dxbone.armaturename = asimpbone.second.armaturename;
		dxbone.bonename = asimpbone.second.bonename;
		dxbone.idx = asimpbone.second.idx;

		dxbone.OffsetMatrix = utility::aiMtxToDxMtx(asimpbone.second.OffsetMatrix);
		dxbone.AnimationMatrix = Matrix4x4::Identity;
		dxbone.Matrix = Matrix4x4::Identity;

		dxbone.weights.clear();
		for (auto& asimpweight : asimpbone.second.weights)
		{
			WEIGHT dxweight;
			dxweight.bonename = asimpweight.bonename;
			dxweight.meshname = asimpweight.meshname;
			dxweight.vertexindex = asimpweight.vertexindex;
			dxweight.weight = asimpweight.weight;
			dxbone.weights.push_back(dxweight);
		}

		m_BoneDictionary[asimpbone.first] = dxbone;
	}																	
}

// 回転のキーの「飛び」を直す。Kenneyの歩き・走りには、頭・胴などが1〜2キーだけ約180°回ったキーが混ざっている
// (FBXの回転は角度で入っていて、+179°→-179°のまたぎを読み込み側が直線で補間したためとみられる)。
// そのままだと、その瞬間だけ体がくるっと回り、前へ歩いているのに一瞬こちらを向いて見える。直前の正しいキーから急に100°より大きく
// 飛び、数キー以内に元(60°未満)へ戻るキーは、前後の正しいキーの間を球面線形補間した値に置き換える
void CAnimationMesh::FixRotationKeyJumps()
{
	auto angleBetween = [](const aiQuaternion& a, const aiQuaternion& b)
		{
			const float d = std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
			return 2.0f * std::acos((std::min)(1.0f, d)) * 57.29578f;  // 度
		};
	constexpr float kJumpDeg = 100.0f;   // これより大きく飛んだら「飛び」の候補
	constexpr float kBackDeg = 60.0f;    // 数キー以内にこれより近くへ戻ったら「飛び」と決める
	constexpr unsigned int kMaxRun = 4;  // 飛びが続くキーの数の上限(これより長いのは本当の大きな動きとみなす)
	for (aiAnimation* anim : m_Animations)
	{
		for (unsigned int c = 0; c < anim->mNumChannels; c++)
		{
			aiNodeAnim* ch = anim->mChannels[c];
			aiQuatKey* keys = ch->mRotationKeys;
			const unsigned int n = ch->mNumRotationKeys;
			unsigned int good = 0;  // 直前の正しいキー
			for (unsigned int k = 1; k < n; k++)
			{
				if (angleBetween(keys[good].mValue, keys[k].mValue) <= kJumpDeg)
				{
					good = k;
					continue;
				}
				// 飛んだ。数キー先までに、直前の正しいキーの近くへ戻るキーを探す
				unsigned int back = 0;
				for (unsigned int j = k + 1; j < n && j <= k + kMaxRun; j++)
				{
					if (angleBetween(keys[good].mValue, keys[j].mValue) < kBackDeg) { back = j; break; }
				}
				if (back == 0)
				{
					good = k;  // 戻ってこない = 本当の大きな動き(撃破で倒れる等)
					continue;
				}
				// good と back の間のキーを、時刻の割合で補間した値に置き換える
				const double t0 = keys[good].mTime;
				const double t1 = keys[back].mTime;
				for (unsigned int m = good + 1; m < back; m++)
				{
					const float r = (t1 > t0) ? static_cast<float>((keys[m].mTime - t0) / (t1 - t0)) : 0.5f;
					aiQuaternion fixed;
					aiQuaternion::Interpolate(fixed, keys[good].mValue, keys[back].mValue, r);
					fixed.Normalize();
					keys[m].mValue = fixed;
				}
				good = back;
				k = back;
			}
		}
	}
}

// どれかのクリップで動くボーンの基準の姿勢と、大きさのキーを使うかを決める
void CAnimationMesh::PrepareRestPose()
{
	const auto restTransforms = PGS::GE::myAssimp::GetNodeRestTransforms();  // ノード名 → 元の変換
	bool scaleSane = true;  // 大きさのキーが全部0.5〜2倍に収まっているか
	bool hasScaleKeys = false;
	for (const aiAnimation* anim : m_Animations)
	{
		for (unsigned int c = 0; c < anim->mNumChannels; c++)
		{
			const aiNodeAnim* ch = anim->mChannels[c];
			const std::string name = ch->mNodeName.C_Str();
			for (unsigned int k = 0; k < ch->mNumScalingKeys; k++)
			{
				const aiVector3D& s = ch->mScalingKeys[k].mValue;
				hasScaleKeys = true;
				if (s.x < 0.5f || s.x > 2.0f || s.y < 0.5f || s.y > 2.0f || s.z < 0.5f || s.z > 2.0f) scaleSane = false;
			}
			if (m_RestPose.count(name) > 0) continue;
			auto rt = restTransforms.find(name);
			if (rt == restTransforms.end()) continue;
			Matrix4x4 m = rt->second;
			Vector3 s, t;
			Quaternion q;
			SRTQ rest;
			if (m.Decompose(s, q, t))
			{
				rest.scale = s;
				rest.quat = q;
				rest.pos = t;
			}
			m_RestPose[name] = rest;
		}
	}
	m_UseScaleKeys = hasScaleKeys && scaleSane;
	if (!m_UseScaleKeys)
	{
		for (auto& [name, rest] : m_RestPose) rest.scale = Vector3(1.0f, 1.0f, 1.0f);  // 大きさは1のまま
	}
}

// 親から順に、ボーンごとの最終の行列(ボーンコンビネーション行列)を求める(木を再帰でたどる)
void CAnimationMesh::UpdateBoneMatrix(
	CTreeNode<std::string>* ptree, 
	Matrix4x4 matrix)
{
	// ノード名でボーン辞書からボーンの情報を取る
	BONE* bone = &m_BoneDictionary[ptree->m_nodedata];

	Matrix4x4 bonecombination;

	// オフセット行列 × 自分のアニメーションの行列 × 親までの行列
	bonecombination = bone->OffsetMatrix * bone->AnimationMatrix * matrix;
	bone->Matrix = bonecombination;

	// 子へ渡す、自分までの行列(オフセットを含まない)
	Matrix4x4 mybonemtx;
	mybonemtx = bone->AnimationMatrix * matrix;
	// 子のノードも同じように求める
	for (unsigned int n = 0; n < ptree->m_children.size(); n++)
	{
		UpdateBoneMatrix(ptree->m_children[n].get(), mybonemtx);
	}
}

namespace
{
	// 再生位置(tick)を1周の中に収める(1回きりのクリップは最後で止める)。キーは、その時刻で前後を探して間を補間する
	// (「再生位置の整数 = キーの番号」とすると、キーがまばらなモデル(KenneyのMini Characters)では速すぎ・コマ送りになるため)
	double ClipTick(float currentFrame, double duration, bool loop)
	{
		double t = static_cast<double>(currentFrame);
		if (duration > 0.0)
		{
			if (loop)
			{
				t = std::fmod(t, duration);
				if (t < 0.0) t += duration;
			}
			else
			{
				t = (std::min)(t, duration);  // 1回きり(撃破等)は最後の姿勢で止める
			}
		}
		return t;
	}

	// 時刻tの前後のキー(i0, i1)と、その間の割合(0〜1)を探す。キーは時刻の順に並んでいる(回転・位置・大きさのキーで共通)
	template <typename Key>
	void FindKeyPair(const Key* keys, unsigned int count, double t, bool loop, double duration, unsigned int& i0, unsigned int& i1, float& a)
	{
		a = 0.0f;
		if (count <= 1) { i0 = i1 = 0; return; }
		const double first = keys[0].mTime;
		const double last = keys[count - 1].mTime;
		// ループの繋ぎ目: 最後のキーが1周の長さより手前で終わっている(Kenneyの足は40tickの歩きで38tick目まで)時は、
		// 最後のキー → 1周の終わり → 最初のキー を1つの区間として補間する(しないと、ループのたびにカクッとする)
		if (loop && duration > 0.0 && (t > last || t < first))
		{
			const double span = (duration - last) + first;  // 最後のキーから、次の周の最初のキーまで
			if (span > 0.0)
			{
				const double into = (t > last) ? (t - last) : (t + duration - last);
				i0 = count - 1;
				i1 = 0;
				a = static_cast<float>((std::min)(1.0, into / span));
				return;
			}
		}
		if (t <= first) { i0 = i1 = 0; return; }
		if (t >= last) { i0 = i1 = count - 1; return; }
		unsigned int lo = 0, hi = count - 1;  // 二分探索で、時刻がtをはさむ2つを探す
		while (hi - lo > 1)
		{
			const unsigned int mid = (lo + hi) / 2;
			if (keys[mid].mTime <= t) lo = mid; else hi = mid;
		}
		i0 = lo;
		i1 = hi;
		const double span = keys[hi].mTime - keys[lo].mTime;
		a = (span > 0.0) ? static_cast<float>((t - keys[lo].mTime) / span) : 0.0f;
	}
}

// クリップの再生位置での、ボーンごとのローカルの姿勢を作る
void CAnimationMesh::BuildLocalPoseMap(
	const aiAnimation* animationdata,
	float CurrentFrame,
	bool loop,
	std::unordered_map<std::string, SRTQ>& localposemap)
{
	// クリップ
	const aiAnimation* animation = animationdata;
	const double duration = animation->mDuration;  // 1周の長さ(tick)
	const double t = ClipTick(CurrentFrame, duration, loop);  // 再生位置(tick)

	// クリップのチャンネル(ボーン1本ずつ)の姿勢を求める
	for (unsigned int c = 0; c < animation->mNumChannels; c++)
	{
		const aiNodeAnim* nodeAnim = animation->mChannels[c];
		localposemap[nodeAnim->mNodeName.C_Str()] = SampleChannel(nodeAnim, t, loop, duration);
	}

	// このクリップにキーが無いボーンは、基準の姿勢にする(しないと、メッシュは共有なので、ほかの人・ほかのクリップで
	// 計算した姿勢が残り、Kenneyの待機では両足が真ん中に重なって1本に見える)
	for (const auto& [name, rest] : m_RestPose)
	{
		if (localposemap.find(name) == localposemap.end())
		{
			localposemap[name] = rest;
		}
	}
}

// ボーン1本(チャンネル1つ)の、再生位置 t の姿勢(回転・位置・大きさ)を、前後のキーの間を補間して求める
SRTQ CAnimationMesh::SampleChannel(const aiNodeAnim* nodeAnim, double t, bool loop, double duration) const
{
	// キーが1つも無いチャンネル(回転/移動どちらか一方だけアニメーションされているノード等)が
	// 実在するため、0件の時は基準の値を使う
	unsigned int i0 = 0, i1 = 0;  // 前後のキーの番号
	float a = 0.0f;               // 前のキーから後のキーへの割合

	// キーが無い成分は、そのボーンの基準の姿勢を使う(無ければ回転なし・位置0・大きさ1)
	auto restIt = m_RestPose.find(nodeAnim->mNodeName.C_Str());
	const SRTQ rest = (restIt != m_RestPose.end()) ? restIt->second : SRTQ();

	// 回転: 球面線形補間(slerp)
	aiQuaternion rot(rest.quat.w, rest.quat.x, rest.quat.y, rest.quat.z);
	if (nodeAnim->mNumRotationKeys > 0)
	{
		FindKeyPair(nodeAnim->mRotationKeys, nodeAnim->mNumRotationKeys, t, loop, duration, i0, i1, a);
		if (i0 == i1) rot = nodeAnim->mRotationKeys[i0].mValue;
		else aiQuaternion::Interpolate(rot, nodeAnim->mRotationKeys[i0].mValue, nodeAnim->mRotationKeys[i1].mValue, a);
		rot.Normalize();
	}

	// 位置: 線形補間
	aiVector3D pos(rest.pos.x, rest.pos.y, rest.pos.z);
	if (nodeAnim->mNumPositionKeys > 0)
	{
		FindKeyPair(nodeAnim->mPositionKeys, nodeAnim->mNumPositionKeys, t, loop, duration, i0, i1, a);
		const aiVector3D& p0 = nodeAnim->mPositionKeys[i0].mValue;
		const aiVector3D& p1 = nodeAnim->mPositionKeys[i1].mValue;
		pos = p0 + (p1 - p0) * a;
	}

	// 大きさ: 線形補間(Kenneyは伸び縮みに使っている。
	// 単位の換算などで極端な値が入っているモデルは m_UseScaleKeys=false で、1のまま)
	Vector3 s = rest.scale;
	if (m_UseScaleKeys && nodeAnim->mNumScalingKeys > 0)
	{
		FindKeyPair(nodeAnim->mScalingKeys, nodeAnim->mNumScalingKeys, t, loop, duration, i0, i1, a);
		const aiVector3D& s0 = nodeAnim->mScalingKeys[i0].mValue;
		const aiVector3D& s1 = nodeAnim->mScalingKeys[i1].mValue;
		const aiVector3D sv = s0 + (s1 - s0) * a;
		s = Vector3(sv.x, sv.y, sv.z);
	}

	// assimpの形から、DirectX(SimpleMath)の形へ
	Vector3 trans = { pos.x,pos.y,pos.z };	// 再生位置の t と分けるため、trans という名前にしている
	Quaternion r{};

	r.x = rot.x;
	r.y = rot.y;
	r.z = rot.z;
	r.w = rot.w;

	SRTQ srtq;
	srtq.scale = s;
	srtq.pos = trans;
	srtq.rot = Vector3(0, 0, 0);
	srtq.quat = r;
	return srtq;
}

// 1本のボーンだけ、上書きクリップの先頭の姿勢に替える。構えのクリップ(holding-*)は1キーだけの止まった姿勢
void CAnimationMesh::ApplyBoneOverride(std::unordered_map<std::string, SRTQ>& localposemap)
{
	if (m_OverrideAnimation == nullptr || m_OverrideBone.empty()) return;
	std::unordered_map<std::string, SRTQ> overridePose;
	BuildLocalPoseMap(m_OverrideAnimation, 0.0f, false, overridePose);
	auto it = overridePose.find(m_OverrideBone);
	if (it != overridePose.end())
	{
		auto cur = localposemap.find(m_OverrideBone);
		if (cur == localposemap.end() || m_OverrideWeight >= 0.999f)
		{
			localposemap[m_OverrideBone] = it->second;
		}
		else
		{
			// 今の姿勢から構えの姿勢へ、強さの分だけ寄せる(回転は球面線形補間)
			SRTQ& p = cur->second;
			p.pos = Vector3::Lerp(p.pos, it->second.pos, m_OverrideWeight);
			p.scale = Vector3::Lerp(p.scale, it->second.scale, m_OverrideWeight);
			p.quat = Quaternion::Slerp(p.quat, it->second.quat, m_OverrideWeight);
		}
	}
}

// 今のクリップの姿勢を求め、ボーンの行列をbonecombarrayへ入れる
void CAnimationMesh::Update(BoneCombMatrix& bonecombarray, float CurrentFrame)
{
	// アニメーション未選択(nullptr)の場合はバインドポーズ(全ボーン単位行列)として扱う。
	// BuildLocalPoseMap()はaiAnimation*のメンバへ直接アクセスするため、nullptrのまま渡すと
	// クラッシュする
	if (m_CurrentAnimation == nullptr)
	{
		for (auto& bone : m_BoneDictionary)
		{
			bone.second.AnimationMatrix = Matrix4x4::Identity;
		}
	}
	else
	{
		// ローカルポーズを生成
		std::unordered_map<std::string, SRTQ> localpose;
		BuildLocalPoseMap(
			m_CurrentAnimation,
			CurrentFrame,
			m_CurrentAnimationLoop,
			localpose);
		ApplyBoneOverride(localpose);  // 持つ腕は構えの姿勢に固定

		// localpose の中身を 1 件ずつ取り出す
		for (auto& pair : localpose) {
			// map の「キー（ボーン名）」と「値（SRTQデータ）」を明示的に取り出す
			const std::string& bonename = pair.first;   // ボーンの名前
			SRTQ& srtq = pair.second;                   // 位置・回転・スケールの情報

			// ノード名でボーン辞書からボーンの情報を取る
			BONE* bone = &m_BoneDictionary[bonename];

			Matrix4x4 scalemtx = Matrix4x4::CreateScale(srtq.scale);
			Matrix4x4 rotmtx = Matrix4x4::CreateFromQuaternion(srtq.quat);
			Matrix4x4 transmtx = Matrix4x4::CreateTranslation(srtq.pos);

			// ローカル座標からボーンのアニメーション行列を作成
			bone->AnimationMatrix = scalemtx * rotmtx * transmtx;
		}
	}


	UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);

	// ボーンコンビネーション行列の配列をセット
	for (const auto& bone : m_BoneDictionary)
	{
		bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.second.idx] = bone.second.Matrix.Transpose();
	}
}

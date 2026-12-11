#include	<iostream>
#include	"CAnimationMeshBlender.h"
#include    "transform.h"

void CAnimationMeshBlender::SetFromAnimation(
	const aiAnimation* animatiodata,
	bool loop) 
{
	m_fromblendstate.animatiodata = animatiodata;
	m_fromblendstate.loop = loop;
}

void CAnimationMeshBlender::SetToAnimation(
	const aiAnimation* animatiodata,
	bool loop) 
{
	m_toblendstate.animatiodata = animatiodata;
	m_toblendstate.loop = loop;
}

// ローカルポーズのブレンド
void CAnimationMeshBlender::BlendLocalPose(
    const std::unordered_map<std::string, SRTQ>& localposefrom,
    const std::unordered_map<std::string, SRTQ>& localposeto,
    float rate,
    std::unordered_map<std::string, SRTQ>& blendedlocalpose) {

    blendedlocalpose.clear();
    blendedlocalpose.reserve(std::max(localposefrom.size(), localposeto.size()));

    // 1) まず toPose のキーを基準にブレンド（最終姿勢に存在するボーンを優先）
    for (const auto& [bone, toSrtq] : localposeto) {
        auto itFrom = localposefrom.find(bone);
        const SRTQ& fromSrtq = (itFrom != localposefrom.end()) ? itFrom->second : SRTQ();

        SRTQ blended{};
        blended.pos = Vector3::Lerp(fromSrtq.pos, toSrtq.pos, rate);
        blended.scale = Vector3::Lerp(fromSrtq.scale, toSrtq.scale, rate);
        blended.quat = Quaternion::Slerp(fromSrtq.quat, toSrtq.quat, rate); 

        blendedlocalpose.emplace(bone, blended);
    }

    // 2) from にのみ存在するキーも取りこぼさない（to に無いなら to=Identity とみなす）
    for (const auto& [bone, fromSrtq] : localposefrom) {
        if (blendedlocalpose.find(bone) != blendedlocalpose.end()) continue; // 既に処理済み
        const SRTQ& toSrtq = SRTQ();

        SRTQ blended{};
        blended.pos = Vector3::Lerp(fromSrtq.pos, toSrtq.pos, rate);
        blended.scale = Vector3::Lerp(fromSrtq.scale, toSrtq.scale, rate);
        blended.quat = Quaternion::Slerp(fromSrtq.quat, toSrtq.quat, rate);

        blendedlocalpose.emplace(bone, blended);
    }
}

void CAnimationMeshBlender::UpdateBlended(BoneCombMatrix& bonecombarray, float CurrentFrame, float FromFrame)
{
    // 1) 混ぜる元と先の、2つのローカルの姿勢を作る。それぞれのループの有無を使う
    // (例: 倒れる→待機の切り替えでは、倒れる方は1回きりで、最後の姿勢のまま止める)
    std::unordered_map<std::string, SRTQ> localposefrom;
    std::unordered_map<std::string, SRTQ> localposeto;

    if (m_fromblendstate.animatiodata != nullptr) {
        BuildLocalPoseMap(m_fromblendstate.animatiodata, FromFrame, m_fromblendstate.loop, localposefrom);
    }

    if (m_toblendstate.animatiodata != nullptr) {
        BuildLocalPoseMap(m_toblendstate.animatiodata, CurrentFrame, m_toblendstate.loop, localposeto);
    }

    // ブレンドしたローカルポーズを生成
    std::unordered_map<std::string, SRTQ> blendedlocalpose;
    BlendLocalPose(localposefrom, localposeto, m_blendrate, blendedlocalpose);
    ApplyBoneOverride(blendedlocalpose);  // 持つ腕は構えの姿勢に固定

    // 2) ボーンごとの、自分の分だけのアニメーションの行列を作る(親との掛け合わせは UpdateBoneMatrix)
    for (auto& [bonename, srtq] : blendedlocalpose) {
        // ノード名でボーン辞書からボーンの情報を取る
        BONE* bone = &m_BoneDictionary[bonename];

        Matrix4x4 scalemtx = Matrix4x4::CreateScale(srtq.scale);
        Matrix4x4 rotmtx = Matrix4x4::CreateFromQuaternion(srtq.quat);
        Matrix4x4 transmtx = Matrix4x4::CreateTranslation(srtq.pos);

        bone->AnimationMatrix = scalemtx * rotmtx * transmtx;
    }

    // ボーンコンビネーション行列をすべて再帰を使用して更新する
    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);

    // ボーンコンビネーション行列の配列をセット
    for (const auto& bone : m_BoneDictionary)
    {
        bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.second.idx] = bone.second.Matrix.Transpose();
    }
}

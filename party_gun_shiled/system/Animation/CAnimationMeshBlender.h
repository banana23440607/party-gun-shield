#pragma once

#include	"CAnimationMesh.h"
#include    "transform.h"

// 2つのクリップを混ぜて再生できるアニメーションメッシュ(切り替えを滑らかにするクロスフェード)。
// 混ぜる元(from)と混ぜる先(to)のクリップを設定し、SetBlendrateの割合で混ぜる
class CAnimationMeshBlender : public CAnimationMesh
{
public:

    // 混ぜるクリップ1つ分の設定
    struct blendanimstate {
        const aiAnimation* animatiodata = nullptr;  // アニメーションデータ
        bool               loop = true;             // ループ再生するか否か
    };

    // 混ぜる元のクリップを設定する
    void SetFromAnimation(
        const aiAnimation* animatiodata,
        bool loop = true);

    // 混ぜる先のクリップを設定する
    void SetToAnimation(
        const aiAnimation* animatiodata,
        bool loop = true);

    // 2つのクリップを混ぜた姿勢でボーンの行列を求め、outBoneCombへ入れる
    void UpdateBlended(
        BoneCombMatrix& outBoneComb, 
        float CurrentFrame,   // 混ぜる先のクリップの再生位置(tick)
        float FromFrame);     // 混ぜる元のクリップの再生位置(tick。切り替えで足の運びの位相を引き継ぐため、先と別に持つ)

    // 混ぜる割合(0で元だけ、1で先だけ)
    void SetBlendrate(float rate) {
        m_blendrate = rate;
    }

private:

    // ローカルポーズのブレンド
    void BlendLocalPose(
        const std::unordered_map<std::string, SRTQ>& localposefrom,
        const std::unordered_map<std::string, SRTQ>& localposeto,
        float rate,
        std::unordered_map<std::string, SRTQ>& blendedlocalpose);

	// cross fade用
	float	m_blendrate = 1.0f;    // ブレンド割合 from * (1-m_blendarate) + to*m_blendarate

	// 混ぜる元と先のクリップの設定
    blendanimstate    m_fromblendstate;
    blendanimstate    m_toblendstate;

};

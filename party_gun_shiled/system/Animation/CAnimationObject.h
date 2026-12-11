#pragma once
#include	"commontypes.h"
#include	"BoneCombMatrix.h"
#include	"CAnimationMeshBlender.h"

// アニメーションするキャラ1体分の再生の状態(再生位置と、ボーンの行列の定数バッファ)。
// メッシュ(CAnimationMeshBlender)は同じモデルの人どうしで共有し、再生位置と行列はこれが1体ごとに持つ
class CAnimationObject
{
	// ボーンの行列と、それを送る定数バッファ
	BoneCombMatrix m_BoneCombMatrix{};

	// アニメーションメッシュ(共有。持ち主ではない)
	CAnimationMeshBlender*	m_AnimMesh = nullptr;

	// 今の再生位置(tick)
	float m_CurrentFrame = 0;
	float m_FromFrame = 0;     // 混ぜている間の、混ぜる元のクリップの再生位置(tick)
public:
	void Init();				// 定数バッファを作る(最初に1回)
	void Update(float dt);		// 今のクリップの姿勢を求めてから、再生位置をdtだけ進める
	void BlendUpdate(float dt);	// 2つのクリップを混ぜた姿勢を求めてから、両方の再生位置をdtだけ進める
	// 別のクリップへ混ぜ始める時に呼ぶ。混ぜる元は今の位置のまま続け、keepPhaseなら混ぜる先は
	// 元のクリップで何割進んでいたかを引き継ぐ(切り替えのたびに先頭から始まって、走り出しの足がカクッとしないように)
	void BeginBlend(float fromDuration, float toDuration, bool keepPhase);
	void Draw();	// ボーンの行列を定数バッファへ送ってから描く

	// 元のFBXマテリアル/テクスチャを使わず単色で描画する(練習モードのダミー等に使う)。
	// ボーンコンビネーション行列のアップロードはDraw()と同様にここで行う
	void DrawFlatColor(CMaterial& overrideMaterial);

	void SetAnimationMesh(CAnimationMeshBlender* animmesh) { m_AnimMesh = animmesh; }

	// 再生位置を先頭(0フレーム目)へ戻す。再生するクリップを切り替えた瞬間に呼ぶ想定
	// (m_CurrentFrameはクリップを切り替えても値を引き継ぐので、呼ばずに切り替えると、前のクリップで進んでいた分だけ
	// 新しいクリップの途中や最後から始まってしまう。例: 待機から1回きりの倒れるモーションへ切り替えた瞬間、倒れきった姿から始まって見える)
	void ResetFrame() { m_CurrentFrame = 0.0f; }
};


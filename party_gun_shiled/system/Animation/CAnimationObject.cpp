#include	"CAnimationObject.h"
#include	<cmath>

void CAnimationObject::Init()
{
	// ボーンコンビネーション行列初期化
	m_BoneCombMatrix.Create();
}

void CAnimationObject::Update(float dt) 
{
	if (m_AnimMesh == nullptr) return;  // モデルを読めなかった時は何もしない(下の関数も同じ)
	// アニメーションメッシュ更新
	m_AnimMesh->Update(m_BoneCombMatrix, m_CurrentFrame);  // 小数の再生位置のまま渡す(キーの間を補間する)
	m_CurrentFrame+=dt;
}

void CAnimationObject::BlendUpdate(float dt)
{
	if (m_AnimMesh == nullptr) return;
	// アニメーションメッシュ更新(混ぜる元は元の再生位置、混ぜる先は今の再生位置で)
	m_AnimMesh->UpdateBlended(m_BoneCombMatrix, m_CurrentFrame, m_FromFrame);

	m_CurrentFrame += dt;
	m_FromFrame += dt;
}

void CAnimationObject::BeginBlend(float fromDuration, float toDuration, bool keepPhase)
{
	// 混ぜる元は今の位置のまま続ける
	m_FromFrame = m_CurrentFrame;
	if (keepPhase && fromDuration > 0.0f && toDuration > 0.0f)
	{
		// 混ぜる先は、元のクリップで何割進んでいたかを引き継ぐ(歩き40tick→走り30tickでも、同じ足が前にある所から始まる)
		float phase = std::fmod(m_CurrentFrame, fromDuration) / fromDuration;
		if (phase < 0.0f) phase += 1.0f;
		m_CurrentFrame = phase * toDuration;
	}
}


void CAnimationObject::Draw()
{
	if (m_AnimMesh == nullptr) return;
	// ボーンコンビネーションを定数バッファへ反映させる
	m_BoneCombMatrix.Update();

	// 定数バッファGPUへセット
	m_BoneCombMatrix.SetGPU();

	// メッシュ描画
	m_AnimMesh->Draw();
}

void CAnimationObject::DrawFlatColor(CMaterial& overrideMaterial)
{
	if (m_AnimMesh == nullptr) return;
	// ボーンコンビネーションを定数バッファへ反映させる(骨のポーズはDraw()と同じく必要)
	m_BoneCombMatrix.Update();
	m_BoneCombMatrix.SetGPU();

	// メッシュ描画(元のマテリアル/テクスチャは使わず単色)
	m_AnimMesh->DrawFlatColor(overrideMaterial);
}


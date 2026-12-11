#pragma once
#include <cstdint>

#include	"../system/Core/commontypes.h"	
#include	"../system/Core/transform.h"
#include	"../system/SceneCore/IScene.h"

// シーンに置く物(プレイヤーなど)の元になるクラス。位置・回転・大きさ(m_srt)と、持ち主のシーンを持つ。
// update・draw は持ち主のシーンが呼ぶ物で、delta は前のフレームからの時間(マイクロ秒)
class gameobject {
public:
	gameobject() = delete;
	// 持ち主のシーンを覚える(シーン無しでは作れない)
	explicit gameobject(IScene* currentscene)
		: m_ownerscene(currentscene){}

	virtual ~gameobject() = default;
	virtual void update(uint64_t delta) = 0;
	virtual void draw(uint64_t delta) = 0;
	virtual void init() = 0;
	virtual void dispose() = 0;

	SRT getSRT() const{
		return m_srt;
	}

	void	setSRT(const SRT& srt) {
		m_srt = srt;
	}

	void	setPosition(const Vector3& pos) {
		m_srt.pos = pos;
	}

protected:
	SRT		m_srt{};
	// 持ち主のシーン(持っているのはシーンの方で、ここは借りているだけ)
	IScene* m_ownerscene = nullptr;
};


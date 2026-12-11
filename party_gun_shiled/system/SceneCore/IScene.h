#pragma once
#include <cstdint>

// シーン(タイトル・ゲームなど、画面のまとまり1つ)が持つ関数の約束。SceneManager が呼ぶ
class IScene {
public:
	IScene() = default;
	virtual ~IScene() = default;
	virtual void update(uint64_t delta) = 0;  // 毎フレームの更新。delta は前のフレームからの時間(マイクロ秒)
	virtual void draw(uint64_t delta) = 0;    // 毎フレームの描画(delta は update と同じ)
	virtual void init() = 0;                  // シーンに入った時に1回
	virtual void dispose() = 0;               // シーンを抜ける時・ゲームを閉じる時に1回(後片付け)
};

#pragma once
#include <memory>
#include <unordered_map>
#include <string>
#include <cstdint>
#include "IScene.h"
#include "noncopyable.h"

// 前方宣言
class IScene;

// 今のシーンを持ち、切り替えと、毎フレームの更新・描画を回す(全部 static。game.cpp が呼ぶ)
class SceneManager : NonCopyable{

	static inline std::unordered_map<std::string, std::unique_ptr<IScene>> m_scenes{};  // 作ったシーン(名前 → シーン。切り替えると前のシーンは消すので、ふつうは1つだけ)
	static inline std::string m_currentSceneName{};  // 今のシーンの名前

public:
	static void SetCurrentScene(std::string);  // シーンを切り替える(今のシーンはこの中ですぐ消える。シーンの中から呼んだら、その後は this に触らない)
	static void Dispose();                     // 終了時: 残っているシーンを全部片付ける
	static void Init();                        // 起動時(今は何もしない)
	static void Update(uint64_t deltatime);    // 今のシーンの update を呼ぶ(deltatime はマイクロ秒)
	static void Draw(uint64_t deltatime);      // 今のシーンの draw を呼ぶ

};

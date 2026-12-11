#include	"scenemanager.h"
#include	"SceneClassFactory.h"
#include	<cstdio>

// 登録されているシーンを全て破棄する
void SceneManager::Dispose()
{
	// 登録されているすべてシーンの終了処理
	for (auto& s : m_scenes)
	{
		s.second->dispose();
	}

	m_scenes.clear();
	m_currentSceneName.clear();
}

void SceneManager::SetCurrentScene(std::string currentscenename)
{
	// 登録されていない名前なら、切り替えずに今のシーンのまま続ける(作れないシーンへ移って落ちないように)
	if (!SceneClassFactory::getInstance().contains(currentscenename))
	{
		printf("[SceneManager] シーン '%s' は登録されていないので、切り替えません\n", currentscenename.c_str());
		return;
	}

	// 今のシーンがあれば、新しいシーンを作る前に必ず後片付けしてから消す
	// (バックバッファなど、外のものを握ったまま残さないため。同じシーンへ入り直す時も、別のシーンへ移る時も同じ)
	auto currentIt = m_scenes.find(m_currentSceneName);
	if (currentIt != m_scenes.end())
	{
		currentIt->second->dispose();
		m_scenes.erase(currentIt);
	}

	m_currentSceneName = currentscenename;
	auto obj = SceneClassFactory::getInstance().create(currentscenename);
	if (!obj) return;  // 作れなかった(シーンが無い間は、Update・Draw は何もしない)
	obj->init();
	m_scenes[m_currentSceneName] = std::move(obj);
}

void SceneManager::Init()
{}

void SceneManager::Draw(uint64_t deltatime)
{

	// 現在のシーンを描画(シーンが無い時は何もしない)
	auto it = m_scenes.find(m_currentSceneName);
	if (it != m_scenes.end() && it->second) it->second->draw(deltatime);
}

void SceneManager::Update(uint64_t deltatime)
{
	// 現在のシーンを更新(シーンが無い時は何もしない)
	auto it = m_scenes.find(m_currentSceneName);
	if (it != m_scenes.end() && it->second) it->second->update(deltatime);
}
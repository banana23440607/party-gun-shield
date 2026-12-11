#pragma once
#include <memory>
#include <unordered_map>
#include <string>
#include "CMesh.h"
#include "CMeshRenderer.h"
#include "CShader.h"
#include "noncopyable.h"

// 名前(キー)で引けるリソースの置き場。種類(ResourceType)ごとに1つの表を、プログラム全体で共有する(staticなので、作らずに使う)
template <typename ResourceType>
class ResourceManager : NonCopyable {
    static inline std::unordered_map<std::string, std::unique_ptr<ResourceType>> m_container{};
public:
    template<class T>
    static bool Register(const std::string& key, std::unique_ptr<T> data) {
        // 同じキーがもうあれば、何もしないでfalseを返す
        if (m_container.contains(key)) return false;

        // 無ければ、dataを(ムーブで)預かって登録する
        m_container.emplace(key, std::move(data));
        return true;
    }

    template<class T = ResourceType>
    static T* Get(const std::string& key) {
        // operator[] はキーが無いと空の要素を作ってしまうので、find で探す
        auto it = m_container.find(key);
        if (it != m_container.end()) {
            return static_cast<T*>(it->second.get());
        }
        return nullptr; // 見つからなければ nullptr
    }

    // コンテナに指定されたキーのリソースが存在するかチェックする
    static bool Contains(const std::string& key) {
        return m_container.contains(key);
    }
};

using ShaderManager = ResourceManager<CShader>;  // シェーダーの置き場

// メッシュの置き場(ResourceManager<CMesh>を、分かりやすい名前の関数で包んだ物)。キーはモデルIDなど
class MeshManager : NonCopyable {
public:
    // --- Mesh ---
    template<class T>
    static bool RegisterMesh(const std::string& key, std::unique_ptr<T> meshdata) {
        return ResourceManager<CMesh>::Register(key, std::move(meshdata));
    }

    template<class T = CMesh>
    static T* getMesh(const std::string& key) {
        return ResourceManager<CMesh>::Get<T>(key);
    }

    // メッシュがもう登録されているか
    static bool ContainsMesh(const std::string& key) {
        return ResourceManager<CMesh>::Contains(key);
    }

    // --- MeshRenderer ---
    // MeshRendererがもう登録されているか
    static bool ContainsRenderer(const std::string& key) {
        return ResourceManager<CMeshRenderer>::Contains(key);
    }
};

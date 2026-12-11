#include "AnimClipFinder.h"
#include "CAnimationMeshBlender.h"
#include <assimp/anim.h>  // クリップの中身(aiAnimation の名前)
#include <string>
#include <algorithm>
#include <cctype>
#include <initializer_list>

namespace
{
    // クリップ名を小文字化して返す(キーワード照合は大文字小文字を区別しない)
    std::string ToLower(const char* s)
    {
        std::string r(s ? s : "");
        std::transform(r.begin(), r.end(), r.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return r;
    }

    // meshのクリップ一覧から、名前に keyword を含む最初のクリップを返す。
    // excludeKeyword が指定されていれば、それを含むクリップは除外する(例: "fly"検索でFlying_Idleを弾く)
    aiAnimation* FindContaining(CAnimationMeshBlender* mesh, const char* keyword, const char* excludeKeyword)
    {
        if (!mesh) return nullptr;

        const std::string kw = ToLower(keyword);
        const std::string ex = excludeKeyword ? ToLower(excludeKeyword) : std::string();

        for (aiAnimation* anim : mesh->GetAnimations())
        {
            if (!anim) continue;
            const std::string name = ToLower(anim->mName.C_Str());
            if (name.find(kw) == std::string::npos) continue;
            if (!ex.empty() && name.find(ex) != std::string::npos) continue;
            return anim;
        }
        return nullptr;
    }
}

namespace AnimClipFinder
{
    aiAnimation* FindIdle(CAnimationMeshBlender* mesh)
    {
        if (!mesh) return nullptr;

        if (aiAnimation* a = FindContaining(mesh, "idle", nullptr))
        {
            return a;
        }

        // "idle" と名の付くクリップが無いモデル用のフォールバック。
        // 待機ループは他のワンショット(攻撃・被弾等)より尺が長い傾向があるので、一番長いものを選ぶ
        aiAnimation* longest = nullptr;
        for (aiAnimation* anim : mesh->GetAnimations())
        {
            if (!anim) continue;
            if (!longest || anim->mDuration > longest->mDuration)
            {
                longest = anim;
            }
        }
        return longest;
    }

    aiAnimation* FindDash(CAnimationMeshBlender* mesh)
    {
        if (!mesh) return nullptr;

        // 優先順に探す。"fly" は "Flying_Idle" にも当たってしまうため、"idle" を含むものは除外して照合する
        const char* keywords[] = { "fast", "sprint", "dash", "run", "fly", "walk", "move" };
        for (const char* kw : keywords)
        {
            if (aiAnimation* a = FindContaining(mesh, kw, "idle"))
            {
                return a;
            }
        }

        return FindIdle(mesh);  // 高速移動用のクリップが無ければ待機で代用(ダッシュ中に固まらないように)
    }

    aiAnimation* FindDeath(CAnimationMeshBlender* mesh)
    {
        if (!mesh) return nullptr;

        const char* keywords[] = { "death", "die", "dead" };
        for (const char* kw : keywords)
        {
            if (aiAnimation* a = FindContaining(mesh, kw, nullptr))
            {
                return a;
            }
        }
        return nullptr;
    }

    // キーワードを優先順に探す共通の処理(除外するキーワードも指定できる)
    static aiAnimation* FindFirst(CAnimationMeshBlender* mesh, std::initializer_list<const char*> keywords, const char* exclude)
    {
        if (!mesh) return nullptr;
        for (const char* kw : keywords)
        {
            if (aiAnimation* a = FindContaining(mesh, kw, exclude))
            {
                return a;
            }
        }
        return nullptr;
    }

    aiAnimation* FindWalk(CAnimationMeshBlender* mesh)
    {
        return FindFirst(mesh, { "walk", "move" }, "idle");
    }

    aiAnimation* FindHitReact(CAnimationMeshBlender* mesh)
    {
        return FindFirst(mesh, { "hitreact", "hitrecieve", "hitreceive", "hit" }, nullptr);
    }

    aiAnimation* FindAttack(CAnimationMeshBlender* mesh)
    {
        // (Kenneyの Mini Characters のクリップは「attack-melee-right」「attack-kick-right」)
        return FindFirst(mesh, { "headbutt", "punch", "bite", "attack-melee", "kick" }, nullptr);
    }
}

#include "ModelCatalog.h"
#include "meshmanager.h"
#include "CAnimationMeshBlender.h"
#include "../../../shared/BalanceConfig.h"
#include "AnimClipFinder.h"
#include <assimp/anim.h>  // クリップの中身(aiAnimation の長さ)
#include "BoneCombMatrix.h"
#include <cstdio>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <vector>
#include <fstream>  // favorites.txt を読む(選べるモデルの一覧)

namespace
{
    constexpr const char* kPoolRoot = "Assets/models/monster_pool";  // モデルを置いてあるフォルダ

    // モデル選択UIでの微調整値(モデルID -> スケール)。実行中のみ有効(永続化はしていない)
    std::unordered_map<std::string, float> g_scaleOverrides;

    // モデルごとの元の大きさ(拡大・縮小する前の、トリム後の下端と背丈)。全員の背丈をそろえる倍率を求めるのに使う
    std::unordered_map<std::string, float> g_rawMinY;
    std::unordered_map<std::string, float> g_rawHeight;
    // 体の形を高さごとに輪切りにして測った物(当たり判定の箱を決める時の材料。DescribeBodyProfileで文字にする)
    std::unordered_map<std::string, std::string> g_bodyProfiles;
    // 頭の実際の形(つば・髪まで含めた左右・前後の端。HeadShapeForModelで返す)
    struct HeadShape { float offX, offZ, w, d; bool valid; };
    std::unordered_map<std::string, HeadShape> g_headShapes;

    // モデルごとのトリム率上書き(モデルID -> {幅奥行トリム率, 高さトリム率})。
    // BalanceConfig::modelBoundsTrimXZ/Yは全モデル共通の既定値だが、翼が特に大きい/小さいモデルなど
    // 個体差が大きい場合はここで上書きする(ScaleForModelのg_scaleOverridesと同じ考え方)
    std::unordered_map<std::string, std::pair<float, float>> g_trimOverrides;

    // 既定のモデル(モデルを選んでいない人向け)。ポップなUIに合う、KenneyのMini Charactersから選ぶ
    constexpr const char* kDefaultGun = "Mini/character-soldier";  // 銃の陣営: 兵士
    constexpr const char* kDefaultShield = "Mini/character-knight";  // 盾の陣営: 騎士
    constexpr const char* kDefaultNeutral = "Flying/Ghost";  // 観戦は戦闘モデルを描画しないが、一応値を持たせる
}

namespace ModelCatalog
{
    ModelPaths Resolve(const std::string& modelId)
    {
        ModelPaths out;

        const size_t slash = modelId.find('/');
        if (slash == std::string::npos || slash == 0 || slash + 1 >= modelId.size())
        {
            return out;  // "カテゴリ/名前" の形になっていない
        }

        const std::string category = modelId.substr(0, slash);
        const std::string name = modelId.substr(slash + 1);

        out.meshKey = modelId;  // MeshManagerのキーはモデルIDそのもの
        out.fbxPath = std::string(kPoolRoot) + "/" + category + "/FBX/" + name + ".fbx";
        out.texDir = std::string(kPoolRoot) + "/" + category + "/FBX";
        out.valid = true;
        return out;
    }

    CAnimationMeshBlender* EnsureLoaded(const std::string& modelId)
    {
        const ModelPaths paths = Resolve(modelId);
        if (!paths.valid)
        {
            printf("[ModelCatalog] モデルIDの形式が不正です: '%s'\n", modelId.c_str());
            return nullptr;
        }

        if (!MeshManager::ContainsMesh(paths.meshKey))
        {
            // 前に読めなかったモデルは読み直さない(毎フレーム呼ばれるので、読み直すと毎回ファイルを開いて重くなる)
            static std::unordered_set<std::string> s_failed;
            if (s_failed.count(paths.meshKey)) return nullptr;
            auto mesh = std::make_unique<CAnimationMeshBlender>();
            if (!mesh->Load(paths.fbxPath, paths.texDir))
            {
                printf("[ModelCatalog] モデルを読み込めませんでした: '%s'\n", modelId.c_str());
                s_failed.insert(paths.meshKey);
                return nullptr;
            }
            MeshManager::RegisterMesh<CAnimationMeshBlender>(paths.meshKey, std::move(mesh));
        }

        return MeshManager::getMesh<CAnimationMeshBlender>(paths.meshKey);
    }

    std::string DefaultForTeam(PlayerTeam team)
    {
        switch (team)
        {
        case PlayerTeam::Shield:  return kDefaultShield;
        case PlayerTeam::Neutral: return kDefaultNeutral;
        case PlayerTeam::Gun:
        default:                  return kDefaultGun;
        }
    }

    const std::vector<std::string>& SelectableModels()
    {
        // (タイトルとロビーの両方でモデルを選べるよう、一覧はここで作る)
        static std::vector<std::string> list;  // 作った一覧(1回だけ作る)
        if (!list.empty()) return list;
        // ModelViewerScene(F9)で★登録したものを先に。1行 "カテゴリ/名前"(=モデルID)。Mini Characters だけ使う(モンスターは使わない)
        std::ifstream ifs("Assets/models/monster_pool/favorites.txt");
        std::string line;  // 読んだ1行
        while (std::getline(ifs, line))
        {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.pop_back();
            if (!line.empty() && line.rfind("Mini/", 0) == 0 && std::find(list.begin(), list.end(), line) == list.end()) list.push_back(line);
        }
        // Mini Characters を全部後ろに足す(お気に入りに無くても全部から選べる。重ねては入れない)
        static const char* kMini[] = {
            "Mini/character-soldier",  "Mini/character-knight",   "Mini/character-female-a", "Mini/character-male-a",
            "Mini/character-robot",    "Mini/character-alien",    "Mini/character-female-b", "Mini/character-male-b",
            "Mini/character-raider",   "Mini/character-zombie",   "Mini/character-female-c", "Mini/character-male-c",
            "Mini/character-female-d", "Mini/character-male-d",   "Mini/character-female-e", "Mini/character-male-e",
            "Mini/character-female-f", "Mini/character-male-f",   "Mini/character-male-g",   "Mini/character-worker",
        };
        for (const char* id : kMini)
        {
            if (std::find(list.begin(), list.end(), id) == list.end()) list.emplace_back(id);
        }
        return list;
    }

    bool PreloadNextSelectable()
    {
        static size_t s_next = 0;  // 次に見る一覧の番号(読み終えた所から続ける)
        const auto& list = SelectableModels();
        while (s_next < list.size())
        {
            const ModelPaths paths = Resolve(list[s_next++]);
            if (!paths.valid || MeshManager::ContainsMesh(paths.meshKey)) continue;  // 読み済み(タイトルの背景のBotなど)は飛ばす
            EnsureLoaded(list[s_next - 1]);
            return true;  // 1フレームに1体まで
        }
        return false;
    }

    namespace
    {
        void ComputeAndCacheBounds(const std::string& modelId);  // 中身は下(元の大きさを測る処理)
    }

    float ScaleForModel(const std::string& modelId)
    {
        // 実行中の微調整(モデル選択UIのスライダー)が最優先
        auto ov = g_scaleOverrides.find(modelId);
        if (ov != g_scaleOverrides.end())
        {
            return ov->second;
        }

        // 測った背丈が、全員共通の背丈(BalanceConfig::playerHeight)になる倍率にする
        // (カテゴリごとのだいたいの倍率では、同じカテゴリでも背丈が3倍近く違ったため)
        if (g_rawHeight.find(modelId) == g_rawHeight.end())
        {
            ComputeAndCacheBounds(modelId);  // まだ測っていなければ測る(元の大きさを先に記録するので、ここへ戻ってきても繰り返さない)
        }
        const float rawHeight = g_rawHeight[modelId];
        return (rawHeight > 0.01f) ? BalanceConfig::playerHeight / rawHeight : 1.0f;  // 測れなかったモデルはそのまま
    }

    void SetRuntimeScaleOverride(const std::string& modelId, float scale)
    {
        g_scaleOverrides[modelId] = scale;
    }

    void SetRuntimeTrimOverride(const std::string& modelId, float trimXZ, float trimY)
    {
        g_trimOverrides[modelId] = { trimXZ, trimY };
    }

    void ClearRuntimeTrimOverride(const std::string& modelId)
    {
        g_trimOverrides.erase(modelId);
    }

    namespace
    {
        // 値列から、両端をtrimRatioずつ捨てた範囲の[min, max]を求める(外れ値に強いレンジ)。
        // 必要なのは「下からlo番目」と「下からhi番目」の2つだけなので、全体をソートせずnth_elementで求める
        // (値の並び順は崩れる)。頂点数×サンプル数で数十万要素になるため、全ソートだとDebugビルドで重かった
        std::pair<float, float> TrimmedMinMax(std::vector<float>& values, float trimRatio)
        {
            if (values.empty())
            {
                return { 0.0f, 0.0f };
            }
            if (values.size() < 2)
            {
                return { values.front(), values.front() };
            }

            const size_t trimCount = static_cast<size_t>(static_cast<float>(values.size()) * std::clamp(trimRatio, 0.0f, 0.45f));
            const size_t lo = std::min(trimCount, values.size() - 1);
            const size_t hi = values.size() - 1 - lo;
            if (hi <= lo)
            {
                const auto [mn, mx] = std::minmax_element(values.begin(), values.end());
                return { *mn, *mx };
            }

            std::nth_element(values.begin(), values.begin() + lo, values.end());
            const float trimmedMin = values[lo];
            // 1回目のnth_element後、lo番目より後ろには全てtrimmedMin以上の値が集まっているので、その範囲だけで探す
            std::nth_element(values.begin() + lo + 1, values.begin() + hi, values.end());
            return { trimmedMin, values[hi] };
        }

        // モデルIDに対応するトリム率(幅奥行, 高さ)を求める。個別上書きがあればそちらを優先する
        std::pair<float, float> TrimRatiosFor(const std::string& modelId)
        {
            auto ov = g_trimOverrides.find(modelId);
            if (ov != g_trimOverrides.end())
            {
                return ov->second;
            }
            return { BalanceConfig::modelBoundsTrimXZ, BalanceConfig::modelBoundsTrimY };
        }

        // ボーン行列でvを1点スキニングする(頂点シェーダのmul(pos,comb)と同じ計算をCPUでやり直したもの)。
        // boneMatricesはCPU計算用に転置を戻し済みのもの(ComputeAndCacheBounds側でサンプルごとに1回だけ作る)
        Vector3 SkinnedVertexPosition(const VERTEX_3D& v, const std::vector<Matrix4x4>& boneMatrices)
        {
            if (v.bonecnt <= 0)
            {
                return v.Position;  // ウェイトを持たない頂点(まれ)はバインドポーズのまま扱う
            }

            Vector3 result(0.0f, 0.0f, 0.0f);
            for (int i = 0; i < v.bonecnt && i < 4; i++)
            {
                result += Vector3::Transform(v.Position, boneMatrices[v.BoneIndex[i]]) * v.BoneWeight[i];
            }
            return result;
        }

        // モデルの頂点から大きさを測り、キャッシュへ書き込む: 元の背丈・下端(倍率と描く位置に使う)、
        // 大きさと下端の高さ(今は読んでいない)、輪切りの結果、頭の形。どれもトリム済みの頂点の範囲から一度に求まるので、まとめて測る
        void ComputeAndCacheBounds(const std::string& modelId)
        {
            CAnimationMeshBlender* mesh = EnsureLoaded(modelId);
            const auto& vertices = (mesh != nullptr) ? mesh->GetVertices() : std::vector<VERTEX_3D>{};
            g_rawHeight[modelId] = 0.0f;  // 測れなかった時の値(先に入れておき、ScaleForModelからここへ何度も戻ってこないようにする)
            g_rawMinY[modelId] = 0.0f;

            if (!vertices.empty())
            {
                // 翼・尻尾・角のように中心から細く飛び出た部位の先端まで含めると、見た目の胴体より
                // ずっと大きく測ってしまうため、単純なmin/maxではなく
                // 外れ値に強いパーセンタイル方式(両端をトリム率だけ捨てた範囲)で求める
                std::vector<float> xs, ys, zs;

                // Idleのモーションには体の揺れが焼き込まれている。止まった姿勢(バインドポーズ)の頂点だけを見ると
                // その揺れ幅を捉えられず、実際の見た目とずれる。IdleのモーションをCPUで
                // 何コマかスキニングし直し、揺れの範囲ごと含めた頂点の範囲から大きさを求める
                aiAnimation* idleAnim = AnimClipFinder::FindIdle(mesh);
                if (idleAnim != nullptr)
                {
                    constexpr int kBoundsSampleCount = 16;  // Idleループ1周をこの数だけ均等サンプリングする
                    const int totalFrames = (std::max)(1, static_cast<int>(idleAnim->mDuration));

                    // このmeshは同じモデルを使う全プレイヤーで共有されているため、選択中のアニメーションを
                    // 一時的にIdleへ切り替えて計算した後は必ず元へ戻す(戻さないと、driveOneAnimation()の
                    // 次回実行より前にこのmeshのUpdate()を呼ぶ別のコードが、1フレームだけ違うポーズを
                    // 見てしまう)
                    aiAnimation* savedAnim = mesh->GetCurrentAnimation();
                    bool savedLoop = mesh->GetCurrentAnimationLoop();

                    mesh->SetCurrentAnimation(idleAnim, true);

                    // GPUアップロード用のCreate()はせず、CPU計算専用の使い捨てバッファとして使う
                    BoneCombMatrix scratchBoneComb;

                    // 頂点が参照するボーン番号の上限。サンプルごとに、この数だけボーン行列の転置を戻しておく
                    // (BoneCombMtxはGPUの定数バッファへそのまま送れるよう転置して保存されているため。
                    //  頂点×ボーンの影響ごとに転置し直すと、1モデルあたり最大1秒近くかかる)
                    int boneCount = 0;
                    for (const auto& v : vertices)
                    {
                        for (int i = 0; i < v.bonecnt && i < 4; i++)
                        {
                            boneCount = (std::max)(boneCount, v.BoneIndex[i] + 1);
                        }
                    }
                    boneCount = (std::min)(boneCount, MAX_BONE);
                    std::vector<Matrix4x4> boneMatrices(boneCount);

                    xs.reserve(vertices.size() * kBoundsSampleCount);
                    ys.reserve(vertices.size() * kBoundsSampleCount);
                    zs.reserve(vertices.size() * kBoundsSampleCount);

                    for (int s = 0; s < kBoundsSampleCount; s++)
                    {
                        int frame = (totalFrames * s) / kBoundsSampleCount;
                        mesh->Update(scratchBoneComb, static_cast<float>(frame));  // コマの番号を小数で渡す(引数がfloat。intのままだと警告C4244)
                        for (int b = 0; b < boneCount; b++)
                        {
                            boneMatrices[b] = Matrix4x4(scratchBoneComb.ConstantBufferMemory.BoneCombMtx[b]).Transpose();
                        }

                        for (const auto& v : vertices)
                        {
                            const Vector3 skinned = SkinnedVertexPosition(v, boneMatrices);
                            xs.push_back(skinned.x);
                            ys.push_back(skinned.y);
                            zs.push_back(skinned.z);
                        }
                    }

                    mesh->SetCurrentAnimation(savedAnim, savedLoop);
                }
                else
                {
                    // Idleクリップが見つからない場合は、従来通りバインドポーズの頂点をそのまま使う
                    xs.reserve(vertices.size());
                    ys.reserve(vertices.size());
                    zs.reserve(vertices.size());
                    for (const auto& v : vertices)
                    {
                        xs.push_back(v.Position.x);
                        ys.push_back(v.Position.y);
                        zs.push_back(v.Position.z);
                    }
                }

                // 輪切りで測る用に、点をそのまま写しておく(TrimmedMinMaxは並べ替えるので、x・y・zの組がばらばらになる)
                std::vector<Vector3> points(xs.size());
                for (size_t i = 0; i < xs.size(); i++) points[i] = Vector3(xs[i], ys[i], zs[i]);
                const auto [trimXZ, trimY] = TrimRatiosFor(modelId);
                const auto [minX, maxX] = TrimmedMinMax(xs, trimXZ);
                const auto [minY, maxY] = TrimmedMinMax(ys, trimY);
                const auto [minZ, maxZ] = TrimmedMinMax(zs, trimXZ);

                g_rawMinY[modelId] = minY;          // 元の大きさを先に記録する(ScaleForModelがこれを使って倍率を求める)
                g_rawHeight[modelId] = maxY - minY;
                const float scale = ScaleForModel(modelId);  // 描く時の倍率(ここから下は、拡大後のmで記録する)

                // 高さを12に輪切りにして、それぞれの左右・前後の端(外れ値を2%ずつ除く)を、足元からの高さ・拡大後の大きさで記録する
                {
                    constexpr int kSlices = 12;  // 輪切りの数
                    std::string text;
                    char line[160];
                    for (int k = 0; k < kSlices; k++)
                    {
                        const float y0 = minY + (maxY - minY) * static_cast<float>(k) / kSlices;      // この輪切りの下
                        const float y1 = minY + (maxY - minY) * static_cast<float>(k + 1) / kSlices;  // 上
                        std::vector<float> sx, sz;  // この輪切りに入った点の左右・前後
                        for (const Vector3& p : points) { if (p.y >= y0 && p.y < y1) { sx.push_back(p.x); sz.push_back(p.z); } }
                        if (sx.size() < 8) continue;
                        const auto [x0, x1] = TrimmedMinMax(sx, 0.02f);
                        const auto [z0, z1] = TrimmedMinMax(sz, 0.02f);
                        snprintf(line, sizeof(line), "%5.2f-%5.2f  x %+.2f..%+.2f (w %.2f)  z %+.2f..%+.2f (d %.2f)  n=%zu\n",
                            (y0 - minY) * scale, (y1 - minY) * scale, x0 * scale, x1 * scale, (x1 - x0) * scale, z0 * scale, z1 * scale, (z1 - z0) * scale, sx.size());
                        text += line;
                    }
                    g_bodyProfiles[modelId] = text;
                }

                // 頭の高さ(足元から playerHeadBottom より上)を6つに輪切りにして、それぞれの端(外れ値を1%ずつ除く)を合わせた範囲を頭の形にする。
                // 輪切りごとに測るので、帽子のつばのように一部の高さにだけ出ている物も、ほかの高さの点に埋もれず残る
                {
                    constexpr int kHeadSlices = 6;  // 頭の輪切りの数
                    const float headY0 = minY + BalanceConfig::playerHeadBottom / std::max(scale, 0.0001f);  // 頭の下(元の大きさで)
                    float hx0 = 1e9f, hx1 = -1e9f, hz0 = 1e9f, hz1 = -1e9f;  // 頭の左右・前後の端
                    for (int k = 0; k < kHeadSlices; k++)
                    {
                        const float y0 = headY0 + (maxY - headY0) * static_cast<float>(k) / kHeadSlices;      // この輪切りの下
                        const float y1 = headY0 + (maxY - headY0) * static_cast<float>(k + 1) / kHeadSlices;  // 上
                        std::vector<float> sx, sz;  // この輪切りに入った点の左右・前後
                        for (const Vector3& p : points) { if (p.y >= y0 && p.y < y1) { sx.push_back(p.x); sz.push_back(p.z); } }
                        if (sx.size() < 8) continue;  // 点がほとんど無い輪切り(首の細い所など)は飛ばす
                        const auto [x0, x1] = TrimmedMinMax(sx, 0.01f);
                        const auto [z0, z1] = TrimmedMinMax(sz, 0.01f);
                        hx0 = std::min(hx0, x0); hx1 = std::max(hx1, x1);
                        hz0 = std::min(hz0, z0); hz1 = std::max(hz1, z1);
                    }
                    if (hx1 > hx0 && hz1 > hz0)
                    {
                        g_headShapes[modelId] = { (hx0 + hx1) * 0.5f * scale, (hz0 + hz1) * 0.5f * scale, (hx1 - hx0) * scale, (hz1 - hz0) * scale, true };
                    }
                }
            }

        }
    }

    std::string DescribeBodyProfile(const std::string& modelId)
    {
        if (g_bodyProfiles.find(modelId) == g_bodyProfiles.end()) ComputeAndCacheBounds(modelId);
        return g_bodyProfiles[modelId];
    }

    bool HeadShapeForModel(const std::string& modelId, float& offX, float& offZ, float& w, float& d)
    {
        if (modelId.empty()) return false;
        if (g_bodyProfiles.find(modelId) == g_bodyProfiles.end()) ComputeAndCacheBounds(modelId);  // 初めてのモデルなら測る(1回だけ)
        g_bodyProfiles.emplace(modelId, std::string());  // 測れなかったモデルでも、何度も測り直さないよう印を付ける
        const auto it = g_headShapes.find(modelId);
        if (it == g_headShapes.end() || !it->second.valid) return false;
        offX = it->second.offX; offZ = it->second.offZ; w = it->second.w; d = it->second.d;
        return true;
    }

    Vector3 BoundsForModel(const std::string& /*modelId*/)
    {
        // 当たり判定は、どのモデルでも全員同じ大きさにする(見た目が違っても性能は同じにするため)
        return Vector3(BalanceConfig::playerWidth, BalanceConfig::playerHeight, BalanceConfig::playerDepth);
    }

    float GroundOffsetForModel(const std::string& /*modelId*/)
    {
        // 当たり判定の下端は、全員同じ浮いている高さ(見た目もVisualLiftForModelでこの高さへそろえる)
        return BalanceConfig::playerHover;
    }

    float VisualLiftForModel(const std::string& modelId)
    {
        // 拡大・縮小した後の体の下端が、全員同じ浮いている高さ(playerHover)に来るよう、描く位置を上下にずらす量
        const float scale = ScaleForModel(modelId);  // 中で、まだなら元の大きさを測る
        return BalanceConfig::playerHover - g_rawMinY[modelId] * scale;
    }

    void ClearBoundsCache()
    {
        g_rawMinY.clear();
        g_rawHeight.clear();
    }

    void ClearBoundsCacheFor(const std::string& modelId)
    {
        g_rawMinY.erase(modelId);
        g_rawHeight.erase(modelId);
    }
}

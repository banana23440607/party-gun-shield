#include <cfloat>  // FLT_MAX(持ち物を囲む箱)
#include "HeldItemView.h"
#include "CStaticMesh.h"
#include "CStaticMeshRenderer.h"
#include "CAnimationMeshBlender.h"
#include "AnimClipFinder.h"
#include <unordered_map>
#include "renderer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

namespace
{
    constexpr const char* kItemDir = "Assets/models/monster_pool/Mini/FBX";  // テクスチャ(colormap.png)もここ

    // 1つの持ち物(読み込んだメッシュと、描く道具と、元の大きさ)
    struct Item
    {
        CStaticMesh         mesh;
        CStaticMeshRenderer renderer;
        Vector3             minPos{};   // 読み込んだ頂点の範囲(元の単位)
        Vector3             maxPos{};
        bool                ready = false;
        // 銃口がモデルの-Z側にあるか。銃のモデルは銃口が-Zを向いていて、+Zを体の正面に合わせると後ろ向きに持ってしまう。
        // 握り(原点)から遠い方の端を銃口とみなし、そちらを正面へ向ける
        bool                barrelNegZ = false;
    };
    std::unique_ptr<Item> g_gun;     // 銃(weapon-shooter)
    std::unique_ptr<Item> g_shield;  // 盾(shield-round)
    bool g_tried = false;            // 読み込みを試したか(失敗しても何度も試さない)

    // kItemDirのfileを読み込み、頂点の範囲と銃口の向きを調べる。読み込めなければnullptr
    std::unique_ptr<Item> LoadItem(const char* file)
    {
        auto item = std::make_unique<Item>();
        const std::string path = std::string(kItemDir) + "/" + file;
        item->mesh.Load(path, kItemDir);
        const auto& vs = item->mesh.GetVertices();
        if (vs.empty())
        {
            printf("[HeldItemView] 読み込めませんでした: %s\n", path.c_str());
            return nullptr;
        }
        item->minPos = item->maxPos = vs.front().Position;
        for (const auto& v : vs)
        {
            item->minPos = Vector3::Min(item->minPos, v.Position);
            item->maxPos = Vector3::Max(item->maxPos, v.Position);
        }
        item->renderer.Init(item->mesh);
        item->barrelNegZ = (-item->minPos.z > item->maxPos.z);  // 原点(握り)から遠い方の端が銃口
        item->ready = true;
        return item;
    }

    // 持ち物をワールドへ置く行列(描く時と、銃口の位置を求める時で同じ物を使う)
    Matrix4x4 ItemWorld(const Item& item, HeldItemView::Kind kind, const Vector3& handWorld, const Vector3& forwardWorld, float bodyHeight, float pitch)
    {
        // 大きさ: 背丈に対して、銃は0.36倍の長さ・盾は0.5倍の直径にする
        // (元のモデルどうしの比は、背丈0.755に対して銃の長さ0.30・盾の直径0.38。銃はそれより少し短くしている)
        const Vector3 size = item.maxPos - item.minPos;
        const float meshLen = std::max({ size.x, size.y, size.z });  // 一番長い辺(銃は前後、盾は直径)
        const float wantLen = bodyHeight * ((kind == HeldItemView::Kind::Gun) ? 0.36f : 0.5f);
        const float s = (meshLen > 0.0001f) ? wantLen / meshLen : 1.0f;

        // 向き: 銃口(盾は表)を体の正面へ。体の向きのヨーと、上下の向き(銃だけ)
        Vector3 f(forwardWorld.x, 0.0f, forwardWorld.z);
        if (f.LengthSquared() < 0.0001f) f = Vector3(0.0f, 0.0f, 1.0f);
        f.Normalize();
        float yaw = std::atan2(f.x, f.z);
        if (kind == HeldItemView::Kind::Gun && item.barrelNegZ) yaw += 3.14159265f;  // 銃口が-Z側のモデルは半回転させる
        // 半回転した時は、上下の向きの符号も逆になる(銃口を上へ向けるのが同じ向きの回転になるように)
        const float p = (kind == HeldItemView::Kind::Gun && item.barrelNegZ) ? pitch : -pitch;

        // 持つ所(銃は握り=原点、盾は真ん中)を手の位置へ合わせる
        const Vector3 grip = (kind == HeldItemView::Kind::Gun) ? Vector3::Zero : (item.minPos + item.maxPos) * 0.5f;
        return Matrix4x4::CreateTranslation(-grip)
            * Matrix4x4::CreateScale(s)
            * Matrix4x4::CreateFromYawPitchRoll(yaw, p, 0.0f)
            * Matrix4x4::CreateTranslation(handWorld);
    }
}

namespace HeldItemView
{
    const HandRig& RigFor(const std::string& modelId, CAnimationMeshBlender* mesh)
    {
        static std::unordered_map<std::string, HandRig> s_rigs;  // モデルID → 持ち方
        auto it = s_rigs.find(modelId);
        if (it != s_rigs.end()) return it->second;
        HandRig rig;
        if (mesh != nullptr)
        {
            const aiAnimation* holdGun = mesh->FindAnimation("holding-right");
            const aiAnimation* holdShield = mesh->FindAnimation("holding-left");
            const aiAnimation* rest = mesh->FindAnimation("static");  // 腕を下ろした基準の姿勢
            if (rest == nullptr) rest = AnimClipFinder::FindIdle(mesh);
            if (holdGun != nullptr && holdShield != nullptr)
            {
                rig.gunBone = mesh->MoreRotatedBone(holdGun, rest, "arm-right", "arm-left");
                rig.shieldBone = mesh->MoreRotatedBone(holdShield, rest, "arm-left", "arm-right");
                rig.ok = mesh->GetBoneTipLocal(rig.gunBone, rig.gunTip) && mesh->GetBoneTipLocal(rig.shieldBone, rig.shieldTip);
            }
        }
        return s_rigs.emplace(modelId, rig).first->second;
    }

    void Init()
    {
        if (g_tried) return;
        g_tried = true;
        g_gun = LoadItem("weapon-shooter.fbx");
        g_shield = LoadItem("shield-round.fbx");
    }

    void Draw(Kind kind, const Vector3& handWorld, const Vector3& forwardWorld, float bodyHeight, float pitch)
    {
        Item* item = (kind == Kind::Gun) ? g_gun.get() : g_shield.get();
        if (item == nullptr || !item->ready || bodyHeight <= 0.0f) return;
        Matrix4x4 world = ItemWorld(*item, kind, handWorld, forwardWorld, bodyHeight, pitch);
        Renderer::SetWorldMatrix(&world);
        item->renderer.Draw();
    }

    void DrawGlow(Kind kind, const Vector3& handWorld, const Vector3& forwardWorld, float bodyHeight, float pitch, ::CMaterial& flat, float grow)
    {
        Item* item = (kind == Kind::Gun) ? g_gun.get() : g_shield.get();
        if (item == nullptr || !item->ready || bodyHeight <= 0.0f) return;
        // モデルの真ん中を中心に大きくしてから、いつもの置き方をする(ふちの太さが周りでそろうように)
        const Vector3 center = (item->minPos + item->maxPos) * 0.5f;
        Matrix4x4 world = Matrix4x4::CreateTranslation(-center) * Matrix4x4::CreateScale(grow) * Matrix4x4::CreateTranslation(center)
            * ItemWorld(*item, kind, handWorld, forwardWorld, bodyHeight, pitch);
        Renderer::SetWorldMatrix(&world);
        Renderer::SetCullFrontOutline();  // 裏面だけ(表の形の外側のふちだけが見える)
        item->renderer.DrawFlatColor(flat);
        Renderer::SetCullMode(D3D11_CULL_BACK);
    }

    bool ItemWorldBox(Kind kind, const Vector3& handWorld, const Vector3& forwardWorld, float bodyHeight, Vector3& outCenter, Vector3& outSize)
    {
        const Item* item = (kind == Kind::Gun) ? g_gun.get() : g_shield.get();
        if (item == nullptr || !item->ready || bodyHeight <= 0.0f) return false;
        // モデルの箱の8つの角を、描く時と同じ置き方で動かし、それを囲む箱にする
        const Matrix4x4 world = ItemWorld(*item, kind, handWorld, forwardWorld, bodyHeight, 0.0f);
        Vector3 lo(FLT_MAX, FLT_MAX, FLT_MAX), hi(-FLT_MAX, -FLT_MAX, -FLT_MAX);  // 囲む箱の両端
        for (int c = 0; c < 8; c++)
        {
            const Vector3 corner((c & 1) ? item->maxPos.x : item->minPos.x, (c & 2) ? item->maxPos.y : item->minPos.y, (c & 4) ? item->maxPos.z : item->minPos.z);
            const Vector3 w = Vector3::Transform(corner, world);
            lo = Vector3::Min(lo, w);
            hi = Vector3::Max(hi, w);
        }
        outCenter = (lo + hi) * 0.5f;
        outSize = hi - lo;
        return true;
    }

    bool GunMuzzle(const Vector3& handWorld, const Vector3& forwardWorld, float bodyHeight, float pitch, Vector3& outMuzzle)
    {
        const Item* item = g_gun.get();
        if (item == nullptr || !item->ready || bodyHeight <= 0.0f) return false;
        // 銃口(モデルの空間): 銃口側の端の、左右の真ん中・銃身の高さ(握りが下に伸びているので、上から1/4の所)
        const Vector3 size = item->maxPos - item->minPos;
        const Vector3 tip((item->minPos.x + item->maxPos.x) * 0.5f, item->maxPos.y - size.y * 0.25f,
            item->barrelNegZ ? item->minPos.z : item->maxPos.z);
        outMuzzle = Vector3::Transform(tip, ItemWorld(*item, Kind::Gun, handWorld, forwardWorld, bodyHeight, pitch));
        return true;
    }
}

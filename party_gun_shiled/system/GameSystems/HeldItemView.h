#pragma once
#include <string>
#include "commontypes.h"

class CAnimationMeshBlender;
class CMaterial;  // 光るふちの単色(DrawGlow)

// キャラに持たせる銃と盾の見た目。KenneyのMini Charactersに付いている weapon-shooter / shield-round を、
// 腕のボーンの先(手)に置いて描く。見た目だけで、当たり判定・ゲームの決まりには関わらない
namespace HeldItemView
{
    enum class Kind { Gun, Shield };  // 描く持ち物

    // 初回だけ読み込む(何度呼んでもよい)。読み込めなければ、その後のDrawは何もしない
    void Init();

    // モデルごとの持ち方。銃を持つ腕・盾を持つ腕のボーン名と、その腕の空間での手の先、構えのクリップ。
    // 腕は「holding-right(銃)/holding-left(盾)のクリップで実際に上がる方」を自動で選ぶ(ボーン名の左右が逆のモデルがあるため)
    struct HandRig
    {
        bool        ok = false;          // 腕のボーンと構えのクリップがそろっているか(モンスターはfalse)
        std::string gunBone;             // 銃を持つ腕のボーン名
        std::string shieldBone;          // 盾を持つ腕のボーン名
        Vector3     gunTip{};            // 銃を持つ腕の、手の先(その腕のボーンの空間)
        Vector3     shieldTip{};         // 盾を持つ腕の、手の先
    };
    // 1回目だけ測って覚える(全頂点を見るので重い)。メッシュが無ければ ok=false
    const HandRig& RigFor(const std::string& modelId, CAnimationMeshBlender* mesh);

    // 手の位置(ワールド)・体の向き(ワールドの正面)・キャラの背丈(ワールド)を渡して描く。
    // 大きさはキャラの背丈に合わせて決める(銃は背丈の0.36倍の長さ、盾は0.5倍の直径)。
    // pitchは上下の向き(ラジアン、上が+)。Shader3D(スキン無し)をセットしてから呼ぶ
    void Draw(Kind kind, const Vector3& handWorld, const Vector3& forwardWorld, float bodyHeight, float pitch = 0.0f);

    // 光るふち(ガードしている盾に付ける): Drawと同じ所に、grow倍に大きくした形を裏面だけflatの単色で描く
    // (キャラの陣営の輪郭線と同じインバーテッドハル。表の形の外側に、ふちだけが見える)
    void DrawGlow(Kind kind, const Vector3& handWorld, const Vector3& forwardWorld, float bodyHeight, float pitch, ::CMaterial& flat, float grow);

    // 描いた銃の銃口の位置(ワールド)。弾を銃口から出すのに使う。Drawと同じ引数で求める。銃が読み込めていなければfalse
    bool GunMuzzle(const Vector3& handWorld, const Vector3& forwardWorld, float bodyHeight, float pitch, Vector3& outMuzzle);
    // 持ち物(銃・盾)を、その置き方で囲む箱(ワールドの軸にそろえた箱の真ん中と大きさ)。持ち物が壁にめり込まないよう、当たり判定に使う。
    // 上下の向きは0として求める。読み込めていなければfalse
    bool ItemWorldBox(Kind kind, const Vector3& handWorld, const Vector3& forwardWorld, float bodyHeight, Vector3& outCenter, Vector3& outSize);
}

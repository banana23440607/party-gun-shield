#pragma once
#include <string>
#include <vector>
#include "GameSession.h"  // PlayerTeam
#include "commontypes.h"  // Vector3

class CAnimationMeshBlender;

// プレイヤーが選んだキャラクターのモデルを「モデルID」1つで扱うための関数をまとめたもの。
// モデルIDは Assets/models/monster_pool の中の "カテゴリ/名前" の形(例: "Mini/character-soldier")。
// favorites.txt や通信(PlayerState.modelId)でもこの文字列をそのまま使う
namespace ModelCatalog
{
    // モデルID → 読み込みに必要なパス。meshKeyはMeshManagerの登録キー(モデルIDそのものを使う)
    struct ModelPaths
    {
        std::string meshKey;  // MeshManagerの登録キー
        std::string fbxPath;  // モデルのFBXファイルのパス
        std::string texDir;   // テクスチャのあるフォルダ
        bool        valid = false;  // モデルIDの形式が不正(スラッシュが無い等)ならfalse
    };
    ModelPaths Resolve(const std::string& modelId);

    // MeshManagerに未登録ならこの場でロードして登録する(登録済みなら何もしない)。
    // 読み込み負荷が高いので、呼び出し側は「初めてそのモデルを見た時」だけ呼ぶこと。
    // 成功(またはキャッシュ済み)なら該当メッシュのポインタ、失敗ならnullptr
    CAnimationMeshBlender* EnsureLoaded(const std::string& modelId);

    // モデル未選択のプレイヤー向けの既定モデルID(陣営で見た目の雰囲気だけ分ける)
    std::string DefaultForTeam(PlayerTeam team);

    // 遊ぶ人が選べるモデルIDの一覧(タイトルとロビーで同じ一覧を使う)。
    // favorites.txt に★登録したMini Characters を先に、残りの Mini Characters を後ろに並べる(1回だけ作る)
    const std::vector<std::string>& SelectableModels();

    // 選べるモデルのうち、まだ読んでいない物を1体だけ読む。読んだらtrue、全部読み終えていたらfalse。
    // 知らないモデルの人が入るたびにその場で読むと、約30ms(2フレームほど)止まってしまうので、
    // タイトルとロビーで待っている間に1フレーム1体ずつ読んでおく(試合中は呼ばない)
    bool PreloadNextSelectable();

    // 描く時の拡大・縮小の倍率。モデルごとに元の大きさがバラバラなので、測った背丈が全員共通の背丈
    // (BalanceConfig::playerHeight)になる倍率を返す。SetRuntimeScaleOverrideで上書きしていれば、その値を返す
    float ScaleForModel(const std::string& modelId);

    // モデル選択UIでスケールを微調整した時に、実行中だけ値を上書きする(調整用。永続化はしていない)
    void SetRuntimeScaleOverride(const std::string& modelId, float scale);

    // モデルの当たり判定の大きさ(幅・高さ・奥行。m)。どのモデルでも全員同じ値
    // (BalanceConfig::playerWidth・playerHeight・playerDepth)を返す(見た目が違っても性能は同じにするため。modelIdは使わない)
    Vector3 BoundsForModel(const std::string& modelId);
    // 体の形を高さごとに輪切りにして測った結果を文字で返す(当たり判定の箱の大きさを決める時の材料。開発用)
    std::string DescribeBodyProfile(const std::string& modelId);
    // 頭の実際の形。帽子のつば・髪・兜の飾りまで含めて、頭の高さ(BalanceConfig::playerHeadBottomより上)の
    // 左右・前後の端を測った物。壁・遮蔽物・積み木とぶつける時だけ使う(弾の当たりは全員同じ箱のまま)。
    // offX/offZは体の真ん中からのずれ(モデルの向きの空間、拡大後のm)、w/dは幅・奥行。測れなかったらfalse
    bool HeadShapeForModel(const std::string& modelId, float& offX, float& offZ, float& w, float& d);

    // 当たり判定の下端の、足元からの高さ(m)。どのモデルでも全員同じ値(BalanceConfig::playerHover)を返す。
    // 呼び出し側は pos.y + GroundOffsetForModel(id) + BoundsForModel(id).y * 0.5f のように、当たり判定の真ん中の高さを求めるのに使う
    float GroundOffsetForModel(const std::string& modelId);

    // 描く時に上下へずらす量(m)。背丈はScaleForModelで全員同じにそろえるが、モデルは原点と体の下端の位置がバラバラなので、
    // この量だけずらして、体の下端を全員同じ浮いている高さ(BalanceConfig::playerHover)へそろえる
    float VisualLiftForModel(const std::string& modelId);

    // モデルIDごとにトリム率(幅奥行, 高さ)を個別上書きする(調整用。永続化はしていない)。
    // 翼が特に大きい/小さいモデル等、全体共通のBalanceConfig::modelBoundsTrimXZ/Yでは合わない個体向け
    void SetRuntimeTrimOverride(const std::string& modelId, float trimXZ, float trimY);
    void ClearRuntimeTrimOverride(const std::string& modelId);  // 個別上書きを外し、全体共通の既定値に戻す

    // 測った元の大きさ(背丈・下端)のキャッシュを空にする。BalanceConfig::modelBoundsTrimXZ/Yや
    // トリム率の個別上書きを変えた後、次に使う時に新しい設定で測り直させるために使う(調整用)。
    // 輪切りの結果(DescribeBodyProfile)と頭の形(HeadShapeForModel)は空にしないが、倍率を求め直す時に一緒に測り直される
    void ClearBoundsCache();
    void ClearBoundsCacheFor(const std::string& modelId);  // 特定モデルだけキャッシュを外す(個別調整時、他モデルへ影響しない)
}

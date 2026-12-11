#pragma once
#include <vector>
#include <string>
#include <memory>
#include "../system/SceneCore/IScene.h"
#include "../system/GameSystems/camera.h"
#include "../system/Animation/CAnimationMeshBlender.h"
#include "../system/Animation/CAnimationObject.h"

// 一時的なモデル確認用シーン(就活用の最終ゲームには含めない開発ツール)。
// Assets/models/monster_pool配下のモンスターパック(Quaternius Ultimate Monsters, CC0)を
// 全部まとめて読み込み、1体ずつ見比べたり、気に入ったものをお気に入り登録したりできるようにする。
// GUIから前後移動・お気に入り選択・お気に入り一覧表示、フリーカメラでの周回確認ができる
class ModelViewerScene : public IScene
{
public:
    void init() override;
    void update(uint64_t delta) override;
    void draw(uint64_t delta) override;
    void dispose() override;

private:
    // プレビュー対象1体分のデータ。meshはnullptrの間は「まだ読み込んでいない」状態を表す
    // (50体を起動時に一括ロードすると1体あたり1〜2秒かかり数十秒フリーズするため、実際に
    //  表示される時に初めて読み込む遅延ロード方式にした。一度読み込んだら破棄せず使い回す
    //  ことで、Assimp::Importerが際限なく積み上がる問題(今日別件で踏んだのと同種)も避けている)
    struct MonsterEntry
    {
        std::string displayName;   // ファイル名(拡張子抜き)。GUI表示用
        std::string category;      // Big/Blob/Flying(読み込み元フォルダ名)
        std::string filePath;      // 読み込み元fbxパス
        std::unique_ptr<CAnimationMeshBlender> mesh;
        std::unique_ptr<CAnimationObject> animObj;
        bool hasAnimation = false; // 収録アニメーションが1つも無いモデル対策(Update()を呼ばない)
        float ticksPerSecond = 30.0f;  // アニメーションの再生速度の目安(aiAnimation::mTicksPerSecondから取得。0の場合は30を仮定)
        bool favorite = false;
    };

    std::vector<MonsterEntry> m_monsters;
    int m_currentIndex = 0;        // m_monsters内の現在表示インデックス(通常モード用)
    bool m_favoritesMode = false;  // true: お気に入りだけを横一列に並べて表示するモード

    // 当たり判定トリム率スライダー(DrawGui())の編集状態。シーンインスタンス単位で保持する
    // (関数内staticだとプロセス生存中ずっと値が残り、一度シーンを離れて再訪した時に古い値が
    // 表示され続けるため)
    std::string m_trimEditModelId;
    float m_trimEditXZ = 0.0f;
    float m_trimEditY = 0.0f;

    // フリーカメラ(WASD移動 + 右ドラッグで視点回転。左クリックはGUI操作に譲るため視点操作に使わない)
    Camera m_camera;
    Vector3 m_camPos{ 0.0f, 1.6f, -4.0f };
    float m_camYaw = 0.0f;    // ラジアン。0で+Z方向を向く
    float m_camPitch = 0.0f;

    int m_debugFunctionId = -1;  // DebugUIに登録したImGui表示関数のID(dispose()で解除するために保持)

    void ScanModelList();                                    // monster_pool配下の3カテゴリを走査してファイル一覧だけ集める(まだ読み込まない)
    void ScanCategory(const std::string& category);           // 1カテゴリ(Big/Blob/Flying)分走査するヘルパー
    void EnsureLoaded(MonsterEntry& entry);                    // 未読み込みならこの時点で実際にfbxを読み込む(遅延ロード本体)
    void UpdateFreeCamera(float deltaSeconds);               // WASD+右ドラッグの簡易フリーカメラ更新
    void DrawGui();                                          // 一覧・前後移動・お気に入りのImGuiパネル
    void UpdateAndDrawMonster(MonsterEntry& entry, const Vector3& position, float deltaSeconds);  // 1体分の(必要なら読み込み→)更新+描画

    std::string GetFavoritesFilePath() const;  // お気に入り保存先のパス
    void LoadFavorites();   // favorites.txtを読み込み、該当モデルのfavoriteフラグを立てる
    void SaveFavorites();   // 現在のfavoriteフラグ一覧をfavorites.txtへ保存
};

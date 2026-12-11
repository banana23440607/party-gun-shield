// GameSceneの部品(F1): マップのタブ。マップの大きさを切り替えて試し、人数での段階分けと大きさごとの値を調整する
// F1 の「Debug Tools」の中身は、このフォルダ(scene/GameScene/Debug)の6つのファイルに、タブの種類ごとに分けてある。
// どの関数もタブが開いている間、毎フレーム呼ばれ、中身だけを描く(ImGui::Begin/Endは呼ばない)。登録は GameScene::init() の DebugUI::RegisterDebugFunction
#include "../GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// マップのタブ: マップの大きさ(小・中・大)を切り替えて試し、人数での段階分けと大きさごとの値を調整する。
// 見出しごとに関数を分け、上から順に F1 のタブに並ぶ
void GameScene::DebugTabMap()
{
    BeginRuleLock();
    using MapLayout::MapSize;
    const MapSize current = MapLayout::CurrentSize();
    ImGui::Text("今の大きさ: %s (x%.2f)  外周の内側 %.0f x %.0f m", MapLayout::Size(current).label, MapLayout::Scale(),
        MapLayout::InteriorHalfWidth() * 2.0f, MapLayout::InteriorNorthZ() - MapLayout::InteriorSouthZ());
    const bool inMatch = (m_phase == GamePhase::Match);

    DebugMapLobbySize(inMatch);         // ロビー・練習で使う大きさ
    DebugMapRespawn();                  // 復活
    DebugMapPlayerTiers();              // 人数での段階分け
    DebugMapBaseScaling();              // 拠点の人数補正
    DebugMapPerSize(current, inMatch);  // 大きさごとの設定

    ImGui::Spacing();
    ImGui::TextDisabled("大きさごとの値と、試合で使う大きさは、試合開始時にホストのものが全員へ配られる。");
    ImGui::TextDisabled("決まった値は「調整値を保存」で既定値にできる");
    EndRuleLock();
}

// ロビー・練習で使う大きさでマップを作り直して、自分をスポーン地点へ戻す(試合中は全員の画面と一致しなくなるので呼ばない)
void GameScene::RebuildLobbyMap()
{
    ApplyMapSize(LobbyMapSize());
    m_player->setPosition(MapLayout::SpawnPosition(m_player->GetTeam(), MySpawnSlot()));
}

// マップのタブ: ロビー・練習で使う大きさ
void GameScene::DebugMapLobbySize(bool inMatch)
{
    using MapLayout::MapSize;
    ImGui::SeparatorText("ロビー・練習で使う大きさ");
    if (inMatch)
    {
        ImGui::TextDisabled("試合中は切り替えられない(全員の画面と一致しなくなるため)");
    }
    else
    {
        if (ImGui::RadioButton("自動(人数から)", m_lobbyMapAuto))
        {
            m_lobbyMapAuto = true;
            RebuildLobbyMap();
        }
        for (int i = 0; i < static_cast<int>(MapSize::Count); i++)
        {
            ImGui::SameLine();
            const MapSize size = static_cast<MapSize>(i);
            if (ImGui::RadioButton(MapLayout::Size(size).label, !m_lobbyMapAuto && m_lobbyMapSize == size))
            {
                m_lobbyMapAuto = false;
                m_lobbyMapSize = size;
                RebuildLobbyMap();
            }
        }
        ImGui::TextDisabled("  (自動: 今いる人数から、試合と同じ決め方で選ぶ。練習と本番で同じ広さになる)");
    }
}

// マップのタブ: 復活(落ちた場所から、自分の陣営のスポーン地点の方へ戻して復活させる距離)
void GameScene::DebugMapRespawn()
{
    ImGui::SeparatorText("復活");
    ImGui::SliderFloat("自陣側へ戻す距離", &BalanceConfig::respawnPullback, 0.0f, 40.0f, "%.1f m");
    ImGui::TextDisabled("  (死んだ場所から自陣のスポーン地点の方へ戻して復活させる距離。小マップでの値で、倍率に合わせて伸びる)");
}

// マップのタブ: 人数での段階分け(試合開始時の合計人数で、小・中・大のどれを使うか)。2〜8人の時の結果も一覧で出す
void GameScene::DebugMapPlayerTiers()
{
    ImGui::SeparatorText("人数での段階分け(試合開始時の合計人数)");
    int& smallMax = MapLayout::SmallMaxPlayers();
    int& mediumMax = MapLayout::MediumMaxPlayers();
    ImGui::SliderInt("小: この人数以下", &smallMax, 2, 8);
    mediumMax = std::max(mediumMax, smallMax);  // 中の上限は、小の上限より小さくしない
    ImGui::SliderInt("中: この人数以下", &mediumMax, smallMax, 8);
    {
        std::string line = "  ";
        for (int n = 2; n <= 8; n++)
        {
            line += std::to_string(n) + "人=" + MapLayout::Size(MapLayout::SizeForPlayerCount(n)).label + "  ";
        }
        ImGui::TextDisabled("%s", line.c_str());
    }
}

// マップのタブ: 拠点の人数補正(試合だけ)。人数が多いほど拠点の半径を大きくする式の指数と上限
void GameScene::DebugMapBaseScaling()
{
    using MapLayout::MapSize;
    ImGui::SeparatorText("拠点の人数補正(試合だけ)");
    ImGui::SliderFloat("指数", &MapLayout::BaseRadiusExponent(), 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("上限の倍率", &MapLayout::BaseRadiusMaxScale(), 1.0f, 2.5f, "x%.2f");
    ImGui::TextDisabled("  (半径 = 大きさごとの拠点の半径 × (合計人数÷基準人数)^指数。0.5で面積が人数に比例。0で補正なし)");
    {
        // 人数ごとの半径の一覧(試合で実際に使う大きさで計算)
        std::string line = "  ";
        for (int n = 2; n <= 8; n++)
        {
            const MapSize size = MapLayout::SizeForPlayerCount(n);
            const float radius = MapLayout::Size(size).baseRadius * MapLayout::BaseRadiusScaleFor(size, n);
            char buf[32];
            snprintf(buf, sizeof(buf), "%d人=%.1fm  ", n, radius);
            line += buf;
        }
        ImGui::TextDisabled("%s", line.c_str());
        ImGui::TextDisabled("  今の拠点の半径: %.1f m", MapLayout::BaseRadius());
    }
}

// マップのタブ: 大きさごとの設定(倍率・拠点の半径・移動速度・弾の寿命)。current=今の大きさ、inMatch=試合中か。
// 今の大きさの値を試合の外で変えたら、その場でマップを作り直す
void GameScene::DebugMapPerSize(MapLayout::MapSize current, bool inMatch)
{
    using MapLayout::MapSize;
    ImGui::SeparatorText("大きさごとの設定");
    for (int i = 0; i < static_cast<int>(MapSize::Count); i++)
    {
        const MapSize size = static_cast<MapSize>(i);
        MapLayout::SizeInfo& info = MapLayout::Size(size);
        ImGui::PushID(i);
        if (ImGui::TreeNodeEx(info.label, ImGuiTreeNodeFlags_DefaultOpen))
        {
            bool changed = false;
            changed |= ImGui::SliderFloat("倍率", &info.scale, 0.8f, 3.0f, "x%.2f");
            changed |= ImGui::SliderFloat("拠点の半径(基準)", &info.baseRadius, 1.5f, 8.0f, "%.1f m");
            changed |= ImGui::SliderFloat("移動速度", &info.moveSpeed, 1.0f, 10.0f, "%.1f m/s");
            changed |= ImGui::SliderFloat("弾の寿命", &info.bulletLifeTime, 0.5f, 8.0f, "%.1f 秒");
            // 目安: 銃の陣営のスポーン地点から拠点までの距離(小で40m)と、それを歩く時間、弾の届く距離(弾の速さ × 寿命)
            const float distance = 40.0f * info.scale;
            ImGui::TextDisabled("  集合地点→拠点 %.0fm(歩いて%.0f秒)  弾の射程 %.0fm",
                distance, distance / std::max(info.moveSpeed, 0.1f), BalanceConfig::bulletSpeed * info.bulletLifeTime);
            if (changed && size == current && !inMatch)
            {
                RebuildLobbyMap();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
}



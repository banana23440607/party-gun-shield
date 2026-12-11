// GameSceneの部品(F1): デモのタブ。botに動かしてもらうか・倍速・試合の進行を飛ばす・演出を出してみる・botの強さ
// F1 の「Debug Tools」の中身は、このフォルダ(scene/GameScene/Debug)の6つのファイルに、タブの種類ごとに分けてある。
// どの関数もタブが開いている間、毎フレーム呼ばれ、中身だけを描く(ImGui::Begin/Endは呼ばない)。登録は GameScene::init() の DebugUI::RegisterDebugFunction
#include "../GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// デモのタブ: このウィンドウのキャラをデモ用のBotに動かしてもらうか・倍速・試合の進行を飛ばす・演出を試す・Botの強さ。
// PC1台に複数のウィンドウを並べて見せる時に使う。見出しごとに関数を分け、上から順に F1 のタブに並ぶ
void GameScene::DebugTabDemo()
{
    DebugDemoBotMode();       // botに動かしてもらうか
    DebugDemoTimeScale();     // 試合の速さ(倍速)
    DebugDemoSkipMatch();     // 試合の進行を飛ばす
    DebugDemoTryEffects();    // 演出を試す(自分の画面だけ)
    DebugDemoThisWindow();    // このウィンドウ
    DebugDemoBotStrength();   // 強さ(このウィンドウのbotだけ)
}

// デモのタブ: botに動かしてもらうか(ウィンドウごとの設定)
void GameScene::DebugDemoBotMode()
{
    using Mode = GameSession::DemoBotMode;
    ImGui::TextDisabled("このウィンドウのキャラをbotに動かしてもらう(ウィンドウごとの設定)");
    Mode mode = GameSession::GetDemoBotMode();
    if (ImGui::RadioButton("オフ", mode == Mode::Off)) GameSession::SetDemoBotMode(Mode::Off);
    ImGui::SameLine();
    if (ImGui::RadioButton("アクティブでない間だけbot", mode == Mode::WhenInactive)) GameSession::SetDemoBotMode(Mode::WhenInactive);
    ImGui::SameLine();
    if (ImGui::RadioButton("常にbot", mode == Mode::Always)) GameSession::SetDemoBotMode(Mode::Always);
    ImGui::TextDisabled("  アクティブでない間だけ: クリックしたウィンドウは人の操作、他のウィンドウはbotが動かす");
    ImGui::TextDisabled("  bot操作中はロビーで自動的に準備完了になる(試合開始はホストのウィンドウで)");
}

// デモのタブ: 試合の速さ(倍速)。ホストだけが選べる
void GameScene::DebugDemoTimeScale()
{
    ImGui::SeparatorText("試合の速さ(倍速)");
    if (IsLocalHost())
    {
        ImGui::RadioButton("1倍", &m_localTimeScale, 1);
        ImGui::SameLine();
        ImGui::RadioButton("2倍", &m_localTimeScale, 2);
        ImGui::SameLine();
        ImGui::RadioButton("3倍", &m_localTimeScale, 3);
        ImGui::SameLine();
        ImGui::RadioButton("4倍", &m_localTimeScale, 4);
        ImGui::TextDisabled("  移動・弾・時計・演出が全部速くなる。全員がホストの倍率に揃う(保存はされず、起動時は1倍)");
    }
    else
    {
        ImGui::TextDisabled("ホストが選ぶ(今: %.0f倍)", m_timeScale);
    }
}

// デモのタブ: 試合の進行を飛ばす。確かめやデモのたびに待たなくて済むように、残り時間・制圧ゲージ・勝敗の値を直接書き換える。
// 審判なしの時は、どれもホストが決めて全員に配っている値なので、ホストが変えれば全員の画面も同じになる。
// (審判ありの時は、残り時間と制圧ゲージは毎フレーム審判の値で上書きされるので、このボタンは効かない)
void GameScene::DebugDemoSkipMatch()
{
    ImGui::SeparatorText("試合の進行を飛ばす");
    if (!IsLocalHost())
    {
        ImGui::TextDisabled("ホストのウィンドウで操作できる");
    }
    else if (m_phase != GamePhase::Match || !m_matchStarted)
    {
        ImGui::TextDisabled("試合中に操作できる");
    }
    else if (m_matchOver)
    {
        if (ImGui::Button("ロビーへすぐ戻る")) m_matchEndReturnTimer = 0.0f;
    }
    else
    {
        // 告知とカウントダウンも普段どおり出るよう、残り時間はその少し手前へ飛ばす。
        // 制圧ゲージの75%・90%は、その告知をもう一度出せるよう、出したかの印も戻す
        ImGui::TextUnformatted("残り時間:");
        ImGui::SameLine();
        if (ImGui::Button("60秒")) m_matchTimeRemaining = 62.0f;
        ImGui::SameLine();
        if (ImGui::Button("30秒")) m_matchTimeRemaining = 32.0f;
        ImGui::SameLine();
        if (ImGui::Button("10秒")) m_matchTimeRemaining = 11.0f;

        ImGui::TextUnformatted("制圧ゲージ:");
        ImGui::SameLine();
        if (ImGui::Button("0%")) m_baseCaptureProgress = 0.0f;
        ImGui::SameLine();
        if (ImGui::Button("75%")) { m_baseCaptureProgress = 75.0f; m_announcedCapture75 = false; }
        ImGui::SameLine();
        if (ImGui::Button("90%")) { m_baseCaptureProgress = 90.0f; m_announcedCapture90 = false; }

        ImGui::TextUnformatted("決着:");
        ImGui::SameLine();
        if (ImGui::Button("銃の陣営の勝ち")) EndMatch(PlayerTeam::Gun);
        ImGui::SameLine();
        if (ImGui::Button("盾の陣営の勝ち")) EndMatch(PlayerTeam::Shield);
    }
}

// デモのタブ: 狙って出しにくい演出(撃破・カウンター撃破・盾破壊・パリィ)を、自分の画面にだけ出して確かめる。全員には知らせず、戦績にも数えない
void GameScene::DebugDemoTryEffects()
{
    ImGui::SeparatorText("演出を試す(自分の画面だけ)");
    if (m_phase == GamePhase::LobbyMenu)
    {
        ImGui::TextDisabled("練習か試合の間に操作できる");
    }
    else
    {
        if (ImGui::Button("撃破")) TestHighlight(GameEventType::Kill);
        ImGui::SameLine();
        if (ImGui::Button("カウンター撃破")) TestHighlight(GameEventType::CounterKill);
        ImGui::SameLine();
        if (ImGui::Button("盾破壊")) TestHighlight(GameEventType::ShieldBreak);
        ImGui::SameLine();
        if (ImGui::Button("パリィ")) OnMyParry();
        ImGui::TextDisabled("  撃破は8秒以内、パリィは3秒以内に続けて押すと連続の表示になる");
    }
}

// デモのタブ: このウィンドウ(botが操作中か・ランチャーのデモ起動か)
void GameScene::DebugDemoThisWindow()
{
    ImGui::SeparatorText("このウィンドウ");
    ImGui::Text("今: %s", m_isBotMode ? "botが操作中" : "人の操作");
    if (m_isBotMode)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("(行動: %s)", m_demoBot->StateName());
    }
    if (GameSession::IsDemoLaunch())
    {
        ImGui::TextDisabled("ランチャーのデモ起動(%d番目)", GameSession::GetDemoIndex());
    }
}

// デモのタブ: 強さ(このウィンドウのbotだけ)。反応の遅れ・狙いのぶれ・撃つ距離と間隔・守りの距離など。
// 距離のうち「小マップ基準」の物は、小さいマップでの値(マップの倍率に合わせて伸びる)
void GameScene::DebugDemoBotStrength()
{
    ImGui::SeparatorText("強さ(このウィンドウのbotだけ)");
    DemoBotController::Tuning& tu = DemoBotController::GetTuning();
    ImGui::SliderFloat("反応の遅れ(秒)", &tu.reactionTime, 0.0f, 1.5f, "%.2f");
    ImGui::SliderFloat("狙いのブレ(度)", &tu.aimErrorDeg, 0.0f, 10.0f, "%.1f");
    ImGui::SliderFloat("振り向く速さ(度/秒)", &tu.turnSpeedDeg, 60.0f, 720.0f, "%.0f");
    ImGui::SliderFloat("狙う距離(m, 小マップ基準)", &tu.fireRange, 5.0f, 40.0f, "%.1f");
    ImGui::DragFloatRange2("撃つ間隔(秒)", &tu.fireIntervalMin, &tu.fireIntervalMax, 0.01f, 0.1f, 3.0f, "%.2f");
    ImGui::SliderFloat("守り: 弾に気付く距離(m)", &tu.threatRange, 2.0f, 30.0f, "%.1f");
    ImGui::SliderFloat("守り: パリィを出す距離(m)", &tu.parryReach, 0.5f, 8.0f, "%.1f");
    ImGui::SliderFloat("守り: 拠点を守りに行く距離(m, 小マップ基準)", &tu.baseDefendRange, 0.0f, 30.0f, "%.1f");
    ImGui::TextDisabled("  (攻め手が拠点の縁からこの距離まで来たら、持ち場を捨てて拠点に入って塞ぐ)");
    if (ImGui::Button("強さを既定値に戻す"))
    {
        tu = DemoBotController::Tuning{};
    }
}



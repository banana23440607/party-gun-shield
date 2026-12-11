// GameSceneの部品: ロビーの画面(ImGui)。ロビーメニューの札(設定・練習へ・準備完了/試合開始・名簿)、練習中の札、
// オプション、戦績(サーバーが MySQL の記録から作ったまとめ)、キャラ(モデル)選びを描き、押されたボタンを受け持つ。
// ロビーの決まり(ステージに並ぶ人・ホストの決め方・準備OKと試合開始のキー)は GameSceneLobby.cpp
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../system/UI/HowToPlay.h"  // 遊び方・ルールの画面
#include "../../system/UI/OptionsWidgets.h"  // タイトルと共通のオプションの項目(マウスの視点の速さ)

using namespace GameSceneHelpers;

// ロビーメニュー画面(対戦ゲームによくある、待合室の形)。左上=設定など / 右上=練習へ / 右下=準備完了・試合開始 /
// 左右=仲間と相手の名簿(マウスを乗せると広がる) / 真ん中は舞台に立つ自分のキャラ。
// 毎フレーム、HUD を描く時に DebugUI から呼ばれる(GameScene.cpp で登録)。
// F1でのデバッグ表示切替に関係なく常に見えるようにする(隠れると誰も操作できなくなるため)。
// 札ごとに関数を分け、後の札は、先に置いた札の端(LobbyFrame)を見て場所を決める
void GameScene::DrawLobbyMenu()
{
    if (m_phase == GamePhase::Practice && m_coverTimer <= 0.0f)
    {
        DrawPracticeBar();  // 練習中は、上の「練習中」の札だけ
        return;
    }
    if (m_phase != GamePhase::LobbyMenu || m_coverTimer > 0.0f)
    {
        return;  // ロビーメニュー中のみ表示(試合中と、場面を切り替える時に画面を覆っている間は出さない)
    }

    LobbyFrame f = MakeLobbyFrame();  // 画面の大きさ・倍率・名簿・ホストか
    DrawLobbyTopBar(f);               // 左上: 設定・キャラ・遊び方・ルール・戦績(上の帯の下の端を f に書く)
    DrawLobbyRoomInfo(f);             // 上の真ん中: 合言葉・人数・ホストか
    DrawLobbyPracticeButton(f);       // 右上: 練習へ
    DrawLobbyStartPanel(f);           // 右下: 準備完了 / 試合開始(上の端を f に書く)
    DrawLobbyRoster(f);               // 左右: 陣営を変えるボタンと、仲間・相手の名簿
}

// 練習中は、画面の上の真ん中に「練習中」の札を出す(左上は陣営とふっとび%、右下はダッシュのゲージが出ているので、被らない所)。
// 「ロビーに戻る」ボタンは、Esc(パッドはメニューボタン)でカーソルを出している間だけ押せる。
// Esc を押しただけでロビーへ戻ると、F1 の調整でカーソルを出したい時にも戻されてしまうため
void GameScene::DrawPracticeBar()
{
    // 窓の地は透明にして、後ろにミントのパステルの積み木の板を敷く。文字は濃い色
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, PopUI::ToVec4(PopUI::Ink));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, PopUI::ToVec4(PopUI::Mix(PopUI::Ink, PopUI::Grape, 0.6f)));
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f, 20.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings;
    if (m_cursorHidden)
    {
        flags |= ImGuiWindowFlags_NoInputs;  // カーソルを隠して遊んでいる間は、札がマウスを奪わないようにする
    }
    ImGui::Begin("##PracticeBar", nullptr, flags);
    {
        // 窓の大きさの積み木の板を、中身より奥に描く。
        // 窓の描画リストに描くと、窓の四角の外へはみ出す輪郭と厚みが切り取られ、角に変なすき間が出る。
        // そこで切り取られない背景の描画リストに描き、窓の中身(文字・ボタン)はその上に乗せる
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        const float hs = std::max(0.6f, ImGui::GetIO().DisplaySize.y / 1080.0f);  // 画面の高さに合わせた大きさ
        PopUI::ToyBlock(ImGui::GetBackgroundDrawList(), ImVec2(wp.x + 2.0f, wp.y + 2.0f), ImVec2(wp.x + ws.x - 2.0f, wp.y + ws.y - 4.0f),
            PopUI::BoardColor(PopUI::Mint), hs * 0.8f);
    }
    ImGui::TextColored(PopUI::ToVec4(PopUI::Darken(PopUI::Mint, 0.45f)), "練習中");
    ImGui::SameLine();
    const bool padHints = CInputManager::GetInstance().IsPadLastUsed();  // 最後に触ったのがパッドなら、パッドのボタン名で案内する
    if (m_cursorHidden)
    {
        ImGui::TextDisabled(padHints ? "撃ち合っても撃破されません   /   メニューボタンでカーソルを出す(ロビーに戻る時も)"
                                     : "撃ち合っても撃破されません   /   Escでカーソルを出す(ロビーに戻る時も)");
    }
    else
    {
        ImGui::TextDisabled(padHints ? "メニューボタンで練習に戻る" : "Escで練習に戻る");
        ImGui::SameLine();
        // ほかの画面と同じ「ふち付きでぷにっと膨らむボタン」(ふちの無いふつうのボタンだと、ミントの板の上で浮いて見える)。
        // 色は板のミントと見分けやすいラベンダー
        const float lobbyButtonW = ImGui::CalcTextSize("ロビーに戻る").x * 1.15f + ImGui::GetFontSize() * 2.0f;  // 文字と左右の余白が入る幅
        if (PopUI::Button("ロビーに戻る", ImVec2(lobbyButtonW, 0.0f), PopUI::Lavender))
        {
            StartPhaseTransition(GamePhase::LobbyMenu, false);  // 軽いフェードでロビーメニューへ(切り替えの予約だけ。実際の切り替えは update で行う)
        }
    }
    ImGui::End();
    ImGui::PopStyleColor(4);  // 地・ふち・文字・薄い文字
    ImGui::PopStyleVar();
}

// ロビーの札を置くのに要る値をまとめて作る(画面の大きさ・倍率・名簿・ホストか・準備OKの数)。毎フレーム DrawLobbyMenu の頭で呼ぶ
GameScene::LobbyFrame GameScene::MakeLobbyFrame()
{
    LobbyFrame f;
    f.W = ImGui::GetIO().DisplaySize.x;
    f.H = ImGui::GetIO().DisplaySize.y;
    f.dt = ImGui::GetIO().DeltaTime;

    // --- 名簿を集める(自分+相手をまとめて同じ形で) ---
    f.roster.push_back(LobbyEntry{ m_myPlayerId, GameSession::GetNickname(), GameSession::GetModelId(),
        static_cast<int>(m_player->GetTeam()), m_localReadyForMatch, m_myConnectedAtEpochMs, true, false,
        static_cast<int>(m_serverLatency.rttMs) });

    f.minId = LobbyHostId();  // ホスト(接続が一番早い人。同じ時刻ならIDの小さい人)
    for (const auto& [id, state] : RemotePlayers())
    {
        f.roster.push_back(LobbyEntry{ id,
            ExtractNickname(state.nickname, sizeof(state.nickname)),
            ExtractModelId(state.modelId, sizeof(state.modelId)),
            state.team, state.isReadyForMatch, state.connectedAtEpochMs, false, state.isPracticing, state.pingToServerMs });
        f.guestCount++;
    }
    f.isHost = (f.minId == m_myPlayerId);
    f.myTeam = static_cast<int>(m_player->GetTeam());

    // ウィンドウの大きさに合わせて、文字・ボタン・名簿を同じ比率で変える。全体の倍率(DebugUI::Render)の下限は0.7で、
    // 小さく並べた画面ではロビーの文字が読みにくいので、ロビーだけ少し大きくして約0.9倍で止める。ピクセルの値にはuiを掛ける。
    // 1台のPCで何人分も並べて窓が小さい時(8人で426×340など)は、640×510 に対する割合で、0.78倍まで縮める
    const float globalScale = ImGui::GetIO().FontGlobalScale;
    const float crowdedScale = std::clamp(std::min(f.W / 640.0f, f.H / 510.0f), 0.78f, 1.0f);
    f.lobbyFontScale = std::clamp(0.92f * crowdedScale / globalScale, 1.0f, 1.32f);
    f.ui = globalScale * f.lobbyFontScale;
    f.margin = 20.0f * f.ui;
    return f;
}

// ロビーの札の窓の設定(枠・動かせない・スクロールしない・手前に出てこない)
ImGuiWindowFlags GameScene::LobbyPanelFlags()
{
    return ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar
        | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings
        | ImGuiWindowFlags_NoBringToFrontOnFocus;
}

// ロビーの札(ImGui の窓)を始める。id=窓の名前、pos=置く位置(ピクセル)、pivot=pos に合わせる窓の点(0,0=左上、1,1=右下)、
// autoResize=中身に合わせて大きさを変えるか。終わりは EndLobbyPanel(押した見た目の設定を同じ数だけ戻す)
void GameScene::BeginLobbyPanel(const LobbyFrame& f, const char* id, ImVec2 pos, ImVec2 pivot, bool autoResize)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f * f.ui);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * f.ui, 10.0f * f.ui));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.92f));
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
    ImGui::Begin(id, nullptr, autoResize ? (LobbyPanelFlags() | ImGuiWindowFlags_AlwaysAutoResize) : LobbyPanelFlags());
    ImGui::SetWindowFontScale(f.lobbyFontScale);
}

void GameScene::EndLobbyPanel()
{
    ImGui::End(); ImGui::PopStyleColor(); ImGui::PopStyleVar(2);
}

// === 左上: 設定・キャラ・遊び方・ルール・戦績 ===
void GameScene::DrawLobbyTopBar(LobbyFrame& f)
{
    const float ui = f.ui;  // ピクセルの値に掛ける倍率
    const float margin = f.margin;  // 画面の端からの余白

    BeginLobbyPanel(f, "##LobbyGear", ImVec2(margin, margin), ImVec2(0, 0), true);
    // 設定・キャラ・遊び方・ルール・戦績は1つだけ開く(押した物を開き、他は閉じる。開いている物を押すと閉じる)
    auto toggleOnly = [&](bool& which)
        {
            const bool open = !which;  // 押した後に開いているか
            m_lobbyOptionsOpen = m_lobbyModelOpen = m_lobbyHowToOpen = m_lobbyRulesOpen = m_lobbyStatsOpen = false;
            which = open;
        };
    if (ImGui::Button(m_lobbyOptionsOpen ? "設定 ×" : "設定", ImVec2(80.0f * ui, 34.0f * ui))) toggleOnly(m_lobbyOptionsOpen);
    // キャラ: ロビーでモデルを選び直す(DrawLobbyModelPicker)
    ImGui::SameLine();
    if (ImGui::Button(m_lobbyModelOpen ? "キャラ ×" : "キャラ", ImVec2(84.0f * ui, 34.0f * ui))) toggleOnly(m_lobbyModelOpen);
    // 遊び方: 操作の一覧を開く
    ImGui::SameLine();
    if (ImGui::Button(m_lobbyHowToOpen ? "遊び方 ×" : "遊び方", ImVec2(84.0f * ui, 34.0f * ui))) toggleOnly(m_lobbyHowToOpen);
    // ルール: 勝ち方・ふっとび%・場外・守り方などの決まり(タイトルと同じ物)
    ImGui::SameLine();
    if (ImGui::Button(m_lobbyRulesOpen ? "ルール ×" : "ルール", ImVec2(84.0f * ui, 34.0f * ui))) toggleOnly(m_lobbyRulesOpen);
    // 戦績: サーバーがVMのMySQLを集計したまとめを、ロビーの真ん中に出す(DrawLobbyStats)
    ImGui::SameLine();
    if (ImGui::Button(m_lobbyStatsOpen ? "戦績 ×" : "戦績", ImVec2(76.0f * ui, 34.0f * ui)))
    {
        toggleOnly(m_lobbyStatsOpen);
        if (m_lobbyStatsOpen) m_lobbyStatsRequestedAt = -100.0;  // 開いたらすぐ頼む(前に頼んだ時刻をずっと昔にして、10秒待ちを飛ばす)
    }
    f.topBarBottom = ImGui::GetWindowPos().y + ImGui::GetWindowHeight();  // 名簿は上の帯の下から並べる
    f.gearRight = ImGui::GetWindowPos().x + ImGui::GetWindowWidth();      // 上中央の札をこの右に収める
    EndLobbyPanel();
}

// === 上部中央: 合言葉・接続人数・観戦の人数・自分がホストか ===
void GameScene::DrawLobbyRoomInfo(const LobbyFrame& f)
{
    const float W = f.W;  // 画面の幅
    const float ui = f.ui;  // ピクセルの値に掛ける倍率
    const float margin = f.margin;  // 画面の端からの余白
    const auto& roster = f.roster;  // 自分+相手の名簿
    const bool isHost = f.isHost;  // 自分がホストか
    const int guestCount = f.guestCount;  // 自分以外の人数
    const float gearRight = f.gearRight;  // 左上の札の右の端

    int spectatorCount = 0;
    for (const auto& e : roster)
    {
        if (e.team == static_cast<int>(PlayerTeam::Neutral)) spectatorCount++;
    }
    BeginLobbyPanel(f, "##LobbyTopInfo", ImVec2(W * 0.5f, margin), ImVec2(0.5f, 0.0f), true);
    {
        const std::string& code = GameSession::GetRoomCode();
        // 長い表示が左上(設定・戦績)と右上(練習へ)の間に収まらない時は、被らないよう短く出す
        // (右上の札の幅 = 練習へのボタン + 札の左右の余白)
        const float practiceLeft = W - margin - (100.0f + 28.0f) * ui;
        const float halfRoom = std::min(W * 0.5f - gearRight, practiceLeft - W * 0.5f) - 6.0f * ui;  // 中央から左右どちらかの端までの空き
        // 長い表示の幅を測るための文字(観戦の人数は1けたとして測る)
        char longText[96];
        snprintf(longText, sizeof(longText), "合言葉: %s   %d人%s%s", code.empty() ? "(自動探索)" : code.c_str(), guestCount + 1,
            spectatorCount > 0 ? " (観戦 0人)" : "", isHost ? " あなたがホスト" : "");
        const bool narrow = (ImGui::CalcTextSize(longText).x * 0.5f + 14.0f * ui > halfRoom);
        ImGui::Text(narrow ? "%s   %d人" : "合言葉: %s   %d人", code.empty() ? "(自動探索)" : code.c_str(), guestCount + 1);
        if (spectatorCount > 0)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(観戦 %d人)", spectatorCount);
        }
        if (isHost)
        {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), narrow ? "ホスト" : "あなたがホスト");
        }
        if (spectatorCount > 0)
        {
            ImGui::TextDisabled("観戦: %s", SpectatorNames(narrow ? 2 : 4).c_str());  // 観戦の人は左右の名簿に並ばないので、名前をここに出す(狭い窓では2人まで)
        }
    }
    EndLobbyPanel();
}

// === 右上: 練習へ ===
void GameScene::DrawLobbyPracticeButton(const LobbyFrame& f)
{
    const float W = f.W;  // 画面の幅
    const float ui = f.ui;  // ピクセルの値に掛ける倍率
    const float margin = f.margin;  // 画面の端からの余白

    BeginLobbyPanel(f, "##LobbyPractice", ImVec2(W - margin, margin), ImVec2(1.0f, 0.0f), true);
    if (PopUI::Button("練習へ", ImVec2(110.0f * ui, 38.0f * ui), PopUI::Mint))  // ぷにっと膨らむボタン
    {
        StartPhaseTransition(GamePhase::Practice, false);  // 切り替えの予約だけ。ApplyPhaseは update() で、画面が覆われ切った時に動く
    }
    EndLobbyPanel();
}

// === 右下: 準備完了 / 試合開始 ===
// ホストには「試合開始」(ほかの全員が準備OKの時だけ押せる)、ホスト以外には「準備完了」の切り替えを出す
void GameScene::DrawLobbyStartPanel(LobbyFrame& f)
{
    const float W = f.W;  // 画面の幅
    const float H = f.H;  // 画面の高さ
    const float ui = f.ui;  // ピクセルの値に掛ける倍率
    const float margin = f.margin;  // 画面の端からの余白
    const bool isHost = f.isHost;  // 自分がホストか
    const LobbyReadiness lobby = CountLobbyReadiness();  // 遊ぶ人の人数・準備OKの人数(観戦の人は数えない)
    const bool spectator = (m_player->GetTeam() == PlayerTeam::Neutral);  // 自分が観戦か

    BeginLobbyPanel(f, "##LobbyStart", ImVec2(W - margin, H - margin), ImVec2(1.0f, 1.0f), true);
    if (isHost)
    {
        const bool allReady = lobby.CanStart();
        if (lobby.players == 0)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.6f, 1.0f), "遊ぶ人がいません(全員が観戦)");
        }
        else if (!allReady)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.6f, 1.0f), "全員の準備OK待ち (%d/%d)", lobby.readyGuests, lobby.guests);
        }
        ImGui::BeginDisabled(!allReady);
        if (PopUI::Button("試合開始", ImVec2(200.0f * ui, 54.0f * ui), allReady ? PopUI::Pink : PopUI::GrapeDeep, DebugUI::GetDisplayFont(), 26.0f * ui))
        {
            m_localWantsMatchStart = true;  // 状態の matchHasStarted に乗せて全員へ知らせる(SendMyState)
        }
        ImGui::EndDisabled();
        ImGui::TextDisabled(CInputManager::GetInstance().IsPadLastUsed() ? "(メニューボタンでも開始)" : "(Enterでも開始)");
    }
    else if (spectator)
    {
        // 観戦の人は準備OKがいらない(試合が始まると、そのまま見られる)
        ImGui::TextDisabled("観戦: 準備OKはいりません");
        ImGui::TextDisabled("試合が始まると、そのまま見られます");
    }
    else
    {
        // 準備できたらミント、まだならピンク(押してほしい)にする(ぷにっと膨らむボタン)
        if (PopUI::Button(m_localReadyForMatch ? "準備OK! (解除)##ready" : "準備完了##ready", ImVec2(200.0f * ui, 54.0f * ui),
            m_localReadyForMatch ? PopUI::Mint : PopUI::Pink, DebugUI::GetDisplayFont(), 24.0f * ui))
        {
            m_localReadyForMatch = !m_localReadyForMatch;
        }
        ImGui::TextDisabled(CInputManager::GetInstance().IsPadLastUsed() ? "(メニューボタンでも切替)" : "(Spaceでも切替)");
    }
    f.startPanelTop = ImGui::GetWindowPos().y;  // 右の列の名簿はここより上に収める
    EndLobbyPanel();
}

// === 左右: 陣営を変えるボタンと名簿。左に仲間、右に相手を縦に並べる(右下の開始ボタンの裏に隠れないよう、右の列はその上までに収める)。
//     ふだんは名前と状態だけの小さなカード、マウスを乗せると「にゅっと」大きいカードに広がり、下の行を押し下げる ===
void GameScene::DrawLobbyRoster(const LobbyFrame& f)
{
    const float W = f.W;  // 画面の幅
    const float H = f.H;  // 画面の高さ
    const float ui = f.ui;  // ピクセルの値に掛ける倍率
    const float margin = f.margin;  // 画面の端からの余白
    const auto& roster = f.roster;  // 自分+相手の名簿
    const int myTeam = f.myTeam;  // 自分の陣営
    const float topBarBottom = f.topBarBottom;  // 上の帯の下の端(名簿はここから並べる)
    const float startPanelTop = f.startPanelTop;  // 右下の開始ボタンの上の端
    const float kTwoLineH = 54.0f * f.ui;   // 名前と状態の2行
    const float kRowGap = 6.0f * f.ui;      // 行と行の間

    bool oneLineRows = false;              // 名簿を1行に詰めるか(見出しを置いた後で、残りの高さから決める)

    // 自分の陣営を変えるボタン(設定を開かずに変えられるように)。今の陣営は色を付けて見せる
    float leftY = topBarBottom + kRowGap;
    BeginLobbyPanel(f, "##LobbyTeam", ImVec2(margin, leftY), ImVec2(0.0f, 0.0f), true);
    {
        auto teamButton = [&](const char* label, PlayerTeam team, const ImVec4& color)
            {
                const bool selected = (m_player->GetTeam() == team);
                ImGui::PushStyleColor(ImGuiCol_Button, selected ? color : PopUI::ToVec4(PopUI::GrapeDeep));
                if (ImGui::Button(label, ImVec2(52.0f * ui, 0.0f)))
                {
                    m_player->SetTeam(team);        // 自分のキャラの陣営をすぐ切り替える(次に送る状態にも入る)
                    GameSession::SetMyTeam(team);   // シーンをまたいで持ち越す陣営情報も更新しておく
                }
                ImGui::PopStyleColor();
            };
        teamButton("銃", PlayerTeam::Gun, ImVec4(0.75f, 0.40f, 0.15f, 1.0f));
        ImGui::SameLine();
        teamButton("盾", PlayerTeam::Shield, ImVec4(0.20f, 0.45f, 0.80f, 1.0f));
        ImGui::SameLine();
        teamButton("観戦", PlayerTeam::Neutral, ImVec4(0.40f, 0.42f, 0.48f, 1.0f));
    }
    leftY += ImGui::GetWindowHeight() + kRowGap;
    EndLobbyPanel();

    // 左の列は自分の陣営、右の列は相手の陣営。観戦の人は銃の陣営を左、盾の陣営を右にする(観戦の人は名簿に並べない)
    const bool isSpectating = (myTeam == static_cast<int>(PlayerTeam::Neutral));
    const int leftTeam = (myTeam == static_cast<int>(PlayerTeam::Shield)) ? myTeam : static_cast<int>(PlayerTeam::Gun);
    const int rightTeam = (leftTeam == static_cast<int>(PlayerTeam::Shield)) ? static_cast<int>(PlayerTeam::Gun) : static_cast<int>(PlayerTeam::Shield);

    // 見出しの下へ、それぞれの陣営の人を順に積む(左の列は陣営を変えるボタンの下から始まる)
    leftY += DrawLobbyColumnHeading(f, "##LobbyLeftHead", margin, leftY, 0.0f, leftTeam, !isSpectating) + kRowGap;
    float rightY = topBarBottom + kRowGap;
    rightY += DrawLobbyColumnHeading(f, "##LobbyRightHead", W - margin, rightY, 1.0f, rightTeam, !isSpectating) + kRowGap;

    // 2行の名簿が、左は画面の下、右は開始ボタンの上までに収まらなければ、1行に詰める
    int leftCount = 0, rightCount = 0;
    for (const auto& e : roster)
    {
        if (e.team == leftTeam) leftCount++;
        else if (e.team == rightTeam) rightCount++;
    }
    oneLineRows = (leftY + leftCount * (kTwoLineH + kRowGap) > H - margin)
        || (rightY + rightCount * (kTwoLineH + kRowGap) > startPanelTop);

    for (const auto& e : roster)
    {
        if (e.team == leftTeam)
        {
            leftY += DrawLobbyBanner(f, e, margin, leftY, 0.0f, !isSpectating, oneLineRows) + kRowGap;
        }
        else if (e.team == rightTeam)
        {
            rightY += DrawLobbyBanner(f, e, W - margin, rightY, 1.0f, false, oneLineRows) + kRowGap;
        }
    }
}

// 名簿の1人分のカード。ふだんは名前と状態だけ、マウスを乗せると「にゅっと」広がる。返すのはカードの高さ(ピクセル)。
// x, y=置く位置、pivotX=x に合わせる横の点(0=左の列は左端、1=右の列は右端)、isAlly=仲間か(広げた時に武器の欄を出す)、
// oneLineRows=人数が多くて1行に詰めるか。カードの中身は「1行目 → 2行目 → 広げた所」の部品に分け、この下に同じ順で並ぶ
float GameScene::DrawLobbyBanner(const LobbyFrame& f, const LobbyEntry& e, float x, float y, float pivotX, bool isAlly, bool oneLineRows)
{
    const float dt = f.dt;  // 前のフレームからの秒
    const float lobbyFontScale = f.lobbyFontScale;  // ロビーだけの文字の倍率
    const float ui = f.ui;  // ピクセルの値に掛ける倍率
    const int minId = f.minId;  // ホストのID
    const ImGuiWindowFlags flags = LobbyPanelFlags();  // ロビーの札の窓の設定
    const ImVec4 gunColor(1.0f, 0.55f, 0.25f, 1.0f);  // 銃の陣営の色
    const ImVec4 shieldColor(0.35f, 0.65f, 1.0f, 1.0f);  // 盾の陣営の色
    const float kCompactW = 190.0f * f.ui;  // 名簿のカードの幅(ふだん)
    const float kExpandW = 268.0f * f.ui;   // 名簿のカードの幅(マウスを乗せて広げた時)
    const float kTwoLineH = 54.0f * f.ui;   // 名前と状態の2行
    const float kOneLineH = 30.0f * f.ui;   // 人数が多くて収まらない時の1行(pingを省き、状態を名前の右に出す)
    const float kExpandH = 164.0f * f.ui;   // 広げた時の高さ

    float& anim = m_bannerAnim[e.id];  // 0=小さいカード, 1=広げたカード。マウスが乗っているかへ滑らかに寄せる
    const float compactH = oneLineRows ? kOneLineH : kTwoLineH;
    const float w = kCompactW + (kExpandW - kCompactW) * anim;
    const float expandH = isAlly ? kExpandH : kExpandH * 0.68f;  // 相手のカードは武器の欄が無いので、その分だけ低くして余白を出さない
    const float h = compactH + (expandH - compactH) * anim;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f * ui);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * ui, 6.0f * ui));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.95f));
    ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always, ImVec2(pivotX, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);

    const std::string wid = "##banner" + std::to_string(e.id);
    ImGui::Begin(wid.c_str(), nullptr, flags);
    ImGui::SetWindowFontScale(lobbyFontScale);

    const ImVec4 teamCol = (e.team == static_cast<int>(PlayerTeam::Shield)) ? shieldColor : gunColor;
    const bool entryIsHost = (e.id == minId);

    // 左端に陣営色の縦帯
    ImVec2 wpos = ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddRectFilled(
        wpos, ImVec2(wpos.x + 5.0f * ui, wpos.y + h),
        ImGui::ColorConvertFloat4ToU32(teamCol));

    DrawBannerTopLine(e, teamCol, entryIsHost, oneLineRows, w, ui);  // 1行目: ニックネームと、ping か短い状態
    if (!oneLineRows)
    {
        DrawBannerStatus(e, entryIsHost);  // 2行目: 今の状態
    }
    if (anim > 0.3f)
    {
        DrawBannerExpanded(anim, isAlly, BannerModelName(e.modelId));  // 広げた所: 武器の欄・モデル名
    }

    const bool hovered = ImGui::IsWindowHovered();
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    // マウスが乗っているかへ anim を寄せる(1秒に14の速さで近づく)。dtが大きいフレームでも行き過ぎないよう、1倍で止める
    const float target = hovered ? 1.0f : 0.0f;
    anim += (target - anim) * std::min(1.0f, dt * 14.0f);
    if (anim < 0.001f) anim = 0.0f;
    return h;
}

// モデル名は「カテゴリ/名前」形式なので、表示は名前部分だけにする(Flying等の分類は遊ぶ側には不要)
std::string GameScene::BannerModelName(const std::string& modelId)
{
    std::string modelName = modelId;
    const size_t slash = modelName.find_last_of('/');
    if (slash != std::string::npos) modelName = modelName.substr(slash + 1);
    if (modelName.empty()) modelName = "-";
    return modelName;
}

// 1行目: ニックネームと、右端にその人のping(サーバーまでの往復時間)。50ms未満は緑、100ms未満は黄、それ以上は赤。
// 人数が多くて1行に詰める時(oneLineRows)は、ping の代わりに短い状態を出す
void GameScene::DrawBannerTopLine(const LobbyEntry& e, const ImVec4& teamCol, bool entryIsHost, bool oneLineRows, float w, float ui)
{
    std::string name = e.nickname.empty() ? "(名無し)" : e.nickname;
    ImGui::TextColored(teamCol, "%s", name.c_str());
    if (e.isSelf) { ImGui::SameLine(); ImGui::TextDisabled("(自分)"); }
    if (oneLineRows)
    {
        // 1行に詰める時は、右端に短い状態だけ出す
        const char* shortStatus = e.isPracticing ? "練習" : entryIsHost ? "ホスト" : e.isReady ? "OK" : "待機";
        const ImVec4 statusCol = e.isPracticing ? ImVec4(0.6f, 0.85f, 1.0f, 1.0f) : entryIsHost ? ImVec4(1.0f, 0.8f, 0.3f, 1.0f)
            : e.isReady ? ImVec4(0.4f, 1.0f, 0.4f, 1.0f) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), w - ImGui::CalcTextSize(shortStatus).x - 12.0f * ui));
        ImGui::TextColored(statusCol, "%s", shortStatus);
    }
    else if (e.pingMs > 0)
    {
        char pingText[16];
        snprintf(pingText, sizeof(pingText), "%dms", e.pingMs);
        const ImVec4 pingCol = (e.pingMs < 50) ? ImVec4(0.45f, 0.95f, 0.5f, 1.0f)
            : (e.pingMs < 100) ? ImVec4(1.0f, 0.85f, 0.35f, 1.0f) : ImVec4(1.0f, 0.4f, 0.35f, 1.0f);
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), w - ImGui::CalcTextSize(pingText).x - 12.0f * ui));
        ImGui::TextColored(pingCol, "%s", pingText);
    }
}

// 2行目: 今の状態(練習中・ホスト・準備OK・待機中)
void GameScene::DrawBannerStatus(const LobbyEntry& e, bool entryIsHost)
{
    if (e.isPracticing)     ImGui::TextColored(ImVec4(0.6f, 0.85f, 1.0f, 1.0f), "練習中");
    else if (entryIsHost)   ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "ホスト");
    else if (e.isReady)     ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "準備OK");
    else                    ImGui::TextDisabled("待機中");
}

// 広げた所(anim が0.3を超えたら出し始め、0.8で濃さが1になる)。仲間なら武器の欄、だれでもモデル名
void GameScene::DrawBannerExpanded(float anim, bool isAlly, const std::string& modelName)
{
    const float a = std::min(1.0f, (anim - 0.3f) / 0.5f);  // 文字の濃さ(0〜1)
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.88f, 0.88f, 0.9f, a));
    ImGui::Separator();
    if (isAlly)
    {
        // 武器の欄は場所だけ取っておく(武器を選ぶ仕組みが無いので、中身は「準備中」)
        ImGui::Text("武器");
        ImGui::TextDisabled("  (準備中)");
        ImGui::Spacing();
    }
    ImGui::Text("モデル");
    ImGui::TextDisabled("  %s", modelName.c_str());
    ImGui::PopStyleColor();
}

// 列の見出し(「仲間 GUN」など)。陣営の色で出し、人数も添える。返すのは見出しの札の高さ(ピクセル)。
// showRelation=「仲間」「相手」を付けるか(観戦の人には付けない)
float GameScene::DrawLobbyColumnHeading(const LobbyFrame& f, const char* id, float x, float y, float pivotX, int team, bool showRelation)
{
    const auto& roster = f.roster;  // 自分+相手の名簿
    const int myTeam = f.myTeam;  // 自分の陣営
    const ImVec4 gunColor(1.0f, 0.55f, 0.25f, 1.0f);  // 銃の陣営の色
    const ImVec4 shieldColor(0.35f, 0.65f, 1.0f, 1.0f);  // 盾の陣営の色

    const bool isShieldColumn = (team == static_cast<int>(PlayerTeam::Shield));
    const char* teamName = isShieldColumn ? "SHIELD" : "GUN";
    const char* relation = !showRelation ? "" : (team == myTeam) ? "仲間 " : "相手 ";
    int memberCount = 0;
    for (const auto& e : roster)
    {
        if (e.team == team) memberCount++;
    }
    BeginLobbyPanel(f, id, ImVec2(x, y), ImVec2(pivotX, 0.0f), true);
    ImGui::TextColored(isShieldColumn ? shieldColor : gunColor, "%s%s", relation, teamName);
    ImGui::SameLine();
    ImGui::TextDisabled("%d人", memberCount);
    const float height = ImGui::GetWindowHeight();
    EndLobbyPanel();
    return height;
}

// ロビーの「設定」(オプション)パネルと、遊び方・戦績・キャラ・ルールの窓を描く。毎フレーム、HUD を描く時に DebugUI から呼ばれる。
// 設定ではニックネーム・陣営・マウス・パッド・音量・ヒント・擬似遅延を変える。
// ロビーメニュー中だけ開ける(練習・試合中は意味を持たない設定のため)
void GameScene::DrawLobbyOptions()
{
    // サーバーから「合言葉が違う」と知らされたら、ほかの窓より先に案内を出す。
    // 合言葉の違う接続にはサーバーが誰の情報も配らないので、このままでは一人きりのロビーで自分がホストに見えてしまう
    if (m_network.IsRoomCodeRejected())
    {
        DrawRoomCodeRejectedNotice();
        return;
    }

    DrawLobbySidePanels();  // 遊び方・戦績・キャラ・ルールの窓(ロビーにいる間だけ。練習・試合に入ったら閉じる)

    if (!m_lobbyOptionsOpen || m_phase != GamePhase::LobbyMenu)
    {
        return;
    }

    // 初回表示時だけ、現在のニックネームを編集バッファへ読み込む(以降は入力中の内容を優先し、
    // 他人の状態更新などで毎フレーム上書きされないようにする)
    if (!m_nicknameEditBufInitialized)
    {
        strncpy_s(m_nicknameEditBuf, GameSession::GetNickname().c_str(), sizeof(m_nicknameEditBuf) - 1);
        m_nicknameEditBufInitialized = true;
    }

    // 画面のど真ん中に置く(下寄せにすると、1080の画面でパネルの下(閉じるボタンなど)が画面の外に出るため)
    ImVec2 center(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.96f));
    ImGui::Begin("##LobbyOptions", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    ImGui::Text("オプション");
    ImGui::Separator();

    DrawOptionsNickname();  // ニックネーム
    DrawOptionsTeam();      // 陣営
    OptionsWidgets::DrawMouseLookSpeedSlider();  // マウス(視点の速さ。タイトルのオプションと同じ物)
    DrawOptionsPad();       // パッド(視点の速さ・振動)
    // 音量。全体・BGM・効果音
    ImGui::Spacing();
    SoundManager::DrawVolumeSliders();
    DrawOptionsHints();     // ヒントを出すか
    DrawOptionsLag();       // 擬似遅延(ホストだけが決める)
    DrawOptionsFooter();    // タイトルに戻る・閉じる

    ImGui::End();
    ImGui::PopStyleColor();
}

// 「合言葉が違います」の案内。合言葉の違う接続にはサーバーが誰の情報も配らないので、タイトルに戻ってもらう
void GameScene::DrawRoomCodeRejectedNotice()
{
    const ImVec2 center(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f);
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.97f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 0.45f, 0.35f, 1.0f));
    ImGui::Begin("##RoomCodeNotice", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.45f, 1.0f), "合言葉が違います");
    ImGui::Spacing();
    ImGui::Text("このサーバーでは、別の合言葉で部屋が作られています。");
    ImGui::Text("タイトルに戻って、合言葉を確かめてください。");
    ImGui::TextDisabled("(入力した合言葉: %s)", GameSession::GetRoomCode().c_str());
    ImGui::Spacing();
    if (ImGui::Button("タイトルに戻る", ImVec2(200.0f, 0.0f)))
    {
        m_pendingReturnToTitle = true;  // 切り替えはupdate()で行う(HUD描画の中でシーンを消さない)
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
}

// 遊び方・戦績・キャラ・ルールの窓。ロビーにいる間だけ出し、練習・試合に入ったら閉じる
void GameScene::DrawLobbySidePanels()
{
    // 遊び方。ロビーの上の「遊び方」ボタンで開く。操作の一覧(共通と、陣営ごとの得意技)
    if (m_phase == GamePhase::LobbyMenu)
    {
        OpenLobbyPanelsOnFirstVisit();  // 初めてロビーに来た時に、遊び方(または環境変数で決めたパネル)を開く
        HowToPlay::DrawLobbyGuide(m_lobbyHowToOpen, m_player->GetTeam(), 1.1f);
    }
    else
    {
        m_lobbyHowToOpen = false;  // 練習・試合に入ったら閉じる
    }
    // 戦績。ロビーにいる間だけ出し、練習・試合に入ったら閉じる
    if (m_phase == GamePhase::LobbyMenu && m_lobbyStatsOpen) DrawLobbyStats();
    else if (m_phase != GamePhase::LobbyMenu) m_lobbyStatsOpen = false;
    // キャラ・ルール。ロビーにいる間だけ出し、練習・試合に入ったら閉じる
    if (m_phase == GamePhase::LobbyMenu)
    {
        if (m_lobbyModelOpen) DrawLobbyModelPicker();
        HowToPlay::DrawRules(m_lobbyRulesOpen);
    }
    else
    {
        m_lobbyModelOpen = false;
        m_lobbyRulesOpen = false;
    }
}

// 初めてロビーに来た時に、遊び方(または環境変数 PGS_LOBBY_PANEL で決めたパネル)を開く。ロビーにいる間、毎フレーム呼ぶ
void GameScene::OpenLobbyPanelsOnFirstVisit()
{
    // 起動して初めてロビーに来た時は、遊び方を自動で開く。
    // テストプレイで「何をすればいいか分からない」まま始める人がいたため。botで動かすデモの起動と、
    // タイトルで遊び方をもう読んだ時は開かない。ルールは自動では開かない
    static bool s_guideAutoOpened = false;  // この起動で、もう自動で開いたか(開くのは起動して最初の1回だけ)
    if (!s_guideAutoOpened && !GameSession::IsDemoLaunch() && !HowToPlay::GuideWasShown())
    {
        s_guideAutoOpened = true;
        m_lobbyHowToOpen = true;
        m_lobbyOptionsOpen = false;
        m_lobbyStatsOpen = false;
        m_lobbyModelOpen = false;
        m_lobbyRulesOpen = false;
        HowToPlay::PlayOpenIris();  // いきなり出さず、星の形のアイリスが開いていくように見せる
    }
    // 確認・動画撮り用: 環境変数 PGS_LOBBY_PANEL=model / rules / options / stats / howto で、初めてロビーに来た時にそのパネルを開く
    static bool s_envPanelOpened = false;  // この起動で、もう開いたか
    if (!s_envPanelOpened)
    {
        s_envPanelOpened = true;
        char panel[16] = {};  // 環境変数の値
        size_t len = 0;       // その長さ
        if (getenv_s(&len, panel, sizeof(panel), "PGS_LOBBY_PANEL") == 0 && len > 0)
        {
            const std::string p = panel;  // 開くパネルの名前
            // 名前が合ったパネルだけを開く(ほかのパネルは触らない。ただし自動で開いた遊び方は、別のパネルを開いた時に閉じる)
            bool opened = true;  // どれかを開いたか
            if (p == "model") m_lobbyModelOpen = true;
            else if (p == "rules") m_lobbyRulesOpen = true;
            else if (p == "options") m_lobbyOptionsOpen = true;  // 設定(オプション)の画面を確かめる用
            else if (p == "stats") m_lobbyStatsOpen = true;      // 戦績(PGS_STATS_PREVIEW=1 と一緒に使う)
            else if (p == "howto") m_lobbyHowToOpen = true;      // 遊び方の画面を確かめる用(デモ起動でも開く)
            else opened = false;
            if (opened && p != "howto") m_lobbyHowToOpen = false;
        }
    }
}

// 設定: ニックネームの入力欄。Enter か、ほかの所を押して入力を終えた時に確定する
void GameScene::DrawOptionsNickname()
{
    ImGui::Text("ニックネーム");
    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::InputText("##nickname", m_nicknameEditBuf, sizeof(m_nicknameEditBuf),
        ImGuiInputTextFlags_EnterReturnsTrue))
    {
        GameSession::SetNickname(m_nicknameEditBuf);  // Enterで確定
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        GameSession::SetNickname(m_nicknameEditBuf);  // 他のUIをクリックして確定した場合もここで反映する
    }
}

// 設定: 陣営の選択(銃の陣営・盾の陣営・観戦)。名簿の上の陣営のボタンと同じ働き
void GameScene::DrawOptionsTeam()
{
    ImGui::Spacing();
    ImGui::Text("陣営");
    PlayerTeam currentTeam = m_player->GetTeam();
    auto teamRadio = [&](const char* label, PlayerTeam value)
        {
            bool selected = (currentTeam == value);
            if (ImGui::RadioButton(label, selected))
            {
                m_player->SetTeam(value);       // 自分のキャラの陣営をすぐ切り替える(次に送る状態にも乗る)
                GameSession::SetMyTeam(value);   // シーンをまたいで持ち越す陣営情報も更新しておく
            }
        };
    teamRadio("銃の陣営", PlayerTeam::Gun);
    ImGui::SameLine();
    teamRadio("盾の陣営", PlayerTeam::Shield);
    ImGui::SameLine();
    teamRadio("観戦", PlayerTeam::Neutral);
}

// 設定: Xboxのパッド。視点の速さ(0.3〜2.5倍)と、振動のオン・オフと強さ(10〜100%)
void GameScene::DrawOptionsPad()
{
    ImGui::Spacing();
    ImGui::Text("パッド");
    float padLookSpeed = GameSession::GetPadLookSpeed();
    ImGui::SetNextItemWidth(260.0f);
    if (ImGui::SliderFloat("視点の速さ", &padLookSpeed, 0.3f, 2.5f, "%.1f倍"))
    {
        GameSession::SetPadLookSpeed(padLookSpeed);
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        GameSession::SavePlayerSettings();  // 手を離したら保存する(次に起動した時も同じ速さにする)
    }
    bool vibration = GameSession::IsVibrationEnabled();
    if (ImGui::Checkbox("振動", &vibration))
    {
        GameSession::SetVibrationEnabled(vibration);
        if (vibration)
        {
            PadRumble(0.5f, 0.5f, 0.15f);  // オンにした時に、今の強さで一度震わせて確かめられるようにする
        }
        else
        {
            CGamepad::GetInstance().StopRumble();
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!vibration);
    float vibrationPercent = GameSession::GetVibrationStrength() * 100.0f;
    ImGui::SetNextItemWidth(170.0f);
    if (ImGui::SliderFloat("強さ", &vibrationPercent, 10.0f, 100.0f, "%.0f%%"))
    {
        GameSession::SetVibrationStrength(vibrationPercent / 100.0f);
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        PadRumble(0.5f, 0.5f, 0.15f);  // 強さを決めた時に、その強さで一度震わせる
    }
    ImGui::EndDisabled();
    if (!CGamepad::GetInstance().IsConnected())
    {
        ImGui::TextDisabled("  (パッドがつながっていません)");
    }
}

// 設定: 初めての人向けのヒントを出すか。慣れた人は消せるようにする
void GameScene::DrawOptionsHints()
{
    ImGui::Spacing();
    bool hints = GameSession::IsHintsEnabled();
    if (ImGui::Checkbox("ヒントを出す(練習・試合中に、得意技などを一言ずつ教える)", &hints))
    {
        GameSession::SetHintsEnabled(hints);
        if (!hints) { m_hintCurrent = -1; m_hintQueue.clear(); }  // 消した時は、出ている物と待っている物も消す
    }
}

// 設定: 擬似遅延(確かめのために、わざと遅れ・揺れ・取りこぼしを足す)。ホストだけが決め、試合開始時に全員へ配る。
// ロビーと練習では効かない。よく使う組み合わせのボタンと、遅れ(片道ms)・揺れ(±ms)・ロス率(%)のスライダー
void GameScene::DrawOptionsLag()
{
    ImGui::Spacing();
    ImGui::Text("擬似遅延(試合中だけ)");
    if (IsLocalHost())
    {
        struct LagPreset { const char* name; int delayMs; int jitterMs; float lossPercent; };  // 名前・片道の遅れ(ms)・揺れ(±ms)・ロス率(%)
        static constexpr LagPreset kLagPresets[] =
        {
            { "なし", 0, 0, 0.0f },
            { "良い回線", 15, 5, 0.0f },
            { "回線A(40ms)", 40, 5, 0.0f },
            { "回線B(60ms)", 60, 5, 0.0f },
            { "やや悪い回線", 100, 20, 1.0f },
            { "悪い回線", 150, 30, 3.0f },
        };
        int presetIndex = 0;
        for (const LagPreset& preset : kLagPresets)
        {
            if (presetIndex++ % 3 != 0) ImGui::SameLine();  // 1行に3つずつ並べる
            if (ImGui::Button(preset.name, ImVec2(130.0f, 0.0f)))
            {
                m_lagDelayMs = preset.delayMs;
                m_lagJitterMs = preset.jitterMs;
                m_lagLossPercent = preset.lossPercent;
            }
        }
        ImGui::SetNextItemWidth(260.0f);
        ImGui::SliderInt("遅延(片道ms)", &m_lagDelayMs, 0, 300);
        ImGui::SetNextItemWidth(260.0f);
        ImGui::SliderInt("ゆらぎ(±ms)", &m_lagJitterMs, 0, 100);
        ImGui::SetNextItemWidth(260.0f);
        ImGui::SliderFloat("ロス率(%)", &m_lagLossPercent, 0.0f, 30.0f, "%.1f");
    }
    else
    {
        ImGui::TextDisabled("  (ホストが決める)");
    }
}

// 設定のいちばん下: タイトルに戻る・閉じる
void GameScene::DrawOptionsFooter()
{
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextDisabled("キャラクターモデルの変更はタイトル画面でのみ可能です");
    if (ImGui::Button("タイトルに戻る", ImVec2(160.0f, 0.0f)))
    {
        // ここで直接SceneManager::SetCurrentScene()を呼ぶと、DebugUI::Render()がこの後に呼ぶ
        // ほかのHUDのラムダの this が消えたシーンを指したままになって落ちる(TitleSceneでも同じ事が起きた)。
        // なので切り替えの予約だけ立て、実際の切り替えはupdate()(HUD描画ループの外)で行う。
        // 切断の合図はdispose()内のSendDisconnect()が自動で送る
        m_pendingReturnToTitle = true;
    }

    ImGui::SameLine();
    if (ImGui::Button("閉じる", ImVec2(120.0f, 0.0f)))
    {
        m_lobbyOptionsOpen = false;
    }
}

// 戦績の表の見た目(ランキングと最近の試合で同じ)
namespace
{
    constexpr ImGuiTableFlags kStatsTableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX;
}

// 確かめ・動画撮り用の見本の戦績。環境変数 PGS_STATS_PREVIEW=1 の時、サーバーから届かなくてもこれを出す
// (戦績はサーバーのMySQLの記録から作るので、手元のサーバーでは中身の画面を確かめられないため)
namespace
{
    // 見本の戦績を出すか(PGS_STATS_PREVIEW=1 か)
    bool StatsPreviewEnabled()
    {
        // 環境変数は起動中に変わらないので、最初の1回だけ読む(戦績の窓を開いている間、毎フレーム読まないように)
        static const bool enabled = []()
            {
                char v[4] = {};  // 環境変数の値
                size_t len = 0;  // その長さ
                return getenv_s(&len, v, sizeof(v), "PGS_STATS_PREVIEW") == 0 && len > 0 && v[0] == '1';
            }();
        return enabled;
    }
    // 見本の戦績を作る(画面の確かめ用。日付は 11/19〜12/02 の14日分)
    DbStats SampleDbStats()
    {
        DbStats d;  // 見本の戦績(数はそれらしい値。本物の記録ではない)
        d.available = true;
        d.updatedAt = "12/02 12:00";
        d.players = 23; d.sessions = 87; d.matches = 41;
        d.gunWins = 22; d.shieldWins = 19; d.captureEnds = 15; d.timeoutEnds = 26;
        const int perDay[14] = { 0, 2, 3, 0, 1, 5, 4, 0, 0, 2, 6, 8, 5, 5 };  // 日ごとの試合の数
        for (int i = 0; i < 14; i++)
        {
            char day[8];
            snprintf(day, sizeof(day), "%d/%d", (i < 12) ? 11 : 12, (i < 12) ? 19 + i : i - 11);
            d.perDay.push_back({ day, perDay[i] });
        }
        d.ranking = {
            { "ぱりぃ職人", 12, 8, 31, 22, 9 }, { "デモ1", 10, 6, 27, 5, 11 }, { "うさぎ", 9, 4, 19, 12, 14 },
            { "たぬき", 8, 3, 15, 3, 13 }, { "ねこ", 6, 2, 8, 9, 10 },
        };
        d.recentMatches = {
            { "12/02 11:48", "gun", "capture", 184, 3, 3 }, { "12/02 11:40", "shield", "timeout", 300, 2, 2 },
            { "12/02 11:31", "shield", "timeout", 300, 4, 4 }, { "12/01 22:05", "gun", "capture", 241, 1, 1 },
        };
        return d;
    }
}

// ロビーの「戦績」。サーバーがVMのMySQLを集計したまとめを受け取って、ロビーの真ん中に出す
// (見出し → 大きな数字 → 勝ちの割合 → 日ごとの試合の数 → ランキング → 最近の試合の順。部品はこの下に同じ順で並ぶ)。
// 戦績の窓が開いている間、DrawLobbySidePanels から毎フレーム呼ぶ
void GameScene::DrawLobbyStats()
{
    // 開いている間は10秒おきに頼み直す(試合が終わって記録が増えたら、開いたままでも変わる)
    // (見本を出している間は、サーバーに頼まない。頼んでも見本で上書きして捨てるだけなので)
    const bool preview = StatsPreviewEnabled();  // 確かめ用の見本を出すか(PGS_STATS_PREVIEW=1)
    const double now = ImGui::GetTime();
    if (!preview && now - m_lobbyStatsRequestedAt > 10.0)
    {
        m_network.RequestDbStats();
        m_lobbyStatsRequestedAt = now;
    }
    DbStats db;
    int received = 0;  // 何回目に届いたまとめか(今は使っていない)
    bool have = m_network.GetDbStats(db, received);
    if (preview) { db = SampleDbStats(); have = true; }

    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float s = std::max(0.6f, disp.y / 1080.0f);  // 画面の大きさに合わせる倍率
    const ImVec2 size(std::min(disp.x * 0.86f, 960.0f * s), std::min(disp.y * 0.78f, 820.0f * s));  // パネルの大きさ
    ImGui::SetNextWindowPos(ImVec2(disp.x * 0.5f, disp.y * 0.53f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.97f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 18.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f * s, 16.0f * s));
    ImGui::Begin("##LobbyStats", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
    LobbyStatsFrame f{ ImGui::GetWindowDrawList(), DebugUI::GetDisplayFont(), s, ImGui::GetFontSize(), 0.0f };  // 部品に渡す共通の値(中身の幅は下で入れる)

    // --- 見出し(「戦績」のシール文字と、閉じるボタン) ---
    DrawStatsHeader(f, db, have);

    if (!have || !db.available)
    {
        // まだ届いていない・このサーバーでは集計できない(MySQLを使わない手元のサーバーや、MySQLにつながらない時)
        DrawStatsWaiting(have, now);
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
        return;
    }

    ImGui::BeginChild("##StatsBody", ImVec2(0, 0), false);
    f.dl = ImGui::GetWindowDrawList();          // ここからは、スクロールする中身の窓に描く
    f.w = ImGui::GetContentRegionAvail().x;     // 中身の幅

    DrawStatsTotals(f, db);    // 大きな数字(試合・遊んだ人・入室)
    DrawStatsWinRatio(f, db);  // 銃の陣営と盾の陣営の勝ちの割合
    DrawStatsPerDay(f, db);    // 日ごとの試合の数
    DrawStatsRanking(f, db);   // ランキング
    DrawStatsRecent(f, db);    // 最近の試合
    ImGui::EndChild();
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    (void)received;
}

// 見出し(「戦績」のシール文字と、いつの記録か)と、閉じるボタン
void GameScene::DrawStatsHeader(const LobbyStatsFrame& f, const DbStats& db, bool have)
{
    ImDrawList* dl = f.dl;               // 描く先
    ImFont* display = f.display;         // 見出し・大きな数字の文字
    const float s = f.s;                 // 画面の大きさに合わせる倍率
    const float fontSize = f.fontSize;   // ふつうの文字の大きさ
    const ImVec2 p = ImGui::GetCursorScreenPos();
    PopUI::StickerText(dl, display, fontSize * 1.9f, p, PopUI::Lemon, "戦績");
    const ImVec2 titleSize = PopUI::TextSize(display, fontSize * 1.9f, "戦績");
    if (have && db.available)
    {
        char sub[96];
        snprintf(sub, sizeof(sub), "みんなの記録(サーバーのMySQL・%s 時点)", db.updatedAt.c_str());
        PopUI::Text(dl, ImGui::GetFont(), fontSize * 0.9f, ImVec2(p.x + titleSize.x + 16.0f * s, p.y + titleSize.y - fontSize * 1.1f),
            PopUI::Lighten(PopUI::Lavender, 0.4f), sub);
    }
    const float closeW = 96.0f * s;  // 閉じるボタンの幅
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - closeW - 22.0f * s, p.y));
    if (PopUI::Button("とじる", ImVec2(closeW, 34.0f * s), PopUI::Lavender))
    {
        m_lobbyStatsOpen = false;
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + titleSize.y + 8.0f * s));
}

// まだ届いていない(have=false。「聞いています...」を0.5秒ごとに点滅)・このサーバーでは集計できない時の案内
void GameScene::DrawStatsWaiting(bool have, double now)
{
    ImGui::Spacing();
    if (!have)
    {
        ImGui::TextColored(PopUI::ToVec4(PopUI::Cream), "サーバーに聞いています%s", (static_cast<int>(now * 2.0) % 2) ? "..." : "");
    }
    else
    {
        ImGui::TextColored(PopUI::ToVec4(PopUI::Cream), "このサーバーでは、戦績を見られません");
        ImGui::TextColored(PopUI::ToVec4(PopUI::Lighten(PopUI::Lavender, 0.3f)), "記録はAzureのサーバーにあります。Azureのサーバーで遊ぶと見られます");
    }
}

// --- 大きな数字(決着した試合・遊んだ人・入室の回数)を、横に3枚の積み木の札で並べる ---
void GameScene::DrawStatsTotals(const LobbyStatsFrame& f, const DbStats& db)
{
    ImDrawList* dl = f.dl;               // 描く先
    ImFont* display = f.display;         // 見出し・大きな数字の文字
    const float s = f.s;                 // 画面の大きさに合わせる倍率
    const float fontSize = f.fontSize;   // ふつうの文字の大きさ
    const float w = f.w;                 // 中身の幅
    const float cardH = 64.0f * s;           // 札の高さ
    const float gap = 12.0f * s;             // 札の間
    const float cardW = (w - gap * 2.0f) / 3.0f;  // 札1枚の幅
    const ImVec2 p = ImGui::GetCursorScreenPos();
    struct Card { const char* label; int value; ImU32 color; };
    const Card cards[3] = { { "決着した試合", db.matches, PopUI::Pink }, { "遊んだ人", db.players, PopUI::Mint }, { "入室の回数", db.sessions, PopUI::Lavender } };
    for (int i = 0; i < 3; i++)
    {
        const ImVec2 c0(p.x + (cardW + gap) * static_cast<float>(i), p.y);
        const ImVec2 c1(c0.x + cardW, c0.y + cardH);
        PopUI::ToyBlock(dl, c0, c1, cards[i].color, s);
        PopUI::Text(dl, ImGui::GetFont(), fontSize * 0.85f, ImVec2(c0.x + 12.0f * s, c0.y + 8.0f * s), PopUI::Cream, cards[i].label);
        const std::string n = std::to_string(cards[i].value);
        PopUI::Text(dl, display, fontSize * 1.6f, ImVec2(c1.x - 14.0f * s - PopUI::TextSize(display, fontSize * 1.6f, n.c_str()).x, c1.y - fontSize * 1.6f - 6.0f * s),
            PopUI::Cream, n.c_str());
    }
    ImGui::Dummy(ImVec2(w, cardH + 10.0f * s));  // 描いた札の分だけ、ImGui の次の行を下げる
}

// --- 銃の陣営と盾の陣営の勝ちの割合(陣営の色の帯。左が銃、右が盾)と、終わり方の内訳 ---
void GameScene::DrawStatsWinRatio(const LobbyStatsFrame& f, const DbStats& db)
{
    ImDrawList* dl = f.dl;               // 描く先
    const float s = f.s;                 // 画面の大きさに合わせる倍率
    const float fontSize = f.fontSize;   // ふつうの文字の大きさ
    const float w = f.w;                 // 中身の幅
    const int decided = db.gunWins + db.shieldWins;  // 勝ち負けの付いた試合
    if (decided > 0)
    {
        const float gunRatio = static_cast<float>(db.gunWins) / static_cast<float>(decided);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float h = 30.0f * s;                 // 帯の高さ
        const float split = p.x + w * gunRatio;    // 銃の陣営と盾の陣営の境目
        const float r = h * 0.5f;                  // 角の丸み
        dl->AddRectFilled(ImVec2(p.x, p.y + 3.0f * s), ImVec2(p.x + w, p.y + h + 3.0f * s), PopUI::Ink, r);  // 下の影
        dl->AddRectFilled(p, ImVec2(split, p.y + h), PopUI::Peach, r, ImDrawFlags_RoundCornersLeft);
        dl->AddRectFilled(ImVec2(split, p.y), ImVec2(p.x + w, p.y + h), PopUI::Sky, r, ImDrawFlags_RoundCornersRight);
        char left[64], right[64];
        snprintf(left, sizeof(left), "銃の陣営の勝ち %d (%.0f%%)", db.gunWins, gunRatio * 100.0f);
        snprintf(right, sizeof(right), "盾の陣営の勝ち %d (%.0f%%)", db.shieldWins, (1.0f - gunRatio) * 100.0f);
        const float ty = p.y + (h - fontSize) * 0.5f;  // 文字を帯の縦の真ん中に
        PopUI::Text(dl, ImGui::GetFont(), fontSize, ImVec2(p.x + 14.0f * s, ty), PopUI::Cream, left);
        PopUI::Text(dl, ImGui::GetFont(), fontSize, ImVec2(p.x + w - 14.0f * s - PopUI::TextSize(ImGui::GetFont(), fontSize, right).x, ty), PopUI::Cream, right);
        ImGui::Dummy(ImVec2(w, h + 8.0f * s));
        ImGui::TextColored(PopUI::ToVec4(PopUI::Lighten(PopUI::Lavender, 0.35f)), "終わり方: 拠点制圧 %d 試合 / 時間切れ %d 試合", db.captureEnds, db.timeoutEnds);
    }
}

// --- 日ごとの試合の数の棒グラフ(サーバーが送った日の分。一番右が今日でレモン色)。棒の高さは一番多い日を1とした割合 ---
void GameScene::DrawStatsPerDay(const LobbyStatsFrame& f, const DbStats& db)
{
    ImDrawList* dl = f.dl;               // 描く先
    const float s = f.s;                 // 画面の大きさに合わせる倍率
    const float fontSize = f.fontSize;   // ふつうの文字の大きさ
    const float w = f.w;                 // 中身の幅
    if (!db.perDay.empty())
    {
        ImGui::Spacing();
        ImGui::TextColored(PopUI::ToVec4(PopUI::Cream), "日ごとの試合の数(この2週間)");
        int maxCount = 1;
        for (const auto& d : db.perDay) maxCount = std::max(maxCount, d.second);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float chartH = 80.0f * s;                              // 棒の一番高い所までの高さ
        const float totalH = chartH + fontSize * 2.0f + 10.0f * s;   // 上の数・下の日付の分も足した高さ
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + totalH), PopUI::GrapeDeep, 12.0f * s);
        const float slot = w / static_cast<float>(db.perDay.size());  // 1日分の幅
        const float baseY = p.y + fontSize + 4.0f * s + chartH;      // 棒の根元
        for (size_t i = 0; i < db.perDay.size(); i++)
        {
            const float cx = p.x + slot * (static_cast<float>(i) + 0.5f);  // 棒の真ん中
            const int count = db.perDay[i].second;
            const bool today = (i + 1 == db.perDay.size());                 // 一番右が今日
            if (count > 0)
            {
                const float barH = chartH * static_cast<float>(count) / static_cast<float>(maxCount);
                dl->AddRectFilled(ImVec2(cx - slot * 0.3f, baseY - barH), ImVec2(cx + slot * 0.3f, baseY),
                    today ? PopUI::Lemon : PopUI::Lavender, 6.0f * s, ImDrawFlags_RoundCornersTop);
                const std::string n = std::to_string(count);
                PopUI::TextCentered(dl, ImGui::GetFont(), fontSize * 0.9f, ImVec2(cx, baseY - barH - fontSize * 0.55f), PopUI::Cream, n.c_str());
            }
            // 日付は狭いと重なるので、幅が足りない時は今日から数えて1日おき(今日は必ず出す)
            const float labelW = PopUI::TextSize(ImGui::GetFont(), fontSize * 0.8f, db.perDay[i].first.c_str()).x;
            if (today || slot >= labelW + 4.0f * s || (db.perDay.size() - 1 - i) % 2 == 0)
            {
                PopUI::TextCentered(dl, ImGui::GetFont(), fontSize * 0.8f, ImVec2(cx, baseY + fontSize * 0.6f),
                    today ? PopUI::Lemon : PopUI::Lighten(PopUI::Lavender, 0.3f), db.perDay[i].first.c_str());
            }
        }
        ImGui::Dummy(ImVec2(w, totalH + 6.0f * s));
    }
}

// --- ランキング(サーバーが撃破の多い順に並べて送った物)。自分と同じ名前の行を目立たせる ---
void GameScene::DrawStatsRanking(const LobbyStatsFrame& f, const DbStats& db)
{
    const std::string& myName = GameSession::GetNickname();  // 自分の行を目立たせる
    ImGui::Spacing();
    ImGui::TextColored(PopUI::ToVec4(PopUI::Cream), "ランキング(撃破の多い順)");
    if (ImGui::BeginTable("##StatsRank", 7, kStatsTableFlags))
    {
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 0.4f);
        ImGui::TableSetupColumn("名前", ImGuiTableColumnFlags_WidthStretch, 1.8f);
        ImGui::TableSetupColumn("試合", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        ImGui::TableSetupColumn("勝率", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("撃破", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        ImGui::TableSetupColumn("パリィ", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        ImGui::TableSetupColumn("やられた", ImGuiTableColumnFlags_WidthStretch, 0.7f);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < db.ranking.size(); i++)
        {
            const DbStats::Rank& r = db.ranking[i];
            const bool me = (r.name == myName);  // 自分か
            DrawStatsRankRow(f, r, i, me);
        }
        ImGui::EndTable();
    }
}

// ランキングの1行(順位の丸・名前・試合・勝率のゲージ・撃破・パリィ・やられた)。i=0から数えた順位、me=自分の行か
void GameScene::DrawStatsRankRow(const LobbyStatsFrame& f, const DbStats::Rank& r, size_t i, bool me)
{
    const float fontSize = f.fontSize;   // ふつうの文字の大きさ
    const ImU32 medal[3] = { PopUI::Lemon, PopUI::Lighten(PopUI::Lavender, 0.5f), PopUI::Peach };  // 1〜3位の色(金・銀・銅のかわり)
    ImGui::TableNextRow();
    if (me) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, PopUI::WithAlpha(PopUI::Pink, 0.35f));
    ImGui::TableNextColumn();
    if (i < 3)
    {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        const float rr = fontSize * 0.5f;  // 順位の丸の半径
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(c.x + rr, c.y + rr), rr, medal[i]);
        PopUI::TextCentered(ImGui::GetWindowDrawList(), ImGui::GetFont(), fontSize * 0.85f, ImVec2(c.x + rr, c.y + rr), PopUI::Cream, std::to_string(i + 1).c_str());
        ImGui::Dummy(ImVec2(rr * 2.0f, rr * 2.0f));
    }
    else
    {
        ImGui::Text("%d", static_cast<int>(i + 1));
    }
    ImGui::TableNextColumn();
    if (me) ImGui::TextColored(PopUI::ToVec4(PopUI::Lemon), "%s(あなた)", r.name.c_str()); else ImGui::TextUnformatted(r.name.c_str());
    ImGui::TableNextColumn(); ImGui::Text("%d", r.matches);
    ImGui::TableNextColumn();
    {
        const float rate = r.matches > 0 ? static_cast<float>(r.wins) / static_cast<float>(r.matches) : 0.0f;  // 勝率
        const ImVec2 c = ImGui::GetCursorScreenPos();
        const float gw = ImGui::GetContentRegionAvail().x;  // ゲージの幅
        const float gh = fontSize * 0.9f;                   // ゲージの高さ
        PopUI::Gauge(ImGui::GetWindowDrawList(), c, ImVec2(gw, gh), rate, PopUI::Mint);
        char pct[16];
        snprintf(pct, sizeof(pct), "%.0f%%", rate * 100.0f);
        PopUI::TextCentered(ImGui::GetWindowDrawList(), ImGui::GetFont(), fontSize * 0.8f, ImVec2(c.x + gw * 0.5f, c.y + gh * 0.5f), PopUI::Cream, pct);
        ImGui::Dummy(ImVec2(gw, gh));
    }
    ImGui::TableNextColumn(); ImGui::Text("%d", r.kills);
    ImGui::TableNextColumn(); ImGui::Text("%d", r.parries);
    ImGui::TableNextColumn(); ImGui::Text("%d", r.deaths);
}

// --- 最近の試合(終わった時刻・勝った陣営と終わり方・試合の長さ・陣営ごとの人数) ---
void GameScene::DrawStatsRecent(const LobbyStatsFrame& f, const DbStats& db)
{
    ImGui::Spacing();
    ImGui::TextColored(PopUI::ToVec4(PopUI::Cream), "最近の試合");
    if (ImGui::BeginTable("##StatsMatches", 4, kStatsTableFlags))
    {
        ImGui::TableSetupColumn("終わった時刻", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("勝ち", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("時間", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("人数", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableHeadersRow();
        for (const DbStats::Match& m : db.recentMatches)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(m.ended.c_str());
            ImGui::TableNextColumn();
            const bool gunWin = (m.winner == "gun");  // 銃の陣営の勝ちか
            ImGui::TextColored(PopUI::ToVec4(gunWin ? PopUI::Peach : PopUI::Sky), "%s(%s)", gunWin ? "銃の陣営" : "盾の陣営",
                m.reason == "capture" ? "拠点制圧" : m.reason == "timeout" ? "時間切れ" : m.reason.c_str());
            ImGui::TableNextColumn(); ImGui::Text("%d分%02d秒", m.sec / 60, m.sec % 60);
            ImGui::TableNextColumn(); ImGui::Text("%d 対 %d", m.gun, m.shield);
        }
        ImGui::EndTable();
    }
}

// ロビーの「キャラ」の窓(キャラの窓が開いている間、DrawLobbySidePanels から毎フレーム呼ぶ)。
// ロビーの舞台に自分が立っているので、◀▶で選ぶとその場で見た目が変わり、みんなにもすぐ届く
// (モデルはプロフィールに入っていて、変わった時に送り直される)。初めて選ぶモデルは、その時に読み込むので少しだけ止まる
void GameScene::DrawLobbyModelPicker()
{
    const std::vector<std::string>& models = ModelCatalog::SelectableModels();  // 選べるモデルの一覧(タイトルと同じ)
    if (models.empty()) { m_lobbyModelOpen = false; return; }
    const std::string current = GameSession::GetModelId();  // 今のモデル
    int index = 0;                                          // 一覧の中の今のモデルの番号
    for (int i = 0; i < static_cast<int>(models.size()); i++) { if (models[i] == current) { index = i; break; } }

    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float s = std::max(0.6f, disp.y / 1080.0f);  // 画面の大きさに合わせる倍率
    // 舞台(画面の真ん中)の自分を隠さないよう、下の真ん中に小さく出す
    ImGui::SetNextWindowPos(ImVec2(disp.x * 0.5f, disp.y - 28.0f * s), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.95f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f * s, 14.0f * s));
    ImGui::Begin("##LobbyModelPicker", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoScrollbar);
    const float fontSize = ImGui::GetFontSize();

    PopUI::StickerText(ImGui::GetWindowDrawList(), DebugUI::GetDisplayFont(), fontSize * 1.5f, ImGui::GetCursorScreenPos(), PopUI::Lemon, "キャラ");
    ImGui::Dummy(ImVec2(0.0f, fontSize * 1.5f));

    // 表示する名前は「カテゴリ/名前」の名前の所だけ(名簿と同じ)
    std::string shown = current;
    const size_t slash = shown.find_last_of('/');
    if (slash != std::string::npos) shown = shown.substr(slash + 1);

    int next = index;  // 押された後に選ぶ番号
    const int total = static_cast<int>(models.size());
    const ImVec2 arrow(fontSize * 2.6f, fontSize * 2.0f);  // ◀▶のボタンの大きさ
    if (PopUI::Button("<##modelPrev", arrow, PopUI::Lavender)) next = (index - 1 + total) % total;
    ImGui::SameLine();
    {
        // 真ん中に、モデルの名前と何番目か
        ImGui::BeginGroup();
        const float w = fontSize * 13.0f;  // 名前の欄の幅(名前の長さでボタンが動かないように決めておく)
        const ImVec2 ts = ImGui::CalcTextSize(shown.c_str());
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (w - ts.x) * 0.5f));
        ImGui::TextUnformatted(shown.c_str());
        char countText[32];
        snprintf(countText, sizeof(countText), "%d / %d", index + 1, total);
        const ImVec2 cs = ImGui::CalcTextSize(countText);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (w - cs.x) * 0.5f));
        ImGui::TextDisabled("%s", countText);
        ImGui::Dummy(ImVec2(w, 0.0f));
        ImGui::EndGroup();
    }
    ImGui::SameLine();
    if (PopUI::Button(">##modelNext", arrow, PopUI::Lavender)) next = (index + 1) % total;
    // キーボードの左右の矢印キーでも選べる(窓の上にマウスがある時だけ。ほかの操作の矢印キーとぶつからないように)
    if (ImGui::IsWindowHovered())
    {
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) next = (index - 1 + total) % total;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) next = (index + 1) % total;
    }
    ImGui::TextDisabled("選ぶとすぐ変わります(みんなにも見えます)");
    if (PopUI::Button("閉じる##modelClose", ImVec2(-1, 0.0f), PopUI::Mint)) m_lobbyModelOpen = false;

    if (next != index)
    {
        GameSession::SetModelId(models[next]);
        // 自分のアニメーターは前のモデルの動きを覚えているので、作り直させる(次のアニメの更新で新しいモデルで作られる)
        m_playerAnimators.erase(m_myPlayerId);
        SoundManager::Play(Se::UiClick);
    }

    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

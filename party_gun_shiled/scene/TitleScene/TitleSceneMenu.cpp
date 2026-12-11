// TitleSceneの部品: タイトルのメニュー(タイトルの札と接続・部屋をさがす・オプション・モデル選び・背景のBotの頭の上の表示)。
// ここの Draw〜 は init で DebugUI に登録した表示の関数で、DebugUI::Render() が毎フレーム呼ぶ(ImGui で描く)
#include "TitleScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
#include "../../system/UI/OptionsWidgets.h"  // ロビーと共通のオプションの項目(マウスの視点の速さ)

using namespace TitleSceneHelpers;  // このシーンだけで使う決まった値と小さな道具(TitleSceneHelpers.h)

// 背景のBotの頭の上の「ふっとび%」と、吹っ飛ばした時の文字(「+11%」「ドボン!」)・紙吹雪。本編の画面と同じ見せ方にする。
// 人数や参加のお知らせより、ゲームの中身(%が増えて吹っ飛ぶ)が伝わる物を出す。モデル選択中は出さない
void TitleScene::DrawDemoHud()
{
    if (m_modelSelectOpen)
    {
        return;
    }
    ImDrawList* dl = ImGui::GetBackgroundDrawList();  // タイトルのパネルより奥に描く
    ImFont* font = DebugUI::GetDisplayFont();
    const float W = ImGui::GetIO().DisplaySize.x;
    const float H = ImGui::GetIO().DisplaySize.y;
    const Matrix4x4 viewProj = m_camera.GetViewMatrix() * m_camera.GetProjMatrix();
    // ワールド座標を画面の位置へ(カメラの後ろならfalse)
    auto toScreen = [&](const Vector3& p, ImVec2& out)
        {
            const Vector4 clip = Vector4::Transform(Vector4(p.x, p.y, p.z, 1.0f), viewProj);
            if (clip.w <= 0.05f) return false;
            out = ImVec2((clip.x / clip.w * 0.5f + 0.5f) * W, (1.0f - (clip.y / clip.w * 0.5f + 0.5f)) * H);
            return true;
        };

    // 頭の上の%(危なさの色のステッカー文字。本編の名前の横の%と同じ)。参加・退出の演出中と、落ちて沈んでいる間は出さない
    const float chipSize = 34.0f;
    for (const auto& bp : m_demoBots)
    {
        const DemoBot& b = *bp;
        if (!b.active || b.joinAnim > 0.0f || b.leaveAnim > 0.0f || b.fell) continue;
        ImVec2 at;
        if (!toScreen(b.pos + Vector3(0.0f, b.flyHeight + b.bodyHeight + b.visualLift + 0.6f, 0.0f), at)) continue;
        char text[16];
        snprintf(text, sizeof(text), "%.0f%%", b.pct);
        const ImU32 fill = PopUI::HeatColor(std::clamp(b.pct / 150.0f, 0.0f, 1.0f));  // 0%=ミント → 150%=コーラル
        PopUI::StickerTextCentered(dl, font, chipSize, at, fill, text);
    }

    // 吹っ飛ばした時の文字: ぽんと大きく出て、上へ浮かびながら薄くなる
    for (const auto& p : m_popups)
    {
        const float t = p.age / kPopupLife;  // 0→1
        ImVec2 at;
        if (!toScreen(p.pos + Vector3(0.0f, 0.8f + 1.2f * t, 0.0f), at)) continue;
        const float pop = (t < 0.15f) ? 0.6f + 0.4f * (t / 0.15f) * 1.25f : 1.0f;  // 出た瞬間だけ少し大きく弾む
        const float alpha = (t < 0.7f) ? 1.0f : std::max(0.0f, 1.0f - (t - 0.7f) / 0.3f);
        PopUI::StickerTextCentered(dl, font, 44.0f * p.size * pop, at, p.color, p.text.c_str(), alpha);
    }

    // 紙吹雪: 細長い色紙を回しながら描く。回ると細く見える(裏返る)ので、縦の長さをcosで縮める
    for (const auto& c : m_confetti)
    {
        const float w = H * 0.011f * c.size;                          // 横幅(px)
        const float h = H * 0.006f * c.size * std::fabs(std::cos(c.rot * 1.7f)) + 1.0f;  // 縦(裏返る時に細くなる)
        const float cs = std::cos(c.rot), sn = std::sin(c.rot);
        const ImVec2 o(c.x * W, c.y * H);
        auto corner = [&](float u, float v) { return ImVec2(o.x + u * cs - v * sn, o.y + u * sn + v * cs); };
        const float alpha = std::min(1.0f, c.life / 0.5f);           // 消える前に薄くなる
        dl->AddQuadFilled(corner(-w, -h), corner(w, -h), corner(w, h), corner(-w, h), PopUI::WithAlpha(c.color, alpha));
    }
    // (出し物の始まり・終わりに「3・2・1」「GO!!」「そこまで!」のような文字は出さない。いきなり大きな文字が出ると安っぽく見えるため)
}

// タイトルパネル: 上のロゴと、左下の操作パネル(1段目は「はじめる」、2段目は接続フォーム。下にメニューのボタン)。
// 接続が押されたら、全部描き終えた最後で m_pendingConnect を立てる(画面の切り替えは次の update)
void TitleScene::DrawTitlePanel()
{
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float fontSize = ImGui::GetFontSize();
    const float panelWidth = fontSize * 20.0f;

    // SetCurrentScene()は呼んだ瞬間に同期的にこのシーン(=このラムダを保持するthis)をdisposeしてdeleteする。
    // なので接続確定の判定だけここで行い、実際の遷移はImGuiのBegin/End・Push/Popを全部閉じた最後でだけ行う
    ConnectRequest req;  // 押された接続(合言葉・アドレス)。遷移は最後に行う

    // パネル共通の装飾(1段目・2段目で同じ見た目にする)
    auto pushPanelStyle = []()
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 15.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.94f));
            ImGui::PushStyleColor(ImGuiCol_Border, PopUI::ToVec4(PopUI::White));
        };
    auto popPanelStyle = []() { ImGui::PopStyleColor(2); ImGui::PopStyleVar(4); };

    // === ロゴ: 1文字ずつキャンディ色を変え、波のように揺れるステッカー風の文字 ===
    // (遊び方・ルールを開いている間は、画面の真ん中の大きな窓に重なるので出さない)
    if (!m_controlsOpen && !m_rulesOpen)
    {
        DrawTitleLogo();
    }

    // === 操作パネル: 1段目・2段目とも「左下の隅」に固定(UIの占有場所を1箇所にまとめ、
    //     背景のBotがUIの裏に回り込むのを防ぐ。UIはふだん左下と最上部にしか出ない。遊び方・ルールの窓だけは真ん中) ===
    // (パネルの後ろに暗いグラデーションは敷かない。その右端にハッキリした縦の境界線が出てしまうため。
    //  パネル自体がほぼ不透明(0.94)なので文字は十分読める)
    ImGui::SetNextWindowPos(ImVec2(24.0f, disp.y - 24.0f), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(panelWidth, 0.0f), ImVec2(panelWidth, disp.y));
    pushPanelStyle();
    ImGui::Begin("##TitlePanel", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

    if (m_titleStage == 0)
    {
        DrawTitleStart();    // 1段目: 「はじめる」だけ(背景のBot対戦を主役にする)
    }
    else
    {
        DrawConnectForm(req);  // 2段目: 接続フォーム(合言葉・アドレス・Azure・部屋をさがす・接続してスタート)
    }

    DrawTitleMenuButtons();  // オプション・モデル選択・はじめ方・遊び方・ルール

    ImGui::End();
    popPanelStyle();

    // ここでSceneManager::SetCurrentScene()を呼ぶとthis(TitleScene)が即deleteされ、
    // DebugUI::Render()が続けて呼ぶ「オプション」「モデル選択」ラムダのthisがダングリングになって落ちる
    // (モデルを変えてから接続した時に、実際に落ちた)。
    // なのでここでは遷移の予約だけ立て、実際の遷移はupdate()(HUD描画ループの外)で行う
    if (req.wants)
    {
        GameSession::SetRoomCode(req.roomCode);
        GameSession::SetServerIP(req.serverIP);
        m_pendingConnect = true;
    }
}

// ロゴ: 1文字ずつキャンディ色を変え、波のように揺れるステッカー風の文字と、その下のひとことの札(画面の上の真ん中)
void TitleScene::DrawTitleLogo()
{
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    ImFont* font = DebugUI::GetDisplayFont();
    const float logoSize = std::max(48.0f, disp.y * 0.085f);  // 画面の高さに合わせた大きさ
    const float now = static_cast<float>(ImGui::GetTime());
    const ImVec2 logoCenter(disp.x * 0.5f, disp.y * 0.04f + logoSize * 0.6f);
    // 開いた時は1文字ずつ上から落ちてきて弾み、誰かが大きく吹っ飛ぶとぴょんと跳ねる(m_logoHop)
    PopUI::Logo(fg, font, logoSize, logoCenter, "PARTY GUN SHIELD", now, 1.0f, m_sceneTime, m_logoHop);
    // その下に、どんなゲームかをひとことで書いた札。ロゴが落ち切ってから、ぽんと膨らんで出る
    const float pillT = std::clamp((m_sceneTime - 1.35f) / 0.35f, 0.0f, 1.0f);  // 札が出る途中(0→1)
    const float overshoot = 1.0f + 2.7f * std::pow(pillT - 1.0f, 3.0f) + 1.7f * std::pow(pillT - 1.0f, 2.0f);  // 少し大きくなってから戻る
    const float subSize = logoSize * 0.36f * overshoot;
    if (pillT > 0.0f && subSize > 2.0f)
    {
        PopUI::PillCentered(fg, font, subSize, ImVec2(logoCenter.x, logoCenter.y + logoSize * 0.82f), PopUI::Pink, PopUI::Cream, "わちゃわちゃ ぶっ飛ばしパーティー!");
    }
}

// 1段目: 「はじめる」のボタンと、まわりにふくらむ光の輪
void TitleScene::DrawTitleStart()
{
    const float fontSize = ImGui::GetFontSize();
    if (PopUI::Button("はじめる", ImVec2(-1, fontSize * 2.6f), PopUI::Pink, DebugUI::GetDisplayFont(), fontSize * 1.6f))
    {
        m_titleStage = 1;
    }
    // 押してほしいボタンなので、まわりを光の輪がふくらみながら消えていく(1.4秒ごと)
    {
        const ImVec2 b0 = ImGui::GetItemRectMin();
        const ImVec2 b1 = ImGui::GetItemRectMax();
        const float phase = std::fmod(static_cast<float>(ImGui::GetTime()), 1.4f) / 1.4f;  // 0→1
        const float grow = 2.0f + phase * fontSize * 0.9f;                                   // 輪が外へ広がる量
        const float alpha = (1.0f - phase) * 0.8f;                                           // 広がるほど薄く
        ImGui::GetWindowDrawList()->AddRect(ImVec2(b0.x - grow, b0.y - grow), ImVec2(b1.x + grow, b1.y + grow),
            PopUI::WithAlpha(PopUI::Lemon, alpha), (b1.y - b0.y) * 0.5f + grow, 0, 3.0f);
    }
    ImGui::TextDisabled("F3: Azureのサーバーにすぐつなぐ");
    ImGui::TextDisabled("F11: 全画面 / 窓 の切り替え");
}

// 2段目: 接続フォーム(合言葉・アドレス・Azureにすぐつなぐ・部屋をさがす・接続してスタート)。押された接続は req に入れる
void TitleScene::DrawConnectForm(ConnectRequest& req)
{
    const float fontSize = ImGui::GetFontSize();
    if (PopUI::Button("< タイトルへ戻る", ImVec2(fontSize * 9.0f, 0.0f), PopUI::Mix(PopUI::Lavender, PopUI::Grape, 0.3f)))
    {
        m_titleStage = 0;
        m_optionsOpen = false;
        m_modelSelectOpen = false;
        m_howToPlayOpen = false;
        m_controlsOpen = false;
        m_rulesOpen = false;
    }
    ImGui::Spacing();

    ImGui::TextColored(ImVec4(0.85f, 0.9f, 1.0f, 1.0f), "合言葉");
    ImGui::TextDisabled("サーバーに表示される合言葉(英数字7文字まで)");
    ImGui::SetNextItemWidth(-1);
    // (合言葉はパケットの欄が8バイト(最後の0を含む)なので、7文字までしか入れられないようにする)
    ImGui::InputText("##roomcode", m_roomCodeInputBuf, std::min<size_t>(sizeof(m_roomCodeInputBuf), 8),
        ImGuiInputTextFlags_CharsUppercase);

    ImGui::Spacing();

    ImGui::TextColored(ImVec4(0.85f, 0.9f, 1.0f, 1.0f), "サーバーのアドレス(別回線の相手と接続する場合のみ)");
    ImGui::TextDisabled("例: 127.0.0.1 / xxxx.tun.ply.gg:11077 / 8文字の接続コード");
    ImGui::TextDisabled("空欄のままでLAN内を自動探索します");
    ImGui::SetNextItemWidth(-1);
    bool enter = ImGui::InputText("##serverip", m_ipInputBuf, sizeof(m_ipInputBuf),
        ImGuiInputTextFlags_EnterReturnsTrue);

    // Azureのサーバーへ、合言葉もアドレスも入力せずにつなぐ。押すと入力欄にも入れてからつなぐ
    if (PopUI::Button(kAzureLabel, ImVec2(-1, 0.0f), PopUI::Sky))
    {
        snprintf(m_roomCodeInputBuf, sizeof(m_roomCodeInputBuf), "%s", kAzureRoom);
        snprintf(m_ipInputBuf, sizeof(m_ipInputBuf), "%s", kAzureHost);
        req.wants = true;
        req.roomCode = kAzureRoom;
        req.serverIP = kAzureHost;
    }
    ImGui::TextDisabled("合言葉 %s ・ %s(いつでも遊べる常駐サーバー)", kAzureRoom, kAzureHost);

    DrawRoomBrowser(req);  // 部屋をさがす(公開の部屋の一覧・入る・作る)

    ImGui::Spacing();
    ImGui::Spacing();

    bool clicked = PopUI::Button("接続してスタート", ImVec2(-1, fontSize * 2.4f), PopUI::Pink, DebugUI::GetDisplayFont(), fontSize * 1.4f);
    if (clicked || enter)
    {
        req.wants = true;
        req.roomCode = std::string(m_roomCodeInputBuf);
        req.serverIP = std::string(m_ipInputBuf);  // 空文字なら自動探索の合図になる
    }
}

// 部屋をさがす。サーバーの公開の部屋を並べ、押した部屋に入る。公開の部屋を新しく作ることもできる。
// 自分で決めた合言葉の部屋(友達だけの部屋)は一覧に出ない。
// さがすサーバー: アドレスの欄に「IP」か「IP:ポート」が入っていればそのサーバー、空ならAzureのサーバー(ResolveBrowseServer)。
// 問い合わせは RoomBrowser が別のスレッドで行うので、ここは毎フレーム、その様子(さがしている・失敗・一覧)を見て描くだけ
void TitleScene::DrawRoomBrowser(ConnectRequest& req)
{
    const float fontSize = ImGui::GetFontSize();
    std::string browseServer;  // 入る時の接続先(アドレスの欄と同じ形)
    std::string browseHost;    // 問い合わせる先
    int browsePort = 0;        // 問い合わせる先のポート
    ResolveBrowseServer(browseServer, browseHost, browsePort);
    auto joinAzureRoom = [&](const std::string& code)
        {
            snprintf(m_roomCodeInputBuf, sizeof(m_roomCodeInputBuf), "%s", code.c_str());
            snprintf(m_ipInputBuf, sizeof(m_ipInputBuf), "%s", browseServer.c_str());
            req.wants = true;
            req.roomCode = code;
            req.serverIP = browseServer;
        };
    if (PopUI::Button(m_roomBrowserOpen ? "部屋の一覧を閉じる##rooms" : "部屋をさがす(アドレスが空ならAzure)##rooms", ImVec2(-1, 0.0f),
        m_roomBrowserOpen ? PopUI::Mint : PopUI::Sky))
    {
        m_roomBrowserOpen = !m_roomBrowserOpen;
        if (m_roomBrowserOpen) m_roomBrowser.Request(browseHost, browsePort, false);
    }
    if (m_roomBrowserOpen)
    {
        if (m_roomBrowser.GetState() == RoomBrowser::State::Idle) m_roomBrowser.Request(browseHost, browsePort, false);  // 開いた直後(起動オプションで開いた時も)
        const RoomBrowser::State st = m_roomBrowser.GetState();  // 問い合わせの様子
        // 作ってもらった公開の部屋には、答えが来たらそのまま入る
        if (m_roomCreateAsked && st != RoomBrowser::State::Busy)
        {
            m_roomCreateAsked = false;
            const std::string created = m_roomBrowser.TakeCreatedCode();  // 作ってもらった部屋の合言葉
            if (!created.empty()) joinAzureRoom(created);
        }
        if (st == RoomBrowser::State::Busy)
        {
            ImGui::TextDisabled("さがしています");
        }
        else if (st == RoomBrowser::State::Failed)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.5f, 1.0f), "%s", m_roomBrowser.GetError().c_str());
        }
        else if (st == RoomBrowser::State::Done)
        {
            const std::vector<RoomBrowser::Room> rooms = m_roomBrowser.GetRooms();  // 公開の部屋
            for (const RoomBrowser::Room& r : rooms)
            {
                ImGui::Text("%s   %d人 ・ %s", r.code.c_str(), r.players, r.inMatch ? "試合中(入ると観戦)" : "ロビー");
                ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - fontSize * 3.5f);  // 「入る」は右端にそろえる
                if (PopUI::Button(("入る##" + r.code).c_str(), ImVec2(fontSize * 3.5f, 0.0f), PopUI::Pink)) joinAzureRoom(r.code);
            }
            if (rooms.empty()) ImGui::TextDisabled("公開の部屋はまだありません");
        }
        const float gap = ImGui::GetStyle().ItemSpacing.x;                 // ボタンの間
        const float half = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;  // 1つの幅
        const bool busy = (st == RoomBrowser::State::Busy);
        if (busy) ImGui::BeginDisabled();
        if (PopUI::Button("公開の部屋を作る##newroom", ImVec2(half, 0.0f), PopUI::Lemon))
        {
            m_roomBrowser.Request(browseHost, browsePort, true);
            m_roomCreateAsked = true;
        }
        ImGui::SameLine();
        if (PopUI::Button("一覧を更新##refresh", ImVec2(half, 0.0f), PopUI::Lavender)) m_roomBrowser.Request(browseHost, browsePort, false);
        if (busy) ImGui::EndDisabled();
        // (パネルの幅で折り返す)
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        ImGui::TextWrapped("友達だけで遊ぶ時は、合言葉に好きな言葉(英数字7文字まで)を入れてつなぐと、一覧に出ない部屋ができます");
        ImGui::PopStyleColor();
    }
}

// 部屋をさがすサーバー: アドレスの欄に「.」か「:」が入っていれば(IP・ホスト名・「IP:ポート」)そのサーバー、
// それ以外(空・8文字の接続コードなど)ならAzureのサーバー。
// browseServer=部屋に入る時の接続先(アドレスの欄と同じ形)、browseHost・browsePort=一覧を問い合わせる先
void TitleScene::ResolveBrowseServer(std::string& browseServer, std::string& browseHost, int& browsePort) const
{
    browseServer = m_ipInputBuf;
    browseHost = kAzureHost;
    browsePort = kAzurePort;
    if (browseServer.find('.') != std::string::npos || browseServer.find(':') != std::string::npos)
    {
        const size_t colon = browseServer.rfind(':');
        browseHost = browseServer.substr(0, colon);
        if (colon != std::string::npos) browsePort = std::atoi(browseServer.substr(colon + 1).c_str());
        if (browsePort <= 0 || browsePort > 65535)
        {
            browsePort = kAzurePort;
            // 「host:」「1.2.3.4:abc」のようにポートが読めない時は、一覧を kAzurePort で聞くので、入る時の接続先も
            // 同じ「ホスト:kAzurePort」に作り直す(一覧を聞いた先と同じ所へ入るように)
            if (colon != std::string::npos) browseServer = browseHost + ":" + std::to_string(browsePort);
        }
    }
    else
    {
        browseServer = kAzureHost;
    }
}

// オプション・モデル選択はどちらの段階からも開ける(キャラの見た目・名前を先に決めてから「はじめる」でもOK)
// オプション・モデル選択・はじめ方・遊び方・ルールは1つだけ開く(押した物を開き、他は閉じる。開いている物を押すと閉じる)
void TitleScene::DrawTitleMenuButtons()
{
    ImGui::Spacing();
    if (PopUI::Button(m_optionsOpen ? "オプションを閉じる##opt" : "オプション##opt", ImVec2(-1, 0.0f), m_optionsOpen ? PopUI::Mint : PopUI::Lavender))
    {
        ToggleOnlyPanel(m_optionsOpen);
    }
    if (PopUI::Button(m_modelSelectOpen ? "モデル選択を閉じる##model" : "モデル選択##model", ImVec2(-1, 0.0f), m_modelSelectOpen ? PopUI::Mint : PopUI::Lavender))
    {
        ToggleOnlyPanel(m_modelSelectOpen);
    }
    // はじめ方・遊び方・ルールは横に3つ並べる。
    // はじめ方 = 始めるまでの手順、遊び方 = 操作の一覧(ロビーと同じ)、ルール = 勝ち方・ふっとび%などの決まり
    {
        const float gap = ImGui::GetStyle().ItemSpacing.x;                    // ボタンの間
        const float w3 = (ImGui::GetContentRegionAvail().x - gap * 2.0f) / 3.0f;  // 1つの幅
        if (PopUI::Button("はじめ方##start", ImVec2(w3, 0.0f), m_howToPlayOpen ? PopUI::Mint : PopUI::Lavender)) ToggleOnlyPanel(m_howToPlayOpen);
        ImGui::SameLine();
        if (PopUI::Button("遊び方##howto", ImVec2(w3, 0.0f), m_controlsOpen ? PopUI::Mint : PopUI::Lavender)) ToggleOnlyPanel(m_controlsOpen);
        ImGui::SameLine();
        if (PopUI::Button("ルール##rules", ImVec2(w3, 0.0f), m_rulesOpen ? PopUI::Mint : PopUI::Lavender)) ToggleOnlyPanel(m_rulesOpen);
    }
}

// 押したパネルだけを開く(ほかは閉じる)。開いているパネルを押した時は閉じる
void TitleScene::ToggleOnlyPanel(bool& which)
{
    const bool open = !which;  // 押した後に開いているか
    m_optionsOpen = m_modelSelectOpen = m_howToPlayOpen = m_controlsOpen = m_rulesOpen = false;
    which = open;
}

// オプションパネル(ニックネーム・陣営・視点の速さ・音量)。ロビーのオプション(GameScene)と同じ項目にしてあり、
// 接続前後どちらでも同じ操作感で設定できる。はじめ方も同じ場所(操作パネルの右隣、下寄せ)に出し、
// 遊び方・ルールは画面の真ん中に出す(どれも開いている時だけ)
void TitleScene::DrawOptionsPanel()
{
    {
        const float panelW = ImGui::GetFontSize() * 20.0f;  // 左下の操作パネルの幅
        HowToPlay::DrawTitleGuide(m_howToPlayOpen, ImVec2(24.0f + panelW + 14.0f, ImGui::GetIO().DisplaySize.y - 24.0f), ImVec2(0.0f, 1.0f));
        // 遊び方(操作の一覧)とルールは、ロビーと同じ物を画面の真ん中に出す
        HowToPlay::DrawLobbyGuide(m_controlsOpen, GameSession::GetMyTeam(), 1.1f, false);  // タイトルなので「練習で試せます」は出さない
        HowToPlay::DrawRules(m_rulesOpen);
    }
    if (!m_optionsOpen)
    {
        return;
    }

    if (!m_nicknameEditBufInitialized)
    {
        strncpy_s(m_nicknameEditBuf, GameSession::GetNickname().c_str(), sizeof(m_nicknameEditBuf) - 1);
        m_nicknameEditBufInitialized = true;
    }

    // 操作パネル(左下)のすぐ右隣、下寄せで置く。UIは左下エリアに集約する
    const float titlePanelW = ImGui::GetFontSize() * 20.0f;
    ImVec2 pos(24.0f + titlePanelW + 14.0f, ImGui::GetIO().DisplaySize.y - 24.0f);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.97f));

    ImGui::Begin("##TitleOptions", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);

    ImGui::Text("オプション");
    ImGui::Separator();

    ImGui::Text("ニックネーム");
    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::InputText("##nickname", m_nicknameEditBuf, sizeof(m_nicknameEditBuf),
        ImGuiInputTextFlags_EnterReturnsTrue))
    {
        GameSession::SetNickname(m_nicknameEditBuf);
    }
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        GameSession::SetNickname(m_nicknameEditBuf);
    }

    ImGui::Spacing();
    ImGui::Text("陣営");
    PlayerTeam currentTeam = GameSession::GetMyTeam();
    auto teamRadio = [&](const char* label, PlayerTeam value)
        {
            bool selected = (currentTeam == value);
            if (ImGui::RadioButton(label, selected))
            {
                GameSession::SetMyTeam(value);  // 接続前なのでPlayer実体はまだ無く、GameSessionだけ更新すればよい
            }
        };
    teamRadio("銃の陣営", PlayerTeam::Gun);
    ImGui::SameLine();
    teamRadio("盾の陣営", PlayerTeam::Shield);
    ImGui::SameLine();
    teamRadio("観戦", PlayerTeam::Neutral);

    // マウスの視点の速さ(ロビーの設定と同じもの)
    OptionsWidgets::DrawMouseLookSpeedSlider();

    // 音量(ロビーの設定と同じもの)
    ImGui::Spacing();
    SoundManager::DrawVolumeSliders();

    ImGui::Spacing();
    if (ImGui::Button("閉じる", ImVec2(120.0f, 0.0f)))
    {
        m_optionsOpen = false;
    }

    ImGui::End();
    ImGui::PopStyleColor();  // WindowBg
}

// モデル選択パネル(前へ・次へで見本を切り替え、「保存して閉じる」で GameSession に入れる)。見本は画面の右に映る。
// ロビーでも、ロビーのモデル選びで選び直せる
void TitleScene::DrawModelSelectPanel()
{
    if (!m_modelSelectOpen || m_modelCandidates.empty())
    {
        return;
    }

    // 操作パネル(左下)のすぐ右隣、下寄せ。プレビューモデルは画面右に映るので重ならない
    const float titlePanelW = ImGui::GetFontSize() * 20.0f;
    ImVec2 pos(24.0f + titlePanelW + 14.0f, ImGui::GetIO().DisplaySize.y - 24.0f);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.97f));

    ImGui::Begin("##TitleModelSelect", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);

    const int total = static_cast<int>(m_modelCandidates.size());
    if (m_modelSelectIndex < 0) m_modelSelectIndex = 0;
    if (m_modelSelectIndex >= total) m_modelSelectIndex = total - 1;
    const std::string& current = m_modelCandidates[m_modelSelectIndex];

    ImGui::Text("モデル選択");
    ImGui::Separator();

    if (ImGui::Button("<< 前へ", ImVec2(90.0f, 0.0f)))
    {
        m_modelSelectIndex = (m_modelSelectIndex - 1 + total) % total;
    }
    ImGui::SameLine();
    if (ImGui::Button("次へ >>", ImVec2(90.0f, 0.0f)))
    {
        m_modelSelectIndex = (m_modelSelectIndex + 1) % total;
    }
    ImGui::SameLine();
    ImGui::Text("(%d / %d)", m_modelSelectIndex + 1, total);
    ImGui::Text("%s", current.c_str());

#ifdef _DEBUG
    // 表示スケールの微調整(開発用。良い値はModelCatalog.cppのカテゴリ既定へ手で反映する)。
    // 遊ぶ人が自分のモデルだけ極端に小さく・大きくでき、自分の画面の見通しが良くなって有利になるので、
    // 配る物(Release)では出さない。当たり判定はモデルに関係なく全員同じ大きさ(ModelCatalog::BoundsForModel)
    float scale = ModelCatalog::ScaleForModel(current);
    if (ImGui::SliderFloat("大きさ(開発用)", &scale, 0.05f, 3.0f, "%.3f"))
    {
        ModelCatalog::SetRuntimeScaleOverride(current, scale);
    }
#endif

    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, PopUI::AccentV(0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, PopUI::AccentV(1));
    if (ImGui::Button("保存して閉じる", ImVec2(160.0f, 0.0f)))
    {
        GameSession::SetModelId(current);
        m_modelSelectOpen = false;
    }
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    if (ImGui::Button("キャンセル", ImVec2(120.0f, 0.0f)))
    {
        m_modelSelectOpen = false;
    }

    ImGui::End();
    ImGui::PopStyleColor();  // WindowBg
}

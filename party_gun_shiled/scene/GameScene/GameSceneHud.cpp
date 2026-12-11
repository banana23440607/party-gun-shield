// GameScene の試合・練習中の画面表示(HUD)を受け持つ: 通信パネル(F4)・画面の切り替えの幕・出来事の文字・
// 拠点のゲージと残り時間・左上の自分の板・右下の装備パネル・照準・盾のゲージ・弾数・武器の枠・復活のカウントダウンなど。
// 入口の関数(DrawNetPanel・DrawPhaseCover・DrawOutcomeBanner・DrawBaseHud・DrawStatsHud・DrawReticle・DrawStateHud)は
// GameScene::init() で DebugUI::RegisterHudFunction に登録し、DebugUI::Render() が毎フレーム呼ぶ(登録した順に描く=後に登録した物ほど手前)。
// ロビーの画面は GameSceneLobbyHud.cpp、名札は GameSceneNameTags.cpp、試合の流れの表示は GameSceneMatchHud.cpp
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// 「通信」パネル(F4で開閉。画面の右上)。サーバーとの往復時間・補間の遅れ・状態を送った数・擬似遅延と、
// 相手ごとの往復時間・ゆらぎ・ロス率を出す。ロビー・練習・試合のどこでも開ける。値はUpdateLatencyが1秒ごとに写した物
void GameScene::DrawNetPanel()
{
    if (!m_netPanelOpen)
    {
        return;
    }
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x - 20.0f, 110.0f), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGui::Begin("##NetPanel", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);

    ImGui::Text("通信");
    ImGui::SameLine();
    ImGui::TextDisabled("(F4で閉じる)");
    ImGui::Separator();
    if (!m_serverLatency.connected)
    {
        ImGui::TextDisabled("サーバーにつながっていない");
        ImGui::End();
        return;
    }
    ImGui::Text("サーバーとの往復  %u ms", m_serverLatency.rttMs);
    ImGui::SameLine();
    ImGui::TextDisabled("ゆらぎ %u ms  ロス %.1f%%", m_serverLatency.rttVarianceMs, m_serverLatency.lossPercent);
    // 補間の遅れ(届いた状態の遅れに合わせて、下限(F1。既定50ms)〜200msの間で自動で変わる)と、通り道(有線か Wi-Fi か。Wi-Fi なら電波の強さ)
    ImGui::Text("補間の遅れ  %.0f ms", m_network.GetInterpDelayMs());
    ImGui::SameLine();
    ImGui::TextDisabled("届く間隔の揺れ %.1f ms  %s", m_network.GetArrivalJitterMs(),
        m_netQuality.OnWifi() ? (m_netQuality.WifiSignal() >= 0 ? ("Wi-Fi 電波" + std::to_string(m_netQuality.WifiSignal()) + "%").c_str() : "Wi-Fi") : "有線");
    ImGui::Text("自分の状態  送った %d件/秒", m_statesSentPerSec);
    ImGui::SameLine();
    ImGui::TextDisabled("変化が無く省いた %d件/秒", m_statesSkippedPerSec);
    if (m_appliedLagDelayMs > 0 || m_appliedLagJitterMs > 0 || m_appliedLagLossPercent > 0.0f)  // 擬似遅延を掛けている時だけ、目立つ色で出す
    {
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "擬似遅延  片道 %d ms  ゆらぎ ±%d ms  ロス %.1f%%",
            m_appliedLagDelayMs, m_appliedLagJitterMs, m_appliedLagLossPercent);
    }

    // 相手ごとの表(名前が分からない相手は「ID 番号」で出す)
    if (ImGui::BeginTable("##netPeers", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingFixedFit))
    {
        ImGui::TableSetupColumn("相手");
        ImGui::TableSetupColumn("往復(直近)");
        ImGui::TableSetupColumn("平均(10秒)");
        ImGui::TableSetupColumn("ゆらぎ");
        ImGui::TableSetupColumn("ロス");
        ImGui::TableHeadersRow();
        const auto remote = m_network.GetLatestRawRemotePlayers(m_myPlayerId);
        for (const auto& l : m_peerLatencies)
        {
            const auto it = remote.find(l.playerId);
            std::string name = (it != remote.end()) ? ExtractNickname(it->second.nickname, sizeof(it->second.nickname)) : std::string();
            if (name.empty()) name = "ID " + std::to_string(l.playerId);
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(name.c_str());
            ImGui::TableNextColumn(); ImGui::Text("%.0f ms", l.lastRttMs);
            ImGui::TableNextColumn(); ImGui::Text("%.1f ms", l.avgRttMs);
            ImGui::TableNextColumn(); ImGui::Text("%.1f ms", l.jitterMs);
            ImGui::TableNextColumn(); ImGui::Text("%.0f%%", l.lossPercent);
        }
        ImGui::EndTable();
    }
    if (m_peerLatencies.empty())
    {
        ImGui::TextDisabled("(他の人がいると、相手との往復時間を測る)");
    }
    ImGui::TextDisabled("相手との往復はサーバーの中継込み。1秒ごとに測る");
    if (!m_latencyLog.Path().empty())
    {
        ImGui::TextDisabled("記録: %s", m_latencyLog.Path().c_str());
    }
    ImGui::End();
}

// フェーズ切替のカバー演出(画面全体を覆う幕)。フェードイン→(中間点でupdate()側が実際の切替を実行)→フェードアウト。
// ロビー↔試合は完全な黒(メリハリ)、ロビー↔練習は軽いフェード。パッと切り替わってショボく見えないための「間」。
// 幕が出ている間(m_coverTimer > 0)だけ描く
void GameScene::DrawPhaseCover()
{
    if (m_coverTimer <= 0.0f || m_coverDuration <= 0.0f)
    {
        return;
    }

    // 進行度 t: 0(始まり)→1(終わり)。前30%でフェードイン、中40%で全開、後30%でフェードアウト
    const float t = 1.0f - (m_coverTimer / m_coverDuration);
    float alpha01;
    if (t < 0.3f)       alpha01 = t / 0.3f;
    else if (t < 0.7f)  alpha01 = 1.0f;
    else                alpha01 = (1.0f - t) / 0.3f;

    const int maxAlpha = m_coverFullBlack ? 255 : 235;  // 一番濃い時の濃さ(軽いフェードは少しだけ後ろを透かす)
    const int a = static_cast<int>(maxAlpha * alpha01);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(
        ImVec2(0.0f, 0.0f),
        ImVec2(static_cast<float>(Application::GetWidth()), static_cast<float>(Application::GetHeight())),
        IM_COL32(0, 0, 0, a));

    // 完全な黒(ロビー↔試合)の時だけ、中央に大きく文字を出す。行き先で出し分ける
    if (m_coverFullBlack && alpha01 > 0.05f)
    {
        const char* text = (m_coverTargetPhase == GamePhase::Match) ? "START" : "LOBBY";
        float fontSize = ImGui::GetFontSize() * 4.0f;
        ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text);
        ImVec2 pos(
            Application::GetWidth() * 0.5f - textSize.x * 0.5f,
            Application::GetHeight() * 0.5f - textSize.y * 0.5f);
        // キャンディ色のロゴ風の文字(pos・textSize は、下の人数の札の高さを決めるのに使う)
        PopUI::Logo(drawList, DebugUI::GetDisplayFont(), fontSize * 1.2f, ImVec2(Application::GetWidth() * 0.5f, Application::GetHeight() * 0.5f),
            text, static_cast<float>(ImGui::GetTime()), alpha01);

        // 試合開始の暗転では、今回の陣営ごとの人数(=人数補正の元)と、人数で決まるマップの大きさを下に出す
        if (m_coverTargetPhase == GamePhase::Match)
        {
            char vs[64];
            const MapLayout::MapSize mapSize = MapLayout::SizeForPlayerCount(m_matchGunCount + m_matchShieldCount);
            snprintf(vs, sizeof(vs), "GUN %d  vs  SHIELD %d   /   %s", m_matchGunCount, m_matchShieldCount, MapLayout::Size(mapSize).tag);
            ImFont* displayFont = DebugUI::GetDisplayFont();
            const float vsSize = 30.0f;
            const ImVec2 vsTextSize = displayFont->CalcTextSizeA(vsSize, FLT_MAX, 0.0f, vs);
            PopUI::PillCentered(drawList, displayFont, vsSize, ImVec2(Application::GetWidth() * 0.5f, pos.y + textSize.y + 40.0f + vsTextSize.y * 0.5f),
                PopUI::Grape, PopUI::Cream, vs, alpha01);
        }
    }
    else if (!m_coverFullBlack && alpha01 > 0.3f)  // 軽いフェード(ロビー↔練習)では、幕が濃い間だけ「読み込み中...」
    {
        const char* text = "読み込み中...";
        float fontSize = ImGui::GetFontSize() * 1.5f;
        ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text);
        ImVec2 pos(
            Application::GetWidth() * 0.5f - textSize.x * 0.5f,
            Application::GetHeight() * 0.62f);
        drawList->AddText(ImGui::GetFont(), fontSize, pos, IM_COL32(230, 230, 230, static_cast<int>(255 * alpha01)), text);
    }
}

// 出来事の文字(パリィ・ガード・ヒット・撃破・決着など。ShowOutcomeBanner で決めた物)を画面の上の真ん中に大きく出すバナー。
// F1でのデバッグ表示切替に関係なく常に描画する(試合・練習共通。守った側も、何が起きたかが画面で分かるように)
void GameScene::DrawOutcomeBanner()
{
    if (!HudLayout::IsVisible(HudElement::OutcomeBanner) || IsResultScreen())
    {
        return;  // 結果画面の間は、結果画面が自分で大きな見出しを出す
    }

    // プレビュー中は、判定が起きていなくてもサンプル(パリィ!)を出して配置を確認できるようにする
    const bool preview = HudLayout::IsPreview() && m_outcomeBannerTimer <= 0.0f;
    if (!preview && (m_outcomeBannerTimer <= 0.0f || m_outcomeBannerText.empty()))
    {
        return;
    }
    const std::string& text = preview ? std::string("パリィ!") : m_outcomeBannerText;
    const float rgb[3] = {
        preview ? 0.3f : m_outcomeBannerColor[0],
        preview ? 1.0f : m_outcomeBannerColor[1],
        preview ? 0.4f : m_outcomeBannerColor[2] };

    const float scale = HudLayout::Scale(HudElement::OutcomeBanner);
    float fontSize = ImGui::GetFontSize() * 3.0f * scale * (preview ? 1.0f : m_outcomeBannerScale);  // m_outcomeBannerScale は決着の時だけ大きい
    float alpha = (preview || m_outcomeBannerTimer >= 0.3f) ? 1.0f : (m_outcomeBannerTimer / 0.3f);  // 消える直前だけフェードアウト

    ImVec2 center = HudLayout::Position(HudElement::OutcomeBanner);  // バナーの中心がこの位置に来る
    ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str());
    ImVec2 pos(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f);

    ImU32 color = IM_COL32(
        static_cast<int>(rgb[0] * 255),
        static_cast<int>(rgb[1] * 255),
        static_cast<int>(rgb[2] * 255),
        static_cast<int>(alpha * 255));
    ImU32 outline = IM_COL32(0, 0, 0, static_cast<int>(alpha * 200));

    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    // 背景テクスチャ(差し替え用。F1の「HUD」タブで指定)がある時は、判定の色を乗算した帯を文字の後ろに敷き、
    // 文字は白で重ねる。テクスチャが無い時は判定の色の文字だけを出す
    if (ImTextureID bannerTex = HudLayout::Texture(HudTexture::BannerBackground))
    {
        ImVec2 half(textSize.x * 0.5f + textSize.y * 0.9f, textSize.y * 0.85f);
        drawList->AddImage(bannerTex, ImVec2(center.x - half.x, center.y - half.y), ImVec2(center.x + half.x, center.y + half.y),
            ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), color);
        color = IM_COL32(255, 255, 255, static_cast<int>(alpha * 255));
    }

    // ステッカー風の文字(白とぶどう色の二重の縁取り)で、出た瞬間にぽよんと膨らむ
    // (縁取りはステッカー文字が自分で描くので、上で作った outline と左上の pos は使わない)
    (void)outline;
    (void)pos;
    const float age = static_cast<float>(ImGui::GetTime()) - m_outcomeBannerShownAt;  // 出てからの時間(実時間)
    const float pop = preview ? 1.0f : (0.6f + 0.4f * PopUI::Bounce(std::min(1.0f, age / 0.28f)));  // 0.28秒で 6割の大きさから弾んで等倍へ
    PopUI::StickerTextCentered(drawList, DebugUI::GetDisplayFont(), fontSize * pop, center, color, text.c_str(), alpha);
}

// 拠点の制圧ゲージと試合の残り時間を、画面の上の真ん中に常時表示する(F1でのデバッグ表示切替に関係なく常に見える)。
// 拠点の中にいる時は、その右に「制圧中 / 阻止中」の札も出す
void GameScene::DrawBaseHud()
{
    if (!HudLayout::IsVisible(HudElement::BaseGauge) || IsResultScreen())
    {
        return;  // 結果画面の間は出さない
    }
    if (!m_matchStarted && !(HudLayout::IsPreview() && m_phase != GamePhase::LobbyMenu))
    {
        return;  // ロビー待機中はまだ試合クロックが動いていないので出さない(プレビュー中は練習でも出す)
    }

    const float scale = HudLayout::Scale(HudElement::BaseGauge);
    // (並びの位置はBaseHudGeometry()で決める)
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* displayFont = DebugUI::GetDisplayFont() ? DebugUI::GetDisplayFont() : ImGui::GetFont();  // 英数字の太い字
    ImFont* jp = ImGui::GetFont();                                                                    // 日本語の字
    const float hudTime = static_cast<float>(ImGui::GetTime());
    const bool live = m_matchStarted && !m_matchOver;  // 試合が動いている間(明滅などの急かす演出はこの間だけ)

    const int minutes = static_cast<int>(m_matchTimeRemaining) / 60;
    const int seconds = static_cast<int>(m_matchTimeRemaining) % 60;
    char timeText[16];
    snprintf(timeText, sizeof(timeText), "%d:%02d", minutes, seconds);
    char pctText[16];
    snprintf(pctText, sizeof(pctText), "%.0f%%", m_baseCaptureProgress);

    // 大きさと並び: 左に包み紙の付いた飴の時計、右に積み木の板(拠点のゲージ)。
    // 飴の右の包み紙だけ板の左のふちに少しかけ、全体を画面の真ん中にそろえる
    const BaseHudLayout L = BaseHudGeometry();
    const ImVec2 card0 = L.card0;
    const ImVec2 card1 = L.card1;
    const ImU32 baseBoard = PopUI::BoardColor(PopUI::Lemon);  // 板の色(レモンのパステル)
    PopUI::ToyBlock(drawList, card0, card1, baseBoard, scale);  // 厚みのある積み木の板

    // 中身: 「拠点」の札 → ゲージ → %
    const float midY = L.midY;
    const float labelSize = 20.0f * scale;
    const ImVec2 labelTs = jp->CalcTextSizeA(labelSize, FLT_MAX, 0.0f, "拠点");
    const float innerLeft = card0.x + std::max(0.0f, L.wrapOverlap) + 16.0f * scale;  // 飴の包み紙のかかる分を空ける
    PopUI::CuteText(drawList, jp, labelSize, ImVec2(innerLeft, midY - labelTs.y * 0.5f), PopUI::Ink, "拠点");
    const float pctSize = 22.0f * scale;
    const ImVec2 pctTs = displayFont->CalcTextSizeA(pctSize, FLT_MAX, 0.0f, "100%");  // 一番長い時の幅を空けておく
    const float gaugeX0 = innerLeft + labelTs.x + 10.0f * scale;
    const float gaugeX1 = card1.x - pctTs.x - 16.0f * scale;
    // 制圧75%からはゲージをレモン色とコーラルで明滅させる(90%からは速く)
    ImU32 gaugeColor = PopUI::Lemon;
    if (live && m_baseCaptureProgress >= 75.0f)
    {
        const float speed = (m_baseCaptureProgress >= 90.0f) ? 14.0f : 7.0f;
        gaugeColor = PopUI::Mix(PopUI::Lemon, PopUI::Coral, 0.5f + 0.5f * std::sin(hudTime * speed));
    }
    const float gaugeH = 22.0f * scale;
    const float ratio = std::clamp(m_baseCaptureProgress / 100.0f, 0.0f, 1.0f);
    // (ゲージの中身は、レモンの板の上で見えるよう、ピーチ(銃の陣営の色=取られている分)にする。明滅している間は明滅の色)
    PopUI::ToyGauge(drawList, ImVec2(gaugeX0, midY - gaugeH * 0.5f), ImVec2(gaugeX1 - gaugeX0, gaugeH), ratio,
        (gaugeColor == PopUI::Lemon) ? PopUI::Peach : gaugeColor, baseBoard, scale, 10);
    // (ゲージの先に旗の印は付けない。ゲージにかぶって見えるため。進み具合はゲージと%で見せる)
    const ImVec2 shownPctTs = displayFont->CalcTextSizeA(pctSize, FLT_MAX, 0.0f, pctText);
    PopUI::CuteText(drawList, displayFont, pctSize, ImVec2(card1.x - 12.0f * scale - shownPctTs.x, midY - shownPctTs.y * 0.5f),
        (live && m_baseCaptureProgress >= 75.0f) ? PopUI::Coral : PopUI::Ink, pctText);

    // 時計: 包み紙の付いたうずまきの飴。
    // 残り30秒からはコーラルとピンクで明滅し、左右にぷるぷる傾く
    const bool hurry = live && m_matchTimeRemaining <= 30.0f;
    const float tilt = hurry ? std::sin(hudTime * 18.0f) * 0.12f : std::sin(hudTime * 1.6f) * 0.04f;  // 傾き(ラジアン。普段もゆっくり揺れる)
    const ImU32 candyColor = hurry ? PopUI::Mix(PopUI::Coral, PopUI::Pink, 0.5f + 0.5f * std::sin(hudTime * 8.0f)) : PopUI::Pink;
    PopUI::Candy(drawList, L.candyCenter, L.candyR, L.wrapLen, candyColor, PopUI::Lemon, scale, tilt, hudTime);
    const float timeSize = 22.0f * scale;
    const ImVec2 timeTs = displayFont->CalcTextSizeA(timeSize, FLT_MAX, 0.0f, timeText);
    // 時間の数字は、飴の真ん中の白い丸の上に(うずまきの上でも読めるように)
    drawList->AddCircleFilled(L.candyCenter, L.candyR * 0.64f, PopUI::WithAlpha(PopUI::Lighten(candyColor, 0.55f), 0.9f), 32);  // ふちのやわらかい輪(濃い線のふちより、飴になじむ)
    drawList->AddCircleFilled(L.candyCenter, L.candyR * 0.56f, PopUI::WithAlpha(PopUI::Cream, 0.97f), 32);
    PopUI::CuteText(drawList, displayFont, timeSize, ImVec2(L.candyCenter.x - timeTs.x * 0.5f, L.candyCenter.y - timeTs.y * 0.5f),
        hurry ? PopUI::Coral : PopUI::Ink, timeText);

    // 拠点の中にいる時の「制圧中 / 阻止中」の札(拠点のゲージの右隣。ゲージと一緒に見られるように)
    const char* zoneText = nullptr;  // 出す文字(出さない時はnullptr)
    ImU32 zoneColor = PopUI::Lavender;
    if (ZoneStatusLabel(zoneText, zoneColor) && HudLayout::IsVisible(HudElement::ZoneStatus))
    {
        const float fs = 20.0f * scale;  // 文字の大きさ
        const ImVec2 zts = jp->CalcTextSizeA(fs, FLT_MAX, 0.0f, zoneText);
        const float bob = std::sin(hudTime * 4.0f) * 2.0f * scale;  // ゆっくり上下に揺らして、気付きやすく
        const ImVec2 z0(card1.x + 18.0f * scale, midY - zts.y * 0.5f - 9.0f * scale + bob);
        const ImVec2 z1(z0.x + zts.x + 28.0f * scale, midY + zts.y * 0.5f + 5.0f * scale + bob);
        PopUI::ToyBlock(drawList, z0, z1, PopUI::BoardColor(zoneColor), scale * 0.7f);
        PopUI::CuteText(drawList, jp, fs, ImVec2(z0.x + 14.0f * scale, (z0.y + z1.y) * 0.5f - zts.y * 0.5f), PopUI::Darken(zoneColor, 0.45f), zoneText);
    }
}

// 自分のふっとび%(左上)と、ダッシュ・突進の装備パネル(右下)を常時表示する(F1でのデバッグ表示切替に関係なく常に見える)。
// 観戦の人は自分のキャラ(%・ダッシュ)を持たないので出さない
void GameScene::DrawStatsHud()
{
    if (m_player->GetTeam() == PlayerTeam::Neutral || IsResultScreen())
    {
        return;  // 観戦の人と、結果画面の間は出さない
    }
    if (m_phase == GamePhase::LobbyMenu)
    {
        return;  // ロビーメニューはメニュー画面なので、%・ダッシュゲージは出さない(練習・試合中のみ)
    }

    if (HudLayout::IsVisible(HudElement::SelfBoard)) DrawKnockPctBoard();  // 左上: 自分の板(名前・ふっとび%)。板の左上が基準点
    if (HudLayout::IsVisible(HudElement::DashGauge)) DrawDashPanel();   // 右下: 装備パネル(ダッシュ・突進のボタン)。ゲージの右下の角が基準点
}

// 左上の自分の板: 名前・「ふっとび」・%の数字(%が増えた瞬間はぽよんと跳ねる)。板の色は陣営のパステル。
// 危なさは数字の色(0%のミント → 150%のコーラル)と跳ね方で伝える
void GameScene::DrawKnockPctBoard()
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* displayFont = DebugUI::GetDisplayFont();  // Kenney Future(欧文専用の太いフォント)。英数字だけの箇所に使う
    const float s = HudLayout::Scale(HudElement::SelfBoard);
    const ImVec2 origin = HudLayout::Position(HudElement::SelfBoard);
    bool isShieldTeam = (m_player->GetTeam() == PlayerTeam::Shield);
    const ImU32 teamColor = isShieldTeam ? PopUI::Sky : PopUI::Peach;  // 陣営の色(盾=空色、銃=ピーチ色)

    const float pct = m_player->GetKnockPct();
    const float heat = std::clamp(pct / 150.0f, 0.0f, 1.0f);  // 0=ミント(安全), 1=コーラル(危ない)
    const ImU32 pctCol = PopUI::HeatColor(heat);
    const float since = m_player->GetSinceLastKnock();  // 最後にふっとび%を増やされてからの秒
    const float pop = (since < 0.35f) ? (1.0f + 0.3f * (1.0f - PopUI::Bounce(since / 0.35f))) : 1.0f;  // 増えた直後に1.3倍になって、0.35秒で戻る
    const float now = static_cast<float>(ImGui::GetTime());
    ImFont* jp = ImGui::GetFont();  // 日本語の文字

    char pctLabel[16];
    snprintf(pctLabel, sizeof(pctLabel), "%.0f%%", pct);
    // 板の一番上に自分の名前を出す(今どの名前で遊んでいるかが試合中にも分かるように)
    const std::string& myName = GameSession::GetNickname();                 // 自分の名前
    const char* nameText = myName.empty() ? "(名無し)" : myName.c_str();    // 板に出す名前
    const float nameSize = 20.0f * s;                                      // 名前の大きさ
    const float numSize = 46.0f * s;                                       // %の数字の大きさ(跳ねる前)
    const float labelSize = 17.0f * s;                                     // 「ふっとび」の大きさ
    const ImVec2 numTs = displayFont->CalcTextSizeA(numSize, FLT_MAX, 0.0f, "500%");  // 一番長い時の幅でカードの幅を決める(数字で幅が変わらないように)
    const ImVec2 nameTs = jp->CalcTextSizeA(nameSize, FLT_MAX, 0.0f, nameText);       // 名前の幅(長い名前なら板を広げる)
    const float nameRow = 22.0f * s;                                       // 名前の段の高さ
    const ImVec2 card0(origin.x + 6.0f * s, origin.y + 14.0f * s);          // 板の左上
    const ImVec2 card1(card0.x + std::max(numTs.x, nameTs.x) + 36.0f * s, card0.y + 66.0f * s + nameRow);  // 板の右下
    const float textX = card0.x + 18.0f * s;                               // 文字の左端
    PopUI::ToyBlock(drawList, card0, card1, PopUI::BoardColor(teamColor), s);  // 陣営のパステルの積み木の板

    // 名前、「ふっとび」、%の数字
    PopUI::CuteText(drawList, jp, nameSize, ImVec2(textX, card0.y + 6.0f * s), PopUI::Ink, nameText);
    PopUI::CuteText(drawList, jp, labelSize, ImVec2(textX, card0.y + 6.0f * s + nameRow), PopUI::Ink, "ふっとび");
    const float shownSize = numSize * pop;
    const ImVec2 shownTs = displayFont->CalcTextSizeA(shownSize, FLT_MAX, 0.0f, pctLabel);
    PopUI::StickerText(drawList, displayFont, shownSize, ImVec2(textX, card1.y - shownTs.y - 2.0f * s), pctCol, pctLabel);

    // カードの右上の角で、キラキラがまたたく(2つ。速さと時をずらし、sin が負の間は消えている)
    for (int k = 0; k < 2; k++)
    {
        const float tw = std::max(0.0f, std::sin(now * (2.2f + k * 0.7f) + k * 2.0f));
        PopUI::Sparkle(drawList, ImVec2(card1.x - (6.0f + 14.0f * k) * s, card0.y - (2.0f - 10.0f * k) * s), (9.0f - 3.0f * k) * s * tw,
            PopUI::WithAlpha(k == 0 ? PopUI::Lemon : PopUI::White, tw));
    }
}

// 右下の装備パネル: 板・ダッシュのゲージと、盾を持っている時は突進のボタン
void GameScene::DrawDashPanel()
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* displayFont = DebugUI::GetDisplayFont();  // Kenney Future(欧文専用の太いフォント)。英数字だけの箇所に使う
    const EquipRows rows = EquipLayout();  // 右下の装備パネルの段
    const float s = rows.s;
    const ImVec2 corner = rows.corner;
    float dashRatio = m_player->GetDashChargeRatio();  // ダッシュの残り(0〜1)

    // 装備パネルの板: ダッシュと、今持っている武器の状態(弾数・盾の耐久。描くのは状態HUDの方)をまとめて囲む。
    // マップの積み木と同じ「厚みのある水玉の積み木の板」。色は EquipBoardColor が決める
    const ImU32 board = EquipBoardColor();  // 板の色
    ImVec2 panel0, panel1;  // 装備パネルの左上・右下
    EquipPanelBounds(rows, panel0, panel1);
    PopUI::ToyBlock(drawList, panel0, panel1, board, s);

    const float kDashBarWidth = rows.width;
    const float kDashBarHeight = 24.0f * s;
    float dashFontSize = 22.0f * s;
    ImVec2 dashBarPos(corner.x - kDashBarWidth, corner.y - kDashBarHeight);

    // 名前は日本語の「ダッシュ」(英語の小さい札は事務的に見えるため)。ゲージの右上にそろえて置き、残りはゲージで見せる
    const char* dashLabel = "ダッシュ";
    ImVec2 dashLabelSize = displayFont->CalcTextSizeA(dashFontSize, FLT_MAX, 0.0f, dashLabel);
    ImVec2 dashLabelPos(dashBarPos.x + kDashBarWidth - dashLabelSize.x, dashBarPos.y - dashFontSize - 7.0f * s);
    PopUI::CuteText(drawList, displayFont, dashFontSize, dashLabelPos, PopUI::Ink, dashLabel);

    // 板に彫ったキャンディのしまのゲージ(溝は板の色を濃くした色。暗い紫の溝だとマップから浮いていた)
    PopUI::ToyGauge(drawList, dashBarPos, ImVec2(kDashBarWidth, kDashBarHeight), dashRatio, PopUI::Lemon, board, s, 8);

    m_tackleReadyFlash = std::max(0.0f, m_tackleReadyFlash - ImGui::GetIO().DeltaTime);  // 突進が使えるようになった時の白い光の残り(秒)
    // 突進のボタンは盾を持っている時だけ出す(銃に持ち替えている間は突進できないため。F1のプレビュー中は配置を見るため出す)
    if (m_player->CanTackle() && (m_player->IsHoldingShield() || HudLayout::IsPreview())) DrawTackleButton(rows);
}

// 装備パネル(右下の板)の左上(p0)と右下(p1)をピクセルで返す。
// 板を描く所と、突進のボタンをパネルの縦の真ん中に置く所で同じ値を使う(別々に書くと、ずれてしまうため)
void GameScene::EquipPanelBounds(const EquipRows& rows, ImVec2& p0, ImVec2& p1) const
{
    const float s = rows.s;
    p0 = ImVec2(rows.corner.x - rows.width - 14.0f * s, rows.resTop - 12.0f * s);
    p1 = ImVec2(rows.corner.x + 12.0f * s, rows.corner.y + 8.0f * s);
}

// 突進のボタン(突進を使える陣営だけ。DrawDashPanel から呼ばれる)。装備パネルの左のふちに半分かかる丸いボタン(突進はダッシュの残りも使うので、並べて見られるように)。
// クールタイム中は、アイコンに暗幕をかけて時計回りに晴らしていき、真ん中に残り秒数を出す(よくあるゲームの技のアイコンと同じ見せ方)。
// ダッシュの残りが足りない時はオレンジ、盾が壊れている時は赤っぽくして、理由を丸の上に書く。使えるようになった瞬間は白く光る
void GameScene::DrawTackleButton(const EquipRows& rows)
{
    const float s = rows.s;                           // 画面の大きさに合わせる倍率
    ImFont* displayFont = DebugUI::GetDisplayFont();  // 残り秒数の数字
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    // (上の飴の時計と同じく、パネルの左のふちにかかる丸いボタンにする。パネルから離れて浮いていると、何のボタンか結び付きにくいため)
    const float size = 76.0f * s;                      // 丸の直径
    const float round = size * 0.5f;                   // 丸み(まん丸)
    ImVec2 panel0, panel1;  // 装備パネルの左上・右下(板を描く所と同じ値)
    EquipPanelBounds(rows, panel0, panel1);
    const float panelLeft = panel0.x;                           // 装備パネルの左端
    const float panelMidY = (panel0.y + panel1.y) * 0.5f;       // 装備パネルの縦の真ん中
    const ImVec2 c(panelLeft - size * 0.38f, panelMidY);  // パネルの左のふちに少しかける(中のゲージにはかからない)
    const ImVec2 p0(c.x - size * 0.5f, c.y - size * 0.5f);
    const ImVec2 p1(c.x + size * 0.5f, c.y + size * 0.5f);
    const Player::TackleState state = m_player->GetTackleState();  // 出せる / 待ち時間 / ダッシュ不足 / 盾が壊れている
    const bool ready = (state == Player::TackleState::Ready);

    // 下地と縁(出せる時は盾の陣営の青、出せない時は暗い色。縁の色は出せない理由: ダッシュ不足=オレンジ、盾が壊れている=赤)
    const ImU32 base = ready ? PopUI::Sky : PopUI::Darken(PopUI::Sky, 0.3f);  // 出せない間も水色のまま少し暗く(暗幕が晴れた所が水色に見え、溜まり具合が分かる)
    const ImU32 rim = (state == Player::TackleState::Stamina) ? IM_COL32(255, 150, 60, 255)
        : (state == Player::TackleState::ShieldBroken) ? IM_COL32(230, 80, 70, 255)
        : ready ? IM_COL32(170, 215, 255, 255) : IM_COL32(110, 130, 160, 255);
    // 丸いボタン: 影・濃いふち・白いふち・水色の地(時計と同じ作り)
    dl->AddCircleFilled(ImVec2(c.x, c.y + 4.0f * s), round + 5.0f * s, PopUI::WithAlpha(PopUI::Ink, 0.3f), 40);
    dl->AddCircleFilled(c, round + 5.0f * s, PopUI::Ink, 40);
    dl->AddCircleFilled(c, round + 2.0f * s, PopUI::White, 40);
    dl->AddCircleFilled(c, round - 2.0f * s, base, 40);
    dl->AddCircleFilled(ImVec2(c.x - round * 0.35f, c.y - round * 0.45f), round * 0.2f, PopUI::WithAlpha(PopUI::White, 0.45f), 16);  // 艶

    // 絵: 盾(ほかのアイコンと同じステッカー風)と、その後ろの勢いの線(盾を構えて突っ込む姿)
    const ImU32 ink = ready ? IM_COL32(255, 255, 255, 255) : IM_COL32(200, 215, 235, 255);  // 勢いの線の色
    for (int i = 0; i < 3; i++)  // 勢いの線を3本(真ん中だけ長く)。濃い色の太い線の上に、細い線を重ねて縁取りにする
    {
        const float y = c.y + (static_cast<float>(i) - 1.0f) * size * 0.15f;
        const float len = size * (i == 1 ? 0.22f : 0.15f);
        dl->AddLine(ImVec2(c.x - size * 0.08f - len, y), ImVec2(c.x - size * 0.08f, y), PopUI::Ink, 5.0f * s);
        dl->AddLine(ImVec2(c.x - size * 0.08f - len, y), ImVec2(c.x - size * 0.08f, y), ink, 2.5f * s);
    }
    PopUI::IconShield(dl, ImVec2(c.x + size * 0.12f, c.y), size * 0.40f, ready ? PopUI::Sky : PopUI::Darken(PopUI::Sky, 0.2f));

    // 暗幕: まだ溜まっていない分を、12時から時計回りに晴れていく扇形で覆う(ダッシュ不足の時は、足りない分をオレンジで覆う)
    DrawTackleVeil(dl, c, round, s, state);
    if (!ready) dl->AddCircle(c, round, rim, 40, 4.0f * s);  // 出せない理由の色のふち

    // 真ん中の残り秒数(クールタイム中だけ)
    if (state == Player::TackleState::Cooldown)
    {
        char sec[16];
        snprintf(sec, sizeof(sec), "%.1f", m_player->GetTackleCooldownRemaining());
        const float fs = 22.0f * s;
        const ImVec2 ts = displayFont->CalcTextSizeA(fs, FLT_MAX, 0.0f, sec);
        PopUI::Text(dl, displayFont, fs, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), IM_COL32(255, 255, 255, 255), sec);
    }

    // 使えるようになった瞬間、アイコンを白く光らせる(光は0.35秒で消え、輪は外へ広がる)
    if (m_tackleReadyFlash > 0.0f)
    {
        const float k = m_tackleReadyFlash / 0.35f;  // 光の強さ(1→0)
        dl->AddCircleFilled(c, round, IM_COL32(255, 255, 255, static_cast<int>(170.0f * k)), 40);
        dl->AddCircle(c, round + 8.0f * s * (1.0f - k),
            IM_COL32(255, 255, 255, static_cast<int>(220.0f * k)), 40, 3.0f * s);
    }

    DrawTackleLabels(dl, c, p0, p1, s, state, rim);  // 押すボタンの名前(丸の下)と、出せない理由(丸の上)
}

// 突進のボタンの暗幕: まだ溜まっていない分を、12時から時計回りに晴れていく扇形で覆う(ダッシュ不足はオレンジ、盾が壊れている時は赤)。
// c=丸の中心、round=丸の半径(ピクセル)、state=突進の状態
void GameScene::DrawTackleVeil(ImDrawList* dl, ImVec2 c, float round, float s, Player::TackleState state)
{
    float ratio = 1.0f;                    // 晴れている割合(0〜1。1なら暗幕を描かない)
    ImU32 veil = IM_COL32(0, 0, 0, 150);   // 暗幕の色
    if (state == Player::TackleState::Cooldown) ratio = m_player->GetTackleReadyRatio();
    else if (state == Player::TackleState::Stamina)
    {
        // ダッシュの残り(秒)が、突進に要る分(秒)のどれだけまで溜まったか
        ratio = std::clamp(m_player->GetDashChargeRatio() * BalanceConfig::dashMaxDuration / std::max(0.01f, BalanceConfig::tackleDashCost), 0.0f, 1.0f);
        veil = IM_COL32(120, 50, 0, 150);
    }
    else if (state == Player::TackleState::ShieldBroken) { ratio = 0.0f; veil = IM_COL32(90, 0, 0, 150); }
    if (ratio < 1.0f)
    {
        // (丸いボタンの中だけを覆う扇)
        const float r = round - 2.0f * s;  // 丸いボタンの地の半径
        const float a0 = -DirectX::XM_PIDIV2 + DirectX::XM_2PI * ratio;  // 晴れた所の端
        const float a1 = -DirectX::XM_PIDIV2 + DirectX::XM_2PI;          // 12時
        const int steps = std::max(2, static_cast<int>(48.0f * (1.0f - ratio)));  // 扇を細い三角に分ける数(1周48分割)
        for (int i = 0; i < steps; i++)
        {
            const float t0 = a0 + (a1 - a0) * static_cast<float>(i) / static_cast<float>(steps);
            const float t1 = a0 + (a1 - a0) * static_cast<float>(i + 1) / static_cast<float>(steps);
            dl->AddTriangleFilled(c, ImVec2(c.x + std::cos(t0) * r, c.y + std::sin(t0) * r), ImVec2(c.x + std::cos(t1) * r, c.y + std::sin(t1) * r), veil);
        }

    }
}

// 突進のボタンの札: 押すボタンの名前(丸の下)と、出せない理由(丸の上。ダッシュ不足・盾が壊れている)
void GameScene::DrawTackleLabels(ImDrawList* dl, ImVec2 c, ImVec2 p0, ImVec2 p1, float s, Player::TackleState state, ImU32 rim)
{
    ImFont* jp = ImGui::GetFont();  // 日本語の文字(ボタンの名前・理由)
    // 押すボタンの名前(丸の下に小さな札で)
    {
        const char* key = CInputManager::GetInstance().IsPadLastUsed() ? "LT" : "右クリック";  // 最後に触ったのがパッドならパッドのボタン
        const float fs = 16.0f * s;
        const ImVec2 ts = jp->CalcTextSizeA(fs, FLT_MAX, 0.0f, key);
        PopUI::PillCentered(dl, jp, fs, ImVec2(c.x, p1.y + ts.y * 0.5f + 6.0f * s), PopUI::Grape, PopUI::Cream, key);  // 押すボタンの札(丸の下)
    }

    // 出せない理由(ダッシュ不足・盾が壊れている)は、丸の上に書く
    const char* reason = (state == Player::TackleState::Stamina) ? "ダッシュ不足"
        : (state == Player::TackleState::ShieldBroken) ? "盾が壊れている" : nullptr;
    if (reason)
    {
        const float fs = 15.0f * s;
        const ImVec2 ts = jp->CalcTextSizeA(fs, FLT_MAX, 0.0f, reason);
        const ImVec2 pos(c.x - ts.x * 0.5f, p0.y - ts.y - 8.0f * s);  // 丸の上
        PopUI::Text(dl, jp, fs, pos, rim, reason);
    }
}

// 銃を持って生きている間、画面の真ん中にレティクル(照準)を表示する(F1でデバッグ表示を隠しても消えないHUD扱い)。
// 「十字 → 溜め撃ちの輪 → 曲射の落ちる所」の順に描く(部品はこの下に同じ順で並ぶ)
void GameScene::DrawReticle()
{
    // 構えなくても撃てるので、銃を持っている間はいつも照準を出す
    if (m_player->GetTeam() == PlayerTeam::Neutral || !m_player->IsHoldingGun() || !m_player->IsAlive()
        || (m_phase != GamePhase::Match && m_phase != GamePhase::Practice) || !HudLayout::IsVisible(HudElement::Reticle)
        || IsBoardOpen())
    {
        return;  // 結果画面の間と、Tabの戦績の表を出している間も照準は出さない
    }

    // 弾は画面中央へ向けて飛ぶので、位置は動かせず大きさだけ調整できる
    const float s = HudLayout::Scale(HudElement::Reticle);
    ImVec2 center(Application::GetWidth() * 0.5f, Application::GetHeight() * 0.5f);
    ImDrawList* drawList = ImGui::GetForegroundDrawList();  // 最前面に描画(ゲーム世界より手前、ImGuiウィンドウより奥)
    DrawReticleCross(drawList, center, s);  // 丸い粒の十字と、真ん中のピンクの点
    if (m_player->IsCharging())
    {
        DrawChargeRing(drawList, center, s);  // 溜め撃ち: 溜めている間は照準の周りに輪を描き足す
    }
    if (m_player->IsArcMode())
    {
        DrawArcPreview(drawList, s);          // 曲射: 今撃ったら弾がどう飛んで、どこに落ちるか
    }
}

// 照準の十字: 丸い粒4つと真ん中の点。発射の反動が残っている間は、中心の空きを少し広げて跳ね上がりを見せる。
// 粒には濃いぶどう色のふちを付ける(マップの輪郭線と同じふちで、明るい所でも暗い所でも見えるように)
void GameScene::DrawReticleCross(ImDrawList* drawList, ImVec2 center, float s)
{
    // 反動の残り(今の跳ね上がり ÷ 1発の跳ね上がり。2発分で頭打ち)
    const float recoilSpread = (m_recoilDeg > 0.0f) ? std::min(m_recoilKick / DirectX::XMConvertToRadians(m_recoilDeg), 2.0f) : 0.0f;
    const float kGap = 7.0f * s * (1.0f + 0.6f * recoilSpread);  // 中心の空き(照準の中心を隠さないため)
    const float kLineLen = 10.0f * s;   // 粒の長さ
    const float kThickness = 4.5f * s;  // 粒の太さ
    auto pill = [&](ImVec2 a, ImVec2 b)  // aからbへの丸い粒(ふち付き)
        {
            const float o = 2.0f * s;  // ふちの太さ
            const ImVec2 mn(std::min(a.x, b.x) - kThickness * 0.5f, std::min(a.y, b.y) - kThickness * 0.5f);
            const ImVec2 mx(std::max(a.x, b.x) + kThickness * 0.5f, std::max(a.y, b.y) + kThickness * 0.5f);
            drawList->AddRectFilled(ImVec2(mn.x - o, mn.y - o), ImVec2(mx.x + o, mx.y + o), PopUI::WithAlpha(PopUI::Ink, 0.85f), kThickness);
            drawList->AddRectFilled(mn, mx, PopUI::Cream, kThickness * 0.5f);
        };
    pill(ImVec2(center.x - kGap - kLineLen, center.y), ImVec2(center.x - kGap, center.y));
    pill(ImVec2(center.x + kGap, center.y), ImVec2(center.x + kGap + kLineLen, center.y));
    pill(ImVec2(center.x, center.y - kGap - kLineLen), ImVec2(center.x, center.y - kGap));
    pill(ImVec2(center.x, center.y + kGap), ImVec2(center.x, center.y + kGap + kLineLen));
    drawList->AddCircleFilled(center, 4.0f * s, PopUI::Ink, 16);   // 真ん中の点(ふち)
    drawList->AddCircleFilled(center, 2.4f * s, PopUI::Pink, 16);  // 真ん中の点(ピンク)
}

// 溜め撃ち: 溜めている間は照準の周りに輪を12時から時計回りに描き足していき、溜めきったら明滅させる(離せば撃てる合図)
void GameScene::DrawChargeRing(ImDrawList* drawList, ImVec2 center, float s)
{
    const float ratio = m_player->GetChargeRatio();  // 溜まり具合(0〜1)
    const float radius = 22.0f * s;
    const bool full = (ratio >= 1.0f);
    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 14.0f);
    const ImU32 ringColor = full ? IM_COL32(255, 235, 120, static_cast<int>(170 + 85 * pulse)) : IM_COL32(255, 200, 90, 230);
    drawList->AddCircle(center, radius, IM_COL32(0, 0, 0, 120), 40, 5.0f * s);
    drawList->PathArcTo(center, radius, -DirectX::XM_PIDIV2, -DirectX::XM_PIDIV2 + DirectX::XM_2PI * ratio, 40);
    drawList->PathStroke(ringColor, ImDrawFlags_None, 3.5f * s);
    if (full)
    {
        drawList->AddCircle(center, radius + 6.0f * s * pulse, (ringColor & ~IM_COL32_A_MASK) | (90u << IM_COL32_A_SHIFT), 40, 2.0f * s);
    }
}

// 曲射: 今撃ったら弾がどう飛んで、どこに落ちるかを点線と丸で見せる(山なりに飛ぶ弾は、照準の先へは飛ばないため)。
// 銃口の位置と最初の速さから、1/30秒ずつ重力を足して弾の通り道を予測し、壁か床に当たった所を落ちる所にする
void GameScene::DrawArcPreview(ImDrawList* drawList, float s)
{
    const Matrix4x4 viewProj = m_camera.GetViewMatrix() * m_camera.GetProjMatrix();
    const float W = ImGui::GetIO().DisplaySize.x;
    const float H = ImGui::GetIO().DisplaySize.y;
    // ワールドの位置を画面の位置(ピクセル)へ写す。カメラの後ろなら false
    auto toScreen = [&](const Vector3& p, ImVec2& out) -> bool
        {
            const Vector4 clip = Vector4::Transform(Vector4(p.x, p.y, p.z, 1.0f), viewProj);
            if (clip.w <= 0.05f) return false;  // カメラの後ろ
            out = ImVec2((clip.x / clip.w * 0.5f + 0.5f) * W, (0.5f - clip.y / clip.w * 0.5f) * H);
            return true;
        };

    Vector3 pos;      // 弾の位置(予測)
    Vector3 forward;  // 狙った向き
    ComputeMuzzle(pos, forward);
    Vector3 vel = InitialBulletVelocity(static_cast<int>(Player::ShotKind::Arc), forward);
    const float dt = 1.0f / 30.0f;  // 予測を刻む時間(秒)
    const ImU32 dotColor = IM_COL32(255, 210, 120, 200);
    bool landed = false;
    for (int i = 0; i < 120 && !landed; i++)  // 4秒先まで
    {
        Vector3 next = pos + vel * dt;
        vel.y -= BalanceConfig::arcGravity * dt;
        // 壁・床に当たったら、そこが落下点(壁なら当たった割合の所、床なら高さ0をまたいだ所)
        const float t = MapLayout::FirstHitFraction(pos, next, 0.0f);
        if (t < 1.0f || next.y <= 0.0f)
        {
            if (next.y <= 0.0f && t >= 1.0f && next.y != pos.y)
            {
                const float k = pos.y / (pos.y - next.y);  // 床(高さ0)をまたいだ所
                next = pos + (next - pos) * k;
            }
            else
            {
                next = pos + (next - pos) * t;
            }
            landed = true;
        }
        ImVec2 sp;
        if (i % 2 == 0 && toScreen(next, sp)) drawList->AddCircleFilled(sp, 2.5f * s, dotColor, 8);  // 1つおきに点を打って点線にする
        pos = next;
    }
    ImVec2 landing;
    if (landed && toScreen(pos, landing))  // 落ちる所に、濃い色のふち付きの丸
    {
        drawList->AddCircle(landing, 10.0f * s, IM_COL32(0, 0, 0, 160), 24, 4.0f * s);
        drawList->AddCircle(landing, 10.0f * s, IM_COL32(255, 210, 120, 240), 24, 2.0f * s);
    }
}

// ---- 状態のHUDで使う道具(このファイルの中だけで使う) ----
namespace
{
    // 中心cから時計回りに、12時の位置からratio(0〜1)ぶんの円弧を描く(下に薄い黒の輪を敷く)。復活までのリングで使う
    void DrawProgressRing(ImDrawList* dl, ImVec2 c, float radius, float ratio, ImU32 color, float thickness)
    {
        constexpr float kPi = 3.14159265f;
        dl->AddCircle(c, radius, IM_COL32(0, 0, 0, 140), 48, thickness + 2.0f);
        if (ratio <= 0.0f) return;
        if (ratio > 1.0f) ratio = 1.0f;
        dl->PathArcTo(c, radius, -kPi * 0.5f, -kPi * 0.5f + kPi * 2.0f * ratio, 48);
        dl->PathStroke(color, ImDrawFlags_None, thickness);
    }
}

// 攻撃・防御の状態のHUD。ガード中の画面のふち・状態の札・一人称の盾・パリィの光・火花・盾の耐久・盾のマーク・
// 復活のカウントダウン・弾数・飛んでくる弾の印・武器の枠・当たった印をまとめて描く。各要素の表示・位置・大きさはHudLayout
// (F1の「HUD」タブ)で調整する。プレビュー表示中は、実際にその状態でなくても(陣営が違っても)サンプル値で出し、
// 銃の陣営・盾の陣営どちらのHUDとも重ならない配置を1画面で確認できるようにする。DebugUI に登録した HUD の関数として毎フレーム呼ばれる
void GameScene::DrawStateHud()
{
    if (m_player->GetTeam() == PlayerTeam::Neutral || m_phase == GamePhase::LobbyMenu || IsResultScreen())
    {
        return;  // 観戦の人・ロビー・結果画面の間は出さない
    }

    // 部品ごとの関数。描く順番 = 重なる順番(後に描いた物ほど手前)
    DrawGuardEdgeFx();
    DrawStatusTags();
    DrawFirstPersonShield();
    DrawParryFlash();
    DrawScreenSparks();
    DrawShieldGauge();
    DrawGuardIcon();
    DrawRespawnCountdown();
    DrawAmmoCount();
    DrawIncomingBulletMarkers();
    DrawWeaponSlots();
    DrawHitMarker();
}

// ガード中の画面のふち(ガードしている感): 画面の四辺から内へ、盾の色(パリィの受付中はレモン)を薄くにじませる。
// 濃さは m_guardFx(ガードの出具合 0〜1)。ほかのHUDより奥(背景の描画リスト)に描く
void GameScene::DrawGuardEdgeFx()
{
    if (m_guardFx > 0.01f)
    {
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        const ImVec2 ds = ImGui::GetIO().DisplaySize;
        const ImU32 base = m_player->IsParryWindow() ? PopUI::Lemon : PopUI::Lighten(PopUI::Sky, 0.25f);  // にじませる色
        const ImU32 edge = PopUI::WithAlpha(base, 0.42f * m_guardFx);  // 画面の端の濃さ
        const ImU32 none = PopUI::WithAlpha(base, 0.0f);               // 内側(透明)
        const float band = ds.y * 0.13f;                                // にじむ幅
        bg->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), ImVec2(ds.x, band), edge, edge, none, none);                // 上
        bg->AddRectFilledMultiColor(ImVec2(0.0f, ds.y - band), ImVec2(ds.x, ds.y), none, none, edge, edge);       // 下
        bg->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), ImVec2(band, ds.y), edge, none, none, edge);                // 左
        bg->AddRectFilledMultiColor(ImVec2(ds.x - band, 0.0f), ImVec2(ds.x, ds.y), none, edge, edge, none);       // 右
    }
}

// 右上の札: デモ用botが動かしている間の AUTO PLAY と、倍速中の SPEED xN。上から順に積む。
// 「色付きのステッカー風の丸い札+クリーム色の文字」にする(細い字形に黒い縁取りを重ねると、小さい文字では字が潰れて読みにくいため)
void GameScene::DrawStatusTags()
{
    const float time = static_cast<float>(ImGui::GetTime());  // 点滅・脈打ちに使う時刻(秒)
    ImDrawList* dl = ImGui::GetForegroundDrawList();  // 一番手前の描画リスト
    ImFont* displayFont = DebugUI::GetDisplayFont();  // 英数字だけの箇所用(日本語グリフを持たない)

    const float s = std::max(0.6f, ImGui::GetIO().DisplaySize.y / 1080.0f);  // 画面の高さに合わせて大きさを揃える
    float tagTop = 16.0f * s;  // 次の札を置く高さ(1枚描くごとに下へずらす)
    // 札を1枚描く(label=文字、fill=札の色、pulseDot=札の左に明滅する丸を付けるか)
    auto drawTag = [&](const char* label, ImU32 fill, bool pulseDot)
        {
            const float size = 22.0f * s;
            const ImVec2 ts = displayFont->CalcTextSizeA(size, FLT_MAX, 0.0f, label);
            const ImVec2 pad(12.0f * s, 4.0f * s);  // (使っていない。余白は PopUI::Pill が決める)
            // ステッカー風の丸い札。右端をそろえる
            const float pillW = ts.x + size * 1.1f;
            const ImVec2 tagMin(ImGui::GetIO().DisplaySize.x - 24.0f * s - pillW, tagTop);
            const ImVec2 pillSize = PopUI::Pill(dl, displayFont, size, tagMin, fill, PopUI::Cream, label);
            const ImVec2 tagMax(tagMin.x + pillSize.x, tagMin.y + pillSize.y);
            (void)pad;
            if (pulseDot)
            {
                // 札の左の丸だけゆっくり明滅させて「自動で動いている」ことを伝える(文字自体は点滅させず読みやすくする)
                const float pulse = 0.5f + 0.5f * std::sin(time * 3.0f);
                dl->AddCircleFilled(ImVec2(tagMin.x - 12.0f * s, (tagMin.y + tagMax.y) * 0.5f), 5.0f * s,
                    (fill & 0x00FFFFFFu) | (static_cast<ImU32>(90 + 165 * pulse) << IM_COL32_A_SHIFT), 16);
            }
            tagTop = tagMax.y + 10.0f * s;
        };
    if (m_isBotMode)
    {
        drawTag("AUTO PLAY", PopUI::Sky, true);
    }
    if (m_timeScale > 1.01f)
    {
        char speed[16];
        snprintf(speed, sizeof(speed), "SPEED x%.0f", m_timeScale);
        drawTag(speed, PopUI::Lemon, false);
    }
}

// --- 一人称の盾(盾を持ってガードし、カメラが盾越しの一人称へ寄っている間)。背景側の描画リストに描き、他のHUDより奥に置く ---
// 画面下に半透明の盾が出て、ガード(左クリック)でレティクルの少し下までせり上がる。
// 縁の色で状態を伝える: パリィ受付中=黄、ブロック中=白、構えただけ=灰、盾破壊中=赤(点滅+ヒビ)
void GameScene::DrawFirstPersonShield()
{
    const bool preview = HudLayout::IsPreview();  // F1の「HUD」タブのプレビュー中か(実際の状態でなくても見本を出す)
    const bool isShield = m_player->IsHoldingShield();  // 今持っているのが盾か(陣営ではなく武器で決める)
    const float time = static_cast<float>(ImGui::GetTime());  // 点滅・脈打ちに使う時刻(秒)

    // (肩越しの構えでは出さない。盾はキャラの手に見えているため)
    const bool live = isShield && m_player->IsAlive() && m_cameraBlend > 0.0f && !m_shoulderAim && !m_scoreboardHeld;  // (戦績の表を出している間は出さない)
    if ((live || preview) && HudLayout::IsVisible(HudElement::ShieldOverlay))
    {
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        const float s = HudLayout::Scale(HudElement::ShieldOverlay);
        const float appear = live ? m_cameraBlend : 1.0f;  // 出ている割合(一人称への寄り具合。0〜1)
        const bool broken = live && m_player->IsShieldBroken();
        const bool parry = live && m_player->IsParryWindow();
        const bool guarding = live && m_player->IsGuarding();
        const float raise = live ? (m_shieldOverlayRaise - m_shieldOverlayKick) : (0.5f + 0.5f * std::sin(time * 2.0f));  // せり上がり具合(受けた時の押し戻し込み。プレビューは上下に動かす)
        ShieldOverlayGeom g = ComputeShieldOverlay(raise);
        g.center.y += g.halfH * 2.0f * (1.0f - appear);  // 一人称への切り替え途中は画面下から出てくる

        ImVec2 texSize;
        const ImTextureID tex = HudLayout::Texture(HudTexture::ShieldOverlay, &texSize);
        if (tex && texSize.y > 0.0f)
        {
            g.halfW = g.halfH * texSize.x / texSize.y;  // 差し替え画像の縦横比に合わせる
        }

        // 縁の色と濃さ(構えただけ=灰 を基本に、状態で塗り替える)
        int rimR = 150, rimG = 160, rimB = 175;
        float rimAlpha = 150.0f;
        if (broken)
        {
            const float pulse = 0.5f + 0.5f * std::sin(time * 12.0f);
            rimR = 255; rimG = 70; rimB = 60;
            rimAlpha = 150.0f + 100.0f * pulse;
        }
        else if (parry)
        {
            rimR = 255; rimG = 200; rimB = 60;
            rimAlpha = 240.0f;
        }
        else if (guarding)
        {
            rimR = 235; rimG = 240; rimB = 245;
            rimAlpha = 230.0f;
        }
        const ImU32 rim = IM_COL32(rimR, rimG, rimB, static_cast<int>(rimAlpha * appear));
        const ImU32 fill = broken
            ? IM_COL32(90, 25, 25, static_cast<int>(70 * appear))
            : IM_COL32(45, 70, 105, static_cast<int>((guarding ? 95 : 65) * appear));

        if (tex)  // 差し替え画像がある時は、縁の色を掛けた画像を出す。無い時は盾の形を線で描く
        {
            bg->AddImage(tex, ImVec2(g.center.x - g.halfW, g.center.y - g.halfH), ImVec2(g.center.x + g.halfW, g.center.y + g.halfH),
                ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32(rimR, rimG, rimB, static_cast<int>(210 * appear)));
        }
        else
        {
            DrawShieldShape(bg, g.center, g.halfW, g.halfH, fill, rim, 6.0f * s);
            // 内側にもう1本細い縁と、中央の鋲を入れて盾らしく見せる
            const ImU32 innerRim = IM_COL32(rimR, rimG, rimB, static_cast<int>(rimAlpha * 0.45f * appear));
            DrawShieldShape(bg, g.center, g.halfW * 0.86f, g.halfH * 0.86f, IM_COL32(0, 0, 0, 0), innerRim, 2.0f * s);
            bg->AddCircleFilled(ImVec2(g.center.x, g.center.y - g.halfH * 0.1f), g.halfW * 0.12f, rim, 24);
        }

        if (broken)
        {
            // 中央から放射状のヒビ(黒い太線の上に赤い細線)
            const ImVec2 c0(g.center.x, g.center.y - g.halfH * 0.1f);
            auto at = [&](float x, float y) { return ImVec2(c0.x + x * g.halfW, c0.y + y * g.halfH); };
            const ImVec2 crackA[] = { c0, at(-0.25f, -0.35f), at(-0.2f, -0.6f), at(-0.45f, -0.75f) };
            const ImVec2 crackB[] = { c0, at(0.3f, -0.2f), at(0.5f, -0.45f) };
            const ImVec2 crackC[] = { c0, at(0.05f, 0.35f), at(-0.15f, 0.6f) };
            for (int pass = 0; pass < 2; pass++)
            {
                const ImU32 col = (pass == 0) ? IM_COL32(20, 0, 0, static_cast<int>(200 * appear)) : IM_COL32(255, 80, 60, static_cast<int>(230 * appear));
                const float thick = (pass == 0 ? 5.0f : 2.0f) * s;
                bg->AddPolyline(crackA, 4, col, ImDrawFlags_None, thick);
                bg->AddPolyline(crackB, 3, col, ImDrawFlags_None, thick);
                bg->AddPolyline(crackC, 3, col, ImDrawFlags_None, thick);
            }
        }
    }
}

// --- パリィが決まった瞬間、パリィした本人の画面が一瞬(0.15秒)白く光る ---
// ヒットストップ中はゲームの経過時間が止まっているので、実時間(ImGuiのDeltaTime)で消していく
void GameScene::DrawParryFlash()
{
    if (m_parryFlashTimer > 0.0f)
    {
        m_parryFlashTimer = std::max(0.0f, m_parryFlashTimer - ImGui::GetIO().DeltaTime);
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), disp, IM_COL32(255, 255, 245, static_cast<int>(110.0f * m_parryFlashTimer / 0.15f)));
    }
}

// --- ブロック/パリィの火花(画面座標で飛ぶ短い線。一人称の盾の上に重ねる) ---
// 火花を出す・動かすのは GameSceneFeedback.cpp で、ここでは描くだけ。進む向きの後ろへ線を伸ばし、寿命が減るほど短く薄くする
void GameScene::DrawScreenSparks()
{
    if (!m_screenSparks.empty())
    {
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        for (const auto& spark : m_screenSparks)
        {
            const float t = spark.life / spark.maxLife;  // 残りの寿命の割合(1→0)
            const float speed = std::sqrt(spark.vx * spark.vx + spark.vy * spark.vy);
            if (speed < 0.001f) continue;
            const float len = 4.0f + 18.0f * t;
            const ImVec2 head(spark.x, spark.y);
            const ImVec2 tail(spark.x - spark.vx / speed * len, spark.y - spark.vy / speed * len);
            const ImU32 col = (spark.color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(255 * t) << IM_COL32_A_SHIFT);
            bg->AddLine(tail, head, col, 3.0f);
        }
    }
}

// --- 盾の耐久値(盾を持っている時だけ)。右下の装備パネルの「武器の状態」の段に、文字とゲージで出す ---
// 弾数と同じ段なので、持ち替えても重ならない。プレビュー中は、銃と盾を3秒ごとに入れ替えて見せる
void GameScene::DrawShieldGauge()
{
    const bool preview = HudLayout::IsPreview();  // F1の「HUD」タブのプレビュー中か(実際の状態でなくても見本を出す)
    const bool isShield = m_player->IsHoldingShield();  // 今持っているのが盾か(陣営ではなく武器で決める)
    const float time = static_cast<float>(ImGui::GetTime());  // 点滅・脈打ちに使う時刻(秒)
    const bool previewGun = std::fmod(time, 6.0f) < 3.0f;  // プレビュー中に銃と盾のどちらを見せるか(3秒ごとに入れ替える)
    ImDrawList* dl = ImGui::GetForegroundDrawList();  // 一番手前の描画リスト
    ImFont* displayFont = DebugUI::GetDisplayFont();  // 英数字だけの箇所用(日本語グリフを持たない)

    if ((preview ? !previewGun : isShield) && HudLayout::IsVisible(HudElement::ShieldGauge))
    {
        const EquipRows rows = EquipLayout();
        const float s = rows.s;
        const ImVec2 origin(rows.corner.x - rows.width, rows.resTop);  // 段の左上
        const bool broken = isShield && m_player->IsShieldBroken();
        const float durability = isShield ? m_player->GetShieldDurability() : BalanceConfig::shieldMaxDurability * 0.75f;  // 耐久(プレビューは最大の75%)

        char label[32];
        float ratio;
        ImU32 fillColor;
        ImU32 labelColor;
        if (broken)
        {
            // 破壊中は「復帰までの進み具合」をコーラルで溜めていき、文字は直るまでの秒
            snprintf(label, sizeof(label), "こわれた %.1f", m_player->GetShieldBrokenTimeRemaining());
            ratio = 1.0f - m_player->GetShieldBrokenRemainingRatio();
            fillColor = PopUI::Coral;
            labelColor = PopUI::Coral;
        }
        else
        {
            snprintf(label, sizeof(label), "ガード %.0f", durability);  // 今の耐久の数だけ出す(最大値はゲージで見せる)
            ratio = durability / BalanceConfig::shieldMaxDurability;
            fillColor = PopUI::Sky;
            labelColor = PopUI::Ink;  // 明るい板の上なので濃い色
        }

        const float fontSize = 20.0f * s;
        // 文字は右寄せ(弾数・ダッシュと右端をそろえる)、ゲージは段の幅いっぱい
        const ImVec2 labelSize = displayFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label);
        PopUI::CuteText(dl, displayFont, fontSize, ImVec2(rows.corner.x - labelSize.x, origin.y), labelColor, label);
        PopUI::ToyGauge(dl, ImVec2(origin.x, origin.y + fontSize + 10.0f * s), ImVec2(rows.width, 22.0f * s),
            ratio, fillColor, EquipBoardColor(), s, 10);  // 板に彫ったキャンディのゲージ
    }
}

namespace
{
    // キャンディの輪: 濃いふち → 薄いクリームの溝 → 色の弧(12時から時計回りにratio分)。盾のマークの輪に使う。
    // c=中心、ringRadius=半径(ピクセル)、s=HUDの大きさの倍率、alpha01=濃さ(0〜1)、thick=弧の太さ
    void DrawCandyRing(ImDrawList* dl, ImVec2 c, float ringRadius, float s, float ratio, ImU32 color, float alpha01, float thick)
    {
        constexpr float kPi = 3.14159265f;
        dl->AddCircle(c, ringRadius, PopUI::WithAlpha(PopUI::Ink, 0.85f * alpha01), 48, thick + 4.0f * s);
        dl->AddCircle(c, ringRadius, PopUI::WithAlpha(PopUI::Cream, 0.55f * alpha01), 48, thick);
        if (ratio <= 0.0f) return;
        dl->PathArcTo(c, ringRadius, -kPi * 0.5f, -kPi * 0.5f + kPi * 2.0f * std::min(ratio, 1.0f), 48);
        dl->PathStroke(PopUI::WithAlpha(color, alpha01), ImDrawFlags_None, thick);
    }
}

// --- 盾のマーク(盾を持っている時だけ。画面の真ん中の、盾の照準)。アイコンの中心が基準点に来る ---
// 持っているだけ=薄い空色のアイコン+次のガードを出せるまでのリング、ガード中(ブロック)=白く光る輪、
// パリィ受付中=レモン色のアイコン+受付時間で1周減るリング、盾破壊中=コーラルに明滅するアイコン+×マーク+復帰までの残り時間のリング。
// 「どの状態を出すか」(PickGuardHud)と「状態ごとの描き方」(DrawGuardIcon…)に分けてある
void GameScene::DrawGuardIcon()
{
    const bool preview = HudLayout::IsPreview();  // F1の「HUD」タブのプレビュー中か(実際の状態でなくても見本を出す)
    const bool isShield = m_player->IsHoldingShield();  // 今持っているのが盾か(陣営ではなく武器で決める)
    const float time = static_cast<float>(ImGui::GetTime());  // 点滅・脈打ちに使う時刻(秒)
    ImDrawList* dl = ImGui::GetForegroundDrawList();  // 一番手前の描画リスト

    if (!((isShield || preview) && HudLayout::IsVisible(HudElement::GuardIcon) && !m_scoreboardHeld))  // Tabの戦績の表を出している間は出さない
    {
        return;
    }
    float ringRatio = 0.0f;  // 輪の満ち具合(0〜1)
    const GuardHud state = PickGuardHud(isShield, preview, time, ringRatio);
    if (state == GuardHud::None) return;
    const float s = HudLayout::Scale(HudElement::GuardIcon);
    const ImVec2 c = HudLayout::Position(HudElement::GuardIcon);
    // 左下の武器の枠と同じステッカー風の盾と、濃いぶどう色のふちの付いたキャンディの輪で描く。
    // 状態は色で: 構え=空色(薄め)、ガード=白く光る、パリィ=レモン、破壊=コーラル
    const float ringRadius = 30.0f * s;
    if (state == GuardHud::Broken)      DrawGuardIconBroken(dl, c, ringRadius, ringRatio, s, time);
    else if (state == GuardHud::Parry)  DrawGuardIconParry(dl, c, ringRadius, ringRatio, s, time);
    else                                DrawGuardIconReady(dl, c, ringRadius, s, state == GuardHud::Guard);
}

// 盾アイコンで、今どの状態を出すか(盾破壊 → パリィ受付 → ガード中 → 構え(盾を持っている) → プレビューの順に見る)。ringRatio に輪の満ち具合を入れる
GameScene::GuardHud GameScene::PickGuardHud(bool isShield, bool preview, float time, float& ringRatio)
{
    GuardHud state = GuardHud::None;
    if (isShield && m_player->IsAlive() && m_player->IsShieldBroken())
    {
        state = GuardHud::Broken;
        ringRatio = m_player->GetShieldBrokenRemainingRatio();
    }
    else if (isShield && m_player->IsAlive() && m_player->IsParryWindow())
    {
        state = GuardHud::Parry;
        ringRatio = m_player->GetParryWindowRemainingRatio();
    }
    else if (isShield && m_player->IsAlive() && m_player->IsGuarding())
    {
        state = GuardHud::Guard;
        ringRatio = 1.0f;
    }
    else if (isShield && m_player->IsAlive() && (m_phase == GamePhase::Match || m_phase == GamePhase::Practice))
    {
        // ガードを出していない間も、盾の照準として暗めのアイコンと、次のガードを出せるまでのリング(満ちたら出せる)を出す
        // (銃の照準と同じく、盾を持っている間はいつも画面中央に出す)
        state = GuardHud::Ready;
        ringRatio = 1.0f - m_player->GetGuardCooldownRatio();
    }
    else if (preview)
    {
        // プレビュー中で実際には構えていない時は、ガード→パリィ受付→盾破壊を1.5秒ずつ順番に見せる
        const float cycle = std::fmod(time, 4.5f);
        const float local = std::fmod(cycle, 1.5f) / 1.5f;
        if (cycle < 1.5f)      { state = GuardHud::Guard;  ringRatio = local; }  // (ガードの描き方は ringRatio を使わない)
        else if (cycle < 3.0f) { state = GuardHud::Parry;  ringRatio = 1.0f - local; }
        else                   { state = GuardHud::Broken; ringRatio = 1.0f - local; }
    }
    return state;
}

// 盾破壊中: コーラルに明滅するアイコン+×マーク+復帰までの残り時間のリング(c=中心、ringRadius=輪の半径、ringRatio=輪の満ち具合)
void GameScene::DrawGuardIconBroken(ImDrawList* dl, ImVec2 c, float ringRadius, float ringRatio, float s, float time)
{
    const float pulse = 0.5f + 0.5f * std::sin(time * 12.0f);  // 赤く明滅させる
    dl->AddCircleFilled(c, ringRadius * 1.25f, PopUI::WithAlpha(PopUI::Coral, 0.15f + 0.25f * pulse), 48);
    DrawCandyRing(dl, c, ringRadius, s, ringRatio, PopUI::Coral, 1.0f, 6.0f * s);
    PopUI::IconShield(dl, c, 30.0f * s, PopUI::Mix(PopUI::Coral, PopUI::Lavender, 0.3f * pulse));
    // ×マーク(濃いふち付きのクリーム色の太線2本)
    const float r = 14.0f * s;
    const ImVec2 a0(c.x - r, c.y - r), a1(c.x + r, c.y + r);
    const ImVec2 b0(c.x + r, c.y - r), b1(c.x - r, c.y + r);
    dl->AddLine(a0, a1, PopUI::Ink, 8.0f * s);
    dl->AddLine(b0, b1, PopUI::Ink, 8.0f * s);
    dl->AddLine(a0, a1, PopUI::Cream, 4.5f * s);
    dl->AddLine(b0, b1, PopUI::Cream, 4.5f * s);
}

// パリィの受付中: レモンの輪が減っていき、盾もレモン色。外側にキラッと光る輪
void GameScene::DrawGuardIconParry(ImDrawList* dl, ImVec2 c, float ringRadius, float ringRatio, float s, float time)
{
    const float glow = 0.5f + 0.5f * std::sin(time * 20.0f);
    dl->AddCircle(c, ringRadius + 8.0f * s + 3.0f * glow * s, PopUI::WithAlpha(PopUI::Lemon, 0.5f), 48, 3.0f * s);
    DrawCandyRing(dl, c, ringRadius, s, ringRatio, PopUI::Lemon, 1.0f, 6.0f * s);
    PopUI::IconShield(dl, c, 32.0f * s, PopUI::Lemon);
}

// ガード中(guarding=true)は白く光る輪、盾を持っているだけの時は次のガードを出せるまでの空色の輪(満ちたら出せる)
void GameScene::DrawGuardIconReady(ImDrawList* dl, ImVec2 c, float ringRadius, float s, bool guarding)
{
    if (guarding)
    {
        DrawCandyRing(dl, c, ringRadius, s, 1.0f, PopUI::White, 0.95f, 6.0f * s);
        PopUI::IconShield(dl, c, 32.0f * s, PopUI::Lighten(PopUI::Sky, 0.35f));
    }
    else
    {
        const float cooldownRatio = 1.0f - m_player->GetGuardCooldownRatio();  // 次のガードまでの溜まり具合(1=出せる)
        const bool ready = (cooldownRatio >= 1.0f);
        DrawCandyRing(dl, c, ringRadius, s, cooldownRatio, PopUI::Sky, ready ? 0.6f : 0.45f, 4.0f * s);
        PopUI::IconShield(dl, c, 26.0f * s, PopUI::Sky, ready ? 0.6f : 0.4f);
    }
}

// --- 復活までのカウントダウン(落ちて、まだ戻っていない間)。数字の中心が基準点に来る ---
// ピンクのふちの丸い板に、残り秒の数字と、残り時間で減っていくピンクの輪。上に「RESPAWN」の札
void GameScene::DrawRespawnCountdown()
{
    const bool preview = HudLayout::IsPreview();  // F1の「HUD」タブのプレビュー中か(実際の状態でなくても見本を出す)
    const bool isShieldTeam = (m_player->GetTeam() == PlayerTeam::Shield);  // 盾の陣営か
    const float time = static_cast<float>(ImGui::GetTime());  // 点滅・脈打ちに使う時刻(秒)
    ImDrawList* dl = ImGui::GetForegroundDrawList();  // 一番手前の描画リスト
    ImFont* displayFont = DebugUI::GetDisplayFont();  // 英数字だけの箇所用(日本語グリフを持たない)

    const bool showingResult = (m_matchOver && m_matchEndSlowTimer <= 0.0f) || m_scoreboardHeld;  // 戦績の表を出している間は、表に重ならないよう出さない
    if (HudLayout::IsVisible(HudElement::RespawnCountdown) && ((!m_player->IsAlive() && !showingResult) || preview))
    {
        // 輪の長さ(1周の秒): 落とし穴・場外に落ちた時は戻るまでの時間、それ以外でやられた時は陣営ごとの復活時間(盾の陣営は追加分を含む)。
        // 落ち方に合った時間で割らないと、数字と輪の減り方が合わなくなる
        const float totalDelay = std::max(0.01f, m_selfRingOut ? BalanceConfig::ringOutRespawnDelay : BalanceConfig::RespawnDelayFor(isShieldTeam));
        const float remaining = m_player->IsAlive()
            ? totalDelay - std::fmod(time, totalDelay)  // プレビュー用のサンプル
            : m_player->GetRespawnTimeRemaining();
        const float s = HudLayout::Scale(HudElement::RespawnCountdown);
        ImVec2 c = HudLayout::Position(HudElement::RespawnCountdown);
        const float ringRadius = 62.0f * s;
        // 落とし穴・場外に落ちた時は、「落ちた!」の文字とすぼまった星の下に出す(文字と数字がばらばらの所に出ないように)。
        // 上から「落ちた!」→ 星 →「RESPAWN」の札 → 数字の丸、の順に縦に並べる(高さは FallCountdownCenterY が決める)
        if (m_selfRingOut && !m_player->IsAlive())
        {
            c = ImVec2(HudLayout::Position(HudElement::OutcomeBanner).x, FallCountdownCenterY());
        }

        char number[8];
        snprintf(number, sizeof(number), "%d", static_cast<int>(std::ceil(remaining)));

        // 数字が切り替わった直後だけ少し大きくして、1秒ごとの区切りを伝える(切り替わってから0.25秒で1.25倍→等倍)
        const float frac = remaining - std::floor(remaining);
        const float bump = 1.0f + 0.25f * std::max(0.0f, (frac - 0.75f) / 0.25f);
        const float bigSize = 88.0f * s * bump;

        // 丸い板: 影 → ピンクのふち → 白いふち → クリーム色の地に水玉。残り時間はピンクの輪、数字もピンク
        dl->AddCircleFilled(ImVec2(c.x, c.y + 5.0f * s), ringRadius + 8.0f * s, PopUI::WithAlpha(PopUI::Ink, 0.3f), 48);
        dl->AddCircleFilled(c, ringRadius + 8.0f * s, PopUI::Pink, 48);
        dl->AddCircleFilled(c, ringRadius + 5.0f * s, PopUI::White, 48);
        dl->AddCircleFilled(c, ringRadius, PopUI::Cream, 48);
        for (int k = 0; k < 8; k++)  // 水玉(円の中に、輪に沿って並べる)
        {
            const float a = 6.2831853f * static_cast<float>(k) / 8.0f + 0.4f;
            dl->AddCircleFilled(ImVec2(c.x + std::cos(a) * ringRadius * 0.62f, c.y + std::sin(a) * ringRadius * 0.62f), 4.0f * s, PopUI::WithAlpha(PopUI::Pink, 0.18f), 10);
        }
        DrawProgressRing(dl, c, ringRadius - 6.0f * s, remaining / totalDelay, PopUI::Pink, 7.0f * s);

        // 数字は字形の外形で円の中心に置く(行の高さで置くと上下にずれて見える)。縁取りは左上・右下に同じだけずらすので中心は変わらない
        PopUI::StickerText(dl, displayFont, bigSize, InkCenteredTextPos(displayFont, bigSize, c, number), PopUI::Pink, number);

        const char* label = "RESPAWN";
        const float labelSize = 24.0f * s;
        const ImVec2 labelTextSize = displayFont->CalcTextSizeA(labelSize, FLT_MAX, 0.0f, label);
        PopUI::PillCentered(dl, displayFont, labelSize, ImVec2(c.x, c.y - ringRadius - labelTextSize.y * 0.5f - 18.0f * s), PopUI::Pink, PopUI::Cream, label);
    }
}

// --- 弾数(銃を持っている時だけ)。右下の装備パネルの「武器の状態」の段の右下に置く(盾の耐久と同じ段) ---
// 「残弾 / 弾倉」と残りの弾の粒を出し、残り2発以下でコーラルにする。リロード中は札を「リロード」にして、その左に進み具合のバーを出す
void GameScene::DrawAmmoCount()
{
    const bool preview = HudLayout::IsPreview();  // F1の「HUD」タブのプレビュー中か(実際の状態でなくても見本を出す)
    const bool isGun = m_player->IsHoldingGun();        // 今持っているのが銃か
    const float time = static_cast<float>(ImGui::GetTime());  // 点滅・脈打ちに使う時刻(秒)
    const bool previewGun = std::fmod(time, 6.0f) < 3.0f;  // プレビュー中に銃と盾のどちらを見せるか(3秒ごとに入れ替える)
    ImDrawList* dl = ImGui::GetForegroundDrawList();  // 一番手前の描画リスト
    ImFont* displayFont = DebugUI::GetDisplayFont();  // 英数字だけの箇所用(日本語グリフを持たない)

    if ((preview ? previewGun : isGun) && HudLayout::IsVisible(HudElement::AmmoCount))
    {
        const EquipRows rows = EquipLayout();
        const float s = rows.s;
        const ImVec2 corner(rows.corner.x, rows.resBottom);
        const bool live = isGun;  // 本当の値を出すか(false はプレビューの見本: 4発、4秒ごとに1.5秒リロード)
        const int ammoCount = live ? m_player->GetAmmo() : 4;
        const bool reloading = live ? m_player->IsReloading() : (std::fmod(time, 4.0f) > 2.5f);
        const float reloadProgress = live ? m_player->GetReloadProgress() : (std::fmod(time, 4.0f) - 2.5f) / 1.5f;

        char ammo[16];
        snprintf(ammo, sizeof(ammo), "%d / %d", ammoCount, BalanceConfig::magazineSize);
        const char* label = reloading ? "リロード" : "たま";  // 数字の上の札
        const float ammoSize = 36.0f * s;
        const float labelSize = 18.0f * s;
        const ImVec2 ammoTextSize = displayFont->CalcTextSizeA(ammoSize, FLT_MAX, 0.0f, ammo);
        const ImVec2 labelTextSize = displayFont->CalcTextSizeA(labelSize, FLT_MAX, 0.0f, label);
        const ImVec2 ammoPos(corner.x - ammoTextSize.x, corner.y - ammoTextSize.y);

        const ImU32 ammoColor = reloading ? PopUI::Darken(PopUI::Lavender, 0.3f)
            : (ammoCount <= 2) ? PopUI::Coral : PopUI::Ink;  // 明るい板の上なので、ふだんは濃い色
        PopUI::CuteText(dl, displayFont, ammoSize, ammoPos, ammoColor, ammo);

        // 弾の粒: 数字の左に、残りの弾を丸で並べる(数字を読まなくても、残りがひと目で分かるように)。
        // 段の左端から並べ、数字にかからない数までにする(F1で弾倉を大きくした時に、はみ出さないように)
        {
            const float pipR = 7.0f * s;     // 粒の半径
            const float pipGap = 6.0f * s;   // 粒と粒の間
            const float left = rows.corner.x - rows.width + pipR;
            const float room = ammoPos.x - 12.0f * s - (rows.corner.x - rows.width);  // 粒を並べられる幅
            const int fit = std::max(0, static_cast<int>(room / (pipR * 2.0f + pipGap)));
            const int pips = std::min(BalanceConfig::magazineSize, fit);
            const float py = ammoPos.y + ammoTextSize.y * 0.5f;
            for (int i = 0; i < pips; i++)
            {
                const ImVec2 pc(left + static_cast<float>(i) * (pipR * 2.0f + pipGap), py);
                const bool full = !reloading && i < ammoCount;  // 残っている弾
                dl->AddCircleFilled(pc, pipR, full ? ((ammoCount <= 2) ? PopUI::Coral : PopUI::Lemon) : PopUI::WithAlpha(PopUI::Ink, 0.55f), 16);
                dl->AddCircle(pc, pipR, PopUI::WithAlpha(PopUI::Ink, full ? 0.8f : 0.4f), 16, 2.0f * s);  // 明るい板の上で見えるよう、濃い色のふち
            }
        }
        const ImVec2 labelPos(corner.x - labelTextSize.x, ammoPos.y - labelTextSize.y - 2.0f * s);
        PopUI::CuteText(dl, displayFont, labelSize, labelPos, PopUI::Ink, label);  // 陣営の色の板の上で読めるよう、濃い色

        if (reloading)
        {
            // リロードの進み具合(「リロード」の文字の左に伸びる細いバー)
            const float barW = 110.0f * s;
            const float barH = 6.0f * s;
            const ImVec2 barMax(labelPos.x - 8.0f * s, labelPos.y + labelTextSize.y * 0.5f + barH * 0.5f);
            const ImVec2 barMin(barMax.x - barW, barMax.y - barH);
            PopUI::ToyGauge(dl, ImVec2(barMin.x, barMin.y - 5.0f * s), ImVec2(barW, barH + 10.0f * s), reloadProgress, PopUI::Lemon, EquipBoardColor(), s);  // 板に彫ったキャンディのゲージ
        }
    }
}

// --- 自分へ向かってくる敵の弾の印。三人称では弾が自分の体の陰になったり、画面の外から来たりして見えず、よけられないので、
// 16m以内まで来た敵の弾には一番手前に赤い輪を描き、画面の外なら端に来る方を指す三角を出す ---
void GameScene::DrawIncomingBulletMarkers()
{
    ImDrawList* dl = ImGui::GetForegroundDrawList();  // 一番手前の描画リスト

    if (m_player->IsAlive() && (m_phase == GamePhase::Match || m_phase == GamePhase::Practice) && !m_bullets.empty())
    {
        const Matrix4x4 viewProj = m_camera.GetViewMatrix() * m_camera.GetProjMatrix();
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float s = std::max(0.6f, disp.y / 1080.0f);  // 画面の高さに合わせて大きさを揃える
        const Vector3 myChest = m_player->getSRT().pos + Vector3(0.0f, SelfGroundOffset() + SelfBounds().y * 0.5f, 0.0f);
        const int myTeam = static_cast<int>(m_player->GetTeam());
        constexpr float kWarnRange = 16.0f;  // この距離まで来た弾に印を付ける(m)
        for (const auto& bullet : m_bullets)
        {
            // 敵の弾(相手陣営の弾・練習のダミーの弾・パリィで跳ね返されて自分へ戻ってくる自分の弾)だけ
            const bool enemy = bullet.fromPracticeDummy
                || (bullet.ownerId == m_myPlayerId && bullet.isReflectedHoming)
                || (bullet.ownerId != m_myPlayerId && bullet.ownerTeam >= 0 && bullet.ownerTeam != myTeam
                    && bullet.ownerTeam != static_cast<int>(PlayerTeam::Neutral));
            if (!enemy) continue;
            const Vector3 toMe = myChest - bullet.position;
            const float dist = toMe.Length();
            if (dist > kWarnRange || dist < 0.01f) continue;
            Vector3 dir = bullet.velocity;
            if (dir.LengthSquared() < 0.0001f) continue;
            dir.Normalize();
            if (dir.Dot(toMe / dist) < 0.75f) continue;  // 自分の方へ飛んできている弾だけ(進む向きと自分への向きのずれが約41度以内)

            const float closeness = 1.0f - dist / kWarnRange;  // 近いほど1
            const ImU32 col = IM_COL32(255, 70, 50, static_cast<int>(120 + 135 * closeness));
            const Vector4 clip = Vector4::Transform(Vector4(bullet.position.x, bullet.position.y, bullet.position.z, 1.0f), viewProj);
            const ImVec2 center(disp.x * 0.5f, disp.y * 0.5f);
            bool onScreen = false;
            ImVec2 sp;
            if (clip.w > 0.05f)
            {
                sp = ImVec2((clip.x / clip.w * 0.5f + 0.5f) * disp.x, (0.5f - clip.y / clip.w * 0.5f) * disp.y);
                onScreen = (sp.x >= 0.0f && sp.x <= disp.x && sp.y >= 0.0f && sp.y <= disp.y);
            }
            if (onScreen)
            {
                // 画面の中: 弾の位置に、近いほど小さく締まる赤い輪
                const float r = (16.0f + 14.0f * (1.0f - closeness)) * s;
                dl->AddCircle(sp, r, IM_COL32(0, 0, 0, 140), 24, 4.0f * s);
                dl->AddCircle(sp, r, col, 24, 2.5f * s);
            }
            else
            {
                // 画面の外・カメラの後ろ: 画面の端に、来る方を指す三角を出す
                // (向き d は画面の真ん中から弾の方。カメラの後ろの時は写した位置が反転するので、クリップ座標から向きを作る)
                ImVec2 d = (clip.w > 0.05f) ? ImVec2(sp.x - center.x, sp.y - center.y) : ImVec2(-(clip.x), clip.y);
                const float len = std::sqrt(d.x * d.x + d.y * d.y);
                if (len < 0.001f) continue;
                d = ImVec2(d.x / len, d.y / len);
                const float edge = std::min(disp.x, disp.y) * 0.42f;  // 三角を置く、画面の真ん中からの距離(ピクセル)
                const ImVec2 tip(center.x + d.x * edge, center.y + d.y * edge);
                const ImVec2 side(-d.y, d.x);
                const float a = 16.0f * s;
                const ImVec2 p0(tip.x + d.x * a, tip.y + d.y * a);
                const ImVec2 p1(tip.x + side.x * a * 0.7f, tip.y + side.y * a * 0.7f);
                const ImVec2 p2(tip.x - side.x * a * 0.7f, tip.y - side.y * a * 0.7f);
                dl->AddTriangleFilled(p0, p1, p2, col);
                dl->AddTriangle(p0, p1, p2, IM_COL32(0, 0, 0, 160), 2.0f * s);
            }
        }
    }
}

// 武器スロットの部品が使う、ファイルの中だけの道具
namespace
{
    // 得意な武器の印(★)。中心cに外の半径r(ピクセル)で描く
    void DrawSpecialtyStar(ImDrawList* dl, ImVec2 c, float r, ImU32 color, float s)
    {
        constexpr float kPi = 3.14159265f;
        ImVec2 pts[10];  // 尖った所と凹んだ所を交互に10点
        for (int i = 0; i < 10; i++)
        {
            const float a = -kPi * 0.5f + kPi * 0.2f * static_cast<float>(i);
            const float rr = (i % 2 == 0) ? r : r * 0.45f;
            pts[i] = ImVec2(c.x + std::cos(a) * rr, c.y + std::sin(a) * rr);
        }
        // ★は凹んだ形なので、中心から三角形を並べて塗る
        for (int i = 0; i < 10; i++)
        {
            dl->AddTriangleFilled(c, pts[i], pts[(i + 1) % 10], color);
        }
        dl->AddPolyline(pts, 10, PopUI::Ink, ImDrawFlags_Closed, 2.5f * s);  // 濃いぶどう色のふち
    }
}

// --- 武器スロット。画面の左下に、銃と盾の枠を並べる。枠の並びの左下の角が基準点に来る
// (下の真ん中に置くと、照準の下で自分のキャラと重なって見えにくいため左下) ---
// 持っている方を大きく明るく、持っていない方を小さく暗く出す。陣営の得意な武器には★と、使える得意技を付ける
// 部品: 枠1つ分 = DrawWeaponSlot、枠の下の状態 = DrawWeaponSlotInfo、得意技の札 = DrawWeaponSkillChips
void GameScene::DrawWeaponSlots()
{
    const bool preview = HudLayout::IsPreview();  // F1の「HUD」タブのプレビュー中か(実際の状態でなくても見本を出す)
    const bool isShieldTeam = (m_player->GetTeam() == PlayerTeam::Shield);  // 盾の陣営か
    const bool isGunTeam = (m_player->GetTeam() == PlayerTeam::Gun);        // 銃の陣営か
    if (!((isGunTeam || isShieldTeam) && (m_player->IsAlive() || preview) && HudLayout::IsVisible(HudElement::WeaponSlots)))
    {
        return;
    }

    WeaponSlotFrame f;  // 枠どうしで同じに使う値
    f.dl = ImGui::GetForegroundDrawList();               // 一番手前の描画リスト
    f.displayFont = DebugUI::GetDisplayFont();           // 英数字だけの箇所用(日本語グリフを持たない)
    f.jpFont = ImGui::GetFont();                         // 得意技の名前(日本語)用
    f.s = HudLayout::Scale(HudElement::WeaponSlots);
    f.padHints = CInputManager::GetInstance().IsPadLastUsed();  // パッドで遊んでいる時は、キーの代わりにパッドのボタンを出す
    f.held = m_player->GetWeapon();
    f.specialty = Player::SpecialtyWeapon(m_player->GetTeam());
    f.switchProgress = m_player->IsSwitchingWeapon() ? m_player->GetSwitchProgress() : 1.0f;  // 持ち替えの進み具合
    const float s = f.s;
    const ImVec2 base = HudLayout::Position(HudElement::WeaponSlots);
    const float slotSize = 78.0f * s;   // 持っていない方の枠の大きさ
    const float gap = 14.0f * s;        // 枠と枠の間

    struct SlotInfo { Player::Weapon weapon; const char* key; ImU32 color; };
    const SlotInfo slots[2] = {
        { Player::Weapon::Gun,    "1", PopUI::Peach },
        { Player::Weapon::Shield, "2", PopUI::Sky },
    };

    // 持っている方を少し大きくする。左端は基準点に揃え、そこから右へ並べる
    float sizes[2];
    for (int i = 0; i < 2; i++) sizes[i] = slotSize * ((slots[i].weapon == f.held) ? 1.18f : 1.0f);
    const float rowWidth = sizes[0] + sizes[1] + gap;  // 2つの枠を並べた全体の幅
    float x = base.x;
    const float bottom = base.y - 26.0f * s;  // 枠の下に得意技の札を置く分を空ける

    for (int i = 0; i < 2; i++)
    {
        const float size = sizes[i];
        DrawWeaponSlot(f, slots[i].weapon, slots[i].key, slots[i].color, ImVec2(x, bottom - size), ImVec2(x + size, bottom), size);
        x += size + gap;
    }

    // パッドで遊んでいる時は、2つの枠の間の上にYを出す(どちらへもYで持ち替える)
    if (f.padHints)
    {
        const float fs = 16.0f * s;
        const ImVec2 c(base.x + rowWidth * 0.5f, bottom - slotSize * 1.18f - 12.0f * s);
        PopUI::PillCentered(f.dl, f.displayFont, fs, c, PopUI::Lemon, PopUI::Cream, "Y");  // 持ち替えるボタンの札
    }
}

// 武器の枠1つ(p0=左上, p1=右下, size=枠の大きさ): 積み木の板・持ち替えの溜まり・アイコン・今の状態・選ぶキー・得意な武器の★と札
void GameScene::DrawWeaponSlot(const WeaponSlotFrame& f, Player::Weapon weapon, const char* key, ImU32 color, ImVec2 p0, ImVec2 p1, float size)
{
    ImDrawList* dl = f.dl;
    const float s = f.s;
    const bool active = (weapon == f.held);
    const ImVec2 c((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    const float rounding = 18.0f * s;
    const float alpha = active ? 1.0f : 150.0f / 255.0f;  // 持っていない方は少し薄く

    // 枠: 積み木の板。持っている方は武器の色のパステル、持っていない方はラベンダーで薄く。
    // 持ち替え中は、武器の色が下から溜まっていく
    const ImU32 slotBoard = PopUI::BoardColor(active ? color : PopUI::Lavender);
    PopUI::ToyBlock(dl, p0, p1, slotBoard, s * (active ? 1.0f : 0.8f), active ? 1.0f : 0.75f);
    if (active && f.switchProgress < 1.0f)
    {
        const float fillTop = p1.y - (p1.y - p0.y) * f.switchProgress;
        dl->AddRectFilled(ImVec2(p0.x, fillTop), p1, PopUI::WithAlpha(color, 0.45f), rounding);
    }

    // アイコン(ステッカー風。持っている方は武器の色、持っていない方はラベンダーで薄く)
    const ImU32 iconColor = active ? color : PopUI::Lavender;
    const float iconAlpha = active ? 1.0f : 0.7f;
    const ImVec2 iconCenter(c.x, c.y - size * 0.06f);
    if (weapon == Player::Weapon::Gun) PopUI::IconBlaster(dl, iconCenter, size * 0.78f, iconColor, iconAlpha);
    else                               PopUI::IconShield(dl, iconCenter, size * 0.50f, iconColor, iconAlpha);

    DrawWeaponSlotInfo(f, weapon, c, p1.y - size * 0.2f, size, slotBoard, alpha);  // 枠の下の方に、今の状態(残弾・盾の耐久)

    // 左上に、この武器を選ぶキー(パッドで遊んでいる時は出さず、2つの枠の間にYを出す)
    if (!f.padHints)
    {
        const float fs = 15.0f * s;
        PopUI::PillCentered(dl, f.displayFont, fs, ImVec2(p0.x + 6.0f * s, p0.y + 6.0f * s), PopUI::Grape, PopUI::Cream, key, alpha);  // 左上の角に小さな丸い札
    }

    // 陣営の得意な武器: 右上に★、枠の下に使える得意技の札
    if (weapon == f.specialty)
    {
        DrawSpecialtyStar(dl, ImVec2(p1.x - 4.0f * s, p0.y + 4.0f * s), 13.0f * s, PopUI::Lemon, s);
        DrawWeaponSkillChips(f, weapon, color, c, p0, p1);
    }
}

// 枠の下の方に、その武器の今の状態(銃=残弾、盾=耐久値の細いバー。壊れている間は直るまでの残り)
void GameScene::DrawWeaponSlotInfo(const WeaponSlotFrame& f, Player::Weapon weapon, ImVec2 c, float infoY, float size, ImU32 slotBoard, float alpha)
{
    ImDrawList* dl = f.dl;
    const float s = f.s;
    if (weapon == Player::Weapon::Gun)
    {
        char ammo[16];
        if (m_player->IsReloading()) snprintf(ammo, sizeof(ammo), "リロード");
        else                         snprintf(ammo, sizeof(ammo), "%d/%d", m_player->GetAmmo(), BalanceConfig::magazineSize);
        const float fs = 15.0f * s;
        const ImVec2 ts = f.displayFont->CalcTextSizeA(fs, FLT_MAX, 0.0f, ammo);
        PopUI::CuteText(dl, f.displayFont, fs, ImVec2(c.x - ts.x * 0.5f, infoY - ts.y * 0.5f), PopUI::Ink, ammo, alpha);
    }
    else
    {
        const float barW = size * 0.62f;
        const float barH = 6.0f * s;
        const ImVec2 b0(c.x - barW * 0.5f, infoY - barH * 0.5f);
        const bool broken = m_player->IsShieldBroken();
        const float ratio = broken ? 1.0f - m_player->GetShieldBrokenRemainingRatio()
                                   : m_player->GetShieldDurability() / std::max(1.0f, BalanceConfig::shieldMaxDurability);
        PopUI::ToyGauge(dl, ImVec2(b0.x, b0.y - 3.0f * s), ImVec2(barW, barH + 6.0f * s), ratio, broken ? PopUI::Coral : PopUI::Sky, slotBoard, s * 0.7f, 1, alpha);
    }
}

// 得意な武器の枠の下に、使える得意技の札を横に並べる(盾=パリィ、銃=溜め撃ちと今の撃つ向き)。
// 撃つ向きの札は、切り替えるキー(E/LB)も添えて、今どちらかが分かるようにする。曲射にしている間は明るい色にする
void GameScene::DrawWeaponSkillChips(const WeaponSlotFrame& f, Player::Weapon weapon, ImU32 color, ImVec2 c, ImVec2 p0, ImVec2 p1)
{
    const float s = f.s;
    char modeLabel[32];
    snprintf(modeLabel, sizeof(modeLabel), "%s %s", m_player->IsArcMode() ? "曲射" : "直線", f.padHints ? "LB" : "E");  // 今の撃ち方と、切り替えるボタン
    const char* gunSkills[] = { "溜め撃ち", modeLabel };
    // パリィはガードを出した瞬間に出るので、札にもそう書く。突進は右下のボタンに出すので、盾の札はパリィだけ
    const char* shieldSkills[] = { "パリィ(ガードの瞬間)" };
    const bool isGunSlot = (weapon == Player::Weapon::Gun);
    const char* const* skills = isGunSlot ? gunSkills : shieldSkills;
    const int skillCount = isGunSlot ? 2 : 1;  // 札の数(銃は溜め撃ちと撃つ向き、盾はパリィ)
    const float fs = 14.0f * s;
    const ImVec2 pad(7.0f * s, 2.0f * s);
    const float chipGap = 4.0f * s;
    float rowWidth = 0.0f;  // 札を並べた全体の幅(真ん中に揃えるため先に測る)
    for (int k = 0; k < skillCount; k++) rowWidth += f.jpFont->CalcTextSizeA(fs, FLT_MAX, 0.0f, skills[k]).x + pad.x * 2.0f + (k > 0 ? chipGap : 0.0f);
    // 枠の真ん中に揃えるが、左下に置いた時に画面の左端からはみ出さないよう、枠の左端より左へは出さない
    float chipX = std::max(c.x - rowWidth * 0.5f, p0.x);
    for (int k = 0; k < skillCount; k++)
    {
        const ImVec2 t0(chipX, p1.y + 5.0f * s);
        const bool lit = (isGunSlot && k == 1 && m_player->IsArcMode());  // 曲射にしている間は、撃つ向きの札を目立たせる
        const ImVec2 chip = PopUI::Pill(f.dl, f.jpFont, fs, t0, lit ? PopUI::Lemon : color, PopUI::Cream, skills[k]);  // ステッカー風の札
        chipX = t0.x + chip.x + chipGap + 2.0f * s;
    }
}

// --- ヒットマーカー(自分の弾が当たった瞬間、画面中央に斜めの×印を出す) ---
// 色で結果を伝える: 当たった=赤、ブロックされた=黄、パリィされた=緑(色は GameSceneBullets.cpp が m_hitMarkerColor に入れる)。
// 出た瞬間は中心から離れていて、すぐ中心へ寄りながら薄くなって消える
void GameScene::DrawHitMarker()
{
    const bool preview = HudLayout::IsPreview();  // F1の「HUD」タブのプレビュー中か(実際の状態でなくても見本を出す)
    const float time = static_cast<float>(ImGui::GetTime());  // 点滅・脈打ちに使う時刻(秒)
    ImDrawList* dl = ImGui::GetForegroundDrawList();  // 一番手前の描画リスト

    if (HudLayout::IsVisible(HudElement::HitMarker) && (m_hitMarkerTimer > 0.0f || preview))
    {
        const bool live = (m_hitMarkerTimer > 0.0f);
        const float t = live ? m_hitMarkerTimer / std::max(0.001f, m_hitMarkerDuration) : 1.0f - std::fmod(time, 1.0f);  // 残りの割合(1→0。プレビューは1秒ごとにくり返す)
        const ImU32 baseColor = live ? static_cast<ImU32>(m_hitMarkerColor) : IM_COL32(255, 70, 60, 255);
        const ImU32 color = (baseColor & ~IM_COL32_A_MASK) | (static_cast<ImU32>(255 * t) << IM_COL32_A_SHIFT);
        const ImU32 outline = IM_COL32(0, 0, 0, static_cast<int>(200 * t));
        const float s = HudLayout::Scale(HudElement::HitMarker);
        const ImVec2 c(Application::GetWidth() * 0.5f, Application::GetHeight() * 0.5f);
        const float gap = (7.0f + 6.0f * t) * s;
        const float len = 9.0f * s;
        for (int i = 0; i < 4; i++)  // 斜め4方向(右上・左上・右下・左下)に、濃い縁取りの短い線
        {
            const float dx = (i & 1) ? 0.7071f : -0.7071f;
            const float dy = (i & 2) ? 0.7071f : -0.7071f;
            const ImVec2 p0(c.x + dx * gap, c.y + dy * gap);
            const ImVec2 p1(c.x + dx * (gap + len), c.y + dy * (gap + len));
            dl->AddLine(p0, p1, outline, 5.0f * s);
            dl->AddLine(p0, p1, color, 3.0f * s);
        }
    }
}



// ---------- 右下の装備パネルの段の位置 ----------
// 装備パネルの段(下から: ダッシュ → 武器の状態(弾数・盾の耐久) → 上のふち)の位置をピクセルで決める。
// 基準点は HudLayout のダッシュのゲージの右下の角。パネルの板・ダッシュ・弾数・盾の耐久・突進のボタンが同じ値を使う
GameScene::EquipRows GameScene::EquipLayout() const
{
    EquipRows r{};
    r.s = HudLayout::Scale(HudElement::DashGauge);
    r.corner = HudLayout::Position(HudElement::DashGauge);
    r.corner.y -= 14.0f * r.s;  // 積み木の板の厚み(下にはみ出す分)が画面の下で切れないよう、少し上げる
    r.width = 250.0f * r.s;     // 段の幅
    r.dashTop = r.corner.y - 24.0f * r.s - 22.0f * r.s - 8.0f * r.s;  // ゲージ(24)+「ダッシュ」の文字(22)+間
    r.resBottom = r.dashTop - 10.0f * r.s;
    r.resTop = r.resBottom - 58.0f * r.s;                              // 文字(20)+ゲージ/数字(34)+間
    r.skillBottom = r.resTop - 34.0f * r.s;                             // パネルの上のふちと、ボタンの名前の札の分を空ける
    return r;
}

// 上の拠点のHUD(飴の時計と拠点のゲージの板)の位置と大きさ(ピクセル)を決める。DrawBaseHud が使う
GameScene::BaseHudLayout GameScene::BaseHudGeometry() const
{
    // 並び: [包み紙 飴 包み紙][積み木の板]を、全体で画面の真ん中にそろえる
    BaseHudLayout L{};
    const float s = HudLayout::Scale(HudElement::BaseGauge);
    const ImVec2 topCenter = HudLayout::Position(HudElement::BaseGauge);  // 全体の上辺の真ん中
    const float cardW = 300.0f * s;                                        // 板の幅
    const float cardH = 54.0f * s;                                         // 板の高さ
    L.candyR = 33.0f * s;                                                  // 飴の玉の半径
    L.wrapLen = 24.0f * s;                                                 // 包み紙の長さ
    L.wrapOverlap = -8.0f * s;                                             // 右の包み紙が板にかかる長さ(負ならすき間。かかるとゲージにかぶって見えるので、8px 離す)
    const float groupW = L.wrapLen * 2.0f + L.candyR * 2.0f + cardW - L.wrapOverlap;  // 全体の幅
    const float left = topCenter.x - groupW * 0.5f;
    L.card0 = ImVec2(left + L.wrapLen * 2.0f + L.candyR * 2.0f - L.wrapOverlap, topCenter.y + 10.0f * s);
    L.card1 = ImVec2(L.card0.x + cardW, L.card0.y + cardH);
    L.midY = (L.card0.y + L.card1.y) * 0.5f;
    L.candyCenter = ImVec2(left + L.wrapLen + L.candyR, L.midY);
    return L;
}

// 自分が拠点の中にいる時の「制圧中 / 阻止中」の文字(text)と札の色(color)を返す。出さない時は false。
// F1のプレビュー中は、拠点の外でも見本を出す。DrawBaseHud から呼ばれる
bool GameScene::ZoneStatusLabel(const char*& text, ImU32& color) const
{
    // 拠点の中か: 足元が拠点の円(水平の距離が半径以内)に入っているか
    bool inZone = false;
    if (m_matchStarted && !m_matchOver && m_player->IsAlive())
    {
        const Vector3 p = m_player->getSRT().pos;
        const float dx = p.x - m_baseCenter.x;
        const float dz = p.z - m_baseCenter.z;
        inZone = (dx * dx + dz * dz) <= (m_baseRadius * m_baseRadius);
    }
    if (!inZone && !HudLayout::IsPreview()) return false;
    if (m_player->GetTeam() == PlayerTeam::Gun)
    {
        // 盾の陣営が拠点にいる時(押し合い)、銃の陣営が同じ人数以上ならゲージはゆっくり進み、少なければ進まずに押し戻される
        // (UpdateBaseCapture・審判の Referee.cpp と同じ決まり)
        const bool blocked = (m_shieldCountInZone > 0);
        const bool pushing = blocked && (m_gunCountInZone >= m_shieldCountInZone);
        text = pushing ? "制圧中(押し合い)" : blocked ? "制圧中(止められてる)" : "制圧中";
        color = pushing ? PopUI::Lemon : blocked ? PopUI::Coral : PopUI::Peach;
    }
    else
    {
        // 銃の陣営が同じ人数以上いると、盾の陣営がいてもゲージは進む。その時は「押されてる」と知らせる
        const bool pushed = (m_gunCountInZone > 0 && m_gunCountInZone >= m_shieldCountInZone);
        text = pushed ? "阻止中(押されてる)" : "阻止中";
        color = pushed ? PopUI::Coral : PopUI::Sky;
    }
    return true;
}

// 右下の装備パネル(と、その中のゲージの溝)の板の色
ImU32 GameScene::EquipBoardColor() const
{
    // 陣営の色を白へ寄せたパステル(マップの陣営ごとの色分けと同じ系統)
    return (m_player->GetTeam() == PlayerTeam::Shield) ? PopUI::Lighten(PopUI::Sky, 0.5f) : PopUI::Lighten(PopUI::Peach, 0.5f);
}

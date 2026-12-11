// GameScene の画面表示のうち、試合の流れに付く物を受け持つ:
// 出来事の文字(撃破・パリィなど)と終盤の告知・撃破の戦績とキルログ・残り10秒のカウントダウン・途中のスコアの表・
// 初めての人向けのヒント・決着後の結果画面(勝ち負けの見出し・陣営ごとのカード・MVP・紙吹雪)。
// GameScene のメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// 画面の上に、出来事の文字(パリィ・ガード・ヒット・撃破・決着など)を 1.2 秒だけ大きく出す(決着の時は EndMatch が、ロビーへ戻るまで1.6倍で出し続け、ほかの文字で上書きされない様に書き換える)。r・g・b は文字の色(0〜1)。
// 描くのは DrawOutcomeBanner(GameSceneHud.cpp)。出来事が起きた時に、いろいろな所から呼ばれる
void GameScene::ShowOutcomeBanner(const std::string& text, float r, float g, float b)
{
    if (m_outcomeBannerLocked)
    {
        return;  // 決着の表示を、後から届いた判定で上書きしない
    }
    m_outcomeBannerText = text;
    m_outcomeBannerColor[0] = r;
    m_outcomeBannerColor[1] = g;
    m_outcomeBannerColor[2] = b;
    m_outcomeBannerTimer = 1.2f;  // 表示時間(秒)
    m_outcomeBannerShownAt = static_cast<float>(ImGui::GetTime());  // ぽよんと膨らむ演出の起点
}

// 終盤の告知(残り時間・制圧の進み)を、ゲージの下に 2.5 秒出す。color は文字の色(IM_COL32)。UpdateMatchHighlights から呼ばれる
void GameScene::Announce(const std::string& text, uint32_t color)
{
    m_announceText = text;
    m_announceColor = color;
    m_announceTimer = 2.5f;  // 表示時間(秒)
}

// キルログに出す名前。試合の戦績に写しておいた名前を使う(抜けた人の名前も出せるように)。分からなければ「(名無し)」
std::string GameScene::HighlightName(int playerId)
{
    const auto stats = m_matchStats.find(playerId);
    return (stats == m_matchStats.end() || stats->second.name.empty()) ? std::string("(名無し)") : stats->second.name;
}

// 撃破・カウンター撃破・盾破壊の合図を1件反映する: 戦績に数え、キルログに1行足し、撃破したのが自分なら見せ場の演出を出す。
// victimId=やられた人(盾破壊なら盾を壊された人)、attackerId=手柄の人。
// 合図を受け取った時(GameScene.cpp の ApplyReceivedEvents)と、自分がやられた時(ReportMyLoss)に呼ばれる
void GameScene::ApplyHighlightEvent(GameEventType type, int victimId, int attackerId)
{
    if (m_phase != GamePhase::Match)
    {
        return;  // 前の試合の合図が遅れて届いても数えない
    }

    // 戦績に足す(盾破壊は手柄だけ数え、やられた数には入れない)
    const bool isShieldBreak = (type == GameEventType::ShieldBreak);
    if (isShieldBreak)
    {
        m_matchStats[attackerId].shieldBreaks++;
    }
    else
    {
        m_matchStats[attackerId].kills++;
        m_matchStats[victimId].deaths++;
    }

    AddKillLog(type, HighlightName(attackerId), m_matchStats[attackerId].team, HighlightName(victimId), m_matchStats[victimId].team,
        attackerId == m_myPlayerId || victimId == m_myPlayerId);

    if (attackerId == m_myPlayerId)
    {
        ShowMyHighlight(type);
    }
}

// キルログ(画面の右上)に1行足す。「(attacker) が (victim) を撃破」の形で、名前は陣営の色で描く。
// involvesMe=自分が関わった行か(ピンクの札で目立たせる)
void GameScene::AddKillLog(GameEventType type, const std::string& attacker, int attackerTeam, const std::string& victim, int victimTeam, bool involvesMe)
{
    // 古いものから消して、5行に収める
    constexpr size_t kMaxLogLines = 5;
    const char* verb = (type == GameEventType::ShieldBreak) ? " の盾を破壊" : (type == GameEventType::CounterKill) ? " をカウンター撃破" : " を撃破";
    m_killLog.push_back({ attacker, attackerTeam, victim, victimTeam, verb, involvesMe, 0.0f });
    if (m_killLog.size() > kMaxLogLines)
    {
        m_killLog.erase(m_killLog.begin());
    }
}

// F1 のデバッグ画面の「演出を試す」のボタンから呼ばれる。戦績には数えない
void GameScene::TestHighlight(GameEventType type)
{
    // 自分がやった時と同じ演出とログの行を、自分の画面にだけ出す
    AddKillLog(type, GameSession::GetNickname(), static_cast<int>(PlayerTeam::Gun), "(試し)", static_cast<int>(PlayerTeam::Shield), true);
    ShowMyHighlight(type);
}

// 自分が撃破・盾破壊をした時の見せ場: 出来事の文字と効果音。8秒以内に続けて撃破すると「2連続」のように数える
void GameScene::ShowMyHighlight(GameEventType type)
{
    constexpr float kStreakWindowSeconds = 8.0f;  // この時間内に次を倒すと連続になる(秒)
    if (type == GameEventType::ShieldBreak)
    {
        ShowOutcomeBanner("シールドブレイク!", 0.55f, 0.85f, 1.0f);
        SoundManager::Play(Se::ShieldBreak);
        return;
    }
    m_killStreak = (m_killStreakTimer > 0.0f) ? (m_killStreak + 1) : 1;
    m_killStreakTimer = kStreakWindowSeconds;
    // 倒した音。連続で倒すほど少しずつ高くする(1回ごとに音の高さを8%上げ、4連続で頭打ち)
    SoundManager::Play(Se::Kill, 1.0f, 1.0f + 0.08f * static_cast<float>(std::min(m_killStreak, 4) - 1));
    if (type == GameEventType::CounterKill)
    {
        ShowOutcomeBanner("カウンター撃破!", 1.0f, 0.85f, 0.25f);
    }
    else if (m_killStreak >= 2)
    {
        ShowOutcomeBanner("撃破！ " + std::to_string(m_killStreak) + "連続", 1.0f, 0.55f, 0.2f);
    }
    else
    {
        ShowOutcomeBanner("撃破！", 1.0f, 0.55f, 0.2f);
    }
}

// 自分がやられた(落とされた・盾を壊された)時に、手柄の人(attackerId)を撃破・盾破壊の合図で全員へ知らせ、自分の画面にも反映する。
// 撃破は自分が落ちた時(GameSceneKnock.cpp)、盾破壊は盾が壊れた時(GameSceneNetwork.cpp)に呼ばれる
void GameScene::ReportMyLoss(GameEventType type, int attackerId)
{
    if (m_phase != GamePhase::Match || m_matchOver)
    {
        return;  // 練習中と決着の後は数えない
    }
    QueueEvent(type, attackerId, 0.0f);
    ApplyHighlightEvent(type, m_myPlayerId, attackerId);  // 合図は自分には戻らないので、自分の画面にはここで反映する
}

// 試合の演出の時計を進め、戦績の名前・陣営を写し、終盤の告知(残り60秒・30秒・制圧75%・90%)を出す。
// realSeconds=前のフレームからの実時間(秒)。GameScene.cpp の update から毎フレーム呼ばれる
void GameScene::UpdateMatchHighlights(float realSeconds)
{
    // 演出のタイマーを進める。告知とキルログは、ヒットストップや倍速に影響されないよう実時間で数える
    m_announceTimer = std::max(0.0f, m_announceTimer - realSeconds);
    m_killStreakTimer = std::max(0.0f, m_killStreakTimer - realSeconds);
    m_parryChainTimer = std::max(0.0f, m_parryChainTimer - realSeconds);

    constexpr float kLogLifeSeconds = 6.0f;  // キルログ1行を出しておく時間(秒。DrawKillLog の薄くする計算もこの6秒に合わせている)
    for (auto& entry : m_killLog)
    {
        entry.age += realSeconds;
    }
    m_killLog.erase(std::remove_if(m_killLog.begin(), m_killLog.end(),
        [](const KillLogEntry& entry) { return entry.age >= kLogLifeSeconds; }), m_killLog.end());

    if (m_phase != GamePhase::Match)
    {
        return;
    }

    // 戦績の名前と陣営を更新する。抜けた人の行も残るよう、名前は写して持っておく
    MatchStats& mine = m_matchStats[m_myPlayerId];
    mine.name = GameSession::GetNickname();
    mine.team = static_cast<int>(m_player->GetTeam());
    for (const auto& [id, state] : m_network.GetLatestRawRemotePlayers(m_myPlayerId))
    {
        if (state.isPracticing)
        {
            continue;  // 練習に抜けている人は試合に出ていない
        }
        MatchStats& stats = m_matchStats[id];
        stats.name = ExtractNickname(state.nickname, sizeof(state.nickname));
        stats.team = state.team;
    }

    if (!m_matchStarted || m_matchOver)
    {
        return;
    }

    // 残り時間が増えたら(F1の「試合の進行を飛ばす」で戻した時)、また告知を出せるようにする
    if (m_matchTimeRemaining > 61.0f) m_announcedTime60 = false;
    if (m_matchTimeRemaining > 31.0f) m_announcedTime30 = false;

    // 残り時間の告知。ちょうどその時間を過ぎた時だけ出す(制限時間を短くした試合の開始直後に、古い告知を出さないため)
    if (!m_announcedTime60 && m_matchTimeRemaining <= 60.0f)
    {
        m_announcedTime60 = true;
        if (m_matchTimeRemaining > 59.0f) Announce("残り60秒！", IM_COL32(255, 225, 90, 255));
    }
    if (!m_announcedTime30 && m_matchTimeRemaining <= 30.0f)
    {
        m_announcedTime30 = true;
        if (m_matchTimeRemaining > 29.0f) Announce("残り30秒！", IM_COL32(255, 150, 70, 255));
    }

    // 制圧の告知。陣営ごとに言葉を変える。ゲージが大きく(しきい値より15以上)戻ったら、また届いた時に出す
    const auto announceCapture = [this](bool& announced, float threshold)
        {
            if (!announced && m_baseCaptureProgress >= threshold)
            {
                announced = true;
                const std::string percent = " " + std::to_string(static_cast<int>(threshold)) + "%";
                const PlayerTeam team = m_player->GetTeam();
                if (team == PlayerTeam::Gun)         Announce("制圧まであと少し！" + percent, IM_COL32(255, 165, 70, 255));
                else if (team == PlayerTeam::Shield) Announce("拠点が危険！" + percent, IM_COL32(255, 85, 75, 255));
                else                                 Announce("拠点制圧" + percent, IM_COL32(255, 255, 255, 255));
            }
            else if (announced && m_baseCaptureProgress < threshold - 15.0f)
            {
                announced = false;
            }
        };
    announceCapture(m_announcedCapture75, 75.0f);
    announceCapture(m_announcedCapture90, 90.0f);
}

// 試合の画面表示(決着のスローの暗がり・終盤の告知・残り10秒・キルログ・途中のスコアの表)を描く。
// DebugUI に登録した HUD の関数として毎フレーム呼ばれる。ロビーでは出さない
void GameScene::DrawMatchHud()
{
    const bool preview = HudLayout::IsPreview() && m_phase != GamePhase::LobbyMenu;  // F1の「プレビュー表示」中は配置を調整できるようにサンプルを出す
    if (m_phase == GamePhase::LobbyMenu)
    {
        return;  // 練習中も出すのは、F1の「演出を試す」で確認できるようにするため
    }

    // 決着のスローの間は画面を少しずつ暗くする(DrawMatchEndDim。文字より奥に出したいので背景側へ描く)
    // 決着後はDrawResultScreenが陣営ごとのカードで出すので、この表は試合の途中(Tab)とプレビューだけにする
    const bool showResult = (m_scoreboardHeld && !m_matchOver) || preview;
    if (m_matchOver) DrawMatchEndDim();  // 決着のスローの間、画面を少しずつ暗くする

    // --- 終盤の告知(ゲージの下)。枠の上辺の中央が基準点に来る ---
    if (HudLayout::IsVisible(HudElement::Announcement) && (m_announceTimer > 0.0f || preview)) DrawAnnouncement();
    // --- 残り10秒のカウントダウン。数字が変わった瞬間に大きく出て、小さくなっていく ---
    const bool counting = m_phase == GamePhase::Match && m_matchStarted && !m_matchOver && m_matchTimeRemaining > 0.0f && m_matchTimeRemaining <= 10.0f;
    if (HudLayout::IsVisible(HudElement::Countdown) && (counting || preview)) DrawFinalCountdown(counting);
    // --- キルログ。枠の右上が基準点に来る ---
    if (HudLayout::IsVisible(HudElement::KillLog) && (!m_killLog.empty() || preview) && !IsResultScreen()) DrawKillLog();  // 結果画面の間は出さない
    // --- 途中のスコアの表(試合の途中で Tab を押している間と、プレビュー。決着後は結果画面のカードで出す)。表の中心が基準点に来る ---
    if (HudLayout::IsVisible(HudElement::ResultPanel) && showResult) DrawScoreboard(preview);
}

// 決着のスローの間は画面を少しずつ暗くする(文字より奥に出したいので背景側へ描く)
void GameScene::DrawMatchEndDim()
{
    constexpr float kSlowSeconds = 1.5f;  // 決着のスローの長さ(秒)。この間に、濃さを 0 から 120/255 まで上げる
    const float slowProgress = 1.0f - std::clamp(m_matchEndSlowTimer / kSlowSeconds, 0.0f, 1.0f);
    const int alpha = static_cast<int>(120.0f * slowProgress);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), display, PopUI::WithAlpha(PopUI::Ink, alpha / 255.0f));  // 黒ではなく濃いぶどう色で暗くする
}

// 終盤の告知(ゲージの下)。枠の上辺の中央が基準点に来る。告知が無い時(プレビュー)は見本を出す
void GameScene::DrawAnnouncement()
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();  // 日本語を出すので和文フォント
    const float baseFontSize = ImGui::GetFontSize();
    const char* text = (m_announceTimer > 0.0f) ? m_announceText.c_str() : "拠点が危険！ 75%";
    const ImU32 color = (m_announceTimer > 0.0f) ? m_announceColor : IM_COL32(255, 85, 75, 255);
    const float alpha = (m_announceTimer > 0.0f && m_announceTimer < 0.4f) ? (m_announceTimer / 0.4f) : 1.0f;  // 消える直前だけフェードアウト
    const float scale = HudLayout::Scale(HudElement::Announcement);
    const float size = baseFontSize * 1.7f * scale;
    const ImVec2 textSize = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    const ImVec2 anchor = HudLayout::Position(HudElement::Announcement);
    const ImVec2 pos(anchor.x - textSize.x * 0.5f, anchor.y);
    // 告知の色をパステルにした積み木の板に、告知の色の文字(白とぶどう色の二重の縁取りのステッカー文字)
    PopUI::ToyBlock(drawList, ImVec2(pos.x - 22.0f * scale, pos.y - 6.0f * scale), ImVec2(pos.x + textSize.x + 22.0f * scale, pos.y + textSize.y + 6.0f * scale),
        PopUI::BoardColor(color | IM_COL32_A_MASK), scale, alpha);  // 告知の色のパステルの積み木の板
    PopUI::StickerText(drawList, font, size, pos, color | IM_COL32_A_MASK, text, alpha);
}

// 残り10秒のカウントダウン。数字が変わった瞬間に大きく出て、小さくなっていく(counting=false はプレビューの見本の「10」)
void GameScene::DrawFinalCountdown(bool counting)
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();  // 日本語を出すので和文フォント
    const float baseFontSize = ImGui::GetFontSize();
    const float remaining = counting ? m_matchTimeRemaining : 10.0f;
    const int number = static_cast<int>(std::ceil(remaining));
    const float pop = counting ? (remaining - std::floor(remaining)) : 0.0f;  // 数字が変わった直後は1に近く、次の数字の直前で0に近づく
    char text[8];
    snprintf(text, sizeof(text), "%d", number);
    ImFont* displayFont = DebugUI::GetDisplayFont() ? DebugUI::GetDisplayFont() : font;  // Kenney Future(欧文専用の太いフォント)。読めていない時は和文フォントで代用
    const float size = baseFontSize * (4.5f + 2.0f * pop) * HudLayout::Scale(HudElement::Countdown);
    const ImVec2 textSize = displayFont->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    const ImVec2 center = HudLayout::Position(HudElement::Countdown);
    PopUI::StickerTextCentered(drawList, displayFont, size, center, PopUI::Coral, text);  // ステッカー風の大きな数字
}

// キルログ。枠の右上が基準点に来る。まだ何も無い時(プレビュー)は見本の2行を出す
void GameScene::DrawKillLog()
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();  // 日本語を出すので和文フォント
    const float baseFontSize = ImGui::GetFontSize();
    static const std::vector<KillLogEntry> kSampleLog = {
        { "プレイヤーA", static_cast<int>(PlayerTeam::Gun), "プレイヤーB", static_cast<int>(PlayerTeam::Shield), " を撃破", true, 0.0f },
        { "プレイヤーB", static_cast<int>(PlayerTeam::Shield), "プレイヤーC", static_cast<int>(PlayerTeam::Gun), " をカウンター撃破", false, 0.0f } };
    const std::vector<KillLogEntry>& log = m_killLog.empty() ? kSampleLog : m_killLog;

    const float scale = HudLayout::Scale(HudElement::KillLog);
    const float size = baseFontSize * scale;
    const float lineHeight = size + 12.0f * scale;
    const ImVec2 anchor = HudLayout::Position(HudElement::KillLog);
    float y = anchor.y;
    for (const auto& entry : log)
    {
        const float alpha = std::clamp(6.0f - entry.age, 0.0f, 1.0f);  // 消える前の1秒でフェードアウト(6 は UpdateMatchHighlights の kLogLifeSeconds と同じ)
        // 1行の文字の幅を、つなぎの言葉ごとに測っておく(右の端を基準点にそろえるため)
        const char* linking = " が ";
        const float attackerWidth = font->CalcTextSizeA(size, FLT_MAX, 0.0f, entry.attacker.c_str()).x;
        const float linkingWidth = font->CalcTextSizeA(size, FLT_MAX, 0.0f, linking).x;
        const float victimWidth = font->CalcTextSizeA(size, FLT_MAX, 0.0f, entry.victim.c_str()).x;
        const float verbWidth = font->CalcTextSizeA(size, FLT_MAX, 0.0f, entry.verb).x;
        const float total = attackerWidth + linkingWidth + victimWidth + verbWidth;

        // 小さな積み木の札に、濃い色の文字。自分が関わる行はピンク、それ以外はラベンダーの札にして目立たせる
        const float padding = 10.0f * scale;
        const float rowH = lineHeight - 6.0f * scale;  // 札の高さ
        PopUI::ToyBlock(drawList, ImVec2(anchor.x - total - padding * 2.0f, y), ImVec2(anchor.x, y + rowH - 4.0f * scale),
            PopUI::BoardColor(entry.involvesMe ? PopUI::Pink : PopUI::Lavender), scale * 0.55f, alpha);

        // 名前は陣営の色(カードの上で読めるよう少し濃く)、つなぎの言葉は濃いぶどう色で、左から順に描く
        auto nameColor = [](int team) { return (team == static_cast<int>(PlayerTeam::Shield)) ? PopUI::Darken(PopUI::Sky, 0.35f) : PopUI::Darken(PopUI::Peach, 0.25f); };
        const float textY = y + (rowH - size) * 0.5f;
        float x = anchor.x - total - padding;
        PopUI::CuteText(drawList, font, size, ImVec2(x, textY), nameColor(entry.attackerTeam), entry.attacker.c_str(), alpha);
        x += attackerWidth;
        PopUI::CuteText(drawList, font, size, ImVec2(x, textY), PopUI::Ink, linking, alpha);
        x += linkingWidth;
        PopUI::CuteText(drawList, font, size, ImVec2(x, textY), nameColor(entry.victimTeam), entry.victim.c_str(), alpha);
        x += victimWidth;
        PopUI::CuteText(drawList, font, size, ImVec2(x, textY), PopUI::Ink, entry.verb, alpha);
        y += lineHeight + 4.0f * scale;
    }
}

// 途中のスコアの表(Tab を押している間。決着後は結果画面のカードで出す)。表の中心が基準点に来る
void GameScene::DrawScoreboard(bool preview)
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();  // 日本語を出すので和文フォント
    const float baseFontSize = ImGui::GetFontSize();
    // 戦績の行は遊んだ人だけ(観戦の人は、表の下に名前だけ出す)。銃の陣営→盾の陣営の順で、活躍した人を上にする
    struct Row { MatchStats stats; bool isSelf; };
    std::vector<Row> rows;
    for (const auto& [id, stats] : m_matchStats)
    {
        if (stats.team != static_cast<int>(PlayerTeam::Neutral))
        {
            rows.push_back({ stats, id == m_myPlayerId });
        }
    }
    if (rows.empty() && preview)  // プレビューで、まだ誰の戦績も無い時は見本の2行を出す
    {
        MatchStats gun; gun.name = "プレイヤーA"; gun.team = static_cast<int>(PlayerTeam::Gun); gun.kills = 3; gun.shieldBreaks = 2; gun.deaths = 1;
        MatchStats shield; shield.name = "プレイヤーB"; shield.team = static_cast<int>(PlayerTeam::Shield); shield.kills = 1; shield.parries = 5; shield.deaths = 3;
        rows.push_back({ gun, true });
        rows.push_back({ shield, false });
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b)
        {
            if (a.stats.team != b.stats.team) return a.stats.team < b.stats.team;
            return ActivityScore(a.stats) > ActivityScore(b.stats);  // 活躍の点の高い順
        });

    const float scale = HudLayout::Scale(HudElement::ResultPanel);
    const float size = baseFontSize * 1.1f * scale;
    const float rowHeight = size + 10.0f * scale;
    const float padding = 16.0f * scale;
    const char* headers[] = { "撃破", "盾破壊", "パリィ", "やられ" };
    constexpr int kColumnCount = 4;
    const float columnWidth = size * 4.0f;

    // 名前の列は一番長い名前に合わせる
    float nameWidth = size * 7.0f;  // 見出しの「途中のスコア」(6文字)が数字の列に被らない幅
    for (const auto& row : rows)
    {
        const std::string name = row.stats.name.empty() ? std::string("(名無し)") : row.stats.name;
        nameWidth = std::max(nameWidth, font->CalcTextSizeA(size, FLT_MAX, 0.0f, name.c_str()).x + size);
    }

    // 観戦の人は戦績が無いので、表の下に名前だけ1行で出す(いつでも出入りできるので、今いる人を出す)
    const std::string spectators = preview ? std::string() : SpectatorNames(6);
    std::string spectatorLine;
    if (!spectators.empty())
    {
        spectatorLine = "観戦: " + spectators;
        nameWidth = std::max(nameWidth, font->CalcTextSizeA(size * 0.85f, FLT_MAX, 0.0f, spectatorLine.c_str()).x - columnWidth * kColumnCount);
    }
    const float width = padding * 2.0f + nameWidth + columnWidth * kColumnCount;
    const float height = padding * 2.0f + rowHeight * static_cast<float>(rows.size() + 1 + (spectatorLine.empty() ? 0 : 1));
    const ImVec2 center = HudLayout::Position(HudElement::ResultPanel);
    const ImVec2 panelMin(center.x - width * 0.5f, center.y - height * 0.5f);
    PopUI::ToyBlock(drawList, panelMin, ImVec2(panelMin.x + width, panelMin.y + height), PopUI::Lighten(PopUI::Lavender, 0.6f), scale);  // ラベンダーのパステルの積み木の板

    // 数字を列の中央にそろえて描く
    const auto drawCell = [&](int column, float y, ImU32 color, const char* text)
        {
            const float cellLeft = panelMin.x + padding + nameWidth + columnWidth * static_cast<float>(column);
            const float textWidth = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
            PopUI::CuteText(drawList, font, size, ImVec2(cellLeft + (columnWidth - textWidth) * 0.5f, y), color, text);
        };

    float y = panelMin.y + padding;
    // 名前の列の見出しで、試合の途中(Tab)か決着後かを分かるようにする
    PopUI::CuteText(drawList, font, size, ImVec2(panelMin.x + padding, y), PopUI::Darken(PopUI::Pink, 0.2f), m_matchOver ? "結果" : "途中のスコア");
    for (int column = 0; column < kColumnCount; column++)
    {
        drawCell(column, y, PopUI::Darken(PopUI::Lavender, 0.3f), headers[column]);
    }
    y += rowHeight;
    for (const auto& row : rows)
    {
        if (row.isSelf)
        {
            drawList->AddRectFilled(ImVec2(panelMin.x + 8.0f, y - 3.0f), ImVec2(panelMin.x + width - 8.0f, y + size + 3.0f), PopUI::WithAlpha(PopUI::Pink, 0.35f), (size + 6.0f) * 0.5f);  // 自分の行をピンクで
        }
        const std::string name = row.stats.name.empty() ? std::string("(名無し)") : row.stats.name;
        PopUI::CuteText(drawList, font, size, ImVec2(panelMin.x + padding, y), (row.stats.team == static_cast<int>(PlayerTeam::Shield)) ? PopUI::Darken(PopUI::Sky, 0.35f) : PopUI::Darken(PopUI::Peach, 0.25f), name.c_str());
        const int values[kColumnCount] = { row.stats.kills, row.stats.shieldBreaks, row.stats.parries, row.stats.deaths };
        for (int column = 0; column < kColumnCount; column++)
        {
            char number[16];
            snprintf(number, sizeof(number), "%d", values[column]);
            drawCell(column, y, PopUI::Ink, number);
        }
        y += rowHeight;
    }
    if (!spectatorLine.empty())
    {
        PopUI::CuteText(drawList, font, size * 0.85f, ImVec2(panelMin.x + padding, y + size * 0.1f), PopUI::Darken(PopUI::Lavender, 0.3f), spectatorLine.c_str());
    }
}

// 活躍の点: 撃破を2点、盾破壊とパリィを1点で数える。途中のスコアと結果画面の並び順・MVP で同じ数え方を使う
int GameScene::ActivityScore(const MatchStats& stats)
{
    return stats.kills * 2 + stats.shieldBreaks + stats.parries;
}

// ---------- 初めての人向けのヒント ----------
// 流れ: ShowHint で順番待ちの列に並べる → UpdateHints が間を空けて1つずつ取り出す → DrawHint が画面の下に出す。
// 同じヒントは起動してから1回だけ。設定でヒントを切っていれば出さない
namespace
{
    // ヒント1つ分の中身。押すボタンはパッドとキーボード・マウスで出し分ける
    struct HintText
    {
        const char* padChip;  // パッドで遊んでいる時の札(押すボタン)
        const char* keyChip;  // キーボード・マウスで遊んでいる時の札
        const char* text;     // 一言
        ImU32       color;    // 札の色(陣営の色。%の話は注意の色)
    };
    // HintIdと同じ順番に並べる
    const HintText kHints[] =
    {
        { "RT 長押しして離す", "左クリック 長押しして離す", "溜め撃ち: 大きな弾で、盾を大きく削る",                 PopUI::Peach },
        { "LT",                "右クリック",                 "突進: 前へ突っ込んで、敵を押し飛ばす",                 PopUI::Sky },
        { "LB",                "E",                          "曲射に切り替えると、山なりの弾が盾の上を越える",       PopUI::Peach },
        { "RT",                "左クリック",                 "弾が当たる直前にガードを出すと、パリィで跳ね返せる",   PopUI::Sky },
        { "ふっとび%",         "ふっとび%",                  "%が高いほど遠くへ吹っ飛ぶ。穴や柵の近くに気をつけて!", PopUI::Coral },  // (落とし穴だけでなく、柵を越えて場外へ出ても落ちる)
    };
    static_assert(sizeof(kHints) / sizeof(kHints[0]) == 5, "kHintsはHintIdと同じ数だけ並べる");

    bool s_hintSeen[5] = {};  // この起動で、もう出す順番に並べたヒント(同じヒントは起動してから1回だけ)

    constexpr float kHintShowSeconds = 6.0f;   // 1つのヒントを出しておく時間(秒)
    constexpr float kHintGapSeconds = 1.5f;    // ヒントとヒントの間を空ける時間(秒。続けて出すと読み切れないので)
    constexpr float kHintFirstDelay = 4.0f;    // 練習・試合に入ってから、得意技のヒントを出すまで(秒。登場の演出が落ち着いてから)
    constexpr float kHintKnockPct = 80.0f;     // このふっとび%を超えたら、%の意味を教える
}

// ヒントを1つ、出す順番待ちの列に並べる(もう並べた物・ヒントを切っている時・今の陣営で使えない技は並べない)。
// きっかけになる出来事が起きた時に呼ばれる(UpdateHints・弾が盾に3回止められた時・パリィでなくガードで3回受けた時)
void GameScene::ShowHint(HintId id)
{
    const int index = static_cast<int>(id);
    // 今の陣営で使えない技のヒントは並べない。「見た」の印も付けないので、使える陣営になった時にまた出せる
    if (index < 0 || index >= static_cast<int>(HintId::Count) || s_hintSeen[index] || !GameSession::IsHintsEnabled() || !HintFitsMyTeam(index))
    {
        return;
    }
    s_hintSeen[index] = true;
    m_hintQueue.push_back(index);
}

// そのヒント(index は HintId の番号)の技が、今の自分の陣営で使えるか
bool GameScene::HintFitsMyTeam(int index) const
{
    // どちらの陣営も銃と盾を持てるが、得意技は陣営ごとに決まっている(Player::CanUseGunSkills・CanTackle・CanParry)。
    // 見ないと、盾の陣営の弾が盾に止められた時に、盾の陣営には使えない曲射のヒントが出てしまう
    switch (static_cast<HintId>(index))
    {
    case HintId::GunCharge:
    case HintId::GunArc:       return m_player->CanUseGunSkills();
    case HintId::ShieldTackle: return m_player->CanTackle();
    case HintId::ShieldParry:  return m_player->CanParry();
    default:                   return true;  // ふっとび%は、どちらの陣営にも合う
    }
}

// 今、ヒントを画面に出してよいか
bool GameScene::CanShowHint() const
{
    // 練習・試合中で、生きていて、決着前。落ちた時のアイリス・場面の切り替え・遊び方を開いている間は出さない
    return GameSession::IsHintsEnabled()
        && (m_phase == GamePhase::Practice || m_phase == GamePhase::Match)
        && m_player->GetTeam() != PlayerTeam::Neutral
        && m_player->IsAlive()
        && !m_matchOver
        && m_irisCloseTime < 0.0f
        && m_coverTimer <= 0.0f;
}

// ヒントのきっかけを見張り、出しているヒントの残り時間を進め、間を空けて次のヒントを取り出す。
// realSeconds=前のフレームからの実時間(秒)。GameScene.cpp の update から毎フレーム呼ばれる
void GameScene::UpdateHints(float realSeconds)
{
    if (m_phase == GamePhase::Practice || m_phase == GamePhase::Match)
    {
        m_hintPhaseTime += realSeconds;
    }
    if (!GameSession::IsHintsEnabled())
    {
        return;
    }
    const bool canShow = CanShowHint();

    // きっかけ: 少し落ち着いたら陣営の得意技、%が高くなったら%の意味
    if (canShow)
    {
        if (m_hintPhaseTime > kHintFirstDelay)
        {
            if (m_player->GetTeam() == PlayerTeam::Gun)    ShowHint(HintId::GunCharge);
            if (m_player->GetTeam() == PlayerTeam::Shield) ShowHint(HintId::ShieldTackle);
        }
        if (m_player->GetKnockPct() >= kHintKnockPct) ShowHint(HintId::KnockHigh);
    }

    if (m_hintCurrent >= 0)
    {
        // 出しているヒントの時間は、見えている間だけ減らす(やられて見えない間に消えてしまわないように)
        if (canShow)
        {
            m_hintTimer -= realSeconds;
            if (m_hintTimer <= 0.0f)
            {
                m_hintCurrent = -1;
                m_hintTimer = kHintGapSeconds;  // ここからは次のヒントまでの間
            }
        }
        return;
    }

    // 次のヒントまでの間を空けてから、待っている物を1つ出す
    if (m_hintTimer > 0.0f)
    {
        m_hintTimer -= realSeconds;
        return;
    }
    // (並べた後に陣営が変わった時のため、今の陣営に合う物から出す。合わない物は順番待ちに残す)
    const auto next = std::find_if(m_hintQueue.begin(), m_hintQueue.end(), [this](int index) { return HintFitsMyTeam(index); });
    if (canShow && next != m_hintQueue.end())
    {
        m_hintCurrent = *next;
        m_hintQueue.erase(next);
        m_hintTimer = kHintShowSeconds;
        m_hintShownAt = static_cast<float>(ImGui::GetTime());
        SoundManager::Play(Se::UiClick);  // 「ぽこっ」と出たことに気づけるように
    }
}

// 今出しているヒントを、画面の下の真ん中に「HINT」の札・押すボタンの札・一言の板で描く。
// DebugUI に登録した HUD の関数として毎フレーム呼ばれる
void GameScene::DrawHint()
{
    if (m_hintCurrent < 0 || !CanShowHint())
    {
        return;
    }
    const HintText& hint = kHints[m_hintCurrent];
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImFont* jpFont = ImGui::GetFont();                                                           // 日本語の文字
    ImFont* displayFont = DebugUI::GetDisplayFont() ? DebugUI::GetDisplayFont() : jpFont;          // 「HINT」の札(英字だけ)
    const float W = ImGui::GetIO().DisplaySize.x;
    const float H = ImGui::GetIO().DisplaySize.y;
    const float s = std::max(0.6f, H / 1080.0f) * 1.15f;  // 画面の高さに合わせる(HUDを大きくしたのに合わせて少し大きめ)

    // 出る時は下からぽよんと上がり、消える前の0.4秒で薄くなる
    const float age = static_cast<float>(ImGui::GetTime()) - m_hintShownAt;
    const float rise = PopUI::Bounce(std::min(1.0f, age / 0.35f));
    const float alpha = std::min(std::clamp(age / 0.15f, 0.0f, 1.0f), std::clamp(m_hintTimer / 0.4f, 0.0f, 1.0f));

    const bool pad = CInputManager::GetInstance().IsPadLastUsed();  // 最後に触ったのがパッドなら、パッドのボタン名
    const char* chip = pad ? hint.padChip : hint.keyChip;
    const float chipSize = 24.0f * s;  // 札の文字の大きさ
    const float textSize = 26.0f * s;  // 一言の文字の大きさ
    const ImVec2 chipTs = PopUI::TextSize(jpFont, chipSize, chip);
    const ImVec2 chipBox(chipTs.x + chipSize * 1.1f, chipTs.y + chipSize * 0.36f);  // PopUI::Pillが描く札の大きさ
    const ImVec2 textTs = PopUI::TextSize(jpFont, textSize, hint.text);
    const float padX = 20.0f * s;  // 板の左右の余白
    const float gap = 14.0f * s;   // 札と一言の間
    const float boxH = std::max(chipBox.y, textTs.y) + 22.0f * s;
    const float boxW = padX * 2.0f + chipBox.x + gap + textTs.x;

    // 画面の下の真ん中(左下の武器・右下のダッシュの間)。自分のキャラの胴に重なりすぎないよう、足元くらいの高さ
    const ImVec2 center(W * 0.5f, H * 0.865f + (1.0f - rise) * 40.0f * s);
    const ImVec2 p0(center.x - boxW * 0.5f, center.y - boxH * 0.5f);
    const ImVec2 p1(center.x + boxW * 0.5f, center.y + boxH * 0.5f);
    PopUI::Panel(dl, p0, p1, PopUI::WithAlpha(PopUI::Grape, 0.95f), boxH * 0.5f, 3.5f * s, PopUI::White, alpha);

    // 左上の角に「HINT」の札(ステッカーのように少しはみ出させる)。
    // 文字の大きさは 22px(これより小さいと読めない)。文字を濃い色にすると縁取りと同じ色でつぶれて読めないので、白い文字にする
    PopUI::PillCentered(dl, displayFont, 22.0f * s, ImVec2(p0.x + padX + 34.0f * s, p0.y - 6.0f * s), PopUI::Lemon, PopUI::Cream, "HINT", alpha);

    // 押すボタンの札と、一言
    PopUI::Pill(dl, jpFont, chipSize, ImVec2(p0.x + padX, center.y - chipBox.y * 0.5f), hint.color, PopUI::Cream, chip, alpha);
    PopUI::Text(dl, jpFont, textSize, ImVec2(p0.x + padX + chipBox.x + gap, center.y - textTs.y * 0.5f), PopUI::Cream, hint.text, -1.0f, PopUI::Ink, alpha);

    // 板の下のふちに、残り時間の細い線
    const float remain = std::clamp(m_hintTimer / kHintShowSeconds, 0.0f, 1.0f);
    const float lineW = (boxW - boxH) * remain;
    dl->AddLine(ImVec2(center.x - lineW * 0.5f, p1.y - 5.0f * s), ImVec2(center.x + lineW * 0.5f, p1.y - 5.0f * s), PopUI::WithAlpha(PopUI::Lemon, alpha * 0.9f), 3.0f * s);
}

// ---------- 決着後の結果画面 ----------
// 決着後の結果画面を、画面の部品ごとの関数で順に描く(描く順番 = 重なる順番)。
// DebugUI に登録した HUD の関数として毎フレーム呼ばれ、結果画面の間(IsResultScreen)だけ描く
void GameScene::DrawResultScreen()
{
    if (!IsResultScreen())
    {
        return;
    }
    // ロビーへ戻る暗転が真っ黒になったら(進みが3割を過ぎたら)、結果画面は消す(暗転の「LOBBY」の文字を隠さないように)
    const float coverProgress = (m_coverTimer > 0.0f && m_coverDuration > 0.0f) ? 1.0f - (m_coverTimer / m_coverDuration) : -1.0f;
    if (coverProgress >= 0.3f)
    {
        return;
    }

    ResultFrame f = MakeResultFrame(coverProgress);  // 画面の大きさ・時刻・勝ち負け
    StartResultScreenOnce(f);                        // 出始めの1回だけ: 時刻を覚えて、勝った時は紙吹雪を用意する
    f.t = f.now - m_resultShownAt;                   // 結果画面を出してからの秒

    DrawResultBackground(f);       // 暗くして、見出しの後ろに回る光の筋
    DrawResultTitle(f);            // VICTORY! / DEFEAT... と、何で決まったか
    DrawResultTeamCards(f);        // 陣営ごとのカード(名簿・数字・MVP)
    DrawResultReturnCountdown(f);  // ロビーへ戻るまでの秒
    DrawResultConfetti(f);         // 紙吹雪
    DrawResultCoverOverlay(f);     // ロビーへ戻る暗転を、結果画面の上にも重ねる
}

// 結果画面の部品が使う値をまとめて作る(coverProgress=ロビーへ戻る暗転の進み 0〜1。-1=暗転していない)
GameScene::ResultFrame GameScene::MakeResultFrame(float coverProgress)
{
    ResultFrame f;
    f.coverProgress = coverProgress;
    f.dl = ImGui::GetForegroundDrawList();
    f.jpFont = ImGui::GetFont();                                                         // 名前・日本語
    f.displayFont = DebugUI::GetDisplayFont() ? DebugUI::GetDisplayFont() : f.jpFont;    // 見出し・数字(英数字だけ)
    f.W = ImGui::GetIO().DisplaySize.x;
    f.H = ImGui::GetIO().DisplaySize.y;
    f.s = std::max(0.5f, f.H / 1080.0f);                                  // 画面の高さに合わせた倍率
    f.now = static_cast<float>(ImGui::GetTime());                         // 実時間(決着のスローに関係なく進む)
    f.dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.05f);             // 紙吹雪を動かす時間(秒。止まった後に大きく飛ばないよう 0.05 まで)
    // 勝った陣営と、自分から見た勝ち負け(観戦の人は勝ちと同じ演出)。m_matchWinner は 1=銃の陣営・2=盾の陣営の勝ち
    f.winnerTeam = (m_matchWinner == 1) ? static_cast<int>(PlayerTeam::Gun) : static_cast<int>(PlayerTeam::Shield);
    const PlayerTeam myTeam = m_player->GetTeam();
    f.spectator = (myTeam == PlayerTeam::Neutral);
    f.won = f.spectator || static_cast<int>(myTeam) == f.winnerTeam;
    f.winColor = ResultTeamColor(f.winnerTeam);
    f.titleCenter = ImVec2(f.W * 0.5f, f.H * 0.17f);
    return f;
}

// 結果画面で使う陣営の色(銃の陣営=ピーチ色、盾の陣営=空色)
ImU32 GameScene::ResultTeamColor(int team)
{
    return (team == static_cast<int>(PlayerTeam::Gun)) ? PopUI::Peach : PopUI::Sky;
}

// 結果画面の出始めの1回だけ(m_resultShownAt がまだ負の時): 時刻を覚えて、勝った時は紙吹雪を用意する。
// 紙吹雪は、画面の上の外から降る110枚と、左右の下の角からクラッカーのように斜め上へ飛び出す45枚ずつ(速さはピクセル/秒)
void GameScene::StartResultScreenOnce(const ResultFrame& f)
{
    const float W = f.W;  // 画面の幅
    const float H = f.H;  // 画面の高さ
    const float s = f.s;  // 画面の高さに合わせた倍率
    const float now = f.now;  // 実時間
    constexpr float kPi = 3.14159265f;
    const bool won = f.won;  // 自分から見て勝ったか(観戦の人は勝ちと同じ演出)

    if (m_resultShownAt < 0.0f)
    {
        m_resultShownAt = now;
        m_resultMvpSounded = false;
        m_confetti.clear();
        if (won)
        {
            const ImU32 palette[] = { PopUI::Pink, PopUI::Lemon, PopUI::Mint, PopUI::Sky, PopUI::Peach, PopUI::Lavender };
            // 1枚作る(x・y=出す所、vx・vy=最初の速さ)。向き・回る速さ・大きさ・揺れの時・色はでたらめに決める
            auto make = [&](float x, float y, float vx, float vy)
                {
                    Confetti c;
                    c.x = x; c.y = y; c.vx = vx; c.vy = vy;
                    c.angle = Random::Float01() * kPi * 2.0f;
                    c.spin = (Random::Float01() - 0.5f) * 12.0f;
                    c.w = (8.0f + Random::Float01() * 7.0f) * s;
                    c.h = (4.0f + Random::Float01() * 4.0f) * s;
                    c.sway = Random::Float01() * kPi * 2.0f;
                    c.color = palette[Random::Int(6)];
                    m_confetti.push_back(c);
                };
            for (int i = 0; i < 110; i++) make(Random::Float01() * W, -Random::Float01() * H * 0.9f - 20.0f * s, (Random::Float01() - 0.5f) * 60.0f * s, 200.0f * s);
            for (int side = 0; side < 2; side++)
            {
                const float dir = side == 0 ? 1.0f : -1.0f;  // 左の筒は右上へ、右の筒は左上へ
                for (int i = 0; i < 45; i++)
                {
                    make(side == 0 ? 0.0f : W, H, dir * (250.0f + Random::Float01() * 550.0f) * s, -(900.0f + Random::Float01() * 650.0f) * s);
                }
            }
            SoundManager::Play(Se::Blast);  // クラッカーの「ぽん」
        }
    }
}

// --- 背景: さらに暗くして、見出しの後ろに回る光の筋(見出しの真ん中から放射状に、扇形の三角を1本おきに塗る) ---
void GameScene::DrawResultBackground(const ResultFrame& f)
{
    const float W = f.W;  // 画面の幅
    const float H = f.H;  // 画面の高さ
    const float t = f.t;  // 結果画面を出してからの秒
    ImDrawList* dl = f.dl;  // 一番手前の描画リスト
    constexpr float kPi = 3.14159265f;
    const bool won = f.won;  // 自分から見て勝ったか(観戦の人は勝ちと同じ演出)
    const ImVec2 titleCenter = f.titleCenter;  // 見出しの真ん中

    dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(W, H), PopUI::WithAlpha(PopUI::Ink, 0.45f * std::min(1.0f, t / 0.3f)));
    constexpr int kRays = 20;          // 光の筋の数(1本おきに塗る)
    const float reach = W * 0.8f;      // 筋の長さ(画面の端まで届く)
    const float spin = t * 0.2f;       // ゆっくり回す(0.2ラジアン/秒)
    const ImU32 rayColor = PopUI::WithAlpha(won ? PopUI::Lemon : PopUI::Lavender, (won ? 0.16f : 0.07f) * std::min(1.0f, t / 0.4f));  // 勝ちは明るい黄、負けは控えめなラベンダー
    for (int i = 0; i < kRays; i += 2)
    {
        const float a0 = spin + kPi * 2.0f * static_cast<float>(i) / kRays;
        const float a1 = a0 + kPi * 2.0f / kRays;
        dl->AddTriangleFilled(titleCenter, ImVec2(titleCenter.x + std::cos(a0) * reach, titleCenter.y + std::sin(a0) * reach),
            ImVec2(titleCenter.x + std::cos(a1) * reach, titleCenter.y + std::sin(a1) * reach), rayColor);
    }
}

// --- 見出し: 勝ちはぴょこぴょこ弾む。負けはぷるぷる震えてから、しょんぼり沈む ---
void GameScene::DrawResultTitle(const ResultFrame& f)
{
    const float W = f.W;  // 画面の幅
    const float s = f.s;  // 画面の高さに合わせた倍率
    const float t = f.t;  // 結果画面を出してからの秒
    ImDrawList* dl = f.dl;  // 一番手前の描画リスト
    ImFont* jpFont = f.jpFont;  // 名前・日本語
    ImFont* displayFont = f.displayFont;  // 見出し・数字(英数字だけ)
    const int winnerTeam = f.winnerTeam;  // 勝った陣営
    const bool spectator = f.spectator;  // 観戦の人か
    const bool won = f.won;  // 自分から見て勝ったか(観戦の人は勝ちと同じ演出)
    const ImU32 winColor = f.winColor;  // 勝った陣営の色
    const ImVec2 titleCenter = f.titleCenter;  // 見出しの真ん中

    const char* title = spectator ? (winnerTeam == static_cast<int>(PlayerTeam::Gun) ? "GUN TEAM WINS!" : "SHIELD TEAM WINS!")
                                  : (won ? "VICTORY!" : "DEFEAT...");
    const ImU32 titleColor = spectator ? winColor : (won ? PopUI::Mint : PopUI::Coral);
    const float pop = PopUI::Bounce(std::min(1.0f, t / 0.45f));  // 出た時に膨らむ
    float size = 124.0f * s * (0.35f + 0.65f * pop);
    ImVec2 c = titleCenter;
    if (won)
    {
        c.y -= std::abs(std::sin(t * 3.2f)) * 10.0f * s;  // ぴょこぴょこ
    }
    else
    {
        const float shiver = std::max(0.0f, 0.9f - t);              // 最初の0.9秒だけ震える
        c.x += std::sin(t * 70.0f) * shiver * 12.0f * s;
        c.y += std::min(1.0f, t / 1.6f) * 16.0f * s;                // ゆっくり沈む
        size *= 1.0f - 0.06f * std::min(1.0f, t / 1.6f);             // 少ししぼむ
    }
    PopUI::StickerTextCentered(dl, displayFont, size, c, titleColor, title);

    // 何で決まったか(日本語の札)
    const char* sub = (winnerTeam == static_cast<int>(PlayerTeam::Gun)) ? "銃の陣営が拠点を制圧した!" : "盾の陣営が守り切った!";
    const float subAlpha = std::clamp((t - 0.3f) / 0.25f, 0.0f, 1.0f);
    PopUI::PillCentered(dl, jpFont, 30.0f * s, ImVec2(W * 0.5f, titleCenter.y + 96.0f * s), winColor, PopUI::Cream, sub, subAlpha);
}

// 戦績から、陣営ごとの名簿(活躍の点の高い順)と、MVP(活躍の点が一番高い人。同点なら勝った陣営の人)を作る。
// MVP は点が0なら出さない(rt.mvpScore が0のまま)
GameScene::ResultTeams GameScene::BuildResultTeams(int winnerTeam)
{
    ResultTeams rt;
    int mvpTeam = -1;  // MVPの人の陣営
    for (const auto& [id, stats] : m_matchStats)
    {
        int index = -1;
        if (stats.team == static_cast<int>(PlayerTeam::Gun))         index = 0;
        else if (stats.team == static_cast<int>(PlayerTeam::Shield)) index = 1;
        if (index < 0) continue;  // 観戦の人は載せない
        const int score = ActivityScore(stats);  // 活躍の点(途中のスコアの並び順と同じ数え方)
        rt.teams[index].push_back({ id, stats, score });
        if (score > rt.mvpScore || (score == rt.mvpScore && score > 0 && stats.team == winnerTeam && mvpTeam != winnerTeam))
        {
            rt.mvpScore = score; rt.mvpId = id; mvpTeam = stats.team;
        }
    }
    for (auto& list : rt.teams)
    {
        std::sort(list.begin(), list.end(), [](const ResultRow& a, const ResultRow& b) { return a.score > b.score; });
    }
    return rt;
}

// --- 陣営ごとのカード(左=銃の陣営、右=盾の陣営)。2枚とも同じ大きさにし、高さは人数の多い方に合わせる ---
void GameScene::DrawResultTeamCards(const ResultFrame& f)
{
    const ResultTeams rt = BuildResultTeams(f.winnerTeam);
    ResultCardLayout L;
    L.cardW = std::min(f.W * 0.42f, 600.0f * f.s);   // カードの幅
    L.cardGap = 40.0f * f.s;                          // カードとカードの間
    L.headerH = 62.0f * f.s;                          // 陣営名の帯の高さ
    L.columnHeaderH = 34.0f * f.s;                    // 「撃破」などの見出しの段
    L.rowH = 46.0f * f.s;                             // 1人分の段
    const size_t maxRows = std::max<size_t>(1, std::max(rt.teams[0].size(), rt.teams[1].size()));
    L.cardH = L.headerH + L.columnHeaderH + L.rowH * static_cast<float>(maxRows) + 20.0f * f.s;
    L.cardTop = f.H * 0.34f;
    L.columnW = std::min(88.0f * f.s, L.cardW * 0.15f);  // 数字の列の幅
    L.innerPad = 22.0f * f.s;                            // カードの左右の余白
    L.mvpAt = 1.5f;                                      // MVPの札を出す時刻(結果画面を出してからの秒。全員の段が出そろってから)
    for (int ti = 0; ti < 2; ti++)
    {
        DrawResultTeamCard(f, L, rt, ti);
    }
}

// 陣営のカード1枚(ti: 0=銃の陣営, 1=盾の陣営)。下からぽよんと出し、1人ずつ右から滑り込ませる。
// 「板と帯 → 王冠と WIN! → 列の見出し → 1人分の段」の順に描く(王冠から後の部品は、この下に同じ順で並ぶ)
void GameScene::DrawResultTeamCard(const ResultFrame& f, const ResultCardLayout& L, const ResultTeams& rt, int ti)
{
    const float W = f.W;  // 画面の幅
    const float s = f.s;  // 画面の高さに合わせた倍率
    const float t = f.t;  // 結果画面を出してからの秒
    ImDrawList* dl = f.dl;  // 一番手前の描画リスト
    ImFont* displayFont = f.displayFont;  // 見出し・数字(英数字だけ)
    const int team = (ti == 0) ? static_cast<int>(PlayerTeam::Gun) : static_cast<int>(PlayerTeam::Shield);
    const bool isWinner = (team == f.winnerTeam);

    ResultCardPlace c;  // このカードの置き場所と色
    c.color = ResultTeamColor(team);

    // カードは少しずらして、下からぽよんと出す(銃は0.35秒、盾は0.47秒から、0.4秒かけて60px下から上がる)
    const float start = 0.35f + 0.12f * static_cast<float>(ti);
    const float p = std::clamp((t - start) / 0.4f, 0.0f, 1.0f);
    if (p <= 0.0f) return;  // まだ出す時刻でない
    const float rise = (1.0f - PopUI::Bounce(p)) * 60.0f * s;
    c.alpha = std::min(1.0f, p * 2.0f);
    const float left = (ti == 0) ? (W * 0.5f - L.cardGap * 0.5f - L.cardW) : (W * 0.5f + L.cardGap * 0.5f);
    c.c0 = ImVec2(left, L.cardTop + rise);
    c.c1 = ImVec2(left + L.cardW, c.c0.y + L.cardH);
    const float rounding = 22.0f * s;

    // 板(勝った方は陣営の色を混ぜて明るく、黄色いふち。負けた方は沈んだ色)
    PopUI::Panel(dl, c.c0, c.c1, isWinner ? PopUI::Mix(c.color, PopUI::Grape, 0.6f) : PopUI::GrapeDeep, rounding,
        (isWinner ? 5.0f : 3.0f) * s, isWinner ? PopUI::Lemon : PopUI::WithAlpha(PopUI::White, 0.7f), c.alpha);
    // 上の帯に陣営の色と名前
    dl->AddRectFilled(ImVec2(c.c0.x + 4.0f * s, c.c0.y + 4.0f * s), ImVec2(c.c1.x - 4.0f * s, c.c0.y + L.headerH), PopUI::WithAlpha(c.color, c.alpha),
        rounding - 4.0f * s, ImDrawFlags_RoundCornersTop);
    const char* teamName = (ti == 0) ? "GUN TEAM" : "SHIELD TEAM";
    const float nameSize = 34.0f * s;
    const ImVec2 teamTs = PopUI::TextSize(displayFont, nameSize, teamName);
    PopUI::Text(dl, displayFont, nameSize, ImVec2(c.c0.x + L.innerPad, c.c0.y + (L.headerH - teamTs.y) * 0.5f + 2.0f * s), PopUI::Cream, teamName, -1.0f, PopUI::Ink, c.alpha);

    if (isWinner)
    {
        DrawResultCrown(f, L, c);  // 勝った方: 左上の角に王冠、帯の右に「WIN!」の札
    }

    // 数字の列の見出し
    c.columnsLeft = c.c1.x - L.innerPad - L.columnW * 4.0f;
    float y = c.c0.y + L.headerH + 6.0f * s;
    DrawResultColumnHeaders(f, L, c, y);
    y += L.columnHeaderH;

    const auto& teams = rt.teams;  // 陣営ごとの名簿(0=銃, 1=盾)
    if (teams[ti].empty())
    {
        PopUI::Text(dl, f.jpFont, 24.0f * s, ImVec2(c.c0.x + L.innerPad, y + 8.0f * s), PopUI::WithAlpha(PopUI::Cream, 0.6f), "(だれもいない)", -1.0f, PopUI::Ink, c.alpha);
        return;
    }

    // 1人ずつ、右から滑り込ませる(カードが出始めて0.3秒後から、0.1秒ずつずらす)
    for (size_t r = 0; r < teams[ti].size(); r++)
    {
        const float rowStart = start + 0.3f + 0.1f * static_cast<float>(r);
        const float rp = std::clamp((t - rowStart) / 0.3f, 0.0f, 1.0f);
        if (rp <= 0.0f) { y += L.rowH; continue; }
        DrawResultRow(f, L, c, rt, teams[ti][r], y, rp);
        y += L.rowH;
    }
}

// 勝った方のカード: 左上の角に王冠、帯の右に「WIN!」の札(どちらもぴょこぴょこ動かす)
void GameScene::DrawResultCrown(const ResultFrame& f, const ResultCardLayout& L, const ResultCardPlace& c)
{
    const float s = f.s;
    const float t = f.t;
    ImDrawList* dl = f.dl;
    const float alpha = c.alpha;
    const float bob = std::sin(t * 4.0f) * 3.0f * s;
    const float cw = 58.0f * s, ch = 42.0f * s;  // 王冠の幅と高さ
    const ImVec2 cc(c.c0.x + 6.0f * s, c.c0.y - 8.0f * s + bob);  // 王冠の真ん中(カードの左上の角に少しはみ出す)
    // 王冠のふち: 左下 → 左の先 → 谷 → 真ん中の先 → 谷 → 右の先 → 右下
    const ImVec2 outline[7] = {
        ImVec2(cc.x - cw * 0.5f, cc.y + ch * 0.5f), ImVec2(cc.x - cw * 0.5f, cc.y - ch * 0.5f), ImVec2(cc.x - cw * 0.25f, cc.y - ch * 0.12f),
        ImVec2(cc.x, cc.y - ch * 0.5f), ImVec2(cc.x + cw * 0.25f, cc.y - ch * 0.12f), ImVec2(cc.x + cw * 0.5f, cc.y - ch * 0.5f),
        ImVec2(cc.x + cw * 0.5f, cc.y + ch * 0.5f) };
    const ImU32 gold = PopUI::WithAlpha(PopUI::Lemon, alpha);
    // 凹んだ形なので(ImGui の塗りは凸の形しか正しく塗れない)、下の四角と3つの三角に分けて塗る
    dl->AddRectFilled(ImVec2(cc.x - cw * 0.5f, cc.y - ch * 0.12f), ImVec2(cc.x + cw * 0.5f, cc.y + ch * 0.5f), gold);
    dl->AddTriangleFilled(outline[1], ImVec2(cc.x - cw * 0.5f, cc.y - ch * 0.12f), outline[2], gold);
    dl->AddTriangleFilled(outline[2], outline[3], outline[4], gold);
    dl->AddTriangleFilled(outline[4], outline[5], ImVec2(cc.x + cw * 0.5f, cc.y - ch * 0.12f), gold);
    dl->AddPolyline(outline, 7, PopUI::WithAlpha(PopUI::Ink, alpha), ImDrawFlags_Closed, 3.0f * s);
    for (int k = 1; k <= 5; k += 2) dl->AddCircleFilled(outline[k], 5.0f * s, PopUI::WithAlpha(PopUI::Pink, alpha));  // 先の玉
    dl->AddCircleFilled(ImVec2(cc.x, cc.y + ch * 0.2f), 6.0f * s, PopUI::WithAlpha(PopUI::Pink, alpha));            // 真ん中の宝石

    const float winPop = 1.0f + 0.08f * std::sin(t * 6.0f);
    PopUI::PillCentered(dl, f.displayFont, 26.0f * s * winPop, ImVec2(c.c1.x - L.innerPad - 40.0f * s, c.c0.y + L.headerH * 0.5f + bob), PopUI::Pink, PopUI::Cream, "WIN!", alpha);
}

// 数字の列の見出し(撃破・盾破壊・パリィ・やられ)。y は見出しを書く高さ
void GameScene::DrawResultColumnHeaders(const ResultFrame& f, const ResultCardLayout& L, const ResultCardPlace& c, float y)
{
    static const char* const headers[4] = { "撃破", "盾破壊", "パリィ", "やられ" };  // 数字の列の見出し
    const float s = f.s;
    for (int k = 0; k < 4; k++)
    {
        const ImVec2 hs = PopUI::TextSize(f.jpFont, 19.0f * s, headers[k]);
        PopUI::Text(f.dl, f.jpFont, 19.0f * s, ImVec2(c.columnsLeft + L.columnW * (k + 0.5f) - hs.x * 0.5f, y), PopUI::Lighten(PopUI::Lavender, 0.35f), headers[k], -1.0f, PopUI::Ink, c.alpha);
    }
}

// 1人分の段(名前・MVP の札・数字)。rowY=段の上の端(ピクセル)、rp=右から滑り込む途中の割合(0〜1)。
// MVP の札を初めて出したフレームに、1回だけ効果音を鳴らす
void GameScene::DrawResultRow(const ResultFrame& f, const ResultCardLayout& L, const ResultCardPlace& c, const ResultTeams& rt, const ResultRow& row, float rowY, float rp)
{
    const float s = f.s;
    const float t = f.t;
    ImDrawList* dl = f.dl;
    ImFont* jpFont = f.jpFont;
    ImFont* displayFont = f.displayFont;
    const float rowH = L.rowH;
    const float slide = (1.0f - PopUI::Bounce(rp)) * 40.0f * s;
    const float ra = std::min(c.alpha, rp * 2.0f);
    const float x0 = c.c0.x + L.innerPad + slide;  // 名前を書き始める所(滑り込む分だけ右から)

    // 自分の段はピンクの下地
    if (row.id == m_myPlayerId)
    {
        dl->AddRectFilled(ImVec2(c.c0.x + 10.0f * s + slide, rowY + 2.0f * s), ImVec2(c.c1.x - 10.0f * s + slide, rowY + rowH - 4.0f * s),
            PopUI::WithAlpha(PopUI::Pink, 0.4f * ra), (rowH - 6.0f * s) * 0.5f);
    }
    const std::string name = row.stats.name.empty() ? std::string("(名無し)") : row.stats.name;
    const float nameFs = 26.0f * s;
    const ImVec2 nameTs = PopUI::TextSize(jpFont, nameFs, name.c_str());
    PopUI::Text(dl, jpFont, nameFs, ImVec2(x0, rowY + (rowH - nameTs.y) * 0.5f - 2.0f * s), PopUI::Lighten(c.color, 0.3f), name.c_str(), -1.0f, PopUI::Ink, ra);

    // MVPの札(名前の右。全員が出そろってから、ぽよんと出す)
    if (row.id == rt.mvpId && rt.mvpScore > 0 && t >= L.mvpAt)
    {
        const float mp = PopUI::Bounce(std::min(1.0f, (t - L.mvpAt) / 0.35f));
        const float mvpFs = 20.0f * s * (0.3f + 0.7f * mp) * (1.0f + 0.06f * std::sin(t * 7.0f));
        const float maxX = c.columnsLeft - 40.0f * s;  // 数字の列に重ならない所まで
        const float mx = std::min(x0 + nameTs.x + 44.0f * s, maxX);
        PopUI::PillCentered(dl, displayFont, mvpFs, ImVec2(mx, rowY + rowH * 0.5f - 2.0f * s), PopUI::Lemon, PopUI::Cream, "MVP", ra);  // 白い文字(濃い色は縁取りでつぶれる)
        if (!m_resultMvpSounded)
        {
            m_resultMvpSounded = true;
            SoundManager::Play(Se::Pickup);  // 「きらん」
        }
    }

    // 数字(0は薄く出して、活躍した所が目立つようにする)
    const int values[4] = { row.stats.kills, row.stats.shieldBreaks, row.stats.parries, row.stats.deaths };
    for (int k = 0; k < 4; k++)
    {
        char number[16];
        snprintf(number, sizeof(number), "%d", values[k]);
        const float fs = 28.0f * s;
        const ImVec2 ns = PopUI::TextSize(displayFont, fs, number);
        const bool zero = (values[k] == 0);
        PopUI::Text(dl, displayFont, fs, ImVec2(c.columnsLeft + slide + L.columnW * (k + 0.5f) - ns.x * 0.5f, rowY + (rowH - ns.y) * 0.5f),
            zero ? PopUI::Lavender : PopUI::Cream, number, -1.0f, PopUI::Ink, ra * (zero ? 0.55f : 1.0f));
    }
}

// --- ロビーへ戻るまでの秒(結果画面を出して1秒後から、画面の下に出す) ---
void GameScene::DrawResultReturnCountdown(const ResultFrame& f)
{
    const float W = f.W;  // 画面の幅
    const float H = f.H;  // 画面の高さ
    const float s = f.s;  // 画面の高さに合わせた倍率
    const float t = f.t;  // 結果画面を出してからの秒
    ImDrawList* dl = f.dl;  // 一番手前の描画リスト
    ImFont* jpFont = f.jpFont;  // 名前・日本語

    if (t > 1.0f && m_matchEndReturnTimer > 0.0f)
    {
        char back[64];
        snprintf(back, sizeof(back), "ロビーへ戻るまで %d", static_cast<int>(std::ceil(m_matchEndReturnTimer)));
        const float ba = std::clamp((t - 1.0f) / 0.3f, 0.0f, 1.0f);
        PopUI::PillCentered(dl, jpFont, 24.0f * s, ImVec2(W * 0.5f, H * 0.93f), PopUI::Grape, PopUI::Cream, back, ba);
    }
}

// --- 紙吹雪: 落ちる速さに上限をつけて、ひらひら揺らしながら降らせる ---
void GameScene::DrawResultConfetti(const ResultFrame& f)
{
    const float H = f.H;  // 画面の高さ
    const float s = f.s;  // 画面の高さに合わせた倍率
    const float dt = f.dt;  // 紙吹雪を動かす時間
    ImDrawList* dl = f.dl;  // 一番手前の描画リスト

    const float gravity = 1400.0f * s;   // 下へ引く強さ(ピクセル/秒²)
    const float fallMax = 210.0f * s;    // 紙なので、これより速くは落ちない(ピクセル/秒)
    for (Confetti& c : m_confetti)
    {
        c.vy = std::min(c.vy + gravity * dt, fallMax);
        c.vx *= std::max(0.0f, 1.0f - 1.6f * dt);  // 横の勢いは空気で弱まる
        c.sway += dt * 3.0f;
        c.x += (c.vx + std::sin(c.sway) * 45.0f * s) * dt;
        c.y += c.vy * dt;
        c.angle += c.spin * dt;

        // 紙がくるくる裏返るように、縦の長さを伸び縮みさせる
        const float flip = 0.25f + 0.75f * std::abs(std::cos(c.sway * 1.7f));
        // 幅 w・高さ h の四角の4つの角を、angle だけ回して置く
        const float ca = std::cos(c.angle), sa = std::sin(c.angle);
        const float hw = c.w * 0.5f, hh = c.h * 0.5f * flip;
        const ImVec2 q[4] = {
            ImVec2(c.x + (-hw) * ca - (-hh) * sa, c.y + (-hw) * sa + (-hh) * ca),
            ImVec2(c.x + ( hw) * ca - (-hh) * sa, c.y + ( hw) * sa + (-hh) * ca),
            ImVec2(c.x + ( hw) * ca - ( hh) * sa, c.y + ( hw) * sa + ( hh) * ca),
            ImVec2(c.x + (-hw) * ca - ( hh) * sa, c.y + (-hw) * sa + ( hh) * ca) };
        dl->AddQuadFilled(q[0], q[1], q[2], q[3], c.color);
    }
    // 画面の下へ抜けた紙は消す
    m_confetti.erase(std::remove_if(m_confetti.begin(), m_confetti.end(), [H, s](const Confetti& c) { return c.y > H + 40.0f * s && c.vy > 0.0f; }),
        m_confetti.end());
}

// ロビーへ戻る暗転が濃くなっていく間は、結果画面の上にも同じ濃さで重ねる
// (暗転の関数は先に登録されていて、そのままだと結果画面の後ろに隠れてしまうので)
void GameScene::DrawResultCoverOverlay(const ResultFrame& f)
{
    const float W = f.W;  // 画面の幅
    const float H = f.H;  // 画面の高さ
    ImDrawList* dl = f.dl;  // 一番手前の描画リスト
    const float coverProgress = f.coverProgress;  // ロビーへ戻る暗転の進み(-1=暗転していない)

    if (coverProgress >= 0.0f)
    {
        const float coverAlpha = coverProgress / 0.3f;  // 進みの3割で真っ黒(DrawResultScreen はその時に結果画面を消す)
        dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(W, H), IM_COL32(0, 0, 0, static_cast<int>((m_coverFullBlack ? 255 : 235) * coverAlpha)));
    }
}


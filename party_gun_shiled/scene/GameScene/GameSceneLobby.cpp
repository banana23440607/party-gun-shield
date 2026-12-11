// GameSceneの部品: ロビーの決まり: ステージに並ぶ人・ホストの決め方・準備OKと試合開始のキー・デモの自動開始。
// ロビーの画面(札・オプション・戦績・キャラ選び)は GameSceneLobbyHud.cpp
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// ---------- ロビーのステージ(ロビーの間、遊び場の外の空に全員を横一列に並べて見せる) ----------
namespace
{
    constexpr float kLobbySpacing = 2.4f;  // ステージで並ぶ人と人の間(m。大きいモデルでもぶつからない幅)
}

// その相手をロビーのステージに並べるか(ロビー中で、観戦でなく、練習に行っていない人)
bool GameScene::ShowInLobby(const PlayerState& s) const
{
    return m_phase == GamePhase::LobbyMenu && s.team != static_cast<int>(PlayerTeam::Neutral) && !s.isPracticing;
}

// 毎フレーム: ステージに並ぶ人のIDを、並ぶ順に m_lobbyLineup へ入れ直す(ロビー以外では空にする)
void GameScene::UpdateLobbyLineup()
{
    m_lobbyLineup.clear();
    if (m_phase != GamePhase::LobbyMenu) return;
    // 入った時刻の順(同じならidの小さい順)。誰の画面でも同じ並びになる
    std::vector<std::pair<long long, int>> order;
    if (m_player->GetTeam() != PlayerTeam::Neutral) order.push_back({ m_myConnectedAtEpochMs, m_myPlayerId });
    for (const auto& [id, state] : RemotePlayers())
    {
        if (ShowInLobby(state)) order.push_back({ state.connectedAtEpochMs, id });
    }
    std::sort(order.begin(), order.end());
    for (const auto& [at, id] : order) m_lobbyLineup.push_back(id);
}

// ステージの真ん中の位置(ワールド座標、m)
Vector3 GameScene::LobbyStageCenter() const
{
    return Vector3(0.0f, 0.0f, MapLayout::InteriorSouthZ() - 30.0f);  // 遊び場の南の柵から30m外の空
}

// ステージの半径(m)。並ぶ人数が多いほど広げる(最小4.5m)
float GameScene::LobbyStageRadius() const
{
    const int count = std::max(1, static_cast<int>(m_lobbyLineup.size()));
    return std::max(4.5f, (count - 1) * kLobbySpacing * 0.5f + 2.2f);
}

// そのIDの人がステージで立つ位置(足元、m)。並んでいない人はステージの真ん中
Vector3 GameScene::LobbySlotOf(int id) const
{
    const auto it = std::find(m_lobbyLineup.begin(), m_lobbyLineup.end(), id);
    if (it == m_lobbyLineup.end()) return LobbyStageCenter();
    const int count = static_cast<int>(m_lobbyLineup.size());
    const float index = static_cast<float>(it - m_lobbyLineup.begin());
    // 横一列(東西)。真ん中の人ほど少し前(カメラ側=南)に出して、ゆるい弧にする
    const float x = (index - (count - 1) * 0.5f) * kLobbySpacing;
    const float back = 0.04f * x * x;  // 端の人ほど奥(北)へ下げる
    return LobbyStageCenter() + Vector3(x, 0.0f, back - LobbyStageRadius() * 0.45f);  // ステージの手前寄りに並ぶ(手前の床ばかり映らないように)
}

// 自分がホスト(一番早く入った人)か。同じ時刻ならIDの小さい方が先(ConnectedEarlier)。
// ロビーの試合開始ボタンと同じ判定
bool GameScene::IsLocalHost()
{
    return LobbyHostId() == m_myPlayerId;
}

// ホスト(一番早く入った人)のID。同じ時刻ならIDの小さい人(ConnectedEarlier)。
// ロビーの名簿・舞台の名札・試合開始の判定は、どれもこの1か所の決め方を使う(画面によってホストが食い違わないように)
int GameScene::LobbyHostId()
{
    long long hostAt = m_myConnectedAtEpochMs;  // 今までで一番早い人の入った時刻(最初は自分)
    int hostId = m_myPlayerId;                  // その人のID
    for (const auto& [id, state] : RemotePlayers())
    {
        if (ConnectedEarlier(state.connectedAtEpochMs, id, hostAt, hostId)) { hostAt = state.connectedAtEpochMs; hostId = id; }
    }
    return hostId;
}

// 観戦の人の名前を「・」でつないで返す(自分も入れる。maxNames 人より多ければ「ほかN人」を付ける)。
// 観戦の人は陣営の名簿に並ばないので、ロビーの上の札と試合中の Tab の表で、だれが見ているかを出すのに使う
std::string GameScene::SpectatorNames(int maxNames)
{
    std::vector<std::string> names;
    if (m_player->GetTeam() == PlayerTeam::Neutral) names.push_back(GameSession::GetNickname() + "(自分)");
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team != static_cast<int>(PlayerTeam::Neutral)) continue;
        const std::string name = ExtractNickname(state.nickname, sizeof(state.nickname));
        names.push_back(name.empty() ? std::string("(名無し)") : name);
    }
    std::string text;
    const int shown = std::min(static_cast<int>(names.size()), std::max(maxNames, 1));
    for (int i = 0; i < shown; i++)
    {
        if (i > 0) text += "・";
        text += names[static_cast<size_t>(i)];
    }
    if (static_cast<int>(names.size()) > shown) text += "  ほか" + std::to_string(names.size() - shown) + "人";
    return text;
}

// ロビーの集まり具合: 自分がホストか・自分以外の遊ぶ人の人数・そのうち準備OKの人数・遊ぶ人の人数。
// 観戦の人は数えない(いつでも出入りでき、試合が始まるのを止めない)。
// 試合開始のキー操作(HandleLobbyKeys)と、デモの自動開始(UpdateDemoAutoStart)で同じ数え方を使う
GameScene::LobbyReadiness GameScene::CountLobbyReadiness()
{
    LobbyReadiness r{};
    r.isHost = (LobbyHostId() == m_myPlayerId);  // ホストの決め方は LobbyHostId 1か所
    if (m_player->GetTeam() != PlayerTeam::Neutral) r.players++;
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral)) continue;  // 観戦の人
        r.players++;
        r.guests++;
        if (state.isReadyForMatch) r.readyGuests++;
    }
    return r;
}

// ロビーで、準備OK(Space)と試合開始(Enter)をキーボード・パッドからも押せるようにする
void GameScene::HandleLobbyKeys()
{
    // ロビーメニュー中は、準備OK/試合開始をキーボードからも操作できるようにする。
    // マウスでのチェックボックス・ボタン操作(##Lobbyパネル)と共存させており、どちらを使ってもよい。
    // ただしニックネーム入力欄にフォーカスがある間はImGuiがキーボードを使うため、Space等を奪わないようにする
    if (m_phase != GamePhase::LobbyMenu || m_coverTimer > 0.0f || ImGui::GetIO().WantCaptureKeyboard) return;

    const LobbyReadiness lobby = CountLobbyReadiness();  // ホストか・自分以外の遊ぶ人の人数・準備OKの人数
    if (lobby.isHost)
    {
        // ホストはEnterキー(パッドはメニューボタン)で試合開始(全員の準備OKが揃っている時だけ。誤操作防止はボタン側と同じ条件にする)
        if ((CInputManager::GetInstance().IsKeyTriggered(DIK_RETURN) || CGamepad::GetInstance().IsTriggered(CGamepad::Start))
            && lobby.CanStart())
        {
            m_localWantsMatchStart = true;
        }
    }
    else
    {
        // ホスト以外はSpaceキー(パッドはメニューボタン)で準備OKを切り替える(観戦の人は準備OKがいらない)
        if (m_player->GetTeam() != PlayerTeam::Neutral && (CInputManager::GetInstance().IsKeyTriggered(DIK_SPACE) || CGamepad::GetInstance().IsTriggered(CGamepad::Start)))
        {
            m_localReadyForMatch = !m_localReadyForMatch;
        }
    }
}

// デモ起動の自動試合開始(--demo-autostart 人数)。realSeconds は実時間の秒
void GameScene::UpdateDemoAutoStart(float realSeconds)
{
    // デモ起動の自動試合開始(ランチャーの「試合を自動で始める」= --demo-autostart 人数)。
    // 動画の撮影や展示で、誰も操作しなくても試合が回り続けるようにする。ホストが、決めた人数がそろって
    // 全員の準備OKが3秒続いたら試合を始める(決着してロビーに戻ると、また3秒後に始まる)
    if (GameSession::GetDemoAutoStartPlayers() <= 0 || m_phase != GamePhase::LobbyMenu || m_coverTimer > 0.0f || m_localWantsMatchStart) return;

    const LobbyReadiness lobby = CountLobbyReadiness();  // ホストか・遊ぶ人の人数・準備OKの人数
    const bool canStart = lobby.isHost && lobby.players >= GameSession::GetDemoAutoStartPlayers() && lobby.CanStart();
    m_demoAutoStartTimer = canStart ? (m_demoAutoStartTimer + realSeconds) : 0.0f;
    if (m_demoAutoStartTimer >= 3.0f)
    {
        m_localWantsMatchStart = true;
        m_demoAutoStartTimer = 0.0f;
    }
}

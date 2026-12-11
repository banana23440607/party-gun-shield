// GameSceneの部品: 通信まわり。ほかの人の状態の読み出し・接続が切れた時のつなぎ直し・届いた合図(ブロック・パリィ)の反映・
// 自分の状態と合図の送信・往復時間(ping)の計測と回線が悪い時の知らせ・計測(--net-trace)の記録を受け持つ。
// 実際の送り受けは NetworkClient(system/Network)が行い、ここはその結果をゲームの状態へつなぐ。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// ほかの人の中にホスト(一番早く入った人。同じ時刻なら ID の小さい人)がいれば、その人の状態を outHost に写して true を返す。
// 自分がホストなら false(自分より早く入った人がいない)。倍速などホストの値を読む時に update から呼ぶ
bool GameScene::FindRemoteHost(PlayerState& outHost)
{
    // 判定に使う値なので、補間で遅らせていない最新の受信値を見る
    bool found = false;
    long long earliest = m_myConnectedAtEpochMs;
    int earliestId = m_myPlayerId;
    for (const auto& [id, state] : m_network.GetLatestRawRemotePlayers(m_myPlayerId))
    {
        if (ConnectedEarlier(state.connectedAtEpochMs, id, earliest, earliestId))
        {
            earliest = state.connectedAtEpochMs;
            earliestId = id;
            outHost = state;
            found = true;
        }
    }
    return found;
}

// ほかの人の、今描く状態(補間の遅れの分だけ過去を補間した物。自分は入らない)。
// 補間の計算は軽くないので、1フレームに1回だけ NetworkClient から作り、同じフレームの2回目からは写しを返す
const std::unordered_map<int, PlayerState>& GameScene::RemotePlayers()
{
    if (m_remoteCacheFrame != m_frameCount)
    {
        m_remoteCache = m_network.GetInterpolatedRemotePlayers(m_myPlayerId);
        m_remoteCacheFrame = m_frameCount;
    }
    return m_remoteCache;
}

// サーバーとの接続が切れたら、つなぎ直す(毎フレーム update から呼ぶ。realSeconds=倍速を掛けない実時間の秒)。
// 切れたら1秒後から3秒ごとに、最後につないだサーバーへつなぎ直す(別のスレッドで行うので、ゲームは止まらない)。
// サーバーは途中から入ってきた人にも試合の状態を送るので、つながれば試合に戻れる。
// 一度もつながっていない時(オフラインで遊んでいる時)は何もしない
void GameScene::UpdateReconnect(float realSeconds)
{
    m_hadConnection = m_hadConnection || m_network.IsConnected();
    if (m_hadConnection)
    {
        if (m_network.IsConnected())
        {
            if (m_netLost)
            {
                m_netLost = false;
                ShowOutcomeBanner("つなぎ直しました!", 0.45f, 0.85f, 0.55f);
                printf("[GameScene] サーバーへつなぎ直した(%d回目)\n", m_reconnectTries);
            }
        }
        else
        {
            if (!m_netLost)
            {
                m_netLost = true;
                m_reconnectWait = 1.0f;
                m_reconnectTries = 0;
                printf("[GameScene] サーバーとの接続が切れた。つなぎ直す\n");
            }
            if (!m_network.IsReconnecting())
            {
                m_reconnectWait -= realSeconds;
                if (m_reconnectWait <= 0.0f)
                {
                    m_reconnectTries++;
                    m_network.StartReconnect();
                    m_reconnectWait = 3.0f;
                }
            }
        }
    }
}

// 盾で受けた合図(ブロック)を、自分の盾の耐久と演出に反映する(毎フレーム update から呼ぶ)。
// senderId=弾を撃った人、targetId=ブロックした人、damage=減らす盾の耐久
void GameScene::ApplyShieldHitEvents()
{
    // 自分宛ての合図なら盾の耐久を減らす。相手の弾で自分の盾の耐久が減るのはここだけ(ほかの場所で先に減らすと二重に減る)。
    // 練習ダミーの弾と、審判なしで跳ね返ってきた自分の弾だけは合図が来ないので、BulletHitsSelf がその場で減らす
    for (const auto& notify : m_network.GetAndClearShieldHitEvents())
    {
        if (Tracing()) NetTrace::Decision(m_myPlayerId, notify.type, notify.senderId, notify.targetId, -1);  // 計測: 決まったブロックが届いた
        if (notify.senderId == m_myPlayerId && notify.targetId != m_myPlayerId && RefereeOn())
        {
            OnMyBulletResult("Block");  // 自分の弾がブロックされたと審判が決めた
        }
        if (notify.targetId == m_myPlayerId)
        {
            const bool wasBroken = m_player->IsShieldBroken();
            m_player->ApplyShieldDamage(notify.damage);
            // (ガードの上から押される分は、ここではなく別に吹っ飛ばしの合図で届く)
            ShowOutcomeBanner("ガード!", 1.0f, 0.85f, 0.2f);
            OnGuardImpact(false);
            if (!wasBroken && m_player->IsShieldBroken())
            {
                SoundManager::Play(Se::ShieldBreak);  // 自分の盾が壊れた音
                ReportMyLoss(GameEventType::ShieldBreak, notify.senderId);  // 盾を壊した人の手柄として全員へ知らせる
            }
            printf("[Shield] 被ブロックダメージ%.0f受信。残り耐久値%.0f%s\n",
                notify.damage, m_player->GetShieldDurability(),
                m_player->IsShieldBroken() ? " (破壊された！)" : "");
        }
    }
}

// パリィの合図を、戦績・演出・ご褒美に反映する(毎フレーム update から呼ぶ)。
// senderId=弾を撃った人、targetId=パリィした人
void GameScene::ApplyParryEvents()
{
    // 自分宛ての合図なら、演出を出してご褒美を受け取る(Player::OnParrySuccess: 空振りの待ち時間を消す・盾の耐久を
    // parryRewardShield の割合だけ戻す・ふっとび%を parryRewardHeal の割合だけ減らす。parryRewardHeal は既定 0 なので、ふだんは減らない)。
    // 演出が無いと、守った本人は自分がパリィできたことに気づけない
    for (const auto& notify : m_network.GetAndClearParryEvents())
    {
        if (Tracing()) NetTrace::Decision(m_myPlayerId, notify.type, notify.senderId, notify.targetId, -1);  // 計測: 決まったパリィが届いた
        if (m_phase == GamePhase::Match)
        {
            m_matchStats[notify.targetId].parries++;  // 戦績は全員の分を数える
        }
        if (notify.senderId == m_myPlayerId && notify.targetId != m_myPlayerId && RefereeOn())
        {
            OnMyBulletResult("Parry");  // 自分の弾がパリィされたと審判が決めた
        }
        if (notify.targetId == m_myPlayerId)
        {
            // 自分の画面で先に演出を出していれば(PredictMyParry の先出し。CheckOneBullet から呼ぶ)、演出は出し直さない
            if (m_predictedParryTimer > 0.0f)
            {
                m_predictedParryTimer = 0.0f;
            }
            else
            {
                OnMyParry();
            }
            m_player->OnParrySuccess();
            printf("[Shield] パリィ成功！(相手の攻撃を弾き返した)\n");
        }
    }
}

// 自分の今の状態をサーバーへ送り、このフレームで溜まった合図(発射・命中・パリィなど)も送る。
// 毎フレーム update の最後に呼ぶ(そのフレームの動きと合図が出そろってから送るため)
void GameScene::SendMyState()
{
    SRT srt = m_player->getSRT();  // 送信用に現在位置・向きを取得

    PlayerState state{};           // サーバーに送る自分の状態
    state.playerId = m_myPlayerId;
    state.posX = srt.pos.x;
    state.posY = srt.pos.y;
    state.posZ = srt.pos.z;
    state.rotY = srt.rot.y;
    state.knockPct = static_cast<int>(m_player->GetKnockPct() + 0.5f);  // ふっとび%(四捨五入して整数で送る)
    state.isAlive = m_player->IsAlive();
    state.isGuarding = m_player->IsGuarding();          // 自分のガード状態をそのまま送る(相手側が判定に使う)
    state.isParryWindow = m_player->IsParryWindow();    // 盾を構え始めてすぐの、パリィできる短い間かどうかも合わせて送る
    state.heldWeapon = static_cast<int>(m_player->GetWeapon());  // 今持っている武器(相手の画面の表示と、結果を待つかの判定に使う)
    // 武器の細かい状態とアイテムを、1つのintのビットに詰める(ビットの名前は shared/WeaponFlags.h)
    state.weaponFlags = (m_player->IsCharging() ? WeaponFlag::Charging : 0)
        | (m_player->IsArcMode() ? WeaponFlag::ArcMode : 0)
        | (m_player->IsTackling() ? WeaponFlag::Tackling : 0)
        | ((m_player->IsFlying() || m_player->GetDizzyRemaining() > 0.0f) ? WeaponFlag::Flying : 0)   // 吹っ飛んでいる・目を回している
        | MyItemFlags();  // アイテム(ダンベル・ジャンボ・スニーカー・スター)
    state.team = static_cast<int>(m_player->GetTeam());  // 自分の選んだ陣営を送る

    // ニックネーム・モデルIDも毎回入れて渡す。NetworkClient はこれをプロフィールとして、最初と変わった時だけ送る
    // (毎フレームの状態の送る形には入らない)。呼ぶ側は変わったかを気にしなくてよい。
    // (strncpy_sで配列長-1文字だけコピーし、必ずヌル終端させる)
    {
        const std::string& nickname = GameSession::GetNickname();
        strncpy_s(state.nickname, nickname.c_str(), sizeof(state.nickname) - 1);

        const std::string modelId = GameSession::GetModelId();
        strncpy_s(state.modelId, modelId.c_str(), sizeof(state.modelId) - 1);
    }

    // 観戦の人のBot化の希望の欄。今は使わない(Botはデモ用のBotだけにした)ので、いつも false。
    // 欄を消すと送る形がサーバーと合わなくなるので、欄だけ残している
    state.neutralWantsGunBot = false;
    state.neutralWantsShieldBot = false;

    // ロビー(待機)関連。ホスト判定・準備状態・試合開始の合図を毎フレーム乗せる
    state.connectedAtEpochMs = m_myConnectedAtEpochMs;
    // 観戦の人は、いつも準備OKとして送る。見るだけなので用意する物が無く、押し忘れで試合が始められなくなるのを防ぐ
    state.isReadyForMatch = m_localReadyForMatch || m_player->GetTeam() == PlayerTeam::Neutral;
    state.matchHasStarted = m_localWantsMatchStart;
    state.matchGunCount = m_matchGunCount;       // ホストが試合開始時に数えた人数(ホスト以外の値は使われない)
    state.matchShieldCount = m_matchShieldCount;
    state.isPracticing = (m_phase == GamePhase::Practice);  // 練習中か(相手の画面で、名簿に出すか・キャラを描くかを決めるのに使う)

    // 試合の判定(全員が送るが、使われるのはホストの値だけ)
    state.hostCaptureProgress = m_baseCaptureProgress;
    state.hostMatchTimeRemaining = m_matchTimeRemaining;
    state.hostMatchResult = (m_phase != GamePhase::Match) ? -1 : (m_matchOver ? m_matchWinner : 0);
    state.hostTimeScale = static_cast<float>(m_localTimeScale);  // 倍速(使われるのはホストの値だけ)
    state.pingToServerMs = static_cast<int>(m_serverLatency.rttMs);  // 名簿・サーバーの画面に出す、自分のping
    // 回線の様子。サーバーの管理画面に原因を出し、審判は補間の遅れの分も巻き戻す
    state.interpDelayMs = static_cast<int>(m_network.GetRewindDelayMs() + 0.5f);  // 審判が巻き戻す分(ms。補間の遅れから、届くのが一番早い時より平均で遅れている分を引いた値)
    state.netCause = static_cast<int>(m_netQuality.Cause());
    state.wifiSignal = m_netQuality.WifiSignal();

    m_network.SendPlayerState(state, IsLocalHost());  // 毎フレーム渡す(変化が無ければNetworkClientが送らずに済ませる)

    // このフレームで起きた合図を、溜まった分すべて1件1通ずつReliable(必ず届く送り方)で送る
    for (const auto& gameEvent : m_pendingEvents)
    {
        m_network.SendGameEvent(gameEvent);
    }
    m_pendingEvents.clear();
}


// 回線が悪い時(往復150ms以上か、ロス5%以上。NetQuality が決める)だけ、制圧ゲージの下に「回線が遅い」と原因・直し方を出す。
// 毎フレーム、HUD を描く時に DebugUI から呼ばれる(GameScene.cpp で登録)。原因は同じ物がサーバーの管理画面にも出る
void GameScene::DrawNetWarning()
{
    if (!m_netQuality.IsBad())
    {
        return;
    }
    const float scale = HudLayout::Scale(HudElement::BaseGauge);
    const std::string headline = m_netQuality.Headline();  // 1行目(往復・揺れ)
    const std::string advice = m_netQuality.Advice();      // 2行目(原因と直し方)
    ImFont* font = ImGui::GetFont();
    const float headSize = ImGui::GetFontSize() * 1.0f * scale;
    const float adviceSize = ImGui::GetFontSize() * 0.85f * scale;
    const ImVec2 headExtent = PopUI::TextSize(font, headSize, headline.c_str());
    const ImVec2 adviceExtent = PopUI::TextSize(font, adviceSize, advice.c_str());
    const float width = std::max(headExtent.x, adviceExtent.x) + 32.0f * scale;
    const float height = headExtent.y + adviceExtent.y + 22.0f * scale;
    // 制圧ゲージ(画面上の真ん中)の少し下に置く
    const ImVec2 top = HudLayout::Position(HudElement::BaseGauge);
    const ImVec2 p0(top.x - width * 0.5f, top.y + 74.0f * scale);
    const ImVec2 p1(p0.x + width, p0.y + height);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    // 点滅しすぎない程度に、ふちだけゆっくり明るさを変えて気づかせる
    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.0f);
    PopUI::Panel(dl, p0, p1, PopUI::WithAlpha(PopUI::Grape, 0.92f), 14.0f * scale, 3.0f * scale, PopUI::Mix(PopUI::Coral, PopUI::Cream, pulse * 0.4f));
    PopUI::Text(dl, font, headSize, ImVec2(p0.x + 16.0f * scale, p0.y + 8.0f * scale), PopUI::Coral, headline.c_str());
    PopUI::Text(dl, font, adviceSize, ImVec2(p0.x + 16.0f * scale, p0.y + 12.0f * scale + headExtent.y), PopUI::Cream, advice.c_str());
}

// 往復時間(ping)の計測(毎フレーム update から呼ぶ。realSeconds=倍速を掛けない実時間の秒)。
// 1秒に1回、pingを送り、サーバー・ほかの人との往復時間の集計を写し、回線の良し悪しを見立て直し、CSV に1行ずつ書く
void GameScene::UpdateLatency(float realSeconds)
{
    m_latencyTimer -= realSeconds;
    if (m_latencyTimer > 0.0f)
    {
        return;
    }
    m_latencyTimer = 1.0f;

    // pingを送り、集計を写す(画面はこの写しを毎フレーム使う)
    m_network.SendPing();
    m_serverLatency = m_network.GetServerLatency();
    m_peerLatencies = m_network.GetPeerLatencies();

    // 状態を送った/省いた数を、直近1秒あたりにする
    const NetworkClient::StateSendCounts counts = m_network.GetStateSendCounts();
    m_statesSentPerSec = static_cast<int>(counts.sent - m_prevStateCounts.sent);
    m_statesSkippedPerSec = static_cast<int>(counts.skipped - m_prevStateCounts.skipped);
    m_prevStateCounts = counts;

    // 回線の良し悪しと原因(Wi-Fi・遠いサーバーなど)を見立て直す
    NetQuality::Input quality;
    quality.connected = m_serverLatency.connected;
    quality.rttMs = static_cast<float>(m_serverLatency.rttMs);
    quality.rttVarianceMs = static_cast<float>(m_serverLatency.rttVarianceMs);
    quality.lossPercent = m_serverLatency.lossPercent;
    quality.arrivalJitterMs = m_network.GetArrivalJitterMs();
    quality.serverHost = m_network.GetServerHost();
    m_netQuality.Update(quality, ImGui::GetTime());

    if (!m_serverLatency.connected)
    {
        return;
    }

    // CSVに1秒ごとに書く。擬似遅延の列は、その時に効いている値(試合中以外は0)
    const char* phase = (m_phase == GamePhase::Match) ? "試合" : (m_phase == GamePhase::Practice) ? "練習" : "ロビー";
    m_latencyLog.Write(phase, "サーバー", "server", static_cast<float>(m_serverLatency.rttMs), static_cast<float>(m_serverLatency.rttMs),
        static_cast<float>(m_serverLatency.rttVarianceMs), m_serverLatency.lossPercent, m_appliedLagDelayMs, m_appliedLagJitterMs, m_appliedLagLossPercent);
    const auto remote = m_network.GetLatestRawRemotePlayers(m_myPlayerId);
    for (const auto& l : m_peerLatencies)
    {
        const auto it = remote.find(l.playerId);
        std::string name = (it != remote.end()) ? ExtractNickname(it->second.nickname, sizeof(it->second.nickname)) : std::string();
        if (name.empty()) name = "ID " + std::to_string(l.playerId);
        m_latencyLog.Write(phase, name, "peer", l.lastRttMs, l.avgRttMs, l.jitterMs, l.lossPercent, m_appliedLagDelayMs, m_appliedLagJitterMs, m_appliedLagLossPercent);
    }
}

// 計測の記録(起動の引数に --net-trace を付けた時だけ)。毎フレーム update から呼び、自分の画面に出している人と弾の位置を書く。
// 同じPCで動かした全員の記録を同じ時計で突き合わせ、撃った人・動いた本人の画面とのずれを測る(tools/netlab/NetTraceAnalyze)。
// deltaSeconds=このフレームの経過秒
void GameScene::TraceFrame(float deltaSeconds)
{
    if (!Tracing()) return;

    // 0.5秒ごとに、方式(審判あり/なし)を書いてファイルへ出す(強制終了しても、それまでの分は残る)
    m_traceFlushTimer -= deltaSeconds;
    if (m_traceFlushTimer <= 0.0f)
    {
        m_traceFlushTimer = 0.5f;
        NetTrace::Mode(m_myPlayerId, RefereeOn());
        NetTrace::Flush();
    }

    // 自分は本物の位置(この人の画面が正しい位置)
    if (m_player->IsAlive())
    {
        const Vector3 p = m_player->getSRT().pos;
        NetTrace::Player(m_myPlayerId, m_myPlayerId, p.x, p.z);
    }
    // 他の人は、この画面に出している位置(補間で遅らせた位置)
    for (const auto& [id, s] : RemotePlayers())
    {
        if (s.isAlive && ShouldShowRemotePlayer(s)) NetTrace::Player(m_myPlayerId, id, s.posX, s.posZ);
    }
    // 弾(番号の付いている物だけ。練習のダミーの弾は数えない)
    for (const auto& b : m_bullets)
    {
        if (b.netId >= 0 && !b.fromPracticeDummy) NetTrace::Bullet(m_myPlayerId, b.netId, b.position.x, b.position.y, b.position.z);
    }
}

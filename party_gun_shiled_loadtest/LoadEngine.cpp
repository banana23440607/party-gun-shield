#include "LoadEngine.h"
#include <enet/enet.h>  // ENet(画面なしの bot の接続。WinSock2 も読むので、Windows.h より先に)
#include "../party_gun_shiled_server/RemoteWatcher.h"
#include "../party_gun_shiled_server/ExeDir.h"  // Windows.hを含むので、ENet(winsock2)より後に置く
#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <unordered_map>

namespace
{
    double SteadyNow()
    {
        using namespace std::chrono;
        return duration<double>(steady_clock::now().time_since_epoch()).count();
    }

    constexpr int    kBotIdBase = 1900000000;  // botのプレイヤーID(本物のプレイヤー=プロセス番号と重ならない大きな数から)
    constexpr double kWarmup = 6.0;            // 人数を増やした直後は落ち着かないので、段の最初のこの秒数は数えない
    constexpr double kConnectTimeout = 5.0;    // これだけ待ってもつながらなければ、失敗として数えて作り直す
    constexpr double kConnectSpacing = 0.03;   // botを1人つなぐ間隔(一度に大勢つなぐと、それ自体が負荷の山になる)
    constexpr double kStallGap = 0.05;         // 届く間隔がこれ(50ms)を超えたら、超えた分を途切れとして数える(補間の遅れ50msを使い切る長さ)
    constexpr size_t kMaxDelayMs = 5000;       // 遅れの記録の上限(これより遅い物は5000msとして数える)

    // 遅れの分布(1ミリ秒刻みの棒の数)。何十万件あっても、中央値・95%の値をすぐ出せる
    struct Histogram
    {
        std::vector<uint32_t> bins = std::vector<uint32_t>(kMaxDelayMs + 1);
        uint64_t count = 0;
        void Add(double ms)
        {
            const size_t i = static_cast<size_t>(std::clamp(ms, 0.0, static_cast<double>(kMaxDelayMs)));
            bins[i]++;
            count++;
        }
        float Percentile(double p) const
        {
            if (count == 0) return 0.0f;
            const uint64_t want = static_cast<uint64_t>(std::ceil(count * p));  // この件数目に当たる値
            uint64_t seen = 0;
            for (size_t i = 0; i < bins.size(); i++)
            {
                seen += bins[i];
                if (seen >= want) return static_cast<float>(i);
            }
            return static_cast<float>(kMaxDelayMs);
        }
        void Clear() { std::fill(bins.begin(), bins.end(), 0u); count = 0; }
    };

    int Verdict(float p95, float loss, const LoadConfig& c)
    {
        if (p95 > c.comfortDelayMs || loss > c.comfortLossPercent) return 2;              // 快適でない
        if (p95 > c.comfortDelayMs * 0.66f || loss > c.comfortLossPercent * 0.5f) return 1; // 注意(基準の3分の2を超えた)
        return 0;
    }
}

// bot1人分。本物のクライアントと同じく、自分専用のENetの口(ソケット)を持つ
struct LoadEngine::Bot
{
    ENetHost* host = nullptr;
    ENetPeer* peer = nullptr;
    int    index = 0;               // 何人目か(プレイヤーIDと名前に使う)
    bool   connected = false;       // つながったか
    double connectStartedAt = 0.0;  // つなぎ始めた時刻
    float  angle = 0.0f;            // 円を描いて歩く時の角度(毎回位置が変わるので、ゲームと同じく毎回送ることになる)
    std::unordered_map<int, double> lastSeen;  // 他のbotごとの、最後に状態が届いた時刻(途切れを数える)
};

LoadEngine::LoadEngine() {}

LoadEngine::~LoadEngine()
{
    Stop();
}

void LoadEngine::Start(const LoadConfig& config)
{
    Stop();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_steps.clear();
        m_conclusion.clear();
        m_config = config;
    }
    m_stop = false;
    m_finished = false;
    m_thread = std::thread(&LoadEngine::Run, this, config, false, 0);
}

void LoadEngine::StartManual(const LoadConfig& config, int bots)
{
    Stop();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_config = config;
    }
    m_manualBots = bots;
    m_stop = false;
    m_finished = false;
    m_thread = std::thread(&LoadEngine::Run, this, config, true, bots);
}

void LoadEngine::SetManualBots(int bots)
{
    m_manualBots = std::max(0, bots);
}

void LoadEngine::Stop()
{
    m_stop = true;
    if (m_thread.joinable()) m_thread.join();
    m_watchRunning = false;
    if (m_watchThread.joinable()) m_watchThread.join();
}

LiveStats LoadEngine::GetLive()
{
    LiveStats live;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        live = m_live;
    }
    live.server = m_serverMonitor.GetSummary();
    live.serverKnown = live.server.watchState.rfind("見ている", 0) == 0;
    return live;
}

std::vector<StepResult> LoadEngine::GetSteps()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_steps;
}

std::string LoadEngine::GetConclusion()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_conclusion;
}

void LoadEngine::UpdateWatcher(const LoadConfig& config)
{
    // サーバーの重さ(CPU・ループ・送信量)は、サーバーの管理画面の「見る専用」と同じ仕組みで受け取る。
    // 鍵(watch_key.txt)がこの道具の隣に無ければ、サーバー側の数字は出ない(bot側の数字だけで測る)
    if (m_watchThread.joinable()) return;
    m_watchRunning = true;
    const std::string target = config.host + ":" + std::to_string(config.port);
    m_watchThread = std::thread([this, target]()
        {
            RemoteWatcher watcher(m_serverMonitor, target);
            watcher.Run(m_watchRunning);
        });
}

// 1回のテストの間の値(Run を部品の関数に分けたので、部品どうしで使う変数をここにまとめる)
struct LoadEngine::RunState
{
    LoadConfig config;
    bool manual = false;                     // 人数を決めて流しっぱなしか(false=段階テスト)
    ENetAddress address{};                   // サーバーの住所
    std::vector<std::unique_ptr<Bot>> bots;  // 今居るbot
    int nextIndex = 1;                       // 次に作るbotの番号
    int failed = 0;                          // つながらなかった・切れた回数
    double t0 = 0.0;                         // 送った時刻はこの時刻からの秒で書く(全部のbotが同じ時計を使うので、届くまでの時間が測れる)
    double lastConnectAt = 0.0;              // 最後にbotをつなぎ始めた時刻
    double nextSendAt = 0.0;                 // 次に全員が状態を送る時刻
    double sendInterval = 1.0 / 60.0;

    // 段の記録
    int    target = 0;                       // 目標の人数
    double stepStartedAt = 0.0;              // 今の段を始めた時刻
    Histogram stepHist, secHist;             // 段の中・直近1秒の、中継の遅れ
    // 途切れ: 他のbotの状態が届く間隔のうち、50msを超えた分の合計 ÷ 間隔の合計。サーバーはまとめて送り、
    // 同じ1/60秒に2回届いた状態は新しい方だけ送る(わざと間引く)ので、「届いた数」ではロスを数えられない。遊ぶ人に見えるカクつきの割合を数える
    double stepGapSum = 0.0, stepStall = 0.0;  // 段の中の、間隔の合計・50msを超えた分の合計(秒)
    double secGapSum = 0.0, secStall = 0.0;
    uint64_t secReceived = 0;                  // 直近1秒に届いた、他のbotの状態の数
    double stepRecvBytes = 0, stepSendBytes = 0;  // 段の中で受け取った・送ったバイト数(ENetの数え方。UDPの見出しは含まない)
    double totalRecvBytes = 0;               // テスト全体で受け取った量
    double stepRttSum = 0; int stepRttCount = 0;  // ENetの往復時間の合計(平均を出す)
    float  stepToolLoopMax = 0, secToolLoopMax = 0;  // この道具のループ1周の最長
    double stepServerCpuSum = 0, stepServerOutSum = 0; float stepServerLoopMax = -1; int stepServerSamples = 0;
    double nextSecondAt = 0.0;               // 1秒ごとの集計の時刻
};

void LoadEngine::Run(LoadConfig config, bool manual, int manualBots)
{
    if (enet_initialize() != 0)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_live.phase = "ENetの準備に失敗した";
        m_finished = true;
        return;
    }
    UpdateWatcher(config);

    RunState s;
    s.config = config;
    s.manual = manual;
    if (enet_address_set_host(&s.address, config.host.c_str()) != 0)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_live.phase = "住所が読めない: " + config.host;
        m_finished = true;
        enet_deinitialize();
        return;
    }
    s.address.port = static_cast<enet_uint16>(config.port);
    s.t0 = SteadyNow();
    s.nextSendAt = s.t0;
    s.sendInterval = 1.0 / std::max(1, config.sendRate);
    s.target = manual ? manualBots : config.startBots;
    s.stepStartedAt = s.t0;
    s.nextSecondAt = s.t0 + 1.0;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_live = LiveStats{};
        m_live.running = true;
    }
    SetPhase(manual ? "流しっぱなし" : (std::to_string(s.target) + "人で測っている"));

    while (!m_stop.load())
    {
        const double loopStart = SteadyNow();
        if (manual) s.target = m_manualBots.load();

        MatchBotCount(s, loopStart);                          // 人数を目標に合わせる
        if (loopStart >= s.nextSendAt) SendStates(s, loopStart);  // 状態を送る
        const bool counting = loopStart - s.stepStartedAt >= kWarmup;  // 人数を増やした直後でなければ数える
        ReceiveAll(s, loopStart, counting);                   // 受け取る

        const double now = SteadyNow();
        const float loopMs = static_cast<float>((now - loopStart) * 1000.0);  // この周回の処理にかかった時間
        s.secToolLoopMax = std::max(s.secToolLoopMax, loopMs);
        if (counting) s.stepToolLoopMax = std::max(s.stepToolLoopMax, loopMs);
        if (now >= s.nextSecondAt && !TickSecond(s, now, counting)) break;  // 1秒ごとの集計(受け取る量の上限を超えたら止める)
        // 段の終わり(段階テストの時だけ)。快適でなくなったか、最大人数に届いたら終わる
        if (!manual && now - s.stepStartedAt >= config.stepSeconds && !FinishStep(s, now)) break;

        // 次の送る時刻まで少し休む(1ミリ秒単位。timeBeginPeriod(1)は画面側で設定済み)
        if (SteadyNow() < s.nextSendAt) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // 全部のbotを切る(サーバーにすぐ知らせて、接続の枠を空ける)
    while (!s.bots.empty()) RemoveBot(s, s.bots.size() - 1);
    enet_deinitialize();
    WriteConclusion(manual);
    m_finished = true;
}

void LoadEngine::SetPhase(const std::string& text)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_live.phase = text;
}

int LoadEngine::ConnectedCount(const RunState& s)
{
    int n = 0;
    for (const auto& b : s.bots) if (b->connected) n++;
    return n;
}

void LoadEngine::RemoveBot(RunState& s, size_t i)
{
    Bot& b = *s.bots[i];
    if (b.peer != nullptr && b.connected) enet_peer_disconnect_now(b.peer, 0);
    if (b.host != nullptr) { enet_host_flush(b.host); enet_host_destroy(b.host); }
    s.bots.erase(s.bots.begin() + static_cast<long long>(i));
}

void LoadEngine::ResetStep(RunState& s, double now)
{
    s.stepStartedAt = now;
    s.stepHist.Clear();
    s.stepGapSum = s.stepStall = 0.0;
    s.stepRecvBytes = s.stepSendBytes = 0;
    s.stepRttSum = 0; s.stepRttCount = 0;
    s.stepToolLoopMax = 0;
    s.stepServerCpuSum = s.stepServerOutSum = 0; s.stepServerLoopMax = -1; s.stepServerSamples = 0;
}

// 人数を目標に合わせる(つなぐのは少しずつ、外すのはすぐ)
void LoadEngine::MatchBotCount(RunState& s, double loopStart)
{
    while (static_cast<int>(s.bots.size()) > s.target) RemoveBot(s, s.bots.size() - 1);
    if (static_cast<int>(s.bots.size()) < s.target && loopStart - s.lastConnectAt >= kConnectSpacing)
    {
        auto b = std::make_unique<Bot>();
        b->index = s.nextIndex++;
        b->angle = static_cast<float>(b->index) * 0.7f;
        b->host = enet_host_create(nullptr, 1, CHANNEL_COUNT, 0, 0);
        if (b->host != nullptr)
        {
            enet_host_compress_with_range_coder(b->host);  // サーバーは通信を圧縮するので、こちらも合わせる
            b->peer = enet_host_connect(b->host, &s.address, CHANNEL_COUNT, 0);
            b->connectStartedAt = loopStart;
            s.bots.push_back(std::move(b));
        }
        s.lastConnectAt = loopStart;
    }
}

// 状態を送る(ゲームと同じ大きさ・同じ回数)
void LoadEngine::SendStates(RunState& s, double loopStart)
{
    const float sendTime = static_cast<float>(loopStart - s.t0);  // 送った時刻
    for (auto& bp : s.bots)
    {
        Bot& b = *bp;
        if (!b.connected) continue;
        b.angle += 0.05f;
        // ゲームと同じ、毎フレームの状態(名前などを抜いた88バイトの形。名前などはつないだ時に1回だけ送る)
        PlayerStateWire st{};
        snprintf(st.roomCode, sizeof(st.roomCode), "%s", s.config.roomCode.c_str());
        st.playerId = kBotIdBase + b.index;
        st.posX = std::cos(b.angle) * 6.0f;
        st.posZ = std::sin(b.angle) * 6.0f;
        st.rotY = b.angle;
        st.isAlive = true;
        st.team = 2;  // 観戦(試合の人数・陣営の釣り合いに入らない)
        st.wifiSignal = -1;
        st.hostMatchResult = -1;
        st.hostTimeScale = 1.0f;
        st.pingToServerMs = static_cast<int>(b.peer->roundTripTime);
        // 送った時刻をここに入れる。この欄はホストの物しか使われず、botはホストにならないので、ゲームの動きに影響しない
        st.hostMatchTimeRemaining = sendTime;
        // ゲームと同じ詰めた形で送る。送った時刻を入れたホストの欄も付ける(サーバーは付いて届いた欄をそのまま配る)
        uint8_t packed[1 + PACKED_STATE_MAX_SIZE];
        packed[0] = PACKED_STATE_TAG;
        const size_t packedSize = 1 + PackStateEntry(st, true, packed + 1);
        ENetPacket* packet = enet_packet_create(packed, packedSize, 0);
        enet_peer_send(b.peer, CHANNEL_STATE, packet);
        enet_host_flush(b.host);
    }
    s.nextSendAt += s.sendInterval;
    if (loopStart - s.nextSendAt > 0.1) s.nextSendAt = loopStart + s.sendInterval;  // 大きく遅れたら、取り戻そうとまとめて送らない
}

// 全部のbotの、届いた物を処理する。切れた・つながらないまま時間が過ぎたbotは外す(作り直しは、次の周回の「人数を目標に合わせる」に任せる)
void LoadEngine::ReceiveAll(RunState& s, double loopStart, bool counting)
{
    for (size_t i = 0; i < s.bots.size(); )
    {
        Bot& b = *s.bots[i];
        ENetEvent event;
        bool dropped = false;
        while (enet_host_service(b.host, &event, 0) > 0)
        {
            if (event.type == ENET_EVENT_TYPE_CONNECT)
            {
                OnBotConnected(s, b);
            }
            else if (event.type == ENET_EVENT_TYPE_RECEIVE)
            {
                CountReceivedStates(s, b, event.packet->data, event.packet->dataLength, counting);
                enet_packet_destroy(event.packet);
            }
            else if (event.type == ENET_EVENT_TYPE_DISCONNECT)
            {
                dropped = true;
            }
        }
        if (!b.connected && loopStart - b.connectStartedAt > kConnectTimeout) dropped = true;
        if (dropped)
        {
            s.failed++;
            b.connected = false;
            RemoveBot(s, i);
            continue;
        }
        i++;
    }
}

// つながったら、名前・接続時刻を1回だけ送る(ゲームと同じ。必ず届く送り方)
void LoadEngine::OnBotConnected(RunState& s, Bot& b)
{
    b.connected = true;
    PlayerProfilePacket profile{};
    snprintf(profile.roomCode, sizeof(profile.roomCode), "%s", s.config.roomCode.c_str());
    profile.magic = PLAYER_PROFILE_MAGIC;
    profile.playerId = kBotIdBase + b.index;
    profile.connectedAtEpochMs = LLONG_MAX / 4;  // 接続時刻をとても遅くして、ホストに選ばれないようにする
    snprintf(profile.nickname, sizeof(profile.nickname), "負荷%d", b.index);
    enet_peer_send(b.peer, CHANNEL_EVENT, enet_packet_create(&profile, sizeof(profile), ENET_PACKET_FLAG_RELIABLE));
    enet_host_flush(b.host);
}

// 届いた状態(1人分ずつ、またはサーバーがまとめて送ってくる何人分か)を1人分ずつ見て、
// 他のbotの状態なら、送られてから届くまでの時間と、前に届いてからの間隔(途切れ)を数える
void LoadEngine::CountReceivedStates(RunState& s, Bot& b, const uint8_t* data, size_t size, bool counting)
{
    // 詰めた形で届く。まとめた状態(目印0xF9)か、1人分(目印0xF8)を、1人分ずつ戻す
    int count = 0;           // 状態の数
    size_t offset = 0;       // 次の1人分が始まる所
    uint32_t bundleSeq = 0;  // まとめの通し番号(使わない)
    if (UnpackBundleHeader(data, size, count, bundleSeq)) offset = PACKED_BUNDLE_HEADER_SIZE;
    else if (size >= 1 && data[0] == PACKED_STATE_TAG) { count = 1; offset = 1; }
    for (int k = 0; k < count; k++)
    {
        PlayerStateWire st{};
        size_t used = 0;
        if (!UnpackStateEntry(data + offset, size - offset, st, nullptr, used)) break;
        offset += used;
        // 他のbotの状態なら、送られてから届くまでの時間を記録する(本物のプレイヤーの状態は数えない)
        if (st.playerId > kBotIdBase && st.playerId != kBotIdBase + b.index)
        {
            const double delayMs = (SteadyNow() - s.t0 - static_cast<double>(st.hostMatchTimeRemaining)) * 1000.0;
            s.secHist.Add(delayMs);
            s.secReceived++;
            if (counting) s.stepHist.Add(delayMs);
            // この送り主の前の状態から何秒あいたか。50msを超えた分を「途切れ」として数える
            const double nowS = SteadyNow();
            double& last = b.lastSeen[st.playerId];
            if (last > 0.0 && nowS - last < 5.0)
            {
                const double gap = nowS - last;
                const double stall = std::max(0.0, gap - kStallGap);
                s.secGapSum += gap; s.secStall += stall;
                if (counting) { s.stepGapSum += gap; s.stepStall += stall; }
            }
            last = nowS;
        }
    }
}

// 1秒ごとの集計: 通信量・往復時間・サーバーの様子を足し、画面に出す今の様子を作り直す。
// 受け取る量の上限(Azureの送信料金の目安)を超えたら false(テストを止める)
bool LoadEngine::TickSecond(RunState& s, double now, bool counting)
{
    double recvBytes = 0, sendBytes = 0;  // この1秒で全部のbotが受け取った・送ったバイト数
    float rttSum = 0, rttMax = 0;
    int connected = 0;
    for (auto& bp : s.bots)
    {
        recvBytes += bp->host->totalReceivedData;
        sendBytes += bp->host->totalSentData;
        bp->host->totalReceivedData = 0;
        bp->host->totalSentData = 0;
        if (bp->connected)
        {
            connected++;
            rttSum += static_cast<float>(bp->peer->roundTripTime);
            rttMax = std::max(rttMax, static_cast<float>(bp->peer->roundTripTime));
        }
    }
    s.totalRecvBytes += recvBytes;
    if (counting)
    {
        s.stepRecvBytes += recvBytes;
        s.stepSendBytes += sendBytes;
        if (connected > 0) { s.stepRttSum += rttSum / connected; s.stepRttCount++; }
        const ServerSummary server = m_serverMonitor.GetSummary();
        if (server.watchState.rfind("見ている", 0) == 0)
        {
            s.stepServerCpuSum += server.cpuPercent;
            s.stepServerOutSum += server.outBytesPerSec;
            s.stepServerLoopMax = std::max(s.stepServerLoopMax, server.loopMsMax);
            s.stepServerSamples++;
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_live.targetBots = s.target;
        m_live.connectedBots = connected;
        m_live.failedBots = s.failed;
        m_live.delayP50 = s.secHist.Percentile(0.50);
        m_live.delayP95 = s.secHist.Percentile(0.95);
        m_live.rttAvg = connected > 0 ? rttSum / connected : 0.0f;
        m_live.rttMax = rttMax;
        m_live.lossPercent = s.secGapSum > 0.0 ? static_cast<float>(100.0 * s.secStall / s.secGapSum) : 0.0f;
        m_live.recvMbps = static_cast<float>(recvBytes * 8.0 / 1e6);
        m_live.sendMbps = static_cast<float>(sendBytes * 8.0 / 1e6);
        m_live.toolLoopMs = s.secToolLoopMax;
        m_live.usedGB = s.totalRecvBytes / 1e9;
    }
    s.secHist.Clear();
    s.secGapSum = s.secStall = 0.0;
    s.secReceived = 0;
    s.secToolLoopMax = 0;
    s.nextSecondAt += 1.0;
    if (now - s.nextSecondAt > 1.0) s.nextSecondAt = now + 1.0;

    // 受け取る量の上限(Azureの送信料金の目安)を超えたら止める
    if (s.totalRecvBytes / 1e9 > s.config.budgetGB)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_conclusion = "受け取る量が上限(" + std::to_string(s.config.budgetGB).substr(0, 4) + "GB)に達したので止めた。" + m_conclusion;
        return false;
    }
    return true;
}

// 段の終わり: この段の結果を1行にして残し、次の段(人数を増やす)へ進む。
// 快適でなくなったか、最大人数に届いたか、半分もつながらなかったら false(テストを終える)
bool LoadEngine::FinishStep(RunState& s, double now)
{
    const LoadConfig& config = s.config;
    const double measured = std::max(1.0, now - s.stepStartedAt - kWarmup);  // 数えた秒数
    StepResult r;
    r.bots = ConnectedCount(s);
    r.sendRate = config.sendRate;
    r.delayP50 = s.stepHist.Percentile(0.50);
    r.delayP95 = s.stepHist.Percentile(0.95);
    r.delayP99 = s.stepHist.Percentile(0.99);
    r.rttAvg = s.stepRttCount > 0 ? static_cast<float>(s.stepRttSum / s.stepRttCount) : 0.0f;
    r.lossPercent = s.stepGapSum > 0.0 ? static_cast<float>(100.0 * s.stepStall / s.stepGapSum) : 0.0f;
    r.recvMbps = static_cast<float>(s.stepRecvBytes * 8.0 / 1e6 / measured);
    r.sendMbps = static_cast<float>(s.stepSendBytes * 8.0 / 1e6 / measured);
    if (s.stepServerSamples > 0)
    {
        r.serverCpu = static_cast<float>(s.stepServerCpuSum / s.stepServerSamples);
        r.serverOutMbps = static_cast<float>(s.stepServerOutSum / s.stepServerSamples * 8.0 / 1e6);
        r.serverLoopMs = s.stepServerLoopMax;
    }
    r.toolLoopMs = s.stepToolLoopMax;
    r.verdict = Verdict(r.delayP95, r.lossPercent, config);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_steps.push_back(r);
    }

    // 快適でなくなったか、最大人数に届いたら終わる
    if (r.verdict == 2 || s.target >= config.maxBots || r.bots < s.target / 2)
    {
        return false;
    }
    s.target = std::min(config.maxBots, s.target + config.stepBots);
    SetPhase(std::to_string(s.target) + "人で測っている");
    ResetStep(s, now);
    return true;
}

// テストのまとめ(段階テストの時): 快適だった一番多い人数・初めて快適でなくなった人数と、どこが詰まったかの見立て
void LoadEngine::WriteConclusion(bool manual)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!manual && !m_steps.empty())
    {
        const StepResult* lastOk = nullptr;   // 快適だった一番多い人数の段
        const StepResult* firstBad = nullptr; // 初めて快適でなくなった段
        for (const auto& st : m_steps)
        {
            if (st.verdict < 2) lastOk = &st;
            else if (firstBad == nullptr) firstBad = &st;
        }
        char buf[512];
        std::string text;
        if (lastOk != nullptr)
        {
            snprintf(buf, sizeof(buf), "快適だった一番多い人数: %d人(中継の遅れ95%% %.0fms、途切れ %.1f%%、サーバーの送信 %.1fMbps)。",
                lastOk->bots, lastOk->delayP95, lastOk->lossPercent, lastOk->serverOutMbps >= 0 ? lastOk->serverOutMbps : lastOk->recvMbps);
            text += buf;
        }
        if (firstBad != nullptr)
        {
            snprintf(buf, sizeof(buf), "%d人で快適でなくなった(遅れ95%% %.0fms、途切れ %.1f%%)。", firstBad->bots, firstBad->delayP95, firstBad->lossPercent);
            text += buf;
            // どこが詰まったかの見立て
            if (firstBad->toolLoopMs >= 20.0f) text += "原因の見立て: このPC(測る側)の処理が追いついていない(道具のループ最長 " + std::to_string(static_cast<int>(firstBad->toolLoopMs)) + "ms)。別のPCに分けて測ると、サーバーの本当の限界はもっと上の可能性。";
            else if (firstBad->serverLoopMs >= 16.0f || firstBad->serverCpu >= 80.0f) text += "原因の見立て: サーバーの処理が追いついていない(CPU・ループの時間が大きい)。";
            else text += "原因の見立て: 回線(このPCかサーバーの通り道)の帯域が詰まっている。";
        }
        else
        {
            text += "最後の段まで快適だった(限界はもっと上)。";
        }
        m_conclusion += text;
    }
    m_live.running = false;
    m_live.connectedBots = 0;
    m_live.phase = m_stop.load() ? "止めた" : "終わった";
}

std::string LoadEngine::SaveCsv()
{
    std::vector<StepResult> steps = GetSteps();
    if (steps.empty()) return "";
    char name[64];
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    std::strftime(name, sizeof(name), "loadtest_%Y%m%d_%H%M%S.csv", &tm);
    const std::filesystem::path path = ExeDirectory() / name;
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || f == nullptr) return "";
    fputs("\xEF\xBB\xBF", f);  // Excelで日本語が化けないよう、先頭にBOM
    fputs("人数,送る回数/秒,遅れ中央ms,遅れ95%ms,遅れ99%ms,ENet往復ms,途切れ%,受信Mbps,送信Mbps,サーバーCPU%,サーバーループ最長ms,サーバー送信Mbps,道具のループ最長ms,判定\n", f);
    for (const auto& s : steps)
    {
        fprintf(f, "%d,%d,%.0f,%.0f,%.0f,%.0f,%.2f,%.2f,%.2f,%.0f,%.1f,%.2f,%.1f,%s\n", s.bots, s.sendRate, s.delayP50, s.delayP95, s.delayP99, s.rttAvg,
            s.lossPercent, s.recvMbps, s.sendMbps, s.serverCpu, s.serverLoopMs, s.serverOutMbps, s.toolLoopMs,
            s.verdict == 0 ? "快適" : s.verdict == 1 ? "注意" : "快適でない");
    }
    fprintf(f, "\nまとめ,%s\n", GetConclusion().c_str());
    fclose(f);
    return path.filename().string();
}

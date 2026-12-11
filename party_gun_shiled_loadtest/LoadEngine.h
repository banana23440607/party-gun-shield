#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../party_gun_shiled_server/ServerMonitor.h"  // サーバーの様子(見る用の接続で受け取る)。通信の形(NetworkTypes.h)もここから入る

// 負荷テストの道具の中身。
// ゲームの画面を出さずに、プレイヤーのふりをするbotを何人もサーバーへつなぎ、ゲームと同じ大きさ・回数で状態(PlayerState)を送る。
// サーバーは全員の状態を全員へ中継するので、人数が増えるとサーバーの送信量は「人数×(人数−1)」で増える。
// それぞれのbotが「他のbotの状態が、送られてから届くまでの時間」(中継の遅れ)を測り、人数を段階的に増やして、
// どの人数・どの通信量で快適でなくなるか(遅れ・ロスが基準を超えるか)を記録する。
// 注意: 全部のbotが1台のPCに居るので、このPCは本物のプレイヤー1人の「人数」倍を受け取る。
// このPCの処理が追いつかなくなると、それも遅れとして出てしまうので、このPCのループの重さも一緒に記録して見分ける

// 1段(同じ人数で測った区間)の結果
struct StepResult
{
    int    bots = 0;            // その段のbotの人数(つながっていた数)
    int    sendRate = 60;       // 1秒に送った回数
    float  delayP50 = 0.0f;     // 中継の遅れ(送ってから他のbotに届くまで)の中央値(ミリ秒)
    float  delayP95 = 0.0f;     // 同じく95%の値
    float  delayP99 = 0.0f;     // 同じく99%の値
    float  rttAvg = 0.0f;       // ENetが測った往復時間の平均(ミリ秒)
    float  lossPercent = 0.0f;  // 途切れ: 他のbotの更新が50msより長くあいた時間の割合(サーバーがまとめて送るので、届いた数ではなく間隔で数える)
    float  recvMbps = 0.0f;     // このPCが受け取った量(=サーバーがbotたちへ送った量)
    float  sendMbps = 0.0f;     // このPCが送った量
    float  serverCpu = -1.0f;   // サーバーのCPU(1コア=100%。見る用の接続が無ければ-1)
    float  serverLoopMs = -1.0f;// サーバーのループ1周の最長(ミリ秒)
    float  serverOutMbps = -1.0f; // サーバーの送信量(サーバーの管理画面の数字)
    float  toolLoopMs = 0.0f;   // このPCの道具のループ1周の最長(ミリ秒。大きいとこのPCが限界)
    int    verdict = 0;         // 0=快適 1=注意 2=快適でない
};

// 今の様子(画面に毎フレーム出す)
struct LiveStats
{
    int    targetBots = 0;      // 目標の人数
    int    connectedBots = 0;   // つながっている人数
    int    failedBots = 0;      // つながらなかった・切れた回数
    float  delayP50 = 0.0f, delayP95 = 0.0f;
    float  rttAvg = 0.0f, rttMax = 0.0f;
    float  lossPercent = 0.0f;
    float  recvMbps = 0.0f, sendMbps = 0.0f;
    float  toolLoopMs = 0.0f;
    double usedGB = 0.0;        // テストを始めてから受け取った量(GB。Azureの送信料金の目安)
    bool   running = false;     // 段階テストの最中か
    std::string phase;          // 今していること(「12人で測っている」など)
    ServerSummary server;       // 見る用の接続で受け取ったサーバーの様子
    bool   serverKnown = false; // サーバーの様子が届いているか
};

// テストの設定
struct LoadConfig
{
    std::string host = "20.194.224.87";  // サーバー(AzureのVM)
    int    port = 12346;
    std::string roomCode = "PGS2";
    int    sendRate = 60;        // 1秒に状態を送る回数(ゲームと同じ60。30にすると半分)
    int    startBots = 2;        // 最初の人数
    int    stepBots = 2;         // 1段ごとに増やす人数
    int    maxBots = 40;         // ここまで増やしたら終わる
    int    stepSeconds = 20;     // 1段の長さ(最初の数秒は増やした直後で落ち着かないので数えない)
    float  comfortDelayMs = 150.0f;  // 中継の遅れの95%がこれを超えたら快適でない
    float  comfortLossPercent = 2.0f;// 途切れがこれを超えたら快適でない
    double budgetGB = 3.0;       // 受け取る量の上限(Azureの無料の送信枠を使い切らないように)
};

class LoadEngine
{
public:
    LoadEngine();
    ~LoadEngine();

    void Start(const LoadConfig& config);   // 段階テストを始める
    void StartManual(const LoadConfig& config, int bots);  // 人数を決めて流しっぱなしにする
    void SetManualBots(int bots);           // 流しっぱなしの人数を変える
    void Stop();                            // 止めて、全部のbotを切る
    bool IsRunning() const { return m_thread.joinable() && !m_finished.load(); }

    LiveStats GetLive();
    std::vector<StepResult> GetSteps();
    std::string GetConclusion();
    std::string SaveCsv();  // 結果をexeの隣にCSVで書く。書いたファイル名を返す(失敗なら空)

private:
    struct Bot;
    void Run(LoadConfig config, bool manual, int manualBots);  // 通信のスレッド
    void UpdateWatcher(const LoadConfig& config);

    // Run の部品。RunState は1回のテストの間の値(LoadEngine.cpp に書く)
    struct RunState;
    void SetPhase(const std::string& text);                     // 今していること(画面に出す)
    static int  ConnectedCount(const RunState& s);              // つながっているbotの数
    static void RemoveBot(RunState& s, size_t i);               // botを1人外す(すぐ切る)
    static void ResetStep(RunState& s, double now);             // 段の記録を空にして、次の段を始める
    void MatchBotCount(RunState& s, double loopStart);          // 人数を目標に合わせる(つなぐのは少しずつ、外すのはすぐ)
    void SendStates(RunState& s, double loopStart);             // 全員の状態を送る
    void ReceiveAll(RunState& s, double loopStart, bool counting);  // 届いた物を処理し、切れたbotを外す
    void OnBotConnected(RunState& s, Bot& b);                   // つながったら名前を送る
    void CountReceivedStates(RunState& s, Bot& b, const uint8_t* data, size_t size, bool counting);  // 遅れと途切れを数える
    bool TickSecond(RunState& s, double now, bool counting);    // 1秒ごとの集計(上限を超えたら false)
    bool FinishStep(RunState& s, double now);                   // 段の終わり(テストを終える時は false)
    void WriteConclusion(bool manual);                          // テストのまとめ

    std::thread m_thread;
    std::atomic<bool> m_stop{ false };      // 止めるよう頼まれたか
    std::atomic<bool> m_finished{ true };   // 通信のスレッドが終わったか
    std::atomic<int>  m_manualBots{ 0 };    // 流しっぱなしの人数

    std::mutex m_mutex;                     // 下の値を画面のスレッドと分け合う
    LiveStats m_live;
    std::vector<StepResult> m_steps;
    std::string m_conclusion;
    LoadConfig m_config;

    // サーバーの様子を見る用の接続(サーバーの管理画面の --watch と同じ仕組み)
    ServerMonitor m_serverMonitor;
    std::thread m_watchThread;
    std::atomic<bool> m_watchRunning{ false };
};

#include "RemoteWatcher.h"
#include "PlatformNet.h"
#include <enet/enet.h>  // ENet(見る用の接続)
#include "../shared/NetworkTypes.h"
#include "WatchProtocol.h"
#include "../shared/DbStats.h"  // まとめだけ受け取る時のパケット
#include "ExeDir.h"  // Windows.hを含むので、ソケットのヘッダーより後に置く
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace
{
    // 時刻(秒)。時計合わせで戻らない steady_clock から取る
    double SteadyNow()
    {
        using namespace std::chrono;
        return duration<double>(steady_clock::now().time_since_epoch()).count();
    }

    // runningを見ながら、指定の秒数だけ待つ(ウィンドウを閉じたらすぐ抜けられるよう、細かく区切る)
    void WaitWhileRunning(const std::atomic<bool>& running, double seconds)
    {
        const double until = SteadyNow() + seconds;
        while (running.load() && SteadyNow() < until)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    constexpr double kConnectTimeout = 5.0;   // つながるまで待つ秒数(過ぎたらあきらめて、つなぎ直す)
    constexpr double kSilentLimit = 3.0;      // これだけ(秒)様子が届かなければ、届かない理由を出す(様子は0.5秒ごとに届くはず)
    constexpr double kRetryInterval = 3.0;    // 切れてからつなぎ直すまでの秒数(まとめだけの時はこの10倍)
}

void RemoteWatcher::SetState(const std::string& state, const char* kind)
{
    // まとめだけ受け取る時は、手元のサーバーとして動いているので「見ている」画面にはしない(ログにだけ残す)
    if (!m_dbOnly) m_monitor.SetWatchState(m_target, state);
    // ログには様子の種類が変わった時だけ残す(秒数や往復の数字だけが変わる時は、kindが同じなので残さない)
    const std::string key = kind != nullptr ? kind : state;
    if (key != m_lastState)
    {
        m_monitor.Log((m_dbOnly ? "[DBのまとめ] " : "[見る] ") + state);
        m_lastState = key;
    }
}

// 1回の接続の様子(つなぎ直すたびに作り直す)
struct RemoteWatcher::WatchLink
{
    ENetHost* client = nullptr;    // 見る側の接続口
    ENetPeer* peer = nullptr;      // サーバーとの接続(切れたら nullptr)
    std::string key;               // 送る鍵
    bool connected = false;        // つながったか
    bool gotSnapshot = false;      // この接続で様子が1回でも届いたか
    double connectStarted = 0.0;   // つなぎ始めた時刻
    double lastSnapshotAt = 0.0;   // 最後に様子が届いた時刻
};

void RemoteWatcher::Run(const std::atomic<bool>& running)
{
    // 住所を「IP」と「ポート」に分ける(ポートを省けばゲームと同じポート)
    std::string hostName = m_target;
    enet_uint16 port = static_cast<enet_uint16>(GAME_PORT);
    if (const size_t colon = m_target.rfind(':'); colon != std::string::npos)
    {
        hostName = m_target.substr(0, colon);
        port = static_cast<enet_uint16>(std::atoi(m_target.c_str() + colon + 1));
    }

    // 鍵はサーバーと同じ物を、exeの隣の watch_key.txt に置いておく
    const std::string key = ReadFirstLineNextToExe("watch_key.txt");
    if (key.empty() && m_dbOnly)
    {
        // 鍵が無ければAzureへ頼めない(配った物には鍵を入れていないので、遊ぶ人のPCではこうなる)
        DbStats none;
        none.error = "watch_key.txt が無いので、Azureのサーバーから記録のまとめを取れない";
        m_monitor.SetDbStats(std::move(none));
        SetState("watch_key.txt が無いので、Azureから記録のまとめを取らない");
        return;
    }
    if (key.empty())
    {
        SetState("watch_key.txt が無い(サーバーと同じ鍵を、このexeの隣に置く)");
        while (running.load()) WaitWhileRunning(running, 0.5);
        return;
    }

    if (enet_initialize() != 0)
    {
        SetState("ENetの準備に失敗した");
        return;
    }
    ENetHost* client = enet_host_create(nullptr, 1, CHANNEL_COUNT, 0, 0);  // 見る側の接続口(相手は1つだけ)
    if (client == nullptr)
    {
        SetState("通信の準備に失敗した");
        enet_deinitialize();
        return;
    }
    enet_host_compress_with_range_coder(client);  // サーバーは通信を圧縮するので、こちらも合わせる(圧縮して届いた物をほどいて読めるようにする)

    ENetAddress address{};  // サーバーの住所
    if (enet_address_set_host(&address, hostName.c_str()) != 0)
    {
        SetState("住所が読めない: " + hostName);
        enet_host_destroy(client);
        enet_deinitialize();
        return;
    }
    address.port = port;

    // つなぐ → 切れるまで見る → 少し待ってつなぎ直す、を窓を閉じるまで繰り返す
    while (running.load())
    {
        SetState("つないでいる…");
        WatchLink link;
        link.client = client;
        link.key = key;
        link.peer = enet_host_connect(client, &address, CHANNEL_COUNT, 0);
        link.connectStarted = SteadyNow();
        WatchUntilLost(link, running);

        // ウィンドウを閉じた時は、きちんと切ってから抜ける
        if (link.peer != nullptr)
        {
            enet_peer_disconnect_now(link.peer, 0);
            enet_host_flush(client);
        }
        WaitWhileRunning(running, m_dbOnly ? kRetryInterval * 10.0 : kRetryInterval);  // まとめだけの時は、Azureが止まっていても急がない(30秒おき)
    }

    enet_host_destroy(client);
    enet_deinitialize();
}

// 1回の接続で、切れるか・つながらないまま時間が過ぎるか・窓を閉じるまで、届いた物を処理する
void RemoteWatcher::WatchUntilLost(WatchLink& link, const std::atomic<bool>& running)
{
    while (running.load())
    {
        ENetEvent event;
        const int got = enet_host_service(link.client, &event, 50);
        if (got > 0 && event.type == ENET_EVENT_TYPE_CONNECT)
        {
            OnLinkConnected(link);
        }
        else if (got > 0 && event.type == ENET_EVENT_TYPE_RECEIVE)
        {
            OnLinkReceive(link, event.packet->data, event.packet->dataLength);
            enet_packet_destroy(event.packet);
        }
        else if (got > 0 && event.type == ENET_EVENT_TYPE_DISCONNECT)
        {
            // 様子が1回も届かずに切られたら、鍵かバージョンが違う(サーバーのログに理由が出る)
            SetState(link.gotSnapshot ? "切れた。つなぎ直す…" : (link.connected ? "断られた(鍵かバージョンが違う？)。つなぎ直す…" : "つながらなかった(サーバーが止まっている？)。つなぎ直す…"));
            link.peer = nullptr;
            return;
        }

        const double now = SteadyNow();
        if (!link.connected && now - link.connectStarted > kConnectTimeout)
        {
            SetState("つながらなかった(サーバーが止まっている？)。つなぎ直す…");
            enet_peer_reset(link.peer);
            link.peer = nullptr;
            return;
        }
        // (まとめだけ受け取る時は、Azureでまとめが集計し直された時(書き込みの後か10分ごと)にしか届かないので、届かない秒数は見ない。切れたらENetが知らせる)
        if (!m_dbOnly && link.connected && now - link.lastSnapshotAt > kSilentLimit)
        {
            ReportSilence(link, now);
        }
    }
}

// つながったら、すぐ鍵を送る
void RemoteWatcher::OnLinkConnected(WatchLink& link)
{
    link.connected = true;
    link.lastSnapshotAt = SteadyNow();
    if (!m_dbOnly) m_monitor.ClearWatchedHistory();  // つなぎ直すとサーバーはログ・記録を最初から送り直すので、重ならないよう消しておく
    WatchHelloPacket hello{};
    hello.magic = WATCH_HELLO_MAGIC;
    hello.version = WATCH_VERSION;
    snprintf(hello.key, sizeof(hello.key), "%s", link.key.c_str());
    hello.dbOnly = m_dbOnly ? 1 : 0;
    enet_peer_send(link.peer, CHANNEL_EVENT, enet_packet_create(&hello, sizeof(hello), ENET_PACKET_FLAG_RELIABLE));
    enet_host_flush(link.client);
    SetState("鍵を確かめてもらっている…");
}

// 届いた物を、まとめだけ受け取る時は MySQL のまとめとして、見る時は様子のまとめとして入れる(他の合図は使わないので捨てる)
void RemoteWatcher::OnLinkReceive(WatchLink& link, const uint8_t* data, size_t size)
{
    DbStats stats;
    if (m_dbOnly && ParseDbStatsPacket(data, size, stats))
    {
        m_monitor.SetDbStats(std::move(stats));
        link.gotSnapshot = true;
        link.lastSnapshotAt = SteadyNow();
        SetState("Azureのサーバーから記録のまとめを受け取っている", "db-receiving");
    }
    else if (!m_dbOnly && m_monitor.ApplyWatchSnapshot(data, size))
    {
        link.gotSnapshot = true;
        link.lastSnapshotAt = SteadyNow();
        // 見ている間も往復を出しておく(遅くなってきたら、届かなくなる前に分かる)
        SetState("見ている(往復 " + std::to_string(link.peer->roundTripTime) + "ms)", "watching");
    }
}

// 様子がしばらく届かない時に、その理由を往復時間とロス率から書き分けて出す。
// 1回も届いていないだけで「鍵が違う？」と出すと、学校のWi-Fiで往復が1秒を超えた時にも出て、
// 本当は回線が遅いだけなのに鍵を疑わせてしまう。往復が150ms以上かロスが2%以上なら回線、往復が普通なのに届かなければ鍵かバージョンを疑う
void RemoteWatcher::ReportSilence(const WatchLink& link, double now)
{
    const uint32_t rtt = link.peer->roundTripTime;  // ENetが測っている、このPCとサーバーの往復(ミリ秒)
    const float loss = static_cast<float>(link.peer->packetLoss) * 100.0f / static_cast<float>(ENET_PEER_PACKET_LOSS_SCALE);  // ロス率(%)
    const bool slowLine = rtt >= 150 || loss >= 2.0f;  // このPCの回線が遅いか
    char cause[160];
    if (slowLine)
    {
        snprintf(cause, sizeof(cause), "往復 %ums・ロス %.1f%%。このPCの回線が遅い(Wi-Fiが弱い・混んでいる)", rtt, loss);
    }
    else
    {
        snprintf(cause, sizeof(cause), "往復 %ums。回線は普通なので、鍵かバージョンの違いかサーバーの不調を疑う(サーバーのログを確認)", rtt);
    }
    const int silent = static_cast<int>(now - link.lastSnapshotAt);  // 届いていない秒数
    SetState(std::string(link.gotSnapshot ? "様子が" : "最初の様子が") + std::to_string(silent) + "秒届いていない(" + cause + ")",
        slowLine ? "silent-slow" : "silent-normal");
}

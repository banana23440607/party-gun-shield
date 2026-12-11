// ゲーム側の通信(NetworkClient)の中身。サーバーを探してつなぎ、自分の状態・合図を送り、
// 受信スレッドで届いた物を種類ごとの列に積む。ほかの人の状態は、少し過去の時刻で補間して GameScene へ渡す
#include "NetworkClient.h"
#include "../../../shared/BalanceConfig.h"
#include "GameSession.h"   // このPCの番号・ゲームのバージョン(入室した人の情報)・圧縮するか
#include <iphlpapi.h>      // ネットワークの部品が有線かWi-Fiか(GetAdaptersAddresses)
#pragma comment(lib, "Iphlpapi.lib")
#include <cstdio>
#include <cstring>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace
{
    // 現在時刻をミリ秒で取得する(補間の経過時間計算に使う)
    uint64_t NowMillis()
    {
        using namespace std::chrono;
        return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    }

    // aからbへ、割合t(0~1)で線形補間する
    float Lerp(float a, float b, float t)
    {
        return a + (b - a) * t;
    }

    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kTwoPi = kPi * 2.0f;

    // 角度(ラジアン)を最短経路で補間する。単純なfloat lerpだと、例えば-π付近から+π付近への
    // 「実際はほぼ同じ向き」を長い方から回り込んで補間してしまう(グルっと回転して見える)ため専用に用意する
    float LerpAngle(float a, float b, float t)
    {
        float diff = b - a;
        while (diff > kPi)  diff -= kTwoPi;  // 差を(-π, π]の範囲へ正規化し、最短方向に揃える
        while (diff < -kPi) diff += kTwoPi;
        return a + diff * t;
    }

    // 合言葉の欄(固定長8バイト)へ、確実にNUL終端した状態でコピーする(7文字を超える分は切る)
    void CopyRoomCode(char (&dest)[8], const std::string& code)
    {
        size_t n = (code.size() < sizeof(dest) - 1) ? code.size() : sizeof(dest) - 1;
        memcpy(dest, code.c_str(), n);
        memset(dest + n, 0, sizeof(dest) - n);  // 余りは常にゼロ埋め(送信データを一定にする)
    }
}

// 通信の準備: LAN探索用の生のUDPソケットと、ENetのホスト(つなぐ相手はサーバー1つ)を作る。失敗したら false
bool NetworkClient::Init()
{
    WSADATA wsaData{};  // Winsock初期化情報(DISCOVER用の生ソケットに必要)
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
    {
        return false;
    }

    m_discoverSock = socket(AF_INET, SOCK_DGRAM, 0);
    if (m_discoverSock == INVALID_SOCKET)
    {
        return false;
    }

    sockaddr_in localAddr{};        // 自分のソケットに割り当てるアドレス
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(0);  // 空きポートをOSに割り当てさせる
    localAddr.sin_addr.s_addr = INADDR_ANY;

    if (bind(m_discoverSock, (sockaddr*)&localAddr, sizeof(localAddr)) == SOCKET_ERROR)
    {
        return false;
    }

    if (enet_initialize() != 0)
    {
        printf("[NetworkClient] ENetの初期化に失敗しました\n");
        return false;
    }

    // 自分は「サーバーという1つのピアにだけ繋ぐ」クライアントなので、第2引数(peerCount)は1でよい
    m_enetHost = enet_host_create(nullptr, 1, CHANNEL_COUNT, 0, 0);
    if (m_enetHost == nullptr)
    {
        printf("[NetworkClient] ENetホストの作成に失敗しました\n");
        return false;
    }

    // 通信の圧縮。サーバーと同じ設定にする(ゲームとサーバーの両方に --no-compress を付けた時だけ圧縮をやめる。圧縮して届いた物は、ほどく準備が無いと読めない)
    if (GameSession::IsNetCompress()) enet_host_compress_with_range_coder(m_enetHost);

    return true;
}

// LAN探索: 合言葉付きの「DISCOVER:」をLAN全体へ送り、3秒以内に返事をくれたサーバーへつなぐ(つながるまで最大5秒)。
// 見つからない・つなげなければ false
bool NetworkClient::DiscoverServer()
{
    BOOL broadcastEnable = TRUE;  // ブロードキャスト送信を許可するフラグ
    setsockopt(m_discoverSock, SOL_SOCKET, SO_BROADCAST, (char*)&broadcastEnable, sizeof(broadcastEnable));

    sockaddr_in broadcastAddr{};  // LAN全体への送信先
    broadcastAddr.sin_family = AF_INET;
    broadcastAddr.sin_port = htons(PORT);
    broadcastAddr.sin_addr.s_addr = INADDR_BROADCAST;

    const std::string discoverMsg = "DISCOVER:" + m_roomCode;  // サーバー探索メッセージ(合言葉付き。一致しないサーバーは応答しない)
    sendto(m_discoverSock, discoverMsg.c_str(), (int)discoverMsg.size(), 0,
        (sockaddr*)&broadcastAddr, sizeof(broadcastAddr));

    fd_set readSet;  // 受信待ちを監視するソケット集合
    FD_ZERO(&readSet);
    FD_SET(m_discoverSock, &readSet);

    timeval timeout{};  // 応答を待つ最大時間
    timeout.tv_sec = 3;
    timeout.tv_usec = 0;

    if (select(0, &readSet, nullptr, nullptr, &timeout) <= 0)
    {
        printf("[NetworkClient] サーバーが見つかりませんでした\n");
        return false;
    }

    char buf[BUF_SIZE]{};        // 受信バッファ
    sockaddr_in fromAddr{};      // 応答してきたアドレス
    int addrLen = sizeof(fromAddr);
    int received = recvfrom(m_discoverSock, buf, sizeof(buf) - 1, 0, (sockaddr*)&fromAddr, &addrLen);
    if (received <= 0)
    {
        return false;
    }
    buf[received] = '\0';

    const std::string reply(buf);  // "DISCOVER_ACK:IP:port" 形式の応答
    if (reply.substr(0, 13) != "DISCOVER_ACK:")
    {
        return false;
    }

    const std::string body = reply.substr(13);  // "IP:port" 部分
    const size_t colonPos = body.rfind(':');
    if (colonPos == std::string::npos)
    {
        return false;
    }

    const std::string serverIP = body.substr(0, colonPos);        // サーバーのIPアドレス

    // UDPは送信元を偽装できたり、同一LAN上の別の通信が紛れ込んだりし得るため、
    // 想定外の内容(数値に変換できない等)が来てもクラッシュせず、単に「発見失敗」として扱う
    int serverPort = 0;
    try
    {
        serverPort = std::stoi(body.substr(colonPos + 1));  // サーバーのゲーム用ポート
    }
    catch (const std::exception&)
    {
        printf("[NetworkClient] 応答のポート番号が不正でした: %s\n", body.c_str());
        return false;
    }

    printf("[NetworkClient] サーバーを発見: %s:%d\n", serverIP.c_str(), serverPort);

    ENetAddress addr{};
    enet_address_set_host_ip(&addr, serverIP.c_str());  // 既にIPリテラルなので名前解決は不要
    addr.port = static_cast<enet_uint16>(serverPort);

    return ConnectAndStartReceiveLoop(addr, 5000);
}

// host(IPかホスト名):port へ直接つなぐ。totalWaitMs はつながるまで待つ最大のミリ秒。つなげなければ false
bool NetworkClient::ConnectDirect(const std::string& host, int port, int totalWaitMs)
{
    // LANブロードキャストが届かない相手(別回線等)向けに、探索をスキップして直接そのhost:portへ接続する
    // playit.gg等のトンネルはIPリテラルでなくホスト名(例: xxxx.tun.ply.gg)を発行することがあるため、
    // enet_address_set_host_ip(IPリテラル限定)ではなくenet_address_set_host(ホスト名解決も可能)を使う
    ENetAddress addr{};
    if (enet_address_set_host(&addr, host.c_str()) != 0)
    {
        printf("[NetworkClient] サーバーのアドレスを解決できません: %s:%d\n", host.c_str(), port);
        return false;
    }
    addr.port = static_cast<enet_uint16>(port);

    printf("[NetworkClient] サーバーへ直接接続: %s:%d\n", host.c_str(), port);

    return ConnectAndStartReceiveLoop(addr, totalWaitMs);
}

bool NetworkClient::ConnectAndStartReceiveLoop(const ENetAddress& addr, int totalWaitMs)
{
    // この時点ではまだ受信スレッドを起動していないので厳密にはロック不要だが、
    // ENet呼び出しは必ずm_enetMutex経由で行うという規則を崩さないよう、ここでも取っておく
    std::lock_guard<std::mutex> enetLock(m_enetMutex);

    // チャンネル数はサーバー側のenet_host_createと合わせる必要がある(CHANNEL_COUNT個)
    m_serverPeer = enet_host_connect(m_enetHost, &addr, CHANNEL_COUNT, 0);
    if (m_serverPeer == nullptr)
    {
        printf("[NetworkClient] ピアの作成に失敗しました(ENetホストの上限に達している可能性)\n");
        return false;
    }

    // 接続が確立する(CONNECTイベントが返る)まで、最大totalWaitMs待つ。
    // enet_host_serviceは1回の待ちの間は接続要求を再送しないので、短い待ち(50ms)で繰り返し呼ぶ。
    // 長い待ちを1回だと、サーバーがポートを開く前に送った要求(ランチャーの同時起動)が消えたまま時間切れになる
    ENetEvent event{};
    int serviced = 0;
    const uint64_t deadline = NowMillis() + static_cast<uint64_t>(std::max(totalWaitMs, 0));
    while (serviced == 0 && NowMillis() < deadline)
    {
        serviced = enet_host_service(m_enetHost, &event, 50);
    }
    if (serviced <= 0 || event.type != ENET_EVENT_TYPE_CONNECT)
    {
        enet_peer_reset(m_serverPeer);  // タイムアウト/拒否されたピアを解放する
        m_serverPeer = nullptr;
        printf("[NetworkClient] サーバーへの接続に失敗しました\n");
        return false;
    }

    printf("[NetworkClient] サーバーへの接続に成功しました\n");

    // 切れたことに早く気づけるよう、返事が無い時に切断とみなすまでを最長8秒にする(既定は30秒近くかかる)。
    // 引数は、再送の上限の目安(32 = 6回送っても返事が無い)・それでも3秒たつまでは切らない・8秒過ぎたら必ず切る
    enet_peer_timeout(m_serverPeer, 32, 3000, 8000);
    // 下の値は、つながった印(m_connected)を立てるより先に入れる。メインのスレッドは m_connected が true になってから
    // これらを読むので、つなぎ直しのスレッドが書いた途中の値を読むことが無い(atomic の書き込みが「ここまで書いた」の区切りになる)
    m_lastAddr = addr;  // つなぎ直す先として覚えておく
    m_hasLastAddr = true;
    m_hasLastSent = false;  // つなぎ直した時は、最初の状態を必ず送る
    m_hasSentProfile = false;  // プロフィールも送り直す(サーバーが新しくなっているかもしれないので)
    m_hasSentInfo = false;     // 入室した人の情報も、つなぎ直したら送り直す
    m_hasBundleSeq = false;    // まとめの通し番号はつなぎ直すと1から数え直される
    m_connected = true;
    m_running = true;                                                   // 受信ループを回してよい状態にする
    m_receiveThread = std::thread(&NetworkClient::ReceiveLoop, this);    // 受信専用スレッドを開始（Dispose()でjoinできるようdetachしない）

    return true;
}

namespace
{
    // 状態を送らない節約の値
    constexpr int      kTrailingSends = 3;      // 変化が止まってからも送り続ける回数
    constexpr uint64_t kHeartbeatMs = 200;      // 変化が無くても、この間隔で1回は送る
    constexpr float    kPosEpsilon = 0.001f;    // 1mm未満の動きは変化とみなさない
    constexpr float    kRotEpsilon = 0.001f;    // 約0.06度

    // 前に送った状態から、相手の画面に効く変化があるか(位置は1mm、向きは約0.06度、補間の遅れは10ms より小さい違いを無視する)
    bool StateChanged(const PlayerState& a, const PlayerState& b, bool compareHostFields)
    {
        if (std::fabs(a.posX - b.posX) > kPosEpsilon || std::fabs(a.posY - b.posY) > kPosEpsilon ||
            std::fabs(a.posZ - b.posZ) > kPosEpsilon || std::fabs(a.rotY - b.rotY) > kRotEpsilon)
        {
            return true;
        }
        if (a.playerId != b.playerId || a.knockPct != b.knockPct || a.isAlive != b.isAlive || a.isGuarding != b.isGuarding ||
            a.isParryWindow != b.isParryWindow || a.team != b.team ||
            a.isReadyForMatch != b.isReadyForMatch || a.heldWeapon != b.heldWeapon || a.weaponFlags != b.weaponFlags ||
            a.matchHasStarted != b.matchHasStarted || a.isPracticing != b.isPracticing ||
            a.matchGunCount != b.matchGunCount || a.matchShieldCount != b.matchShieldCount ||
            a.pingToServerMs != b.pingToServerMs)
        {
            return true;
        }
        // (名前・モデル・接続時刻はプロフィールで別に送るので、ここでは見ない)
        if (a.netCause != b.netCause || a.wifiSignal != b.wifiSignal || std::abs(a.interpDelayMs - b.interpDelayMs) >= 10)
        {
            return true;  // 回線の様子が変わった(サーバーの管理画面と、審判の巻き戻しに使う)
        }
        // host…の欄はホストの値しか使われない。ホスト以外は試合の残り時間などが毎フレーム変わっても送る理由にならない
        // (compareHostFields はホストの時だけ true)
        if (compareHostFields &&
            (a.hostCaptureProgress != b.hostCaptureProgress || a.hostMatchTimeRemaining != b.hostMatchTimeRemaining ||
             a.hostMatchResult != b.hostMatchResult || a.hostTimeScale != b.hostTimeScale))
        {
            return true;
        }
        return false;
    }
}

// 自分の状態を送る(GameScene が毎フレーム呼ぶ)。変化が無い時は(止まった後の3回と0.2秒に1回を除いて)送らずに数だけ数える。
// 送る時は、通し番号と送った時刻を付けて詰めた形にし、取りこぼしてよい送り方で送る
void NetworkClient::SendPlayerState(const PlayerState& state, bool isHost)
{
    if (!m_connected || m_serverPeer == nullptr)
    {
        return;
    }

    // 名前・モデル・接続時刻は、変わった時だけ別に送る。状態より先に送り、受け取る側が名前を知ってから状態を使えるようにする
    SendProfileIfChanged(state);

    // 変化が無ければ送らない。止まってから3回までと、0.2秒に1回は送る
    const uint64_t now = NowMillis();
    if (m_hasLastSent && !StateChanged(state, m_lastSentState, isHost))
    {
        if (m_unchangedSends >= kTrailingSends && now - m_lastStateSentAt < kHeartbeatMs)
        {
            m_stateCounts.skipped++;
            return;
        }
        m_unchangedSends++;
    }
    else
    {
        m_unchangedSends = 0;
    }
    m_lastSentState = state;
    m_hasLastSent = true;
    m_lastStateSentAt = now;
    m_stateCounts.sent++;

    // 毎フレーム変わる欄だけの形(PlayerStateWire)にしてから、送る時に詰める(合言葉は入れない。サーバーはプロフィールで確かめる)
    PlayerStateWire toSend = ToWire(state);
    // 通し番号。サーバーは番号の飛びで「届かなかった通数」を見つけ、前後の中身と並べて記録する。0は「番号なし」なので飛ばす
    if (++m_stateSeq == 0) m_stateSeq = 1;
    toSend.stateSeq = m_stateSeq;
    // 送った時刻(ミリ秒の下16ビット)。受け取る側はこれで並べ、届く間隔がばらついても等間隔に描く
    const uint16_t sendTime = static_cast<uint16_t>(now);
    toSend.sendTimeLo = static_cast<unsigned char>(sendTime & 0xFF);
    toSend.sendTimeHi = static_cast<unsigned char>(sendTime >> 8);
    // 通し番号付きのまとめを受け取れること・送った時刻を入れていることを伝える
    toSend.netCaps = NET_CAP_BUNDLE_SEQ | NET_CAP_SEND_TIME;

    // 毎フレームの状態はUnreliable(フラグ0)で送る。フラグ無しでも内部的にシーケンス番号は使われるため、
    // ジッターで遅れて届いた古いパケットはENetが自動で捨ててくれる(座標がガタつかない)。
    // 発射・命中・パリィの合図はここには乗せず、SendGameEventで別に送る
    // 詰めた形(先頭の目印1バイト + 27バイト。ホストと、試合開始を押した人だけ +11バイト。詰める前の PlayerStateWire は88バイト)
    uint8_t packed[1 + PACKED_STATE_MAX_SIZE];  // 送る中身
    packed[0] = PACKED_STATE_TAG;
    const size_t packedSize = 1 + PackStateEntry(toSend, isHost || state.matchHasStarted, packed + 1);
    ENetPacket* statePacket = enet_packet_create(packed, packedSize, 0);

    // enet_peer_send/enet_host_serviceは受信スレッドと同じm_enetHostを触るため、ここで直列化する
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    enet_peer_send(m_serverPeer, CHANNEL_STATE, statePacket);

    // enet_peer_sendは送信キューに積むだけなので、受信スレッドが次に回るのを待たずにここで送り出す。
    // 受信スレッドは何も届かない間、ソケットで最大2ミリ秒待つ(送る物を積んでも起きない)ので、任せるとその分だけ送るのが遅れる
    // (Sleep で待っていた頃は約15.6ミリ秒寝ることがあり、遅延の計測で往復時間が約15.6ミリ秒刻みに揃っていたことから見つけた)。以下の送信も同じ
    enet_host_flush(m_enetHost);
}

// 名前・モデル・接続時刻(プロフィール)が前に送った物から変わっていたら、必ず届く送り方で送る。
// つないでから最初に送った時は、入室した人の情報も1回だけ送る。SendPlayerState から、状態より先に呼ぶ
void NetworkClient::SendProfileIfChanged(const PlayerState& state)
{
    PlayerProfilePacket profile{};  // 今の自分のプロフィール
    CopyRoomCode(profile.roomCode, m_roomCode);
    profile.magic = PLAYER_PROFILE_MAGIC;
    profile.playerId = state.playerId;
    profile.connectedAtEpochMs = state.connectedAtEpochMs;
    memcpy(profile.nickname, state.nickname, sizeof(profile.nickname));
    memcpy(profile.modelId, state.modelId, sizeof(profile.modelId));
    if (m_hasSentProfile && memcmp(&profile, &m_lastSentProfile, sizeof(profile)) == 0)
    {
        return;  // 変わっていない
    }
    m_lastSentProfile = profile;
    m_hasSentProfile = true;

    // 必ず届く送り方で、合図と同じチャンネルに送る(サーバーが覚えて、後から入った人にも送る)
    ENetPacket* packet = enet_packet_create(&profile, sizeof(profile), ENET_PACKET_FLAG_RELIABLE);
    {
        std::lock_guard<std::mutex> enetLock(m_enetMutex);
        enet_peer_send(m_serverPeer, CHANNEL_EVENT, packet);
        enet_host_flush(m_enetHost);
    }
    // つないでから最初にプロフィールを送った時に、入室した人の情報も1回だけ送る
    if (!m_hasSentInfo)
    {
        m_hasSentInfo = true;
        SendClientInfo(state.playerId);
    }
}

namespace
{
    // サーバーへつなぐのに使っている、このPCのアドレス(家や学校の中のアドレス。例: 192.168.0.12)を調べる(調べられなければ空)。
    // UDPのソケットをサーバーの宛先へconnectすると、OSが「どのアドレスから出すか」を決めるので、それをgetsocknameで読む
    // (connectは宛先を決めるだけで、パケットは送らない)。サーバーからは、ルーターを通った後のグローバルなアドレスしか見えないため
    std::string LocalAddressToward(const ENetAddress& server)
    {
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) return std::string();
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = server.host;   // ENetの宛先は、ネットワークのバイト順のまま入っている
        to.sin_port = htons(server.port);
        std::string result;
        if (connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0)
        {
            sockaddr_in local{};
            int len = sizeof(local);
            if (getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0)
            {
                char text[INET_ADDRSTRLEN]{};
                if (inet_ntop(AF_INET, &local.sin_addr, text, sizeof(text))) result = text;
            }
        }
        closesocket(s);
        return result;
    }

    // そのアドレスを持っているネットワークの部品が、有線かWi-Fiかを調べる(0=不明 1=有線 2=Wi-Fi)
    int NetTypeOf(const std::string& localIp)
    {
        if (localIp.empty()) return 0;
        ULONG size = 16 * 1024;
        std::vector<unsigned char> buf(size);
        auto* list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
        if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, list, &size) == ERROR_BUFFER_OVERFLOW)
        {
            buf.resize(size);
            list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
            if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, list, &size) != NO_ERROR) return 0;
        }
        for (auto* a = list; a != nullptr; a = a->Next)
        {
            for (auto* u = a->FirstUnicastAddress; u != nullptr; u = u->Next)
            {
                char text[INET_ADDRSTRLEN]{};
                const auto* in = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
                if (!inet_ntop(AF_INET, &in->sin_addr, text, sizeof(text)) || localIp != text) continue;
                if (a->IfType == IF_TYPE_IEEE80211) return 2;      // Wi-Fi
                if (a->IfType == IF_TYPE_ETHERNET_CSMACD) return 1; // 有線
                return 0;
            }
        }
        return 0;
    }
}

// ロビーの「戦績」を開いている間(10秒ごと)に、サーバーへ記録のまとめを頼む(答えは受信スレッドが m_dbStats に入れる)
void NetworkClient::RequestDbStats()
{
    if (!m_connected || m_serverPeer == nullptr) return;
    DbStatsRequestPacket request{};
    CopyRoomCode(request.roomCode, m_roomCode);
    request.magic = DB_STATS_REQUEST_MAGIC;
    // 必ず届く送り方で送る(サーバーは中継せず、頼んだ人にだけ答える)
    ENetPacket* packet = enet_packet_create(&request, sizeof(request), ENET_PACKET_FLAG_RELIABLE);
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    enet_peer_send(m_serverPeer, CHANNEL_EVENT, packet);
    enet_host_flush(m_enetHost);
}

bool NetworkClient::GetDbStats(DbStats& out, int& received)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    received = m_dbStatsCount;
    if (m_dbStatsCount == 0) return false;
    out = m_dbStats;
    return true;
}

// 入室した人の情報(PCの番号・このPCのアドレス・ゲームのバージョン・有線かWi-Fiか)をサーバーへ1回送る。サーバーはMySQLの入室の記録に使う
void NetworkClient::SendClientInfo(int playerId)
{
    ClientInfoPacket info{};
    CopyRoomCode(info.roomCode, m_roomCode);
    info.magic = CLIENT_INFO_MAGIC;
    info.playerId = playerId;
    strncpy_s(info.playerUuid, GameSession::GetPlayerUuid().c_str(), sizeof(info.playerUuid) - 1);
    const std::string localIp = m_hasLastAddr ? LocalAddressToward(m_lastAddr) : std::string();  // このPCのアドレス
    strncpy_s(info.privateIp, localIp.c_str(), sizeof(info.privateIp) - 1);
    strncpy_s(info.gameVersion, GameSession::GetGameVersion(), sizeof(info.gameVersion) - 1);
    info.netType = NetTypeOf(localIp);
    // 必ず届く送り方で送る(サーバーは中継しない)
    ENetPacket* packet = enet_packet_create(&info, sizeof(info), ENET_PACKET_FLAG_RELIABLE);
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    enet_peer_send(m_serverPeer, CHANNEL_EVENT, packet);
    enet_host_flush(m_enetHost);
}

// 合図を1件送る(つながっていなければ何もしない)。合言葉と目印はここで入れる
void NetworkClient::SendGameEvent(const GameEventPacket& gameEvent)
{
    if (!m_connected || m_serverPeer == nullptr)
    {
        return;
    }

    GameEventPacket toSend = gameEvent;
    CopyRoomCode(toSend.roomCode, m_roomCode);
    toSend.magic = GAME_EVENT_MAGIC;

    // 1回きりの合図なので、Reliableで1通だけ送る(落ちてもENetが再送する。2通送らないので受け取る側で重複しない)
    ENetPacket* packet = enet_packet_create(&toSend, sizeof(GameEventPacket), ENET_PACKET_FLAG_RELIABLE);
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    enet_peer_send(m_serverPeer, CHANNEL_EVENT, packet);
    enet_host_flush(m_enetHost);
}

// 試合のルールを送る(ホストが試合開始の時に1回)。合言葉と目印はここで入れる
void NetworkClient::SendMatchRules(const MatchRulesPacket& rules)
{
    if (!m_connected || m_serverPeer == nullptr)
    {
        return;
    }

    MatchRulesPacket toSend = rules;
    CopyRoomCode(toSend.roomCode, m_roomCode);
    toSend.magic = MATCH_RULES_MAGIC;

    // 1回きりで確実に届いてほしいのでReliableで送る(毎フレームのPlayerStateとは別のメッセージ)
    ENetPacket* packet = enet_packet_create(&toSend, sizeof(MatchRulesPacket), ENET_PACKET_FLAG_RELIABLE);
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    enet_peer_send(m_serverPeer, CHANNEL_EVENT, packet);
    enet_host_flush(m_enetHost);
}

// 全員へ ping を1回送る(GameScene が1秒に1回呼ぶ)。送った番号と時刻を、ロス率を出すために12秒分覚えておく
void NetworkClient::SendPing()
{
    if (!m_connected || m_serverPeer == nullptr)
    {
        return;
    }

    const uint64_t now = NowMillis();
    PingPacket ping{};
    CopyRoomCode(ping.roomCode, m_roomCode);
    ping.magic = PING_MAGIC;
    ping.senderId = m_localPlayerId.load();
    ping.targetId = -1;
    ping.isPong = 0;
    ping.sentAtMs = static_cast<unsigned int>(now);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ping.seq = ++m_pingSeq;
        m_pingsSent.push_back({ ping.seq, now });
        while (!m_pingsSent.empty() && now - m_pingsSent.front().at > 12000)
        {
            m_pingsSent.pop_front();
        }
    }

    // 取りこぼしてよい送り方で送る(落ちたらロスとして数える。送り直しの時間を往復時間に入れない)
    ENetPacket* packet = enet_packet_create(&ping, sizeof(PingPacket), 0);
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    enet_peer_send(m_serverPeer, CHANNEL_STATE, packet);
    enet_host_flush(m_enetHost);
}

// サーバーから届かなかったまとめ(番号 firstSeq から lostCount 通)を知らせる。NoteBundleSeq が番号の飛びを見つけた時に、受信スレッドから呼ぶ
// (受信スレッドが次の周回で送り出すので、ここでは flush しない)
void NetworkClient::SendBundleLossReport(unsigned int firstSeq, unsigned int lostCount)
{
    if (!m_connected || m_serverPeer == nullptr)
    {
        return;
    }
    BundleLossReport report{};
    CopyRoomCode(report.roomCode, m_roomCode);
    report.magic = BUNDLE_LOSS_MAGIC;
    report.senderId = m_localPlayerId.load();
    report.firstSeq = firstSeq;
    report.lostCount = lostCount;
    // 知らせは確実に届ける送り方で送る(知らせ自体が落ちると数が合わなくなるため)
    ENetPacket* packet = enet_packet_create(&report, sizeof(report), ENET_PACKET_FLAG_RELIABLE);
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    enet_peer_send(m_serverPeer, CHANNEL_EVENT, packet);
}

// 届いた ping に pong を返す(宛先は ping を送った人)。受信スレッドから呼ぶ
void NetworkClient::ReplyPong(const PingPacket& ping)
{
    if (!m_connected || m_serverPeer == nullptr)
    {
        return;
    }
    PingPacket pong = ping;  // 通し番号と送った時刻はそのまま返す
    CopyRoomCode(pong.roomCode, m_roomCode);
    pong.senderId = m_localPlayerId.load();
    pong.targetId = ping.senderId;
    pong.isPong = 1;

    // 受信スレッドの次の周回を待たず、その場で送り出す
    ENetPacket* packet = enet_packet_create(&pong, sizeof(PingPacket), 0);
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    enet_peer_send(m_serverPeer, CHANNEL_STATE, packet);
    enet_host_flush(m_enetHost);
}

// 相手ごとの往復時間の集計を作る(F4の通信パネル用)。12秒返事の無い相手は外す
std::vector<NetworkClient::PeerLatency> NetworkClient::GetPeerLatencies()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const uint64_t now = NowMillis();
    std::vector<PeerLatency> result;

    for (auto it = m_pongs.begin(); it != m_pongs.end(); )
    {
        auto& samples = it->second;
        while (!samples.empty() && now - samples.front().receivedAt > 12000)
        {
            samples.pop_front();
        }
        if (samples.empty())
        {
            it = m_pongs.erase(it);  // 12秒返事の無い人(抜けた人)は外す
            continue;
        }

        PeerLatency l;
        l.playerId = it->first;
        l.lastRttMs = samples.back().rttMs;
        float sum = 0.0f;
        float diffSum = 0.0f;
        int count = 0;
        int diffCount = 0;
        float prev = -1.0f;
        for (const auto& s : samples)
        {
            if (now - s.receivedAt > 10000) continue;  // 平均とゆらぎは直近10秒
            sum += s.rttMs;
            count++;
            if (prev >= 0.0f)
            {
                diffSum += std::fabs(s.rttMs - prev);
                diffCount++;
            }
            prev = s.rttMs;
        }
        l.samples = count;
        l.avgRttMs = (count > 0) ? sum / static_cast<float>(count) : l.lastRttMs;
        l.jitterMs = (diffCount > 0) ? diffSum / static_cast<float>(diffCount) : 0.0f;

        // ロス率: 2〜12秒前に送ったping(まだ返事が来る途中の物は数えない)のうち、この人から返ってこなかった割合。
        // その人が入ってくる前に送ったpingまで数えると、入った直後に100%と出てしまうので、
        // 手元に残っている一番古い返事の番号より前のpingは数えない
        int sent = 0;
        int answered = 0;
        const unsigned int firstSeq = samples.front().seq;
        for (const auto& p : m_pingsSent)
        {
            const uint64_t age = now - p.at;
            if (age < 2000 || age > 12000 || p.seq < firstSeq) continue;
            sent++;
            for (const auto& s : samples)
            {
                if (s.seq == p.seq) { answered++; break; }
            }
        }
        l.lossPercent = (sent > 0) ? 100.0f * static_cast<float>(sent - answered) / static_cast<float>(sent) : 0.0f;
        result.push_back(l);
        ++it;
    }
    return result;
}

// サーバーとの往復時間・その揺れ(ミリ秒)・ロス率(%)。ENetが測っている値をそのまま読む
NetworkClient::ServerLatency NetworkClient::GetServerLatency()
{
    ServerLatency l;
    // 切れている間は鍵を取らずに返す(つなぎ直しのスレッドが、つながるまで最大3秒 ENet の鍵を持つので、待つと画面が止まる)
    if (!m_connected) return l;
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    if (!m_connected || m_serverPeer == nullptr)
    {
        return l;
    }
    l.connected = true;
    l.rttMs = m_serverPeer->roundTripTime;
    l.rttVarianceMs = m_serverPeer->roundTripTimeVariance;
    l.lossPercent = static_cast<float>(m_serverPeer->packetLoss) * 100.0f / static_cast<float>(ENET_PEER_PACKET_LOSS_SCALE);
    return l;
}

// 受け取った試合のルールを全部取り出し、列を空にする
std::vector<MatchRulesPacket> NetworkClient::GetAndClearMatchRules()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<MatchRulesPacket> result;
    result.swap(m_matchRules);
    return result;
}

// 抜ける知らせを最後に1回送る(状態の形で wantsDisconnect を立てる)。GameScene を片付ける時(dispose)に呼ぶ
void NetworkClient::SendDisconnect(int playerId)
{
    if (!m_connected || m_serverPeer == nullptr)
    {
        return;
    }

    PlayerStateWire state{};          // 切断合図用の状態(IDと合図だけ使う)
    state.playerId = playerId;
    state.wantsDisconnect = true;

    // 切断合図は確実に届いてほしいので必ずReliableで送る(毎フレームの状態と同じ、詰めた形)
    uint8_t packed[1 + PACKED_STATE_MAX_SIZE];
    packed[0] = PACKED_STATE_TAG;
    const size_t packedSize = 1 + PackStateEntry(state, false, packed + 1);
    ENetPacket* packet = enet_packet_create(packed, packedSize, ENET_PACKET_FLAG_RELIABLE);

    // enet_peer_send/enet_host_flushは受信スレッドと同じm_enetHostを触るため、ここで直列化する
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    enet_peer_send(m_serverPeer, CHANNEL_EVENT, packet);

    // enet_peer_sendは送信キューに積むだけで、実際の送出はenet_host_service/enet_host_flushが
    // 呼ばれた時に行われる。直後にDispose()でホストごと破棄されるとこの1件が送られずに消えて
    // しまうため、ここで明示的にflushしてその場で送り出す(届いたかの確認までは待たない)
    enet_host_flush(m_enetHost);
}

// 受信スレッドの中身。m_running が false になるまで、擬似遅延で待たせた物を渡し、ENetから1件ずつ取り出して種類ごとに扱う
void NetworkClient::ReceiveLoop()
{
    ENetEvent event;
    m_lagRandom.seed(std::random_device{}());

    while (m_running)
    {
        // 擬似遅延で待たせている物のうち、時間が来た物をゲームに渡す
        ReleaseDelayedPackets();

        // 届いた物を1件取り出す(待たない)。この呼び出し自体がUDP送受信・ACK・再送・
        // pingによる生存確認・送信キューのflushをすべてまとめて行う(ENetの心臓部)。
        // メインスレッド側のSendPlayerState/SendDisconnectと同じm_enetHostを触るため、ここも同じロックで直列化する。
        //
        // timeoutに正の値を渡すと、enet_host_service内部でselect相当のブロッキング待機(enet_socket_wait)が
        // 走り、その間ずっとm_enetMutexを持ちっぱなしになる。受信スレッドはこのループをほぼ隙間無く回すため、
        // 結果的にロックがほぼ常時ふさがり、メインスレッドの毎フレームSendPlayerStateが待たされ続けて
        // FPSがカクつく不具合が実際に起きた。
        // 対策: timeout=0(ノンブロッキング)にしてロックの保持時間を一瞬にし、待機はロックの外で行う。
        // なお送信キューのflush(enet_peer_send分の実送出)はtimeoutの値に関係なく毎回先頭で行われるため、
        // timeout=0にしても送信が遅れることは無い(protocol.cのenet_host_service実装で確認済み)
        int serviced;
        {
            std::lock_guard<std::mutex> enetLock(m_enetMutex);
            serviced = enet_host_service(m_enetHost, &event, 0);
        }

        if (!m_running)
        {
            if (serviced > 0 && event.type == ENET_EVENT_TYPE_RECEIVE)
            {
                enet_packet_destroy(event.packet);  // Dispose()に入れ替わるタイミングで受け取った分もリークさせない
            }
            break;  // Dispose()でm_enetHostが破棄される前にここで終了する
        }

        if (serviced <= 0)
        {
            // 何も起きなかった場合だけ、ロックの外で待つ(busy-loopでCPUを食い潰さないため)。
            // ロックを離した状態で待つので、この間メインスレッドのSendPlayerStateは即座にロックを取れる。
            // Sleep で待つと、Windowsでは2ミリ秒のつもりが約15.6ミリ秒寝ることがあり、その間に届いた物に
            // 気づくのが遅れる。そこでENetのソケットで待ち、届いた瞬間に起きる(何も無ければ最大2ミリ秒)。
            // ソケットを見るだけでm_enetHostの中身は触らないので、ロックの外で呼んでよい
            enet_uint32 condition = ENET_SOCKET_WAIT_RECEIVE;
            enet_socket_wait(m_enetHost->socket, &condition, 2);
            continue;
        }

        if (event.type == ENET_EVENT_TYPE_DISCONNECT)
        {
            m_connected = false;  // サーバー側から切断された(タイムアウトによる自動切断も含む)
            continue;
        }

        if (event.type != ENET_EVENT_TYPE_RECEIVE)
        {
            continue;  // CONNECT等、ここでは扱わないイベント(接続確立はConnectAndStartReceiveLoop側で完結)
        }

        if (HandleControlPacket(event.packet))  // 戦績の答え・試合のルール・サーバーからの知らせ(擬似遅延を通さない)
        {
            continue;
        }
        DeliverWithPseudoLag(event.packet);    // 状態・合図・ping/pong(擬似遅延を通す)
    }
}

// 擬似遅延を通さない、知らせの類(戦績の答え・試合のルール・サーバーからの知らせ)。扱った時は packet を捨てて true
// (受信ループから呼ぶ)
bool NetworkClient::HandleControlPacket(ENetPacket* packet)
{
    // ロビーの「戦績」の答え。大きさが毎回違うので、大きさで見分ける物より先に、頭の目印で見分ける
    if (IsDbStatsPacket(packet->data, packet->dataLength))
    {
        DbStats stats;
        const bool ok = ParseDbStatsPacket(packet->data, packet->dataLength, stats);
        enet_packet_destroy(packet);
        if (ok)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_dbStats = std::move(stats);
            m_dbStatsCount++;
        }
        return true;
    }

    // 試合のルール(ホストが試合開始時に1回だけ送る)。GameScene側が試合開始の暗転の中で適用する
    if (packet->dataLength == sizeof(MatchRulesPacket))
    {
        MatchRulesPacket rules{};
        memcpy(&rules, packet->data, sizeof(MatchRulesPacket));
        enet_packet_destroy(packet);
        if (rules.magic == MATCH_RULES_MAGIC)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_matchRules.push_back(rules);
        }
        return true;
    }

    // サーバーからの知らせ(合言葉が違う → GameScene が画面に案内を出す。審判をする → 試合中の判定をサーバーに任せる)
    if (packet->dataLength == sizeof(ServerNoticePacket))
    {
        ServerNoticePacket notice{};
        memcpy(&notice, packet->data, sizeof(ServerNoticePacket));
        enet_packet_destroy(packet);
        if (notice.magic == SERVER_NOTICE_MAGIC && notice.type == static_cast<int>(ServerNoticeType::RoomCodeMismatch))
        {
            m_roomCodeRejected = true;
        }
        if (notice.magic == SERVER_NOTICE_MAGIC && notice.type == static_cast<int>(ServerNoticeType::RefereeEnabled))
        {
            m_serverReferee = true;  // このサーバーは試合中の判定をする(サーバー審判方式)
        }
        return true;
    }
    return false;
}

// 状態・合図・ping/pong を、擬似遅延(ロス・遅れ・ゆらぎ)を通してゲームに渡す。packet はここで捨てる
// (受信ループから呼ぶ。擬似遅延が無く、待たせている物も無ければ、その場で HandlePacket へ渡す)
void NetworkClient::DeliverWithPseudoLag(ENetPacket* packet)
{
    PseudoLagSettings lag;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        lag = m_pseudoLag;
    }

    // ロス: 取りこぼしてよい送り方の物(状態・ping/pong)だけ落とす。確実に届く送り方の物(合図)は落とさない
    const bool reliable = (packet->flags & ENET_PACKET_FLAG_RELIABLE) != 0;
    if (!reliable && lag.lossPercent > 0.0f &&
        std::uniform_real_distribution<float>(0.0f, 100.0f)(m_lagRandom) < lag.lossPercent)
    {
        enet_packet_destroy(packet);
        return;
    }

    if (lag.delayMs <= 0 && lag.jitterMs <= 0 && m_delayedPackets.empty())
    {
        HandlePacket(packet->data, packet->dataLength);
        enet_packet_destroy(packet);
        return;
    }

    // 待たせる時間 = 遅延 ± ゆらぎ。前の物より先に渡さないので、届く順番は入れ替わらない
    const int jitter = (lag.jitterMs > 0) ? std::uniform_int_distribution<int>(-lag.jitterMs, lag.jitterMs)(m_lagRandom) : 0;
    const uint64_t releaseAt = std::max(m_lastReleaseAt, NowMillis() + static_cast<uint64_t>(std::max(lag.delayMs + jitter, 0)));
    m_lastReleaseAt = releaseAt;
    m_delayedPackets.push_back({ releaseAt, std::vector<uint8_t>(packet->data, packet->data + packet->dataLength) });
    enet_packet_destroy(packet);
}


// 擬似遅延の設定(遅れ・ゆらぎはミリ秒、ロスは%)。ホストの試合のルールで決まった値が入る
void NetworkClient::SetPseudoLag(int delayMs, int jitterMs, float lossPercent)
{
    // 値はホストから届くので、ロビーで選べる範囲(遅れ0〜300ms・ゆらぎ0〜100ms・ロス0〜30%)に収めてから使う
    std::lock_guard<std::mutex> lock(m_mutex);
    m_pseudoLag.delayMs = std::clamp(delayMs, 0, 300);
    m_pseudoLag.jitterMs = std::clamp(jitterMs, 0, 100);
    m_pseudoLag.lossPercent = std::clamp(lossPercent, 0.0f, 30.0f);
}

// 擬似遅延で待たせている物のうち、渡す時刻が来た物を、積んだ順に HandlePacket へ渡す(受信スレッドから呼ぶ)
void NetworkClient::ReleaseDelayedPackets()
{
    const uint64_t now = NowMillis();
    while (!m_delayedPackets.empty() && m_delayedPackets.front().releaseAt <= now)
    {
        const DelayedPacket packet = std::move(m_delayedPackets.front());
        m_delayedPackets.pop_front();
        HandlePacket(packet.data.data(), packet.data.size());
    }
}

// 受け取った1件を、種類ごとの関数へ渡す(部品はこの下に同じ順で並ぶ)。
// 見分ける順番に意味がある(目印 → 決まった大きさ → まとめ → 名前 → 1人分の状態)ので、上から順に試す
void NetworkClient::HandlePacket(const uint8_t* data, size_t size)
{
    // 詰めた形の状態。大きさではなく、先頭の1バイトの目印で見分ける
    if (size >= 1 && data[0] == PACKED_BUNDLE_TAG)
    {
        HandlePackedBundle(data, size);  // まとめた状態
        return;
    }
    // 1人分の状態(サーバーがそのまま配る、抜ける合図)
    if (size >= 1 && data[0] == PACKED_STATE_TAG)
    {
        PlayerStateWire wire{};
        size_t used = 0;
        if (UnpackStateEntry(data + 1, size - 1, wire, nullptr, used)) HandleStateWire(wire);
        return;
    }
    if (size == sizeof(PingPacket))
    {
        HandlePing(data);       // 遅延の計測のping/pong
        return;
    }
    if (size == sizeof(GameEventPacket))
    {
        HandleGameEvent(data);  // 発射・命中・パリィなどの合図
        return;
    }
    if (HandleStateBundle(data, size))
    {
        return;                 // サーバーがまとめて送ってきた、何人分かの状態(通し番号付き・無し)
    }
    if (size == sizeof(PlayerProfilePacket))
    {
        HandleProfile(data);    // 名前・モデル・接続時刻
        return;
    }

    if (size != sizeof(PlayerStateWire))
    {
        return;  // 知らない大きさのパケットは無視
    }

    PlayerStateWire wire{};  // 受信したプレイヤー状態(毎フレーム変わる欄だけ)
    memcpy(&wire, data, sizeof(wire));
    HandleStateWire(wire);
}

// まとめの通し番号を数える。番号が飛んでいたら、届かなかった分をサーバーへ知らせる。古い番号(順番が入れ替わった物)は数えない
// (詰めた形のまとめと、通し番号付きのまとめの両方から呼ぶ。10万通以上の飛びは、おかしな番号とみなして知らせない)
void NetworkClient::NoteBundleSeq(unsigned int seq)
{
    if (m_hasBundleSeq && seq > m_lastBundleSeq + 1)
    {
        const unsigned int lost = seq - m_lastBundleSeq - 1;  // 届かなかった通数
        if (lost < 100000) SendBundleLossReport(m_lastBundleSeq + 1, lost);
    }
    if (!m_hasBundleSeq || seq > m_lastBundleSeq)
    {
        m_lastBundleSeq = seq;
        m_hasBundleSeq = true;
    }
}

// 詰めた形のまとめ: 通し番号を数えてから、1人分ずつ戻して、1通ずつ届いた時と同じに扱う(HandleStateWire)
void NetworkClient::HandlePackedBundle(const uint8_t* data, size_t size)
{
    int count = 0;      // 入っている人数
    uint32_t seq = 0;   // 通し番号
    if (!UnpackBundleHeader(data, size, count, seq)) return;
    NoteBundleSeq(seq);
    size_t offset = PACKED_BUNDLE_HEADER_SIZE;  // 次の1人分が始まる所
    for (int i = 0; i < count; i++)
    {
        PlayerStateWire wire{};
        size_t used = 0;
        if (!UnpackStateEntry(data + offset, size - offset, wire, nullptr, used)) return;  // 途中で切れている物は、そこまでにする
        offset += used;
        HandleStateWire(wire);
    }
}

// 遅延の計測のping/pong。pingにはここ(受信スレッド)ですぐpongを返す(画面の更新を待たず、通信そのものの遅れを測るため)。
// 自分宛てのpongなら、送った時刻との差を往復時間として記録する
void NetworkClient::HandlePing(const uint8_t* data)
{
    PingPacket ping{};
    memcpy(&ping, data, sizeof(PingPacket));
    if (ping.magic != PING_MAGIC)
    {
        return;
    }
    const int me = m_localPlayerId.load();
    if (ping.isPong == 0)
    {
        if (ping.senderId != me)
        {
            ReplyPong(ping);
        }
    }
    else if (ping.targetId == me)
    {
        const uint64_t now = NowMillis();
        const unsigned int elapsed = static_cast<unsigned int>(now) - ping.sentAtMs;  // 32bitの差なので一周しても正しい
        std::lock_guard<std::mutex> lock(m_mutex);
        auto& samples = m_pongs[ping.senderId];
        samples.push_back({ ping.seq, now, static_cast<float>(elapsed) });
        while (!samples.empty() && now - samples.front().receivedAt > 12000)
        {
            samples.pop_front();
        }
    }
}

// 発射・命中・パリィの合図(1件ごとにReliableで1通だけ届く)。種類ごとのキューに積み、宛先の絞り込みはGameScene側で行う
void NetworkClient::HandleGameEvent(const uint8_t* data)
{
    GameEventPacket gameEvent{};
    memcpy(&gameEvent, data, sizeof(GameEventPacket));
    if (gameEvent.magic != GAME_EVENT_MAGIC)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    switch (static_cast<GameEventType>(gameEvent.type))
    {
    case GameEventType::Fire:      m_fireEvents.push_back(gameEvent); break;
    case GameEventType::ShieldHit: m_shieldHitEvents.push_back(gameEvent); break;
    case GameEventType::HpHit:     m_hpHitEvents.push_back(gameEvent); break;
    case GameEventType::Parry:     m_parryEvents.push_back(gameEvent); break;
    case GameEventType::Kill:
    case GameEventType::CounterKill:
    case GameEventType::ShieldBreak: m_highlightEvents.push_back(gameEvent); break;
    case GameEventType::Knock:     m_knockEvents.push_back(gameEvent); break;   // 吹っ飛ばした(突進が当たった時もこれ)
    case GameEventType::BombIgnite:
    case GameEventType::BombMove:      // 爆弾積み木が転がった・落ちた・爆発した(審判ありはサーバー、審判なしは撃った人・押した人、ぶつかって爆発した時は火を付けた人が送る)
    case GameEventType::ItemSpawn:
    case GameEventType::ItemPickup:
    case GameEventType::BulletUpdate:
    case GameEventType::BulletGone:
    case GameEventType::CaptureState:  // サーバーが計算した拠点の制圧ゲージ
    case GameEventType::BlastFx:   m_propEvents.push_back(gameEvent); break;    // 爆弾・アイテム・弾の動き・制圧ゲージ・爆発の見た目は、1つの列にまとめる
    case GameEventType::MatchStart:  // サーバーからの試合開始の合図(targetId=銃の陣営の人数、shotKind=盾の陣営の人数)。ロビーで受け取るので、試合中の合図とは別に置く
        m_serverMatchStart = true;
        m_serverMatchGun = gameEvent.targetId;
        m_serverMatchShield = gameEvent.shotKind;
        m_serverMatchLateJoin = (gameEvent.damage > 0.5f);  // 試合の途中で入ってきた(この試合は観戦で見る)
        break;
    default: break;  // 知らない種類(新しいバージョンのゲームからの合図等)は無視する
    }
}

// サーバーがまとめて送ってきた、何人分かの状態。扱えた時は true(大きさ・目印が合わなければ false で、次の見分け方へ進む)
bool NetworkClient::HandleStateBundle(const uint8_t* data, size_t size)
{
    // 通し番号付きのまとめ。番号が飛んでいたら、届かなかった分をサーバーへ知らせてから、中身は1人分ずつ、1通ずつ届いた時と同じに扱う
    if (size >= sizeof(StateBundleHeader2))
    {
        StateBundleHeader2 header{};
        memcpy(&header, data, sizeof(header));
        if (header.magic == STATE_BUNDLE2_MAGIC && header.count >= 0 && header.count <= STATE_BUNDLE_MAX
            && size == sizeof(header) + sizeof(PlayerStateWire) * static_cast<size_t>(header.count))
        {
            NoteBundleSeq(header.seq);
            HandleWireArray(data + sizeof(header), header.count);
            return true;
        }
    }

    // 通し番号の無いまとめ(古い形)。1人分ずつ取り出して、1通ずつ届いた時と同じに扱う
    if (size >= sizeof(StateBundleHeader))
    {
        StateBundleHeader header{};
        memcpy(&header, data, sizeof(header));
        if (header.magic == STATE_BUNDLE_MAGIC && header.count >= 0 && header.count <= STATE_BUNDLE_MAX
            && size == sizeof(header) + sizeof(PlayerStateWire) * static_cast<size_t>(header.count))
        {
            HandleWireArray(data + sizeof(header), header.count);
            return true;
        }
    }
    return false;
}

// 1人分の状態(PlayerStateWire)が count 個並んでいる所から、1人分ずつ取り出して扱う
// (通し番号付き・無しの2種類のまとめから呼ぶ)
void NetworkClient::HandleWireArray(const uint8_t* first, int count)
{
    for (int i = 0; i < count; i++)
    {
        PlayerStateWire wire{};
        memcpy(&wire, first + sizeof(PlayerStateWire) * static_cast<size_t>(i), sizeof(wire));
        HandleStateWire(wire);
    }
}

// 名前・モデル・接続時刻。覚えておき、その人の状態に毎回入れる。もう届いている状態にも入れ直す(名前を変えた時)
void NetworkClient::HandleProfile(const uint8_t* data)
{
    PlayerProfilePacket profile{};
    memcpy(&profile, data, sizeof(profile));
    if (profile.magic != PLAYER_PROFILE_MAGIC)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_profiles[profile.playerId] = profile;
    auto it = m_remotePlayers.find(profile.playerId);
    if (it != m_remotePlayers.end())
    {
        for (auto& snap : it->second.history) ApplyProfile(profile, snap.state);
    }
}

// 1人分の状態を受け取り、その人の履歴に足す(部品はこの下に同じ順で並ぶ)。受信スレッドから呼ぶ
void NetworkClient::HandleStateWire(const PlayerStateWire& wire)
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 描画スレッドとの競合を防ぐ

    if (wire.wantsDisconnect)
    {
        RemoveRemotePlayer(wire.playerId);  // 抜けた人を消す
        return;
    }

    // 名前・モデルがまだ分からない人の状態は使わない(モデルが決まらないまま出すと、別の見た目で出てしまう)。
    // プロフィールは必ず届く送り方なので、ほとんどの場合すぐ届く
    auto profileIt = m_profiles.find(wire.playerId);
    if (profileIt == m_profiles.end())
    {
        return;
    }
    PlayerState state{};
    FromWire(wire, state);
    ApplyProfile(profileIt->second, state);

    const uint64_t now = NowMillis();  // この状態を受信した時刻
    MeasureArrivalJitter(wire.playerId, now);  // 届く間隔の揺れを測る

    auto& snapshot = m_remotePlayers[wire.playerId];  // 無ければデフォルト構築される
    // 長く途切れていた相手(10秒以上)は、並べる時刻を最初から作り直す(送った時刻の16ビットが一周している恐れがある)
    if (!snapshot.history.empty() && now - snapshot.history.back().receivedAt > 10000)
    {
        snapshot = RemotePlayerSnapshot{};
    }

    if ((wire.netCaps & NET_CAP_SEND_TIME) != 0)
    {
        if (!AppendBySendTime(snapshot, wire, state, now))
        {
            return;  // 前に受け取った物より古い・同じ(順番が入れ替わって届いた)ので使わない
        }
    }
    else
    {
        AppendByReceiveTime(snapshot, state, now);  // 古いバージョンの相手
    }

    // 保持履歴が長くなりすぎないよう、一定時間より古いものは捨てる(最新1件は必ず残す)
    while (snapshot.history.size() > 1 &&
        now - snapshot.history.front().receivedAt > static_cast<uint64_t>(BalanceConfig::interpolationHistoryMs))
    {
        snapshot.history.pop_front();
    }
}

// 抜けた人を、受け取った物の一覧から消す(m_mutex を持った状態で呼ぶ)
void NetworkClient::RemoveRemotePlayer(int playerId)
{
    auto it = m_remotePlayers.find(playerId);
    if (it != m_remotePlayers.end() && !it->second.history.empty())
    {
        m_disconnectEvents.push_back(it->second.history.back().state);  // 消える前に、最後の位置を演出用に記録しておく
    }
    m_remotePlayers.erase(playerId);  // 切断合図を受けたプレイヤーをリストから削除する
    m_profiles.erase(playerId);
    m_arrivalJitter.erase(playerId);
}

// 届く間隔の揺れを測る(補間の遅れを回線に合わせるため。m_mutex を持った状態で呼ぶ)。動いている間(間隔が短い時)だけ数える。
// 止まっている間は送る側が間引く(最大0.2秒あく)ので、その間隔は揺れではない
void NetworkClient::MeasureArrivalJitter(int playerId, uint64_t now)
{
    ArrivalJitter& j = m_arrivalJitter[playerId];
    if (j.lastAt != 0)
    {
        const float gap = static_cast<float>(now - j.lastAt);  // 前の状態からの間隔(ミリ秒)
        if (gap < 150.0f)
        {
            j.meanGapMs += (gap - j.meanGapMs) * 0.05f;                            // 間隔の平均
            j.jitterMs += (std::fabs(gap - j.meanGapMs) - j.jitterMs) * 0.05f;     // 平均からのずれの平均 = 揺れ
            j.updatedAt = now;
        }
    }
    j.lastAt = now;
}

// 送った時刻で並べる(Wi-Fiでまとめて届いても、送った間隔のまま描くため)。古い・同じ物(順番が入れ替わって届いた)なら何もせず false
bool NetworkClient::AppendBySendTime(RemotePlayerSnapshot& snapshot, const PlayerStateWire& wire, const PlayerState& state, uint64_t now)
{
    // 16ビット(約65秒で一周)を、前に受け取った値からの差で伸ばす
    const uint16_t raw = static_cast<uint16_t>(wire.sendTimeLo | (wire.sendTimeHi << 8));
    long long sentMs = raw;
    if (snapshot.hasSendTime)
    {
        const int16_t diff = static_cast<int16_t>(static_cast<uint16_t>(raw - static_cast<uint16_t>(snapshot.sendTimeMs)));
        if (diff <= 0) return false;  // 前に受け取った物より古い・同じ(順番が入れ替わって届いた)ので使わない
        sentMs = snapshot.sendTimeMs + diff;
    }
    if (!snapshot.history.empty() && !snapshot.hasSendTime)
    {
        snapshot.history.clear();  // 受信時刻で並べていた分とは時刻の物差しが違うので混ぜない
    }

    // 相手の時計→自分の時計の差。一番早く届いた物を「遅れ0」とし、それより早い物が来たらすぐ合わせる。
    // 時計の進み方の差や道の変化に付いていけるよう、遅い側へは1秒に2ミリ秒だけゆっくり寄せる
    const long long sample = static_cast<long long>(now) - sentMs;  // この1通の「届いた時刻−送った時刻」
    if (!snapshot.hasSendTime || sample < snapshot.offsetMs)
    {
        snapshot.offsetMs = sample;
    }
    else
    {
        constexpr long long kCreepPerSec = 2;  // 遅い側へ寄せる速さ(ミリ秒/秒)
        const long long creep = static_cast<long long>(now - snapshot.offsetAt) * kCreepPerSec / 1000;
        snapshot.offsetMs = std::min(sample, snapshot.offsetMs + creep);
    }
    snapshot.offsetAt = now;
    const float lateMs = static_cast<float>(sample - snapshot.offsetMs);  // 一番早く届いた時より何ms遅れたか
    m_lateness.push_back({ now, lateMs });
    while (!m_lateness.empty() && now - m_lateness.front().at > 3000) m_lateness.pop_front();  // 直近3秒分だけ残す

    // 止まっている間は送る側が間引く(最大0.2秒あく)。番号が続いているのに時刻があいていたら間引きなので、
    // 前の状態を「この1フレーム前」まで置いて、動き出しを今から補間させる(番号が飛んでいたら取りこぼしなので、そのままつなぐ)
    constexpr long long kFrameMs = 17;  // 1フレーム(約1/60秒)
    const unsigned short expectSeq = static_cast<unsigned short>(snapshot.lastStateSeq + 1 == 0 ? 1 : snapshot.lastStateSeq + 1);
    if (!snapshot.history.empty() && wire.stateSeq == expectSeq && sentMs - snapshot.history.back().timeMs > kFrameMs * 2)
    {
        snapshot.history.push_back({ snapshot.history.back().state, now, sentMs - kFrameMs });
    }
    snapshot.hasSendTime = true;
    snapshot.sendTimeMs = sentMs;
    snapshot.lastStateSeq = wire.stateSeq;
    snapshot.history.push_back({ state, now, sentMs });
    return true;
}

// 古いバージョンの相手: 届いた時刻で並べる。
// 相手は変化が無い間は状態を送ってこない(最大0.2秒あく)。間が補間の遅れより長くあいた後の1通は、
// そのまま足すと「ずっと前の位置→今の位置」をゆっくり補間してしまい、動き出しが途中から始まって見える。
// 間があいている間の画面には最後の状態がそのまま出ていたので、その状態を「今の少し前」としてもう一度入れ、
// 動き出しを今から補間させる(1フレーム=約16ミリ秒前に置き、最初の1フレーム分の動きもなめらかに見せる)
void NetworkClient::AppendByReceiveTime(RemotePlayerSnapshot& snapshot, const PlayerState& state, uint64_t now)
{
    if (snapshot.hasSendTime)
    {
        snapshot = RemotePlayerSnapshot{};  // 送った時刻で並べていた分とは物差しが違う
    }
    if (!snapshot.history.empty() &&
        now - snapshot.history.back().receivedAt > static_cast<uint64_t>(m_interpDelayMs))
    {
        const uint64_t restAt = std::max(snapshot.history.back().receivedAt + 1, now - 16);
        snapshot.history.push_back({ snapshot.history.back().state, restAt, static_cast<long long>(restAt) });
    }
    snapshot.history.push_back({ state, now, static_cast<long long>(now) });  // 履歴の末尾に追加(古い→新しいの順を維持)
}

// 補間の遅れ(m_interpDelayMs)を、目標の値へ少しずつ動かす(m_mutex を持って呼ぶ。GetInterpolatedRemotePlayers が毎フレーム呼ぶ)。
// 目標は、送った時刻が分かる相手が直近3秒に30通以上あれば「届いた物の95%が間に合う遅れ」、無ければ「下限 + 揺れ×2」
void NetworkClient::UpdateInterpDelay(uint64_t now)
{
    constexpr float kMaxDelayMs = 200.0f;   // 補間の遅れの上限(それ以上待つと、相手の動きの遅れの方が気になる。サーバーの審判の巻き戻しも0.25秒まで)
    const float base = std::max(0.0f, BalanceConfig::interpolationDelayMs);  // 下限(F1で変えられる値)
    float target = base;
    while (!m_lateness.empty() && now - m_lateness.front().at > 3000) m_lateness.pop_front();
    if (m_lateness.size() >= 30)
    {
        // 送った時刻が分かる相手がいる時: 直近3秒に届いた物の95%が間に合う遅れにする。
        // 次の1通は最大1フレーム後に送られるので、その分(17ms)を足す。間に合わなかった残りの5%は、描く側で少し先を読んでつなぐ
        std::vector<float> late;
        late.reserve(m_lateness.size());
        float sum = 0.0f;
        for (const LateSample& s : m_lateness) { late.push_back(s.lateMs); sum += s.lateMs; }
        m_meanLateMs = sum / static_cast<float>(late.size());
        const size_t k = late.size() * 95 / 100;
        std::nth_element(late.begin(), late.begin() + k, late.end());
        constexpr float kNextSendMs = 17.0f;
        target = std::clamp(late[k] + kNextSendMs, base, std::max(base, kMaxDelayMs));
    }
    else
    {
        m_meanLateMs = 0.0f;
        // 古いバージョンの相手だけの時: 届く間隔の揺れ×2を足す。
        // 一番揺れている相手の揺れ(直近2秒に動いていた相手だけ。止まっている相手の古い値は使わない)
        float jitter = 0.0f;
        for (const auto& [id, j] : m_arrivalJitter)
        {
            if (now - j.updatedAt < 2000) jitter = std::max(jitter, j.jitterMs);
        }
        constexpr float kJitterFactor = 2.0f;   // 揺れの何倍待つか
        target = std::clamp(base + jitter * kJitterFactor, base, std::max(base, kMaxDelayMs));
    }

    // 少しずつ動かす(急に変えると、相手の動きが早送り・巻き戻しに見える)。増やす時は早く、減らす時はゆっくり
    const float dt = m_interpUpdatedAt == 0 ? 0.0f : static_cast<float>(now - m_interpUpdatedAt) / 1000.0f;  // 前回からの秒
    m_interpUpdatedAt = now;
    constexpr float kRaisePerSec = 60.0f;  // 1秒に増やせる量(ミリ秒)
    constexpr float kLowerPerSec = 10.0f;  // 1秒に減らせる量(ミリ秒)
    if (target > m_interpDelayMs) m_interpDelayMs = std::min(target, m_interpDelayMs + kRaisePerSec * dt);
    else m_interpDelayMs = std::max(target, m_interpDelayMs - kLowerPerSec * dt);
    m_interpDelayMs = std::max(m_interpDelayMs, base);  // F1で決まった値を上げた時は、すぐそれに合わせる
}

// 今使っている補間の遅れ(ミリ秒)
float NetworkClient::GetInterpDelayMs()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_interpDelayMs;
}

// サーバーの審判へ伝える補間の遅れ(ミリ秒)= 補間の遅れ − 届くのが一番早い時より平均で遅れた分(m_meanLateMs。0より小さくしない)
float NetworkClient::GetRewindDelayMs()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return std::max(0.0f, m_interpDelayMs - m_meanLateMs);
}

// サーバーからの試合開始の合図が届いていれば、陣営ごとの人数と「途中から入ったか」を入れて true を返し、合図を消す
bool NetworkClient::TakeServerMatchStart(int& gunCount, int& shieldCount, bool& lateJoin)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_serverMatchStart) return false;
    m_serverMatchStart = false;
    gunCount = m_serverMatchGun;
    shieldCount = m_serverMatchShield;
    lateJoin = m_serverMatchLateJoin;
    return true;
}

// 届いている試合開始の合図を捨てる(ロビーへ戻った時)
void NetworkClient::ClearServerMatchStart()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_serverMatchStart = false;
}

// つながっているサーバーのIPv4(ネットワークの並び。つながっていなければ0)
uint32_t NetworkClient::GetServerHost()
{
    if (!m_connected) return 0u;  // 切れている間は鍵を取らない(GetServerLatency と同じ理由)
    std::lock_guard<std::mutex> enetLock(m_enetMutex);
    return (m_connected && m_serverPeer != nullptr) ? m_serverPeer->address.host : 0u;
}

// 届く間隔の揺れ(ミリ秒)。直近2秒に動いていた相手のうち、一番揺れている人の値
float NetworkClient::GetArrivalJitterMs()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const uint64_t now = NowMillis();
    float jitter = 0.0f;
    for (const auto& [id, j] : m_arrivalJitter)
    {
        if (now - j.updatedAt < 2000) jitter = std::max(jitter, j.jitterMs);
    }
    return jitter;
}

// ほかの人の今描く状態を、補間の遅れの分だけ過去の時刻で補間して返す(GameScene が毎フレーム呼ぶ)。excludeId(自分)は入れない
std::unordered_map<int, PlayerState> NetworkClient::GetInterpolatedRemotePlayers(int excludeId)
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    const uint64_t now = NowMillis();
    UpdateInterpDelay(now);  // 補間の遅れを、測った揺れに合わせて少し動かす
    const long long delayMs = static_cast<long long>(std::max(0.0f, m_interpDelayMs));

    // 材料切れの時に、届いた最後の2点の向きと速さのまま、最大100msだけ先へ進める。
    // Wi-Fiで少しだけ遅れた時に、止まってから飛ぶ代わりに動き続けて見せる。送る側は止まってからも同じ状態を3回送るので、
    // 止まった相手は最後の2点が同じ位置になり、先へは進まない(高さは床を突き抜けないよう最後の値のまま。
    // 2点の間が100msを超える・どちらかが倒れている・3m以上離れている時は、最後の状態のまま)
    auto extrapolate = [](const std::deque<TimedSnapshot>& h, long long renderTime)
        {
            const TimedSnapshot& a = h[h.size() - 2];
            const TimedSnapshot& b = h.back();
            PlayerState s = b.state;
            const long long span = b.timeMs - a.timeMs;  // 最後の2点の間(ミリ秒)
            const float dx = b.state.posX - a.state.posX;
            const float dz = b.state.posZ - a.state.posZ;
            constexpr long long kMaxAheadMs = 100;  // 先へ進める上限(長く読むと、曲がった相手が行き過ぎる)
            if (span <= 0 || span > 100 || !a.state.isAlive || !b.state.isAlive || dx * dx + dz * dz > 9.0f) return s;
            const float k = static_cast<float>(std::min(renderTime - b.timeMs, kMaxAheadMs)) / static_cast<float>(span);
            s.posX = b.state.posX + dx * k;
            s.posZ = b.state.posZ + dz * k;
            return s;
        };

    std::unordered_map<int, PlayerState> result;

    for (const auto& [id, snapshot] : m_remotePlayers)
    {
        if (id == excludeId || snapshot.history.empty())
        {
            continue;  // 自分自身、または履歴が無いプレイヤーは除外
        }

        const auto& history = snapshot.history;
        // 「今」ではなく少し過去をレンダリング基準時刻にする(補間遅延バッファ)。
        // ジッターやパケットロスがあっても、常に「実際に受信した2点間」を補間できるようにするため。
        // 送った時刻で並べている相手は、自分の時計の時刻を相手の時計へ直してから比べる
        const long long renderTime = static_cast<long long>(now) - delayMs - (snapshot.hasSendTime ? snapshot.offsetMs : 0);

        if (history.size() == 1 || renderTime <= history.front().timeMs)
        {
            // 履歴が1件だけ、またはrenderTimeが一番古い記録より前(接続直後でバッファが溜まっていない)
            // → 補間できる材料が無いので、そのまま最新の状態を使う
            result[id] = history.back().state;
            continue;
        }

        if (renderTime >= history.back().timeMs)
        {
            // renderTimeが直近パケットより新しい = 遅延バッファ分を使い切るほどパケットが届いていない
            // (重いロス/大きな遅延)。送った時刻が分かる相手は少し先を読み、古いバージョンの相手は最新の状態をそのまま使う
            result[id] = snapshot.hasSendTime ? extrapolate(history, renderTime) : history.back().state;
            continue;
        }

        // renderTimeを挟む2点(a→b)を履歴から探し、その間だけを補間する
        for (size_t i = 0; i + 1 < history.size(); i++)
        {
            const TimedSnapshot& a = history[i];
            const TimedSnapshot& b = history[i + 1];
            if (renderTime < a.timeMs || renderTime > b.timeMs)
            {
                continue;  // このペアの間ではない
            }

            const long long interval = b.timeMs - a.timeMs;
            float t = (interval > 0)
                ? std::clamp(static_cast<float>(renderTime - a.timeMs) / static_cast<float>(interval), 0.0f, 1.0f)
                : 1.0f;

            // 瞬間移動(出てきた時・復活した時に位置が飛んだ)は補間しない。2点の間を補間すると、死んだ場所から
            // 復活地点までを高速で滑っていくように見えてしまうため。生き死にが変わった時も補間しない。
            // 1回の受信間隔でダッシュしても届かない距離(3m)が開いていたら瞬間移動とみなす
            {
                const float dx = b.state.posX - a.state.posX;
                const float dz = b.state.posZ - a.state.posZ;
                constexpr float kTeleportDistance = 3.0f;
                if (dx * dx + dz * dz > kTeleportDistance * kTeleportDistance || a.state.isAlive != b.state.isAlive)
                {
                    t = 1.0f;
                }
            }

            PlayerState interpolated = b.state;  // 位置と向き以外(ふっとび%など)はbの値をそのまま使う
            interpolated.posX = Lerp(a.state.posX, b.state.posX, t);
            interpolated.posY = Lerp(a.state.posY, b.state.posY, t);
            interpolated.posZ = Lerp(a.state.posZ, b.state.posZ, t);
            interpolated.rotY = LerpAngle(a.state.rotY, b.state.rotY, t);  // 周期またぎ対応の角度補間
            result[id] = interpolated;
            break;
        }
    }

    return result;
}

std::unordered_map<int, PlayerState> NetworkClient::GetLatestRawRemotePlayers(int excludeId)
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    // 補間バッファを通さず、履歴の一番新しい1件(=届いた中で最新の生データ)をそのまま返す。
    // GetInterpolatedRemotePlayers()との差分を見れば、補間遅延バッファが実際どれだけ効いているか数値で確認できる
    std::unordered_map<int, PlayerState> result;
    for (const auto& [id, snapshot] : m_remotePlayers)
    {
        if (id == excludeId || snapshot.history.empty())
        {
            continue;
        }
        result[id] = snapshot.history.back().state;
    }
    return result;
}

std::vector<PlayerState> NetworkClient::GetAndClearDisconnectEvents()
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    std::vector<PlayerState> events;
    events.swap(m_disconnectEvents);  // キューの中身を取り出しつつ、内部は空にする
    return events;
}

std::vector<GameEventPacket> NetworkClient::GetAndClearFireEvents()
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    std::vector<GameEventPacket> events;
    events.swap(m_fireEvents);  // キューの中身を取り出しつつ、内部は空にする
    return events;
}

std::vector<GameEventPacket> NetworkClient::GetAndClearShieldHitEvents()
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    std::vector<GameEventPacket> events;
    events.swap(m_shieldHitEvents);  // キューの中身を取り出しつつ、内部は空にする
    return events;
}

std::vector<GameEventPacket> NetworkClient::GetAndClearHpHitEvents()
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    std::vector<GameEventPacket> events;
    events.swap(m_hpHitEvents);  // キューの中身を取り出しつつ、内部は空にする
    return events;
}

std::vector<GameEventPacket> NetworkClient::GetAndClearParryEvents()
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    std::vector<GameEventPacket> events;
    events.swap(m_parryEvents);  // キューの中身を取り出しつつ、内部は空にする
    return events;
}

std::vector<GameEventPacket> NetworkClient::GetAndClearHighlightEvents()
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    std::vector<GameEventPacket> events;
    events.swap(m_highlightEvents);  // キューの中身を取り出しつつ、内部は空にする
    return events;
}

std::vector<GameEventPacket> NetworkClient::GetAndClearPropEvents()
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    std::vector<GameEventPacket> events;
    events.swap(m_propEvents);  // キューの中身を取り出しつつ、内部は空にする
    return events;
}

std::vector<GameEventPacket> NetworkClient::GetAndClearKnockEvents()
{
    std::lock_guard<std::mutex> lock(m_mutex);  // 受信スレッドとの競合を防ぐ

    std::vector<GameEventPacket> events;
    events.swap(m_knockEvents);  // キューの中身を取り出しつつ、内部は空にする
    return events;
}

// つなぎ直す(GameScene が、切れている間に数秒ごとに呼ぶ)。別のスレッドで、止まった受信スレッドを片付けてから、最後につないだサーバーへもう一度つなぐ。
// つながるまで最大3秒待つ。つながれば受信スレッドが新しく動き出し、状態とプロフィールは最初から送り直す(ConnectAndStartReceiveLoopの中)。
// サーバーは途中から入ってきた人にも、審判の知らせ・試合開始の合図・全員のプロフィールを送るので、試合に戻れる
void NetworkClient::StartReconnect()
{
    if (!m_hasLastAddr || m_reconnecting.load() || m_connected.load()) return;
    if (m_reconnectThread.joinable()) m_reconnectThread.join();  // 前回(失敗して終わった)のつなぎ直しを片付ける
    m_reconnecting = true;
    m_reconnectThread = std::thread([this]()
        {
            m_running = false;
            if (m_receiveThread.joinable()) m_receiveThread.join();  // 切れた接続の受信スレッドを止める
            {
                std::lock_guard<std::mutex> enetLock(m_enetMutex);
                if (m_serverPeer != nullptr)
                {
                    enet_peer_reset(m_serverPeer);  // 切れたピアを捨てる
                    m_serverPeer = nullptr;
                }
            }
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_remotePlayers.clear();  // 古い相手の位置は捨てる(つながれば、すぐ新しい状態が届く)
            }
            const bool ok = ConnectAndStartReceiveLoop(m_lastAddr, 3000);
            printf("[NetworkClient] つなぎ直し: %s\n", ok ? "成功" : "失敗(また試す)");
            m_reconnecting = false;
        });
}

// 通信を片付ける(GameScene を抜ける時に dispose から呼ぶ)。つなぎ直しのスレッドが終わるのを待ち、受信のスレッドを止め、サーバーとの接続を正式に切ってから(最大0.5秒待つ)、
// ENetとLAN探索のソケットを閉じる
void NetworkClient::Dispose()
{
    if (m_reconnectThread.joinable()) m_reconnectThread.join();  // つなぎ直しの途中なら終わるまで待つ
    m_running = false;  // 受信ループを止める合図

    if (m_receiveThread.joinable())
    {
        m_receiveThread.join();  // 受信スレッドが完全に終わるまで待つ(thisが破棄される前に必ず抜けさせる)
    }

    // 受信スレッドは既に止まっているので、以降はロック無しでm_enetHostを直接触ってよい
    if (m_enetHost != nullptr)
    {
        if (m_serverPeer != nullptr)
        {
            // SendDisconnect()で送ったのは「切断する」というアプリケーションレベルの合図(PlayerState)で、
            // ENetの接続そのものはまだ繋がったまま。ここでenet_peer_disconnectを呼び、サーバー側が
            // すぐにこのピアを解放できるよう正式なENetレベルの切断ハンドシェイクを行う
            enet_peer_disconnect(m_serverPeer, 0);

            bool acknowledged = false;  // サーバーがDISCONNECTを受理したか
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
            ENetEvent event;
            while (std::chrono::steady_clock::now() < deadline)
            {
                if (enet_host_service(m_enetHost, &event, 50) <= 0)
                {
                    continue;
                }
                if (event.type == ENET_EVENT_TYPE_RECEIVE)
                {
                    enet_packet_destroy(event.packet);  // 切断中に紛れ込んだ受信もリークさせない
                    continue;
                }
                if (event.type == ENET_EVENT_TYPE_DISCONNECT)
                {
                    acknowledged = true;
                    break;
                }
            }

            if (!acknowledged)
            {
                enet_peer_reset(m_serverPeer);  // 応答が無ければ待たずに強制終了する(相手が既に落ちている等)
            }
        }

        enet_host_destroy(m_enetHost);
        m_enetHost = nullptr;
    }
    m_serverPeer = nullptr;

    enet_deinitialize();

    if (m_discoverSock != INVALID_SOCKET)
    {
        closesocket(m_discoverSock);
        m_discoverSock = INVALID_SOCKET;
    }

    WSACleanup();
}

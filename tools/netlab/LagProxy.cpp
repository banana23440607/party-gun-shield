// 擬似的に回線を遅くする中継(計測用)。
// クライアントはサーバーの代わりにこれへつなぎ、これがサーバーへ転送する。行きも帰りも決めた時間だけ待たせてから渡すので、
// ENetが自分で測る往復時間(サーバーの審判が巻き戻しに使う値)にも、その遅れがそのまま乗る。
// ゲームに入っている擬似遅延(受け取った物だけを遅らせる)と違い、本物の遠い回線と同じ形で遅れる。
//
//   LagProxy --listen 12401 --to 127.0.0.1:12346 --delay 60 [--jitter 10] [--loss 1] [--loss-run 3] [--stall 80 --stall-every 300]
//     --delay  片道の遅れ(ミリ秒)。往復ではこの2倍遅れる
//     --jitter 遅れのゆらぎ(±ミリ秒)。届く順番は入れ替えない
//     --loss   捨てる割合(%)。確実に届ける送り方の物は、ENetが送り直す
//     --loss-run    捨てる時に続けて捨てる平均の通数(Wi-Fiはまとめて落ちやすい。既定1=1通ずつ)
//     --stall       時々、最大この時間(ミリ秒)ためてから一気に出す(Wi-Fiの電波待ち・省電力の再現)
//     --stall-every ためる間隔の平均(ミリ秒)。行きと帰りで同じ時にためる(同じ電波を使うため)
//     --stats       通した量(通数・バイト数の合計)を1秒ごとにこのCSVへ書く(コミットごとの通信量を同じ物差しで比べる)
//
// Windows: build.bat でビルド。Linux: g++ -O2 -std=c++20 LagProxy.cpp -o LagProxy
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX  // std::min・std::maxとWindowsのmin・maxマクロがぶつからないように
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <timeapi.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
using SockLen = int;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
using SockLen = socklen_t;
inline int closesocket(SOCKET s) { return close(s); }
#endif
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace
{
    using Clock = std::chrono::steady_clock;

    // 待たせている1件(どのソケットから、どこへ、いつ出すか)
    struct Pending
    {
        Clock::time_point releaseAt;  // 出す時刻
        SOCKET sock;                  // 出すのに使うソケット
        sockaddr_in to;               // 宛先
        std::vector<char> data;       // 中身
    };

    // クライアント1人ぶんの中継(サーバーから見て別の人に見えるよう、1人ごとにサーバー向けのソケットを分ける)
    struct Session
    {
        sockaddr_in client{};               // クライアントの住所
        SOCKET upstream = INVALID_SOCKET;   // サーバーとやり取りするソケット
        Clock::time_point lastActive;       // 最後に何か通った時刻(長く黙っていたら片付ける)
    };

    // 向きごとの待ち行列。前の物より先に出さないので、届く順番は入れ替わらない
    struct Lane
    {
        std::deque<Pending> queue;
        Clock::time_point lastRelease{};
    };

    std::string AddrKey(const sockaddr_in& a)
    {
        char ip[64] = {};
        inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
        return std::string(ip) + ":" + std::to_string(ntohs(a.sin_port));
    }

    // 起動の指定
    struct Options
    {
        int listenPort = 0;           // クライアントを待つポート
        std::string toHost = "127.0.0.1";  // サーバーのIP
        int toPort = 12346;           // サーバーのポート
        int delayMs = 0;              // 片道の遅れ
        int jitterMs = 0;             // ゆらぎ
        double lossPercent = 0.0;     // 捨てる割合
        double lossRun = 1.0;         // 続けて捨てる平均の通数
        int stallMs = 0;              // ためる長さの最大(0=ためない)
        int stallEveryMs = 300;       // ためる間隔の平均
        std::string statsPath;        // 通した量を1秒ごとに書くCSV(空なら書かない)
    };

    // 起動の指定を読む。クライアントを待つポートが無ければ false
    bool ParseOptions(int argc, char** argv, Options& o)
    {
        for (int i = 1; i + 1 < argc; i++)
        {
            const std::string a = argv[i];
            if (a == "--listen") o.listenPort = std::atoi(argv[++i]);
            else if (a == "--stats") o.statsPath = argv[++i];
            else if (a == "--to")
            {
                const std::string v = argv[++i];
                const size_t c = v.rfind(':');
                o.toHost = (c == std::string::npos) ? v : v.substr(0, c);
                if (c != std::string::npos) o.toPort = std::atoi(v.c_str() + c + 1);
            }
            else if (a == "--delay") o.delayMs = std::max(0, std::atoi(argv[++i]));
            else if (a == "--jitter") o.jitterMs = std::max(0, std::atoi(argv[++i]));
            else if (a == "--loss") o.lossPercent = std::clamp(std::atof(argv[++i]), 0.0, 100.0);
            else if (a == "--loss-run") o.lossRun = std::max(1.0, std::atof(argv[++i]));
            else if (a == "--stall") o.stallMs = std::max(0, std::atoi(argv[++i]));
            else if (a == "--stall-every") o.stallEveryMs = std::max(1, std::atoi(argv[++i]));
        }
        return o.listenPort > 0;
    }

    // 中継の本体。中継の状態と処理を1つにまとめたクラス
    class LagProxy
    {
    public:
        explicit LagProxy(const Options& o)
            : m_opt(o), m_rng(12345), m_unit(0.0, 1.0), m_stallGap(1.0 / o.stallEveryMs), m_buf(65536)
        {
        }

        // クライアントを待つソケットを開き、サーバーの住所を決め、記録のファイルを開く。開けなければ false
        bool Open()
        {
            m_front = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            sockaddr_in bindAddr{};
            bindAddr.sin_family = AF_INET;
            bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
            bindAddr.sin_port = htons(static_cast<uint16_t>(m_opt.listenPort));
            if (bind(m_front, reinterpret_cast<sockaddr*>(&bindAddr), sizeof(bindAddr)) != 0)
            {
                std::fprintf(stderr, "ポート%dを開けなかった\n", m_opt.listenPort);
                return false;
            }

            // サーバーの住所
            m_server.sin_family = AF_INET;
            m_server.sin_port = htons(static_cast<uint16_t>(m_opt.toPort));
            inet_pton(AF_INET, m_opt.toHost.c_str(), &m_server.sin_addr);

            std::printf("LagProxy: %d -> %s:%d 片道%dms ゆらぎ±%dms ロス%.1f%%(続けて平均%.1f通) ため最大%dms(平均%dmsごと)\n",
                m_opt.listenPort, m_opt.toHost.c_str(), m_opt.toPort, m_opt.delayMs, m_opt.jitterMs, m_opt.lossPercent, m_opt.lossRun, m_opt.stallMs, m_opt.stallEveryMs);
            std::fflush(stdout);

            // 通した量の記録(コミットごとの通信量を同じ物差しで比べるため)。ゲームが送ろうとした量(捨てる前)を数える。
            // 大きさはUDPの中身(ENetの見出しを含み、IP・UDPの見出し28バイトは含まない)
            if (!m_opt.statsPath.empty())
            {
#ifdef _WIN32
                fopen_s(&m_statsFile, m_opt.statsPath.c_str(), "w");
#else
                m_statsFile = std::fopen(m_opt.statsPath.c_str(), "w");
#endif
                if (m_statsFile) std::fputs("sec,clients,up_packets,up_bytes,down_packets,down_bytes\n", m_statsFile);
            }
            m_nextReport = Clock::now() + std::chrono::seconds(10);
            m_statsStart = Clock::now();
            m_nextStats = m_statsStart + std::chrono::seconds(1);
            m_nextStallAt = Clock::now() + std::chrono::milliseconds(m_opt.stallEveryMs);
            return true;
        }

        // 待つ → 届いた物を待ち行列へ → 時刻の来た物を出す → 片付け・記録、をずっと繰り返す
        void Run()
        {
            for (;;)
            {
                fd_set rd;
                const int ready = WaitForPackets(rd);
                if (ready > 0)
                {
                    if (FD_ISSET(m_front, &rd)) ReceiveFromClient();  // クライアント→サーバー
                    ReceiveFromServer(rd);                           // サーバー→クライアント
                }
                Release(m_toServer, 0);
                Release(m_toClient, 1);

                const auto now = Clock::now();
                DropIdleSessions(now);
                WriteStats(now);
                Report(now);
            }
        }

    private:
        // 届くか、次に出す物の時刻(最大5ミリ秒)まで待つ。届いたソケットの数を返す
        int WaitForPackets(fd_set& rd)
        {
            // 待つ時間 = 次に出す物までの時間(最大5ミリ秒)
            auto wait = std::chrono::milliseconds(5);
            for (Lane* lane : { &m_toServer, &m_toClient })
            {
                if (!lane->queue.empty())
                {
                    const auto d = std::chrono::duration_cast<std::chrono::milliseconds>(lane->queue.front().releaseAt - Clock::now());
                    wait = std::clamp(d, std::chrono::milliseconds(0), wait);
                }
            }

            FD_ZERO(&rd);
            FD_SET(m_front, &rd);
            SOCKET maxFd = m_front;
            for (auto& [key, s] : m_sessions)
            {
                FD_SET(s.upstream, &rd);
                maxFd = std::max(maxFd, s.upstream);
            }
            timeval tv{ 0, static_cast<long>(wait.count() * 1000) };
            return select(static_cast<int>(maxFd + 1), &rd, nullptr, nullptr, &tv);
        }

        // クライアントから届いた物を、サーバー行きの待ち行列に積む(初めてのクライアントには、サーバー向けのソケットを作る)
        void ReceiveFromClient()
        {
            sockaddr_in from{};
            SockLen fromLen = sizeof(from);
            const int n = recvfrom(m_front, m_buf.data(), static_cast<int>(m_buf.size()), 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
            if (n <= 0) return;
            const std::string key = AddrKey(from);
            auto it = m_sessions.find(key);
            if (it == m_sessions.end())
            {
                // 初めてのクライアント: サーバー向けのソケットを1つ作る(ポートはOSに任せる)
                Session s;
                s.client = from;
                s.upstream = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
                sockaddr_in any{};
                any.sin_family = AF_INET;
                any.sin_addr.s_addr = htonl(INADDR_ANY);
                bind(s.upstream, reinterpret_cast<sockaddr*>(&any), sizeof(any));
                it = m_sessions.emplace(key, s).first;
                std::printf("新しいクライアント %s\n", key.c_str());
                std::fflush(stdout);
            }
            it->second.lastActive = Clock::now();
            m_upPackets++;
            m_upBytes += n;
            Enqueue(m_toServer, it->second.upstream, m_server, m_buf.data(), n);
        }

        // サーバーから届いた物を、クライアント行きの待ち行列に積む
        void ReceiveFromServer(const fd_set& rd)
        {
            for (auto& [key, s] : m_sessions)
            {
                if (!FD_ISSET(s.upstream, &rd)) continue;
                sockaddr_in from{};
                SockLen fromLen = sizeof(from);
                const int n = recvfrom(s.upstream, m_buf.data(), static_cast<int>(m_buf.size()), 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
                if (n > 0)
                {
                    s.lastActive = Clock::now();
                    m_downPackets++;
                    m_downBytes += n;
                    Enqueue(m_toClient, m_front, s.client, m_buf.data(), n);
                }
            }
        }

        // 1件を待ち行列に積む(ロス・遅れ・ゆらぎ・ためをここで決める)
        void Enqueue(Lane& lane, SOCKET sock, const sockaddr_in& to, const char* data, int len)
        {
            if (m_opt.lossPercent > 0.0)
            {
                // 捨て始める確率を「割合÷続く通数」にし、捨て始めたら平均lossRun通続ける(全体の割合はほぼlossPercentのまま)
                if (m_dropping) m_dropping = m_unit(m_rng) < 1.0 - 1.0 / m_opt.lossRun;
                else m_dropping = m_unit(m_rng) * 100.0 < m_opt.lossPercent / m_opt.lossRun;
                if (m_dropping) { m_dropped++; return; }
            }
            const auto now = Clock::now();
            if (m_opt.stallMs > 0 && now >= m_nextStallAt)
            {
                // ため始める。長さは最大の半分〜最大
                m_stallUntil = now + std::chrono::milliseconds(static_cast<int>(m_opt.stallMs * (0.5 + 0.5 * m_unit(m_rng))));
                m_nextStallAt = m_stallUntil + std::chrono::milliseconds(static_cast<int>(m_stallGap(m_rng)));
            }
            const int jitter = (m_opt.jitterMs > 0) ? static_cast<int>(std::lround((m_unit(m_rng) * 2.0 - 1.0) * m_opt.jitterMs)) : 0;
            auto at = std::max(lane.lastRelease, now + std::chrono::milliseconds(std::max(0, m_opt.delayMs + jitter)));
            if (now < m_stallUntil) at = std::max(at, m_stallUntil + std::chrono::milliseconds(m_opt.delayMs));  // ため終わりまで待たせる
            lane.lastRelease = at;
            lane.queue.push_back({ at, sock, to, std::vector<char>(data, data + len) });
        }

        // 出す時刻の来た物を送る
        void Release(Lane& lane, int dir)
        {
            const auto now = Clock::now();
            while (!lane.queue.empty() && lane.queue.front().releaseAt <= now)
            {
                const Pending& p = lane.queue.front();
                sendto(p.sock, p.data.data(), static_cast<int>(p.data.size()), 0, reinterpret_cast<const sockaddr*>(&p.to), sizeof(p.to));
                m_forwarded[dir]++;
                lane.queue.pop_front();
            }
        }

        // 1分黙っているクライアントは片付ける。行きの待ち行列はそのソケットで送るので、行きが空の時だけにする
        void DropIdleSessions(Clock::time_point now)
        {
            if (!m_toServer.queue.empty()) return;
            for (auto it = m_sessions.begin(); it != m_sessions.end(); )
            {
                if (now - it->second.lastActive > std::chrono::seconds(60))
                {
                    closesocket(it->second.upstream);
                    it = m_sessions.erase(it);
                }
                else ++it;
            }
        }

        // 1秒ごとに、それまでの合計を1行書く(差を取れば1秒あたりになる)
        void WriteStats(Clock::time_point now)
        {
            if (!m_statsFile || now < m_nextStats) return;
            const long long sec = std::chrono::duration_cast<std::chrono::seconds>(now - m_statsStart).count();
            std::fprintf(m_statsFile, "%lld,%zu,%lld,%lld,%lld,%lld\n", sec, m_sessions.size(), m_upPackets, m_upBytes, m_downPackets, m_downBytes);
            std::fflush(m_statsFile);
            m_nextStats += std::chrono::seconds(1);
        }

        // 10秒ごとに、通した数・捨てた数を画面に出す
        void Report(Clock::time_point now)
        {
            if (now < m_nextReport) return;
            std::printf("行き%lld 帰り%lld 捨てた%lld (つながっている%zu人)\n", m_forwarded[0], m_forwarded[1], m_dropped, m_sessions.size());
            std::fflush(stdout);
            m_nextReport = now + std::chrono::seconds(10);
        }

        const Options m_opt;
        SOCKET m_front = INVALID_SOCKET;               // クライアントを待つソケット
        sockaddr_in m_server{};                        // サーバーの住所
        std::map<std::string, Session> m_sessions;     // クライアントの住所→中継
        Lane m_toServer, m_toClient;                   // 行きと帰りの待ち行列
        std::mt19937 m_rng;                            // ゆらぎとロスの乱数(毎回同じ並びにして、計測を繰り返せるようにする)
        std::uniform_real_distribution<double> m_unit;
        long long m_forwarded[2] = { 0, 0 };           // 通した数(行き・帰り)
        long long m_dropped = 0;                       // 捨てた数
        Clock::time_point m_nextReport{};
        long long m_upPackets = 0, m_upBytes = 0, m_downPackets = 0, m_downBytes = 0;  // 行き(クライアント→サーバー)・帰りの通数とバイト数(合計)
        FILE* m_statsFile = nullptr;
        Clock::time_point m_statsStart{};
        Clock::time_point m_nextStats{};
        std::vector<char> m_buf;
        // Wi-Fiのため(行きと帰りで共通)。ためている間に来た物は、ため終わりにまとめて出す
        Clock::time_point m_stallUntil{};              // 今ためているなら、ため終わりの時刻
        Clock::time_point m_nextStallAt{};             // 次にため始める時刻
        std::exponential_distribution<double> m_stallGap;  // ためる間隔(平均stallEveryMs)
        bool m_dropping = false;                       // 続けて捨てている最中か
    };
}

int main(int argc, char** argv)
{
    Options opt;
    if (!ParseOptions(argc, argv, opt))
    {
        std::fprintf(stderr, "使い方: LagProxy --listen 12401 --to 127.0.0.1:12346 --delay 60 [--jitter 10] [--loss 1]\n");
        return 1;
    }

#ifdef _WIN32
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    SetConsoleOutputCP(CP_UTF8);  // 日本語のログをそのまま出す
    timeBeginPeriod(1);  // 待ちを1ミリ秒単位にする(標準の約15.6ミリ秒単位だと、遅れが粗くなる)
#endif

    LagProxy proxy(opt);
    if (!proxy.Open()) return 1;
    proxy.Run();
}

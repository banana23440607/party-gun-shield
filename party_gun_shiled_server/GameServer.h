#pragma once
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")  // ENetがWindows上でタイマーに使う(timeGetTime等)
#include "PlatformNet.h"  // ソケット(WindowsとLinuxの違いを吸収する)
#include <enet/enet.h>  // ENet(ENetHost・ENetPeer)
#include <atomic>
#include <cstdio>   // 計測の記録(FILE*)
#include <climits>  // LLONG_MAX(プロフィールがまだ届いていない人の接続時刻)
#include <string>
#include <unordered_map>
#include <vector>
#include "../shared/NetworkTypes.h"
#include "ServerMonitor.h"
#include "PlayerDb.h"     // 入室者と遊んだ中身をMySQLへ書く
#include "../shared/Referee.h"  // 試合中の審判
#include "../shared/MapData.h"  // マップの大きさ(部屋ごとに覚えて、その部屋の審判を進める前に作り直す)
#include <memory>

// ゲームのサーバー本体。合言葉ごとの部屋に入った人の状態・合図を、同じ部屋の人へ配る。
// 試合中は部屋ごとの審判(Pgs::Referee)が弾・爆発・突進などを判定し、結果の合図を送る。
// LAN探索(DISCOVER)だけは生のUDP、ゲーム本体の通信(GAME_PORT)はENet(UDPの上で、必ず届ける送り方も選べる仕組み)を使う。
// Run は通信のスレッドで回す。ログ・受け取ったパケット・接続の様子は ServerMonitor へ渡し、管理画面のスレッドがそれを読む
class GameServer
{
public:
    explicit GameServer(ServerMonitor& monitor) : m_monitor(monitor) {}

    // 合言葉・接続コードを決め、ENet の口と LAN探索のソケットを開く。開けなければ false(main が呼ぶ)
    bool Init();
    // 通信の周回。届いた物の処理・審判・状態のまとめ送り・1秒ごとの片付けを、running が false になるまで繰り返す
    void Run(const std::atomic<bool>& running);
    void Dispose();  // ENet・LAN探索のソケット・計測のファイルを閉じる(Run が戻った後に呼ぶ)

    // 合言葉を自動で作らず、指定した物にする(Init()より前に呼ぶ。--room)。
    // ランチャーのデモ起動で、ゲームにも同じ合言葉を渡して入室まで自動で進めるため
    void SetRoomCodeOverride(const std::string& code) { m_roomCodeOverride = code; }
    // false: 審判をしない前の方式(当てた側の画面とホストが決める)で動かす(--no-referee)。新旧の方式を同じ条件で比べる計測用
    void SetRefereeEnabled(bool on) { m_refereeEnabled = on; }
    // 審判の巻き戻しの効き(0〜1。1=撃った人の画面どおり、0=巻き戻さない。--rewind-scale)。計測で値を比べるため
    void SetRewindScale(float scale) { m_rewindScale = scale; for (auto& [code, room] : m_rooms) room->referee.SetRewindScale(scale); }
    // false: 通信を圧縮しない(--no-compress)。圧縮の効き目を同じ条件で比べて測るため。ゲームも --no-compress で合わせる
    void SetCompress(bool on) { m_compress = on; }
    // 待ち受けるポートを変える(Init()より前に呼ぶ。--port)。1台のVMで部屋の数だけサーバーを並べるため。
    // 決まりのポート(GAME_PORT)以外で動かす時は、LAN探索(DISCOVER)には答えない(決まりのポートのサーバーだけが答える)
    void SetGamePort(int port) { m_gamePort = port; }
    int  GamePort() const { return m_gamePort; }
    // 計測の記録を1秒に1行ずつCSVへ書く(--measure-csv FILE。発表資料の実測データ用。GameServerMeasure.cpp)。開けなければ false
    bool OpenMeasureCsv(const std::string& path);

private:
    ServerMonitor& m_monitor;
    PlayerDb       m_db{ m_monitor };        // 入室者と遊んだ中身をVMのMySQLへ書く(MySQLの部品入りで作ったLinux 用のサーバーだけ本当に書く)
    SOCKET    m_discoverSock = INVALID_SOCKET;  // LAN探索(DISCOVER)専用のソケット(決まりのポート PORT。決まりのポート以外で動かす時は開かない)
    ENetHost* m_enetServer = nullptr;           // ゲームの通信用のENetの口(m_gamePort で待ち受ける)
    // (接続が生きているか・タイムアウトしたかの判定は、ENetのping/timeoutに任せる)

    // 起動時の部屋の合言葉。--room が無ければ起動時に作って表示する。
    // 合言葉の合わないパケットは中継しない(暗号的な強度は無い、知らない相手を分けるための簡単な仕組み)
    std::string m_roomCode;
    std::string m_roomCodeOverride;  // 空でなければ自動で作る代わりにこれを使う
    int m_gamePort = GAME_PORT;      // ゲームの通信を待ち受けるポート(--port)
    static std::string GenerateRoomCode();  // 4文字の合言葉を作る(Debugビルドは決まった "TEST")

    // LAN探索の合言葉に答えてよいか(今ある部屋の合言葉か、部屋を複数持てる時は新しく作れる合言葉か)。
    // Debug・Releaseとも、いつも本物の照合をする
    bool RoomCodeMatches(const std::string& code) const;

    std::string GetLocalIP(const sockaddr_in& peerAddr);  // peerAddrへ実際に届く経路の、このPCのIPを求める(LAN探索の返事に入れる)

    // 受け取ったENetのパケット1件を、種類を見分けてそれぞれの処理へ渡す(合言葉・目印が合わなければ捨てる)
    void HandleReceive(ENetPeer* sender, uint8_t channelID, ENetPacket* packet);
    // 毎フレームの状態を1人分受け取る(詰めた形を戻した物)。審判へ渡し、最新の状態として覚える(まとめて配るのは FlushStateBundles)
    struct Room;  // 部屋(下で定義)
    void HandleState(ENetPeer* sender, Room& room, uint8_t channelID, ENetPacket* packet, const PlayerStateWire& state, bool hostBlock);
    // 受け取ったパケット1件を、種類ごとの処理へ渡す時の入れ物
    struct ReceivedPacket
    {
        ENetPeer* sender;      // 送ってきた接続
        uint8_t channelID;     // 届いたチャンネル
        ENetPacket* packet;    // 中継するか、捨てる時に解放する
        uint32_t key;          // 管理画面で接続を見分ける番号
        size_t size;           // バイト数
        const uint8_t* copy;   // 記録用に先に写した中身(中継した後も読める)
    };
    void RejectPacket(const ReceivedPacket& in);          // 合言葉・目印が合わない物を捨て、送った人へ知らせる
    void ReceivePackedState(const ReceivedPacket& in);    // 毎フレームの状態(詰めた形)
    void ReceiveMatchRules(const ReceivedPacket& in);     // 試合のルール
    void ReceivePing(const ReceivedPacket& in);           // 遅延の計測のping/pong
    void ReceiveGameEvent(const ReceivedPacket& in);      // 発射・命中・パリィなどの合図
    void ReceiveProfile(const ReceivedPacket& in);        // 名前・モデル・接続時刻
    void ReceiveClientInfo(const ReceivedPacket& in);     // 入室した人の情報
    void ReceiveDbStatsRequest(const ReceivedPacket& in); // ロビーの「戦績」の頼み
    void ReceiveLossReport(const ReceivedPacket& in);     // サーバーから届かなかったまとめの知らせ

    // 接続ごとの合言葉の状態(ENetPeerのdata欄に入れる)
    static constexpr uintptr_t kPeerUnverified = 0;  // まだ合言葉の合うパケットが来ていない
    static constexpr uintptr_t kPeerVerified = 1;    // 合言葉が合った。この接続にだけ中継する
    static constexpr uintptr_t kPeerNotified = 2;    // 合言葉が違うことを知らせ済み(まだ合っていない)
    static constexpr uintptr_t kPeerWatcher = 3;     // 管理画面で様子を見るだけの接続(中継も審判もしない)

    // --- 離れた所から管理画面で見る ---
    // 画面の無いサーバー(Azure)の中身を、手元のWindowsの管理画面(--watch)で見られるようにする。
    // 鍵(exeの隣の watch_key.txt)が合った接続にだけ、管理画面の中身を kWatchInterval(0.5秒)ごとに送る
    struct Watcher
    {
        ENetPeer* peer = nullptr;   // 見ている人の接続
        uint64_t logCursor = 0;     // ログをどこまで送ったか(ログの通し番号)
        uint64_t recordCursor = 0;  // パケットの記録をどこまで送ったか(記録の通し番号)
        bool dbOnly = false;        // MySQLのまとめだけ送る相手か(手元のサーバーがAzureから取ってくる時)
        std::string dbSentAt;       // dbOnlyの相手へ最後に送ったまとめの集計時刻(変わった時だけ送り直す)
    };
    std::string m_watchKey;             // 見る用の鍵(空なら見る機能は使わない)
    std::vector<Watcher> m_watchers;    // 今見ている人
    // 見る用の合図を受け取った(鍵・目印・バージョンを確かめて、合えば見る人として覚え、合わなければ切る)
    void HandleWatchHello(ENetPeer* sender, ENetPacket* packet);
    // 見ている全員へ、今の様子のまとめを送る(dbOnly の相手には、まとめが集計し直された時だけ MySQL のまとめを送る)
    void SendWatchSnapshots();
    // ロビーの「戦績」の頼みに答える。MySQLのまとめから入室の記録(アドレス)を抜いて、頼んだ人にだけ返す
    void HandleDbStatsRequest(ENetPeer* sender);
    std::unordered_map<ENetPeer*, double> m_dbStatsAnsweredAt;  // 人ごとに最後に答えた時刻(連打されても1秒に1回まで)

    // 合言葉の合うパケットを送ってきた接続に印を付け、その合言葉の部屋に入れる。印の無い接続には中継しない
    // (つながりさえすれば、合言葉の違う相手にもほかの人の情報が届いてしまうのを防ぐ)
    void MarkVerified(ENetPeer* peer, Room& room);

    // まとめて送る状態。届いた状態は「その人の最新の状態」として覚え、1/60秒ごとに、受け取る人1人あたり1通(STATE_BUNDLE_MAX の14人を超えたら分ける)にまとめて送る。
    // 届くたびに全員へ1通ずつ中継すると、通数が「人数×(人数−1)×60」通/秒に増えるため
    struct LatestState
    {
        PlayerStateWire wire{};    // その人の最新の状態
        ENetPeer* from = nullptr;  // 送ってきた接続(本人には送り返さない)
        bool dirty = false;        // まだまとめて送っていないか
        bool hostBlock = false;    // ホストの欄(試合の残り時間など)が付いて届いたか(配る時も付ける)
    };
    void FlushStateBundles(Room& room);                   // 新しく届いた状態を、まとめてその部屋の全員へ送る
    std::vector<const LatestState*> m_flushDirty;         // FlushStateBundlesの作業用(新しく届いた状態)
    std::vector<uint8_t> m_flushBuffer;                   // FlushStateBundlesの作業用(1通の中身)

    // 通し番号付きのまとめ。部屋の全員へ番号を付けて送り、送った物の控えを残す。
    // 届かなかったと知らせ(BundleLossReport)が来たら、控えから中身を引いて記録する
    static constexpr int kSentBundleKeep = 128;  // 控えを残す通数(60Hzで約2秒分)
    struct SentBundle
    {
        unsigned int seq = 0;      // 通し番号(0=空き)
        double sentAt = 0.0;       // 送った時刻(起動からの秒)
        int count = 0;             // 入れた人数
        std::array<PlayerStateWire, STATE_BUNDLE_MAX> states{};  // 入れた状態
    };
    struct BundleTrack
    {
        unsigned int nextSeq = 1;                            // 次に付ける番号
        std::array<SentBundle, kSentBundleKeep> sent{};      // 送った物の控え(番号 % kSentBundleKeep の所に置く)
    };
    std::unordered_map<ENetPeer*, BundleTrack> m_bundleTracks;  // 接続→その接続へ送ったまとめの番号と控え
    void HandleBundleLossReport(ENetPeer* sender, const BundleLossReport& report);  // 控えから中身を引いて記録する

    // 試合ごとの通信量。始まった時の合計を覚え、終わった時に差と種類ごとの内訳をログへ出す
    // (合計はサーバー全体の量。部屋が1つの時はその試合の量になる)
    void LogMatchTraffic(Room& room);
    // 実際にUDPで出入りした量。管理画面の量はパケットを作った時の大きさ(圧縮前・ENetの見出し無し)なので、
    // 圧縮の効き目はENetが数えている量(圧縮後・ENetの見出し込み)で見る。IPとUDPの見出し(1通28バイト)は通数から足す
    // (どれもENetが数えている起動からの合計。32ビットなのであふれて0に戻るが、差を32ビットで取れば正しい)
    struct WireTotals { uint32_t sent = 0, sentPackets = 0, received = 0, receivedPackets = 0; };
    WireTotals ReadWireTotals() const;
    std::string DescribeWire(const WireTotals& from, const WireTotals& to, double seconds) const;  // from〜to の秒あたりの量を1行の文に
    WireTotals m_statusWireStart;  // 10秒ごとの様子を前に出した時の量

    // 計測の記録(GameServerMeasure.cpp)。--measure-csv の時だけ、1秒ごとに1行書く
    struct MeasureState
    {
        FILE*      file = nullptr;     // 書く先(開いていなければ書かない)
        WireTotals wire;               // 前の行の時の、実際のUDPの量
        ServerMonitor::TrafficTotals traffic;  // 前の行の時の、ゲームの中身の量(種類ごと)
        uint64_t   bundleBytes = 0;    // 状態のまとめを配った量(起動してからの合計)
        uint64_t   bundlePackets = 0;  // 状態のまとめを配った通数
        uint64_t   prevBundleBytes = 0, prevBundlePackets = 0;  // 前の行の時の値
    };
    MeasureState m_measure;
    bool m_compress = true;        // 通信を圧縮するか(ENetのレンジコーダー)

    // 試合開始の合図。ホストが開始を押したのをサーバーが見つけて、その部屋の全員へ送る(試合の途中に入った人にも送る)
    void SendMatchStart(Room& room, ENetPeer* only);  // onlyがnullptrならその部屋の全員へ、そうでなければその人にだけ

    // まだ合言葉の合うパケットも見る用の鍵も送ってこない接続と、つないだ時刻(起動からの秒)。
    // 接続の枠は MAX_PEERS(256)なので、つなぐだけで何も送らない相手に枠を埋められないよう、kUnverifiedTimeout 秒たったら切る
    std::unordered_map<ENetPeer*, double> m_pendingSince;
    void DropStalePending(double now);  // 待ちすぎた接続を切る(1秒に1回呼ぶ)

    // 合言葉の違うパケットを送ってきた接続に、1回だけ「合言葉が違う」と知らせる
    void NotifyRoomCodeMismatch(ENetPeer* peer);

    // 送ってきた本人(sender)を除く、その部屋の接続中の全員へpacketを配り、配った人数を返す。
    // enet_host_broadcast()は送った本人を除けず、部屋も分けられないため、部屋の接続の一覧を自分で回す
    int Broadcast(Room& room, ENetPeer* sender, enet_uint8 channelID, ENetPacket* packet);

    void SampleEnetStats();  // 接続ごとの往復時間・ロス率を管理画面へ渡す(ENetは通信のスレッドからしか触れない)

    // ---- Run の部品(周回の中ですることごとに分けた。呼ぶ順は Run を見る) ----
    struct RunClock  // 周回の中の「次にする時刻」(どれも起動からの秒)と、重さを測るための値
    {
        double nextStatsAt = 0.0;   // 次に往復時間などを読む時刻(0.25秒ごと)
        double nextTickAt = 1.0;    // 次に1秒ごとの処理(OnEverySecond)をする時刻
        double nextWatchAt = 0.0;   // 次に管理画面で見ている人へ様子を送る時刻
        double nextBundleAt = 0.0;  // 次に状態をまとめて送る時刻
        double lastCpu = 0.0;       // 前回測った時の、使ったCPUの時間の合計(秒)
        double lastLoadAt = 0.0;    // 前回測った時刻
        double loopMsMax = 0.0;     // 直近1秒で一番長かった周回の処理時間(ミリ秒)
        double loopMsSum = 0.0;     // 直近1秒の周回の処理時間の合計(ミリ秒。平均を出す。計測の記録用)
        int    loopCount = 0;       // 直近1秒に回った周回の数
        ServerMonitor::LossTotals statusLoss;  // 前に様子を出した時の通数(10秒の間のロス率を出す)
    };
    // 何か届くか、次にまとめて送る時刻まで待つ(何も届かなくても最大5ミリ秒、ENetの接続が1つも無ければ50ミリ秒で起きる)。
    // 戻り値は select の結果(届いたソケットの数。0なら待ちが明けただけ)
    int  WaitForTraffic(fd_set& readSet, double nextBundleAt);
    void AnswerDiscover();                     // LAN探索に答える
    void ServiceEnetEvents();                  // ENet のつないだ・切れた・届いたを全部処理する
    void OnPeerConnect(ENetPeer* peer);        // つないできた
    void OnPeerDisconnect(ENetPeer* peer);     // 切れた
    void TickRoomReferees(double now);         // 部屋ごとに審判を進める
    void UpdateRefereeLatencies();             // 審判に、各プレイヤーとの片道の遅れを渡す
    void OnEverySecond(double now, RunClock& clock);  // 1秒ごと: 片付け・重さ・メモリ・様子の1行
    void WriteMeasureRow(double now, const RunClock& clock, float cpuPercent, uint64_t memUsed, uint64_t memPrivate);  // 計測の記録を1秒分1行(GameServerMeasure.cpp)
    void LogRoomStatus(Room& room, float cpuPercent, ServerMonitor::LossTotals& statusLoss);  // 試合中の部屋の様子の1行
    void RecordFinishedMatches();              // 決着した試合をログと記録へ

    // Init の部品
    void CreateFirstRoom();      // 起動時の合言葉の部屋を作る
    void ShowConnectCode();      // 公開IPから接続コードを作って出す
    void LoadWatchKey();         // 離れた所から見る用の鍵を読む
    bool CreateGameHost();       // ゲームの通信の口(ENet)を作る
    bool OpenDiscoverSocket();   // LAN探索に答えるソケットを開く

    // --- 審判 ---
    // 試合中は、弾・爆発・突進・巻き込み(吹っ飛んだ人にぶつかられた人も吹っ飛ぶ)・アイテムをサーバーが同じ規則で判定し、結果の合図を全員へ送る。
    // 当てた側の画面やホストが決めると、撃った側とホストが有利になるため
    // プレイヤー1人分の、状態から読んだ試合の進み具合(試合中かどうかは、ホストの値で決める)
    struct PlayerMeta
    {
        long long connectedAt = LLONG_MAX;  // 接続した時刻(ふつうはエポックからのミリ秒。デモ起動では起動番号。一番早い人がホスト。プロフィールが届くまでは一番遅い扱い)
        bool matchHasStarted = false; // この人の画面で試合開始が押されているか(ホストの値で試合中かを決める)
        int  matchGun = 0;            // 試合開始時の銃の陣営の人数(ホストの値を使う)
        int  matchShield = 0;         // 試合開始時の盾の陣営の人数
        float  timeScale = 1.0f;      // この人の時間の速さ(確かめ用の倍速。kMinHostTimeScale〜kMaxHostTimeScale に抑える。ホストの値を審判に渡す)
    };
    bool m_refereeEnabled = true;                       // 審判をするか(falseなら前の方式で中継だけ。計測で比べる時に使う)
    float m_rewindScale = 1.0f;                         // 審判の巻き戻しの効き(新しく作る部屋の審判にも当てはめる)
    void UpdateRefereeMatchState(Room& room);           // ホストの状態を見て、試合の始まり・終わりで審判を切り替える
    void FlushRefereeEvents(Room& room);                // 審判が出した合図を、撃った本人も含めたその部屋の全員へ送る
    // 合言葉の合うルール・ping・合図・プロフィールと、部屋に入った後の状態が届くたびに呼ぶ(入室した人の情報・戦績の頼み・ロスの知らせでは呼ばない。
    // 状態には合言葉が無いので、状態から呼ぶ時は初めての処理は起きない)。部屋に入れ、初めての時だけ、先に居る人のプロフィール・
    // 「このサーバーは審判をする」の知らせ・(試合中なら)試合開始の合図を、その人へ送る
    void GreetVerified(ENetPeer* peer, Room& room);

    // --- 部屋 ---
    // 1つのサーバーで、合言葉ごとに別の部屋(別の試合)を持つ。部屋ごとに、審判・人の状態・試合の進み具合を分けて持つ。
    // 試合のルール(BalanceConfig)・マップの大きさ(MapData)・人数補正(TeamScaling)は、ゲームと共通のコードがプログラム全体で
    // 1つずつ持っている値なので、部屋ごとに「作り直すための元(ルールの値の並び・マップの大きさ・人数)」を覚え、
    // その部屋の処理をする前に作り直す(UseRoomContext)。通信のスレッドは1本なので、作り直しが他の部屋とぶつかることは無い
    struct Room
    {
        std::string code;                                        // 合言葉
        Pgs::Referee referee;                                    // この部屋の審判
        std::unordered_map<int, LatestState> latestStates;       // プレイヤーID→最新の状態(まとめて送る)
        std::unordered_map<int, PlayerProfilePacket> profiles;   // プレイヤーID→最新のプロフィール(後から入った人へまとめて送る)
        std::unordered_map<int, PlayerMeta> playerMeta;          // プレイヤーID→試合の進み具合(ホストの状態から試合中かを決める)
        std::unordered_map<int, ENetPeer*> playerPeers;          // プレイヤーID→接続(pongを宛先にだけ届ける)
        std::vector<ENetPeer*> peers;                            // この部屋の、合言葉の合った接続
        bool refereeMatch = false;                               // 審判している試合の最中か
        int  matchStartGun = 1;                                  // 試合開始の時の銃の陣営の人数(1以上)
        int  matchStartShield = 1;                               // 盾の陣営の人数(1以上)
        // 共有の値を作り直すための元
        std::vector<float> rules;                                // 試合のルールの値の並び(MatchRules::Captureの形)
        MapData::MapSize mapSize = MapData::MapSize::Small;      // マップの大きさ
        int  baseRadiusPlayers = 0;                              // 拠点の大きさを決める人数
        int  scaleGun = 1;                                       // 人数補正に使う銃の陣営の人数
        int  scaleShield = 1;                                    // 人数補正に使う盾の陣営の人数
        // 試合ごとの通信量・様子のログ
        ServerMonitor::TrafficTotals matchTrafficStart;          // 試合が始まった時の合計
        double matchTrafficStartAt = 0.0;                        // 試合が始まった時刻(起動からの秒)
        WireTotals matchWireStart;                               // 試合が始まった時の実際のUDPの量
        int  secondsSinceStatus = 0;                             // 試合中の様子をログに出してからの秒
        double emptySince = -1.0;                                // 誰もいなくなった時刻(-1=誰かいる)。しばらく空なら片付ける
        bool isPublic = false;                                   // 「部屋をさがす」の一覧に出すか(起動時の合言葉の部屋と、一覧から作った部屋)
    };
    // 「部屋をさがす」の問い合わせに答える。合言葉の無い接続から届く。公開の部屋の一覧を返し、頼まれれば公開の部屋を作る
    void HandleRoomListRequest(ENetPeer* sender, const RoomListRequestPacket& request);
    std::unordered_map<ENetPeer*, double> m_roomListAnsweredAt;  // 接続ごとに最後に答えた時刻(連打されても0.5秒に1回まで)
    std::string GenerateFreshRoomCode() const;                   // まだ使われていない、公開の部屋の合言葉を作る
    std::unordered_map<std::string, std::unique_ptr<Room>> m_rooms;  // 合言葉→部屋
    Room* m_mainRoom = nullptr;                    // 起動時に決めた合言葉の部屋(いつもある)
    std::unordered_map<ENetPeer*, Room*> m_peerRoom;  // 接続→入っている部屋
    int m_maxRooms = 1;                            // 部屋の数の上限(--rooms。1なら部屋は起動時の合言葉の1つだけ)
    std::vector<float> m_defaultRules;             // 新しい部屋のルール(起動時の値)
    MapData::MapSize m_defaultMapSize = MapData::MapSize::Small;  // 新しい部屋のマップの大きさ(起動時の値)
    Room* m_contextRoom = nullptr;                 // 今、共有の値がどの部屋の物になっているか
    std::vector<float> m_contextRules;             // 今当てはめてあるルールの値(同じならMapDataを作り直さない)
    bool IsValidRoomCode(const std::string& code) const;   // 合言葉として使える文字(英数字と - _)・長さ(1〜7文字)か
    Room* FindRoom(const std::string& code);               // 合言葉の部屋(無ければnullptr)
    Room* FindOrCreateRoom(const std::string& code);       // 合言葉の部屋。無ければ、上限の中なら作る
    Room* RoomOf(ENetPeer* peer);                          // 接続が入っている部屋(まだならnullptr)
    Room* ResolveRoom(ENetPeer* sender, const std::string& code);  // パケットの合言葉から部屋を決める(違う部屋の合言葉ならnullptr)
    void UseRoomContext(Room& room);                       // 共有の値を、その部屋の物に作り直す
    void LeaveRoom(ENetPeer* peer);                        // 切れた接続を部屋から外す
    void CleanupEmptyRooms(double now);                    // しばらく空の部屋を片付ける(起動時の部屋は残す)
public:
    // 部屋の数の上限(Init()より前に呼ぶ。--rooms。1未満は1にする)。2以上なら、知らない合言葉でも上限までは新しい部屋を作って入れる
    void SetMaxRooms(int count) { m_maxRooms = count < 1 ? 1 : count; }
};

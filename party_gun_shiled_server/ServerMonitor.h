#pragma once
#include <algorithm>  // std::max(記録の入れ物の大きさ。LinuxのGCCは間接のincludeに頼れない)
#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "../shared/NetworkTypes.h"
#include "../shared/DbStats.h"  // MySQLの記録のまとめ(管理画面の「DB」タブとゲームの「戦績」で共通)

// サーバーの管理画面に出す情報(接続ごとの様子・通信量・パケットの記録・ログ・出来事・試合の成績)を集めておく係。
// 通信のスレッド(GameServer::Run)が書き込み、画面のスレッド(ServerWindow)が読む。
// 画面の描画で中継を遅らせないよう、通信と画面は別のスレッドで動かしていて、その間をこのクラスのmutexでつなぐ。
// 離れたサーバーを見る時(--watch)は、届いたまとめ(BuildWatchSnapshot で作った物)をこの中身に入れて、同じ画面で見せる

// サーバーが見分けるパケットの種類(管理画面の内訳・記録の単位)。並びは GameServerMeasure.cpp の kKindIds と同じにする
enum class PacketKind
{
    State,      // 毎フレームの状態(PlayerState)
    Fire,       // 発射の合図(爆弾積み木・アイテム・爆発の見た目の合図もここに数える)
    ShieldHit,  // ブロックの合図
    Knock,      // 吹っ飛ばしの合図(古いバージョンの HP の命中・突進の合図もここに数える)
    Parry,      // パリィの合図
    Kill,       // 撃破の合図(パリィ返しの弾での撃破も含む)
    ShieldBreak,// 盾破壊の合図
    Rules,      // 試合のルール(MatchRulesPacket)
    Disconnect, // 抜ける合図(wantsDisconnectの付いた状態)
    Ping,       // 遅延の計測のping(全員へ配る)
    Pong,       // 遅延の計測のpong(宛先の人にだけ届ける)
    Profile,    // 名前・モデル・接続時刻(最初と変わった時だけ届く)
    Rejected,   // 合言葉・目印が合わず、中継しなかったもの
    Unknown,    // 知らない形(と、まだ部屋に入っていない接続からの状態・中継しないばね床の着地の合図)
    Lost,       // サーバーへ届かなかった状態(状態の通し番号の飛びで見つける)
    LostDown,   // サーバーから届かなかったまとめ(受け取る側が番号の飛びを知らせてくる)
    Count
};
const char* PacketKindName(PacketKind kind);  // 管理画面とログに出す日本語の名前

// サーバーから届かなかったまとめの記録の中身。サーバーは送った物の控えを持っているので、届かなかった中身そのものを出せる
constexpr int kLostBundleKeep = 8;  // 記録に残す人数(まとめは最大14人分だが、記録が大きくなりすぎないように)
struct LostBundleRecord
{
    uint32_t        firstSeq = 0;     // 届かなかった最初の番号
    uint32_t        lostCount = 0;    // 届かなかった通数
    uint32_t        playerCount = 0;  // 最初の1通に入っていた人数(残したのは kLostBundleKeep 人まで)
    float           reportDelayMs = 0.0f;  // 送ってから、届かなかったと知らせが来るまで(ミリ秒)
    PlayerStateWire states[kLostBundleKeep]{};  // 最初の1通に入っていた状態
};

// 届かなかった状態の記録の中身。届かなかったパケットそのものはサーバーには無いので、
// 番号の飛んだ所の「直前に届いた中身」と「直後に届いた中身」を並べて、その間に何が起きたかを見られるようにする
struct LostStateRecord
{
    uint16_t        firstSeq = 0;   // 届かなかった最初の番号
    uint16_t        lostCount = 0;  // 届かなかった通数
    float           gapMs = 0.0f;   // 直前と直後の間の時間(ミリ秒)
    PlayerStateWire before{};       // 直前に届いた状態
    PlayerStateWire after{};        // 直後に届いた状態
};

// パケットの記録1件分(管理画面の「詳しく」タブの一覧に出す)
struct PacketRecord
{
    uint64_t   seq = 0;        // 何件目か(記録の通し番号)
    double     time = 0.0;     // サーバーが起動してからの秒
    uint32_t   peerKey = 0;    // 送ってきた接続(ENetのincomingPeerID。UINT32_MAX はサーバーの審判が出した合図)
    PacketKind kind = PacketKind::Unknown;
    uint8_t    channel = 0;    // 届いたENetのチャンネル
    uint32_t   size = 0;       // パケットの大きさ(バイト)
    bool       decodedState = false;  // 中身は、詰めた状態を戻した PlayerStateWire か(sizeは届いた大きさのまま)
    int        recipients = 0; // 何人に配ったか(拒否は0)
    char       senderName[48] = {};  // 記録した時点の送った人の名前(抜けた後も表示できるように残す)
    std::array<uint8_t, std::max({ sizeof(MatchRulesPacket), sizeof(LostStateRecord), sizeof(LostBundleRecord) })> data{};  // 中身(一番大きい種類に合わせる)
    static_assert(sizeof(MatchRulesPacket) >= sizeof(PlayerStateWire) && sizeof(MatchRulesPacket) >= sizeof(PlayerProfilePacket), "記録の入れ物は一番大きい種類に合わせる");
};

// 接続1つ分の様子
struct PeerStats
{
    static constexpr int kHistory = 60;  // グラフに出す秒数

    uint32_t    key = 0;             // 接続の番号(ENetのincomingPeerID)
    std::string address;             // IP:ポート
    double      connectedAt = 0.0;   // つながった時刻(起動からの秒)
    std::string room;                // 入っている部屋の合言葉(まだ合言葉が合っていなければ空)

    // その人が送ってくる状態・プロフィールから分かること(状態がまだ届いていなければhasState=false)
    bool        hasState = false;
    int         playerId = 0;
    std::string nickname;                // 名前(プロフィールから)
    int         team = 2;                // 陣営(0=銃の陣営, 1=盾の陣営, 2=観戦)
    long long   connectedAtEpochMs = 0;  // 接続した時刻(ふつうはエポックからのミリ秒。デモ起動では起動番号。プロフィールから)。一番小さい人がホスト
    bool        practicing = false;      // 練習中か
    int         hostMatchResult = -1;    // この人が送ってきた試合の状態(-1=試合中でない, 0=決着前, 1=銃の陣営の勝ち, 2=盾の陣営の勝ち)
    int         reportedPingMs = 0;      // 本人が測ったサーバーまでの往復時間(ミリ秒。状態に乗ってくる)
    int         hp = 0;                  // 今のふっとび%(前はHPだったので、名前は hp のまま)
    int         maxHpSeen = 0;           // 見たふっとび%の一番大きい値(試合に入るたびに測り直す)
    bool        isAlive = true;
    bool        isReady = false;         // ロビーで準備OKを押したか
    float       hostCaptureProgress = 0.0f;     // この人が送ってきた制圧ゲージ(0〜100。ホストの値だけ使う)
    float       hostMatchTimeRemaining = 0.0f;  // この人が送ってきた残り時間(秒。ホストの値だけ使う)
    // 回線の様子。本人の画面で分かった原因が状態に乗ってくる
    int         interpDelayMs = 0;  // 本人が使っている補間の遅れ(ミリ秒)
    int         netCause = 0;       // 回線が悪い時の原因(NetCause。0=問題なし)
    int         wifiSignal = -1;    // Wi-Fiの電波(0〜100%。有線・不明は-1)
    bool        joinAnnounced = false;  // 出来事の欄に入室を出したか(見る側へは送らない)
    // 入室した人の情報(ゲームが最初にプロフィールを送った時に1回送ってくる。MySQLへの記録に使う。見る側へは送らない)
    bool        hasClientInfo = false;  // 届いたか
    std::string playerUuid;             // PCに保存した番号
    std::string privateIp;              // 家や学校の中のアドレス
    std::string gameVersion;            // ゲームのバージョン
    int         netType = 0;            // 0=不明 1=有線 2=Wi-Fi
    bool        dbJoined = false;       // MySQLへ入室を書いたか
    uint64_t    dbSessionKey = 0;       // その入室の番号(退室の時に使う)
    long long   pingSum = 0;            // いた間のpingの合計(平均を出す)
    int         pingCount = 0;          // その数
    // 状態の通し番号。番号が飛んだら、その間の状態はサーバーに届いていない(見る側へは送らない)
    bool        hasStateSeq = false;    // 番号付きの状態がもう届いたか
    uint16_t    lastStateSeq = 0;       // 最後に届いた状態の番号
    double      lastStateTime = 0.0;    // 最後に届いた時刻(起動からの秒)
    PlayerStateWire lastState{};        // 最後に届いた状態の中身(ロスの前の中身として記録に使う)

    // ENetが測っている、サーバーとこの人の間の値(0.25秒ごとに写す)
    uint32_t    rttMs = 0;          // 往復時間(ミリ秒)
    uint32_t    rttVarianceMs = 0;  // 往復時間の揺れ(ミリ秒)
    float       lossPercent = 0.0f; // ロス率(%)

    // この人から受け取った量(種類ごと、起動してからの合計)
    std::array<uint64_t, static_cast<size_t>(PacketKind::Count)> count{};
    std::array<uint64_t, static_cast<size_t>(PacketKind::Count)> bytes{};
    uint64_t    sentToBytes = 0;     // サーバーがこの人へ配った量の合計
    uint64_t    bundlesSent = 0;     // この人へ送った通し番号付きのまとめの通数(サーバーからのロス率の分母)

    // 直近1秒あたり(1秒ごとに計算し直す)
    std::array<float, static_cast<size_t>(PacketKind::Count)> countPerSec{};  // 通/秒(種類ごと)
    std::array<float, static_cast<size_t>(PacketKind::Count)> bytesPerSec{};  // バイト/秒(種類ごと)
    float       inBytesPerSec = 0.0f;   // この人から受け取った量(バイト/秒)
    float       outBytesPerSec = 0.0f;  // この人へ配った量(バイト/秒)
    std::array<float, kHistory> inHistory{};   // 受け取った量の直近60秒(古い順。末尾が今)
    std::array<float, kHistory> outHistory{};  // 配った量の直近60秒

    // 1秒あたりを計算するための、前回の値
    std::array<uint64_t, static_cast<size_t>(PacketKind::Count)> prevCount{};
    std::array<uint64_t, static_cast<size_t>(PacketKind::Count)> prevBytes{};
    uint64_t    prevSentToBytes = 0;
};

// 画面の上の帯などに出す、サーバー全体の情報
struct ServerSummary
{
    std::string roomCode;        // 起動時の部屋の合言葉
    std::string connectCode;     // 接続コード(公開IPを8文字にした物。取得できなければ空)
    std::string publicIp;        // 公開IP(取得できなければ空)
    std::string boardUrl;        // 戦績ページのURL(今は使わず、いつも空。見る用のまとめの並びを変えないために残す)
    bool        running = false; // 待ち受けを始められたか
    double      uptime = 0.0;    // 起動からの秒(写しを取った時に入れる)
    float       inBytesPerSec = 0.0f;   // サーバー全体の受信量(バイト/秒)
    float       outBytesPerSec = 0.0f;  // サーバー全体の送信量(バイト/秒)
    uint64_t    rejectedTotal = 0;     // 合言葉が違って捨てたパケット
    uint64_t    discoverRejected = 0;  // 合言葉が違って返事をしなかったLAN探索
    uint64_t    discoverAnswered = 0;  // 返事をしたLAN探索
    std::array<float, PeerStats::kHistory> inHistory{};   // サーバー全体の受信量(直近60秒)
    std::array<float, PeerStats::kHistory> outHistory{};  // サーバー全体の送信量(直近60秒)
    float       cpuPercent = 0.0f;   // サーバーのプロセスが使っているCPU(1コア=100%。負荷テストで限界を見るため)
    float       loopMsMax = 0.0f;    // 直近1秒で、通信のループ1周にかかった一番長い時間(ミリ秒。待ちは含めない。長いほど中継が遅れる)
    std::string platform;            // サーバーが動いている所(OS・CPU・コア数・メモリ。AzureのLinuxで動いていると確かめるため)
    // メモリ。何にどれだけ使っているかを見て、詰められる所を探す材料にする(どれもバイト。0は測れていない)
    uint64_t    memUsed = 0;         // 今、実際のメモリに載っている量
    uint64_t    memPeak = 0;         // 起動してから一番多かった時
    uint64_t    memPrivate = 0;      // このプロセスだけが確保した量(共有のライブラリを除く)
    uint64_t    memMachineTotal = 0; // マシン全体
    uint64_t    memMachineAvail = 0; // マシンで、まだ使える量
    std::array<float, PeerStats::kHistory> memHistory{};  // 使っている量の直近60秒(MB)
    // 管理の係(ServerMonitor)が持っている入れ物ごとの大きさ(名前, バイト)。残りはENet・審判・プログラム本体など
    std::vector<std::pair<std::string, uint64_t>> memParts;
    // VMのMySQLの記録のまとめ(管理画面の「DB」タブとゲームの「戦績」に出す)。Linuxのサーバーが集計し
    // (動き出した時・試合を書いた直後・書き込みの後に仕事の無い時間が15秒続いた時・10分ごと)、手元のサーバー・見る側へ送る
    DbStats     db;
    // 離れたサーバーを見ている時(--watch)。自分でサーバーを動かしている時は空
    std::string watchTarget;     // 見ているサーバーの住所
    std::string watchState;      // その様子(つないでいる・見ている・鍵が違う など)
};

// 「見る」画面の出来事の欄に出す1件
struct FeedEntry
{
    enum class Type { Kill, CounterKill, ShieldBreak, Parry, Join, Leave, MatchStart, MatchEnd, Tackle };  // Tackle=突進で突き飛ばした
    double      time = 0.0;           // 起動からの秒
    Type        type = Type::Join;
    std::string actor;                // やった人(入室・退室はその人。試合の区切りは空)
    int         actorTeam = 2;        // やった人の陣営(0=銃の陣営, 1=盾の陣営, 2=観戦・分からない。決着は勝った陣営)
    std::string target;               // やられた人(無ければ空)
    int         targetTeam = 2;       // やられた人の陣営
};

// 試合1回分の、1人ずつの成績(決着したらVMのMySQLへ書く)
struct MatchPlayerResult
{
    std::string name;
    int team = 0;          // 0=銃の陣営 1=盾の陣営
    int kills = 0;         // 撃破(カウンター撃破を含む)
    int shieldBreaks = 0;  // 盾破壊
    int parries = 0;       // パリィ
    int deaths = 0;        // やられた回数
    std::string playerUuid;  // PCに保存した番号(入室した人の情報から。分からなければ空)
    int maxPct = 0;          // この試合で一番溜まったふっとび%
};

// 試合1回分の結果
struct MatchResult
{
    std::string roomCode;    // その試合の部屋の合言葉
    int winner = 0;          // 0=銃の陣営 1=盾の陣営
    std::string endReason;   // capture=拠点制圧 / timeout=時間切れ(盾の陣営の守り切り)
    int durationSec = 0;     // 動けるようになってから決着までの秒数(試合に入った時の残り時間 − 決着の時の残り時間)
    int gunCount = 0;        // 成績に載った銃の陣営の人数
    int shieldCount = 0;     // 成績に載った盾の陣営の人数
    std::vector<MatchPlayerResult> players;
};

// ホスト = 状態とプロフィールが届いている中で、接続した時刻が一番早い人(同じならプレイヤーIDの小さい方。ゲームと同じ決め方)。
// room を渡すと、その部屋の人の中から選ぶ。見つからなければ nullptr
const PeerStats* FindHostPeer(const std::vector<PeerStats>& peers, const std::string* room = nullptr);

class ServerMonitor
{
public:
    ServerMonitor();

    // 画面の無いサーバー(Linux/Azure)では、ログを標準出力にも出す(systemdのログに残る)
    void SetEchoToStdout(bool on) { m_echoToStdout = on; }

    // --- 通信のスレッドから呼ぶ ---
    void Log(const std::string& text);  // 先頭に起動からの時刻 [時:分:秒] を付けて、ログ欄に1行足す(古い行は500行を超えたら捨てる)
    void SetServerInfo(const std::string& roomCode, const std::string& connectCode, const std::string& publicIp);
    // 待ち受けているゲームのポート(--port で決まりの12346以外にもできるので、管理画面に本当の値を出す)
    void SetGamePort(int port) { m_gamePort = port; }
    int  GamePort() const { return m_gamePort.load(); }
    void SetRunning(bool running);
    void OnConnect(uint32_t peerKey, const std::string& address);  // つながった(同じ番号の古い様子があれば作り直す)
    void OnDisconnect(uint32_t peerKey);  // 切れた(MySQLへ退室を頼み、出来事の欄に退室を出し、一覧から外す)
    void SetPeerRoom(uint32_t peerKey, const std::string& room);  // 合言葉が合って、その部屋に入った
    void ForgetRoom(const std::string& room);                      // 片付けた部屋の、試合の集計を忘れる
    // 受け取ったパケット1件を数え、中身から様子・出来事・成績を拾い、記録の欄に残す。recipientsは配った人数(拒否は0)。
    // decoded: 毎フレームの状態を、詰めた形から戻した物。あれば中身はこちらで読み、記録にもこちらを残す
    void OnPacket(uint32_t peerKey, PacketKind kind, uint8_t channel, const uint8_t* data, size_t size, int recipients, const PlayerStateWire* decoded = nullptr);
    void OnSentTo(uint32_t peerKey, size_t size);  // サーバーがその人へ配った(size バイト)
    void OnBundleSent(uint32_t peerKey);           // 通し番号付きのまとめを1通送った
    // サーバーから届かなかったまとめの知らせ。states は最初の1通の控え(見つからなければ0人)、reportDelayMs は送ってから知らせが来るまで(ミリ秒)
    void OnBundleLoss(uint32_t peerKey, size_t reportSize, uint32_t firstSeq, uint32_t lostCount,
        const PlayerStateWire* states, int stateCount, float reportDelayMs);
    void OnDiscover(bool answered);  // LAN探索に答えた(true)・合言葉が違って答えなかった(false)
    void UpdateEnetStats(uint32_t peerKey, uint32_t rttMs, uint32_t rttVarianceMs, float lossPercent);  // ENetの往復時間・ロス率を写す
    void Tick();  // 1秒あたりの値・グラフを進める(通信のスレッドが1秒ごとに呼ぶ)
    void SetLoad(float cpuPercent, float loopMsMax);  // サーバーの重さ(1秒ごと)
    void SetPlatform(const std::string& platform);    // サーバーが動いている所(起動時に1回)
    // メモリの使い方(1秒ごと。どれもバイト)。入れ物ごとの大きさもここで数え直し、60秒のグラフを進める
    void SetMemory(uint64_t used, uint64_t peak, uint64_t privateBytes, uint64_t machineTotal, uint64_t machineAvail);
    // 決着した試合の結果があれば1件取り出す(無ければfalse)
    bool TakeFinishedMatch(MatchResult& out);
    // 入室した人の情報が届いた。名前もそろっていれば、MySQLへ入室を書くよう頼む
    void OnClientInfo(uint32_t peerKey, const ClientInfoPacket& info);
    // 入室者の記録係(GameServerが持っている)。設定しなければ記録しない
    void SetPlayerDb(class PlayerDb* db) { m_db = db; }
    // MySQLの記録のまとめを入れる(記録係のスレッドが集計した時と、手元のサーバーがAzureから受け取った時)
    void SetDbStats(DbStats stats);
    DbStats GetDbStats();  // 今のまとめの写し(ゲームの「戦績」に答える時・手元のサーバーへ渡す時)

    // --- 画面のスレッドから呼ぶ ---
    // 毎フレーム描く物の写し(人数が少ないのでコピーしてよい)
    ServerSummary GetSummary();
    // 起動してからの、届いた・届かなかった通数(ログにロス率を出すのに使う)
    struct LossTotals
    {
        uint64_t upReceived = 0;  // サーバーへ届いた番号付きの状態
        uint64_t upLost = 0;      // サーバーへ届かなかった状態
        uint64_t downSent = 0;    // サーバーから送った番号付きのまとめ
        uint64_t downLost = 0;    // サーバーから届かなかったまとめ
    };
    LossTotals GetLossTotals();
    // 起動してからの通信量(試合ごとの通信量と内訳をログに出すのに使う。中身の大きさで、UDP・IP・ENetの見出しは含まない)
    struct TrafficTotals
    {
        std::array<uint64_t, static_cast<size_t>(PacketKind::Count)> count{};  // 受け取った通数(種類ごと)
        std::array<uint64_t, static_cast<size_t>(PacketKind::Count)> bytes{};  // 受け取ったバイト数(種類ごと)
        uint64_t inBytes = 0;     // 受け取った量
        uint64_t outBytes = 0;    // 送った量
        uint64_t outPackets = 0;  // 送った通数
    };
    TrafficTotals GetTrafficTotals();
    std::vector<PeerStats> GetPeers();         // 接続している人の様子の写し
    std::vector<std::string> GetLogLines();    // 残っているログの行の写し(古い順)
    // 記録の条件(どの種類を記録に残すか・一時停止)。kindMask は PacketKind の番号のビットを立てた物
    void SetRecordMask(uint32_t kindMask);
    void SetPaused(bool paused);
    // 絞り込みに合う記録を、新しい順に最大maxCount件写す(peerFilter=-1 なら全員、kindMask は残す種類のビット)
    std::vector<PacketRecord> GetRecords(int peerFilter, uint32_t kindMask, size_t maxCount);
    // これまでにプロフィールが届いたプレイヤーID→名前(抜けた人も残る。合図の宛先の表示に使う)
    std::unordered_map<int, std::string> GetKnownNames();
    // 出来事を新しい順に写す
    std::vector<FeedEntry> GetFeed();

    // 起動からの秒(離れたサーバーを見ている時は、そのサーバーの起動からの秒に合わせる)
    double Now() const;

    // --- 離れたサーバーを手元の管理画面で見る ---
    // 見ている管理画面へ送る、今の様子のまとめ(サーバー側で呼ぶ)。logCursor・recordCursorは「どこまで送ったか」で、
    // 見ている人ごとに持つ(ログとパケットの記録は、まだ送っていない分だけ入れて進める)
    std::vector<uint8_t> BuildWatchSnapshot(uint64_t& logCursor, uint64_t& recordCursor);
    // 届いたまとめを、この管理画面の中身にする(見る側で呼ぶ)。読めなければfalse
    bool ApplyWatchSnapshot(const uint8_t* data, size_t size);
    // 見る用の接続を、接続している人の一覧から外す(プレイヤーではないので)
    void ForgetPeer(uint32_t peerKey);
    // 見ているサーバーの住所と様子(見る側で呼ぶ。画面の上に出す)
    void SetWatchState(const std::string& target, const std::string& state);
    // 届いたログとパケットの記録を消す(見る側でつなぎ直す時。サーバーが最初から送り直すので)
    void ClearWatchedHistory();

private:
    PeerStats* FindPeer(uint32_t peerKey);  // ロック中に呼ぶ
    void PushFeed(FeedEntry entry);         // ロック中に呼ぶ
    void AnnounceJoinIfReady(PeerStats& peer);  // 名前と陣営がそろったら、出来事の欄に入室を出す(ロック中に呼ぶ)
    void TryDbJoin(PeerStats& peer);            // 名前と入室した人の情報がそろったら、MySQLへ入室を書くよう頼む(ロック中に呼ぶ)
    class PlayerDb* m_db = nullptr;             // 入室者の記録係
    uint64_t m_dbSessionCounter = 0;            // 入室の番号を振る
    // プレイヤーIDから名前と陣営を引く(抜けた人は名前だけ。ロック中に呼ぶ)
    void LookupPlayer(int playerId, std::string& name, int& team) const;

    void PushRecord(const PacketRecord& record);  // パケットの記録を1件、輪に足す(ロック中に呼ぶ)
    // 見る側: 読み終えたまとめを、鍵をかけて一度に入れ替える(ApplyWatchSnapshot の最後の段)
    void CommitWatchSnapshot(ServerSummary&& s, std::vector<PeerStats>&& peers, std::unordered_map<int, std::string>&& names,
        std::deque<FeedEntry>&& feed, std::vector<std::string>&& logs, const std::vector<PacketRecord>& records);
    // 状態の通し番号の飛びを見つけて、届かなかった通数を数え、前後の中身と一緒に記録する(ロック中に呼ぶ)
    void DetectLostStates(PeerStats& peer, uint32_t peerKey, uint8_t channel, const PlayerStateWire& s);
    // ロスの記録を1件残す(届かなかった向きごとの中身をpayloadで渡す。ロック中に呼ぶ)
    void PushLossRecord(const PeerStats& peer, uint32_t peerKey, PacketKind kind, uint8_t channel, const void* payload, size_t size);

    std::mutex m_mutex;          // 下の中身を、通信のスレッドと画面のスレッドで取り合わないための鍵
    const double m_startTick;    // 起動した時の時計(秒。Now() の起点)
    std::atomic<int> m_gamePort{ GAME_PORT };  // 待ち受けているゲームのポート(通信のスレッドが書き、画面のスレッドが読む)
    std::atomic<double> m_timeOffset{ 0.0 };  // 離れたサーバーを見ている時、その起動からの秒に合わせるためのずれ
    uint64_t m_logTotal = 0;                  // これまでに書いたログの行数(消した分も数える。見る側へ送った所を覚えるのに使う)
    ServerSummary m_summary;
    std::vector<PeerStats> m_peers;     // 接続している人
    std::deque<std::string> m_logLines; // ログの行(古い順。500行まで)
    bool m_echoToStdout = false;  // ログを標準出力にも出すか
    std::unordered_map<int, std::string> m_knownNames;  // プロフィールで見たプレイヤーID→名前(抜けた人も残す)
    std::deque<FeedEntry> m_feed;  // 出来事(古い順。80件を超えたら古い物から捨てる)

    // 試合の成績の集計(ホストの勝敗の変わり目で始めて、決着で締める)。部屋ごとに持つ(合言葉→集計)
    struct RoomTally
    {
        bool  active = false;          // 試合の途中か
        float startRemaining = 0.0f;   // 試合に入った時の残り時間(動けるようになるまで止まっているので、制限時間と同じ)
        std::unordered_map<int, MatchPlayerResult> tally;  // プレイヤーID→その試合の成績(途中で抜けた人も残す)
    };
    std::unordered_map<std::string, RoomTally> m_roomTallies;  // 合言葉→その部屋の試合の集計
    std::deque<MatchResult> m_finishedMatches;                // 決着して、まだ送っていない試合
    MatchPlayerResult& TallyFor(RoomTally& rt, int playerId); // 集計の行を取り出す(無ければ名前と陣営を引いて作る。ロック中に呼ぶ)

    // OnPacket の部品(どれもロック中に呼ぶ)
    void NoteProfile(PeerStats& peer, const uint8_t* data);   // プロフィールから名前・接続時刻を覚える
    void NoteState(PeerStats& peer, uint32_t peerKey, uint8_t channel, const PlayerStateWire& s);  // 状態から様子を覚え、成績の表に載せる
    void OnHostResultChanged(const PeerStats& host, RoomTally& rt, int prevResult, const PlayerStateWire& s);  // 試合の始まり・決着
    void FinishMatchTally(const PeerStats& host, const RoomTally& rt, const PlayerStateWire& s);  // 決着した試合を記録する係へ渡す列に積む
    void NoteTackleFeed(const uint8_t* data);                 // 突進を出来事の欄に出す
    void NoteCombatEvent(const uint8_t* data);                // 撃破・盾破壊・パリィを出来事の欄に出し、成績に数える
    void RecordPacket(const PeerStats* peer, uint32_t peerKey, PacketKind kind, uint8_t channel, const uint8_t* data, size_t size,
        int recipients, const PlayerStateWire* decoded);      // パケットの記録の欄に1件残す

    // パケットの記録(輪のように古い物から上書きする)
    static constexpr size_t kMaxRecords = 4096;  // 残す件数
    std::vector<PacketRecord> m_records;
    size_t   m_recordHead = 0;   // 次に書く場所
    size_t   m_recordCount = 0;  // 入っている件数(kMaxRecords まで)
    uint64_t m_recordSeq = 0;    // 最後に付けた記録の通し番号
    LossTotals m_lossTotals;  // 届いた・届かなかった通数(全員の合計)
    TrafficTotals m_traffic;  // 起動してからの通信量
    // 記録に残す種類(PacketKind の番号のビット)。毎フレームの状態(1人60件/秒)とping/pongは量が多く合図が埋もれるので、既定は残さない(数えるだけ)
    uint32_t m_recordMask = ~((1u << static_cast<uint32_t>(PacketKind::State)) | (1u << static_cast<uint32_t>(PacketKind::Ping)) | (1u << static_cast<uint32_t>(PacketKind::Pong)));
    bool     m_paused = false;

    // サーバー全体の1秒あたりを出すための値(バイト)
    uint64_t m_totalIn = 0;       // 受け取った量の合計
    uint64_t m_totalOut = 0;      // 配った量の合計
    uint64_t m_prevTotalIn = 0;   // 前の Tick の時の値
    uint64_t m_prevTotalOut = 0;
    double   m_lastTick = 0.0;    // 前の Tick の時刻(起動からの秒)
};

#pragma once
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <string>
#include <thread>
#include <mutex>
#include <atomic>
#include <unordered_map>
#include <vector>
#include <deque>
#include <random>
#include <enet/enet.h>  // ENet(ENetHost・ENetPeer)。WinSock2.h の後に読む
#include "../../../shared/NetworkTypes.h"
#include "../../../shared/DbStats.h"  // ロビーの「戦績」で受け取る、MySQLの記録のまとめ

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")  // ENetがWindows上でタイマーに使う(timeGetTime等)

// サーバーとの通信を担当するクラス。
// LAN探索(DISCOVER)だけは生のUDP、ゲーム本体の通信(GAME_PORT)はENet(UDPの上で、確実に届けるか・順番を守るかを、送る物ごとに選べる仕組み)を使う。
// GameScene が1つ持つ。送るのは主にメインのスレッド(pong と、届かなかったまとめの知らせだけは受信スレッド)、受け取るのは専用の受信スレッドで、受け取った物は種類ごとの列に積み、
// GameScene が毎フレーム GetAndClear… で取り出す
class NetworkClient
{
public:
    bool Init();  // 通信の準備(ソケットとENetのホストを作る)。失敗したら false
    void SetRoomCode(const std::string& code) { m_roomCode = code; }  // DISCOVER・プロフィール・合図などに乗せる合言葉(毎フレームの状態には入れない)
    bool DiscoverServer();  // LANの中で、その合言葉で入れるサーバーを探し、最初に答えたサーバーへつなぐ(探すのは最大3秒、つながるまで最大5秒)。つなげなければ false
    bool ConnectDirect(const std::string& host, int port, int totalWaitMs);  // 探索(DISCOVER)を経ずに、IPかホスト名:ポートへ直接接続する(最大totalWaitMs待つ)
    // 自分の状態を送る(毎フレーム呼ぶ)。前に送った物から変化が無ければ送らない。
    // 変化が止まってから3回は送り続け、送らない間も0.2秒に1回は送る(取りこぼしてよい送り方なので、最後の1通が落ちても届くように)。
    // isHost=falseの時は、使われないhost…の欄(試合の残り時間など毎フレーム変わる)を変化の判定に使わない。
    // host…の欄を詰めて送るのは、ホストか、state.matchHasStarted の時
    void SendPlayerState(const PlayerState& state, bool isHost = true);
    // 送った/省いた状態の数(接続してからの合計)。F4の通信パネルで1秒あたりにして出す
    struct StateSendCounts { uint64_t sent = 0; uint64_t skipped = 0; };  // sent=送った数、skipped=変化が無くて省いた数
    StateSendCounts GetStateSendCounts() const { return m_stateCounts; }
    void SendDisconnect(int playerId);  // 切断合図を最後に1回送る
    // ほかの人の、今描く状態(補間の遅れの分だけ過去を補間した物)。excludeId(自分)は入れない
    std::unordered_map<int, PlayerState> GetInterpolatedRemotePlayers(int excludeId);
    std::unordered_map<int, PlayerState> GetLatestRawRemotePlayers(int excludeId);  // 補間を通さない「受信した中で一番新しい」生の状態(補間効果の検証・デバッグ用)
    std::vector<PlayerState> GetAndClearDisconnectEvents();  // 切断されたプレイヤーの最後の状態一覧を取り出す(演出用)
    // 発射・命中・パリィの合図を1件、Reliableで1通だけ送る。合言葉・目印は送る時にこちらで入れる
    void SendGameEvent(const GameEventPacket& gameEvent);
    std::vector<GameEventPacket> GetAndClearFireEvents();        // 他プレイヤーの発射の合図一覧を取り出す(受け取った側で弾を生成する)
    std::vector<GameEventPacket> GetAndClearShieldHitEvents();   // シールド命中の合図一覧を取り出す(宛先が自分なら耐久値を減らす)
    std::vector<GameEventPacket> GetAndClearHpHitEvents();       // 古い形のHP命中の合図一覧を取り出す(今は送られない。古いバージョンから届いた物は GameScene が捨てる)
    std::vector<GameEventPacket> GetAndClearParryEvents();       // パリィの合図一覧を取り出す(宛先が自分なら演出とご褒美)
    std::vector<GameEventPacket> GetAndClearHighlightEvents();   // 撃破・カウンター撃破・盾破壊の合図一覧を取り出す(キルログ・戦績・撃破の演出に使う)
    std::vector<GameEventPacket> GetAndClearKnockEvents();       // 吹っ飛ばしの合図一覧を取り出す(宛先が自分なら%を増やして吹っ飛ぶ)
    // 物の合図一覧を取り出す(爆弾積み木の点火・動き、アイテムが出た・拾った、弾の様子・消えた、制圧ゲージ、爆発の見た目)
    std::vector<GameEventPacket> GetAndClearPropEvents();
    // 接続しているサーバーが、試合中の判定(審判)をするか(サーバーから知らせが来たら true。古いサーバーは知らせてこないのでfalse)
    bool IsServerReferee() const { return m_serverReferee.load(); }
    // つなぎ直し。サーバーとの接続が切れたら、GameSceneが数秒ごとにStartReconnectを呼ぶ。
    // つなぎ直しは別のスレッドで行い、ゲームを止めない(失敗したら IsReconnecting が false に戻る)
    bool IsConnected() const { return m_connected; }
    bool IsReconnecting() const { return m_reconnecting.load(); }
    void StartReconnect();
    // サーバーからの試合開始の合図を取り出す(届いていればtrue。陣営ごとの人数と、試合の途中で入ってきたか lateJoin も受け取る)
    bool TakeServerMatchStart(int& gunCount, int& shieldCount, bool& lateJoin);
    void ClearServerMatchStart();  // ロビーへ戻った時に、古い合図を捨てる
    // 試合のルール(ホストが試合開始時に1回だけ、Reliableで送る)。合言葉は送る時にこちらで入れる
    void SendMatchRules(const MatchRulesPacket& rules);
    std::vector<MatchRulesPacket> GetAndClearMatchRules();    // 受け取った試合のルールを取り出す
    // サーバーから「合言葉が違う(このサーバーでは別の合言葉で部屋が作られている)」と知らされたか
    bool IsRoomCodeRejected() const { return m_roomCodeRejected.load(); }
    // ロビーの「戦績」: サーバーへ記録のまとめを頼む。届いたら GetDbStats で読める
    void RequestDbStats();
    // 届いた記録のまとめを写す。まだ1回も届いていなければ false(received は何回目に届いた物か。変わったら描き直す目安)
    bool GetDbStats(DbStats& out, int& received);

    // --- 遅延の計測 ---
    void SetLocalPlayerId(int id) { m_localPlayerId = id; }  // pingの送り主・pongの宛先の判定に使う
    void SendPing();  // 全員へpingを1回送る(GameSceneが1秒に1回呼ぶ)。受け取った人は受信スレッドですぐpongを返す

    // 相手1人との往復時間の集計(直近10秒)
    struct PeerLatency
    {
        int   playerId = 0;
        float lastRttMs = 0.0f;    // 一番新しい往復時間
        float avgRttMs = 0.0f;     // 直近10秒の平均
        float jitterMs = 0.0f;     // ゆらぎ(続けて測った往復時間の差の平均)
        float lossPercent = 0.0f;  // 2〜12秒前に送ったpingのうち、返ってこなかった割合
        int   samples = 0;         // 直近10秒に返ってきた数
    };
    std::vector<PeerLatency> GetPeerLatencies();  // 相手ごとの集計(F4の通信パネル用)

    // サーバーとの往復時間(ENetが0.5秒ごとの確認で測っている値)
    struct ServerLatency
    {
        bool     connected = false;  // つながっているか(false なら下の値は0)
        uint32_t rttMs = 0;          // 往復時間(ミリ秒)
        uint32_t rttVarianceMs = 0;  // 往復時間の揺れ(ミリ秒)
        float    lossPercent = 0.0f; // ロス率(%。確実に届ける物の再送から数えた値)
    };
    ServerLatency GetServerLatency();

    // 今使っている補間の遅れ(ミリ秒。回線の揺れに合わせて変わる)
    float GetInterpDelayMs();
    // サーバーの審判へ伝える補間の遅れ(ミリ秒)。送った時刻で並べると、相手は「一番早く届いた時」を基準に描くので、
    // 平均の遅れ(ENetの往復時間の半分)で巻き戻すサーバーから見ると、平均の遅れが一番早い時より大きい分だけ新しく見えている。その分を引いた値
    float GetRewindDelayMs();
    float GetArrivalJitterMs();  // 届く間隔の揺れ(ミリ秒。一番揺れている相手の値)
    // つながっているサーバーのIPv4(ネットワークの並び。つながっていなければ0)。通り道がWi-Fiかを調べるのに使う
    uint32_t GetServerHost();

    // 擬似遅延(遅れ・ゆらぎはミリ秒、ロスは%)。届いた状態・合図・ping/pongを、決めた時間だけ待たせてからゲームに渡す。PC1台でも悪い回線を再現するため。
    // 受け取る時に1回待たせるので、相手とのpingの往復は設定の約2倍増える。ENetの受信より後で待たせるので、サーバーとの往復(ENetの値)は増えない
    void SetPseudoLag(int delayMs, int jitterMs, float lossPercent);

    void Dispose();  // 通信を片付ける(GameScene を抜ける時に呼ぶ。スレッドを止め、サーバーとの接続を正式に切る)

private:
    // 1回分の受信スナップショット(状態+時刻)
    struct TimedSnapshot
    {
        PlayerState state{};         // 受信したプレイヤー状態
        uint64_t    receivedAt = 0;  // 受信した時刻(ミリ秒)
        long long   timeMs = 0;      // 並べる時刻。送った時刻が分かる相手は相手の時計の送った時刻、古いバージョンの相手は受信した時刻
    };

    // 補間用に、直近の受信履歴を時系列(古い→新しい)で保持したもの。
    // 「今」ではなく少し過去(補間の遅れ)をレンダリングすることで、
    // パケットのジッター/ロスがあっても実際に受信した2点間を滑らかに補間できるようにする
    struct RemotePlayerSnapshot
    {
        std::deque<TimedSnapshot> history;  // 古い→新しいの順
        // 送った時刻で並べる。Wi-Fiは何通かためて一気に届けるので、届いた時刻で並べると等間隔に送った物がばらつく
        bool      hasSendTime = false;  // 相手が送った時刻を入れてくるバージョンか
        long long sendTimeMs = 0;       // 相手が最後に送った時刻(16ビットを伸ばした値。相手の時計)
        long long offsetMs = 0;         // 相手の時計→自分の時計の差(一番早く届いた時に合わせる。遅れ0の基準)
        uint64_t  offsetAt = 0;         // 差を最後に動かした時刻
        unsigned short lastStateSeq = 0;  // 最後に受け取った状態の通し番号(間引きと取りこぼしの見分け)
    };

    SOCKET      m_discoverSock = INVALID_SOCKET;  // DISCOVER専用の生UDPソケット(探索の一往復だけに使う)
    ENetHost*   m_enetHost = nullptr;             // 自分側のENetホスト(サーバーへの接続を1本だけ持つ)
    ENetPeer*   m_serverPeer = nullptr;           // 接続確立後のサーバーとのピア。送信時はこれを使う
    std::atomic<bool> m_connected{ false };    // サーバーに接続できたか(つなぎ直しのスレッドからも触るのでatomic)
    std::string m_roomCode;                       // タイトル画面で入力された合言葉

    // ENetはAPI自体がスレッドセーフではない(内部キューに外部ロックが無い)。ソケットの
    // sendto/recvfromと違い、メインスレッド(SendPlayerState等)と受信スレッド(enet_host_service)が
    // 同じm_enetHostを同時に触るとデータ競合になるため、ENet呼び出し全体をこれで直列化する
    std::mutex m_enetMutex;

    std::mutex m_mutex;                                             // 受信スレッドとメインスレッドが両方触る物(相手の履歴・合図の列・計測の値など)を守る
    std::unordered_map<int, RemotePlayerSnapshot> m_remotePlayers;  // 他プレイヤーの受信履歴
    std::vector<PlayerState> m_disconnectEvents;                    // 切断された瞬間の最後の状態のキュー(演出用)
    std::vector<GameEventPacket> m_fireEvents;                      // 他プレイヤーの発射の合図のキュー
    std::vector<GameEventPacket> m_shieldHitEvents;                 // シールド命中の合図のキュー
    std::vector<GameEventPacket> m_hpHitEvents;                     // 古い形のHP命中(HpHit)の合図のキュー
    std::vector<GameEventPacket> m_parryEvents;                     // パリィの合図のキュー
    std::vector<GameEventPacket> m_highlightEvents;                 // 撃破・カウンター撃破・盾破壊の合図のキュー
    std::vector<GameEventPacket> m_knockEvents;                     // 吹っ飛ばしの合図のキュー
    std::vector<GameEventPacket> m_propEvents;                      // 物の合図(爆弾積み木・アイテム・弾・制圧ゲージ・爆発の見た目)のキュー
    std::atomic<bool> m_serverReferee{ false };                     // サーバーから「審判をする」と知らせが来たか
    std::vector<MatchRulesPacket> m_matchRules;                     // 受け取った試合のルールのキュー

    std::atomic<bool> m_running{ false };  // 受信ループを継続するかどうかのフラグ
    std::atomic<bool> m_roomCodeRejected{ false };  // サーバーから合言葉が違うと知らされた
    DbStats m_dbStats;          // サーバーから届いた記録のまとめ(m_mutexで守る)
    int     m_dbStatsCount = 0; // 記録のまとめが届いた回数(0=まだ届いていない)

    // 遅延の計測(m_localPlayerId は atomic、ほかは m_mutex で守る)
    std::atomic<int> m_localPlayerId{ 0 };              // 自分のプレイヤーID(ping の送り主・pong の宛先)
    unsigned int     m_pingSeq = 0;                     // 最後に送った ping の通し番号
    struct PingSent { unsigned int seq; uint64_t at; };
    std::deque<PingSent> m_pingsSent;                      // 直近12秒に送ったping
    struct PongSample { unsigned int seq; uint64_t receivedAt; float rttMs; };
    std::unordered_map<int, std::deque<PongSample>> m_pongs;  // 返してくれた人ごとの、直近12秒のpong
    void ReplyPong(const PingPacket& ping);                // 受信スレッドから呼ぶ
    void SendBundleLossReport(unsigned int firstSeq, unsigned int lostCount);  // サーバーから届かなかったまとめを知らせる(受信スレッドから呼ぶ)

    // 擬似遅延
    struct PseudoLagSettings { int delayMs = 0; int jitterMs = 0; float lossPercent = 0.0f; };
    PseudoLagSettings m_pseudoLag;  // m_mutexで守る
    struct DelayedPacket { uint64_t releaseAt; std::vector<uint8_t> data; };
    std::deque<DelayedPacket> m_delayedPackets;  // 待たせている物(以下3つは受信スレッドだけが触る)
    uint64_t     m_lastReleaseAt = 0;            // 最後に積んだ物を渡す時刻(順番を入れ替えないため)
    std::mt19937 m_lagRandom;                    // 擬似遅延のロスとゆらぎを決める乱数
    void ReleaseDelayedPackets();                // 時間が来た物をゲームに渡す
    void HandlePacket(const uint8_t* data, size_t size);  // 状態・合図・ping/pongを1件処理する(受信スレッドから呼ぶ)
    void HandleStateWire(const PlayerStateWire& wire);    // 1人分の状態を受け取る(1通ずつでも、まとめて届いた分でも)
    // ---- 受信の部品(受信ループ・HandlePacket・HandleStateWire から、種類ごとに呼ぶ) ----
    bool HandleControlPacket(ENetPacket* packet);         // 擬似遅延を通さない知らせ(戦績・試合のルール・サーバーの知らせ)。扱ったら true
    void DeliverWithPseudoLag(ENetPacket* packet);        // 状態・合図・ping/pong を擬似遅延を通して渡す
    void NoteBundleSeq(unsigned int seq);                 // まとめの通し番号を数える(飛んでいたらサーバーへ知らせる)
    void HandlePackedBundle(const uint8_t* data, size_t size);  // 詰めた形のまとめ
    void HandlePing(const uint8_t* data);                 // 遅延の計測のping/pong
    void HandleGameEvent(const uint8_t* data);            // 発射・命中・パリィなどの合図
    bool HandleStateBundle(const uint8_t* data, size_t size);   // 何人分かのまとめ(扱えたら true)
    void HandleWireArray(const uint8_t* first, int count);      // 並んだ1人分の状態を順に扱う
    void HandleProfile(const uint8_t* data);              // 名前・モデル・接続時刻
    // 以下は m_mutex を持った状態で呼ぶ
    void RemoveRemotePlayer(int playerId);                // 抜けた人を消す
    void MeasureArrivalJitter(int playerId, uint64_t now);  // 届く間隔の揺れを測る
    bool AppendBySendTime(RemotePlayerSnapshot& snapshot, const PlayerStateWire& wire, const PlayerState& state, uint64_t now);  // 送った時刻で並べる(古ければ false)
    void AppendByReceiveTime(RemotePlayerSnapshot& snapshot, const PlayerState& state, uint64_t now);  // 古いバージョンの相手: 届いた時刻で並べる

    // サーバーからの試合開始の合図(m_mutexで守る)
    bool m_serverMatchStart = false;  // 合図が届いていて、まだ取り出していないか
    int  m_serverMatchGun = 1;        // 合図の銃の陣営の人数
    int  m_serverMatchShield = 1;     // 合図の盾の陣営の人数
    bool m_serverMatchLateJoin = false;  // 合図が、試合の途中で入ってきた自分にだけ送られた物か

    // プロフィール(名前・モデル・接続時刻)。毎フレームの状態から分け、最初と変わった時だけ送る
    std::unordered_map<int, PlayerProfilePacket> m_profiles;  // 他の人のプロフィール(m_mutexで守る)。届くまでその人の状態は使わない
    PlayerProfilePacket m_lastSentProfile{};                  // 最後に送った自分のプロフィール(メインスレッドだけが触る)
    bool                m_hasSentProfile = false;             // つないでから、プロフィールを送ったか
    void SendProfileIfChanged(const PlayerState& state);      // 名前・モデル・接続時刻が変わっていたら送る
    bool                m_hasSentInfo = false;                // つないでから、入室した人の情報を送ったか
    void SendClientInfo(int playerId);                        // PCの番号・家や学校の中のアドレス・回線の種類・ゲームのバージョンを、サーバーへ1回送る

    // 補間の遅れを回線の揺れに合わせる。相手の状態が届く間隔の揺れ(ジッター)を測り、
    // (送った時刻の分かる状態が直近3秒に30通そろわない時は)遅れ = 決まった値 + 揺れ×2 にする(揺れても補間に使う2点がそろう)。急に変えると相手の動きが早送り・巻き戻しに見えるので、少しずつ変える
    struct ArrivalJitter { uint64_t lastAt = 0; float meanGapMs = 16.7f; float jitterMs = 0.0f; uint64_t updatedAt = 0; };
    std::unordered_map<int, ArrivalJitter> m_arrivalJitter;  // 相手ごとの届く間隔の揺れ(m_mutexで守る)
    // 送った時刻が分かる相手の「届くのがどれだけ遅れたか」(一番早く届いた時との差)。直近3秒分。
    // この95%が間に合う値を補間の遅れにする(揺れ×2の見積もりより正確)
    struct LateSample { uint64_t at; float lateMs; };
    std::deque<LateSample> m_lateness;
    float    m_meanLateMs = 0.0f;          // 直近3秒の遅れの平均(m_mutexで守る。審判へ伝える遅れの補正に使う)
    float    m_interpDelayMs = 50.0f;      // 今使っている補間の遅れ(m_mutexで守る)
    uint64_t m_interpUpdatedAt = 0;        // 最後に補間の遅れを動かした時刻
    void UpdateInterpDelay(uint64_t now);  // 補間の遅れを目標へ少し動かす(m_mutexを持って呼ぶ)

    // 状態を送る側(SendPlayerStateを呼ぶメインスレッドが触る。つなぎ直しのスレッドも、つないだ時に元へ戻す)
    PlayerState      m_lastSentState{};      // 最後に送った状態(変化があるかを比べる相手)
    bool             m_hasLastSent = false;  // つないでから状態を送ったか(false なら次は必ず送る)
    int              m_unchangedSends = 0;   // 変化が止まってから送った回数
    uint64_t         m_lastStateSentAt = 0;  // 最後に状態を送った時刻(ミリ秒)
    StateSendCounts  m_stateCounts;          // 送った・省いた数
    unsigned short   m_stateSeq = 0;         // 状態に付ける通し番号(送るたびに1増える)
    // まとめの通し番号(受信スレッドが触る。つないだ時に元へ戻す)
    unsigned int     m_lastBundleSeq = 0;    // 最後に受け取ったまとめの通し番号
    bool             m_hasBundleSeq = false; // 通し番号付きのまとめをもう受け取ったか
    // スレッドとつなぎ直し
    std::thread m_receiveThread;        // 受信スレッド本体(Dispose()でjoinするため保持しておく)
    std::thread m_reconnectThread;      // つなぎ直しのスレッド
    std::atomic<bool> m_reconnecting{ false };  // つなぎ直している最中か
    ENetAddress m_lastAddr{};            // 最後につないだサーバー(つなぎ直す先)
    bool        m_hasLastAddr = false;   // m_lastAddr が入っているか

    // DiscoverServer()/ConnectDirect()の両方から呼ばれる共通処理。addrへenet_host_connectし、
    // CONNECTイベントが返ってくるまで最大totalWaitMs待つ。成功したら受信スレッドを開始する
    bool ConnectAndStartReceiveLoop(const ENetAddress& addr, int totalWaitMs);

    void ReceiveLoop();  // 受信スレッドで動き続ける処理
};
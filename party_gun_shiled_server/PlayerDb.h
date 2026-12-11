#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

class ServerMonitor;
struct MatchResult;

// 入室した人と、遊んだ中身を、VMのMySQLへ書く係。GameServer が1つ持つ。
// 入室・退室は ServerMonitor が、試合の決着は GameServer が「書いて」と頼む。
// ・書き込みは専用のスレッドで順番に行う。ゲームの通信のスレッドは「書いて」と頼んで(キューに積んで)すぐ戻るので、
//   DBが遅くても、つながらなくても、試合は止まらない
// ・MySQLの部品(libmysqlclient)が見つかった時(Linux/Azure。CMakeが PGS_HAVE_MYSQL を付ける)だけ本当に書く。
//   Windows 用のサーバー(管理画面つき)では、何もしない
// ・つなぎ方は auth_socket: パスワードを使わず、サーバーを動かしているLinuxのユーザー(azureuser)で本人確認する
// ・プレイヤーの名前など外から来る文字は、SQLの文に直接つながず、プリペアドステートメントの「?」へ値として渡す(SQLインジェクション対策)
class PlayerDb
{
public:
    explicit PlayerDb(ServerMonitor& monitor) : m_monitor(monitor) {}
    ~PlayerDb() { Stop(); }
    PlayerDb(const PlayerDb&) = delete;
    PlayerDb& operator=(const PlayerDb&) = delete;

    void Start();  // 書く係のスレッドを動かす(MySQLが使えない作りなら、何もしない)
    void Stop();   // 積んである分を書き終えてから止める

    // 入室の記録1件分。ServerMonitor が、名前と、ゲームから届いた入室した人の情報の両方を受け取った時に1回作って OnJoin へ渡す
    struct Join
    {
        uint64_t    sessionKey = 0;  // この入室を見分ける番号(サーバーの中だけ。退室の時に同じ番号で呼ぶ)
        std::string playerUuid;      // PCに保存した番号
        std::string name;            // 名前
        std::string room;            // 合言葉
        std::string privateIp;       // 家や学校の中のアドレス(ゲームが調べて送ってきた)
        std::string globalIp;        // サーバーから見えたアドレス
        std::string netType;         // wired / wifi / unknown
        int         wifiSignal = -1; // Wi-Fiの電波(0〜100%。分からなければ-1)
        std::string gameVersion;     // ゲームのバージョン
    };
    // 入室を書くよう頼む(遊んだ人の表を作るか更新し、入室の表に1行足す)。すぐ戻る
    void OnJoin(const Join& join);
    // 退室を書くよう頼む。ServerMonitor が、つながりが切れた時に呼ぶ。
    // sessionKey は OnJoin で渡した番号、avgPingMs はいた間の ping の平均(ミリ秒。測れていなければ-1)
    void OnLeave(uint64_t sessionKey, int avgPingMs);
    // 試合の決着を書くよう頼む(試合の表に1行と、1人ずつの成績)。GameServer が決着を見つけた時に呼ぶ
    void OnMatch(const MatchResult& result);

private:
    ServerMonitor& m_monitor;  // ログを出す先

    // 書く係のスレッドと、頼まれた仕事の列(m_jobs と m_running は m_mutex で守る)
    std::thread                        m_thread;           // 書く係のスレッド
    std::mutex                         m_mutex;            // 仕事の列を、通信のスレッドと書く係で取り合わないための鍵
    std::condition_variable            m_cv;               // 仕事が積まれた・止める、を書く係に知らせる
    std::deque<std::function<void()>>  m_jobs;             // 頼まれた仕事(積んだ順に1つずつ実行する)
    bool                               m_running = false;  // 書く係が動いているか(false の間は Push しても捨てる)
    void Push(std::function<void()> job);  // 仕事を積む(通信のスレッドから呼ぶ)
    void Loop();                            // 書く係のスレッドの中身

    // ここから下は書く係のスレッドだけが触る
    std::unordered_map<uint64_t, uint64_t> m_sessionRows;  // 入室の番号 → sessionsの表の行の番号(退室の時に、その行を更新する)
    void* m_conn = nullptr;                                  // MySQLへのつながり(MYSQL*。ヘッダにMySQLの型を出さないようvoid*で持つ)
    bool  Connect();                                         // つながっていなければつなぐ
    // プリペアドステートメントを1つ実行する。paramsは「?」の順の値(nulloptはNULL)。insertIdにAUTO_INCREMENTの番号を返す
    bool  Exec(const char* sql, const std::vector<std::optional<std::string>>& params, uint64_t* insertId = nullptr);
    // 値を受け取らない読み出し(集計用)。rowsに1行ずつ、列の文字列(NULLは空)を入れる
    bool  Query(const char* sql, std::vector<std::vector<std::string>>& rows);
    // 管理画面の「DB」のタブに出すまとめを集計して、ServerMonitorへ渡す。
    // 動き出した時・試合を書いた直後・書き込みの後に仕事の無い時間が15秒続いた時・書き込みが無くても10分ごと
    void  RefreshStats();
};

#include "PlayerDb.h"
#include "ServerMonitor.h"
#include <cstring>
#include <memory>
#include <chrono>
#include <cstdlib>

#ifdef PGS_HAVE_MYSQL
#include <mysql/mysql.h>
#include <pwd.h>
#include <unistd.h>
#endif

// 仕事を積んで、書く係を起こす
void PlayerDb::Push(std::function<void()> job)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_running) return;  // 動いていない(Windows 用・止めた後)なら何もしない
        m_jobs.push_back(std::move(job));
    }
    m_cv.notify_one();
}

void PlayerDb::Start()
{
#ifdef PGS_HAVE_MYSQL
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_running) return;
        m_running = true;
    }
    m_thread = std::thread(&PlayerDb::Loop, this);
    m_monitor.Log("入室者の記録: MySQLへ書く係を動かした(DB partygun)");
#else
    m_monitor.Log("入室者の記録: このサーバーはMySQLの部品無しで作ったので、記録しない");
#endif
}

void PlayerDb::Stop()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_running) return;
        m_running = false;
    }
    m_cv.notify_one();
    if (m_thread.joinable()) m_thread.join();
}

void PlayerDb::Loop()
{
    // まとめを作り直すのは、書き込みがあった時だけにする(誰もいなくても15秒ごとに表を全部読み直すと、
    // 記録が増えるほど空回りが重くなるため)。書き込みが無くても、日付の変わり目と「集計時刻」のために10分に1回は作り直す
    constexpr auto kRefreshEvery = std::chrono::seconds(15);    // 書き込みがあった時に、まとめを作り直すまでの待ち
    constexpr auto kRefreshAtLeast = std::chrono::minutes(10);  // 書き込みが無くても、この間隔では作り直す
    bool dirty = false;                                         // 前に作ってから書き込みがあったか
    auto lastRefresh = std::chrono::steady_clock::now();        // 前にまとめを作った時刻
    RefreshStats();  // 動き出してすぐに1回、管理画面のまとめを作る
    for (;;)
    {
        std::function<void()> job;  // 次にする仕事
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            // 仕事が無いまま15秒たったら、必要ならまとめを作り直す(仕事が来るたびに15秒の待ちは数え直しになる)
            const bool woke = m_cv.wait_for(lock, kRefreshEvery, [&] { return !m_jobs.empty() || !m_running; });
            if (!woke)
            {
                lock.unlock();
                const auto now = std::chrono::steady_clock::now();
                if (dirty || now - lastRefresh >= kRefreshAtLeast)
                {
                    RefreshStats();
                    dirty = false;
                    lastRefresh = now;
                }
                continue;
            }
            if (m_jobs.empty()) break;  // 止める時は、積んである分を書き終えてから抜ける
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
        }
        job();
        dirty = true;  // 書いたので、次の待ちが明けたら作り直す
    }
#ifdef PGS_HAVE_MYSQL
    if (m_conn) { mysql_close(static_cast<MYSQL*>(m_conn)); m_conn = nullptr; }
#endif
}

void PlayerDb::OnJoin(const Join& join)
{
    Push([this, join]
        {
            // 遊んだ人の表: 初めてなら行を作り、前にも来ていれば名前と最後に来た時刻を更新して、来た回数を1増やす
            Exec("INSERT INTO players (player_uuid, name, first_seen, last_seen, visit_count) VALUES (?, ?, UTC_TIMESTAMP(), UTC_TIMESTAMP(), 1) "
                 "ON DUPLICATE KEY UPDATE name = VALUES(name), last_seen = UTC_TIMESTAMP(), visit_count = visit_count + 1",
                { join.playerUuid, join.name });
            // 入室の表: 1行足して、その行の番号を覚えておく(退室の時に同じ行を更新する)
            uint64_t row = 0;
            const std::optional<std::string> wifi = (join.wifiSignal >= 0) ? std::optional<std::string>(std::to_string(join.wifiSignal)) : std::nullopt;
            auto orNull = [](const std::string& s) { return s.empty() ? std::optional<std::string>() : std::optional<std::string>(s); };
            if (Exec("INSERT INTO sessions (player_uuid, name, room, joined_at, private_ip, global_ip, net_type, wifi_signal, game_version) "
                     "VALUES (?, ?, ?, UTC_TIMESTAMP(), ?, ?, ?, ?, ?)",
                { join.playerUuid, join.name, join.room, orNull(join.privateIp), orNull(join.globalIp), join.netType, wifi, orNull(join.gameVersion) }, &row))
            {
                m_sessionRows[join.sessionKey] = row;
            }
        });
}

void PlayerDb::OnLeave(uint64_t sessionKey, int avgPingMs)
{
    Push([this, sessionKey, avgPingMs]
        {
            const auto it = m_sessionRows.find(sessionKey);
            if (it == m_sessionRows.end()) return;  // 入室を書けていない(DBにつながらなかった)なら何もしない
            const std::optional<std::string> ping = (avgPingMs >= 0) ? std::optional<std::string>(std::to_string(avgPingMs)) : std::nullopt;
            Exec("UPDATE sessions SET left_at = UTC_TIMESTAMP(), avg_ping_ms = ? WHERE id = ?", { ping, std::to_string(it->second) });
            m_sessionRows.erase(it);
        });
}

void PlayerDb::OnMatch(const MatchResult& result)
{
    Push([this, result]
        {
            // 試合の表に1行 → その番号で、1人ずつの成績を足す
            uint64_t matchId = 0;
            if (!Exec("INSERT INTO matches (room, ended_at, winner, end_reason, duration_sec, gun_count, shield_count) VALUES (?, UTC_TIMESTAMP(), ?, ?, ?, ?, ?)",
                { result.roomCode, std::string(result.winner == 0 ? "gun" : "shield"), result.endReason, std::to_string(result.durationSec),
                  std::to_string(result.gunCount), std::to_string(result.shieldCount) }, &matchId))
            {
                return;
            }
            for (const auto& p : result.players)
            {
                Exec("INSERT INTO match_players (match_id, player_uuid, name, team, kills, shield_breaks, parries, deaths, max_pct) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                    { std::to_string(matchId), p.playerUuid.empty() ? std::optional<std::string>() : std::optional<std::string>(p.playerUuid), p.name,
                      std::string(p.team == 0 ? "gun" : "shield"), std::to_string(p.kills), std::to_string(p.shieldBreaks), std::to_string(p.parries),
                      std::to_string(p.deaths), std::to_string(p.maxPct) });
            }
            RefreshStats();  // 試合が増えたので、管理画面のまとめもすぐ作り直す
        });
}

#ifdef PGS_HAVE_MYSQL

bool PlayerDb::Connect()
{
    MYSQL* conn = static_cast<MYSQL*>(m_conn);
    if (conn != nullptr && mysql_ping(conn) == 0) return true;  // つながっている
    if (conn != nullptr) { mysql_close(conn); m_conn = nullptr; }

    conn = mysql_init(nullptr);
    if (conn == nullptr) return false;
    // ユーザー名は、このサーバーを動かしているLinuxのユーザー(auth_socketで、パスワード無しで本人確認される)
    const passwd* pw = getpwuid(getuid());
    const char* user = (pw != nullptr) ? pw->pw_name : "azureuser";
    // ホストに"localhost"を渡すと、ネットワークではなくVMの中のソケット(/var/run/mysqld/mysqld.sock)でつなぐ
    if (mysql_real_connect(conn, "localhost", user, nullptr, "partygun", 0, nullptr, 0) == nullptr)
    {
        m_monitor.Log(std::string("入室者の記録: MySQLにつなげなかった: ") + mysql_error(conn));
        mysql_close(conn);
        return false;
    }
    mysql_set_character_set(conn, "utf8mb4");  // 日本語の名前を、そのまま入れる
    m_conn = conn;
    return true;
}

bool PlayerDb::Exec(const char* sql, const std::vector<std::optional<std::string>>& params, uint64_t* insertId)
{
    if (!Connect()) return false;
    MYSQL* conn = static_cast<MYSQL*>(m_conn);
    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (stmt == nullptr) return false;
    bool ok = false;
    if (mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(strlen(sql))) == 0)
    {
        // 「?」に渡す値。どれも文字列として渡し、数の列にはMySQLが数に直して入れる
        std::vector<MYSQL_BIND> binds(params.size());
        std::vector<unsigned long> lengths(params.size());
        std::unique_ptr<bool[]> nullFlags(new bool[params.size() + 1]);  // 値がNULLか(MYSQL_BINDのis_nullが指す先)
        for (size_t i = 0; i < params.size(); i++)
        {
            memset(&binds[i], 0, sizeof(MYSQL_BIND));
            binds[i].buffer_type = MYSQL_TYPE_STRING;
            nullFlags[i] = !params[i].has_value();
            binds[i].is_null = &nullFlags[i];
            if (params[i])
            {
                binds[i].buffer = const_cast<char*>(params[i]->data());
                lengths[i] = static_cast<unsigned long>(params[i]->size());
                binds[i].buffer_length = lengths[i];
                binds[i].length = &lengths[i];
            }
        }
        if ((params.empty() || mysql_stmt_bind_param(stmt, binds.data()) == 0) && mysql_stmt_execute(stmt) == 0)
        {
            ok = true;
            if (insertId) *insertId = mysql_stmt_insert_id(stmt);
        }
    }
    if (!ok) m_monitor.Log(std::string("入室者の記録: 書き込みに失敗: ") + mysql_stmt_error(stmt));
    mysql_stmt_close(stmt);
    return ok;
}

bool PlayerDb::Query(const char* sql, std::vector<std::vector<std::string>>& rows)
{
    rows.clear();
    if (!Connect()) return false;
    MYSQL* conn = static_cast<MYSQL*>(m_conn);
    if (mysql_query(conn, sql) != 0)
    {
        m_monitor.Log(std::string("入室者の記録: 読み出しに失敗: ") + mysql_error(conn));
        return false;
    }
    MYSQL_RES* res = mysql_store_result(conn);
    if (res == nullptr) return false;
    const unsigned int cols = mysql_num_fields(res);  // 列の数
    while (MYSQL_ROW row = mysql_fetch_row(res))
    {
        const unsigned long* lens = mysql_fetch_lengths(res);
        std::vector<std::string> r(cols);
        for (unsigned int c = 0; c < cols; c++) if (row[c]) r[c].assign(row[c], lens[c]);
        rows.push_back(std::move(r));
    }
    mysql_free_result(res);
    return true;
}

void PlayerDb::RefreshStats()
{
    // 管理画面の「DB」のタブに出すまとめ。時刻はUTCで入っているので、日本時間(+9時間)に直して出す
    DbStats st;
    std::vector<std::vector<std::string>> rows;
    auto toInt = [](const std::string& s) { return s.empty() ? 0 : std::atoi(s.c_str()); };
    if (!Query("SELECT DATE_FORMAT(UTC_TIMESTAMP() + INTERVAL 9 HOUR, '%m/%d %H:%i:%s'), "
               "(SELECT COUNT(*) FROM players), (SELECT COUNT(*) FROM sessions), (SELECT COUNT(*) FROM matches), "
               "(SELECT COUNT(*) FROM matches WHERE winner = 'gun'), (SELECT COUNT(*) FROM matches WHERE winner = 'shield'), "
               "(SELECT COUNT(*) FROM matches WHERE end_reason = 'capture'), (SELECT COUNT(*) FROM matches WHERE end_reason = 'timeout')", rows) || rows.empty())
    {
        st.error = "MySQLから読めなかった";
        m_monitor.SetDbStats(std::move(st));
        return;
    }
    st.available = true;
    st.updatedAt = rows[0][0];
    st.players = toInt(rows[0][1]); st.sessions = toInt(rows[0][2]); st.matches = toInt(rows[0][3]);
    st.gunWins = toInt(rows[0][4]); st.shieldWins = toInt(rows[0][5]);
    st.captureEnds = toInt(rows[0][6]); st.timeoutEnds = toInt(rows[0][7]);

    // 日ごとの試合の数(直近14日。試合の無い日も0として並べる。WITH RECURSIVEで0〜13の数を作る)
    // 日ごとに「ended_at を日本時間に直した日付」で比べると索引(idx_matches_ended)が使えず、14回とも表を全部読むことになる。
    // そこで14日分の始まりの時刻(UTC)で ended_at をそのまま絞り、1回だけ読んで日ごとに数える
    if (Query("WITH RECURSIVE d(n) AS (SELECT 0 UNION ALL SELECT n + 1 FROM d WHERE n < 13), "
              "c AS (SELECT DATE(ended_at + INTERVAL 9 HOUR) AS day, COUNT(*) AS cnt FROM matches "
              "      WHERE ended_at >= TIMESTAMP(DATE(UTC_TIMESTAMP() + INTERVAL 9 HOUR) - INTERVAL 13 DAY) - INTERVAL 9 HOUR GROUP BY day) "
              "SELECT DATE_FORMAT(DATE(UTC_TIMESTAMP() + INTERVAL 9 HOUR) - INTERVAL (13 - n) DAY, '%m/%d'), IFNULL(c.cnt, 0) "
              "FROM d LEFT JOIN c ON c.day = DATE(UTC_TIMESTAMP() + INTERVAL 9 HOUR) - INTERVAL (13 - d.n) DAY ORDER BY d.n", rows))
    {
        for (const auto& r : rows) st.perDay.emplace_back(r[0], toInt(r[1]));
    }
    // ランキング(名前ごと。撃破の多い順、同じならパリィの多い順)
    if (Query("SELECT p.name, COUNT(*), SUM(p.team = m.winner), SUM(p.kills), SUM(p.parries), SUM(p.deaths) "
              "FROM match_players p JOIN matches m ON m.id = p.match_id GROUP BY p.name "
              "ORDER BY SUM(p.kills) DESC, SUM(p.parries) DESC LIMIT 10", rows))
    {
        for (const auto& r : rows)
        {
            DbStats::Rank k; k.name = r[0]; k.matches = toInt(r[1]); k.wins = toInt(r[2]); k.kills = toInt(r[3]); k.parries = toInt(r[4]); k.deaths = toInt(r[5]);
            st.ranking.push_back(std::move(k));
        }
    }
    // 最近の入室(出ていない人は「(いる)」)
    if (Query("SELECT name, DATE_FORMAT(joined_at + INTERVAL 9 HOUR, '%m/%d %H:%i'), "
              "IFNULL(DATE_FORMAT(left_at + INTERVAL 9 HOUR, '%H:%i'), ''), IFNULL(private_ip, ''), IFNULL(global_ip, ''), "
              "IFNULL(net_type, ''), IFNULL(avg_ping_ms, -1) FROM sessions ORDER BY id DESC LIMIT 15", rows))
    {
        for (const auto& r : rows)
        {
            DbStats::Session s; s.name = r[0]; s.joined = r[1]; s.left = r[2]; s.privateIp = r[3]; s.globalIp = r[4]; s.net = r[5]; s.ping = toInt(r[6]);
            if (r[6] == "-1") s.ping = -1;
            st.recentSessions.push_back(std::move(s));
        }
    }
    // 最近の試合
    if (Query("SELECT DATE_FORMAT(ended_at + INTERVAL 9 HOUR, '%m/%d %H:%i'), winner, end_reason, duration_sec, gun_count, shield_count "
              "FROM matches ORDER BY ended_at DESC LIMIT 10", rows))
    {
        for (const auto& r : rows)
        {
            DbStats::Match m; m.ended = r[0]; m.winner = r[1]; m.reason = r[2]; m.sec = toInt(r[3]); m.gun = toInt(r[4]); m.shield = toInt(r[5]);
            st.recentMatches.push_back(std::move(m));
        }
    }
    m_monitor.SetDbStats(std::move(st));
}

#else  // MySQLの部品無し(Windows 用のサーバー): 何もしない

bool PlayerDb::Connect() { return false; }
bool PlayerDb::Exec(const char*, const std::vector<std::optional<std::string>>&, uint64_t*) { return false; }
bool PlayerDb::Query(const char*, std::vector<std::vector<std::string>>&) { return false; }
void PlayerDb::RefreshStats() {}

#endif

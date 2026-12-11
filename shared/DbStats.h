#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

// VM の MySQL に貯めた記録のまとめ。サーバーの管理画面の「DB」タブと、ゲームのロビーの「戦績」で同じ物を使う。
// 作るのは Azure のサーバー(PlayerDb が MySQL を集計する)。手元のサーバーは、Azure のサーバーから受け取って持つ。
// 送る時は WriteDbStats で並べ、受け取った側は ReadDbStats で戻す
// (数はメモリの中のバイトのまま。どちらもリトルエンディアンの PC なので並びは同じ。文字列は長さ2バイト+中身)
struct DbStats
{
    bool        available = false;  // 集計できたか(MySQLを使わないサーバー・つながらない時はfalse)
    std::string updatedAt;          // 集計した時刻(日本時間)
    std::string error;              // 集計できなかった理由
    int players = 0, sessions = 0, matches = 0;  // 遊んだ人・入室・試合の数
    int gunWins = 0, shieldWins = 0;              // 陣営ごとの勝ち数
    int captureEnds = 0, timeoutEnds = 0;         // 終わり方ごとの数(拠点制圧・時間切れ)
    std::vector<std::pair<std::string, int>> perDay;  // 日ごとの試合の数(直近14日。「11/20」と数)
    struct Rank { std::string name; int matches = 0, wins = 0, kills = 0, parries = 0, deaths = 0; };
    std::vector<Rank> ranking;      // 撃破の多い順(10人)
    struct Session { std::string name, joined, left, privateIp, globalIp, net; int ping = -1; };
    std::vector<Session> recentSessions;  // 最近の入室(15件)。アドレスが入っているので、管理画面にだけ送る(ゲームには送らない)
    struct Match { std::string ended, winner, reason; int sec = 0, gun = 0, shield = 0; };
    std::vector<Match> recentMatches;     // 最近の試合(10件)
};

// まとめを送る時のパケットの頭(2つの目印)。大きさが毎回違うので、受け取った側は目印で見分ける。
// 0x7F(文字ではない値)を混ぜて、合言葉(英数字)から始まる他のパケットと取り違えないようにしている
constexpr int DB_STATS_MAGIC = 0x7F534244;   // "DBS" + 0x7F
constexpr int DB_STATS_MAGIC2 = 0x7F4D5553;  // "SUM" + 0x7F

namespace DbStatsWire
{
    // 数1つを、そのままのバイトで足す
    template <class T> void Put(std::vector<uint8_t>& out, const T& v)
    {
        const auto* p = reinterpret_cast<const uint8_t*>(&v);
        out.insert(out.end(), p, p + sizeof(T));
    }
    // 文字列を、長さ2バイト+中身で足す
    inline void PutStr(std::vector<uint8_t>& out, const std::string& s)
    {
        const uint16_t n = static_cast<uint16_t>(s.size() < 0xFFFF ? s.size() : 0xFFFF);
        Put(out, n);
        out.insert(out.end(), s.begin(), s.begin() + n);
    }

    // 読む係(足りなくなったら ok を false にして、以降は空の値を返す)
    struct Reader
    {
        const uint8_t* data;  // 読む中身
        size_t size;          // 中身の大きさ
        size_t pos;           // 次に読む場所
        bool ok = true;       // ここまで読めたか
        bool Need(size_t n) { if (!ok || pos + n > size) { ok = false; return false; } return true; }
        template <class T> T Get()
        {
            T v{};
            if (!Need(sizeof(T))) return v;
            memcpy(&v, data + pos, sizeof(T));
            pos += sizeof(T);
            return v;
        }
        std::string GetStr()
        {
            const uint16_t n = Get<uint16_t>();
            if (!Need(n)) return std::string();
            std::string s(reinterpret_cast<const char*>(data + pos), n);
            pos += n;
            return s;
        }
    };
}

// まとめを out の後ろに並べる。withSessions=false なら最近の入室(アドレス入り)を入れない(ゲームへ送る時)
inline void WriteDbStats(std::vector<uint8_t>& out, const DbStats& d, bool withSessions = true)
{
    using namespace DbStatsWire;
    Put(out, static_cast<uint8_t>(d.available ? 1 : 0));
    PutStr(out, d.updatedAt);
    PutStr(out, d.error);
    Put(out, d.players); Put(out, d.sessions); Put(out, d.matches);
    Put(out, d.gunWins); Put(out, d.shieldWins); Put(out, d.captureEnds); Put(out, d.timeoutEnds);
    Put(out, static_cast<uint16_t>(d.perDay.size()));
    for (const auto& [day, n] : d.perDay) { PutStr(out, day); Put(out, n); }
    Put(out, static_cast<uint16_t>(d.ranking.size()));
    for (const auto& r : d.ranking) { PutStr(out, r.name); Put(out, r.matches); Put(out, r.wins); Put(out, r.kills); Put(out, r.parries); Put(out, r.deaths); }
    Put(out, static_cast<uint16_t>(withSessions ? d.recentSessions.size() : 0));
    if (withSessions)
    {
        for (const auto& s : d.recentSessions) { PutStr(out, s.name); PutStr(out, s.joined); PutStr(out, s.left); PutStr(out, s.privateIp); PutStr(out, s.globalIp); PutStr(out, s.net); Put(out, s.ping); }
    }
    Put(out, static_cast<uint16_t>(d.recentMatches.size()));
    for (const auto& m : d.recentMatches) { PutStr(out, m.ended); PutStr(out, m.winner); PutStr(out, m.reason); Put(out, m.sec); Put(out, m.gun); Put(out, m.shield); }
}

// data の pos から WriteDbStats で並べた物を読む。読み切れたら true で、pos は読んだ後ろへ進む
inline bool ReadDbStats(const uint8_t* data, size_t size, size_t& pos, DbStats& d)
{
    DbStatsWire::Reader rd{ data, size, pos };
    d = DbStats{};
    d.available = rd.Get<uint8_t>() != 0;
    d.updatedAt = rd.GetStr();
    d.error = rd.GetStr();
    d.players = rd.Get<int>(); d.sessions = rd.Get<int>(); d.matches = rd.Get<int>();
    d.gunWins = rd.Get<int>(); d.shieldWins = rd.Get<int>(); d.captureEnds = rd.Get<int>(); d.timeoutEnds = rd.Get<int>();
    const int days = rd.Get<uint16_t>();  // 日ごとの数の件数
    for (int i = 0; i < days && rd.ok; i++) { std::string day = rd.GetStr(); const int n = rd.Get<int>(); d.perDay.emplace_back(std::move(day), n); }
    const int ranks = rd.Get<uint16_t>();  // ランキングの人数
    for (int i = 0; i < ranks && rd.ok; i++)
    {
        DbStats::Rank r; r.name = rd.GetStr(); r.matches = rd.Get<int>(); r.wins = rd.Get<int>(); r.kills = rd.Get<int>(); r.parries = rd.Get<int>(); r.deaths = rd.Get<int>();
        d.ranking.push_back(std::move(r));
    }
    const int sessions = rd.Get<uint16_t>();  // 最近の入室の件数
    for (int i = 0; i < sessions && rd.ok; i++)
    {
        DbStats::Session x; x.name = rd.GetStr(); x.joined = rd.GetStr(); x.left = rd.GetStr(); x.privateIp = rd.GetStr(); x.globalIp = rd.GetStr(); x.net = rd.GetStr(); x.ping = rd.Get<int>();
        d.recentSessions.push_back(std::move(x));
    }
    const int matches = rd.Get<uint16_t>();  // 最近の試合の件数
    for (int i = 0; i < matches && rd.ok; i++)
    {
        DbStats::Match m; m.ended = rd.GetStr(); m.winner = rd.GetStr(); m.reason = rd.GetStr(); m.sec = rd.Get<int>(); m.gun = rd.Get<int>(); m.shield = rd.Get<int>();
        d.recentMatches.push_back(std::move(m));
    }
    if (!rd.ok) return false;
    pos = rd.pos;
    return true;
}

// まとめを送るパケットを作る(頭に2つの目印)
inline std::vector<uint8_t> BuildDbStatsPacket(const DbStats& d, bool withSessions)
{
    std::vector<uint8_t> out;
    DbStatsWire::Put(out, DB_STATS_MAGIC);
    DbStatsWire::Put(out, DB_STATS_MAGIC2);
    WriteDbStats(out, d, withSessions);
    return out;
}

// 受け取ったパケットが、まとめのパケットか(頭の2つの目印で見分ける)
inline bool IsDbStatsPacket(const uint8_t* data, size_t size)
{
    if (size < sizeof(int) * 2) return false;
    int m1 = 0, m2 = 0;  // 頭の2つの目印
    memcpy(&m1, data, sizeof(int));
    memcpy(&m2, data + sizeof(int), sizeof(int));
    return m1 == DB_STATS_MAGIC && m2 == DB_STATS_MAGIC2;
}

// まとめのパケットを読む(目印が違う・壊れている時は false)
inline bool ParseDbStatsPacket(const uint8_t* data, size_t size, DbStats& d)
{
    if (!IsDbStatsPacket(data, size)) return false;
    size_t pos = sizeof(int) * 2;  // 目印の後ろから読む
    return ReadDbStats(data, size, pos, d);
}

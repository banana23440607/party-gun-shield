// 計測の記録(発表資料に貼る実測データを取るため。docs\measurements)。GameServer の関数のうち、計測の分だけをこのファイルに置く。
// 起動の指定 --measure-csv FILE の時だけ、1秒に1行ずつ「人数・CPU・周回の処理時間・メモリ・通信量(種類ごと)」をCSVへ書く。
// 管理画面にも同じ値は出ているが、画面は今の値しか見えず、ログの1行は10秒ごとで種類ごとの内訳が試合の終わりにしか出ない。
// 人数を変えて何回も測り、表やグラフにするため、機械で読める形で毎秒残す
#include "GameServer.h"
#include <algorithm>
#ifdef _WIN32
#include <share.h>  // _SH_DENYNO(書いている間もほかから読める)
#endif

namespace
{
// CSVの列の名前に使う、パケットの種類の英字の名前(PacketKind の並びと同じ順)
constexpr const char* kKindIds[] = {
    "State", "Fire", "ShieldHit", "Knock", "Parry", "Kill", "ShieldBreak", "Rules",
    "Disconnect", "Ping", "Pong", "Profile", "Rejected", "Unknown", "Lost", "LostDown",
};
static_assert(sizeof(kKindIds) / sizeof(kKindIds[0]) == static_cast<size_t>(PacketKind::Count), "PacketKind を足したら、ここにも名前を足す");

constexpr double kIpUdpHeader = 28.0;  // IPv4(20バイト)+UDP(8バイト)の見出し。ENetの数には入っていないので、通数から足す(DescribeWire と同じ)
}

// 計測のCSVを開いて見出しの行を書き、差を取る元になる今の合計を覚える。開けなければ false
bool GameServer::OpenMeasureCsv(const std::string& path)
{
#ifdef _WIN32
    // fopen_s で開くと、書いている間はほかのプロセスから読めない。計測の台本が途中の行を読む(試合が始まったかを見る)ので、読むのは許す
    m_measure.file = _fsopen(path.c_str(), "w", _SH_DENYNO);
#else
    m_measure.file = fopen(path.c_str(), "w");
#endif
    if (m_measure.file == nullptr) return false;

    // 見出しの行。_B はバイト/秒、_pk は通/秒。wire_ は実際のUDP(圧縮後・IP/UDPの見出し28バイト込み)、
    // app_ はゲームの中身(圧縮前・見出し無し)。in_<種類> はサーバーが受け取った物の種類ごとの内訳
    fprintf(m_measure.file, "t_s,players,in_match,cpu_pct,loop_ms_avg,loop_ms_max,loops,mem_mb,private_mb,"
        "wire_out_B,wire_out_pk,wire_in_B,wire_in_pk,app_in_B,app_out_B,app_out_pk,bundle_B,bundle_pk");
    for (const char* id : kKindIds) fprintf(m_measure.file, ",in_%s_pk,in_%s_B", id, id);
    fprintf(m_measure.file, "\n");
    fflush(m_measure.file);
    m_measure.wire = ReadWireTotals();
    m_measure.traffic = m_monitor.GetTrafficTotals();
    return true;
}

// 前の行からの合計の差を秒で割って、1秒あたりの値を1行書く。OnEverySecond が1秒ごとに呼ぶ。
// now は時刻(秒)、cpuPercent は CPU の使用率(%)、memUsed・memPrivate はメモリ(バイト)
void GameServer::WriteMeasureRow(double now, const RunClock& clock, float cpuPercent, uint64_t memUsed, uint64_t memPrivate)
{
    const double sec = std::max(now - clock.lastLoadAt, 0.001);  // 前の行からの秒(ふつう約1秒)
    const WireTotals wire = ReadWireTotals();
    const ServerMonitor::TrafficTotals traffic = m_monitor.GetTrafficTotals();

    // 人数(合言葉の合った接続)と、試合中の部屋があるか
    size_t players = 0;
    bool inMatch = false;
    for (const auto& [code, roomPtr] : m_rooms)
    {
        players += roomPtr->peers.size();
        inMatch = inMatch || roomPtr->refereeMatch;
    }

    // ENetの合計は32ビットなので、差を32ビットで取る(あふれて0に戻っても正しい)
    const uint32_t outPk = wire.sentPackets - m_measure.wire.sentPackets;
    const uint32_t inPk = wire.receivedPackets - m_measure.wire.receivedPackets;
    const double wireOut = static_cast<double>(wire.sent - m_measure.wire.sent) + kIpUdpHeader * outPk;
    const double wireIn = static_cast<double>(wire.received - m_measure.wire.received) + kIpUdpHeader * inPk;
    const double loopAvg = clock.loopCount > 0 ? clock.loopMsSum / clock.loopCount : 0.0;
    constexpr double kMB = 1024.0 * 1024.0;

    FILE* f = m_measure.file;
    fprintf(f, "%.1f,%zu,%d,%.1f,%.4f,%.3f,%d,%.1f,%.1f,", now, players, inMatch ? 1 : 0, cpuPercent, loopAvg, clock.loopMsMax, clock.loopCount,
        memUsed / kMB, memPrivate / kMB);
    fprintf(f, "%.0f,%.1f,%.0f,%.1f,%.0f,%.0f,%.1f,%.0f,%.1f", wireOut / sec, outPk / sec, wireIn / sec, inPk / sec,
        static_cast<double>(traffic.inBytes - m_measure.traffic.inBytes) / sec,
        static_cast<double>(traffic.outBytes - m_measure.traffic.outBytes) / sec,
        static_cast<double>(traffic.outPackets - m_measure.traffic.outPackets) / sec,
        static_cast<double>(m_measure.bundleBytes - m_measure.prevBundleBytes) / sec,
        static_cast<double>(m_measure.bundlePackets - m_measure.prevBundlePackets) / sec);
    for (size_t k = 0; k < static_cast<size_t>(PacketKind::Count); k++)
    {
        fprintf(f, ",%.1f,%.0f", static_cast<double>(traffic.count[k] - m_measure.traffic.count[k]) / sec,
            static_cast<double>(traffic.bytes[k] - m_measure.traffic.bytes[k]) / sec);
    }
    fprintf(f, "\n");
    fflush(f);  // 計測の台本はサーバーを外から止めるので、毎行書き出しておく

    m_measure.wire = wire;
    m_measure.traffic = traffic;
    m_measure.prevBundleBytes = m_measure.bundleBytes;
    m_measure.prevBundlePackets = m_measure.bundlePackets;
}

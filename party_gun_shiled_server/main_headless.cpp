// 画面の無いサーバーの入口(AzureのLinuxで常駐させるため)。
// Windowsの管理画面(ServerWindow)の代わりに、ログを標準出力へ出す(systemdのjournalに残る)。
// 止める時はSIGTERM(systemctl stop)・SIGINT(Ctrl+C)で、通信のスレッドを止めてから終わる。
//
// 起動オプション:
//   --room CODE  合言葉を決める(省略すると起動のたびにランダム。常駐させる時は決めておくと伝えやすい)
//   --upload     (使わない。試合結果はVMのMySQLへまとめたので、Azure SQLへは送らない。渡されたらログに出すだけ)
//   --no-referee 試合中の判定をサーバーでしない(前の方式。新旧を比べる計測用)
//   --no-compress 通信を圧縮しない(圧縮の効き目を比べて測る時。ゲームも --no-compress で合わせる)
//   --port N     決まりの12346以外のポートで待ち受ける(1台のVMで部屋の数だけサーバーを並べる時。LAN探索には答えない)
//   --rooms N    1つのサーバーで部屋をN個まで持つ(2以上の時)。知らない合言葉で入ってきたら、その合言葉の部屋を作る
//   --rewind-scale X  審判の巻き戻しの効き(0〜1。1で、撃った人に見えていた位置まで全部戻す。0で戻さない。計測で比べる時)
//   --measure-csv FILE  1秒に1行、人数・CPU・周回の処理時間・メモリ・通信量をCSVへ書く(発表資料の実測データ用)
#include "GameServer.h"
#include "ServerMonitor.h"
#include <atomic>
#include <cstdlib>  // atof(起動オプションの数字)
#include <chrono>
#include <csignal>
#include <string>
#include <thread>

namespace
{
    std::atomic<bool> g_running{ true };  // falseになったら止める(シグナルの受け口が書き、main と通信のスレッドが読む)
    void OnSignal(int) { g_running = false; }  // SIGINT・SIGTERM を受けた時に呼ばれる。止める印を立てるだけ
}

int main(int argc, char** argv)
{
    std::signal(SIGINT, OnSignal);
    std::signal(SIGTERM, OnSignal);

    ServerMonitor monitor;
    monitor.SetEchoToStdout(true);
    GameServer server(monitor);

    for (int i = 1; i < argc; i++)
    {
        const std::string arg = argv[i];
        if (arg == "--room" && i + 1 < argc) server.SetRoomCodeOverride(argv[++i]);
        else if (arg == "--rooms" && i + 1 < argc) server.SetMaxRooms(std::atoi(argv[++i]));  // 部屋の数の上限(2以上で、合言葉ごとに部屋を作る)
        else if (arg == "--port" && i + 1 < argc)
        {
            // 決まりの12346以外のポートで待ち受ける(1台のVMで部屋の数だけサーバーを並べる時)。範囲の外の数は無視する
            const int port = std::atoi(argv[++i]);  // 指定されたポート
            if (port > 0 && port <= 65535) server.SetGamePort(port);
        }
        else if (arg == "--upload") monitor.Log("--upload は使わなくなった(試合結果はVMのMySQLだけに残す)");
        else if (arg == "--no-compress") server.SetCompress(false);  // 通信を圧縮しない(圧縮の効き目を比べて測る時)
        else if (arg == "--no-referee") server.SetRefereeEnabled(false);  // 前の方式(当てた側が判定)で動かす。計測で比べる時だけ
        else if (arg == "--rewind-scale" && i + 1 < argc) server.SetRewindScale(static_cast<float>(std::atof(argv[++i])));  // 巻き戻しの効き(0〜1。範囲の外は審判が0〜1に抑える)
        else if (arg == "--measure-csv" && i + 1 < argc)
        {
            // 1秒に1行、人数・CPU・周回の処理時間・メモリ・通信量をCSVへ書く(発表資料の実測データ用)
            const char* path = argv[++i];
            if (!server.OpenMeasureCsv(path)) monitor.Log(std::string("計測の記録を開けなかった: ") + path);
        }
    }

    if (!server.Init())
    {
        monitor.Log("サーバーを起動できなかった(上のログを確認)");
        return 1;
    }

    std::thread network([&]() { server.Run(g_running); });
    while (g_running.load())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    network.join();
    server.Dispose();
    monitor.Log("サーバーを止めた");
    return 0;
}

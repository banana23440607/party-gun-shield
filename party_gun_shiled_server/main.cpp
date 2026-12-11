// Windows 用のサーバー(管理画面つき)の入口。Linux 用の入口は main_headless.cpp。
// 起動オプションを読み、古いサーバーを止め、通信のスレッドで GameServer を、このスレッドで管理画面(ServerWindow)を動かす。
// 起動オプション:
//   --room CODE  合言葉を決める(ランチャーのデモ起動で、クライアントと同じ合言葉にするため)
//   --port N     決まりの12346以外のポートで待ち受ける(1台のPCで部屋の数だけサーバーを並べる時。古いサーバーを止めない)
//   --rooms N    1つのサーバーで部屋をN個まで持つ(2以上の時。知らない合言葉で入ってきたら、その合言葉の部屋を作る)
//   --no-referee 試合中の判定をサーバーでせず、前の方式で動かす(新旧を比べる計測用)
//   --no-compress 通信を圧縮しない(圧縮の効き目を比べて測る時)
//   --rewind-scale X  審判の巻き戻しの効き(0〜1。計測用)
//   --log-file FILE   ログをファイルにも書く
//   --measure-csv FILE  1秒に1行、計測の値をCSVへ書く
//   --watch HOST[:PORT]  自分ではサーバーを動かさず、離れたサーバー(Azure)の様子を管理画面で見るだけにする
//   --open-details / --open-losses / --open-memory / --open-db  起動した時に開いておく管理画面のタブ
#include "GameServer.h"
#include "ServerMonitor.h"
#include "ServerWindow.h"
#include "RemoteWatcher.h"  // --watch で離れたサーバーを見る・Azure から DB のまとめを取ってくる
#include <windows.h>
#include <iphlpapi.h>  // GetExtendedUdpTable(ポートの持ち主を調べる)
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")  // timeBeginPeriod
#pragma comment(lib, "iphlpapi.lib")
#include <algorithm>
#include <atomic>
#include <cstdlib>  // atof(起動オプションの数字)
#include <string>
#include <thread>
#include <vector>

// 指定した UDP のポートを持っているプロセスの PID を、重ならないよう集めて返す(IPv4 だけ。ENet も LAN探索も IPv4 で待ち受ける)。
// 表を取れなかった時は空を返す
std::vector<DWORD> FindUdpPortOwners(const std::vector<int>& ports)
{
    // 表の大きさは毎回変わるので、足りないと言われたら言われた大きさで取り直す(5回まで。最初は大きさ0で聞く)
    std::vector<unsigned char> buffer;
    DWORD size = 0;
    DWORD result = ERROR_INSUFFICIENT_BUFFER;
    for (int tries = 0; tries < 5 && result == ERROR_INSUFFICIENT_BUFFER; tries++)
    {
        buffer.resize(size);
        result = GetExtendedUdpTable(buffer.empty() ? nullptr : buffer.data(), &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0);
    }
    std::vector<DWORD> owners;
    if (result != NO_ERROR) return owners;

    const auto* table = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(buffer.data());
    for (DWORD i = 0; i < table->dwNumEntries; i++)
    {
        const MIB_UDPROW_OWNER_PID& row = table->table[i];
        const int port = ntohs(static_cast<u_short>(row.dwLocalPort));  // ネットワークの並びで入っている
        if (std::find(ports.begin(), ports.end(), port) == ports.end()) continue;
        if (std::find(owners.begin(), owners.end(), row.dwOwningPid) == owners.end()) owners.push_back(row.dwOwningPid);
    }
    return owners;
}

// そのプロセスがこのサーバーの exe か(exe のファイル名を、大文字・小文字を区別せずに比べる)。
// ポートの持ち主が別のアプリなら止めないために使う
bool IsServerProcess(HANDLE process)
{
    wchar_t path[MAX_PATH]{};
    DWORD length = MAX_PATH;
    if (!QueryFullProcessImageNameW(process, 0, path, &length)) return false;
    const wchar_t* name = wcsrchr(path, L'\\');
    return _wcsicmp(name ? name + 1 : path, L"party_gun_shiled_server.exe") == 0;
}

// 決まりのポート(ゲーム用 GAME_PORT と LAN探索の PORT)を持っている古いサーバーだけを終了させる。終了させた数を返す
// (前回のサーバーが終了しきれずポートを掴んだままになるのを防ぐ)。
// exe の名前だけで選ぶと、別のポートで並べた部屋のサーバーや、確かめ用の 12999 のサーバーまで止まってしまうので、
// ポートの持ち主のうち、このサーバーの exe だけを止める
int KillOldInstances()
{
    int killed = 0;
    const DWORD currentPID = GetCurrentProcessId();
    for (const DWORD pid : FindUdpPortOwners({ GAME_PORT, PORT }))
    {
        if (pid == currentPID || pid == 0) continue;
        HANDLE process = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process) continue;
        if (IsServerProcess(process) && TerminateProcess(process, 0)) killed++;
        CloseHandle(process);
    }
    return killed;
}

// 起動した時に開いておく管理画面のタブ
// 「--open-details」: 「詳しく」タブを開いた状態で起動する(発表でパケットの記録をすぐ見せるため。見るだけの時も使える)
// 「--open-losses」: さらに下の「ロス」タブも開く。「--open-memory」: 下の「メモリ」タブを開く。「--open-db」: 「DB」タブ
// (下のタブは「詳しく」の中にあるので、どれを指定しても「詳しく」も開く)
struct OpenTabs
{
    bool details = false; // 「詳しく」タブを開くか
    bool losses = false;  // 「ロス」タブを開くか
    bool memory = false;  // 「メモリ」タブを開くか
    bool db = false;      // 「DB」タブを開くか
};

// 起動オプションから、開いておくタブを読む
OpenTabs ReadOpenTabs(int argc, char** argv)
{
    OpenTabs tabs;
    for (int i = 1; i < argc; i++)
    {
        if (std::string(argv[i]) == "--open-details") tabs.details = true;
        if (std::string(argv[i]) == "--open-losses") tabs.details = tabs.losses = true;
        if (std::string(argv[i]) == "--open-memory") tabs.details = tabs.memory = true;
        if (std::string(argv[i]) == "--open-db") tabs.details = tabs.db = true;
    }
    return tabs;
}

// 管理画面を作る。作れなければ知らせを出して false を返す
bool CreateServerWindow(ServerWindow& window, const OpenTabs& tabs)
{
    if (tabs.details) window.OpenDetailsOnStart(tabs.losses, tabs.memory, tabs.db);
    if (!window.Create())
    {
        MessageBoxW(nullptr, L"管理画面を作れませんでした(DirectX 11が使えない可能性)", L"PARTY GUN SHIELD サーバー", MB_ICONERROR);
        return false;
    }
    return true;
}

// 「--watch HOST[:PORT]」の時: 自分ではサーバーを動かさず、離れたサーバー(Azure)の管理画面の中身を見るだけにする。
// 画面の無いLinuxのサーバーの様子を、いつもの管理画面で見るため。他のサーバーは止めない(手元で別に動いていてもよい)。
// ウィンドウを閉じるまで戻らない。返り値は終了コード(管理画面を作れなければ1)
int RunWatchOnly(ServerMonitor& monitor, const char* target, const OpenTabs& tabs)
{
    RemoteWatcher watcher(monitor, target);
    monitor.SetWatchState(target, "準備中…");
    ServerWindow window(monitor);
    if (!CreateServerWindow(window, tabs)) return 1;
    std::atomic<bool> running{ true };  // ウィンドウを閉じたらfalseにして、見る係を止める
    std::thread network([&]() { watcher.Run(running); });
    window.Run();
    running = false;
    network.join();
    window.Destroy();
    return 0;
}

// 「--port N」: 決まりの12346以外のポートで待ち受ける(1台のPCで部屋の数だけサーバーを並べる時)。
// 古いサーバーを止めるかを決めるのに要るので、ほかのオプションより先に読む。範囲(1〜65535)の外なら決まりのポートにする
int ReadGamePort(int argc, char** argv)
{
    int gamePort = GAME_PORT;  // 待ち受けるポート
    for (int i = 1; i + 1 < argc; i++)
    {
        if (std::string(argv[i]) == "--port") gamePort = std::atoi(argv[i + 1]);
    }
    if (gamePort <= 0 || gamePort > 65535) gamePort = GAME_PORT;
    return gamePort;
}

// サーバーの起動オプションを GameServer に当てはめる(オプションの意味はファイルの頭の一覧)。
// --port・--watch・--open-… はほかの所で読むので、ここでは見ない
void ApplyServerOptions(GameServer& server, ServerMonitor& monitor, int argc, char** argv)
{
    for (int i = 1; i < argc; i++)
    {
        const std::string arg = argv[i];
        if (arg == "--room" && i + 1 < argc)
        {
            server.SetRoomCodeOverride(argv[++i]);
        }
        else if (arg == "--port" && i + 1 < argc)
        {
            ++i;  // ポートは先に読んだので、値を読み飛ばすだけ
        }
        else if (arg == "--rooms" && i + 1 < argc)
        {
            server.SetMaxRooms(std::atoi(argv[++i]));  // 部屋の数の上限(2以上で、合言葉ごとに部屋を作る)
        }
        else if (arg == "--no-referee")
        {
            server.SetRefereeEnabled(false);
        }
        else if (arg == "--no-compress")
        {
            server.SetCompress(false);  // 通信を圧縮しない(圧縮の効き目を比べて測る時)
        }
        else if (arg == "--rewind-scale" && i + 1 < argc)
        {
            server.SetRewindScale(static_cast<float>(std::atof(argv[++i])));  // 審判の巻き戻しの効き(0〜1。計測用)
        }
        else if (arg == "--log-file" && i + 1 < argc)
        {
            // ログを画面だけでなくファイルにも書く(Bot対戦を何試合も回して、決着の行を数えるため)。
            // 標準出力をそのファイルへつなぎ替え、ログを標準出力にも出す設定にする
            FILE* file = nullptr;
            if (freopen_s(&file, argv[++i], "w", stdout) == 0)
            {
                monitor.SetEchoToStdout(true);
            }
        }
        else if (arg == "--measure-csv" && i + 1 < argc)
        {
            // 1秒に1行、人数・CPU・周回の処理時間・メモリ・通信量(種類ごと)をCSVへ書く(発表資料の実測データ用。docs\measurements)
            const char* path = argv[++i];
            if (!server.OpenMeasureCsv(path)) monitor.Log(std::string("計測の記録を開けなかった: ") + path);
        }
    }
}

// エントリーポイント(サーバー専用)。コンソールではなく、管理画面のウィンドウを出す
// (vcxprojでサブシステムをWindowsにし、入口はmainCRTStartupのままにしてmain(argc, argv)を使う)。
// 画面はこのスレッド、中継は専用のスレッドで回す。画面の描画(1秒に60回)に中継を巻き込まないため
int main(int argc, char** argv)
{
    // 画面の実際のピクセル数で描く。指定しないと、表示スケールが100%でないPCで管理画面がぼやける
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    ServerMonitor monitor;
    const OpenTabs tabs = ReadOpenTabs(argc, argv);

    // 「--watch HOST[:PORT]」なら、見るだけにする
    for (int i = 1; i + 1 < argc; i++)
    {
        if (std::string(argv[i]) == "--watch") return RunWatchOnly(monitor, argv[i + 1], tabs);
    }

    const int gamePort = ReadGamePort(argc, argv);
    // 古いサーバーを止めるのは、決まりのポートで動かす時だけ(別のポートで並べる時は、他の部屋のサーバーを止めない)
    if (const int killed = (gamePort == GAME_PORT) ? KillOldInstances() : 0; killed > 0)
    {
        monitor.Log("古いサーバーを" + std::to_string(killed) + "個終了した");
        Sleep(500);  // 終了したプロセスが完全にポートを離すまで少し待つ
    }

    GameServer server(monitor);
    server.SetGamePort(gamePort);
    ApplyServerOptions(server, monitor, argc, argv);

    ServerWindow window(monitor);
    if (!CreateServerWindow(window, tabs)) return 1;

    // Windowsの待ち(select/Sleep)を1ミリ秒単位にする。標準の約15.6ミリ秒単位だと、中継の待ちがその分伸びるため
    // (クライアントのApplication.cppと同じ設定)
    timeBeginPeriod(1);

    // 中継は専用のスレッドで。公開IPの取得(Windowsでは12秒ほどかかることがある)で画面が固まらないよう、準備もこちらで行う
    std::atomic<bool> running{ true };  // ウィンドウを閉じたら false にして、中継と DB のまとめを取る係を止める
    bool initialized = false;           // 準備(Init)ができたか。できた時だけ終わりに Dispose する(読むのは network を join した後)
    std::thread network([&]()
        {
            initialized = server.Init();
            if (!initialized)
            {
                monitor.Log("サーバーを起動できなかった。上のログを確認して、ウィンドウを閉じてやり直す");
                return;
            }
            server.Run(running);
        });

    // 記録(MySQL)はAzureのVMにだけあるので、手元のサーバーはAzureのサーバーからまとめを取ってきて持つ。
    // 管理画面の「DB」タブと、つないだ人のロビーの「戦績」にそれを出す。鍵(watch_key.txt)が無ければ取らない
    constexpr const char* kAzureHost = "20.194.224.87";  // AzureのVM(partygun-server)の公開IP(ゲームのタイトル画面・ランチャーと同じ)
    RemoteWatcher dbFetcher(monitor, kAzureHost, true);
    std::thread dbThread([&]() { dbFetcher.Run(running); });

    window.Run();  // ウィンドウが閉じられるまで戻らない

    running = false;
    network.join();
    dbThread.join();
    if (initialized)
    {
        server.Dispose();
    }
    window.Destroy();
    timeEndPeriod(1);
    return 0;
}

// party_gun_shiled_launcher
// サーバー1つ・クライアントを指定した数だけ、まとめて起動するためのツール。
// 複数ウィンドウでの動作確認やデモを、人数を選んでボタンを押すだけで始められるようにし、
// 起動したウィンドウは空きマスが出ないように自動で並べ、今どのウィンドウがアクティブかを枠の色で分かりやすくする。
// 画面はサーバーの管理画面と同じImGuiで作る(黒い画面で質問に答える形より、押すだけで選べて分かりやすいため)。
// 自動で動かしたい時(動画の撮影など)は、起動オプションで同じ設定ができる:
//   --clients N        : 起動するクライアントの数
//   --bot              : デモ用botを使う
//   --autostart        : 試合を自動で始める(--botと一緒に使う)
//   --from-title       : 自動で始める時も、タイトル画面を少し見せてから入室する
//   --no-server-panel  : サーバーの画面を並べない(最小化する)
//   --azure / --local  : Azureのサーバーにつなぐ / 手元でサーバーを立てる
//   --start            : ウィンドウを開いたらすぐ起動する
// 画面で選んだ設定は launcher_settings.txt(ランチャーの隣)に覚えておき、次に開いた時も同じにする

#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <d3d11.h>
#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "shell32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// 古いSDKヘッダーに無い場合に備えて、Windows 11のウィンドウ枠色API用の定数を自前で用意しておく
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_COLOR_DEFAULT
#define DWMWA_COLOR_DEFAULT 0xFFFFFFFFu
#endif

namespace fs = std::filesystem;

namespace
{
    constexpr int kMaxClients = 8;  // 選べるクライアントの数の上限(4対4まで)

    // 起動の設定
    struct LaunchOptions
    {
        int  clientCount = 4;      // 起動するクライアントの数
        bool demoBot = true;       // デモ用botを使うか(各クライアントが入室まで自動で進み、アクティブでないウィンドウはbotが動かす)
        bool autoStart = true;     // 試合を自動で始めるか(全員そろったら開始し、決着後も繰り返す。毎回ONにする手間を省くため、既定はON)
        bool fromTitle = false;    // 自動で始める時も、タイトル画面を見せてから入室するか(発表で最初からゲームを見せるため)
        bool showServer = true;    // サーバーの画面も並べるか
        bool useAzure = false;     // Azureで常駐しているサーバーにつなぐか(OFFなら手元でサーバーを立てる)
    };

    // Azureで常駐しているサーバー。合言葉は常駐させる時に決めた物で固定
    constexpr const wchar_t* kAzureHost = L"20.194.224.87";  // AzureのVM(partygun-server)の公開IP
    constexpr const wchar_t* kAzureRoom = L"PGS2";           // そのサーバーの合言葉
    constexpr int kTitleShowSeconds = 7;  // 「タイトル画面から始める」で、タイトル画面を見せる秒(ロゴが落ちて紙吹雪が出て、背景の模擬戦が少し動くまで)
    constexpr const char* kSettingsFile = "launcher_settings.txt";  // 画面で選んだ設定を覚えておくファイル(ランチャーの隣)
    void SaveSettings();  // 選んでいる設定をファイルに書く(下で定義)

    // 起動したプロセス1つ分
    struct LaunchedProcess
    {
        DWORD  pid = 0;
        HANDLE handle = nullptr;   // 「全部閉じる」でTerminateProcessするために持っておく
        bool   isServer = false;
    };

    LaunchOptions                g_options;              // 画面で選んでいる設定
    LaunchOptions                g_launchedOptions;      // 実際に起動した時の設定(並べ直しに使う)
    std::vector<LaunchedProcess> g_processes;            // 起動したプロセス(g_mutexで守る)
    std::vector<HWND>            g_tiledWindows;         // 並べたウィンドウ(アクティブ枠のハイライトに使う。g_mutexで守る)
    std::string                  g_status = "人数を選んで「起動」を押す";  // 画面に出す状態の文(g_mutexで守る)
    std::mutex                   g_mutex;
    std::thread                  g_launchThread;         // 起動と並べ替えを進めるスレッド
    std::atomic<bool>            g_launching{ false };   // 起動の途中か
    std::atomic<bool>            g_stopLaunch{ false };  // 起動の途中でやめる合図

    // ウィンドウとDirectXの持ち物
    float                   g_dpiScale = 1.0f;  // 画面の表示スケール(125%なら1.25)
    HWND                    g_hwnd = nullptr;
    ID3D11Device*           g_device = nullptr;
    ID3D11DeviceContext*    g_context = nullptr;
    IDXGISwapChain*         g_swapChain = nullptr;
    ID3D11RenderTargetView* g_rtv = nullptr;

    // 画面に出す状態の文を変える(起動のスレッドからも呼ぶので、g_mutexで守る)
    void SetStatus(const std::string& text)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status = text;
    }

    // このexe自身が置かれているフォルダ
    fs::path GetExeDir()
    {
        wchar_t exePathBuf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePathBuf, MAX_PATH);
        return fs::path(exePathBuf).parent_path();
    }

    // 起動するサーバーとクライアントのexeの場所を探す
    void FindExePaths(fs::path& serverExe, fs::path& clientExe)
    {
        // 配布フォルダ(tools\make_dist.ps1で作る)では、ランチャー・サーバー・クライアントが同じフォルダに並ぶ
        const fs::path exeDir = GetExeDir();
        serverExe = exeDir / L"party_gun_shiled_server.exe";
        clientExe = exeDir / L"party_gun_shiled.exe";
        if (fs::exists(serverExe) && fs::exists(clientExe))
        {
            return;
        }

        // 開発時のフォルダ構成: PartyGame\party_gun_shiled_launcher\x64\Debug\ から3階層上がるとPartyGame\に着く。
        // ビルド構成(Debug/Release)は、このランチャー自身のビルド構成に合わせる。
        // サーバーもクライアントも、.slnのある party_gun_shiled\x64\... へ出力される(ソリューションの既定の出力先のため)
#ifdef _DEBUG
        const std::wstring config = L"Debug";
#else
        const std::wstring config = L"Release";
#endif
        const fs::path root = exeDir.parent_path().parent_path().parent_path();
        serverExe = root / L"party_gun_shiled" / L"x64" / config / L"party_gun_shiled_server.exe";
        clientExe = root / L"party_gun_shiled" / L"x64" / config / L"party_gun_shiled.exe";
    }

    // このランチャーが一時フォルダから起動されたか。
    // zipを展開せずにエクスプローラーで開いて中のexeを起動すると、Windowsはそのexeだけを一時フォルダに取り出して動かすため、
    // 隣にあるはずのサーバーやゲームのexeが見つからなくなる(配布を試した時に実際に起きた)
    bool IsRunningFromTempFolder()
    {
        wchar_t tempBuf[MAX_PATH]{};  // 一時フォルダの場所(例: C:\Users\名前\AppData\Local\Temp\)
        if (GetTempPathW(MAX_PATH, tempBuf) == 0)
        {
            return false;
        }
        // 大文字と小文字の違い(c:\ と C:\ など)で見逃さないよう、両方を小文字にそろえてから比べる
        std::wstring tempDir = tempBuf;
        std::wstring exeDir = GetExeDir().wstring() + L"\\";
        for (wchar_t& ch : tempDir) ch = towlower(ch);
        for (wchar_t& ch : exeDir) ch = towlower(ch);
        return exeDir.rfind(tempDir, 0) == 0;  // ランチャーの場所が一時フォルダの中で始まっていれば、一時フォルダから起動されている
    }

    // exeが見つからない時に画面に出す文。名前だけでなく、よくある原因と直し方まで出す
    std::string MissingExeMessage(const fs::path& exePath)
    {
        const std::string name = exePath.filename().string();  // 見つからなかったexeの名前
        if (IsRunningFromTempFolder())
        {
            return name + " が見つかりません。\nzipを開いたまま起動しているようです。zipを右クリックして「すべて展開」し、展開したフォルダのランチャーから起動してください";
        }
        return name + " が見つかりません。\nランチャーと同じフォルダにあるか確かめてください。展開した直後にはあったのに消えた場合は、ウイルス対策に消されているかもしれません(「Windows セキュリティ」→「保護の履歴」で確かめ、「復元」で戻せます)";
    }

    // 指定したexeを起動する(カレントディレクトリはexe自身のフォルダにする。
    // 相対パスでAssetsを読み込んでいるため、作業ディレクトリがズレると起動直後に落ちてしまう)
    bool LaunchExe(const fs::path& exePath, const std::wstring& args, bool isServer)
    {
        if (!fs::exists(exePath))
        {
            SetStatus(MissingExeMessage(exePath));
            return false;
        }

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};

        std::wstring commandLine = L"\"" + exePath.wstring() + L"\"";
        if (!args.empty())
        {
            commandLine += L" " + args;
        }
        const std::wstring workingDir = exePath.parent_path().wstring();

        if (!CreateProcessW(exePath.c_str(), commandLine.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE,
            nullptr, workingDir.c_str(), &si, &pi))
        {
            SetStatus("起動できませんでした: " + exePath.filename().string() + " (code=" + std::to_string(GetLastError()) + ")");
            return false;
        }

        CloseHandle(pi.hThread);  // スレッドハンドルは使わないのですぐ閉じてよい
        std::lock_guard<std::mutex> lock(g_mutex);
        g_processes.push_back({ pi.dwProcessId, pi.hProcess, isServer });
        return true;
    }

    // EnumWindows用のコールバックに渡すデータ(見たいPIDと、見つかった中で一番大きいウィンドウ)
    struct FindWindowContext
    {
        DWORD targetPid = 0;
        HWND  bestWindow = nullptr;
        long  bestArea = 0;
    };

    // EnumWindows が窓1つごとに呼ぶ。見たいプロセスの、見えている一番大きい窓を ctx に残す(TRUEを返すと次の窓へ進む)
    BOOL CALLBACK FindLargestWindowProc(HWND hwnd, LPARAM lParam)
    {
        FindWindowContext* ctx = reinterpret_cast<FindWindowContext*>(lParam);

        if (!IsWindowVisible(hwnd)) return TRUE;
        if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;  // 所有された(ダイアログ等の)ウィンドウは除外
        // Debug ビルドの文字の窓(コンソール)も除外する。ゲームは準備を終えてから窓を出すので、
        // それまでの間はコンソールが「そのプロセスの一番大きい窓」になり、ゲームの窓の代わりに並べてしまうため
        wchar_t className[64] = {};
        GetClassNameW(hwnd, className, static_cast<int>(std::size(className)));
        if (wcscmp(className, L"ConsoleWindowClass") == 0 || wcscmp(className, L"PseudoConsoleWindow") == 0) return TRUE;

        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != ctx->targetPid) return TRUE;

        RECT rc{};
        GetWindowRect(hwnd, &rc);
        const long area = (rc.right - rc.left) * (rc.bottom - rc.top);
        if (area <= 0) return TRUE;

        // 同じプロセスに複数ウィンドウがある場合、一番大きい方を「メイン画面」とみなす
        if (area > ctx->bestArea)
        {
            ctx->bestArea = area;
            ctx->bestWindow = hwnd;
        }
        return TRUE;
    }

    // そのプロセスのメインの窓(見えている一番大きい窓)。まだ窓が無ければ nullptr
    HWND FindMainWindowForProcess(DWORD pid)
    {
        FindWindowContext ctx{};
        ctx.targetPid = pid;
        EnumWindows(FindLargestWindowProc, reinterpret_cast<LPARAM>(&ctx));
        return ctx.bestWindow;
    }

    // 作業領域(タスクバーを除いた部分)を、空きマスが出ないように分ける。
    // サーバーを並べる時は右端に縦長で置き、残りをクライアントで埋める。
    // 行ごとの人数を変えて、割り切れない時は人数の少ない行を横に伸ばす(例: 3人なら上に2つ、下に横長で1つ)。
    // 戻り値はクライアントの順で、サーバーを並べる時は最後がサーバー
    std::vector<RECT> ComputeLayout(const RECT& area, int clientCount, bool showServer)
    {
        std::vector<RECT> rects;
        const int width = area.right - area.left;
        const int height = area.bottom - area.top;
        const int serverWidth = !showServer ? 0 : (clientCount > 0 ? width / 3 : width);
        const int clientWidth = width - serverWidth;

        if (clientCount > 0)
        {
            // r行目(0から)の人数。割り切れない分は上の行から1人ずつ足す
            const auto countInRow = [clientCount](int rows, int r) { return clientCount / rows + (r < clientCount % rows ? 1 : 0); };

            // 1マスの形がゲームの画面(16:9)に一番近くなる行数を選ぶ
            int bestRows = 1;
            double bestScore = DBL_MAX;
            for (int rows = 1; rows <= clientCount; rows++)
            {
                double score = 0.0;
                for (int r = 0; r < rows; r++)
                {
                    const double cellAspect = (static_cast<double>(clientWidth) / countInRow(rows, r)) / (static_cast<double>(height) / rows);
                    score += std::abs(std::log(cellAspect / (16.0 / 9.0)));
                }
                score /= rows;
                if (score < bestScore)
                {
                    bestScore = score;
                    bestRows = rows;
                }
            }

            // 計算の端数で隙間が出ないよう、隣のマスの端をそろえて割り当てる
            for (int r = 0; r < bestRows; r++)
            {
                const int inRow = countInRow(bestRows, r);
                const int top = area.top + height * r / bestRows;
                const int bottom = area.top + height * (r + 1) / bestRows;
                for (int c = 0; c < inRow; c++)
                {
                    rects.push_back({ area.left + clientWidth * c / inRow, top, area.left + clientWidth * (c + 1) / inRow, bottom });
                }
            }
        }

        if (showServer)
        {
            rects.push_back({ area.left + clientWidth, area.top, area.right, area.bottom });
        }
        return rects;
    }

    // ウィンドウを指定の場所へ動かす。Windows 11のウィンドウには見えない枠があるので、その分を足して隙間が出ないようにする
    void PlaceWindow(HWND hwnd, const RECT& target)
    {
        if (IsIconic(hwnd) || IsZoomed(hwnd))
        {
            ShowWindowAsync(hwnd, SW_SHOWNOACTIVATE);  // 最大化・最小化状態だと位置指定が効かないため、通常状態に戻す
        }

        RECT outer{};
        GetWindowRect(hwnd, &outer);
        RECT visible = outer;
        DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &visible, sizeof(visible));

        // もう目的の場所にあれば動かさない(ゲームは大きさが変わると描画の準備をやり直すので、無駄に動かさない)
        if (std::abs(visible.left - target.left) <= 1 && std::abs(visible.top - target.top) <= 1
            && std::abs(visible.right - target.right) <= 1 && std::abs(visible.bottom - target.bottom) <= 1)
        {
            return;
        }

        const int marginLeft = visible.left - outer.left;
        const int marginTop = visible.top - outer.top;
        const int marginRight = outer.right - visible.right;
        const int marginBottom = outer.bottom - visible.bottom;
        // 読み込み中のゲームは応答が遅いので、完了を待たないように頼むだけにする
        SetWindowPos(hwnd, nullptr, target.left - marginLeft, target.top - marginTop,
            target.right - target.left + marginLeft + marginRight, target.bottom - target.top + marginTop + marginBottom,
            SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }

    // 今見つかっているウィンドウを、それぞれの場所へ並べる
    void TileWindows()
    {
        std::vector<LaunchedProcess> processes;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            processes = g_processes;
        }

        RECT workArea{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
        const std::vector<RECT> rects = ComputeLayout(workArea, g_launchedOptions.clientCount, g_launchedOptions.showServer);

        std::vector<HWND> windows;
        int clientIndex = 0;
        for (const LaunchedProcess& process : processes)
        {
            const HWND hwnd = FindMainWindowForProcess(process.pid);
            if (process.isServer)
            {
                if (hwnd == nullptr) continue;
                if (g_launchedOptions.showServer)
                {
                    PlaceWindow(hwnd, rects.back());
                    windows.push_back(hwnd);
                }
                else if (!IsIconic(hwnd))
                {
                    ShowWindowAsync(hwnd, SW_SHOWMINNOACTIVE);  // 並べない時は、場所を取らないように最小化しておく
                }
                continue;
            }

            // 窓がまだ出ていなくても、番号の分は場所を取っておく(先に出た窓が別の人の場所に行かないように)
            const int index = clientIndex++;
            if (hwnd != nullptr && index < static_cast<int>(rects.size()))
            {
                PlaceWindow(hwnd, rects[index]);
                windows.push_back(hwnd);
            }
        }

        std::lock_guard<std::mutex> lock(g_mutex);
        g_tiledWindows = windows;
    }

    // 待っている間も、窓が出たらすぐ並べる(バラバラの場所に窓が出たままにならないように)
    void WaitAndTile(int milliseconds)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        while (!g_stopLaunch.load() && std::chrono::steady_clock::now() < end)
        {
            TileWindows();
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }
    }

    // 起動したクライアント全員のゲームの窓が、もう画面に出ているか
    bool AllClientWindowsShown()
    {
        std::vector<LaunchedProcess> processes;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            processes = g_processes;
        }
        for (const LaunchedProcess& process : processes)
        {
            if (!process.isServer && FindMainWindowForProcess(process.pid) == nullptr) return false;
        }
        return true;
    }

    // ゲームの窓が出そろうまで並べ続け、そろってからも念のため1.5秒は並べる(最長 maxMilliseconds で打ち切る)。
    // (決まった秒数だけ並べるのでは足りない。ゲームは準備を終えてから窓を出すので(Debug ビルドで約5秒、何人も同時に
    // 起動するともっとかかる)、並べ終わった後に窓が出てくることがあるため、出そろうのを待つ)
    void WaitUntilWindowsShown(int maxMilliseconds)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(maxMilliseconds);
        while (!g_stopLaunch.load() && std::chrono::steady_clock::now() < end && !AllClientWindowsShown())
        {
            TileWindows();
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }
        WaitAndTile(1500);
    }

    // サーバーとクライアントを起動しながら並べる(起動の待ちで画面が固まらないよう、別のスレッドで動かす)
    void LaunchAll(LaunchOptions options)
    {
        fs::path serverExe, clientExe;
        FindExePaths(serverExe, clientExe);

        // デモ起動では合言葉をランチャーが決めて、サーバーと全クライアントに同じものを渡す
        // (Releaseのサーバーは毎回ランダムな合言葉を作るので、そのままだと自動で入室できない)
        std::wstring roomCode;
        if (options.useAzure)
        {
            roomCode = kAzureRoom;  // Azureのサーバーは合言葉が決まっている
        }
        else if (options.demoBot)
        {
            static const wchar_t charset[] = L"23456789ABCDEFGHJKLMNPQRSTUVWXYZ";  // サーバーと同じ、誤読しにくい文字だけ
            srand(static_cast<unsigned int>(GetTickCount()));
            for (int i = 0; i < 4; i++)
            {
                roomCode += charset[rand() % (std::size(charset) - 1)];
            }
        }

        // Azureを使う時は、手元ではサーバーを立てず、管理画面を「見る専用」(--watch)で開いてAzureのサーバーの中身を映す。
        // 使わない時は、手元でサーバーを立てる
        SetStatus(options.useAzure ? "Azureのサーバーの管理画面を開いています" : "サーバーを起動しています");
        const std::wstring serverArgs = options.useAzure ? (std::wstring(L"--watch ") + kAzureHost)
            : options.demoBot ? (L"--room " + roomCode) : L"";
        if (!LaunchExe(serverExe, serverArgs, true))
        {
            g_launching.store(false);
            return;
        }

        // サーバーがポートを開くまで少し待ってから、クライアントを起動する(Azureは既に動いているので短くてよい)
        WaitAndTile(options.useAzure ? 500 : 1500);

        for (int i = 0; i < options.clientCount && !g_stopLaunch.load(); i++)
        {
            SetStatus("クライアントを起動しています (" + std::to_string(i + 1) + " / " + std::to_string(options.clientCount) + ")");
            // デモ起動: 起動順(1から)で、ニックネームと陣営(奇数=銃の陣営、偶数=盾の陣営)が決まる。1番目がホストになる(Azureの時は、先にサーバーに入っていた人がホスト)
            std::wstring clientArgs;
            if (options.demoBot)
            {
                clientArgs = L"--demo-bot --demo-index " + std::to_wstring(i + 1) + L" --room " + roomCode;
                if (options.useAzure)
                {
                    clientArgs += std::wstring(L" --server ") + kAzureHost;  // 手元ではなくAzureのサーバーへ入る
                }
                if (options.autoStart)
                {
                    clientArgs += L" --demo-autostart " + std::to_wstring(options.clientCount);
                    if (options.fromTitle)
                    {
                        clientArgs += L" --demo-title " + std::to_wstring(kTitleShowSeconds);  // タイトル画面を見せてから入室する
                    }
                }
            }
            if (!LaunchExe(clientExe, clientArgs, false))
            {
                break;
            }
            // 同時起動による初期化の衝突を避けるため、少しだけ間隔を空ける
            WaitAndTile(400);
        }

        // ゲームの窓が出そろうまで並べ続ける
        SetStatus("ウィンドウを並べています");
        WaitUntilWindowsShown(30000);

        if (!g_stopLaunch.load())
        {
            ShowWindowAsync(g_hwnd, SW_MINIMIZE);  // ランチャー自身は操作対象ではないので、場所を取らないよう最小化する
            if (options.useAzure)
            {
                SetStatus(options.demoBot ? "起動しました(Azureのサーバー、合言葉 PGS2)。先に入っていた人がホストです"
                    : "起動しました。接続画面でAzureのサーバー(合言葉 PGS2)へ入ってください");
            }
            else
            {
                SetStatus(options.demoBot ? "起動しました。デモ1がホストです" : "起動しました");
            }
        }
        g_launching.store(false);
    }

    // 「起動」を押した時。起動のスレッド(LaunchAll)を始める(起動の途中なら何もしない)
    void StartLaunch()
    {
        if (g_launching.load())
        {
            return;
        }
        if (g_launchThread.joinable())
        {
            g_launchThread.join();  // 前回の起動のスレッドを片付ける
        }
        g_launchedOptions = g_options;
        SaveSettings();  // 起動した時の設定を覚える(ランチャーを閉じずに落ちても残るように)
        g_stopLaunch.store(false);
        g_launching.store(true);
        g_launchThread = std::thread(LaunchAll, g_options);
    }

    // 起動済みの全プロセスを強制終了する
    void CloseAllLaunched()
    {
        g_stopLaunch.store(true);
        if (g_launchThread.joinable())
        {
            g_launchThread.join();
        }

        std::lock_guard<std::mutex> lock(g_mutex);
        for (const LaunchedProcess& process : g_processes)
        {
            TerminateProcess(process.handle, 0);
            CloseHandle(process.handle);
        }
        g_processes.clear();
        g_tiledWindows.clear();
        g_status = "全部閉じました";
    }

    // まだ動いているプロセスの数(自分でウィンドウを閉じられた分は数えない)
    int CountRunning()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        int running = 0;
        for (const LaunchedProcess& process : g_processes)
        {
            if (WaitForSingleObject(process.handle, 0) == WAIT_TIMEOUT)
            {
                running++;
            }
        }
        return running;
    }

    // ウィンドウの枠色を変える(Windows 11のDWM機能。古いWindowsでは何も起きないだけで安全)
    void SetBorderColor(HWND hwnd, COLORREF color)
    {
        if (hwnd == nullptr || !IsWindow(hwnd)) return;
        DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &color, sizeof(color));
    }

    // 枠色を Windows の既定に戻す
    void ResetBorderColor(HWND hwnd)
    {
        SetBorderColor(hwnd, static_cast<COLORREF>(DWMWA_COLOR_DEFAULT));
    }

    // 「今アクティブなウィンドウ」を監視し続け、並べたウィンドウなら目立つ色の枠を付ける。
    // 他のウィンドウがアクティブになったら、直前にハイライトしていた枠は元に戻す
    void HighlightActiveWindowLoop(std::atomic<bool>& running)
    {
        constexpr COLORREF kActiveColor = RGB(255, 90, 40);  // 目立つオレンジ
        HWND lastHighlighted = nullptr;

        while (running.load())
        {
            const HWND foreground = GetForegroundWindow();
            bool isTracked = false;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                isTracked = std::find(g_tiledWindows.begin(), g_tiledWindows.end(), foreground) != g_tiledWindows.end();
            }

            if (foreground != lastHighlighted)
            {
                if (lastHighlighted != nullptr)
                {
                    ResetBorderColor(lastHighlighted);
                }
                lastHighlighted = nullptr;
                if (isTracked)
                {
                    SetBorderColor(foreground, kActiveColor);
                    lastHighlighted = foreground;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }

        // 終了時は付けた枠を元に戻しておく
        if (lastHighlighted != nullptr)
        {
            ResetBorderColor(lastHighlighted);
        }
    }

    // 描く先(スワップチェーンの裏の画面)を作る
    void CreateRenderTarget()
    {
        ID3D11Texture2D* backBuffer = nullptr;
        g_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
        if (backBuffer != nullptr)
        {
            g_device->CreateRenderTargetView(backBuffer, nullptr, &g_rtv);
            backBuffer->Release();
        }
    }

    // ランチャーの窓のメッセージを受ける(ImGuiへ渡し、閉じる時は起動した物をどうするか聞く)
    LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        {
            return true;
        }
        switch (msg)
        {
        case WM_CLOSE:
            // 閉じると後から一括で閉じられなくなるので、動いている物があれば聞く
            if (CountRunning() > 0)
            {
                const int answer = MessageBoxW(hWnd, L"起動したゲームとサーバーも一緒に閉じますか？\n「いいえ」なら、ランチャーだけ閉じます。",
                    L"PARTY GUN SHIELD ランチャー", MB_YESNOCANCEL | MB_ICONQUESTION);
                if (answer == IDCANCEL)
                {
                    return 0;
                }
                if (answer == IDYES)
                {
                    CloseAllLaunched();
                }
            }
            DestroyWindow(hWnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
        }
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }

    // ランチャーの窓・DirectX 11・ImGuiを準備する。失敗したらfalse
    bool CreateLauncherWindow()
    {
        WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, GetModuleHandleW(nullptr), nullptr,
            LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"PartyGunShieldLauncher", nullptr };
        RegisterClassExW(&wc);

        // 大きさ・文字は表示スケールに合わせ、作業領域の真ん中に出す
        g_dpiScale = static_cast<float>(GetDpiForSystem()) / static_cast<float>(USER_DEFAULT_SCREEN_DPI);
        RECT workArea{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
        const int windowWidth = static_cast<int>(560 * g_dpiScale);
        const int windowHeight = (std::min)(static_cast<int>(668 * g_dpiScale), static_cast<int>(workArea.bottom - workArea.top));
        g_hwnd = CreateWindowW(wc.lpszClassName, L"PARTY GUN SHIELD ランチャー", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            workArea.left + (workArea.right - workArea.left - windowWidth) / 2, workArea.top + (workArea.bottom - workArea.top - windowHeight) / 2,
            windowWidth, windowHeight, nullptr, nullptr, wc.hInstance, nullptr);
        if (g_hwnd == nullptr)
        {
            return false;
        }

        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount = 2;
        sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferDesc.RefreshRate.Numerator = 60;
        sd.BufferDesc.RefreshRate.Denominator = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.OutputWindow = g_hwnd;
        sd.SampleDesc.Count = 1;
        sd.Windowed = TRUE;
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
        D3D_FEATURE_LEVEL level{};
        if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
            D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &level, &g_context)))
        {
            return false;
        }
        CreateRenderTarget();

        ShowWindow(g_hwnd, SW_SHOWDEFAULT);
        UpdateWindow(g_hwnd);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;  // 配置は毎回コードで決めるので、imgui.iniを作らない
        io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\meiryo.ttc", 19.0f * g_dpiScale, nullptr, io.Fonts->GetGlyphRangesJapanese());
        ImGui::StyleColorsDark();
        ImGui::GetStyle().ScaleAllSizes(g_dpiScale);
        ImGui::GetStyle().FrameRounding = 4.0f * g_dpiScale;

        ImGui_ImplWin32_Init(g_hwnd);
        ImGui_ImplDX11_Init(g_device, g_context);
        return true;
    }

    // 並び方の見本。実際に並べる時と同じ計算で描くので、起動する前にどう並ぶか分かる
    void DrawLayoutPreview()
    {
        RECT workArea{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
        const std::vector<RECT> rects = ComputeLayout(workArea, g_options.clientCount, g_options.showServer);

        const float previewWidth = ImGui::GetContentRegionAvail().x;
        const float previewScale = previewWidth / static_cast<float>(workArea.right - workArea.left);
        const float previewHeight = static_cast<float>(workArea.bottom - workArea.top) * previewScale;
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(origin, ImVec2(origin.x + previewWidth, origin.y + previewHeight), IM_COL32(20, 22, 28, 255));

        const float gap = 2.0f * g_dpiScale;  // マスの間に見本だけ少し隙間を空ける(境目を見やすくするため)
        for (size_t i = 0; i < rects.size(); i++)
        {
            const bool isServer = g_options.showServer && i + 1 == rects.size();
            const ImVec2 min(origin.x + static_cast<float>(rects[i].left - workArea.left) * previewScale + gap,
                origin.y + static_cast<float>(rects[i].top - workArea.top) * previewScale + gap);
            const ImVec2 max(origin.x + static_cast<float>(rects[i].right - workArea.left) * previewScale - gap,
                origin.y + static_cast<float>(rects[i].bottom - workArea.top) * previewScale - gap);

            // デモ起動の陣営は、奇数番=銃の陣営、偶数番=盾の陣営
            ImU32 color = IM_COL32(70, 76, 90, 255);
            if (isServer) color = IM_COL32(45, 50, 62, 255);
            else if (g_options.demoBot) color = (i % 2 == 0) ? IM_COL32(170, 95, 45, 255) : IM_COL32(50, 105, 170, 255);
            drawList->AddRectFilled(min, max, color, 3.0f * g_dpiScale);

            const std::string label = isServer ? std::string("サーバー") : std::to_string(i + 1);
            const ImVec2 labelSize = ImGui::CalcTextSize(label.c_str());
            drawList->AddText(ImVec2((min.x + max.x - labelSize.x) * 0.5f, (min.y + max.y - labelSize.y) * 0.5f), IM_COL32(255, 255, 255, 255), label.c_str());
        }
        ImGui::Dummy(ImVec2(previewWidth, previewHeight));
    }

    // 人数(押すだけで選べるように、ボタンを並べる)
    void DrawClientCountButtons()
    {
        ImGui::SeparatorText("クライアントの数");
        const float buttonGap = ImGui::GetStyle().ItemSpacing.x;
        const float countButtonWidth = (ImGui::GetContentRegionAvail().x - buttonGap * kMaxClients) / static_cast<float>(kMaxClients + 1);
        for (int count = 0; count <= kMaxClients; count++)
        {
            if (count > 0) ImGui::SameLine();
            const bool selected = (g_options.clientCount == count);
            if (selected) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.90f, 0.45f, 0.15f, 1.0f));
            if (ImGui::Button(std::to_string(count).c_str(), ImVec2(countButtonWidth, 0.0f)))
            {
                g_options.clientCount = count;
            }
            if (selected) ImGui::PopStyleColor();
        }
        if (g_options.clientCount == 0)
        {
            ImGui::TextDisabled("サーバーだけ起動する");
        }
    }

    // 起動の設定(bot・自動で始める・タイトルから・サーバーの画面・Azure)
    void DrawLaunchOptions()
    {
        ImGui::SeparatorText("設定");
        ImGui::Checkbox("デモ用botを使う", &g_options.demoBot);
        ImGui::TextDisabled("  全員が自動で入室し、クリックしていない画面はbotが動かす");
        ImGui::BeginDisabled(!g_options.demoBot);
        bool autoStart = g_options.demoBot && g_options.autoStart;
        if (ImGui::Checkbox("試合を自動で始める", &autoStart))
        {
            g_options.autoStart = autoStart;
        }
        ImGui::TextDisabled("  全員そろったら開始し、決着後も繰り返す。クリックした画面もbotが動かし続ける");
        // 自動で始める時だけ選べる。発表で、いきなりロビーではなくタイトル画面から見せる
        ImGui::BeginDisabled(!autoStart);
        bool fromTitle = autoStart && g_options.fromTitle;
        if (ImGui::Checkbox("タイトル画面から始める", &fromTitle))
        {
            g_options.fromTitle = fromTitle;
        }
        ImGui::TextDisabled("  タイトル画面を%d秒ほど見せてから、自動で入室する", kTitleShowSeconds);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        ImGui::Checkbox("サーバーの画面も並べる", &g_options.showServer);
        ImGui::Checkbox("Azureのサーバーにつなぐ", &g_options.useAzure);
        ImGui::TextDisabled(g_options.useAzure
            ? "  手元ではサーバーを立てず、Azureのサーバーに入る。サーバーの画面にはAzureの中身が映る"
            : "  OFFなら手元でサーバーを立てる");
    }

    // 操作(起動・並べ直す・全部閉じる)
    void DrawActionButtons(bool locked, bool launching, int running)
    {
        const float buttonGap = ImGui::GetStyle().ItemSpacing.x;
        ImGui::Spacing();
        const float mainButtonHeight = 44.0f * g_dpiScale;
        const float mainButtonWidth = (ImGui::GetContentRegionAvail().x - buttonGap * 2.0f) / 3.0f;
        ImGui::BeginDisabled(locked);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.90f, 0.45f, 0.15f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.55f, 0.20f, 1.0f));
        if (ImGui::Button("起動", ImVec2(mainButtonWidth, mainButtonHeight)))
        {
            StartLaunch();
        }
        ImGui::PopStyleColor(2);
        ImGui::EndDisabled();

        ImGui::SameLine();
        ImGui::BeginDisabled(launching || running == 0);
        if (ImGui::Button("並べ直す", ImVec2(mainButtonWidth, mainButtonHeight)))
        {
            TileWindows();
        }
        ImGui::EndDisabled();

        ImGui::SameLine();
        ImGui::BeginDisabled(running == 0 && !launching);
        if (ImGui::Button("全部閉じる", ImVec2(mainButtonWidth, mainButtonHeight)))
        {
            CloseAllLaunched();
        }
        ImGui::EndDisabled();
    }

    // ランチャーの画面全体(人数・設定・並び方の見本・操作・状態)を描く。毎フレーム呼ぶ
    void DrawUi()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::Begin("##Launcher", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
            | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

        const bool launching = g_launching.load();
        const int running = CountRunning();
        const bool locked = launching || running > 0;  // 起動中と動いている間は設定を変えられない(今の窓と見本が食い違うため)

        // 起動中と動いている間は、人数と設定を変えられない
        ImGui::BeginDisabled(locked);
        DrawClientCountButtons();
        DrawLaunchOptions();
        ImGui::EndDisabled();

        ImGui::SeparatorText("並び方");
        DrawLayoutPreview();

        DrawActionButtons(locked, launching, running);

        // 状態
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            ImGui::TextWrapped("%s", g_status.c_str());
        }
        if (running > 0)
        {
            ImGui::TextDisabled("動いているプロセス: %d個", running);
        }

        ImGui::End();
    }

    // 画面で選んだ設定を、次に開いた時も同じになるよう覚えておく(毎回チェックを付け直す手間を省く)。
    // 1行に「名前=値」で書く。読めない行は飛ばし、ファイルが無ければ既定のまま
    void LoadSettings()
    {
        FILE* file = nullptr;
        if (_wfopen_s(&file, (GetExeDir() / kSettingsFile).c_str(), L"r") != 0 || file == nullptr)
        {
            return;
        }
        char line[128] = {};  // 1行分
        while (fgets(line, sizeof(line), file))
        {
            char name[64] = {};  // 設定の名前
            int value = 0;       // 設定の値
            if (sscanf_s(line, "%63[^=]=%d", name, static_cast<unsigned>(sizeof(name)), &value) != 2) continue;
            const std::string key = name;
            if (key == "clients") g_options.clientCount = std::clamp(value, 0, kMaxClients);
            else if (key == "demoBot") g_options.demoBot = value != 0;
            else if (key == "autoStart") g_options.autoStart = value != 0;
            else if (key == "showServer") g_options.showServer = value != 0;
            else if (key == "useAzure") g_options.useAzure = value != 0;
            else if (key == "fromTitle") g_options.fromTitle = value != 0;
        }
        fclose(file);
    }

    // 選んでいる設定を launcher_settings.txt に書く
    void SaveSettings()
    {
        FILE* file = nullptr;
        if (_wfopen_s(&file, (GetExeDir() / kSettingsFile).c_str(), L"w") != 0 || file == nullptr)
        {
            return;  // 書けない場所(読み取り専用など)なら覚えないだけ
        }
        fprintf(file, "clients=%d\ndemoBot=%d\nautoStart=%d\nshowServer=%d\nuseAzure=%d\nfromTitle=%d\n",
            g_options.clientCount, g_options.demoBot ? 1 : 0, g_options.autoStart ? 1 : 0,
            g_options.showServer ? 1 : 0, g_options.useAzure ? 1 : 0, g_options.fromTitle ? 1 : 0);
        fclose(file);
    }

    // 起動オプションを読む(動画の撮影などで、画面を操作せずに起動するため)。戻り値は「すぐ起動するか」
    bool ParseCommandLine()
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv == nullptr)
        {
            return false;
        }

        bool startNow = false;
        for (int i = 1; i < argc; i++)
        {
            const std::wstring arg = argv[i];
            if (arg == L"--clients" && i + 1 < argc)
            {
                g_options.clientCount = std::clamp(_wtoi(argv[++i]), 0, kMaxClients);
            }
            else if (arg == L"--bot") { g_options.demoBot = true; }
            else if (arg == L"--autostart") { g_options.autoStart = true; }
            else if (arg == L"--from-title") { g_options.fromTitle = true; }
            else if (arg == L"--no-server-panel") { g_options.showServer = false; }
            else if (arg == L"--azure") { g_options.useAzure = true; }
            else if (arg == L"--local") { g_options.useAzure = false; }
            else if (arg == L"--start") { startNow = true; }
        }
        LocalFree(argv);
        return startNow;
    }
}

// 入口はサーバーと同じくmainのまま使う(vcxprojでサブシステムをWindowsにしている)
int main()
{
    // ゲームと同じく、画面の実際のピクセル数で座標を扱う。ウィンドウを並べる位置・大きさがずれないようにする
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    LoadSettings();  // 前回選んだ設定(起動オプションがあれば、そちらを優先する)
    const bool startNow = ParseCommandLine();

    if (!CreateLauncherWindow())
    {
        MessageBoxW(nullptr, L"ランチャーの画面を作れませんでした(DirectX 11が使えない可能性)", L"PARTY GUN SHIELD ランチャー", MB_ICONERROR);
        return 1;
    }

    std::atomic<bool> highlightRunning{ true };
    std::thread highlightThread(HighlightActiveWindowLoop, std::ref(highlightRunning));

    if (startNow)
    {
        StartLaunch();
    }

    for (;;)
    {
        MSG msg;
        bool quit = false;
        while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) quit = true;
        }
        if (quit) break;

        // 最小化中は描かない
        if (IsIconic(g_hwnd))
        {
            Sleep(20);
            continue;
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        DrawUi();
        ImGui::Render();

        const float clear[4] = { 0.07f, 0.08f, 0.10f, 1.0f };
        g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_context->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swapChain->Present(1, 0);
    }

    SaveSettings();  // 次に開いた時も同じ設定にする
    highlightRunning.store(false);
    highlightThread.join();
    g_stopLaunch.store(true);
    if (g_launchThread.joinable())
    {
        g_launchThread.join();
    }

    // 閉じずに残すプロセスのハンドルは、閉じてもプロセス自体には影響しないのでここで解放しておく
    for (const LaunchedProcess& process : g_processes)
    {
        CloseHandle(process.handle);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    if (g_rtv) g_rtv->Release();
    if (g_swapChain) g_swapChain->Release();
    if (g_context) g_context->Release();
    if (g_device) g_device->Release();
    return 0;
}

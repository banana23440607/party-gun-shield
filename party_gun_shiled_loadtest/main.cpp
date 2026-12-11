// party_gun_shiled_loadtest
// ゲームの画面を出さずに、プレイヤーのふりをするbotを何人もサーバーへつないで、何人・どれだけの通信量で快適でなくなるかを測る道具。
// 前に、ゲームを人数分起動して測ろうとした時は、1台のPCでゲームの画面が何十も開いて確認しづらく、PCも重さに耐えられなかった。
// この道具はbotに画面が無いので軽く、結果は1つの窓に表とグラフで出す。
// 中身(botの通信と測り方)は LoadEngine.cpp、ここは窓と画面だけ(作りはランチャーと同じDirectX 11 + ImGui)
#include "LoadEngine.h"  // 画面なしの負荷テストの本体
#include <windows.h>
#include <shellapi.h>  // CommandLineToArgvW(起動オプション)
#include <d3d11.h>
#include <timeapi.h>
#include <algorithm>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ws2_32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace
{
    HWND                    g_hwnd = nullptr;
    ID3D11Device*           g_device = nullptr;
    ID3D11DeviceContext*    g_context = nullptr;
    IDXGISwapChain*         g_swapChain = nullptr;
    ID3D11RenderTargetView* g_rtv = nullptr;
    float                   g_dpiScale = 1.0f;   // 画面の表示スケール(125%なら1.25)
    UINT                    g_resizeWidth = 0;   // 窓の大きさが変わった時の新しい大きさ(次の描画の前に作り直す)
    UINT                    g_resizeHeight = 0;

    LoadEngine g_engine;    // botを動かして測る係
    LoadConfig g_config;    // 画面で選んでいる設定
    int        g_manualBots = 4;  // 流しっぱなしの人数
    bool       g_manualMode = false;  // 流しっぱなしで動かしているか
    std::string g_savedFile;  // 最後に保存したCSV

    // 色(サーバーの管理画面に合わせた落ち着いた色)
    constexpr ImVec4 Rgb(int r, int g, int b) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, 1.0f); }
    const ImVec4 kGood = Rgb(110, 200, 130);  // 快適
    const ImVec4 kWarn = Rgb(240, 190, 90);   // 注意
    const ImVec4 kBad = Rgb(240, 110, 90);    // 快適でない
    const ImVec4 kDim = Rgb(150, 165, 185);   // 補足の文字

    ImVec4 VerdictColor(int verdict) { return verdict == 0 ? kGood : verdict == 1 ? kWarn : kBad; }
    const char* VerdictText(int verdict) { return verdict == 0 ? "快適" : verdict == 1 ? "注意" : "快適でない"; }

    // 段階テストで受け取る量の見積もり(GB)。人数×(人数−1)×回数×1件の大きさ×秒数を、段ごとに足す。
    // 1件の大きさは、状態の大きさ + ENetとUDPとIPの見出し(約40バイト)
    double EstimateGB(const LoadConfig& c)
    {
        double bytes = 0.0;
        const double perPacket = static_cast<double>(1 + PACKED_STATE_MAX_SIZE) + 40.0;  // 詰めた形(負荷テストの道具はホストの欄も付ける)
        for (int n = c.startBots; n <= c.maxBots; n += std::max(1, c.stepBots))
        {
            bytes += static_cast<double>(n) * (n - 1) * c.sendRate * perPacket * c.stepSeconds;
        }
        return bytes / 1e9;
    }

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

    LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        {
            return true;
        }
        switch (msg)
        {
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED)
            {
                g_resizeWidth = LOWORD(lParam);
                g_resizeHeight = HIWORD(lParam);
            }
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
        }
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }

    bool CreateToolWindow()
    {
        WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, GetModuleHandleW(nullptr), nullptr,
            LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"PartyGunShieldLoadTest", nullptr };
        RegisterClassExW(&wc);

        g_dpiScale = static_cast<float>(GetDpiForSystem()) / static_cast<float>(USER_DEFAULT_SCREEN_DPI);
        RECT workArea{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
        const int width = (std::min)(static_cast<int>(1100 * g_dpiScale), static_cast<int>(workArea.right - workArea.left));
        const int height = (std::min)(static_cast<int>(820 * g_dpiScale), static_cast<int>(workArea.bottom - workArea.top));
        g_hwnd = CreateWindowW(wc.lpszClassName, L"PARTY GUN SHIELD 負荷テスト", WS_OVERLAPPEDWINDOW,
            workArea.left + (workArea.right - workArea.left - width) / 2, workArea.top + (workArea.bottom - workArea.top - height) / 2,
            width, height, nullptr, nullptr, wc.hInstance, nullptr);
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
        io.IniFilename = nullptr;
        io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\meiryo.ttc", 18.0f * g_dpiScale, nullptr, io.Fonts->GetGlyphRangesJapanese());
        ImGui::StyleColorsDark();
        ImGui::GetStyle().ScaleAllSizes(g_dpiScale);
        ImGui::GetStyle().FrameRounding = 4.0f * g_dpiScale;
        ImGui_ImplWin32_Init(g_hwnd);
        ImGui_ImplDX11_Init(g_device, g_context);
        return true;
    }

    // 設定の欄(動いている間は変えられない)
    void DrawSettings(bool locked)
    {
        ImGui::SeparatorText("設定");
        ImGui::BeginDisabled(locked);
        static char host[64] = {};  // 入力欄の中身(最初の1回だけ、起動オプションを反映した設定から写す)
        static char room[8] = {};
        static bool filled = false;
        if (!filled)
        {
            snprintf(host, sizeof(host), "%s", g_config.host.c_str());
            snprintf(room, sizeof(room), "%s", g_config.roomCode.c_str());
            filled = true;
        }
        ImGui::SetNextItemWidth(200 * g_dpiScale);
        ImGui::InputText("送り先", host, sizeof(host));
        ImGui::SameLine();
        if (ImGui::SmallButton("Azure")) snprintf(host, sizeof(host), "20.194.224.87");
        ImGui::SameLine();
        if (ImGui::SmallButton("このPC")) snprintf(host, sizeof(host), "127.0.0.1");
        ImGui::SameLine(0.0f, 24 * g_dpiScale);
        ImGui::SetNextItemWidth(80 * g_dpiScale);
        ImGui::InputText("合言葉", room, sizeof(room), ImGuiInputTextFlags_CharsUppercase);
        g_config.host = host;
        g_config.roomCode = room;

        ImGui::TextUnformatted("1秒に送る回数");
        ImGui::SameLine();
        ImGui::RadioButton("60回(今のゲーム)", &g_config.sendRate, 60);
        ImGui::SameLine();
        ImGui::RadioButton("30回", &g_config.sendRate, 30);

        const float w = 90 * g_dpiScale;
        ImGui::SetNextItemWidth(w); ImGui::InputInt("最初の人数", &g_config.startBots); ImGui::SameLine();
        ImGui::SetNextItemWidth(w); ImGui::InputInt("増やす人数", &g_config.stepBots); ImGui::SameLine();
        ImGui::SetNextItemWidth(w); ImGui::InputInt("最大人数", &g_config.maxBots); ImGui::SameLine();
        ImGui::SetNextItemWidth(w); ImGui::InputInt("1段の秒数", &g_config.stepSeconds);
        g_config.startBots = std::clamp(g_config.startBots, 2, 500);
        g_config.stepBots = std::clamp(g_config.stepBots, 1, 100);
        g_config.maxBots = std::clamp(g_config.maxBots, g_config.startBots, 1000);
        g_config.stepSeconds = std::clamp(g_config.stepSeconds, 10, 300);

        ImGui::SetNextItemWidth(w); ImGui::InputFloat("快適の基準: 遅れ95%(ms)", &g_config.comfortDelayMs, 0, 0, "%.0f"); ImGui::SameLine();
        ImGui::SetNextItemWidth(w); ImGui::InputFloat("途切れ(%)", &g_config.comfortLossPercent, 0, 0, "%.1f"); ImGui::SameLine();
        float budget = static_cast<float>(g_config.budgetGB);
        ImGui::SetNextItemWidth(w); ImGui::InputFloat("受け取る量の上限(GB)", &budget, 0, 0, "%.1f");
        g_config.budgetGB = std::clamp(static_cast<double>(budget), 0.1, 50.0);
        ImGui::EndDisabled();

        // 段階テストで受け取る量の見積もり(Azureの送信は月100GBまで無料。超えると料金がかかる)
        const double estimate = EstimateGB(g_config);
        ImGui::TextColored(estimate > g_config.budgetGB ? kWarn : kDim,
            "最大人数まで全部進んだ時に受け取る量の見積もり: %.2f GB(上限 %.1f GBで止める)。Azureの送信は月100GBまで無料", estimate, g_config.budgetGB);
    }

    // 今の数字
    void DrawLive(const LiveStats& live)
    {
        ImGui::SeparatorText("今");
        ImGui::TextColored(kDim, "%s", live.phase.empty() ? "止まっている" : live.phase.c_str());
        if (ImGui::BeginTable("live", 4, ImGuiTableFlags_SizingStretchSame))
        {
            auto cell = [](const char* label, const ImVec4& color, const char* fmt, auto... values)
                {
                    ImGui::TableNextColumn();
                    ImGui::TextColored(kDim, "%s", label);
                    ImGui::SetWindowFontScale(1.35f);
                    ImGui::TextColored(color, fmt, values...);
                    ImGui::SetWindowFontScale(1.0f);
                };
            const int liveVerdict = live.delayP95 > g_config.comfortDelayMs || live.lossPercent > g_config.comfortLossPercent ? 2
                : live.delayP95 > g_config.comfortDelayMs * 0.66f ? 1 : 0;
            cell("つながっているbot", ImGui::GetStyle().Colors[ImGuiCol_Text], "%d / %d人", live.connectedBots, live.targetBots);
            cell("中継の遅れ 中央 / 95%", VerdictColor(liveVerdict), "%.0f / %.0f ms", live.delayP50, live.delayP95);
            cell("途切れ(50ms超の間)", live.lossPercent > g_config.comfortLossPercent ? kBad : ImGui::GetStyle().Colors[ImGuiCol_Text], "%.1f %%", live.lossPercent);
            cell("ENetの往復 平均 / 最大", ImGui::GetStyle().Colors[ImGuiCol_Text], "%.0f / %.0f ms", live.rttAvg, live.rttMax);
            cell("このPCが受け取る量", ImGui::GetStyle().Colors[ImGuiCol_Text], "%.2f Mbps", live.recvMbps);
            cell("このPCが送る量", ImGui::GetStyle().Colors[ImGuiCol_Text], "%.2f Mbps", live.sendMbps);
            cell("この道具のループ最長", live.toolLoopMs >= 20.0f ? kWarn : ImGui::GetStyle().Colors[ImGuiCol_Text], "%.1f ms", live.toolLoopMs);
            cell("受け取った量の合計", live.usedGB > g_config.budgetGB * 0.8 ? kWarn : ImGui::GetStyle().Colors[ImGuiCol_Text], "%.3f GB", live.usedGB);
            ImGui::EndTable();
        }

        // サーバー側の数字(見る用の接続で受け取る)
        if (live.serverKnown)
        {
            const ServerSummary& s = live.server;
            const bool heavy = s.cpuPercent >= 80.0f || s.loopMsMax >= 16.0f;
            ImGui::TextColored(heavy ? kBad : kGood, "サーバー: CPU %.0f%%  ループ最長 %.1fms  受信 %.2f Mbps  送信 %.2f Mbps",
                s.cpuPercent, s.loopMsMax, s.inBytesPerSec * 8.0f / 1e6f, s.outBytesPerSec * 8.0f / 1e6f);
        }
        else
        {
            ImGui::TextColored(kDim, "サーバーの数字: %s", live.server.watchState.empty() ? "テストを始めると、サーバーの様子も受け取る" : live.server.watchState.c_str());
        }
        ImGui::TextColored(kDim, "中継の遅れ = botが状態を送ってから、サーバーを通って他のbotに届くまで(このPCからサーバーへ行って戻る1往復と、サーバーの処理)");
    }

    // 段ごとの結果(グラフと表)
    void DrawSteps(const std::vector<StepResult>& steps, const std::string& conclusion)
    {
        ImGui::SeparatorText("段ごとの結果");
        if (steps.empty())
        {
            ImGui::TextColored(kDim, "まだ無い。「段階テストを始める」を押すと、人数を増やしながら1段ずつ測って、ここに並べる");
            return;
        }

        // グラフ: 人数ごとの遅れ(95%)と、サーバーの送信量
        std::vector<float> delays, traffic;
        for (const auto& s : steps)
        {
            delays.push_back(s.delayP95);
            traffic.push_back(s.serverOutMbps >= 0 ? s.serverOutMbps : s.recvMbps);
        }
        const float graphWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        const float maxDelay = std::max(g_config.comfortDelayMs * 1.2f, *std::max_element(delays.begin(), delays.end()) * 1.1f);
        const std::string delayLabel = "遅れ95%(段ごと、基準 " + std::to_string(static_cast<int>(g_config.comfortDelayMs)) + "ms)";
        ImGui::PlotLines("##delay", delays.data(), static_cast<int>(delays.size()), 0, delayLabel.c_str(), 0.0f, maxDelay, ImVec2(graphWidth, 90 * g_dpiScale));
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_PlotLines, kWarn);
        ImGui::PlotLines("##traffic", traffic.data(), static_cast<int>(traffic.size()), 0, "サーバーの送信量(Mbps、段ごと)", 0.0f,
            *std::max_element(traffic.begin(), traffic.end()) * 1.15f + 0.01f, ImVec2(graphWidth, 90 * g_dpiScale));
        ImGui::PopStyleColor();

        if (ImGui::BeginTable("steps", 11, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit,
            ImVec2(0.0f, std::max(120.0f * g_dpiScale, ImGui::GetContentRegionAvail().y - 60 * g_dpiScale))))
        {
            const char* headers[] = { "人数", "遅れ中央", "遅れ95%", "遅れ99%", "ENet往復", "途切れ", "受信Mbps", "サーバーCPU", "サーバーループ", "サーバー送信Mbps", "判定" };
            for (const char* h : headers) ImGui::TableSetupColumn(h);
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableHeadersRow();
            for (const auto& s : steps)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::Text("%d", s.bots);
                ImGui::TableNextColumn(); ImGui::Text("%.0fms", s.delayP50);
                ImGui::TableNextColumn(); ImGui::TextColored(s.delayP95 > g_config.comfortDelayMs ? kBad : ImGui::GetStyle().Colors[ImGuiCol_Text], "%.0fms", s.delayP95);
                ImGui::TableNextColumn(); ImGui::Text("%.0fms", s.delayP99);
                ImGui::TableNextColumn(); ImGui::Text("%.0fms", s.rttAvg);
                ImGui::TableNextColumn(); ImGui::TextColored(s.lossPercent > g_config.comfortLossPercent ? kBad : ImGui::GetStyle().Colors[ImGuiCol_Text], "%.1f%%", s.lossPercent);
                ImGui::TableNextColumn(); ImGui::Text("%.2f", s.recvMbps);
                ImGui::TableNextColumn(); if (s.serverCpu >= 0) ImGui::Text("%.0f%%", s.serverCpu); else ImGui::TextDisabled("-");
                ImGui::TableNextColumn(); if (s.serverLoopMs >= 0) ImGui::Text("%.1fms", s.serverLoopMs); else ImGui::TextDisabled("-");
                ImGui::TableNextColumn(); if (s.serverOutMbps >= 0) ImGui::Text("%.2f", s.serverOutMbps); else ImGui::TextDisabled("-");
                ImGui::TableNextColumn(); ImGui::TextColored(VerdictColor(s.verdict), "%s", VerdictText(s.verdict));
            }
            ImGui::EndTable();
        }
        if (!conclusion.empty())
        {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(kWarn, "%s", conclusion.c_str());
            ImGui::PopTextWrapPos();
        }
    }

    void DrawUi()
    {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("loadtest", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

        const bool running = g_engine.IsRunning();
        ImGui::TextColored(kDim, "画面を出さないbotをサーバーへつなぎ、人数を増やしながら「中継の遅れ」と「途切れ」(他の人の更新が50msより長くあいた時間の割合)を測る。快適の基準を超えた所で止まる");
        DrawSettings(running);

        // 操作
        ImGui::Spacing();
        ImGui::BeginDisabled(running);
        ImGui::PushStyleColor(ImGuiCol_Button, Rgb(200, 100, 40));
        if (ImGui::Button("段階テストを始める", ImVec2(220 * g_dpiScale, 36 * g_dpiScale)))
        {
            g_manualMode = false;
            g_savedFile.clear();
            g_engine.Start(g_config);
        }
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("流しっぱなしで始める", ImVec2(200 * g_dpiScale, 36 * g_dpiScale)))
        {
            g_manualMode = true;
            g_engine.StartManual(g_config, g_manualBots);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!running);
        if (ImGui::Button("止める(全員切る)", ImVec2(180 * g_dpiScale, 36 * g_dpiScale)))
        {
            g_engine.Stop();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("結果をCSVに保存", ImVec2(170 * g_dpiScale, 36 * g_dpiScale)))
        {
            g_savedFile = g_engine.SaveCsv();
        }
        // 流しっぱなしの人数(動かしながら変えられる)
        ImGui::SetNextItemWidth(260 * g_dpiScale);
        if (ImGui::SliderInt("流しっぱなしの人数", &g_manualBots, 0, 64) && running && g_manualMode)
        {
            g_engine.SetManualBots(g_manualBots);
        }
        if (!g_savedFile.empty())
        {
            ImGui::SameLine();
            ImGui::TextColored(kGood, "保存した: %s(この道具の隣)", g_savedFile.c_str());
        }

        DrawLive(g_engine.GetLive());
        DrawSteps(g_engine.GetSteps(), g_engine.GetConclusion());
        ImGui::End();
    }
}

// 起動オプション(画面を操作せずに測る時。動作確認の自動化にも使う)
//   --host IP  --port N  --room CODE  --rate 60|30  --start-bots N  --step N  --max N  --step-seconds S  --budget GB
//   --start            : 開いたらすぐ段階テストを始める
//   --exit-when-done   : 終わったら結果をCSVに保存して閉じる
namespace
{
    bool g_startNow = false;     // 開いたらすぐ始めるか
    bool g_exitWhenDone = false; // 終わったら閉じるか

    void ParseCommandLine()
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv == nullptr) return;
        auto narrow = [](const wchar_t* w) { std::string s; for (; *w; ++w) s += static_cast<char>(*w < 0x80 ? *w : '?'); return s; };
        for (int i = 1; i < argc; i++)
        {
            const std::wstring a = argv[i];
            const bool has = i + 1 < argc;
            if (a == L"--host" && has) g_config.host = narrow(argv[++i]);
            else if (a == L"--room" && has) g_config.roomCode = narrow(argv[++i]);
            else if (a == L"--port" && has) g_config.port = _wtoi(argv[++i]);  // サーバーのポート(部屋ごとに別のポートで並べた時)
            else if (a == L"--rate" && has) g_config.sendRate = _wtoi(argv[++i]);
            else if (a == L"--start-bots" && has) g_config.startBots = _wtoi(argv[++i]);
            else if (a == L"--step" && has) g_config.stepBots = _wtoi(argv[++i]);
            else if (a == L"--max" && has) g_config.maxBots = _wtoi(argv[++i]);
            else if (a == L"--step-seconds" && has) g_config.stepSeconds = _wtoi(argv[++i]);
            else if (a == L"--budget" && has) g_config.budgetGB = _wtof(argv[++i]);
            else if (a == L"--start") g_startNow = true;
            else if (a == L"--exit-when-done") g_exitWhenDone = true;
        }
        LocalFree(argv);
    }
}

int main()
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    timeBeginPeriod(1);  // botの送る間隔(60回/秒=16.7ms)を正確に守るため、待ちを1ミリ秒単位にする
    ParseCommandLine();

    if (!CreateToolWindow())
    {
        MessageBoxW(nullptr, L"負荷テストの画面を作れませんでした(DirectX 11が使えない可能性)", L"PARTY GUN SHIELD 負荷テスト", MB_ICONERROR);
        return 1;
    }
    if (g_startNow)
    {
        g_engine.Start(g_config);
    }
    bool wasRunning = g_startNow;  // 前のフレームで動いていたか(終わった瞬間を見つける)

    for (;;)
    {
        // 起動オプションで頼まれていれば、終わったら保存して閉じる
        const bool runningNow = g_engine.IsRunning();
        if (wasRunning && !runningNow && g_exitWhenDone)
        {
            g_savedFile = g_engine.SaveCsv();
            break;
        }
        wasRunning = runningNow;

        MSG msg;
        bool quit = false;
        while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) quit = true;
        }
        if (quit) break;
        if (IsIconic(g_hwnd))
        {
            Sleep(20);
            continue;
        }
        // 窓の大きさが変わったら、描く先を作り直す
        if (g_resizeWidth != 0 && g_resizeHeight != 0)
        {
            if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
            g_swapChain->ResizeBuffers(0, g_resizeWidth, g_resizeHeight, DXGI_FORMAT_UNKNOWN, 0);
            g_resizeWidth = g_resizeHeight = 0;
            CreateRenderTarget();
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

    g_engine.Stop();  // botを全員切ってから閉じる(サーバーの接続の枠をすぐ空ける)
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    if (g_rtv) g_rtv->Release();
    if (g_swapChain) g_swapChain->Release();
    if (g_context) g_context->Release();
    if (g_device) g_device->Release();
    timeEndPeriod(1);
    return 0;
}

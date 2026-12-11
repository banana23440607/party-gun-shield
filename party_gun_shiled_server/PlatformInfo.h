#pragma once
#include <cstdint>
#include <string>

// サーバーのプロセスが使っているメモリと、マシンの空き。管理画面の「メモリ」に出して、
// 何にどれだけ使っているか・どこを詰められるかを見る材料にする。どれもバイト
struct ProcessMemory
{
    uint64_t usedBytes = 0;     // 今、実際のメモリに載っている量(Windows: ワーキングセット / Linux: VmRSS)
    uint64_t peakBytes = 0;     // 起動してから一番多かった時(Windows: ピークのワーキングセット / Linux: VmHWM)
    uint64_t privateBytes = 0;  // このプロセスだけが確保した量(共有のDLL・ライブラリを除く。Windows: PrivateUsage / Linux: RssAnon)
    uint64_t machineTotal = 0;  // マシン全体のメモリ
    uint64_t machineAvail = 0;  // マシンで、まだ使える量
};

// サーバーがどこで動いているか(OS・CPUの種類・コア数・メモリ)を1行の文にする。
// AzureのLinux(画面無し)で動いていることを、手元の管理画面(--watch)と起動時のログで確かめられるようにするため
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

inline std::string DescribePlatform()
{
    // Windowsのバージョン(GetVersionExは互換のために古いバージョンを返すので、ntdllのRtlGetVersionで本当のバージョンを聞く)
    std::string os = "Windows";
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
    {
        if (auto rtlGetVersion = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion")))
        {
            OSVERSIONINFOW v{};
            v.dwOSVersionInfoSize = sizeof(v);
            if (rtlGetVersion(&v) == 0)
            {
                // ビルド番号22000以上はWindows 11(バージョンの番号はどちらも10のまま)
                os = (v.dwMajorVersion == 10 && v.dwBuildNumber >= 22000) ? "Windows 11" : "Windows " + std::to_string(v.dwMajorVersion);
                os += " (ビルド " + std::to_string(v.dwBuildNumber) + ")";
            }
        }
    }
    // CPUの種類とコア数
    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    const char* arch = (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64) ? "x64"
                     : (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) ? "arm64" : "x86";
    // メモリ
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    GlobalMemoryStatusEx(&mem);
    const double memGb = static_cast<double>(mem.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
    char memText[32];
    snprintf(memText, sizeof(memText), "%.1fGB", memGb);
    return os + " / " + arch + " / " + std::to_string(si.dwNumberOfProcessors) + "コア / メモリ " + memText;
}

#ifndef PSAPI_VERSION
#define PSAPI_VERSION 2  // GetProcessMemoryInfo を kernel32 の K32GetProcessMemoryInfo で使う(psapi.lib をリンクしなくてよい)
#endif
#include <psapi.h>

// 今のメモリの使い方(1秒ごとに呼ぶ。軽い)
inline ProcessMemory ReadProcessMemory()
{
    ProcessMemory m;
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
    {
        m.usedBytes = pmc.WorkingSetSize;
        m.peakBytes = pmc.PeakWorkingSetSize;
        m.privateBytes = pmc.PrivateUsage;
    }
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem))
    {
        m.machineTotal = mem.ullTotalPhys;
        m.machineAvail = mem.ullAvailPhys;
    }
    return m;
}

#else
#include <sys/utsname.h>
#include <unistd.h>
#include <fstream>
#include <cstdio>

inline std::string DescribePlatform()
{
    // ディストリビューションの名前(例: Ubuntu 24.04.1 LTS)は /etc/os-release の PRETTY_NAME
    std::string distro = "Linux";
    {
        std::ifstream f("/etc/os-release");
        std::string line;
        while (std::getline(f, line))
        {
            if (line.rfind("PRETTY_NAME=", 0) == 0)
            {
                distro = line.substr(12);
                if (distro.size() >= 2 && distro.front() == '"') distro = distro.substr(1, distro.size() - 2);  // 両端の " を外す
                break;
            }
        }
    }
    // カーネル(名前に azure が入っていればAzure用のカーネル)とCPUの種類
    utsname u{};
    std::string kernel, arch;
    if (uname(&u) == 0)
    {
        kernel = std::string(u.sysname) + " " + u.release;
        arch = u.machine;  // aarch64 = Arm、x86_64 = Intel/AMD
    }
    // コア数とメモリ(/proc/meminfo の MemTotal、kB)
    const long cores = sysconf(_SC_NPROCESSORS_ONLN);
    double memGb = 0.0;
    {
        std::ifstream f("/proc/meminfo");
        std::string key;
        long long kb = 0;
        while (f >> key >> kb)
        {
            if (key == "MemTotal:") { memGb = static_cast<double>(kb) / (1024.0 * 1024.0); break; }
            f.ignore(256, '\n');
        }
    }
    char memText[32];
    snprintf(memText, sizeof(memText), "%.1fGB", memGb);
    return distro + " / " + kernel + " / " + arch + " / " + std::to_string(cores) + "コア / メモリ " + memText;
}

// 今のメモリの使い方(1秒ごとに呼ぶ)。/proc/self/status と /proc/meminfo を1行ずつ読む(「キー: 数 kB」の形)
inline ProcessMemory ReadProcessMemory()
{
    ProcessMemory m;
    // 1行ずつ読んで、知りたいキーの数(kB)をバイトにして渡す(名前の行など数でない行は飛ばす)
    auto readKb = [](const char* path, auto&& onValue)
        {
            std::ifstream f(path);
            std::string line;
            while (std::getline(f, line))
            {
                char key[64] = {};
                unsigned long long kb = 0;
                if (std::sscanf(line.c_str(), "%63s %llu", key, &kb) == 2) onValue(std::string(key), kb * 1024ull);
            }
        };
    readKb("/proc/self/status", [&](const std::string& key, unsigned long long bytes)
        {
            if (key == "VmRSS:") m.usedBytes = bytes;
            else if (key == "VmHWM:") m.peakBytes = bytes;
            else if (key == "RssAnon:") m.privateBytes = bytes;
        });
    readKb("/proc/meminfo", [&](const std::string& key, unsigned long long bytes)
        {
            if (key == "MemTotal:") m.machineTotal = bytes;
            else if (key == "MemAvailable:") m.machineAvail = bytes;
        });
    return m;
}
#endif

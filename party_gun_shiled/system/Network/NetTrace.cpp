// 画面どうしの食い違いの記録(NetTrace)の中身。1つのファイルへ、行の種類ごとの形でCSVを書く
#include "NetTrace.h"
#include <Windows.h>
#include <cstdio>

namespace
{
    FILE* g_file = nullptr;  // 書いているファイル(記録しない時はnullptr)

    // 同じPCの全プロセスで同じになる時計(Windowsの時刻。マイクロ秒)
    long long NowMicros()
    {
        FILETIME ft{};
        GetSystemTimePreciseAsFileTime(&ft);
        const unsigned long long ticks = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;  // 100ナノ秒単位
        return static_cast<long long>(ticks / 10);
    }
}

namespace NetTrace
{
    // 前のファイルを閉じてから、path を書き込み用に開く(前の中身は消える)
    void Open(const std::wstring& path)
    {
        Close();
        if (_wfopen_s(&g_file, path.c_str(), L"w") != 0) g_file = nullptr;
        if (g_file) setvbuf(g_file, nullptr, _IOFBF, 1 << 16);  // 1行ずつ書き込まず、まとめて書く
    }

    bool Enabled() { return g_file != nullptr; }

    void Close()
    {
        if (g_file) fclose(g_file);
        g_file = nullptr;
    }

    void Mode(int me, bool referee)
    {
        if (g_file) fprintf(g_file, "M,%lld,%d,%d\n", NowMicros(), me, referee ? 1 : 0);
    }

    void Player(int me, int id, float x, float z)
    {
        if (g_file) fprintf(g_file, "P,%lld,%d,%d,%.3f,%.3f\n", NowMicros(), me, id, x, z);
    }

    void Bullet(int me, long long netId, float x, float y, float z)
    {
        if (g_file) fprintf(g_file, "B,%lld,%d,%lld,%.3f,%.3f,%.3f\n", NowMicros(), me, netId, x, y, z);
    }

    void Seen(int me, long long netId, int victimId)
    {
        if (g_file) fprintf(g_file, "S,%lld,%d,%lld,%d\n", NowMicros(), me, netId, victimId);
    }

    void PredictedParry(int me, long long netId)
    {
        if (g_file) fprintf(g_file, "R,%lld,%d,%lld\n", NowMicros(), me, netId);
    }

    void Gone(int me, long long netId)
    {
        if (g_file) fprintf(g_file, "G,%lld,%d,%lld\n", NowMicros(), me, netId);
    }

    void Decision(int me, int type, int senderId, int targetId, int cause)
    {
        if (g_file) fprintf(g_file, "D,%lld,%d,%d,%d,%d,%d\n", NowMicros(), me, type, senderId, targetId, cause);
    }

    void Flush()
    {
        if (g_file) fflush(g_file);
    }
}

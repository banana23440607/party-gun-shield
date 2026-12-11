#include "TestCheck.h"
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>  // コンソールの文字を UTF-8 にする(日本語の説明を化けさせない)

// 自動テストの入口。登録したテストを順に動かし、結果を1行ずつ出す。
// 使い方: party_gun_shiled_tests.exe [言葉]
//   言葉を渡すと、名前にその言葉を含むテストだけを動かす(例: BombRoll)
// 終了コード: 全部通れば0、1つでも失敗(NG)があれば1、絞り込みで1つも当たらなければ2
namespace
{
    int g_currentFailures = 0;  // 今動かしているテストの失敗の数
}

namespace PgsTest
{
    std::vector<TestCase>& Registry()
    {
        static std::vector<TestCase> tests;  // 登録したテスト(作る順に頼らないよう、ここで作る)
        return tests;
    }

    // ファイルの名前だけ(フォルダを除く)。失敗の表示を短くする
    static const char* ShortFile(const char* path)
    {
        const char* last = path;
        for (const char* p = path; *p; ++p)
        {
            if (*p == '\\' || *p == '/') last = p + 1;
        }
        return last;
    }

    void ReportFailure(const char* file, int line, const char* expr, const char* detail)
    {
        g_currentFailures++;
        std::printf("    失敗: %s(%d行) %s%s%s\n", ShortFile(file), line, expr, detail ? " ・ " : "", detail ? detail : "");
    }

    void ReportNearFailure(const char* file, int line, const char* exprA, const char* exprB, double a, double b, double tol)
    {
        g_currentFailures++;
        std::printf("    失敗: %s(%d行) %s = %.5f、期待 %s = %.5f(許す差 %.5f、実際の差 %.5f)\n",
            ShortFile(file), line, exprA, a, exprB, b, tol, a - b);
    }

    void ReportEqFailure(const char* file, int line, const char* exprA, const char* exprB, long long a, long long b)
    {
        g_currentFailures++;
        std::printf("    失敗: %s(%d行) %s = %lld、期待 %s = %lld\n", ShortFile(file), line, exprA, a, exprB, b);
    }
}

int main(int argc, char** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    const char* filter = (argc >= 2) ? argv[1] : nullptr;  // 名前の絞り込み(無ければ全部)

    int ran = 0;     // 動かした数
    int failed = 0;  // 失敗したテストの数
    for (const PgsTest::TestCase& t : PgsTest::Registry())
    {
        if (filter && std::strstr(t.name, filter) == nullptr) continue;
        ran++;
        g_currentFailures = 0;
        // 本体を動かす(思わぬ例外が出ても、ほかのテストは続ける)
        try
        {
            t.func();
        }
        catch (const std::exception& e)
        {
            PgsTest::ReportFailure(t.file, 0, "例外が出た", e.what());
        }
        catch (...)
        {
            PgsTest::ReportFailure(t.file, 0, "例外が出た", "(種類の分からない例外)");
        }
        const bool ok = (g_currentFailures == 0);
        if (!ok) failed++;
        std::printf("[%s] %s … %s\n", ok ? "OK" : "NG", t.name, t.description);
    }

    // まとめ
    if (ran == 0)
    {
        std::printf("当てはまるテストがありません(絞り込み: %s)\n", filter ? filter : "なし");
        return 2;
    }
    std::printf("\n%d 個中 %d 個通過・%d 個失敗\n", ran, ran - failed, failed);
    std::fflush(stdout);
    return (failed == 0) ? 0 : 1;
}

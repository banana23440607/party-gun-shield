#pragma once
#include <cmath>
#include <vector>

// 自動テストの小さな仕組み。外の道具(GoogleTest など)は使わず、テストの登録と CHECK マクロだけを自前で持つ。
//
// 書き方:
//   PGS_TEST(BombRollStopsAfterDistance, "9m/秒で転がすと約6.75m進んで止まる")
//   {
//       CHECK(条件);                      // 条件が偽なら失敗として記録する(テストは最後まで続ける)
//       CHECK_NEAR(実際の値, 期待の値, 許す差);  // 小数の比べ。食い違った時は両方の値を出す
//       CHECK_EQ(実際の値, 期待の値);         // 整数などの比べ
//   }
// 1つのテストの中で失敗が1つでもあれば、そのテストは「NG」。1つでもNGがあれば exe の終了コードは1になる
namespace PgsTest
{
    // 登録したテスト1つ分
    struct TestCase
    {
        const char* name;         // 関数の名前(英字。絞り込みに使う)
        const char* description;  // 何を確かめるか(日本語)
        const char* file;         // 書いてあるファイル
        void (*func)();           // 本体
    };

    // 登録したテストの一覧(ファイルをまたいで集めるので、関数の中の static にして作る順の問題を避ける)
    std::vector<TestCase>& Registry();

    // テストを一覧へ足す(PGS_TEST が static の変数として作る)
    struct Registrar
    {
        Registrar(const char* name, const char* description, const char* file, void (*func)())
        {
            Registry().push_back({ name, description, file, func });
        }
    };

    // 失敗を記録して表示する(detail は値の説明。無ければ nullptr)
    void ReportFailure(const char* file, int line, const char* expr, const char* detail);
    // 小数の比べで食い違った時の表示
    void ReportNearFailure(const char* file, int line, const char* exprA, const char* exprB, double a, double b, double tol);
    // 整数の比べで食い違った時の表示
    void ReportEqFailure(const char* file, int line, const char* exprA, const char* exprB, long long a, long long b);
}

// テストを1つ書いて登録する。name は英字の関数名、description は何を確かめるか(日本語)
#define PGS_TEST(name, description)                                                         \
    static void name();                                                                     \
    static PgsTest::Registrar name##_registrar(#name, description, __FILE__, &name);        \
    static void name()

// 条件が真であること
#define CHECK(cond)                                                                         \
    do { if (!(cond)) PgsTest::ReportFailure(__FILE__, __LINE__, #cond, nullptr); } while (0)

// 2つの小数の差が tol 以下であること
#define CHECK_NEAR(a, b, tol)                                                               \
    do {                                                                                    \
        const double pgsA_ = static_cast<double>(a);                                        \
        const double pgsB_ = static_cast<double>(b);                                        \
        if (!(std::fabs(pgsA_ - pgsB_) <= static_cast<double>(tol)))                        \
            PgsTest::ReportNearFailure(__FILE__, __LINE__, #a, #b, pgsA_, pgsB_, tol);      \
    } while (0)

// 2つの整数が等しいこと
#define CHECK_EQ(a, b)                                                                      \
    do {                                                                                    \
        const long long pgsA_ = static_cast<long long>(a);                                  \
        const long long pgsB_ = static_cast<long long>(b);                                  \
        if (pgsA_ != pgsB_) PgsTest::ReportEqFailure(__FILE__, __LINE__, #a, #b, pgsA_, pgsB_); \
    } while (0)

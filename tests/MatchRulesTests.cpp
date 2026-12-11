#include "TestCheck.h"
#include "TestHelpers.h"
#include "../shared/NetworkTypes.h"  // MatchRulesPacket(試合のルールを送る形)
#include "../shared/MatchRules.h"
#include "../shared/BalanceConfig.h"
#include <array>
#include <cstring>
#include <vector>

// 試合のルール(MatchRules)の送り受けのテスト。
// ホストが Capture で自分の値を並べて送り、受け取った人(ほかのクライアント・サーバーの審判)が Apply で書き戻す。
// 並び順は MatchRules.cpp の一覧だけで決まるので、「並べて → 送って → 読み直す」と同じ値に戻ることを確かめる。
// 本体の値(BalanceConfig など)を書き換えるので、どのテストも最後に元の値へ戻す
namespace
{
    // 今の値を全部並べて返す
    std::vector<float> CaptureAll()
    {
        std::vector<float> v(MATCH_RULES_VALUE_COUNT);
        v.resize(static_cast<size_t>(MatchRules::Capture(v.data(), MATCH_RULES_VALUE_COUNT)));
        return v;
    }

    // 元の値と見分けが付くように、1つずつ違う量をずらした値を作る
    std::vector<float> Shifted(const std::vector<float>& original)
    {
        std::vector<float> v = original;
        for (size_t i = 0; i < v.size(); i++) v[i] += 0.25f * static_cast<float>(i + 1);
        return v;
    }

    // 2つの並びが全部同じ値か(違った所の数を返す)
    int CountDiff(const std::vector<float>& a, const std::vector<float>& b)
    {
        if (a.size() != b.size()) return -1;
        int n = 0;
        for (size_t i = 0; i < a.size(); i++) if (a[i] != b[i]) n++;
        return n;
    }
}

PGS_TEST(MatchRulesFitPacket, "送る値の数が、送る形(MatchRulesPacket)の枠(128個)に収まっている")
{
    const auto values = CaptureAll();
    CHECK(!values.empty());
    // 枠ぴったりまで使っていると、足した値が黙って切り捨てられるので、空きがあることも確かめる
    CHECK(static_cast<int>(values.size()) < MATCH_RULES_VALUE_COUNT);
    // 枠より小さい数を渡すと、その数だけ並べる
    float few[3] = {};
    CHECK_EQ(MatchRules::Capture(few, 3), 3);
}

PGS_TEST(MatchRulesRoundTrip, "ホストの値を並べて送り、受け取った側で書き戻すと、全部同じ値になる")
{
    const std::vector<float> original = CaptureAll();  // 今の値(最後に戻す)
    const std::vector<float> hostValues = Shifted(original);

    // ① ホスト: 自分の値(hostValues)を並べて、送る形に入れ、バイトの並びにする
    MatchRules::Apply(hostValues.data(), static_cast<int>(hostValues.size()));
    MatchRulesPacket sent{};
    sent.magic = MATCH_RULES_MAGIC;
    sent.valueCount = MatchRules::Capture(sent.values, MATCH_RULES_VALUE_COUNT);
    std::array<unsigned char, sizeof(MatchRulesPacket)> wire{};
    std::memcpy(wire.data(), &sent, sizeof(MatchRulesPacket));

    // ② 受け取る側: 自分の値は元のまま(ホストとは違う)の所へ、届いたバイトを読み直して書き戻す
    MatchRules::Apply(original.data(), static_cast<int>(original.size()));
    CHECK_EQ(CountDiff(CaptureAll(), original), 0);
    MatchRulesPacket received{};
    std::memcpy(&received, wire.data(), sizeof(MatchRulesPacket));
    CHECK_EQ(received.magic, MATCH_RULES_MAGIC);
    CHECK_EQ(received.valueCount, static_cast<int>(hostValues.size()));
    MatchRules::Apply(received.values, received.valueCount);

    // ③ 受け取った側の値が、ホストの値と1つ残らず同じ
    CHECK_EQ(CountDiff(CaptureAll(), hostValues), 0);
    // 並びの最後(押し合いの速さの上限)が、本当に BalanceConfig へ書き戻されている
    CHECK_NEAR(BalanceConfig::contestedCaptureRateMax, hostValues.back(), 0.0f);

    // 元に戻す
    MatchRules::Apply(original.data(), static_cast<int>(original.size()));
    CHECK_EQ(CountDiff(CaptureAll(), original), 0);
}

PGS_TEST(MatchRulesPartialApply, "数が足りない(古いゲームから届いた)時は、届いた分だけ書き戻し、残りは自分の値のまま")
{
    const std::vector<float> original = CaptureAll();
    const std::vector<float> shifted = Shifted(original);

    // 前の3つだけ届いた
    MatchRules::Apply(shifted.data(), 3);
    const std::vector<float> now = CaptureAll();
    CHECK(now.size() == original.size());
    if (now.size() == original.size())
    {
        for (size_t i = 0; i < now.size(); i++) CHECK_NEAR(now[i], (i < 3) ? shifted[i] : original[i], 0.0f);
    }

    // 枠いっぱい(128個)届いても、一覧にある分だけ書き戻す(はみ出して書かない)
    std::vector<float> full(MATCH_RULES_VALUE_COUNT, 0.0f);
    for (size_t i = 0; i < original.size(); i++) full[i] = original[i];
    for (size_t i = original.size(); i < full.size(); i++) full[i] = 12345.0f;
    MatchRules::Apply(full.data(), MATCH_RULES_VALUE_COUNT);
    CHECK_EQ(CountDiff(CaptureAll(), original), 0);
}

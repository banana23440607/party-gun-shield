#include "Random.h"
#include <random>
#include <chrono>
#include <cmath>   // std::nextafter(1 より小さい一番大きい小数)

namespace
{
    // ゲームの乱数の本体。関数の中のstatic変数なので、最初に呼ばれた時に1回だけ作られる
    // (グローバル変数にすると、ほかのファイルの初期化より先か後かが決まらず、起動中に使うと危ないため)
    std::mt19937& Engine()
    {
        static std::mt19937 engine = []()
            {
                std::random_device device;  // OSの乱数(起動ごとに違う)
                const auto now = static_cast<unsigned int>(std::chrono::steady_clock::now().time_since_epoch().count());  // 念のため時刻も混ぜる
                std::seed_seq seeds{ device(), device(), now };
                return std::mt19937(seeds);
            }();
        return engine;
    }
}

namespace Random
{
    float Float01()
    {
        // MSVC の uniform_real_distribution<float> は、丸めの都合でまれに 1.0f ちょうどを返すことがある(知られた不具合)。
        // 「0以上1未満」の約束を守るため、1.0f になった時は 1 より小さい一番大きい値にする
        const float v = std::uniform_real_distribution<float>(0.0f, 1.0f)(Engine());
        return (v < 1.0f) ? v : std::nextafter(1.0f, 0.0f);
    }

    float Range(float lo, float hi)
    {
        return std::uniform_real_distribution<float>(lo, hi)(Engine());
    }

    int Int(int count)
    {
        if (count <= 1) return 0;
        return std::uniform_int_distribution<int>(0, count - 1)(Engine());  // 偏りの無い0〜count-1(rand() % count は偏る)
    }

    unsigned int UInt()
    {
        return static_cast<unsigned int>(Engine()());
    }
}

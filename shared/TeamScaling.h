#pragma once

// 人数補正。
// 最大8人で、陣営は自由に選べる(1対7のような偏りもある)ので、人数の少ない陣営の1人1人を強くして釣り合いを取る。
// 人数比 r = 銃の陣営の人数 / 盾の陣営の人数 (1/7〜7) に対し、各値を「基準値(1対1の時の値) × r^指数」で決め、上下限で切る。
// 指数がプラスなら銃の陣営が多いほど大きく、マイナスなら小さくなる。復活までの時間など、ここに無い値は人数に関係なく同じ。
//
// 人数はホストが試合開始を押した瞬間に数え、PlayerStateで全員に配る(全員が同じ人数から同じ値を計算する)。
// 実際の値(BalanceConfig)への反映は試合開始の暗転の中で行い、試合中に誰かが切断しても計算し直さない
namespace TeamScaling
{
    // 人数で変わる項目
    enum class Param
    {
        ShieldMaxDurability,     // 盾の最大耐久値
        ShieldBlockDamage,       // ブロック1回で減る耐久値
        GuardHalfAngleDeg,       // ガードが防げる範囲(正面から左右それぞれの角度。度)
        ParryChargeTime,         // パリィゲージが満タンになるまでの時間(秒。パリィゲージは無くなったので、今は使っていない)
        ParryCounterDamage,      // パリィの反撃ダメージ(HPで倒していた頃の値。今は使っていない)
        BulletHitDamage,         // 弾のダメージ(HPで倒していた頃の値。今は使っていない)
        MagazineSize,            // 弾倉の弾数
        ReloadTime,              // リロード時間(秒)
        FireCooldown,            // 発射間隔(秒)
        CaptureRatePerAttacker,  // 拠点の中にいる銃の陣営1人あたりの制圧の速さ(%/秒)
        Count                    // 項目の数
    };

    // 1項目の基準値・指数・上下限(F1の「人数補正」タブで書き換えられ、試合のルールとしてホストから配る)
    struct Entry
    {
        const char* label;  // F1での表示名
        float base;         // 1対1の時の値
        float exponent;     // 人数比に掛ける指数
        float minValue;     // 補正後の下限
        float maxValue;     // 補正後の上限
        bool  integer;      // 整数に丸める項目か(弾倉の弾数)
    };

    Entry& Get(Param p);  // その項目の設定(書き換えられるよう参照で返す)

    // 銃の陣営・盾の陣営の人数(それぞれ1未満は1として扱う)から、その項目の補正後の値を求める
    float Value(Param p, int gunCount, int shieldCount);

    // 補正後の値をBalanceConfigへ書き込む。以後Reapply()はこの人数で計算し直す
    void Apply(int gunCount, int shieldCount);
    // 基準値・指数を変えた時に、最後にApplyした人数で計算し直す
    void Reapply();
    int AppliedGunCount();     // 最後にApplyした銃の陣営の人数
    int AppliedShieldCount();  // 最後にApplyした盾の陣営の人数

    // 基準値・指数・上下限を既定に戻す(反映はReapplyで)
    void ResetToDefault();
}

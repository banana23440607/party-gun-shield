#pragma once
#include "../system/Core/commontypes.h"

// 1フレーム分の入力。人の操作でもBotの考えでも、最後はこの形にまとめてPlayerへ渡す。
// ボタンは「押している間ずっとtrue」の値で渡し、押した瞬間かどうかはPlayer側で前のフレームと比べて決める
struct PlayerIntent
{
    Vector2 moveAxis{};             // x:左右(-1..1) y:前後(-1..1)。WASD相当
    float   lookYawDelta = 0.0f;    // 視点の左右の角度の増分(ラジアン)。そのままPlayerのyawに足す(感度は作る側で掛けておく)
    float   lookPitchDelta = 0.0f;  // 視点の上下の角度の増分(ラジアン)。Playerはpitchから引く(プラスで見上げる)
    bool    fireDown = false;       // 撃つボタン(左クリック・RT。盾を持っている時はガード)を押しているか
    bool    reloadDown = false;     // リロードのボタン(R・パッドのX)を押しているか。銃を持っている時に弾倉を満タンにする
    bool    dashDown = false;       // ダッシュのボタン(Shift・パッドのRB)を押しているか。実際にダッシュが発動するかはPlayer側で
                                     // 「移動中かどうか」「ダッシュ残量があるか」も見て判定する
    // 武器の持ち替え(どちらの陣営も銃と盾を持つ)
    bool    switchWeaponDown = false;  // 武器を持ち替えるボタン(Q・ホイール・パッドのY)を押しているか。押した瞬間にもう一方へ持ち替える
    int     selectWeapon = -1;         // このフレームで直接選んだ武器(0=銃, 1=盾。1・2キー)。-1なら選んでいない
    bool    shotModeDown = false;      // 撃つ向き(まっすぐ⇔山なり)を切り替えるボタン(E・パッドのLB)を押しているか
    bool    tackleDown = false;        // 突進のボタン(右クリック・パッドのLT)を押しているか。盾の陣営が盾を持っている時に、押した瞬間に突進する
};

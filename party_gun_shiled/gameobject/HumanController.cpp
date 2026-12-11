#include "HumanController.h"
#include "../system/Input/Inputmanager.h"
#include <chrono>
#include <cmath>

void HumanController::Update(uint64_t /*delta*/)
{
    // パッドのスティックは「傾き×時間」で視点を回すので、実時間の1フレームの長さを測っておく。
    // ゲームの時間(delta)はヒットストップや倍速で止まったり速くなったりするため、視点の速さが変わらないよう使わない
    const long long nowMicros = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    m_frameSeconds = (m_lastUpdateMicros == 0) ? 0.0f
        : std::fmin(0.1f, static_cast<float>(nowMicros - m_lastUpdateMicros) / 1000000.0f);  // 引っかかった時に一気に回らないよう0.1秒で頭打ち
    m_lastUpdateMicros = nowMicros;

    // マウスホイールは「回した」という1回きりの合図なので、回したフレームだけ持ち替えボタンを押した扱いにし、
    // 次のフレームは必ず離した扱いに戻す(続けて回しても、1フレームおきに持ち替えが届くようにする)
    m_wheelSwitchPulse = m_inputEnabled && !m_wheelSwitchPulse && m_pendingWheel != 0.0f;
    m_pendingWheel = 0.0f;
}

PlayerIntent HumanController::GetIntent() const
{
    PlayerIntent intent{};

    // カーソル表示中(Esc中)は操作を受け付けない(空のintentを返す)
    if (!m_inputEnabled)
    {
        return intent;
    }

    auto& input = CInputManager::GetInstance();
    const CGamepad& pad = CGamepad::GetInstance();

    // WASDキー入力を移動軸に変換
    if (input.IsKeyPressed(DIK_W)) intent.moveAxis.y += 1.0f;
    if (input.IsKeyPressed(DIK_S)) intent.moveAxis.y -= 1.0f;
    if (input.IsKeyPressed(DIK_A)) intent.moveAxis.x -= 1.0f;
    if (input.IsKeyPressed(DIK_D)) intent.moveAxis.x += 1.0f;

    // パッドの左スティックも移動に足す。キーと同時に入れても速くならないよう、長さを1までに抑える
    intent.moveAxis.x += pad.GetLeftX();
    intent.moveAxis.y += pad.GetLeftY();
    const float moveLength = std::sqrt(intent.moveAxis.x * intent.moveAxis.x + intent.moveAxis.y * intent.moveAxis.y);
    if (moveLength > 1.0f)
    {
        intent.moveAxis.x /= moveLength;
        intent.moveAxis.y /= moveLength;
    }

    // マウス移動量を、感度・反転設定を反映した視点デルタに変換する
    float mouseDeltaX = static_cast<float>(input.GetMouseDeltaX());
    float mouseDeltaY = static_cast<float>(input.GetMouseDeltaY());
    const float mouseScale = m_mouseSensitivity * m_mouseLookSpeed;  // 標準の感度 × 遊ぶ人が選んだ倍率
    intent.lookYawDelta = mouseDeltaX * mouseScale * (m_invertX ? -1.0f : 1.0f);
    intent.lookPitchDelta = mouseDeltaY * mouseScale * (m_invertY ? -1.0f : 1.0f);

    // 左クリック/RT=撃つ(盾を持っている時はガード)。右クリック/LTは盾の突進だけに使う(下の tackleDown)
    intent.fireDown = input.IsMousePressed(CInputManager::MOUSE_LEFT) || pad.IsPressed(CGamepad::RT);

    // パッドの右スティックで視点を回す。傾きを2乗して、少し倒した時はゆっくり、倒し切ると速く回るようにする(細かく狙いやすい)。
    // 上下はマウスと同じ向きの決まり(反転設定も同じ意味)になるよう、スティックの上をマウスを上へ動かしたのと同じに扱う
    float stickX = pad.GetRightX();
    float stickY = pad.GetRightY();
    const float stickLength = std::sqrt(stickX * stickX + stickY * stickY);
    if (stickLength > 0.0f)
    {
        const float curved = stickLength * stickLength;
        stickX = stickX / stickLength * curved;
        stickY = stickY / stickLength * curved;
        const float scale = m_padLookSpeed * m_frameSeconds;
        intent.lookYawDelta += stickX * kPadYawSpeed * scale * (m_invertX ? -1.0f : 1.0f);
        intent.lookPitchDelta += -stickY * kPadPitchSpeed * scale * (m_invertY ? -1.0f : 1.0f);
    }

    // R/X=リロード(銃を持っている時だけ効く。判定はPlayer側)
    intent.reloadDown = input.IsKeyPressed(DIK_R) || pad.IsPressed(CGamepad::X);

    // パリィは専用のボタンを使わず、ガードを出した瞬間に出る(撃つボタンで盾を出した瞬間)

    // Shift/パッドのRB=ダッシュ。どちらも押している間だけ走る(パッドは、右の親指を視点のスティックから離さずに押せるよう、人差し指のRBにした)。
    // 実際に発動するか(移動中か、残量があるか)はPlayer側で判定する
    intent.dashDown = input.IsKeyPressed(DIK_LSHIFT) || pad.IsPressed(CGamepad::RB);

    // 突進(盾の陣営が盾を持っている時): キーボードは右クリック、パッドはLT。それ以外の時は何も起きない
    // (ダッシュ(Shift・RB)と同じボタンだと操作しにくいので分けた。キーボードとパッドで、撃つボタンと対になる側にそろえた)
    intent.tackleDown = input.IsMousePressed(CInputManager::MOUSE_RIGHT) || pad.IsPressed(CGamepad::LT);

    // 武器の持ち替え: Q・マウスホイール・パッドのYで、もう一方の武器へ。1・2キーで銃・盾を直接選ぶ
    intent.switchWeaponDown = input.IsKeyPressed(DIK_Q) || pad.IsPressed(CGamepad::Y) || m_wheelSwitchPulse;
    if (input.IsKeyTriggered(DIK_1)) intent.selectWeapon = 0;
    else if (input.IsKeyTriggered(DIK_2)) intent.selectWeapon = 1;

    // E・パッドのLB=撃つ向き(まっすぐ⇔山なり)の切り替え(銃の陣営の得意技。使えるかはPlayer側で判定する)
    intent.shotModeDown = input.IsKeyPressed(DIK_E) || pad.IsPressed(CGamepad::LB);
    return intent;
}

#pragma once
//==============================================================================
// CGamepad.h
//   Xbox のパッド(XInput)を読む。つながっているうち、最初に見つかった1つだけを使う。
//   ・ボタンの「押されているか」「押した瞬間」
//   ・左右のスティック(遊びを差し引いて 0〜1 に直した値)とトリガー(0〜1)
//   ・振動(強さと長さを指定して鳴らし、時間が来たら自分で止める)
//   CInputManager::Update() が毎フレーム呼ぶので、使う側は GetInstance() で読むだけでよい
//==============================================================================
#include <windows.h>
#include <Xinput.h>
#include <cmath>
#pragma comment(lib, "xinput.lib")

class CGamepad
{
public:
    // ボタン(XInputのビットに名前を付けたもの。LT/RTはアナログなので、しきい値を超えたら押した扱いにして同じ並びに入れる)
    enum Button
    {
        A = 0, B, X, Y,
        LB, RB, LT, RT,
        Back,    // ビュー(≡の左の小さいボタン)
        Start,   // メニュー(≡)
        LStick,  // 左スティック押し込み
        RStick,  // 右スティック押し込み
        DUp, DDown, DLeft, DRight,
        ButtonCount
    };

    static CGamepad& GetInstance()
    {
        static CGamepad instance;
        return instance;
    }

    // 毎フレーム1回呼ぶ。nowMsはGetTickCount()の値(振動の残り時間を数えるのに使う)
    void Update(DWORD nowMs)
    {
        // パッドはWindows全体で1つなので、デモでゲームの窓を何枚も並べると全部の窓が同じパッドを読んでしまう。
        // 自分の窓が手前(操作中)の時だけ読み、それ以外は何も押されていない扱いにする(振動も止める)
        DWORD foregroundPid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
        if (foregroundPid != GetCurrentProcessId())
        {
            if (m_rumbleUntilMs != 0) StopRumble();
            ClearState();
            return;
        }

        // つながっていない時は、数秒おきにだけ探し直す(つながっていない番号へのXInputGetStateは遅いことがあるため)
        if (m_index < 0)
        {
            if (nowMs - m_lastScanMs < 2000 && m_lastScanMs != 0)
            {
                ClearState();
                return;
            }
            m_lastScanMs = nowMs;
            for (DWORD i = 0; i < XUSER_MAX_COUNT; i++)
            {
                XINPUT_STATE probe{};
                if (XInputGetState(i, &probe) == ERROR_SUCCESS)
                {
                    m_index = static_cast<int>(i);
                    break;
                }
            }
            if (m_index < 0)
            {
                ClearState();
                return;
            }
        }

        XINPUT_STATE state{};
        if (XInputGetState(static_cast<DWORD>(m_index), &state) != ERROR_SUCCESS)
        {
            // 抜かれた: 状態を空にして、次からまた探す
            m_index = -1;
            m_lastScanMs = nowMs;
            ClearState();
            return;
        }

        const XINPUT_GAMEPAD& pad = state.Gamepad;
        m_leftTrigger = pad.bLeftTrigger / 255.0f;
        m_rightTrigger = pad.bRightTrigger / 255.0f;
        ApplyDeadZone(pad.sThumbLX, pad.sThumbLY, kLeftDeadZone, m_leftX, m_leftY);
        ApplyDeadZone(pad.sThumbRX, pad.sThumbRY, kRightDeadZone, m_rightX, m_rightY);

        // 前フレームの状態を残してから、今の状態を入れる
        for (int i = 0; i < ButtonCount; i++) m_prev[i] = m_now[i];
        const WORD b = pad.wButtons;
        m_now[A] = (b & XINPUT_GAMEPAD_A) != 0;
        m_now[B] = (b & XINPUT_GAMEPAD_B) != 0;
        m_now[X] = (b & XINPUT_GAMEPAD_X) != 0;
        m_now[Y] = (b & XINPUT_GAMEPAD_Y) != 0;
        m_now[LB] = (b & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
        m_now[RB] = (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
        m_now[LT] = m_leftTrigger >= kTriggerThreshold;
        m_now[RT] = m_rightTrigger >= kTriggerThreshold;
        m_now[Back] = (b & XINPUT_GAMEPAD_BACK) != 0;
        m_now[Start] = (b & XINPUT_GAMEPAD_START) != 0;
        m_now[LStick] = (b & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
        m_now[RStick] = (b & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;
        m_now[DUp] = (b & XINPUT_GAMEPAD_DPAD_UP) != 0;
        m_now[DDown] = (b & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
        m_now[DLeft] = (b & XINPUT_GAMEPAD_DPAD_LEFT) != 0;
        m_now[DRight] = (b & XINPUT_GAMEPAD_DPAD_RIGHT) != 0;

        // 何か触ったか(画面のボタン表示を、キーボードとパッドのどちらに合わせるかに使う)
        m_touchedThisFrame = false;
        for (int i = 0; i < ButtonCount; i++)
        {
            if (m_now[i] && !m_prev[i]) m_touchedThisFrame = true;
        }
        if (std::fabs(m_leftX) + std::fabs(m_leftY) + std::fabs(m_rightX) + std::fabs(m_rightY) > 0.3f) m_touchedThisFrame = true;

        // 振動の時間が来たら止める
        if (m_rumbleUntilMs != 0 && static_cast<LONG>(nowMs - m_rumbleUntilMs) >= 0)
        {
            SendRumble(0.0f, 0.0f);
            m_rumbleUntilMs = 0;
        }
    }

    bool  IsConnected() const { return m_index >= 0; }                            // パッドがつながっているか
    bool  IsPressed(Button btn) const { return m_now[btn]; }                      // 押されているか(押しっぱなしの間 true)
    bool  IsTriggered(Button btn) const { return m_now[btn] && !m_prev[btn]; }    // 押した瞬間だけ true
    float GetLeftX() const { return m_leftX; }    // 左スティック 左右(-1〜1、右が+)
    float GetLeftY() const { return m_leftY; }    // 左スティック 上下(-1〜1、上が+)
    float GetRightX() const { return m_rightX; }  // 右スティック 左右
    float GetRightY() const { return m_rightY; }  // 右スティック 上下
    bool  WasTouchedThisFrame() const { return m_touchedThisFrame; }  // 今フレーム、ボタンを押したかスティックを倒したか

    // 振動させる。low=左の重いモーター、high=右の軽いモーター(どちらも0〜1)、seconds=長さ。
    // 強さには設定の倍率(scale、0なら振動しない)を掛ける。今鳴っている振動より弱いものは、強い方を優先して上書きしない
    void Rumble(float low, float high, float seconds, float scale, DWORD nowMs)
    {
        DWORD foregroundPid = 0;  // 手前の窓のプロセス(自分の窓が手前でない時は震わせない。デモで窓を並べた時、操作していない窓の出来事で震えないように)
        GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
        if (m_index < 0 || scale <= 0.0f || foregroundPid != GetCurrentProcessId()) return;
        low *= scale;
        high *= scale;
        const bool busy = (m_rumbleUntilMs != 0 && static_cast<LONG>(nowMs - m_rumbleUntilMs) < 0);
        if (busy && low + high < m_rumbleLevel) return;
        SendRumble(low, high);
        m_rumbleLevel = low + high;
        m_rumbleUntilMs = nowMs + static_cast<DWORD>(seconds * 1000.0f);
        if (m_rumbleUntilMs == 0) m_rumbleUntilMs = 1;  // 0は「鳴っていない」の印なので避ける
    }

    // 振動をすぐ止める(シーンを抜ける時など、鳴りっぱなしにしないため)
    void StopRumble()
    {
        if (m_index >= 0) SendRumble(0.0f, 0.0f);
        m_rumbleUntilMs = 0;
        m_rumbleLevel = 0.0f;
    }

private:
    CGamepad() = default;
    CGamepad(const CGamepad&) = delete;
    CGamepad& operator=(const CGamepad&) = delete;

    static constexpr float kLeftDeadZone = 7849.0f / 32767.0f;   // 左スティックの遊び(XInputの推奨値)。これより小さい傾きは0にする
    static constexpr float kRightDeadZone = 8689.0f / 32767.0f;  // 右スティックの遊び(同上)
    static constexpr float kTriggerThreshold = 0.35f;            // トリガーをこれ以上引いたら「押した」にする

    // スティックの遊びを丸く差し引いて、遊びの外側を0〜1に引き伸ばす(遊びのすぐ外で急に0.24から始まらないように)
    static void ApplyDeadZone(SHORT rawX, SHORT rawY, float deadZone, float& outX, float& outY)
    {
        const float x = std::fmax(-1.0f, rawX / 32767.0f);
        const float y = std::fmax(-1.0f, rawY / 32767.0f);
        const float len = std::sqrt(x * x + y * y);  // 傾きの大きさ
        if (len <= deadZone)
        {
            outX = outY = 0.0f;
            return;
        }
        const float scaled = std::fmin(1.0f, (len - deadZone) / (1.0f - deadZone));  // 遊びを除いた傾き(0〜1)
        outX = x / len * scaled;
        outY = y / len * scaled;
    }

    // 何も押されていない状態にする(つながっていない時・自分の窓が手前でない時)
    void ClearState()
    {
        for (int i = 0; i < ButtonCount; i++) { m_prev[i] = m_now[i]; m_now[i] = false; }
        m_leftX = m_leftY = m_rightX = m_rightY = 0.0f;
        m_leftTrigger = m_rightTrigger = 0.0f;
        m_touchedThisFrame = false;
    }

    // 振動の強さ(左右のモーター、0〜1)をパッドに送る
    void SendRumble(float low, float high)
    {
        XINPUT_VIBRATION vib{};
        vib.wLeftMotorSpeed = static_cast<WORD>(std::fmin(1.0f, std::fmax(0.0f, low)) * 65535.0f);
        vib.wRightMotorSpeed = static_cast<WORD>(std::fmin(1.0f, std::fmax(0.0f, high)) * 65535.0f);
        XInputSetState(static_cast<DWORD>(m_index), &vib);
    }

    int   m_index = -1;              // 使っているパッドの番号(0〜3)。-1ならつながっていない
    DWORD m_lastScanMs = 0;          // 最後にパッドを探した時刻(GetTickCount() のミリ秒)
    bool  m_now[ButtonCount]{};      // 今フレーム押されているか
    bool  m_prev[ButtonCount]{};     // 前フレーム押されていたか
    float m_leftX = 0.0f, m_leftY = 0.0f;    // 左スティック(遊びを差し引いた値)
    float m_rightX = 0.0f, m_rightY = 0.0f;  // 右スティック(同上)
    float m_leftTrigger = 0.0f;      // LTの引き具合(0〜1)
    float m_rightTrigger = 0.0f;     // RTの引き具合(0〜1)
    bool  m_touchedThisFrame = false;  // 今フレーム、ボタンを押したかスティックを倒したか
    DWORD m_rumbleUntilMs = 0;       // 振動を止める時刻(ミリ秒。0なら鳴っていない)
    float m_rumbleLevel = 0.0f;      // 今鳴っている振動の強さ(左右の合計。弱い振動で上書きしないために使う)
};

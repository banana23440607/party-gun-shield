#pragma once
#include "IPlayerController.h"

// 実際のマウス・キーボードとXboxのパッドの入力を、PlayerIntentに変換するコントローラー(どちらで操作してもよく、同時に使っても合わさる)
class HumanController : public IPlayerController
{
public:
    void Update(uint64_t delta) override;  // 1フレームの実時間を測り、ホイールの持ち替えの合図を作る
    PlayerIntent GetIntent() const override;  // マウス・キーボード・パッドの今の様子を、1フレーム分の入力にまとめる

    // マウス感度の取得・調整（ImGuiのデバッグパネルから呼ぶ）
    float GetMouseSensitivity() const { return m_mouseSensitivity; }
    void SetMouseSensitivity(float sensitivity) { m_mouseSensitivity = sensitivity; }

    // マウス反転設定の取得・切替（ImGuiのデバッグパネルから呼ぶ）
    bool IsInvertX() const { return m_invertX; }
    void SetInvertX(bool invert) { m_invertX = invert; }
    bool IsInvertY() const { return m_invertY; }
    void SetInvertY(bool invert) { m_invertY = invert; }

    // 調整値の保存・読み込み(TuningStore)用に、設定の実体へのアドレスを渡す
    float* MouseSensitivityPtr() { return &m_mouseSensitivity; }
    bool*  InvertXPtr() { return &m_invertX; }
    bool*  InvertYPtr() { return &m_invertY; }

    // 入力の有効/無効切替（カーソル表示中は無効にするため、GameSceneから呼ぶ）
    void SetInputEnabled(bool enabled) { m_inputEnabled = enabled; }

    // パッドの右スティックで視点を回す速さの倍率(ロビーのオプションの値を、GameSceneが毎フレーム反映する)
    void SetPadLookSpeed(float speed) { m_padLookSpeed = speed; }
    // マウスで視点を回す速さの倍率(オプションの値を、GameSceneが毎フレーム反映する)。標準の感度(m_mouseSensitivity)に掛ける
    void SetMouseLookSpeed(float speed) { m_mouseLookSpeed = speed; }

    // マウスホイールを回した量(GameSceneがImGuiの受け取った値を毎フレーム渡す。0以外なら武器を持ち替える)
    void SetMouseWheel(float wheel) { if (wheel != 0.0f) m_pendingWheel = wheel; }

private:
    // パッドの視点の速さ(倍率1.0の時、スティックを倒し切った時の1秒あたりの回転量。ラジアン)
    static constexpr float kPadYawSpeed = 3.2f;     // 左右(約180度/秒)
    static constexpr float kPadPitchSpeed = 2.0f;   // 上下(左右より遅くして、狙いを上下にぶらしにくくする)

    float m_padLookSpeed = 1.0f;        // パッドの視点の速さの倍率
    float m_frameSeconds = 0.0f;        // 直前のフレームの実時間(秒)。スティックの傾きを「1フレームの回転量」に直すのに使う
    long long m_lastUpdateMicros = 0;   // 前回Update()した時刻(マイクロ秒)
    float m_pendingWheel = 0.0f;        // まだ持ち替えに使っていない、マウスホイールを回した量
    bool  m_wheelSwitchPulse = false;   // このフレーム、ホイールで持ち替えボタンを押した扱いにするか

    float m_mouseSensitivity = 0.003f;  // マウス移動量に掛ける感度係数(標準。F1の調整値 camera.sensitivity)
    float m_mouseLookSpeed = 1.0f;      // 遊ぶ人がオプションで選んだ、マウスの視点の速さの倍率
    bool  m_invertX = false;            // マウス左右方向の反転設定
    bool  m_invertY = true;             // マウス上下方向の反転設定（デフォルトON）
    bool  m_inputEnabled = true;        // 入力を受け付けるかどうか(カーソル非表示中=ゲーム操作中のみtrue)
};

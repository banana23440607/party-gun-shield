#include "InputDeviceStatus.h"
#include "CGamepad.h"
#include "../UI/DebugUI.h"
#include "../UI/PopUI.h"
#include "../Network/GameSession.h"  // デモの Bot が動かす窓では知らせを出さない
#include "../imgui/imgui.h"
#include <windows.h>
#include <cstdlib>  // _dupenv_s
#include <vector>

namespace
{
    constexpr unsigned long kCheckIntervalMs = 1000;  // 機器を数え直す間(ミリ秒)
    constexpr unsigned long kPadLostShowMs = 4000;    // パッドが外れた知らせを出す長さ(ミリ秒)

    bool s_directInputFailed = false;  // キーボード・マウスの読み取りの準備に失敗したか
    bool s_hasKeyboard = true;         // キーボードがつながっているか(最初の数え直しまでは、ある物として扱う)
    bool s_hasMouse = true;            // マウスがつながっているか
    bool s_hadPad = false;             // 前のフレームにパッドがつながっていたか
    unsigned long s_lastCheckMs = 0;   // 最後に数え直した時刻
    bool s_checked = false;            // 1回でも数え直したか
    unsigned long s_padLostAtMs = 0;   // パッドが外れた時刻
    bool s_padLost = false;            // パッドが外れた知らせを出している途中か
    unsigned long s_nowMs = 0;         // 今の時刻(Draw で使う)

    // つながっているキーボードの数(Windows の「生の入力」の機器一覧から数える。ノートパソコンでは本体のキーボードも入る)
    int CountKeyboards()
    {
        UINT count = 0;
        if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0) return 0;
        std::vector<RAWINPUTDEVICELIST> list(count);
        const UINT got = GetRawInputDeviceList(list.data(), &count, sizeof(RAWINPUTDEVICELIST));
        if (got == static_cast<UINT>(-1)) return 0;
        int keyboards = 0;
        for (UINT i = 0; i < got; i++)
        {
            if (list[i].dwType == RIM_TYPEKEYBOARD) keyboards++;
        }
        return keyboards;
    }
}

namespace InputDeviceStatus
{
    void SetDirectInputFailed()
    {
        s_directInputFailed = true;
    }

    void Update(unsigned long nowMs)
    {
        s_nowMs = nowMs;
        if (!s_checked || nowMs - s_lastCheckMs >= kCheckIntervalMs)
        {
            s_checked = true;
            s_lastCheckMs = nowMs;
            s_hasKeyboard = CountKeyboards() > 0;
            s_hasMouse = GetSystemMetrics(SM_MOUSEPRESENT) != 0;
            // 確かめ用: 環境変数 PGS_CHECK_NO_DEVICE=1 で起動すると、キーボードもマウスも無い扱いにする(知らせの見た目を撮るため)
            static const bool s_forceNone = [] { char* v = nullptr; size_t n = 0; const bool on = _dupenv_s(&v, &n, "PGS_CHECK_NO_DEVICE") == 0 && v != nullptr && v[0] == '1'; free(v); return on; }();
            if (s_forceNone) s_hasKeyboard = s_hasMouse = false;
        }

        // 使っていたパッドが外れた瞬間を覚える(つながり直したら、知らせを消す)
        const bool hasPad = CGamepad::GetInstance().IsConnected();
        if (s_hadPad && !hasPad)
        {
            s_padLost = true;
            s_padLostAtMs = nowMs;
        }
        if (hasPad || nowMs - s_padLostAtMs >= kPadLostShowMs) s_padLost = false;
        s_hadPad = hasPad;
    }

    void Draw()
    {
        // デモの Bot が動かす窓は、人が触らないので知らせない(展示で窓を並べた時に、全部の窓に出ないように)
        if (GameSession::GetDemoBotMode() == GameSession::DemoBotMode::Always) return;

        const bool keyboardMouseOk = !s_directInputFailed && s_hasKeyboard && s_hasMouse;
        const bool hasPad = CGamepad::GetInstance().IsConnected();
        const char* detail = nullptr;  // 2行目の説明(nullptr なら何も出さない)
        if (!keyboardMouseOk && !hasPad)
        {
            detail = "キーボードとマウス、またはコントローラーをつないでください";
        }
        else if (s_padLost)
        {
            detail = "コントローラーが外れました";
        }
        if (detail == nullptr) return;

        // 一番手前(HUD・メニューより上)に出す。タイトルのロゴ・試合の時計と重ならないよう、真ん中より少し上
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const ImVec2 screen = ImGui::GetIO().DisplaySize;
        const float scale = ImGui::GetIO().FontGlobalScale;
        ImFont* font = DebugUI::GetDisplayFont();
        const ImVec2 center(screen.x * 0.5f, screen.y * 0.36f);
        PopUI::PillCentered(dl, font, 34.0f * scale, center, PopUI::Coral, PopUI::Cream, "デバイスが接続されていません");
        PopUI::PillCentered(dl, font, 22.0f * scale, ImVec2(center.x, center.y + 52.0f * scale), PopUI::Ink, PopUI::Cream, detail);
    }
}

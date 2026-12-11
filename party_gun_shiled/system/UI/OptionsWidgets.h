#pragma once
// タイトルとロビーの「オプション」で共通に出す項目。両方の画面で同じ物を出すため、1か所に書く
#include "../imgui/imgui.h"
#include "../Network/GameSession.h"
#include <algorithm>

namespace OptionsWidgets
{
    // マウスで視点を回す速さ(25%〜300%。100%が標準)。手を離した時に、遊ぶ人の設定のファイルへ保存する(次に起動した時も同じになる)
    inline void DrawMouseLookSpeedSlider()
    {
        ImGui::Spacing();
        ImGui::Text("マウス");
        float percent = GameSession::GetMouseLookSpeed() * 100.0f;  // 画面に出す値(%)
        ImGui::SetNextItemWidth(260.0f);
        if (ImGui::SliderFloat("視点の速さ##mouse", &percent, 25.0f, 300.0f, "%.0f%%"))
        {
            GameSession::SetMouseLookSpeed(std::clamp(percent, 25.0f, 300.0f) / 100.0f);
        }
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            GameSession::SavePlayerSettings();
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Ctrl を押しながらクリックすると、数字で入れられます");
        }
    }
}

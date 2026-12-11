#include "PopUI.h"
#include "../imgui/imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace
{
    // ボールが床で弾むような動き(0→1)。最後に2回小さく弾んで止まる(ロゴの登場に使う)
    float EaseOutBounce(float t)
    {
        constexpr float n = 7.5625f;  // 弾みの強さ
        constexpr float d = 2.75f;    // 1回目の着地までの長さの割合
        if (t < 1.0f / d) return n * t * t;
        if (t < 2.0f / d) { t -= 1.5f / d; return n * t * t + 0.75f; }
        if (t < 2.5f / d) { t -= 2.25f / d; return n * t * t + 0.9375f; }
        t -= 2.625f / d;
        return n * t * t + 0.984375f;
    }

    // ImU32の色を0〜255の各成分に分ける
    struct Rgba { float r, g, b, a; };
    Rgba Split(ImU32 c)
    {
        return { static_cast<float>((c >> IM_COL32_R_SHIFT) & 0xFF), static_cast<float>((c >> IM_COL32_G_SHIFT) & 0xFF),
                 static_cast<float>((c >> IM_COL32_B_SHIFT) & 0xFF), static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF) };
    }
    ImU32 Join(const Rgba& c)
    {
        auto clamp255 = [](float v) { return static_cast<int>(std::clamp(v, 0.0f, 255.0f) + 0.5f); };
        return IM_COL32(clamp255(c.r), clamp255(c.g), clamp255(c.b), clamp255(c.a));
    }
}

namespace PopUI
{
    ImVec4 ToVec4(ImU32 c)
    {
        const Rgba s = Split(c);
        return ImVec4(s.r / 255.0f, s.g / 255.0f, s.b / 255.0f, s.a / 255.0f);
    }

    ImVec4 PanelBgV(float alpha)
    {
        ImVec4 v = ToVec4(Grape);
        v.w = alpha;
        return v;
    }

    ImVec4 AccentV(int state)
    {
        if (state == 1) return ToVec4(Lighten(Pink, 0.15f));
        if (state == 2) return ToVec4(Darken(Pink, 0.15f));
        return ToVec4(Pink);
    }

    ImU32 WithAlpha(ImU32 c, float alpha01)
    {
        Rgba s = Split(c);
        s.a *= std::clamp(alpha01, 0.0f, 1.0f);
        return Join(s);
    }

    ImU32 Mix(ImU32 a, ImU32 b, float t)
    {
        const Rgba x = Split(a);
        const Rgba y = Split(b);
        t = std::clamp(t, 0.0f, 1.0f);
        return Join({ x.r + (y.r - x.r) * t, x.g + (y.g - x.g) * t, x.b + (y.b - x.b) * t, x.a + (y.a - x.a) * t });
    }

    ImU32 Lighten(ImU32 c, float t)
    {
        const ImU32 white = IM_COL32(255, 255, 255, 0) | (c & IM_COL32_A_MASK);  // アルファは元のまま
        return Mix(c, white, t);
    }

    ImU32 Darken(ImU32 c, float t)
    {
        const ImU32 ink = (Ink & ~IM_COL32_A_MASK) | (c & IM_COL32_A_MASK);  // アルファは元のまま
        return Mix(c, ink, t);
    }

    ImU32 HeatColor(float heat01)
    {
        const float h = std::clamp(heat01, 0.0f, 1.0f);
        if (h < 0.33f) return Mix(Mint, Lemon, h / 0.33f);
        if (h < 0.66f) return Mix(Lemon, Peach, (h - 0.33f) / 0.33f);
        return Mix(Peach, Coral, (h - 0.66f) / 0.34f);
    }

    ImVec2 TextSize(ImFont* font, float size, const char* text)
    {
        if (font == nullptr) font = ImGui::GetFont();
        return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    }

    void Text(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 fill, const char* text, float outline, ImU32 outlineColor, float alpha01)
    {
        if (font == nullptr) font = ImGui::GetFont();
        if (outline < 0.0f) outline = std::clamp(size * 0.085f, 1.5f, 5.0f);  // 大きい文字ほど太く縁取る
        const ImU32 ol = WithAlpha(outlineColor, alpha01);
        // 下にずらした影(縁取りと同じ色を少し薄く)。文字が板から浮いて見える
        const float drop = outline * 1.1f;
        const ImU32 shadow = WithAlpha(outlineColor, alpha01 * 0.55f);
        for (int i = 0; i < 8; i++)
        {
            const float a = static_cast<float>(i) * IM_PI * 0.25f;
            dl->AddText(font, size, ImVec2(pos.x + std::cos(a) * outline, pos.y + drop + std::sin(a) * outline), shadow, text);
        }
        // 縁取り: 12方向にずらして描くと、太くても角が欠けない
        for (int i = 0; i < 12; i++)
        {
            const float a = static_cast<float>(i) * IM_PI / 6.0f;
            dl->AddText(font, size, ImVec2(pos.x + std::cos(a) * outline, pos.y + std::sin(a) * outline), ol, text);
        }
        dl->AddText(font, size, pos, WithAlpha(fill, alpha01), text);
    }

    void TextCentered(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 fill, const char* text, float outline, ImU32 outlineColor, float alpha01)
    {
        const ImVec2 ts = TextSize(font, size, text);
        Text(dl, font, size, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f), fill, text, outline, outlineColor, alpha01);
    }

    void StickerText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 fill, const char* text, float alpha01)
    {
        if (font == nullptr) font = ImGui::GetFont();
        const float inner = std::clamp(size * 0.07f, 2.0f, 6.0f);   // 白い縁取りの太さ
        const float outer = inner + std::clamp(size * 0.06f, 2.0f, 5.0f);  // その外側のぶどう色の縁取り
        const ImU32 ink = WithAlpha(Ink, alpha01);
        const ImU32 white = WithAlpha(White, alpha01);
        // 影(外側の縁取りを下へずらして薄く)
        for (int i = 0; i < 12; i++)
        {
            const float a = static_cast<float>(i) * IM_PI / 6.0f;
            dl->AddText(font, size, ImVec2(pos.x + std::cos(a) * outer, pos.y + outer * 0.9f + std::sin(a) * outer), WithAlpha(Ink, alpha01 * 0.5f), text);
        }
        for (int i = 0; i < 16; i++)
        {
            const float a = static_cast<float>(i) * IM_PI / 8.0f;
            dl->AddText(font, size, ImVec2(pos.x + std::cos(a) * outer, pos.y + std::sin(a) * outer), ink, text);
        }
        for (int i = 0; i < 12; i++)
        {
            const float a = static_cast<float>(i) * IM_PI / 6.0f;
            dl->AddText(font, size, ImVec2(pos.x + std::cos(a) * inner, pos.y + std::sin(a) * inner), white, text);
        }
        dl->AddText(font, size, pos, WithAlpha(fill, alpha01), text);
    }

    void StickerTextCentered(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 fill, const char* text, float alpha01)
    {
        const ImVec2 ts = TextSize(font, size, text);
        StickerText(dl, font, size, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f), fill, text, alpha01);
    }

    void Logo(ImDrawList* dl, ImFont* font, float size, ImVec2 center, const char* text, float time, float alpha01, float intro, float hop)
    {
        if (font == nullptr) font = ImGui::GetFont();
        static const ImU32 kColors[] = { Pink, Lemon, Mint, Sky, Peach, Lavender };  // 1文字ずつ順に使う色
        const float spacing = size * 0.045f;  // 文字と文字の間を少し空ける(縁取りが太いので、詰まって見えないように)
        ImVec2 total = TextSize(font, size, text);
        total.x += spacing * static_cast<float>(std::max(0, ImTextCountCharsFromUtf8(text, nullptr) - 1));
        float x = center.x - total.x * 0.5f;
        int colorIndex = 0;
        // 1文字ずつ切り出して描く(UTF-8なので、1文字が何バイトかを数えながら進む)
        for (const char* s = text; *s; )
        {
            unsigned int codepoint = 0;
            const int bytes = ImTextCharFromUtf8(&codepoint, s, nullptr);
            if (bytes <= 0) break;
            std::string ch(s, s + bytes);
            s += bytes;
            const ImVec2 cs = TextSize(font, size, ch.c_str());
            if (codepoint != ' ')
            {
                const float bob = std::sin(time * 3.0f - static_cast<float>(colorIndex) * 0.55f) * size * 0.05f;  // 波のように上下
                // 登場: 左の文字から0.07秒ずつ遅れて、上から落ちてきて弾む
                const float local = intro - 0.15f - static_cast<float>(colorIndex) * 0.07f;  // この文字が落ち始めてからの秒
                if (local > 0.0f)
                {
                    const float p = std::min(local / 0.55f, 1.0f);                  // 落ちる途中(0→1)
                    const float drop = -(1.0f - EaseOutBounce(p)) * size * 3.5f;    // まだ上にいる分(画面の上へずらす量)
                    // 跳ねる: 左から右へ波が通るように、1文字ずつ時間をずらして跳ね上がる
                    const float jump = -hop * size * 0.35f * std::max(0.0f, std::sin(time * 12.0f - static_cast<float>(colorIndex) * 0.45f));
                    const float a = alpha01 * std::min(1.0f, local / 0.12f);         // 出始めだけ少し透ける
                    StickerText(dl, font, size, ImVec2(x, center.y - total.y * 0.5f + bob + drop + jump), kColors[colorIndex % 6], ch.c_str(), a);
                }
                colorIndex++;
            }
            x += cs.x + spacing + ((codepoint == ' ') ? size * 0.12f : 0.0f);  // 単語の間は少し広く
        }
    }

    void Panel(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 fill, float rounding, float border, ImU32 borderColor, float alpha01)
    {
        rounding = std::min(rounding, std::min(p1.x - p0.x, p1.y - p0.y) * 0.5f);
        // 下の影(濃いぶどう色を少し下へずらす。板が机の上に置いてあるように見える)
        const float drop = std::max(3.0f, border * 1.4f);
        dl->AddRectFilled(ImVec2(p0.x, p0.y + drop), ImVec2(p1.x, p1.y + drop), WithAlpha(Ink, alpha01 * 0.6f), rounding);
        // 白いふち(外側を一回り大きく塗る)と地
        if (border > 0.0f)
        {
            dl->AddRectFilled(ImVec2(p0.x - border, p0.y - border), ImVec2(p1.x + border, p1.y + border), WithAlpha(borderColor, alpha01), rounding + border);
        }
        dl->AddRectFilled(p0, p1, WithAlpha(fill, alpha01), rounding);
        // 上半分の艶(白を薄く重ねる)
        const float shineH = (p1.y - p0.y) * 0.45f;
        dl->AddRectFilled(ImVec2(p0.x + rounding * 0.4f, p0.y + 2.0f), ImVec2(p1.x - rounding * 0.4f, p0.y + shineH),
            WithAlpha(White, alpha01 * 0.13f), rounding * 0.8f, ImDrawFlags_RoundCornersTop);
    }

    ImVec2 Pill(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 fill, ImU32 textColor, const char* text, float alpha01)
    {
        const ImVec2 ts = TextSize(font, size, text);
        const float padX = size * 0.55f;
        const float padY = size * 0.18f;
        const ImVec2 p1(pos.x + ts.x + padX * 2.0f, pos.y + ts.y + padY * 2.0f);
        Panel(dl, pos, p1, fill, (p1.y - pos.y) * 0.5f, std::max(2.0f, size * 0.09f), White, alpha01);
        Text(dl, font, size, ImVec2(pos.x + padX, pos.y + padY), textColor, text, -1.0f, Ink, alpha01);
        return ImVec2(p1.x - pos.x, p1.y - pos.y);
    }

    void PillCentered(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 fill, ImU32 textColor, const char* text, float alpha01)
    {
        const ImVec2 ts = TextSize(font, size, text);
        const ImVec2 total(ts.x + size * 1.1f, ts.y + size * 0.36f);
        Pill(dl, font, size, ImVec2(center.x - total.x * 0.5f, center.y - total.y * 0.5f), fill, textColor, text, alpha01);
    }

    void Gauge(ImDrawList* dl, ImVec2 pos, ImVec2 size, float ratio01, ImU32 fill, int segments, float alpha01)
    {
        if (size.x <= 4.0f || size.y <= 4.0f) return;
        const float ratio = std::clamp(ratio01, 0.0f, 1.0f);
        const float border = std::clamp(size.y * 0.14f, 2.0f, 4.0f);   // 白いふちの太さ
        const float r = size.y * 0.5f;                                  // カプセルの丸み
        const ImVec2 p1(pos.x + size.x, pos.y + size.y);
        // 影・白いふち・溝
        dl->AddRectFilled(ImVec2(pos.x, pos.y + border * 1.3f), ImVec2(p1.x, p1.y + border * 1.3f), WithAlpha(Ink, alpha01 * 0.6f), r);
        dl->AddRectFilled(pos, p1, WithAlpha(White, alpha01), r);
        const ImVec2 in0(pos.x + border, pos.y + border);
        const ImVec2 in1(p1.x - border, p1.y - border);
        const float ir = (in1.y - in0.y) * 0.5f;
        dl->AddRectFilled(in0, in1, WithAlpha(GrapeDeep, alpha01), ir);

        // 中身: 満ちている所まで塗り、斜めのしま(白を薄く)を流して、上に艶を乗せる
        const float fillW = (in1.x - in0.x) * ratio;
        if (fillW > 0.5f)
        {
            const ImVec2 f1(in0.x + std::max(fillW, std::min(in1.y - in0.y, in1.x - in0.x)), in1.y);  // 少しでも満ちていれば丸く見える幅にする
            const ImVec2 fEnd(in0.x + fillW, in1.y);
            dl->PushClipRect(in0, ImVec2(fEnd.x, in1.y), true);
            dl->AddRectFilled(in0, f1, WithAlpha(fill, alpha01), ir);
            // 斜めのしま(時間で右へ流れる)
            const float h = in1.y - in0.y;
            const float stripeW = std::max(6.0f, h * 0.7f);
            const float shift = std::fmod(static_cast<float>(ImGui::GetTime()) * 24.0f, stripeW * 2.0f);
            for (float x = in0.x - h - stripeW * 2.0f + shift; x < fEnd.x + h; x += stripeW * 2.0f)
            {
                const ImVec2 quad[4] = { ImVec2(x, in1.y), ImVec2(x + stripeW, in1.y), ImVec2(x + stripeW + h, in0.y), ImVec2(x + h, in0.y) };
                dl->AddConvexPolyFilled(quad, 4, WithAlpha(White, alpha01 * 0.18f));
            }
            dl->AddRectFilled(ImVec2(in0.x + ir * 0.5f, in0.y + 1.0f), ImVec2(f1.x - ir * 0.5f, in0.y + h * 0.42f), WithAlpha(White, alpha01 * 0.35f), ir * 0.6f);
            dl->PopClipRect();
        }

        // 区切りの線(何マス分か分かるように)
        if (segments >= 2)
        {
            for (int i = 1; i < segments; i++)
            {
                const float x = in0.x + (in1.x - in0.x) * static_cast<float>(i) / static_cast<float>(segments);
                dl->AddLine(ImVec2(x, in0.y + 1.0f), ImVec2(x, in1.y - 1.0f), WithAlpha(Ink, alpha01 * 0.45f), std::max(1.5f, border * 0.6f));
            }
        }
    }

    bool Button(const char* label, ImVec2 size, ImU32 fill, ImFont* font, float fontSize)
    {
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (window->SkipItems) return false;
        if (font == nullptr) font = ImGui::GetFont();
        if (fontSize <= 0.0f) fontSize = ImGui::GetFontSize() * 1.15f;
        // 表示する文字は「##」より前だけ(後ろはIDを分けるため)
        const char* labelEnd = ImGui::FindRenderedTextEnd(label);
        std::string shown(label, labelEnd);

        const ImVec2 textSize = TextSize(font, fontSize, shown.c_str());
        if (size.x <= 0.0f) size.x = std::max(ImGui::GetContentRegionAvail().x, textSize.x + fontSize * 2.0f);
        if (size.y <= 0.0f) size.y = textSize.y + fontSize * 0.9f;

        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const bool pressed = ImGui::InvisibleButton(label, size);
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive();
        const bool focused = ImGui::IsItemFocused() && ImGui::GetIO().NavVisible;  // パッド・キーボードで選んでいる時

        // 乗せた時に少し膨らみ、押している間は縮む。なめらかに追いかける(ボタンごとに覚えておく)
        ImGuiStorage* storage = ImGui::GetStateStorage();
        const ImGuiID animId = ImGui::GetItemID() + 0x5A17u;
        float grow = storage->GetFloat(animId, 0.0f);
        const float target = held ? -0.6f : ((hovered || focused) ? 1.0f : 0.0f);
        grow += (target - grow) * std::min(1.0f, ImGui::GetIO().DeltaTime * 14.0f);
        storage->SetFloat(animId, grow);

        const float expand = 3.0f * grow;  // 膨らむ量(px)
        const ImVec2 a(p0.x - expand, p0.y - expand + (held ? 2.0f : 0.0f));
        const ImVec2 b(p0.x + size.x + expand, p0.y + size.y + expand + (held ? 2.0f : 0.0f));
        const ImU32 face = (hovered || focused) ? Lighten(fill, 0.12f) : fill;
        ImDrawList* dl = window->DrawList;
        Panel(dl, a, b, face, (b.y - a.y) * 0.5f, 3.0f, White, ImGui::GetStyle().Alpha);
        if (focused)
        {
            dl->AddRect(ImVec2(a.x - 6.0f, a.y - 6.0f), ImVec2(b.x + 6.0f, b.y + 6.0f), Lemon, (b.y - a.y) * 0.5f + 6.0f, 0, 3.0f);  // パッドで選んでいる印
        }
        TextCentered(dl, font, fontSize, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), Cream, shown.c_str(), -1.0f, Ink, ImGui::GetStyle().Alpha);
        return pressed;
    }

    void ApplyTheme(ImGuiStyle& style)
    {
        // 形: しっかり丸く、ふちは太め
        style.WindowRounding = 18.0f;
        style.ChildRounding = 14.0f;
        style.FrameRounding = 12.0f;
        style.PopupRounding = 14.0f;
        style.GrabRounding = 12.0f;
        style.ScrollbarRounding = 12.0f;
        style.TabRounding = 12.0f;
        style.WindowBorderSize = 3.0f;
        style.ChildBorderSize = 2.0f;
        style.FrameBorderSize = 2.0f;
        style.PopupBorderSize = 3.0f;
        style.WindowPadding = ImVec2(16.0f, 14.0f);
        style.FramePadding = ImVec2(12.0f, 6.0f);
        style.ItemSpacing = ImVec2(10.0f, 8.0f);
        style.GrabMinSize = 14.0f;
        style.ScrollbarSize = 16.0f;

        // 色: ぶどう色の板・白いふち・キャンディ色の差し色・クリーム色の文字
        ImVec4* c = style.Colors;
        c[ImGuiCol_Text]                 = ToVec4(Cream);
        c[ImGuiCol_TextDisabled]         = ToVec4(Mix(Cream, Grape, 0.45f));
        c[ImGuiCol_WindowBg]             = PanelBgV(0.96f);
        c[ImGuiCol_ChildBg]              = ToVec4(WithAlpha(GrapeDeep, 0.6f));
        c[ImGuiCol_PopupBg]              = PanelBgV(0.98f);
        c[ImGuiCol_Border]               = ToVec4(White);
        c[ImGuiCol_BorderShadow]         = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_FrameBg]              = ToVec4(GrapeDeep);
        c[ImGuiCol_FrameBgHovered]       = ToVec4(Mix(GrapeDeep, Pink, 0.25f));
        c[ImGuiCol_FrameBgActive]        = ToVec4(Mix(GrapeDeep, Pink, 0.4f));
        c[ImGuiCol_TitleBg]              = ToVec4(Darken(Pink, 0.2f));
        c[ImGuiCol_TitleBgActive]        = ToVec4(Pink);
        c[ImGuiCol_TitleBgCollapsed]     = ToVec4(WithAlpha(Pink, 0.6f));
        c[ImGuiCol_MenuBarBg]            = ToVec4(GrapeDeep);
        c[ImGuiCol_ScrollbarBg]          = ToVec4(WithAlpha(GrapeDeep, 0.5f));
        c[ImGuiCol_ScrollbarGrab]        = ToVec4(Lavender);
        c[ImGuiCol_ScrollbarGrabHovered] = ToVec4(Lighten(Lavender, 0.2f));
        c[ImGuiCol_ScrollbarGrabActive]  = ToVec4(Pink);
        c[ImGuiCol_CheckMark]            = ToVec4(Lemon);
        c[ImGuiCol_SliderGrab]           = ToVec4(Pink);
        c[ImGuiCol_SliderGrabActive]     = ToVec4(Lighten(Pink, 0.2f));
        c[ImGuiCol_Button]               = ToVec4(Mix(Lavender, Grape, 0.35f));
        c[ImGuiCol_ButtonHovered]        = ToVec4(Lavender);
        c[ImGuiCol_ButtonActive]         = ToVec4(Pink);
        c[ImGuiCol_Header]               = ToVec4(WithAlpha(Pink, 0.55f));
        c[ImGuiCol_HeaderHovered]        = ToVec4(WithAlpha(Pink, 0.75f));
        c[ImGuiCol_HeaderActive]         = ToVec4(Pink);
        c[ImGuiCol_Separator]            = ToVec4(WithAlpha(White, 0.45f));
        c[ImGuiCol_SeparatorHovered]     = ToVec4(Pink);
        c[ImGuiCol_SeparatorActive]      = ToVec4(Pink);
        c[ImGuiCol_ResizeGrip]           = ToVec4(WithAlpha(Lavender, 0.4f));
        c[ImGuiCol_ResizeGripHovered]    = ToVec4(Lavender);
        c[ImGuiCol_ResizeGripActive]     = ToVec4(Pink);
        c[ImGuiCol_Tab]                  = ToVec4(GrapeDeep);
        c[ImGuiCol_TabHovered]           = ToVec4(Lighten(Pink, 0.1f));
        c[ImGuiCol_TabSelected]          = ToVec4(Pink);
        c[ImGuiCol_TabSelectedOverline]  = ToVec4(Lemon);
        c[ImGuiCol_TabDimmed]            = ToVec4(GrapeDeep);
        c[ImGuiCol_TabDimmedSelected]    = ToVec4(Darken(Pink, 0.15f));
        c[ImGuiCol_PlotLines]            = ToVec4(Mint);
        c[ImGuiCol_PlotHistogram]        = ToVec4(Lemon);
        c[ImGuiCol_TableHeaderBg]        = ToVec4(GrapeDeep);
        c[ImGuiCol_TableBorderStrong]    = ToVec4(WithAlpha(White, 0.6f));
        c[ImGuiCol_TableBorderLight]     = ToVec4(WithAlpha(White, 0.25f));
        c[ImGuiCol_TableRowBg]           = ImVec4(0, 0, 0, 0);
        c[ImGuiCol_TableRowBgAlt]        = ToVec4(WithAlpha(White, 0.05f));
        c[ImGuiCol_TextSelectedBg]       = ToVec4(WithAlpha(Pink, 0.45f));
        c[ImGuiCol_NavHighlight]         = ToVec4(Lemon);
        c[ImGuiCol_ModalWindowDimBg]     = ToVec4(WithAlpha(Ink, 0.5f));
    }

    float Bounce(float t01)
    {
        // 0→1で、1.1まで行き過ぎてから1へ戻る(ぽよん)
        const float t = std::clamp(t01, 0.0f, 1.0f);
        const float c1 = 1.70158f;
        const float c3 = c1 + 1.0f;
        return 1.0f + c3 * std::pow(t - 1.0f, 3.0f) + c1 * std::pow(t - 1.0f, 2.0f);
    }

    // ---------- かわいいHUDの部品 ----------
    void CuteCard(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 accent, float scale, float alpha01, float rounding)
    {
        const float w = p1.x - p0.x, h = p1.y - p0.y;
        if (w <= 2.0f || h <= 2.0f) return;
        if (rounding < 0.0f) rounding = std::min(22.0f * scale, h * 0.5f);
        rounding = std::min(rounding, std::min(w, h) * 0.5f);
        const float border = 4.0f * scale;  // 白いふちの太さ

        // やわらかい影(下へずらした濃いぶどう色を2枚。外ほど薄い)
        dl->AddRectFilled(ImVec2(p0.x - 1.0f * scale, p0.y + 6.0f * scale), ImVec2(p1.x + 1.0f * scale, p1.y + 8.0f * scale), WithAlpha(Ink, alpha01 * 0.18f), rounding + border);
        dl->AddRectFilled(ImVec2(p0.x, p0.y + 4.0f * scale), ImVec2(p1.x, p1.y + 4.0f * scale), WithAlpha(Ink, alpha01 * 0.30f), rounding + border);
        // 外側のアクセント色の細いふち → 白い太ふち → クリーム色の地
        dl->AddRectFilled(ImVec2(p0.x - border - 2.5f * scale, p0.y - border - 2.5f * scale), ImVec2(p1.x + border + 2.5f * scale, p1.y + border + 2.5f * scale),
            WithAlpha(accent, alpha01), rounding + border + 2.5f * scale);
        dl->AddRectFilled(ImVec2(p0.x - border, p0.y - border), ImVec2(p1.x + border, p1.y + border), WithAlpha(White, alpha01), rounding + border);
        dl->AddRectFilled(p0, p1, WithAlpha(Cream, alpha01 * 0.97f), rounding);

        // 水玉(アクセント色をうっすら。カードの中だけ)。マップの壁と同じ、互い違いに並べた丸
        dl->PushClipRect(ImVec2(p0.x + rounding * 0.3f, p0.y + 2.0f), ImVec2(p1.x - rounding * 0.3f, p1.y - 2.0f), true);
        const float sp = 22.0f * scale;  // 水玉の間隔
        for (float y = p0.y + sp * 0.5f; y < p1.y; y += sp)
        {
            const int row = static_cast<int>((y - p0.y) / sp);
            for (float x = p0.x + ((row & 1) ? sp : sp * 0.5f); x < p1.x; x += sp)
            {
                dl->AddCircleFilled(ImVec2(x, y), 3.2f * scale, WithAlpha(accent, alpha01 * 0.16f), 10);
            }
        }
        dl->PopClipRect();

        // 上のふちの艶
        dl->AddRectFilled(ImVec2(p0.x + rounding * 0.5f, p0.y + 3.0f * scale), ImVec2(p1.x - rounding * 0.5f, p0.y + std::min(10.0f * scale, h * 0.25f)),
            WithAlpha(White, alpha01 * 0.6f), 5.0f * scale);
    }

    void ToyBlock(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 color, float scale, float alpha01)
    {
        const float w = p1.x - p0.x, h = p1.y - p0.y;
        if (w <= 2.0f || h <= 2.0f) return;
        const float rounding = std::min(18.0f * scale, h * 0.35f);  // 積み木の角の丸み(マップの箱と同じく、少しだけ丸い)
        const float depth = 9.0f * scale;                            // 下の厚み(積み木の側面)
        const float outline = 4.0f * scale;                          // 輪郭の太さ
        const ImU32 side = Darken(color, 0.28f);                     // 側面の色(表を少し濃く)

        // 床に落ちる影(やわらかく下へ)
        dl->AddRectFilled(ImVec2(p0.x + 2.0f * scale, p0.y + depth + 6.0f * scale), ImVec2(p1.x + 4.0f * scale, p1.y + depth + 8.0f * scale),
            WithAlpha(Ink, alpha01 * 0.22f), rounding + outline);
        // 輪郭(厚みの分まで含めた外形を、濃いぶどう色で一回り大きく)
        dl->AddRectFilled(ImVec2(p0.x - outline, p0.y - outline), ImVec2(p1.x + outline, p1.y + depth + outline), WithAlpha(Ink, alpha01), rounding + outline);
        // 側面(厚み)→ 表の面
        dl->AddRectFilled(ImVec2(p0.x, p0.y + depth * 0.5f), ImVec2(p1.x, p1.y + depth), WithAlpha(side, alpha01), rounding);
        dl->AddRectFilled(p0, p1, WithAlpha(color, alpha01), rounding);

        // 表の水玉(白。遮蔽物の箱と同じ、互い違いに並べた丸)
        dl->PushClipRect(ImVec2(p0.x + rounding * 0.3f, p0.y + 2.0f), ImVec2(p1.x - rounding * 0.3f, p1.y - 2.0f), true);
        const float sp = 26.0f * scale;  // 水玉の間隔
        for (float y = p0.y + sp * 0.5f; y < p1.y; y += sp)
        {
            const int row = static_cast<int>((y - p0.y) / sp);
            for (float x = p0.x + ((row & 1) ? sp : sp * 0.5f); x < p1.x; x += sp)
            {
                dl->AddCircleFilled(ImVec2(x, y), 4.2f * scale, WithAlpha(White, alpha01 * 0.42f), 12);
            }
        }
        dl->PopClipRect();

        // 表の上のふちの艶(光が当たっている積み木の上の面のように)
        dl->AddRectFilled(ImVec2(p0.x + rounding * 0.6f, p0.y + 4.0f * scale), ImVec2(p1.x - rounding * 0.6f, p0.y + std::min(11.0f * scale, h * 0.22f)),
            WithAlpha(White, alpha01 * 0.5f), 5.0f * scale);
    }

    void Candy(ImDrawList* dl, ImVec2 c, float r, float wrapLen, ImU32 color, ImU32 wrapColor, float scale, float tilt, float time)
    {
        const float outline = 3.5f * scale;                 // 輪郭の太さ
        const float ct = std::cos(tilt), st = std::sin(tilt);
        auto rot = [&](float x, float y) { return ImVec2(c.x + x * ct - y * st, c.y + x * st + y * ct); };  // 傾けた位置

        // 影
        dl->AddCircleFilled(ImVec2(c.x + 2.0f * scale, c.y + 6.0f * scale), r + outline, WithAlpha(Ink, 0.22f), 40);

        // 包み紙(左右): 玉から外へ、ふわっと広がるリボンのような形。外のふちは丸いフリル(ギザギザだと尖りすぎて見えるため)
        for (int side = -1; side <= 1; side += 2)
        {
            const float sx = static_cast<float>(side);
            std::vector<ImVec2> pts;                        // 包み紙の外形
            pts.push_back(rot(sx * r * 0.7f, -r * 0.24f));   // 玉に付いている所(上)
            constexpr int kSteps = 30;                       // 外のふちを分ける数(なめらかに)
            constexpr float kBumps = 3.0f;                   // 丸いフリルの数
            for (int i = 0; i <= kSteps; i++)
            {
                const float t = static_cast<float>(i) / static_cast<float>(kSteps);  // 上から下へ(0→1)
                const float y = -r * 0.72f + r * 1.44f * t;
                const float edge = std::sin(t * IM_PI);                                  // 上下の端ほど短く(丸い外形)
                const float frill = std::fabs(std::sin(t * IM_PI * kBumps));             // 丸いフリル
                const float x = sx * (r + wrapLen * (0.45f + 0.4f * edge + 0.15f * frill));
                pts.push_back(rot(x, y));
            }
            pts.push_back(rot(sx * r * 0.7f, r * 0.24f));    // 玉に付いている所(下)
            const ImVec2 hub = rot(sx * r * 0.8f, 0.0f);     // 塗るための真ん中
            for (size_t i = 0; i + 1 < pts.size(); i++) dl->AddTriangleFilled(hub, pts[i], pts[i + 1], wrapColor);
            dl->AddTriangleFilled(hub, pts.back(), pts.front(), wrapColor);
            // ひだ(玉から外へ、細く薄い線を2本だけ)
            for (int k = 0; k < 2; k++)
            {
                const float y = (k == 0 ? -0.3f : 0.3f) * r;
                dl->AddLine(rot(sx * r * 0.95f, y * 0.4f), rot(sx * (r + wrapLen * 0.7f), y), WithAlpha(Darken(wrapColor, 0.2f), 0.6f), 1.5f * scale);
            }
            // 艶(包み紙の上の方に白い筋)
            dl->AddLine(rot(sx * (r + wrapLen * 0.15f), -r * 0.42f), rot(sx * (r + wrapLen * 0.55f), -r * 0.52f), WithAlpha(White, 0.6f), 2.5f * scale);
            dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), Ink, ImDrawFlags_Closed, outline);
        }

        // 玉: 輪郭 → 地の色 → 白いうずまき(ゆっくり回る) → 艶
        dl->AddCircleFilled(c, r + outline, Ink, 40);
        dl->AddCircleFilled(c, r, color, 40);
        // 白いうずまき: 中心から外へ回る線を2本(反対側から)描く。太い線の下に、少し太く薄い線を敷いてふちをやわらかく。
        // 筆で描いたように、中心は細く外ほど太くなる、よく回り込む曲線にする(まっすぐな太い線だと固く見えるため)。
        // 小さな丸を道に沿って並べて描くので、ふちも先もなめらかに丸い(四角を並べた帯だと、ふちに段々が残る)
        const float spin = tilt + time * 0.5f;              // うずまきの回り具合
        const ImU32 swirl = Mix(color, White, 0.72f);       // うずまきの色(飴の色を白へ寄せた、やわらかい色)
        constexpr int kDots = 90;                           // 道に沿って並べる丸の数(多いほどなめらか)
        for (int strand = 0; strand < 2; strand++)
        {
            const float a0 = spin + IM_PI * static_cast<float>(strand);  // この線の始まりの角度
            for (int i = 0; i < kDots; i++)
            {
                const float t = static_cast<float>(i) / static_cast<float>(kDots - 1);  // 中心からの割合
                const float a = a0 + t * IM_PI * 2.2f;                                  // 外へ行くほど大きく回り込む
                const float rr = r * (0.05f + 0.78f * std::pow(t, 0.8f));               // 中心から、ふちの手前まで
                const float w = r * (0.03f + 0.13f * std::sin(t * IM_PI * 0.85f + 0.1f)); // 太さ: 中心は細く、途中で太く、先で少し細く
                dl->AddCircleFilled(ImVec2(c.x + std::cos(a) * rr, c.y + std::sin(a) * rr), w, swirl, 12);
            }
        }
        dl->AddCircleFilled(ImVec2(c.x - r * 0.38f, c.y - r * 0.42f), r * 0.18f, WithAlpha(White, 0.65f), 16);  // 艶
    }

    void ToyDisc(ImDrawList* dl, ImVec2 c, float radius, ImU32 color, float scale, float alpha01)
    {
        const float depth = 7.0f * scale;    // 下の厚み
        const float outline = 4.0f * scale;  // 輪郭の太さ
        dl->AddCircleFilled(ImVec2(c.x + 2.0f * scale, c.y + depth + 5.0f * scale), radius + outline, WithAlpha(Ink, alpha01 * 0.22f), 40);  // 影
        dl->AddCircleFilled(ImVec2(c.x, c.y + depth), radius + outline, WithAlpha(Ink, alpha01), 40);  // 厚みの輪郭
        dl->AddCircleFilled(c, radius + outline, WithAlpha(Ink, alpha01), 40);                         // 表の輪郭
        dl->AddRectFilled(ImVec2(c.x - radius - outline, c.y), ImVec2(c.x + radius + outline, c.y + depth), WithAlpha(Ink, alpha01));  // 側面の輪郭のつなぎ
        dl->AddCircleFilled(ImVec2(c.x, c.y + depth), radius, WithAlpha(Darken(color, 0.28f), alpha01), 40);  // 厚み(側面)
        dl->AddRectFilled(ImVec2(c.x - radius, c.y), ImVec2(c.x + radius, c.y + depth), WithAlpha(Darken(color, 0.28f), alpha01));  // 側面のつなぎ
        dl->AddCircleFilled(c, radius, WithAlpha(color, alpha01), 40);                                 // 表
        dl->AddCircleFilled(ImVec2(c.x - radius * 0.35f, c.y - radius * 0.45f), radius * 0.2f, WithAlpha(White, alpha01 * 0.5f), 16);  // 艶
    }

    void ToyGauge(ImDrawList* dl, ImVec2 pos, ImVec2 size, float ratio01, ImU32 fill, ImU32 boardColor, float scale, int segments, float alpha01)
    {
        if (size.x <= 4.0f || size.y <= 4.0f) return;
        const float ratio = std::clamp(ratio01, 0.0f, 1.0f);
        const float outline = 3.0f * scale;              // 輪郭の太さ
        const float r = size.y * 0.5f;                   // カプセルの丸み
        const ImVec2 p1(pos.x + size.x, pos.y + size.y);
        // 輪郭 → 溝(板の色を濃くした色。彫ってくぼんだように、上のふちに影)
        dl->AddRectFilled(ImVec2(pos.x - outline, pos.y - outline), ImVec2(p1.x + outline, p1.y + outline), WithAlpha(Ink, alpha01), r + outline);
        dl->AddRectFilled(pos, p1, WithAlpha(Darken(boardColor, 0.35f), alpha01), r);
        dl->AddRectFilled(pos, ImVec2(p1.x, pos.y + size.y * 0.35f), WithAlpha(Ink, alpha01 * 0.18f), r);

        // 中身: 満ちている所まで塗り、白い斜めのしま(時間で流れる)と艶
        const float fillW = size.x * ratio;
        if (fillW > 0.5f)
        {
            const ImVec2 f1(pos.x + std::max(fillW, std::min(size.y, size.x)), p1.y);
            const ImVec2 fEnd(pos.x + fillW, p1.y);
            dl->PushClipRect(pos, ImVec2(fEnd.x, p1.y), true);
            dl->AddRectFilled(pos, f1, WithAlpha(fill, alpha01), r);
            const float h = size.y;
            const float stripeW = std::max(6.0f, h * 0.6f);
            const float shift = std::fmod(static_cast<float>(ImGui::GetTime()) * 24.0f, stripeW * 2.0f);
            for (float x = pos.x - h - stripeW * 2.0f + shift; x < fEnd.x + h; x += stripeW * 2.0f)
            {
                const ImVec2 quad[4] = { ImVec2(x, p1.y), ImVec2(x + stripeW, p1.y), ImVec2(x + stripeW + h, pos.y), ImVec2(x + h, pos.y) };
                dl->AddConvexPolyFilled(quad, 4, WithAlpha(White, alpha01 * 0.30f));
            }
            dl->AddRectFilled(ImVec2(pos.x + r * 0.5f, pos.y + 2.0f * scale), ImVec2(f1.x - r * 0.5f, pos.y + h * 0.4f), WithAlpha(White, alpha01 * 0.45f), r * 0.6f);
            dl->PopClipRect();
        }
        // 区切り(何マス分か分かるように。白い点線ではなく、輪郭と同じ色の細い線)
        if (segments >= 2)
        {
            for (int i = 1; i < segments; i++)
            {
                const float x = pos.x + size.x * static_cast<float>(i) / static_cast<float>(segments);
                dl->AddLine(ImVec2(x, pos.y + 2.0f), ImVec2(x, p1.y - 2.0f), WithAlpha(Ink, alpha01 * 0.35f), std::max(1.5f, 2.0f * scale));
            }
        }
    }

    void CuteText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 fill, const char* text, float alpha01)
    {
        // 白いふちだけ(影は付けない)。クリーム色のカードの上で、濃い色の文字をくっきり読ませる
        Text(dl, font, size, pos, fill, text, std::clamp(size * 0.07f, 1.2f, 3.5f), White, alpha01);
    }

    void Star(ImDrawList* dl, ImVec2 c, float r, ImU32 fill, ImU32 rim, float rimThickness)
    {
        ImVec2 pts[10];
        for (int i = 0; i < 10; i++)
        {
            const float a = -IM_PI * 0.5f + IM_PI * 0.2f * static_cast<float>(i);
            const float rr = (i % 2 == 0) ? r : r * 0.48f;
            pts[i] = ImVec2(c.x + std::cos(a) * rr, c.y + std::sin(a) * rr);
        }
        for (int i = 0; i < 10; i++) dl->AddTriangleFilled(c, pts[i], pts[(i + 1) % 10], fill);  // へこんだ形なので、真ん中から三角形を並べて塗る
        if (rimThickness > 0.0f) dl->AddPolyline(pts, 10, rim, ImDrawFlags_Closed, rimThickness);
    }

    void IconBlaster(ImDrawList* dl, ImVec2 c, float size, ImU32 body, float alpha01)
    {
        // 横幅sizeの中に、右向きのおもちゃの水鉄砲(右が銃口、左上に水のタンク)。cが真ん中で、座標は横幅を1とした割合
        const float u = size;
        const float ol = std::max(2.0f, size * 0.05f);  // ふちの太さ
        auto P = [&](float x, float y) { return ImVec2(c.x + x * u, c.y + y * u); };
        const ImU32 ink = WithAlpha(Ink, alpha01);
        const ImU32 bodyC = WithAlpha(body, alpha01);
        const ImU32 dark = WithAlpha(Darken(body, 0.35f), alpha01);
        const ImU32 light = WithAlpha(Lighten(body, 0.45f), alpha01);
        const ImU32 tank = WithAlpha(Sky, alpha01);
        const ImU32 lemon = WithAlpha(Lemon, alpha01);
        // 部品(左上・右下・丸み)。先に全部を一回り大きく濃い色で塗ってふちにし、その上に色を塗る
        struct Part { float x0, y0, x1, y1, r; ImU32 col; };
        const Part parts[] = {
            { -0.30f,  0.02f, -0.08f,  0.40f, 0.07f, dark  },  // 握り
            { -0.46f, -0.16f,  0.22f,  0.12f, 0.12f, bodyC },  // 本体
            {  0.16f, -0.12f,  0.44f,  0.06f, 0.07f, light },  // 銃身
            {  0.40f, -0.16f,  0.50f,  0.10f, 0.04f, lemon },  // 銃口の輪
            { -0.06f, -0.27f,  0.06f, -0.15f, 0.03f, lemon },  // 照準
        };
        for (const Part& p : parts)
            dl->AddRectFilled(ImVec2(P(p.x0, p.y0).x - ol, P(p.x0, p.y0).y - ol), ImVec2(P(p.x1, p.y1).x + ol, P(p.x1, p.y1).y + ol), ink, p.r * u + ol);
        const ImVec2 tankC = P(-0.26f, -0.26f);  // 上のタンク(水の入った丸)
        dl->AddCircleFilled(tankC, 0.14f * u + ol, ink, 24);
        // 引き金の囲い(握りの前の小さな輪)
        dl->AddCircle(P(0.02f, 0.18f), 0.08f * u, ink, 16, ol * 1.6f);
        for (const Part& p : parts) dl->AddRectFilled(P(p.x0, p.y0), P(p.x1, p.y1), p.col, p.r * u);
        dl->AddCircle(P(0.02f, 0.18f), 0.08f * u, dark, 16, ol * 0.8f);
        dl->AddCircleFilled(tankC, 0.14f * u, tank, 24);
        dl->AddCircleFilled(ImVec2(tankC.x - 0.04f * u, tankC.y - 0.045f * u), 0.045f * u, WithAlpha(White, alpha01 * 0.85f), 12);  // タンクの艶
        // 本体の艶と、横の丸いボタン
        dl->AddRectFilled(P(-0.38f, -0.12f), P(0.12f, -0.07f), WithAlpha(White, alpha01 * 0.55f), 0.025f * u);
        dl->AddCircleFilled(P(-0.22f, 0.0f), 0.045f * u, lemon, 12);
        dl->AddCircle(P(-0.22f, 0.0f), 0.045f * u, ink, 12, ol * 0.6f);
    }

    void IconShield(ImDrawList* dl, ImVec2 c, float size, ImU32 body, float alpha01)
    {
        // 上が平らで、下がとがった盾。横幅sizeの中に描く。座標は横幅の半分を1とした割合
        const float hw = size * 0.5f;
        const float ol = std::max(2.0f, size * 0.05f);
        constexpr int kSide = 14;  // 片側の点の数
        auto outline = [&](float scale, ImVec2* out)
            {
                int n = 0;
                // 左上の角(丸く) → 右上の角 → 右の辺を下のとがりへ → 左の辺を戻る
                out[n++] = ImVec2(c.x - hw * 0.80f * scale, c.y - hw * 1.00f * scale);
                out[n++] = ImVec2(c.x + hw * 0.80f * scale, c.y - hw * 1.00f * scale);
                for (int i = 0; i <= kSide; i++)
                {
                    const float t = static_cast<float>(i) / kSide;
                    const float x = 0.92f * (1.0f - std::pow(t, 2.4f));
                    out[n++] = ImVec2(c.x + hw * x * scale, c.y + hw * (-0.86f + 2.06f * t) * scale);
                }
                for (int i = kSide - 1; i >= 0; i--)
                {
                    const float t = static_cast<float>(i) / kSide;
                    const float x = 0.92f * (1.0f - std::pow(t, 2.4f));
                    out[n++] = ImVec2(c.x - hw * x * scale, c.y + hw * (-0.86f + 2.06f * t) * scale);
                }
                return n;
            };
        ImVec2 pts[64];
        // 濃いふち → 白いふち → 地の色 → 内側の明るい面
        int n = outline(1.0f + ol / hw * 1.6f, pts);
        dl->AddConvexPolyFilled(pts, n, WithAlpha(Ink, alpha01));
        n = outline(1.0f + ol / hw * 0.4f, pts);
        dl->AddConvexPolyFilled(pts, n, WithAlpha(White, alpha01));
        n = outline(0.92f, pts);
        dl->AddConvexPolyFilled(pts, n, WithAlpha(body, alpha01));
        n = outline(0.62f, pts);
        dl->AddConvexPolyFilled(pts, n, WithAlpha(Lighten(body, 0.35f), alpha01));
        // 真ん中の星の紋章と、左上の艶
        Star(dl, ImVec2(c.x, c.y - hw * 0.05f), hw * 0.38f, WithAlpha(Lemon, alpha01), WithAlpha(Ink, alpha01), ol * 0.7f);
        dl->AddLine(ImVec2(c.x - hw * 0.55f, c.y - hw * 0.70f), ImVec2(c.x - hw * 0.60f, c.y - hw * 0.15f), WithAlpha(White, alpha01 * 0.75f), ol * 1.2f);
    }

    void Sparkle(ImDrawList* dl, ImVec2 c, float size, ImU32 color)
    {
        if (size <= 0.5f) return;
        const float thin = size * 0.24f;
        dl->AddQuadFilled(ImVec2(c.x, c.y - size), ImVec2(c.x + thin, c.y), ImVec2(c.x, c.y + size), ImVec2(c.x - thin, c.y), color);
        dl->AddQuadFilled(ImVec2(c.x - size, c.y), ImVec2(c.x, c.y - thin), ImVec2(c.x + size, c.y), ImVec2(c.x, c.y + thin), color);
    }
}

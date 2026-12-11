#include "HudLayout.h"
#include "TuningStore.h"
#include "CTexture.h"
#include "../../Application.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

bool HudLayout::s_preview = false;
bool HudLayout::s_loaded = false;
float HudLayout::s_globalScale = 1.35f;  // 全体の倍率の既定値(1080pの画面で、前より35%大きく)

namespace { constexpr float kDefaultGlobalScale = 1.35f; }  // 「すべて既定値に戻す」で戻す値

namespace
{
    constexpr const char* kSaveFile = "Assets/Config/hud_layout.txt";

    // 各要素の既定値。左上の要素(自分の板・制圧中/阻止中)は上から順に積んだ位置にしてある
    const std::array<HudLayout::Element, static_cast<size_t>(HudElement::Count)> kDefaults = { {
        { "SelfBoard",        "自分の板(左上)",         true,  true, ImVec2(0.0f, 0.0f),   ImVec2(20.0f, 16.0f),     1.0f },
        { "ShieldGauge",      "盾の耐久値(右下の装備パネル)", false, true, ImVec2(0.0f, 0.0f),   ImVec2(20.0f, 122.0f),    1.0f },
        { "ZoneStatus",       "制圧中/阻止中",          true,  true, ImVec2(0.0f, 0.0f),   ImVec2(20.0f, 134.0f),    1.0f },  // 盾の耐久は右下にあるので、左上の板のすぐ下に置く
        { "BaseGauge",        "制圧ゲージ・残り時間",   true,  true, ImVec2(0.5f, 0.0f),   ImVec2(0.0f, 12.0f),      1.0f },
        { "OutcomeBanner",    "判定バナー",             true,  true, ImVec2(0.5f, 0.22f),  ImVec2(0.0f, 0.0f),       1.0f },
        { "GuardIcon",        "盾アイコン(パリィ/破壊)", false, true, ImVec2(0.5f, 0.5f),   ImVec2(0.0f, 0.0f),       1.0f },  // 盾の照準として、銃のレティクルと同じ画面中央に置く。位置は動かせない
        { "RespawnCountdown", "復活までのカウントダウン", true,  true, ImVec2(0.5f, 0.5f),   ImVec2(0.0f, 0.0f),       1.0f },
        { "AmmoCount",        "弾数(右下の装備パネル)", false, true, ImVec2(1.0f, 1.0f),   ImVec2(-24.0f, -96.0f),   1.0f },
        { "DashGauge",        "ダッシュ(右下)",         true,  true, ImVec2(1.0f, 1.0f),   ImVec2(-24.0f, -24.0f),   1.0f },
        { "Reticle",          "レティクル",             false, true, ImVec2(0.5f, 0.5f),   ImVec2(0.0f, 0.0f),       1.0f },
        { "NameTag",          "ネームタグ",             false, true, ImVec2(0.0f, 0.0f),   ImVec2(0.0f, 0.0f),       1.0f },
        { "ShieldOverlay",    "一人称の盾(構えている間)", true,  true, ImVec2(0.5f, 1.0f),   ImVec2(0.0f, 0.0f),       1.0f },
        { "HitMarker",        "ヒットマーカー",         false, true, ImVec2(0.5f, 0.5f),   ImVec2(0.0f, 0.0f),       1.0f },
        { "Announcement",     "終盤の告知",             true,  true, ImVec2(0.5f, 0.0f),   ImVec2(0.0f, 92.0f),      1.0f },
        { "Countdown",        "残り10秒のカウントダウン", true,  true, ImVec2(0.5f, 0.36f),  ImVec2(0.0f, 0.0f),       1.0f },
        { "KillLog",          "キルログ(右上)",         true,  true, ImVec2(1.0f, 0.0f),   ImVec2(-16.0f, 48.0f),    1.0f },
        { "ResultPanel",      "決着後の戦績",           true,  true, ImVec2(0.5f, 0.58f),  ImVec2(0.0f, 0.0f),       1.0f },
        { "WeaponSlots",      "武器スロット(左下)",     true,  true, ImVec2(0.0f, 1.0f),   ImVec2(20.0f, -16.0f),    1.0f },
    } };

    std::array<HudLayout::Element, static_cast<size_t>(HudElement::Count)> g_elements = kDefaults;

    // 差し替え用テクスチャの枠。パスはF1から書き換えて保存できる
    struct TextureSlot
    {
        const char* key;
        const char* label;
        const char* defaultPath;
        char path[260];
        std::unique_ptr<CTexture> texture;  // 読み込めた時だけ非null(CTextureはコピー不可なので作り直しで再読み込みする)
    };
    std::array<TextureSlot, static_cast<size_t>(HudTexture::Count)> g_textures = { {
        { "ShieldIcon",       "盾アイコン",       "Assets/Texture/HUD/shield_icon.png", {}, nullptr },
        { "BrokenMark",       "盾破壊の×マーク",  "Assets/Texture/HUD/broken_mark.png", {}, nullptr },
        { "BannerBackground", "判定バナーの背景", "Assets/Texture/HUD/banner.png",      {}, nullptr },
        { "ShieldOverlay",    "一人称の盾",       "Assets/Texture/HUD/shield_fp.png",   {}, nullptr },
    } };

    std::string g_statusMessage;  // 保存・読み込みの結果表示(F1タブ下部)

    void SetPath(TextureSlot& slot, const char* path)
    {
        strncpy_s(slot.path, sizeof(slot.path), path, _TRUNCATE);
    }
}

HudLayout::Element& HudLayout::Get(HudElement e)
{
    return g_elements[static_cast<size_t>(e)];
}

ImVec2 HudLayout::Position(HudElement e)
{
    const Element& el = Get(e);
    const float k = GlobalFactor(e);  // 大きくした分、端からのずらしも広げる(左上に積んだ要素どうしが重ならないように)
    return ImVec2(
        el.anchor.x * static_cast<float>(Application::GetWidth()) + el.offset.x * k,
        el.anchor.y * static_cast<float>(Application::GetHeight()) + el.offset.y * k);
}

float HudLayout::GlobalFactor(HudElement e)
{
    if (e == HudElement::ShieldOverlay) return 1.0f;  // 画面全体を覆う物は大きさを変えない
    const float screen = std::clamp(static_cast<float>(Application::GetHeight()) / 1080.0f, 0.5f, 2.5f);  // 1080pを基準にした画面の大きさ
    return s_globalScale * screen;
}

ImTextureID HudLayout::Texture(HudTexture t, ImVec2* outSize)
{
    TextureSlot& slot = g_textures[static_cast<size_t>(t)];
    if (!slot.texture)
    {
        return ImTextureID{};
    }
    if (outSize)
    {
        *outSize = ImVec2(static_cast<float>(slot.texture->GetWidth()), static_cast<float>(slot.texture->GetHeight()));
    }
    return reinterpret_cast<ImTextureID>(slot.texture->GetSRV());
}

void HudLayout::EnsureLoaded()
{
    if (s_loaded) return;
    s_loaded = true;

    ResetToDefault();
    Load();  // 保存ファイルが無ければ既定値のまま
    ReloadTextures();
}

void HudLayout::ResetToDefault()
{
    g_elements = kDefaults;
    s_globalScale = kDefaultGlobalScale;
    for (auto& slot : g_textures)
    {
        SetPath(slot, slot.defaultPath);
    }
}

void HudLayout::ReloadTextures()
{
    for (auto& slot : g_textures)
    {
        slot.texture.reset();
        // CTexture::Loadは失敗時にエラーをコンソールへ出すので、まだ用意していない画像はここで弾いておく
        if (slot.path[0] == '\0' || !std::filesystem::exists(std::filesystem::path(reinterpret_cast<const char8_t*>(slot.path))))
        {
            continue;
        }
        auto tex = std::make_unique<CTexture>();
        if (tex->Load(std::string(slot.path)) && tex->GetSRV())
        {
            slot.texture = std::move(tex);
        }
    }
}

// 1行1項目の「名前.項目=値」形式で書き出す(手で開いても読めるように)
bool HudLayout::Save()
{
    // ランチャーから起動した時(作業フォルダ=ビルドの出力先)は、gitに入るプロジェクト側のAssetsにも書き出す
    bool anyWritten = false;
    for (const auto& path : TuningStore::SaveTargets(kSaveFile))
    {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream ofs(path, std::ios::trunc);
        if (!ofs) continue;
        anyWritten = true;
        WriteTo(ofs);
    }
    return anyWritten;
}

void HudLayout::WriteTo(std::ostream& ofs)
{
    ofs << "# HUDの配置(F1の「HUD」タブから保存)\n";
    {
        char line[64];
        snprintf(line, sizeof(line), "hud.globalScale=%.3f\n", s_globalScale);  // 全体の倍率
        ofs << line;
    }
    for (const auto& el : g_elements)
    {
        char line[256];
        snprintf(line, sizeof(line), "%s.visible=%d\n%s.anchor=%.4f,%.4f\n%s.offset=%.1f,%.1f\n%s.scale=%.3f\n",
            el.key, el.visible ? 1 : 0,
            el.key, el.anchor.x, el.anchor.y,
            el.key, el.offset.x, el.offset.y,
            el.key, el.scale);
        ofs << line;
    }
    for (const auto& slot : g_textures)
    {
        ofs << "texture." << slot.key << "=" << slot.path << "\n";
    }
}

bool HudLayout::Load()
{
    std::ifstream ifs(kSaveFile);
    if (!ifs) return false;

    std::string line;
    while (std::getline(ifs, line))
    {
        if (line.empty() || line[0] == '#') continue;
        size_t eq = line.find('=');
        size_t dot = line.find('.');
        if (eq == std::string::npos || dot == std::string::npos || dot > eq) continue;

        std::string name = line.substr(0, dot);
        std::string field = line.substr(dot + 1, eq - dot - 1);
        std::string value = line.substr(eq + 1);

        if (name == "hud" && field == "globalScale")
        {
            sscanf_s(value.c_str(), "%f", &s_globalScale);  // 全体の倍率(古い保存ファイルには無いので、無ければ既定値のまま)
            s_globalScale = std::clamp(s_globalScale, 0.5f, 3.0f);
            continue;
        }
        if (name == "texture")
        {
            for (auto& slot : g_textures)
            {
                if (field == slot.key) SetPath(slot, value.c_str());
            }
            continue;
        }

        for (auto& el : g_elements)
        {
            const bool oldName = (name == "TeamHp" && std::string(el.key) == "SelfBoard");  // 前の保存ファイルの名前(HPで倒していた頃の名前)
            if (name != el.key && !oldName) continue;
            if (field == "visible")     el.visible = (value == "1");
            else if (field == "anchor" && el.hasPosition) sscanf_s(value.c_str(), "%f,%f", &el.anchor.x, &el.anchor.y);  // 位置が決まっている要素(照準)は、保存された古い位置を読まない
            else if (field == "offset" && el.hasPosition) sscanf_s(value.c_str(), "%f,%f", &el.offset.x, &el.offset.y);
            else if (field == "scale")  sscanf_s(value.c_str(), "%f", &el.scale);
        }
    }
    return true;
}

void HudLayout::DrawEditorTab()
{
    EnsureLoaded();

    ImGui::Checkbox("プレビュー表示", &s_preview);
    ImGui::SameLine();
    ImGui::TextDisabled("(撃破中・盾破壊などをサンプル値で出して配置を確認する)");

    if (ImGui::Button("保存"))
    {
        g_statusMessage = Save() ? std::string("保存した: ") + kSaveFile : "保存に失敗した";
    }
    ImGui::SameLine();
    if (ImGui::Button("保存した値に戻す"))
    {
        g_statusMessage = Load() ? "保存した値を読み込んだ" : "保存ファイルがまだ無い";
        ReloadTextures();
    }
    ImGui::SameLine();
    if (ImGui::Button("すべて既定値に戻す"))
    {
        ResetToDefault();
        ReloadTextures();
        g_statusMessage = "既定値に戻した(まだ保存していない)";
    }
    if (!g_statusMessage.empty())
    {
        ImGui::TextDisabled("%s", g_statusMessage.c_str());
    }

    ImGui::SeparatorText("全体の大きさ");
    ImGui::SliderFloat("全体の倍率", &s_globalScale, 0.5f, 3.0f, "%.2f");  // 全体の倍率
    ImGui::TextDisabled("  画面の高さ1080pで%.2f倍。画面が小さい時は、その分小さくなる", s_globalScale);

    ImGui::SeparatorText("要素ごとの調整");
    for (size_t i = 0; i < g_elements.size(); i++)
    {
        Element& el = g_elements[i];
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::CollapsingHeader(el.label))
        {
            ImGui::Checkbox("表示", &el.visible);
            if (el.hasPosition)
            {
                ImGui::DragFloat2("基準点(画面比)", &el.anchor.x, 0.005f, 0.0f, 1.0f, "%.3f");
                ImGui::DragFloat2("ずらし(px)", &el.offset.x, 1.0f, -2000.0f, 2000.0f, "%.0f");
            }
            ImGui::SliderFloat("大きさ", &el.scale, 0.3f, 3.0f, "%.2f");
            if (ImGui::Button("この要素を既定値に戻す"))
            {
                el = kDefaults[i];
            }
        }
        ImGui::PopID();
    }

    ImGui::SeparatorText("差し替え用テクスチャ");
    ImGui::TextDisabled("ファイルが無い間は仮の図形で表示する。パスを変えたら「再読み込み」");
    for (size_t i = 0; i < g_textures.size(); i++)
    {
        TextureSlot& slot = g_textures[i];
        ImGui::PushID(1000 + static_cast<int>(i));
        ImGui::InputText(slot.label, slot.path, sizeof(slot.path));
        if (slot.texture)
        {
            ImGui::TextDisabled("  読み込み済み(%dx%d)", slot.texture->GetWidth(), slot.texture->GetHeight());
        }
        else
        {
            ImGui::TextDisabled("  見つからない → 仮の図形で表示中");
        }
        ImGui::PopID();
    }
    if (ImGui::Button("テクスチャを再読み込み"))
    {
        ReloadTextures();
    }
}

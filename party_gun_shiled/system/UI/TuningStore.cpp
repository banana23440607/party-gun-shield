#include "TuningStore.h"
#include "renderer.h"
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>

namespace
{
    constexpr const char* kSaveFile = "Assets/Config/tuning.txt";

    enum class Kind { Float, Int, Bool, Color };
    struct Binding
    {
        const void* owner;
        Kind kind;
        void* value;
    };

    std::map<std::string, Binding> g_bindings;      // 名前→登録中の変数
    std::map<std::string, std::string> g_fileValues; // 名前→保存ファイルにあった値(文字列のまま)
    bool g_loaded = false;

    void EnsureLoaded()
    {
        if (g_loaded) return;
        g_loaded = true;

        std::ifstream ifs(kSaveFile);
        if (!ifs) return;  // まだ一度も保存していない
        std::string line;
        while (std::getline(ifs, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            g_fileValues[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }

    // 保存ファイルの値を変数へ入れる(読めなかった時は変数をそのままにする)
    void ApplyFileValue(const std::string& key, const Binding& b)
    {
        auto it = g_fileValues.find(key);
        if (it == g_fileValues.end()) return;
        const char* s = it->second.c_str();
        switch (b.kind)
        {
        case Kind::Float: { float v; if (sscanf_s(s, "%f", &v) == 1) *static_cast<float*>(b.value) = v; break; }
        case Kind::Int:   { int v;   if (sscanf_s(s, "%d", &v) == 1) *static_cast<int*>(b.value) = v; break; }
        case Kind::Bool:  { int v;   if (sscanf_s(s, "%d", &v) == 1) *static_cast<bool*>(b.value) = (v != 0); break; }
        case Kind::Color:
        {
            float c[4];
            if (sscanf_s(s, "%f,%f,%f,%f", &c[0], &c[1], &c[2], &c[3]) == 4)
            {
                float* dst = static_cast<float*>(b.value);
                for (int i = 0; i < 4; i++) dst[i] = c[i];
            }
            break;
        }
        }
    }

    std::string FormatValue(const Binding& b)
    {
        char buf[128];
        switch (b.kind)
        {
        case Kind::Float: snprintf(buf, sizeof(buf), "%.6g", *static_cast<float*>(b.value)); break;
        case Kind::Int:   snprintf(buf, sizeof(buf), "%d", *static_cast<int*>(b.value)); break;
        case Kind::Bool:  snprintf(buf, sizeof(buf), "%d", *static_cast<bool*>(b.value) ? 1 : 0); break;
        case Kind::Color:
        {
            const float* c = static_cast<float*>(b.value);
            snprintf(buf, sizeof(buf), "%.6g,%.6g,%.6g,%.6g", c[0], c[1], c[2], c[3]);
            break;
        }
        }
        return buf;
    }

    void Bind(const void* owner, const std::string& key, Kind kind, void* value)
    {
        EnsureLoaded();
        Binding b{ owner, kind, value };
        g_bindings[key] = b;
        ApplyFileValue(key, b);
    }
}

namespace TuningStore
{
    void BindFloat(const void* owner, const std::string& key, float* value) { Bind(owner, key, Kind::Float, value); }
    void BindInt(const void* owner, const std::string& key, int* value) { Bind(owner, key, Kind::Int, value); }
    void BindBool(const void* owner, const std::string& key, bool* value) { Bind(owner, key, Kind::Bool, value); }
    void BindColor(const void* owner, const std::string& key, float* rgba) { Bind(owner, key, Kind::Color, rgba); }

    void UnbindOwner(const void* owner)
    {
        for (auto it = g_bindings.begin(); it != g_bindings.end(); )
        {
            if (it->second.owner == owner)
            {
                // 外す前に今の値を覚えておく(後で保存した時に、この値も消さずに書き出すため)
                g_fileValues[it->first] = FormatValue(it->second);
                it = g_bindings.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    std::vector<std::filesystem::path> SaveTargets(const std::filesystem::path& relativePath)
    {
        std::vector<std::filesystem::path> targets{ relativePath };
        // 作業フォルダがビルドの出力先(プロジェクト\x64\構成名)なら、プロジェクト側にも書き出す
        const std::filesystem::path projectDir = std::filesystem::path("..") / "..";
        std::error_code ec;
        if (std::filesystem::exists(projectDir / "party_gun_shiled.vcxproj", ec))
        {
            targets.push_back(projectDir / relativePath);
        }
        return targets;
    }

    void BindLook(const void* owner)
    {
        STYLE& style = Renderer::EditStyle();
        BindColor(owner, "look.skyTop", &style.SkyTop.x);
        BindColor(owner, "look.skyHorizon", &style.SkyHorizon.x);
        BindColor(owner, "look.hemiSky", &style.HemiSky.x);
        BindColor(owner, "look.hemiGround", &style.HemiGround.x);
        BindFloat(owner, "look.fogStart", &style.FogStart);
        BindFloat(owner, "look.fogEnd", &style.FogEnd);
        BindFloat(owner, "look.fogMax", &style.FogMax);
        BindFloat(owner, "look.toonSteps", &style.ToonSteps);
        BindFloat(owner, "look.toonSoftness", &style.ToonSoftness);
        BindFloat(owner, "look.toonShadowFloor", &style.ToonShadowFloor);
        BindFloat(owner, "look.rimStrength", &style.RimStrength);
        BindFloat(owner, "look.patternMode", &style.PatternMode);
        BindFloat(owner, "look.patternScale", &style.PatternScale);
        BindFloat(owner, "look.patternStrength", &style.PatternStrength);
        // 「おもちゃ箱・ジオラマ風」の見た目
        BindColor(owner, "look.shadowTint", &style.ShadowTint.x);
        BindColor(owner, "look.gunSideTint", &style.GunSideTint.x);
        BindColor(owner, "look.shieldSideTint", &style.ShieldSideTint.x);
        BindFloat(owner, "look.pastel", &style.Pastel);
        BindFloat(owner, "look.wallAO", &style.WallAO);
        BindFloat(owner, "look.clouds", &style.Clouds);
        BindFloat(owner, "look.sideTintRange", &style.SideTintRange);
        // 描き方: 画面全体の輪郭線と、本物の影
        POSTFX& post = Renderer::EditPostFx();
        BindFloat(owner, "look.screenOutline", &post.OutlineEnable);
        BindFloat(owner, "look.screenOutlineDarkness", &post.OutlineDarkness);
        BindFloat(owner, "look.screenOutlineDepth", &post.DepthThreshold);
        BindFloat(owner, "look.screenOutlineCrease", &post.CreaseThreshold);
        BindFloat(owner, "look.screenOutlineFadeStart", &post.FadeStart);
        BindFloat(owner, "look.screenOutlineFadeEnd", &post.FadeEnd);
        // かわいく見せる線
        BindFloat(owner, "look.screenOutlineThick", &post.ThickEnable);
        BindFloat(owner, "look.screenOutlineWidth", &post.ThickWidth);
        BindFloat(owner, "look.screenOutlineInner", &post.InnerStrength);
        BindFloat(owner, "look.screenOutlineColor", &post.ColorEnable);
        BindFloat(owner, "look.screenOutlineSaturation", &post.ColorSaturation);
        BindColor(owner, "look.screenOutlineTint", &post.LineTint.x);
        BindFloat(owner, "look.screenOutlineSoft", &post.SoftEnable);
        BindFloat(owner, "look.screenOutlineSoftWidth", &post.SoftWidth);
        BindBool(owner, "look.shadows", Renderer::ShadowsWantedPtr());
        BindFloat(owner, "look.shadowStrength", &Renderer::EditShadow().Strength);
        BindFloat(owner, "look.shadowBias", &Renderer::EditShadow().Bias);
        Renderer::SetStyle(Renderer::GetStyle());

        LIGHT& light = Renderer::EditLight();
        BindColor(owner, "look.sunDirection", &light.Direction.x);
        BindColor(owner, "look.sunDiffuse", &light.Diffuse.x);
        Renderer::SetLight(Renderer::GetLight());
    }

    bool Save(std::string& outMessage)
    {
        EnsureLoaded();
        for (const auto& [key, b] : g_bindings)
        {
            g_fileValues[key] = FormatValue(b);
        }

        bool anyWritten = false;
        std::string written;
        for (const auto& path : SaveTargets(kSaveFile))
        {
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
            std::ofstream ofs(path, std::ios::trunc);
            if (!ofs) continue;
            ofs << "# F1の調整値(「調整値を保存」で書き出し。起動時に読み込んで既定値として使う)\n";
            for (const auto& [key, value] : g_fileValues)
            {
                ofs << key << "=" << value << "\n";
            }
            anyWritten = true;
            if (!written.empty()) written += " / ";
            written += path.lexically_normal().string();
        }
        outMessage = anyWritten ? ("保存した: " + written) : "保存に失敗した";
        return anyWritten;
    }
}

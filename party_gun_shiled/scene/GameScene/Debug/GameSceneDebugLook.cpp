// GameSceneの部品(F1): 見た目のタブ。トゥーン調の陰影・空・霧・マップの模様・ライト・カメラ・輪郭線と影
// F1 の「Debug Tools」の中身は、このフォルダ(scene/GameScene/Debug)の6つのファイルに、タブの種類ごとに分けてある。
// どの関数もタブが開いている間、毎フレーム呼ばれ、中身だけを描く(ImGui::Begin/Endは呼ばない)。登録は GameScene::init() の DebugUI::RegisterDebugFunction
#include "../GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// 見た目のタブ: トゥーン調の陰影・空・霧・マップの模様・ライト・カメラを実機で調整する。
// 陰影・空・霧・模様の設定はRenderer全体で共有しているので、ここで変えるとタイトル画面の見た目にも反映される。
// 見出しごとに関数を分け、style(見た目の値の写し)と changed(変えたか)を見出しの間で受け渡し、最後にまとめて Renderer へ戻す
void GameScene::DebugTabLook()
{
    STYLE style = Renderer::GetStyle();
    bool changed = false;

    DebugLookPreset(style);              // 見た目のプリセット
    DebugLookDrawing();                  // 描き方
    DebugLookToyBox(style, changed);     // おもちゃ箱・ジオラマ風の細かい値
    DebugLookPattern(style, changed);    // マップの模様
    DebugLookToon(style, changed);       // トゥーン調の陰影
    DebugLookSky(style, changed);        // 空・霧

    if (changed)
    {
        Renderer::SetStyle(style);
    }

    DebugLookLight();                    // ライト(太陽)
    DebugLookCamera();                   // カメラ
}

// 見た目のタブ: プリセット(押すと、その見た目の値をまとめて入れる)
void GameScene::DebugLookPreset(STYLE& style)
{
    ImGui::SeparatorText("見た目のプリセット");
    {
        // ボタン1つで、陰影・空・模様・ライト・足元の影・輪郭線をまとめて切り替える(見比べるため)。
        // 押した後は Renderer の値が変わるので、style も読み直す
        if (ImGui::Button("前の見た目")) { ApplyLookPreset(0); style = Renderer::GetStyle(); }
        ImGui::SameLine();
        if (ImGui::Button("A案: おもちゃ箱・ジオラマ風")) { ApplyLookPreset(1); style = Renderer::GetStyle(); }
        ImGui::TextDisabled("  今: %s", m_lookPreset == 1 ? "A案" : "前の見た目");
    }
}

// 見た目のタブ: 描き方(画面全体の輪郭線・本物の影)。輪郭線は描き終わった画面に後から重ねる処理(ポストエフェクト)で引く
void GameScene::DebugLookDrawing()
{
    ImGui::SeparatorText("描き方");
    {
        ImGui::TextDisabled("  MSAA: %u サンプル(ふちのギザギザを消す)", Renderer::GetSampleCount());
        POSTFX& post = Renderer::EditPostFx();
        bool outline = post.OutlineEnable > 0.5f;
        if (ImGui::Checkbox("画面全体の輪郭線", &outline)) post.OutlineEnable = outline ? 1.0f : 0.0f;
        ImGui::SliderFloat("Line Darkness", &post.OutlineDarkness, 0.0f, 1.0f, "%.2f");
        ImGui::TextDisabled("  (線の所の明るさ。小さいほど濃い線)");
        ImGui::SliderFloat("Line Depth Threshold", &post.DepthThreshold, 0.005f, 0.3f, "%.3f");
        ImGui::SliderFloat("Line Crease Threshold", &post.CreaseThreshold, 0.05f, 3.0f, "%.2f");
        ImGui::TextDisabled("  (小さいほど、物の端・角に線が出やすい)");
        ImGui::SliderFloat("Line Fade Start (m)", &post.FadeStart, 5.0f, 150.0f, "%.0f");
        ImGui::SliderFloat("Line Fade End (m)", &post.FadeEnd, 10.0f, 300.0f, "%.0f");
        // かわいく見せる線。3つを別々に入れ切りして見比べられる(シェーダーへ渡す値は 0/1 の float)
        ImGui::TextDisabled("  かわいく見せる線(既定は3つとも入り。3つとも切りなら前の細い線)");
        bool thick = post.ThickEnable > 0.5f;  // ① 外側は太く・内側は薄く
        if (ImGui::Checkbox("① 外側は太く・内側は薄く", &thick)) post.ThickEnable = thick ? 1.0f : 0.0f;
        if (thick)
        {
            ImGui::SliderFloat("Line Width (px)", &post.ThickWidth, 1.0f, 6.0f, "%.1f");
            ImGui::SliderFloat("Inner Line", &post.InnerStrength, 0.0f, 1.0f, "%.2f");
            ImGui::TextDisabled("  (内側=壁の角などの線の濃さ。0で消す)");
        }
        bool colored = post.ColorEnable > 0.5f;  // ② 線を色のある濃い色にする
        if (ImGui::Checkbox("② 線を色のある濃い色に", &colored)) post.ColorEnable = colored ? 1.0f : 0.0f;
        if (colored)
        {
            ImGui::SliderFloat("Line Saturation", &post.ColorSaturation, 1.0f, 3.0f, "%.2f");
            ImGui::ColorEdit4("Line Tint (a=amount)", &post.LineTint.x);
            ImGui::TextDisabled("  (線に混ぜる色。aが混ぜる割合)");
        }
        bool soft = post.SoftEnable > 0.5f;  // ③ 線のふちをぼかす
        if (ImGui::Checkbox("③ 線のふちをぼかす", &soft)) post.SoftEnable = soft ? 1.0f : 0.0f;
        if (soft)
        {
            ImGui::SliderFloat("Line Soft (px)", &post.SoftWidth, 0.3f, 3.0f, "%.1f");
        }
        ImGui::Checkbox("本物の影", Renderer::ShadowsWantedPtr());
        ImGui::SliderFloat("Shadow Strength", &Renderer::EditShadow().Strength, 0.0f, 1.0f, "%.2f");
        ImGui::SliderFloat("Shadow Bias", &Renderer::EditShadow().Bias, 0.0f, 0.005f, "%.4f");
        ImGui::TextDisabled("  (影がまだらになる時は大きく、影が物から離れて見える時は小さく)");
    }
}

// 見た目のタブ: おもちゃ箱・ジオラマ風の細かい値(影の色・パステル・壁の根元の暗さ・雲・陣営側の色・足元の丸い影・キャラの輪郭線)
void GameScene::DebugLookToyBox(STYLE& style, bool& changed)
{
    ImGui::SeparatorText("おもちゃ箱・ジオラマ風の細かい値");
    changed |= ImGui::ColorEdit4("Shadow Tint (a=strength)", &style.ShadowTint.x);
    ImGui::TextDisabled("  (影の色。灰色にくすまず、アニメ調の色の影になる)");
    changed |= ImGui::SliderFloat("Pastel", &style.Pastel, 0.0f, 1.0f, "%.2f");
    changed |= ImGui::SliderFloat("Wall AO", &style.WallAO, 0.0f, 1.0f, "%.2f");
    ImGui::TextDisabled("  (壁の根元を暗くする強さ)");
    changed |= ImGui::SliderFloat("Clouds", &style.Clouds, 0.0f, 1.0f, "%.2f");
    changed |= ImGui::ColorEdit4("Gun Side Tint", &style.GunSideTint.x);
    changed |= ImGui::ColorEdit4("Shield Side Tint", &style.ShieldSideTint.x);
    changed |= ImGui::SliderFloat("Side Tint Range (m)", &style.SideTintRange, 0.0f, 40.0f, "%.0f");
    ImGui::TextDisabled("  (マップの真ん中から、陣営の色が最大になるまでの距離。0で色分けなし)");
    ImGui::Checkbox("Blob Shadow", &m_blobShadowEnabled);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150.0f);
    ImGui::SliderFloat("##blobAlpha", &m_blobShadowAlpha, 0.0f, 0.8f, "%.2f");
    ImGui::SliderFloat("Outline Width", &m_outlineGrow, 1.0f, 1.05f, "%.3f");  // キャラの輪郭線: 体を何倍に膨らませて裏側を描くか
    {
        bool outlineChanged = ImGui::ColorEdit3("Gun Outline", &m_gunOutlineColor.x);
        outlineChanged |= ImGui::ColorEdit3("Shield Outline", &m_shieldOutlineColor.x);
        if (outlineChanged) UpdateOutlineMaterials();
    }
}

// 見た目のタブ: マップの模様
void GameScene::DebugLookPattern(STYLE& style, bool& changed)
{
    ImGui::SeparatorText("マップの模様(画像なし、座標から描く)");
    {
        const char* items[] = { "なし", "格子", "市松", "タイル", "レンガ(壁)+タイル(床)", "やさしい(おもちゃ箱風)", "ポップ柄(種類ごと)" };
        int mode = static_cast<int>(style.PatternMode + 0.5f);  // シェーダーへは float で渡しているので、四捨五入して番号に戻す
        if (ImGui::Combo("Pattern", &mode, items, IM_ARRAYSIZE(items)))
        {
            style.PatternMode = static_cast<float>(mode);
            changed = true;
        }
        changed |= ImGui::SliderFloat("Pattern Size (m)", &style.PatternScale, 0.25f, 8.0f, "%.2f");
        changed |= ImGui::SliderFloat("Pattern Strength", &style.PatternStrength, 0.0f, 1.0f, "%.2f");
    }
}

// 見た目のタブ: トゥーン調の陰影
void GameScene::DebugLookToon(STYLE& style, bool& changed)
{
    ImGui::SeparatorText("トゥーン調の陰影");
    changed |= ImGui::SliderFloat("Toon Steps", &style.ToonSteps, 1.0f, 6.0f, "%.0f");
    changed |= ImGui::SliderFloat("Toon Softness", &style.ToonSoftness, 0.0f, 0.5f, "%.2f");
    ImGui::TextDisabled("  (段の境目のぼかし。0でくっきり)");
    changed |= ImGui::SliderFloat("Shadow Floor", &style.ToonShadowFloor, 0.0f, 1.0f, "%.2f");
    ImGui::TextDisabled("  (一番暗い段の明るさ)");
    changed |= ImGui::SliderFloat("Rim Light", &style.RimStrength, 0.0f, 1.0f, "%.2f");
    changed |= ImGui::ColorEdit3("Ambient (Sky)", &style.HemiSky.x);
    changed |= ImGui::ColorEdit3("Ambient (Ground)", &style.HemiGround.x);
}

// 見た目のタブ: 空・霧
void GameScene::DebugLookSky(STYLE& style, bool& changed)
{
    ImGui::SeparatorText("空・霧");
    changed |= ImGui::ColorEdit3("Sky Top", &style.SkyTop.x);
    changed |= ImGui::ColorEdit3("Sky Horizon / Fog", &style.SkyHorizon.x);
    changed |= ImGui::SliderFloat("Fog Start (m)", &style.FogStart, 0.0f, 200.0f, "%.0f");
    changed |= ImGui::SliderFloat("Fog End (m)", &style.FogEnd, 0.0f, 400.0f, "%.0f");
    changed |= ImGui::SliderFloat("Fog Max", &style.FogMax, 0.0f, 1.0f, "%.2f");
}

// 見た目のタブ: ライト(太陽)
void GameScene::DebugLookLight()
{
    ImGui::SeparatorText("ライト(太陽)");
    {
        LIGHT light = Renderer::GetLight();
        bool lightChanged = false;
        // 向きは「水平の方角(度。+Zが0)」と「高さ(度。地平線が0、真上が90)」で触る(xyzを直接触るより分かりやすい)。
        // Direction は光の進む向きなので、太陽が上にある時は y が負になる
        const Vector3 dir(light.Direction.x, light.Direction.y, light.Direction.z);
        float azimuth = DirectX::XMConvertToDegrees(std::atan2(dir.x, dir.z));
        float elevation = DirectX::XMConvertToDegrees(std::asin(std::clamp(-dir.y, -1.0f, 1.0f)));
        lightChanged |= ImGui::SliderFloat("Sun Azimuth", &azimuth, -180.0f, 180.0f, "%.0f deg");
        lightChanged |= ImGui::SliderFloat("Sun Elevation", &elevation, 5.0f, 90.0f, "%.0f deg");
        float intensity = light.Diffuse.x;
        lightChanged |= ImGui::SliderFloat("Sun Intensity", &intensity, 0.0f, 3.0f, "%.2f");
        if (lightChanged)
        {
            const float az = DirectX::XMConvertToRadians(azimuth);
            const float el = DirectX::XMConvertToRadians(elevation);
            light.Direction = Vector4(std::sin(az) * std::cos(el), -std::sin(el), std::cos(az) * std::cos(el), 0.0f);
            light.Diffuse = Color(intensity, intensity, intensity, 1.0f);
            Renderer::SetLight(light);
        }
    }
}

// 見た目のタブ: カメラ(視野角・肩越しの位置・壁際の動き・試合開始の演出)
void GameScene::DebugLookCamera()
{
    ImGui::SeparatorText("カメラ");
    ImGui::SliderFloat("FOV (Third Person)", &m_cameraFovDeg, 35.0f, 90.0f, "%.0f deg");
    ImGui::SliderFloat("FOV (Guard)", &m_aimFovDeg, 30.0f, 90.0f, "%.0f deg");
    ImGui::SliderFloat("Shoulder Offset", &m_cameraShoulderOffset, 0.0f, 2.0f, "%.2f m");
    ImGui::Checkbox("右が壁の時は左肩へ持ち替える", &m_cameraAutoSwap);
    ImGui::SameLine();
    ImGui::TextDisabled("(今: %s)", m_cameraSide > 0.0f ? "右肩" : "左肩");
    ImGui::Checkbox("後ろが壁の時は斜め上から見下ろす", &m_cameraWallLift);  // カメラを支える腕を上へ起こして、斜め上から見る
    ImGui::SameLine();
    ImGui::TextDisabled("(今: %.0f°)", DirectX::XMConvertToDegrees(m_cameraWallTilt));
    ImGui::SliderFloat("Wall Tilt Max", &m_cameraWallTiltMaxDeg, 0.0f, 70.0f, "%.0f deg");  // 腕を起こす一番大きい角度
    ImGui::SliderFloat("Wall Raise", &m_cameraWallRaise, 0.0f, 1.5f, "%.2f m");  // 壁で寄った時に、向きを変えずに持ち上げる高さ
    ImGui::TextDisabled("(今: 持ち上げ %.2f m / 自分の透け %.0f%%)", m_cameraLift, m_selfDither * 100.0f);
    ImGui::Checkbox("吹っ飛ばされている間は少し引く", &m_cameraFlyPull);
    ImGui::Checkbox("着地でカメラを軽く沈ませる", &m_cameraLandDip);
    ImGui::Checkbox("ガード中のカメラを肩越しにする(OFFで一人称)", &m_shoulderAim);
    ImGui::SliderFloat("ガード中の肩越しの距離", &m_aimShoulderDistance, 1.0f, 5.0f, "%.1f m");
    ImGui::SliderFloat("Match Intro", &m_introDuration, 0.0f, 6.0f, "%.1f sec");
    ImGui::TextDisabled("  (試合開始時に自陣のスポーン地点を見せる演出の長さ。0で無し)");
    ImGui::SliderFloat("Intro Hold", &m_introHoldRatio, 0.0f, 0.95f, "%.2f");
    ImGui::TextDisabled("  (そのうちスポーン地点を映したままにする割合。残りでいつものカメラへ寄る)");
    ImGui::SliderFloat("Intro Shot Height", &m_introShotHeight, 2.0f, 30.0f, "%.1f m");
    ImGui::SliderFloat("Intro Shot Distance", &m_introShotDistance, 4.0f, 40.0f, "%.1f m");
    ImGui::SliderFloat("Intro FOV", &m_introFovDeg, 30.0f, 90.0f, "%.0f deg");
    if (ImGui::Button("開始演出を試す"))
    {
        // カメラだけでなく、自分が光の柱と一緒に降り立つところも再生する
        m_introTimer = m_introDuration;
        if (m_player->GetTeam() != PlayerTeam::Neutral)
        {
            StartSpawnFx(m_myPlayerId, static_cast<int>(m_player->GetTeam()), true, kMatchSpawnDelay);
        }
    }
}



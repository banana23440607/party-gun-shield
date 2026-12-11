#pragma once

#include <d3d11.h>
#include <vector>
#include <string>
#include <utility>
#include <functional>
#include "../../Application.h"

#include "../imgui/imgui.h"
#include "../imgui/imgui_impl_dx11.h"
#include "../imgui/imgui_impl_win32.h"

// ImGui の準備と、毎フレームの描画をまとめるクラス(全部 static)。
// F1の「Debug Tools」の窓(登録されたタブを並べる)と、F1に関係なくいつも描くHUDの関数を持つ
class DebugUI {
    // F1で出すデバッグ表示は、ウィンドウ1枚にタブを並べてまとめて表示する(機能ごとにウィンドウが
    // バラバラに出ると見づらいため、ブラウザのタブのような切り替え式にしている)
    struct DebugTab
    {
        int id;
        std::string name;                 // タブの見出し
        std::function<void(void)> draw;   // タブの中身を描く関数(ImGui::Begin/Endは呼ばない)
    };
    static std::vector<DebugTab> m_debugTabs;  // 登録ID付きのデバッグタブ一覧(登録順に並ぶ。表示中はドラッグで並べ替え可)
    static std::vector<std::pair<int, std::function<void(void)>>> m_hudfunction;    // 登録ID付きのHUD表示関数一覧(F1で隠れないゲーム常設UI用)
    static int m_nextId;  // 次に発行する登録ID
    static bool m_visible;  // デバッグUI全体を表示するかどうか
    static bool m_mouseExclusive;  // trueの間、マウスをImGuiに渡さずゲーム側専有にする(カーソル非表示中の誤操作防止)

    // ウィンドウを小さくリサイズした時(複数ウィンドウを並べてテストする時など)、ImGuiのUIが
    // 画面に対して大きすぎて操作しづらくならないよう、ウィンドウサイズに応じて自動で縮小する
    static ImGuiStyle m_BaseStyle;   // 基準サイズ(初期ウィンドウサイズ)での素のスタイル。毎回これに掛け算してスケールする
    static float m_LastAppliedScale; // 直前に適用したスケール値(変化していない時に毎フレーム計算し直さないためのキャッシュ)

    // HUDの大きな文字(数字・英字・バナー)用のフォント(56px)。普段の文字と同じ太い丸い字で、日本語は、かな・記号と
    // 画面に出す漢字(UiGlyphs.h)だけを入れてある。その字が見つからない時は Kenney Future(英数字だけの字)になる
    static ImFont* m_displayFont;
    // 「遊び方」用の大きい日本語フォント(36px。遊び方で使う文字だけを入れてある)
    static ImFont* m_guideFont;
    static ImFont* m_debugFont;  // F1(調整用の窓)だけに使う、細かい数字が読みやすいメイリオ(Releaseでは作らず、nullptrのまま)
public:
    // 読み込みに失敗していた場合(ファイルパス違い等)は既定フォントへ自動でフォールバックする
    static ImFont* GetDisplayFont() { return m_displayFont ? m_displayFont : ImGui::GetFont(); }
    static ImFont* GetGuideFont() { return m_guideFont ? m_guideFont : ImGui::GetFont(); }

    // ImGui を準備する(起動時に1回。フォント・見た目・入力の設定)
    static void Init(ID3D11Device* device, ID3D11DeviceContext* context);

    // デバッグ表示(タブ1枚分)の登録。F1で出る「Debug Tools」ウィンドウにtabNameのタブとして並ぶ。
    // fはタブの中身だけを描く(ImGui::Begin/Endは呼ばない)。戻り値は解除時に使うID
    static int RegisterDebugFunction(const std::string& tabName, std::function<void(void)> f);

    // 登録済みデバッグ表示関数の解除（シーン破棄時などに呼ぶ）
    static void RemoveDebugFunction(int id);

    // HUD表示関数の登録(レティクル等、F1のデバッグ表示切替に関係なく常に描画したいもの用)。戻り値は解除時に使うID
    static int RegisterHudFunction(std::function<void(void)> f);

    // 登録済みHUD表示関数の解除（シーン破棄時などに呼ぶ）
    static void RemoveHudFunction(int id);

    // デバッグUI全体の表示・非表示を切り替える
    static void ToggleVisible() { m_visible = !m_visible; }

    // マウスをゲーム専有(ImGuiに渡さない)にするかどうかを設定する(カーソル非表示中に呼ぶ想定)
    static void SetMouseExclusive(bool exclusive) { m_mouseExclusive = exclusive; }

    // マウス専有中かどうか(WndProcでImGuiにマウスメッセージを渡すかどうかの判定に使う)
    static bool IsMouseExclusive() { return m_mouseExclusive; }

    // 毎フレーム呼ぶ。F1の窓(出している時だけ)とHUDを描き、画面へ出す
    static void Render();

private:
    static void RenderDebugWindow();  // 登録済みのデバッグタブを、タブ切り替え式のウィンドウ1枚にまとめて描く
    // ---- Init の部品(フォントを作る) ----
    static void LoadFonts();                                              // 4つのフォントを作る
    static const ImWchar* MainGlyphRanges();                              // 普段の文字と F1 の文字に入れる文字の範囲
    static void AddDisplayFont(bool popFontFound, const char* popFontFile);  // HUDの大きな文字(56px)
    static void AddGuideFont(bool popFontFound, const char* popFontFile);    // 遊び方の文字(36px)
public:

    static void DisposeUI();  // 終了時に ImGui を片付ける
};
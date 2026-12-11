#include "DebugUI.h"
#include "TuningStore.h"
#include "HudLayout.h"
#include "HowToPlay.h"
#include "PopUI.h"
#include "UiGlyphs.h"
#include "../Audio/SoundManager.h"
#include "../../main.h"
#include <cfloat>
#include <algorithm>
#include <imm.h>                 // IME(日本語入力)の開閉制御に使う

// 確かめ用: PGS_DEBUG_TAB で開くタブの見出し(UTF-8)と、もう選んだか
namespace
{
    std::string s_envTab;
    bool s_envTabSelected = false;
}
#pragma comment(lib, "imm32.lib")

std::vector<DebugUI::DebugTab> DebugUI::m_debugTabs;
std::vector<std::pair<int, std::function<void(void)>>> DebugUI::m_hudfunction;
int DebugUI::m_nextId = 0;
bool DebugUI::m_visible = false;  // バランス調整をしない間は既定でOFF。F1キーで表示切替(ToggleVisible)
bool DebugUI::m_mouseExclusive = false;
ImGuiStyle DebugUI::m_BaseStyle;
float DebugUI::m_LastAppliedScale = 1.0f;
ImFont* DebugUI::m_displayFont = nullptr;
ImFont* DebugUI::m_guideFont = nullptr;
ImFont* DebugUI::m_debugFont = nullptr;

// ImGui の準備(フォントを作る部品の関数は、この下に並ぶ)
void DebugUI::Init(ID3D11Device* device, ID3D11DeviceContext* context)
{

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;     // キーボードでメニューを選べるようにする
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;      // パッドでメニューを選べるようにする(使える時は Render で絞る)

    // 見た目
    ImGui::StyleColorsDark();
    PopUI::ApplyTheme(ImGui::GetStyle());  // ポップで可愛い見た目(ぶどう色の板・白いふち・キャンディ色)

    LoadFonts();  // 普段の文字・F1の文字・HUDの大きな文字・遊び方の文字

    // ImGui を Win32 と DirectX11 につなぐ
    ImGui_ImplWin32_Init(Application::GetWindow());
    ImGui_ImplDX11_Init(device, context);

    // 起動時のウィンドウサイズを「等倍」の基準として、素のスタイルを控えておく
    // (Render()側で毎フレーム「この基準×スケール」を適用する。基準を持たずに毎回ScaleAllSizes()すると
    //  呼ぶたびにどんどん縮小/拡大が掛け合わさってしまうため)
    m_BaseStyle = ImGui::GetStyle();
}

// 4つのフォントを作る(普段の文字・F1の文字・HUDの大きな文字・遊び方の文字)
void DebugUI::LoadFonts()
{
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.MergeMode = false;

    // 普段の文字: 太くて丸っこい Noto Sans JP Black(同梱、SIL OFL)。メニュー・名前の札・HUDの日本語に使う。
    // ポップな見た目に合わせて太い字にしている。見つからない時はメイリオにする
    const char* kPopFontFile = "Assets/font/NotoSansJP-Black.otf";
    const bool popFontFound = (GetFileAttributesA(kPopFontFile) != INVALID_FILE_ATTRIBUTES);
    io.Fonts->AddFontFromFileTTF(
        popFontFound ? kPopFontFile : "C:\\Windows\\Fonts\\meiryo.ttc",
        popFontFound ? 19.0f : 18.0f,
        &cfg,
        MainGlyphRanges()   // 日本語と、遊び方の記号を入れる
    );

    // F1(調整用の窓)の文字は、細かい数字が読みやすいメイリオのままにする
    // (Release では作らない。日本語を全部入れたフォントをもう1つ作る分、起動が遅くなるため。
    //  F1は開発用の窓なので、Releaseでは普段の文字で出す)
#ifdef _DEBUG
    m_debugFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\meiryo.ttc", 18.0f, &cfg, MainGlyphRanges());
#endif

    AddDisplayFont(popFontFound, kPopFontFile);  // HUDの大きな文字
    AddGuideFont(popFontFound, kPopFontFile);    // 遊び方の文字

    io.Fonts->Build();
}

// 普段の文字と F1 の文字に入れる文字の範囲。日本語の文字に加えて、「遊び方」で使う丸数字(①②…)・矢印(⇔)・記号(★●■)も読み込む。
// ImGuiの日本語の範囲にはこれらが入っておらず、そのままだと「?」になる。範囲の表はフォントを作り終えるまで残す必要があるのでstaticにする
const ImWchar* DebugUI::MainGlyphRanges()
{
    ImGuiIO& io = ImGui::GetIO();
    static ImVector<ImWchar> s_glyphRanges;
    if (s_glyphRanges.empty())
    {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesJapanese());
        static const ImWchar kExtraRanges[] =
        {
            0x2190, 0x21FF,  // 矢印(→ ⇔ など)
            0x2460, 0x24FF,  // 丸数字(①〜)
            0x25A0, 0x25FF,  // 図形(■ ● など)
            0x2600, 0x26FF,  // 記号(★ など)
            0,
        };
        builder.AddRanges(kExtraRanges);
        builder.BuildRanges(&s_glyphRanges);
    }
    return s_glyphRanges.Data;
}

// HUDの大きな文字(数字・英字・バナー)用。普段の文字と同じ太い丸っこい字を大きめ(56px)に作って、縮めて使う
// (その字が見つからない時だけ、Kenney Future(英数字だけの角ばった字)にする)。
// 日本語は、かな・記号と、画面に出す文章に出てくる漢字(UiGlyphs.h)だけを入れて、文字の画像を小さく保つ
void DebugUI::AddDisplayFont(bool popFontFound, const char* popFontFile)
{
    ImGuiIO& io = ImGui::GetIO();
    static ImVector<ImWchar> s_displayRanges;  // フォントを作り終えるまで残す必要があるのでstatic
    if (s_displayRanges.empty())
    {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());  // 英数字
        static const ImWchar kKanaRanges[] =
        {
            0x3000, 0x30FF,  // 句読点・ひらがな・カタカナ
            0xFF00, 0xFFEF,  // 全角の英数字・記号
            0x2190, 0x21FF,  // 矢印
            0x2460, 0x24FF,  // 丸数字
            0x25A0, 0x25FF,  // 図形
            0x2600, 0x26FF,  // 記号(★など)
            0,
        };
        builder.AddRanges(kKanaRanges);
        builder.AddText(kUiKanji);                              // 画面に出す漢字
        builder.AddText(HowToPlay::AllText().c_str());
        builder.BuildRanges(&s_displayRanges);
    }
    ImFontConfig displayCfg;
    displayCfg.OversampleH = 1;  // 56pxの大きな字は、横になめらかにする処理(2倍)が無くてもきれい。作る時間を減らす
    displayCfg.OversampleV = 1;
    displayCfg.MergeMode = false;
    m_displayFont = io.Fonts->AddFontFromFileTTF(
        popFontFound ? popFontFile : "Assets/Texture/kenney_ui-pack/Font/Kenney Future.ttf",
        56.0f,
        &displayCfg,
        popFontFound ? s_displayRanges.Data : nullptr
    );
}

// 「遊び方」用の大きい日本語フォント。18pxの文字を引き伸ばすとぼやけるので、36pxで別に用意する。
// 漢字を全部入れると文字の画像がとても大きくなるため、遊び方で使う文字(と英数字・記号)だけを入れる
void DebugUI::AddGuideFont(bool popFontFound, const char* popFontFile)
{
    ImGuiIO& io = ImGui::GetIO();
    static ImVector<ImWchar> s_guideRanges;  // フォントを作り終えるまで残す必要があるのでstatic
    if (s_guideRanges.empty())
    {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());  // 英数字
        builder.AddText(HowToPlay::AllText().c_str());          // 遊び方で使う日本語・記号
        builder.BuildRanges(&s_guideRanges);
    }
    ImFontConfig guideCfg;
    guideCfg.OversampleH = 1;    // 36pxの大きな字なので、横になめらかにする処理は要らない
    guideCfg.OversampleV = 1;
    m_guideFont = io.Fonts->AddFontFromFileTTF(popFontFound ? popFontFile : "C:\\Windows\\Fonts\\meiryo.ttc", 36.0f, &guideCfg, s_guideRanges.Data);  // 遊び方も同じ太い字
}

void DebugUI::DisposeUI() {
    // 片付け
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

// デバッグタブの登録
int DebugUI::RegisterDebugFunction(const std::string& tabName, std::function<void(void)> f) {
    int id = m_nextId++;  // この登録専用のID発行
    m_debugTabs.push_back({ id, tabName, std::move(f) });
    return id;
}

// 登録済みデバッグタブの解除
void DebugUI::RemoveDebugFunction(int id) {
    std::erase_if(m_debugTabs, [id](const auto& tab) { return tab.id == id; });
}

// HUD表示関数の登録
int DebugUI::RegisterHudFunction(std::function<void(void)> f) {
    int id = m_nextId++;  // デバッグ関数と同じ採番カウンタを共有する(登録リストが別なのでIDが被っても問題ない)
    m_hudfunction.emplace_back(id, std::move(f));
    return id;
}

// 登録済みHUD表示関数の解除
void DebugUI::RemoveHudFunction(int id) {
    std::erase_if(m_hudfunction, [id](const auto& entry) { return entry.first == id; });
}

void DebugUI::RenderDebugWindow()
{
    // 初回だけ左上に置く(以後はユーザーが動かした位置・大きさをImGuiが覚えている)
    ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(560.0f, 640.0f), ImGuiCond_FirstUseEver);

    // ブラウザのタブ風の見た目: 選択中のタブはウィンドウ本体と同じ色でつながって見え、上辺にオレンジの線が付く。
    // 選択していないタブは一段暗くして背景に沈める
    const ImVec4 body = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
    const ImVec4 bodyOpaque(body.x + 0.06f, body.y + 0.06f, body.z + 0.08f, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, 7.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, bodyOpaque);
    ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(0.10f, 0.11f, 0.14f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TabHovered, ImVec4(0.22f, 0.24f, 0.30f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TabSelected, bodyOpaque);
    ImGui::PushStyleColor(ImGuiCol_TabSelectedOverline, ImVec4(1.0f, 0.55f, 0.15f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TabDimmed, ImVec4(0.10f, 0.11f, 0.14f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TabDimmedSelected, bodyOpaque);
    ImGui::PushStyleColor(ImGuiCol_TabDimmedSelectedOverline, ImVec4(0.7f, 0.4f, 0.15f, 1.0f));

    if (m_debugFont) ImGui::PushFont(m_debugFont);  // F1は読みやすいメイリオで(Releaseでは作らないので普段の文字)
    ImGui::Begin("Debug Tools (F1)", nullptr, ImGuiWindowFlags_NoCollapse);

    ImGuiIO& io = ImGui::GetIO();
    ImGui::TextDisabled("%.3f ms/frame (%.1f FPS)", 1000.0f / io.Framerate, io.Framerate);

    // 全タブの調整値(HUDの配置も含む)をまとめて保存する。次回起動時からこの値が既定になる
    {
        static std::string s_saveMessage;
        static double s_saveMessageTime = -100.0;
        ImGui::SameLine();
        if (ImGui::Button("調整値を保存"))
        {
            std::string message;
            const bool tuningOk = TuningStore::Save(message);
            const bool hudOk = HudLayout::Save();
            s_saveMessage = (tuningOk && hudOk) ? message : std::string("保存に失敗した項目がある: ") + message;
            s_saveMessageTime = ImGui::GetTime();
        }
        if (ImGui::GetTime() - s_saveMessageTime < 5.0)
        {
            ImGui::TextDisabled("%s", s_saveMessage.c_str());
        }
    }

    // タブはドラッグで並べ替えでき、入り切らない時は左右スクロール+一覧ボタンで選べる
    const ImGuiTabBarFlags tabBarFlags = ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll
        | ImGuiTabBarFlags_TabListPopupButton | ImGuiTabBarFlags_DrawSelectedOverline;
    if (ImGui::BeginTabBar("##DebugTabs", tabBarFlags))
    {
        // 登録関数(シーン遷移などを伴うもの)が自分自身の登録解除・新規登録を行うことがあるため、
        // 元のm_debugTabsを直接回さず、このフレーム分のスナップショット(コピー)を回す
        // (直接回すと、実行中にvectorが書き換わってイテレータが無効化されクラッシュし得る)
        auto tabsSnapshot = m_debugTabs;
        for (auto& tab : tabsSnapshot)
        {
            // 見出しが同じでも別タブとして扱えるよう、ImGui上のIDには登録IDを付ける(表示は見出しのみ)
            const std::string label = tab.name + "##tab" + std::to_string(tab.id);
            // 確かめ用(PGS_DEBUG_TAB): 指定されたタブを、最初に見つけた1回だけ選ぶ
            ImGuiTabItemFlags itemFlags = ImGuiTabItemFlags_None;
            if (!s_envTabSelected && !s_envTab.empty() && tab.name == s_envTab)
            {
                itemFlags = ImGuiTabItemFlags_SetSelected;
                s_envTabSelected = true;
            }
            if (ImGui::BeginTabItem(label.c_str(), nullptr, itemFlags))
            {
                ImGui::BeginChild("##TabContent", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
                tab.draw();
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }

    ImGui::End();
    if (m_debugFont) ImGui::PopFont();
    ImGui::PopStyleColor(8);
    ImGui::PopStyleVar(2);
}

void DebugUI::Render() {
    // ウィンドウが基準サイズ(SCREEN_WIDTH/HEIGHT)より小さい時、ImGuiのUIが画面に対して大きすぎて
    // 操作しづらくなる(複数ウィンドウを並べてテストする時など)。今のウィンドウサイズに合わせて
    // フォント・全ウィジェットのサイズを縮小/拡大する(サイズが変わっていない時は毎フレーム計算し直さない)
    {
        float scaleW = static_cast<float>(Application::GetWidth()) / static_cast<float>(SCREEN_WIDTH);
        float scaleH = static_cast<float>(Application::GetHeight()) / static_cast<float>(SCREEN_HEIGHT);
        float scale = std::min(scaleW, scaleH);
        // 小さくなりすぎ/大きくなりすぎを防ぐ。下限0.7はフォント18pxが約13pxになる値で、日本語が読める大きさの目安
        scale = std::clamp(scale, 0.7f, 1.5f);

        if (scale != m_LastAppliedScale)
        {
            ImGui::GetStyle() = m_BaseStyle;       // 基準スタイルに戻してから
            ImGui::GetStyle().ScaleAllSizes(scale); // 今回のスケールを掛け直す(掛け算の積み重ねを防ぐ)
            ImGui::GetIO().FontGlobalScale = scale;
            m_LastAppliedScale = scale;
        }
    }

    // パッドでメニューを選べるのは、カーソルを出している間(メニュー画面)で、しかも自分の窓が手前の時だけにする。
    // ゲーム操作中にAやスティックがメニューのボタンを動かさないように、またデモで窓を並べた時に裏の窓まで動かないように
    {
        DWORD foregroundPid = 0;  // 手前の窓のプロセス
        GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
        ImGuiIO& io = ImGui::GetIO();
        if (!m_mouseExclusive && foregroundPid == GetCurrentProcessId()) io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
        else                                                             io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
    }

    // ImGuiの新しいフレームを開始
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();

    // マウス専有中(カーソル非表示中)は、実際のカーソル座標を画面外扱いにしてImGuiのどのウィジェットにも当たらないようにする
    // (io.MousePosを直接上書きしても、この後のImGui::NewFrame()がイベントキュー(WM_MOUSEMOVE由来)の内容で
    //  上書きしてしまうため、同じイベントキューAPI(AddMousePosEvent)経由で一番最後に追加して勝たせる)
    if (m_mouseExclusive)
    {
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }

    ImGui::NewFrame();

    // 確かめ用: 環境変数 PGS_DEBUG_TAB=タブの見出し(例: バランス)で起動すると、F1 の窓をそのタブを選んだ状態で開く
    {
        static bool s_envChecked = false;  // 環境変数を見たか(最初の1回だけ見る)
        if (!s_envChecked)
        {
            s_envChecked = true;
            wchar_t* value = nullptr;  // 環境変数の中身(日本語の見出しを正しく読むため、ワイド文字で読む)
            size_t len = 0;
            if (_wdupenv_s(&value, &len, L"PGS_DEBUG_TAB") == 0 && value != nullptr)
            {
                const int bytes = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);  // タブの見出しと同じ UTF-8 へ
                if (bytes > 1)
                {
                    s_envTab.resize(static_cast<size_t>(bytes - 1));
                    WideCharToMultiByte(CP_UTF8, 0, value, -1, s_envTab.data(), bytes, nullptr, nullptr);
                    m_visible = true;
                }
                free(value);
            }
        }
    }

    // F1の窓は出している時だけ描く(フレームはいつも始めて終える。ImGuiの内部状態を毎フレーム一貫させるため)
    if (m_visible)
    {
        RenderDebugWindow();
    }

    // HUD関数の実行(レティクル等。F1でのデバッグ表示切替に関係なく常に描画する)
    // 上と同じ理由で、こちらもスナップショットを回す
    auto hudFunctionsSnapshot = m_hudfunction;
    for (auto& [id, f] : hudFunctionsSnapshot)
    {
        f();
    }

    // テキスト入力欄がアクティブでない間は日本語入力(IME)を閉じて直接入力(半角英数)に戻しておく。
    // ニックネーム入力の後にIMEが日本語モードのままだと、フォーカスが外れた後のキー操作(WASD・ショートカット等)が
    // 変換対象になり、変換候補ウィンドウが画面に残ってしまうため。
    // 入力欄にフォーカスがある間(WantTextInput=true)は触らないので、そこでIMEをONにして日本語入力できる
    if (!ImGui::GetIO().WantTextInput)
    {
        if (HWND imeHwnd = Application::GetWindow())
        {
            if (HIMC himc = ImmGetContext(imeHwnd))
            {
                if (ImmGetOpenStatus(himc))
                {
                    ImmSetOpenStatus(himc, FALSE);
                }
                ImmReleaseContext(imeHwnd, himc);
            }
        }
    }

    // フレームのレンダリングを完了
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    // このフレームでカーソルが乗った・押したボタンがあれば、メニューの音を鳴らす
    SoundManager::UpdateUiSounds();
}
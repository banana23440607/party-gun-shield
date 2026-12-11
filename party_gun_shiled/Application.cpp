//-----------------------------------------------------------------------------
// 読み込むヘッダー
//-----------------------------------------------------------------------------
#include <Windows.h>
#include <cstdint>
#include "Application.h"
#include "game.h"
#include "system/imgui/imgui.h"
#include "system/Rendering/renderer.h"
#include "system/UI/DebugUI.h"

//-----------------------------------------------------------------------------
// 定数
//-----------------------------------------------------------------------------
constexpr auto ClassName = TEXT("party_gun_shiled");        //!< 窓の種類(ウィンドウクラス)の名前
constexpr auto WindowName = TEXT("party_gun_shiled");        //!< 窓の名前

//-----------------------------------------------------------------------------
// クラスの static な変数
//-----------------------------------------------------------------------------
HINSTANCE  Application::m_hInst;        //!< インスタンスハンドル
HWND       Application::m_hWnd;         //!< 窓のハンドル
uint32_t   Application::m_Width;        //!< 窓の横幅
uint32_t   Application::m_Height;       //!< 窓の縦幅
bool       Application::m_borderless = true;  //!< 起動した時は枠なしの全画面から始める

// ImGuiのWin32プロシージャハンドラ(マウス対応)
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

///////////////////////////////////////////////////////////////////////////////
// Application クラス
///////////////////////////////////////////////////////////////////////////////

/**
 * @brief 窓の大きさを決めて作る。
 * @param width 窓の横幅
 * @param height 窓の縦幅
 * @details 窓の大きさを覚え、タイマーの細かさを1msにする(待つ時間を細かく測れるように)。
 */
Application::Application(uint32_t width, uint32_t height)
{
    m_Height = height;
    m_Width = width;

    timeBeginPeriod(1);
}

/**
 * @brief 終わりの処理。
 * @details タイマーの細かさを元に戻す。
 */
Application::~Application()
{
    timeEndPeriod(1);
}

/**
 * @brief アプリを動かす。
 * @details 準備ができたらメインループを回し、最後に片付ける。
 */
void Application::Run()
{
    if (InitApp())
    {
        MainLoop();
    }

    TermApp();
}

/**
 * @brief アプリの準備をする。
 * @return 準備できたら true
 * @details 今は窓を作るだけ。
 */
bool Application::InitApp()
{
    // 窓を作る
    if (!InitWnd())
    {
        return false;
    }

    // うまくいった
    return true;
}

/**
 * @brief アプリの片付けをする。
 * @details 今は窓の片付けだけ。
 */
void Application::TermApp()
{
    // 窓を片付ける
    TermWnd();
}

/**
 * @brief 窓を作る。
 * @return 作れたら true
 * @details 窓の種類(ウィンドウクラス)を登録して、窓を作る。
 */
bool Application::InitWnd()
{
    // インスタンスハンドルを取る
    auto hInst = GetModuleHandle(nullptr);
    if (hInst == nullptr)
    {
        return false;
    }

    // 窓の種類の設定
    WNDCLASSEX wc = {};
    wc.cbSize = sizeof(WNDCLASSEX);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hIcon = LoadIcon(hInst, IDI_APPLICATION);
    wc.hCursor = LoadCursor(hInst, IDC_ARROW);
    // 窓を塗る色は黒(デスクトップの背景の色だと、最初の絵が出るまでの間に違う色が一瞬見えるため)
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszMenuName = nullptr;
    wc.lpszClassName = ClassName;
    wc.hIconSm = LoadIcon(hInst, IDI_APPLICATION);

    // 窓の種類を登録する
    if (!RegisterClassEx(&wc))
    {
        return false;
    }

    // インスタンスハンドルを覚える
    m_hInst = hInst;

    // 起動時はディスプレイの解像度いっぱいのボーダレスウィンドウにする(枠なしの疑似フルスクリーン)
    m_Width = static_cast<uint32_t>(GetSystemMetrics(SM_CXSCREEN));
    m_Height = static_cast<uint32_t>(GetSystemMetrics(SM_CYSCREEN));

    // タイトルバー・枠なしのスタイル(ボーダレスなのでクライアント領域=ウィンドウサイズそのまま)
    auto style = WS_POPUP;

    // 窓を作る(まだ出さない)
    m_hWnd = CreateWindowEx(
        0,
        ClassName,
        WindowName,
        style,
        0,
        0,
        static_cast<int>(m_Width),
        static_cast<int>(m_Height),
        nullptr,
        nullptr,
        m_hInst,
        nullptr);

    if (m_hWnd == nullptr)
    {
        return false;
    }

    // (窓はここでは出さない。ゲームの準備をして最初の絵を描き終えてから MainLoop で出す)

    // うまくいった
    return true;
}

/**
 * @brief 隠しておいた窓を画面に出す。
 * @details 準備と最初の1枚を描き終えてから出す。窓を作ってすぐ出すと、ゲームの準備(描く仕組み・文字・音・タイトルのモデル)の間は
 *          真っ黒な窓が見え、その後にタイトルが引っかかりながら始まってしまうため。
 */
void Application::ShowMainWindow()
{
    // 窓を出す
    ShowWindow(m_hWnd, SW_SHOWNORMAL);

    // すぐ描き直させる
    UpdateWindow(m_hWnd);

    // キーボードの入力をこの窓に向ける
    SetFocus(m_hWnd);
}

/**
 * @brief 枠なしの全画面と、普通の窓を切り替える。
 * @details 普通の窓は枠ありで大きさを変えられ、Windows のスナップで並べられるので、確かめる時に窓を並べて見られる。
 */
void Application::ToggleBorderless()
{
    m_borderless = !m_borderless;

    if (m_borderless)
    {
        // ボーダレスフルスクリーンに切り替え(画面解像度いっぱい、枠なし)
        m_Width = static_cast<uint32_t>(GetSystemMetrics(SM_CXSCREEN));
        m_Height = static_cast<uint32_t>(GetSystemMetrics(SM_CYSCREEN));

        SetWindowLongPtr(m_hWnd, GWL_STYLE, WS_POPUP);
        SetWindowPos(m_hWnd, HWND_TOP, 0, 0,
            static_cast<int>(m_Width), static_cast<int>(m_Height),
            SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
    else
    {
        // 通常ウィンドウに切り替え(枠あり・リサイズ可能。Windowsスナップで並べられる)
        // 大きさは表示スケールに合わせる(1280×720のままだと、スケールの大きい画面で小さく見える)
        const uint32_t dpi = GetDpiForWindow(m_hWnd);
        const uint32_t kWindowedWidth = 1280 * dpi / USER_DEFAULT_SCREEN_DPI;
        const uint32_t kWindowedHeight = 720 * dpi / USER_DEFAULT_SCREEN_DPI;
        auto style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;

        RECT rc = {};
        rc.right = static_cast<LONG>(kWindowedWidth);
        rc.bottom = static_cast<LONG>(kWindowedHeight);
        AdjustWindowRect(&rc, style, FALSE);

        int windowWidth = rc.right - rc.left;
        int windowHeight = rc.bottom - rc.top;
        int posX = (GetSystemMetrics(SM_CXSCREEN) - windowWidth) / 2;
        int posY = (GetSystemMetrics(SM_CYSCREEN) - windowHeight) / 2;

        m_Width = kWindowedWidth;
        m_Height = kWindowedHeight;

        SetWindowLongPtr(m_hWnd, GWL_STYLE, style);
        SetWindowPos(m_hWnd, HWND_TOP, posX, posY, windowWidth, windowHeight,
            SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }

    // ウィンドウサイズが変わったのでスワップチェーン側も追従させる
    Renderer::Resize(m_Width, m_Height);
}

/**
 * @brief 窓の片付けをする。
 * @details 窓の種類(ウィンドウクラス)の登録を外す。
 */
void Application::TermWnd()
{
    // 窓の種類の登録を外す
    if (m_hInst != nullptr)
    {
        UnregisterClass(ClassName, m_hInst);
    }

    m_hInst = nullptr;
    m_hWnd = nullptr;
}

/**
 * @brief メインループを回す。
 * @details 窓に届いた知らせ(メッセージ)を処理し、無い時はゲームを1フレーム進める。WM_QUIT が届くまで続ける。
 */
void Application::MainLoop()
{
    MSG msg = {};

    gameinit();

    // 窓を出す前に1フレーム動かして描いておく(最初に描く時だけかかる重さを、見えない所で済ませる)。
    // 窓を出したら、すぐもう1フレーム描いて、黒い窓ではなくタイトルが最初に見えるようにする
    gameloop();
    ShowMainWindow();
    gameloop();

    while (WM_QUIT != msg.message)
    {
        if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE) == TRUE)
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        else {
            // ゲームループ
            gameloop();
        }
    }

    gamedispose();

}

/**
 * @brief 窓に届いた知らせ(メッセージ)を処理する。
 * @param hWnd 窓のハンドル
 * @param msg メッセージの種類
 * @param wp メッセージの値1(WPARAM)
 * @param lp メッセージの値2(LPARAM)
 * @return 処理の結果
 * @details まず ImGui に渡す(ImGui が使った知らせはそこで終わる。マウスを専有している間は、マウスの知らせを渡さない)。大きさが変わった時と窓が閉じた時を扱い、最後に Windows の決まった処理(DefWindowProc)に渡す。
 */
LRESULT CALLBACK Application::WndProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp)
{
    // マウス専有中(カーソル非表示中)は、マウス関連メッセージだけImGuiに渡さないようにする
    // (ウィンドウをクリックしてアクティブ化する瞬間の生クリックがImGuiに渡り、
    //  毎フレームの座標上書きより先にウィジェットへのクリックとして処理されてしまう対策)
    bool isMouseMessage =
        (msg == WM_MOUSEMOVE ||
         msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK ||
         msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP || msg == WM_RBUTTONDBLCLK ||
         msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP || msg == WM_MBUTTONDBLCLK ||
         msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP || msg == WM_XBUTTONDBLCLK ||
         msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL);

    if (!(isMouseMessage && DebugUI::IsMouseExclusive()))
    {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wp, lp))
            return true;
    }

    switch (msg)
    {
    case WM_SIZE:
    {
        // 最小化中は幅・高さが0で飛んでくるので無視する
        if (wp != SIZE_MINIMIZED)
        {
            uint32_t width = static_cast<uint32_t>(LOWORD(lp));
            uint32_t height = static_cast<uint32_t>(HIWORD(lp));

            if (width > 0 && height > 0 && (width != m_Width || height != m_Height))
            {
                m_Width = width;
                m_Height = height;
                Renderer::Resize(width, height);
            }
        }
    }
    break;

    case WM_DESTROY:
    {
        PostQuitMessage(0);
    }
    break;

    default:
    { /* 何もしない */ }
    break;
    }

    return DefWindowProc(hWnd, msg, wp, lp);
}

#pragma once

#pragma comment(lib, "winmm.lib")

#include <Windows.h>
#include <cstdint>

/**
 * @brief アプリ全体を動かすクラス。
 * @details 窓を作り、メインループを回し、終わる時に片付ける。窓のハンドルとインスタンスハンドルを持つ。
 * 窓は1つだけなので、コピーはできない。
 */
class Application
{
public:
    /**
     * @brief 何もしないコンストラクタ。
     */
    Application() = default;

    /**
     * @brief コピーはできない。
     * @details 窓は1つだけなので、コピーを禁止している。
     */
    Application(const Application&) = delete;

    /**
     * @brief 代入もできない。
     * @details コピーと同じ理由で、代入を禁止している。
     */
    Application& operator=(const Application&) = delete;
    /**
     * @brief 窓の大きさを決めて作る。
     * @param width 窓の横幅
     * @param height 窓の縦幅
     * @details 窓の大きさを覚え、タイマーの細かさを1msにする。
     */
    Application(uint32_t width, uint32_t height);

    /**
     * @brief 終わりの処理。
     * @details タイマーの細かさを元に戻す。
     */
    ~Application();

    /**
     * @brief アプリを動かす。
     * @details 窓を作れたらメインループを回し、終わったら片付ける。
     */
    void Run();

    /**
     * @brief 窓の横幅を返す。
     * @return 窓の横幅
     */
    static uint32_t GetWidth() {
        return m_Width;
    }
    
    /**
     * @brief 窓の縦幅を返す。
     * @return 窓の縦幅
     */
    static uint32_t GetHeight() {
        return m_Height;
    }

    /**
     * @brief 窓のハンドルを返す。
     * @return 窓のハンドル
     */
    static HWND GetWindow() {
        return m_hWnd;
    }

    /**
     * @brief 枠なしの全画面と、普通の窓(枠あり・大きさを変えられる)を切り替える。
     * @details 普通の窓では Windows のスナップ(Win+矢印)が使えるので、確かめる時に窓を並べて見られる。
     */
    static void ToggleBorderless();

    /**
     * @brief インスタンスハンドルを返す。
     * @return インスタンスハンドル
     */
    static HINSTANCE GetHInstance() {
        return m_hInst;
    }

private:
    static HINSTANCE   m_hInst;    ///< インスタンスハンドル
    static HWND        m_hWnd;     ///< 窓のハンドル
    static uint32_t    m_Width;    ///< 窓の横幅
    static uint32_t    m_Height;   ///< 窓の縦幅
    static bool        m_borderless;  ///< 今、枠なしの全画面か

    static bool InitApp();
    static void TermApp();
    static bool InitWnd();
    static void ShowMainWindow();  // 準備と最初の1枚を描き終えてから窓を出す
    static void TermWnd();
    static void MainLoop();

    /**
     * @brief 窓に届いた知らせ(メッセージ)を処理する。
     * @param hWnd 窓のハンドル
     * @param msg メッセージの種類
     * @param wp メッセージの値1(WPARAM)
     * @param lp メッセージの値2(LPARAM)
     * @return 処理の結果
     * @details まず ImGui に渡す(ImGui が使った知らせはそこで終わる。マウスを専有している間は、マウスの知らせを渡さない)。大きさが変わった時と窓が閉じた時を扱い、最後に Windows の決まった処理(DefWindowProc)に渡す。
     */
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp);
};

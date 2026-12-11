#include    "main.h"
#include    "Application.h"
#include    <exception>
#include    "system/Network/GameSession.h"

// 「強い GPU(NVIDIA・AMD の外付け GPU)で動かして」という印。
// 内蔵 GPU と外付け GPU の2つを持つノート PC では、何もしないと電気を食わない内蔵 GPU で動く事が多く、
// fps が大きく落ちる。NVIDIA と AMD のドライバーは、exe がこの名前の値を外へ出して(dllexport)いて 1 なら、
// 外付け GPU で動かす。市販のゲームも入れている印で、これがあれば遊ぶ人が Windows の設定を変えなくてよい。
// (念のため、デバイスを作る所でも速い GPU を自分で選んでいる: Renderer::CreateDeviceAndSwapChain)
extern "C"
{
    __declspec(dllexport) DWORD NvOptimusEnablement = 1;                 // NVIDIA(Optimus)向け
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;  // AMD(PowerXpress)向け
}

// エントリーポイント
int main(void)
{
    // 画面の実際のピクセル数で描く。指定しないと、表示スケールが125%のPCでは1920×1080の画面が1536×864に見え、
    // その解像度で描いた絵をWindowsが引き伸ばすのでぼやける。ウィンドウを作る前に呼ぶ必要がある
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HWND consoleWindow = GetConsoleWindow();  // コンソールウィンドウのハンドルを取得

    // コンソールの出力コードページをUTF-8に統一する
    // (ソース側を/utf-8でビルドしているので、こちらもUTF-8にしないと日本語が文字化けする)
    SetConsoleOutputCP(CP_UTF8);

    GameSession::ParseLaunchArgs();  // ランチャーが付けた起動オプション(デモ用bot・合言葉)を読む
    GameSession::LoadPlayerSettings();  // 遊ぶ人の設定(マウス・パッドの視点の速さ)を読む

#if defined(DEBUG) || defined(_DEBUG)
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
    ShowWindow(consoleWindow, SW_SHOWMINNOACTIVE);  // ログは残したいので閉じずに、最小化した状態でタスクバーに置く
#else
    ShowWindow(consoleWindow, SW_HIDE);      // コンソールウィンドウを非表示にする
#endif//defined(DEBUG) || defined(_DEBUG)

    // アプリケーション実行
    // (未処理の例外がここまで届くとabort()で強制終了してしまうため、
    //  最後の砦としてキャッチし、原因をログに残してから普通に終了させる)
    try
    {
        Application app(SCREEN_WIDTH, SCREEN_HEIGHT);
        app.Run();
    }
    catch (const std::exception& e)
    {
        printf("[main] 未処理の例外で終了します: %s\n", e.what());
        return 1;
    }

    return 0;
}
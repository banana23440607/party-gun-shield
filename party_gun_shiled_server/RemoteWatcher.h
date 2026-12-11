#pragma once
#include <atomic>
#include <string>
#include "ServerMonitor.h"

// 離れたサーバー(Azure)の管理画面の中身を受け取って、手元の管理画面に映す係。main.cpp が作り、専用のスレッドで Run を回す。
// サーバーへENetでつなぎ、鍵(exeの隣の watch_key.txt)を送る。鍵が合えば、サーバーが1秒に2回様子を送ってくるので、
// それをServerMonitorに入れる。画面(ServerWindow)は自分でサーバーを動かしている時と同じ物をそのまま使う。
// 切れたら3秒おき(まとめだけの時は30秒おき)につなぎ直す(サーバーの再起動・回線の切れ目でも見続けられるように)
class RemoteWatcher
{
public:
    // host は「IP」か「IP:ポート」(ポートを省くとゲームと同じポート)
    // dbOnly=true: 様子は映さず、MySQLのまとめだけ受け取って ServerMonitor::SetDbStats に入れる。
    // 手元(Windows 用)のサーバーが、Azureのサーバーからまとめを取ってきて、管理画面の「DB」とゲームの「戦績」に出すため
    RemoteWatcher(ServerMonitor& monitor, const std::string& host, bool dbOnly = false) : m_monitor(monitor), m_target(host), m_dbOnly(dbOnly) {}

    // runningがfalseになるまで戻らない(通信のスレッドで回す)。鍵が無い・ENetの準備や住所の読み取りに失敗した時は、様子を出してすぐ戻る(見る時の鍵が無い時だけは、閉じるまで待つ)
    void Run(const std::atomic<bool>& running);

private:
    ServerMonitor& m_monitor;  // 受け取った中身とログを入れる先
    std::string m_target;  // 見ているサーバーの住所(画面に出す)
    bool m_dbOnly = false;  // MySQLのまとめだけ受け取るか
    // 画面の上に出す様子を変えて、ログにも残す。kindは様子の種類(同じ種類が続く間は、数字が変わってもログに残さない)
    void SetState(const std::string& state, const char* kind = nullptr);
    std::string m_lastState;  // 最後に出した様子

    // Run の部品
    struct WatchLink;  // 1回の接続の様子(ENetの型を使うので、中身は RemoteWatcher.cpp に書く)
    void WatchUntilLost(WatchLink& link, const std::atomic<bool>& running);  // 切れる・つながらない・窓を閉じるまで、届いた物を処理する
    void OnLinkConnected(WatchLink& link);                                   // つながったら鍵を送る
    void OnLinkReceive(WatchLink& link, const uint8_t* data, size_t size);  // 届いたまとめ・様子を入れる
    void ReportSilence(const WatchLink& link, double now);                  // 様子が届かない理由を書き分けて出す
};

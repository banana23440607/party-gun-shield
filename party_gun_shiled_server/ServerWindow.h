#pragma once
#include <cstdint>
#include "ServerMonitor.h"

// サーバーの管理画面(Windows 用だけ)。Win32のウィンドウにDirectX 11 + ImGuiで描く(ゲーム本体と同じ技術)。
// 通信は別のスレッド(GameServer::Run)で回っているので、ここは描くだけ。ServerMonitorから写しを取って表示する。
// main.cpp が1つ作り、メインのスレッドで Create → Run → Destroy の順に呼ぶ
class ServerWindow
{
public:
    explicit ServerWindow(ServerMonitor& monitor) : m_monitor(monitor) {}
    // 起動した時に「詳しく」タブを開く(起動オプション --open-…)。losses=trueなら下の「ロス」タブ、memory=trueなら「メモリ」タブも開く
    // db=trueなら「DB」タブ。Create より前に呼ぶ
    void OpenDetailsOnStart(bool losses, bool memory = false, bool db = false) { m_openDetailsOnce = true; m_openLossesOnce = losses; m_openMemoryOnce = memory; m_openDbOnce = db; }

    bool Create();  // ウィンドウ・DirectX・ImGuiの準備。失敗したら false
    void Run();     // ウィンドウが閉じられるまで描き続ける
    void Destroy(); // ImGui・DirectX・ウィンドウを片付ける

private:
    void DrawUi();  // 1フレーム分の画面全体(上の帯と、「見る」「詳しく」のタブ)
    void DrawCodes(const ServerSummary& summary);  // 合言葉と接続コード(どちらのタブでも一番上に出す)
    // 「見る」タブ: いま試合で何が起きているかを一目で分かるように出す。下の4つに分けて描く(unit は決め打ちのピクセルに掛ける倍率、height は欄の高さ)
    void DrawOverview(const ServerSummary& summary, const std::vector<PeerStats>& peers);
    void DrawMatchBanner(const ServerSummary& summary, const std::vector<PeerStats>& peers, float unit);  // 試合の状態の帯
    void DrawPlayerCards(const std::vector<PeerStats>& peers, float unit);                                // 陣営ごとのプレイヤーの札
    void DrawFeed(float unit, float height);                                                              // 出来事の欄
    void DrawTraffic(const ServerSummary& summary, float unit, float height);                             // 通信の欄(グラフとCPU・メモリ)
    // 「詳しく」タブ: 通信の数字・パケットの記録・ログ(デバッグ用)
    void DrawDetails(const ServerSummary& summary, const std::vector<PeerStats>& peers);
    void DrawDetailsBody(const ServerSummary& summary, const std::vector<PeerStats>& peers);  // 「詳しく」の中身の並べ方
    void DrawHeader(const ServerSummary& summary, size_t peerCount);                          // 一番上の通信の数字の行
    void DrawPeers(const std::vector<PeerStats>& peers);                                      // 接続している人の表
    void DrawPeerDetail(const std::vector<PeerStats>& peers);                                 // 選んだ人の内訳
    void DrawRecords(const std::vector<PeerStats>& peers);                                    // 「パケットの記録」タブ
    void DrawLog();                                                                           // 「ログ」タブ
    // 「ロス」タブ: 人ごとのロス率・直近60秒のロスのグラフ・届かなかった状態・まとめの記録だけの一覧
    void DrawLosses(const ServerSummary& summary, const std::vector<PeerStats>& peers);
    // 「メモリ」タブ: 使っている量・一番多かった時・マシンの空き・60秒のグラフ・入れ物ごとの内訳(詰める所を探す材料)
    void DrawMemory(const ServerSummary& summary);
    // 「DB」タブ: VMのMySQLに貯めた記録のまとめ(数・勝ちの割合・日ごとの試合・ランキング・最近の入室と試合)
    void DrawDb(const ServerSummary& summary);
    // 「DB」タブの「ブラウザで見る」: azure\show_db_web.ps1 を動かし、VMの記録の全部をブラウザで開く。
    // watchTarget は見ているサーバーのアドレス(空なら、スクリプトの既定のAzureのVM)
    void OpenDbInBrowser(const std::string& watchTarget);

    ServerMonitor& m_monitor;  // 表示する値の出どころ(記録の絞り込み・一時停止もここへ伝える)

    // 画面の選択状態
    int      m_selectedPeer = -1;          // 一覧で選んだ接続(-1=未選択)
    int      m_recordPeerFilter = -1;      // 記録の絞り込み(-1=全員)
    // 記録に出す種類(毎フレームの状態とping/pongは量が多いので、既定は出さない。ServerMonitorの既定と同じ)
    uint32_t m_recordKindMask = ~((1u << static_cast<uint32_t>(PacketKind::State)) | (1u << static_cast<uint32_t>(PacketKind::Ping)) | (1u << static_cast<uint32_t>(PacketKind::Pong)));
    bool     m_paused = false;             // パケットの記録を一時停止しているか
    uint64_t m_selectedRecordSeq = 0;      // 中身を表示する記録(0=未選択)
    PacketRecord m_selectedRecord{};       // 中身を表示する記録の写し(一覧から流れて消えても見られるように持っておく)
    bool     m_openDetailsOnce = false;    // 次の描画で「詳しく」タブを選ぶ(起動オプションで1回だけ)
    bool     m_openLossesOnce = false;     // 次の描画で「ロス」タブを選ぶ(起動オプションで1回だけ)
    bool     m_openMemoryOnce = false;     // 次の描画で「メモリ」タブを選ぶ(起動オプションで1回だけ)
    bool     m_openDbOnce = false;         // 次の描画で「DB」タブを選ぶ(起動オプションで1回だけ)
    uint64_t m_selectedLossSeq = 0;        // 「ロス」タブで中身を表示する記録(0=未選択。パケットの記録の選択とは別)
    PacketRecord m_selectedLoss{};         // 「ロス」タブで中身を表示する記録の写し
    std::string  m_dbBrowserMessage;       // 「ブラウザで見る」を押した後の知らせ(開いた・スクリプトが無い など)
    bool         m_dbBrowserFailed = false; // その知らせが失敗か(赤で出す)
};

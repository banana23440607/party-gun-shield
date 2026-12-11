// サーバーの管理画面(ServerWindow)の中身。Win32のウィンドウと DirectX 11 を用意し、ImGui で毎フレーム描く。
// 「見る」タブ(試合の様子を一目で)と「詳しく」タブ(接続の一覧・パケットの記録・ログ・ロス・メモリ・DB)を持つ。
// 表示する値はどれも ServerMonitor から写しを取って使い、ここからサーバーの動きは変えない
#include "ServerWindow.h"
#include <d3d11.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <filesystem>
#include <shellapi.h>  // ShellExecuteW(「DB」タブからブラウザで見るスクリプトを動かす)
#include "ExeDir.h"    // exeの置き場所(スクリプトを探す起点)
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

#pragma comment(lib, "d3d11.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace
{
    // ウィンドウとDirectXの持ち物(ウィンドウは1枚だけなので、このファイルの中に置く)
    constexpr float         kBaseWindowWidth = 1440.0f;  // 等倍の時のウィンドウの幅
    float                   g_dpiScale = 1.0f;  // 画面の表示スケール(125%なら1.25)
    float                   g_uiScale = 1.0f;   // 表示スケール × ウィンドウの大きさの倍率(決め打ちのピクセルに掛ける)
    HWND                    g_hwnd = nullptr;          // 管理画面のウィンドウ
    ID3D11Device*           g_device = nullptr;        // DirectX 11 の描く道具(バッファなどを作る)
    ID3D11DeviceContext*    g_context = nullptr;       // 描く命令を出す先
    IDXGISwapChain*         g_swapChain = nullptr;     // 描いた絵を画面へ出す仕組み(裏の絵と表の絵を入れ替える)
    ID3D11RenderTargetView* g_rtv = nullptr;           // 描く先(裏の絵)
    UINT                    g_resizeWidth = 0;   // WM_SIZEで来た新しい大きさ(次のフレームの頭で反映する)
    UINT                    g_resizeHeight = 0;  // 同じく高さ(0なら大きさは変わっていない)
    float                   g_overviewFontScale = 1.0f;  // 「見る」タブの子ウィンドウに掛ける文字の倍率(子ウィンドウごとに掛け直す必要がある)
    double                  g_copiedAt = -100.0;         // コピーボタンを押した時刻(「コピーしました」を少しの間出す)
    int                     g_copiedWhich = 0;           // どちらをコピーしたか(1=合言葉 2=接続コード)

    // 配色(0〜255の値)。ゲームの試合中の画面の色を元にして、ゲージ・ふっとび%のマスはそのまま使う。
    // パネルと地面はゲームと全く同じだと見分けがつかないので、パネルは少し深い紺寄り、地面は少し落ち着いた緑にずらす
    constexpr ImVec4 Rgb(int r, int g, int b) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, 1.0f); }
    const ImVec4 kPanelColor = Rgb(44, 66, 98);        // パネル(ゲームのHUDの灰青より少し深い紺)
    const ImVec4 kPanelHoverColor = Rgb(58, 86, 124);  // マウスを乗せたカード
    const ImVec4 kPanelEdgeColor = Rgb(22, 34, 52);    // パネルのふち
    const ImVec4 kGaugeFrameColor = Rgb(236, 238, 242);// ゲージの白い枠
    const ImVec4 kGaugeCellColor = Rgb(60, 56, 50);    // ゲージの空のマス
    const ImVec4 kHpCellColor = Rgb(232, 52, 42);      // ふっとび%のマス
    // 地面のタイル(ゲームの試合場の床の緑を、少し暗く落ち着かせたもの)
    const ImVec4 kFloorColor = Rgb(104, 174, 116);
    const ImVec4 kFloorAltColor = Rgb(98, 165, 110);   // 1枚おきに少し暗くする
    const ImVec4 kFloorLineColor = Rgb(76, 136, 88);   // タイルの目地
    const ImVec4 kHostColor(1.0f, 0.80f, 0.30f, 1.0f);    // ホストの印(黄色)
    const ImVec4 kGoodColor(0.40f, 0.88f, 0.50f, 1.0f);   // 回線が良い・うまくいった(緑)
    const ImVec4 kFairColor(1.0f, 0.80f, 0.30f, 1.0f);    // 回線がふつう・注意(黄色)
    const ImVec4 kBadColor(1.0f, 0.42f, 0.40f, 1.0f);     // 回線が悪い・失敗(赤)
    const ImVec4 kMutedColor(0.76f, 0.82f, 0.90f, 1.0f);  // 灰青のパネルの上でも読める薄い文字

    // スワップチェーンの裏の絵から、描く先(g_rtv)を作る。起動時と、ウィンドウの大きさが変わった時に呼ぶ
    void CreateRenderTarget()
    {
        ID3D11Texture2D* backBuffer = nullptr;
        g_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
        if (backBuffer != nullptr)
        {
            g_device->CreateRenderTargetView(backBuffer, nullptr, &g_rtv);
            backBuffer->Release();
        }
    }

    // 描く先を手放す(大きさを変える前と、終わる時)
    void CleanupRenderTarget()
    {
        if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; }
    }

    // ウィンドウへのメッセージの受け口。まず ImGui にマウス・キーを渡し、大きさの変化は次のフレームで反映するよう覚え、
    // ウィンドウが壊されたら終わりの合図(WM_QUIT)を出す
    LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        {
            return true;
        }
        switch (msg)
        {
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED)
            {
                g_resizeWidth = LOWORD(lParam);
                g_resizeHeight = HIWORD(lParam);
            }
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
        }
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }

    // バイト/秒を読みやすい単位にする(10.4 KB/s のように。1000で区切る)
    std::string FormatRate(float bytesPerSec)
    {
        char buf[32];
        if (bytesPerSec >= 1000000.0f) snprintf(buf, sizeof(buf), "%.2f MB/s", bytesPerSec / 1000000.0f);
        else if (bytesPerSec >= 1000.0f) snprintf(buf, sizeof(buf), "%.1f KB/s", bytesPerSec / 1000.0f);
        else snprintf(buf, sizeof(buf), "%.0f B/s", bytesPerSec);
        return buf;
    }

    // バイト数を読みやすい単位にする(1.2 MB のように。1000で区切る)
    std::string FormatBytes(uint64_t bytes)
    {
        char buf[32];
        if (bytes >= 1000000ull) snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / 1000000.0);
        else if (bytes >= 1000ull) snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1000.0);
        else snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
        return buf;
    }

    // 秒を「時:分:秒」(01:02:03)にする。動いている時間を出すのに使う
    std::string FormatClock(double seconds)
    {
        char buf[32];
        const int s = static_cast<int>(seconds);
        snprintf(buf, sizeof(buf), "%02d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
        return buf;
    }

    // ゲームのHUDと同じ、ふちの付いた角丸のパネルを描く
    void DrawPanelRect(ImDrawList* dl, ImVec2 a, ImVec2 b, const ImVec4& fill)
    {
        const float rounding = 7.0f * g_dpiScale;
        dl->AddRectFilled(a, b, ImGui::GetColorU32(fill), rounding);
        dl->AddRect(a, b, ImGui::GetColorU32(kPanelEdgeColor), rounding, 0, 2.0f * g_dpiScale);
    }

    // ゲームの制圧ゲージと同じ、白い枠の中にマスが並ぶゲージ。a〜b の四角に cells 個のマスを並べ、左から filledCells マスを fill の色で埋める
    void DrawCellGauge(ImDrawList* dl, ImVec2 a, ImVec2 b, int cells, int filledCells, const ImVec4& fill)
    {
        const float frame = std::max(2.0f, (b.y - a.y) * 0.16f);  // 白い枠の太さ
        const float gap = std::max(1.5f, frame * 0.8f);            // マスどうしの間
        dl->AddRectFilled(a, b, ImGui::GetColorU32(kGaugeFrameColor), frame);
        const float innerLeft = a.x + frame + gap;
        const float innerRight = b.x - frame - gap;
        const float cellWidth = (innerRight - innerLeft - gap * (cells - 1)) / static_cast<float>(cells);
        for (int i = 0; i < cells; i++)
        {
            const float x = innerLeft + i * (cellWidth + gap);
            dl->AddRectFilled(ImVec2(x, a.y + frame + gap * 0.5f), ImVec2(x + cellWidth, b.y - frame - gap * 0.5f),
                ImGui::GetColorU32(i < filledCells ? fill : kGaugeCellColor), frame * 0.6f);
        }
    }

    // 地面の上に直接出す1行の文字は、ゲームのHUDと同じパネルを敷いて読めるようにする(文字の大きさに余白を足した大きさのパネル)
    void PanelText(const ImVec4& color, const std::string& text, const ImVec4& fill = kPanelColor)
    {
        const float padX = ImGui::GetFontSize() * 0.55f;  // 文字の左右の余白
        const float padY = ImGui::GetFontSize() * 0.22f;  // 文字の上下の余白
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const ImVec2 b(a.x + size.x + padX * 2.0f, a.y + size.y + padY * 2.0f);
        DrawPanelRect(ImGui::GetWindowDrawList(), a, b, fill);
        ImGui::SetCursorScreenPos(ImVec2(a.x + padX, a.y + padY));
        ImGui::TextColored(color, "%s", text.c_str());
        ImGui::SetCursorScreenPos(ImVec2(a.x, b.y));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }

    // 試合の残り時間(1:23 のように)。ゲームのHUDと同じく秒未満は切り捨てる
    // (切り上げると、ゲームの画面より最大1秒多く見えてしまう)
    std::string FormatMatchClock(float seconds)
    {
        char buf[16];
        const int s = static_cast<int>(std::max(seconds, 0.0f));
        snprintf(buf, sizeof(buf), "%d:%02d", s / 60, s % 60);
        return buf;
    }

    // 回線の良し悪し(0=良好 1=普通 2=悪い)。往復時間とロス率で決める。
    // ENetのロス率は10秒ごとの値をならした平均で、再送が1回あっただけでも小さな値がしばらく残る。
    // 「0より大きければ普通」にすると往復1msでも普通と出てしまうので、遊んでいて気づく程度のロスから下げる。往復は60ms以上で普通、150ms以上で悪い
    int LinkQuality(const PeerStats& p)
    {
        constexpr float kFairLossPercent = 0.5f;  // これ以上のロスで「普通」
        constexpr float kBadLossPercent = 2.0f;   // これ以上のロスで「悪い」
        if (p.lossPercent >= kBadLossPercent || p.rttMs >= 150) return 2;
        if (p.lossPercent >= kFairLossPercent || p.rttMs >= 60) return 1;
        return 0;
    }

    // 回線の良し悪し(LinkQuality の値)の名前
    const char* LinkQualityName(int quality)
    {
        return quality == 0 ? "良好" : quality == 1 ? "普通" : "悪い";
    }

    // 回線が悪い原因(本人の画面で分かった物。NetCause の値)を短く(カードの右下に出す)。wifiSignal は Wi-Fi の電波(0〜100%。分からなければ-1)
    std::string NetCauseShort(int cause, int wifiSignal)
    {
        switch (cause)
        {
        case 1: return "PCが重い";
        case 2: return wifiSignal >= 0 ? "Wi-Fi " + std::to_string(wifiSignal) + "%" : "Wi-Fi";
        case 3: return "回線の揺れ";
        case 4: return "ロス";
        case 5: return "遠い";
        default: return "悪い";
        }
    }

    // 同じく詳しく(カードに乗せた時・詳しくの欄に出す。どうすれば良くなるかも書く)
    std::string NetCauseLong(int cause, int wifiSignal)
    {
        switch (cause)
        {
        case 1: return "この人のPCの処理が重い(1フレームが長い)。届いた物の処理が遅れて、往復も長く見える。他のアプリを閉じる・画質を下げると改善しやすい";
        case 2: return "この人はWi-Fi(電波 " + (wifiSignal >= 0 ? std::to_string(wifiSignal) + "%" : std::string("不明")) + ")で、往復が大きく揺れている。電波が弱いか混んでいる。有線にするか、親機に近づくと改善しやすい";
        case 3: return "この人の回線の往復が大きく揺れている(混んでいる回線)。同じ回線で動画などを流していないか確かめる";
        case 4: return "この人の回線でパケットが失われている。Wi-Fiなら有線に、有線ならケーブル・ルーターを確かめる";
        case 5: return "往復の揺れは小さいが、往復そのものが長い(サーバーまでの道のりが遠い)。近い場所のサーバーを使うと改善する";
        default: return "回線が悪い";
        }
    }

    // 回線の良し悪しの色(良好=緑・普通=黄・悪い=赤)
    ImVec4 LinkQualityColor(int quality)
    {
        return quality == 0 ? kGoodColor : quality == 1 ? kFairColor : kBadColor;
    }

    // 陣営の名前(0=銃 1=盾 2=観戦)
    const char* TeamName(int team)
    {
        switch (team)
        {
        case 0: return "GUN";
        case 1: return "SHIELD";
        case 2: return "観戦";
        default: return "?";
        }
    }

    // 陣営の色(銃=橙・盾=水色・それ以外=灰)
    ImVec4 TeamColor(int team)
    {
        switch (team)
        {
        case 0: return ImVec4(1.0f, 0.62f, 0.30f, 1.0f);
        case 1: return ImVec4(0.50f, 0.82f, 1.0f, 1.0f);  // 灰青のパネルの上で沈まないよう、少し明るい水色
        default: return ImVec4(0.75f, 0.75f, 0.75f, 1.0f);
        }
    }

    // パケットの記録の一覧で、種類ごとに付ける文字の色
    ImVec4 KindColor(PacketKind kind)
    {
        switch (kind)
        {
        case PacketKind::State:      return ImVec4(0.70f, 0.70f, 0.70f, 1.0f);
        case PacketKind::Fire:       return ImVec4(1.00f, 0.75f, 0.35f, 1.0f);
        case PacketKind::ShieldHit:  return ImVec4(0.55f, 0.80f, 1.00f, 1.0f);
        case PacketKind::Knock:      return ImVec4(1.00f, 0.45f, 0.45f, 1.0f);
        case PacketKind::Parry:      return ImVec4(0.55f, 1.00f, 0.60f, 1.0f);
        case PacketKind::Kill:       return ImVec4(1.00f, 0.35f, 0.70f, 1.0f);
        case PacketKind::ShieldBreak: return ImVec4(0.62f, 0.78f, 1.00f, 1.0f);
        case PacketKind::Rules:      return ImVec4(1.00f, 0.90f, 0.40f, 1.0f);
        case PacketKind::Disconnect: return ImVec4(0.90f, 0.60f, 1.00f, 1.0f);
        case PacketKind::Ping:       return ImVec4(0.55f, 0.85f, 0.85f, 1.0f);
        case PacketKind::Pong:       return ImVec4(0.45f, 0.75f, 0.75f, 1.0f);
        case PacketKind::Rejected:   return ImVec4(1.00f, 0.30f, 0.30f, 1.0f);
        case PacketKind::Lost:       return ImVec4(1.00f, 0.55f, 0.15f, 1.0f);  // サーバーへのロスは目立つ橙
        case PacketKind::LostDown:   return ImVec4(0.85f, 0.50f, 1.00f, 1.0f);  // サーバーからのロスは紫
        default:                    return ImVec4(0.60f, 0.60f, 0.60f, 1.0f);
        }
    }

    // 合図の種類(GameEventType)の名前
    const char* EventTypeName(int type)
    {
        switch (static_cast<GameEventType>(type))
        {
        case GameEventType::Fire:      return "発射";
        case GameEventType::ShieldHit: return "盾の命中";
        case GameEventType::HpHit:     return "HPの命中(古い形)";
        case GameEventType::Parry:     return "パリィ";
        case GameEventType::Kill:      return "撃破";
        case GameEventType::CounterKill: return "カウンター撃破";
        case GameEventType::ShieldBreak: return "盾破壊";
        case GameEventType::Tackle:    return "突進";
        case GameEventType::Knock:     return "吹っ飛ばし";
        case GameEventType::BombIgnite: return "爆弾に点火";
        case GameEventType::BlastFx:   return "爆発";
        case GameEventType::ItemSpawn: return "アイテムが出た";
        case GameEventType::ItemPickup: return "アイテムを拾った";
        default:                       return "?";
        }
    }

    // マップの大きさ(0=小 1=中 2=大)の名前
    const char* MapSizeName(int size)
    {
        switch (size)
        {
        case 0: return "小";
        case 1: return "中";
        case 2: return "大";
        default: return "?";
        }
    }

    // 固定長の文字列(長さ n。終端の0が無いこともある)をstd::stringにする
    std::string FixedString(const char* s, size_t n)
    {
        return std::string(s, strnlen(s, n));
    }

    // 接続番号・プレイヤーIDから、表示する名前を引くための表
    struct NameBook
    {
        std::unordered_map<uint32_t, std::string> byPeer;      // 接続番号 → 名前
        std::unordered_map<int, std::string> byPlayerId;      // プレイヤーID → 名前

        NameBook(const std::vector<PeerStats>& peers, const std::unordered_map<int, std::string>& known)
            : byPlayerId(known)  // 抜けた人の名前も、合図の宛先として引けるように
        {
            for (const auto& p : peers)
            {
                const std::string name = p.hasState && !p.nickname.empty() ? p.nickname : ("接続" + std::to_string(p.key));
                byPeer[p.key] = name;
                if (p.hasState) byPlayerId[p.playerId] = name;
            }
        }
        // 接続番号の名前(もう切れた接続なら「接続N(切断済み)」)
        std::string Peer(uint32_t key) const
        {
            auto it = byPeer.find(key);
            return it != byPeer.end() ? it->second : ("接続" + std::to_string(key) + "(切断済み)");
        }
        // プレイヤーIDの名前(知らなければ「ID N」)
        std::string Player(int id) const
        {
            auto it = byPlayerId.find(id);
            return it != byPlayerId.end() ? it->second : ("ID " + std::to_string(id));
        }
    };

    // ロスの記録なら届かなかった通数、それ以外は-1
    int LostCountOf(const PacketRecord& r)
    {
        if (r.kind == PacketKind::Lost && r.size == sizeof(LostStateRecord))
        {
            LostStateRecord l{};
            memcpy(&l, r.data.data(), sizeof(l));
            return l.lostCount;
        }
        if (r.kind == PacketKind::LostDown && r.size == sizeof(LostBundleRecord))
        {
            LostBundleRecord l{};
            memcpy(&l, r.data.data(), sizeof(l));
            return static_cast<int>(l.lostCount);
        }
        return -1;
    }

    // 届かなかった状態の1行。番号の範囲と、空いた時間(ms)と、前後で位置がどれだけ変わったか(m。横と奥だけで測る)
    std::string SummarizeLostState(const PacketRecord& r)
    {
        char buf[160];
        LostStateRecord l{};
        memcpy(&l, r.data.data(), sizeof(l));
        const float dx = l.after.posX - l.before.posX;                 // 前後で動いた量(横)
        const float dz = l.after.posZ - l.before.posZ;                 // 前後で動いた量(奥)
        const float moved = std::sqrt(dx * dx + dz * dz);              // 前後で動いた距離
        snprintf(buf, sizeof(buf), "#%u〜#%u の %u通が届かず(%.0fms空いた) その間に %.2fm 動いた",
            static_cast<unsigned>(l.firstSeq), static_cast<unsigned>(static_cast<uint16_t>(l.firstSeq + l.lostCount - 1)),
            static_cast<unsigned>(l.lostCount), l.gapMs, moved);
        return buf;
    }

    // サーバーから届かなかったまとめの1行。番号の範囲と、入っていた人(控えに残っている分だけ)
    std::string SummarizeLostBundle(const PacketRecord& r, const NameBook& names)
    {
        char buf[160];
        LostBundleRecord l{};
        memcpy(&l, r.data.data(), sizeof(l));
        std::string who;  // 入っていた人の名前
        for (int i = 0; i < std::min(static_cast<int>(l.playerCount), kLostBundleKeep); i++)
        {
            who += (i > 0 ? "・" : "") + names.Player(l.states[i].playerId);
        }
        snprintf(buf, sizeof(buf), "#%u〜#%u の %u通が届かず 中身: ", l.firstSeq, l.firstSeq + l.lostCount - 1, l.lostCount);
        return buf + (who.empty() ? std::string("(控えが古くて不明)") : who + " の状態");
    }

    // 合図の1行(種類ごとに、宛先・ダメージなど)
    std::string SummarizeEvent(const PacketRecord& r, const NameBook& names)
    {
        char buf[160];
        GameEventPacket e{};
        memcpy(&e, r.data.data(), sizeof(e));
        if (r.kind == PacketKind::Rejected)
        {
            return "合言葉か目印が違う(\"" + FixedString(e.roomCode, sizeof(e.roomCode)) + "\")";
        }
        switch (static_cast<GameEventType>(e.type))
        {
        case GameEventType::Fire:
            snprintf(buf, sizeof(buf), "発射位置(%.1f, %.1f, %.1f)", e.originX, e.originY, e.originZ);
            return buf;
        case GameEventType::ShieldHit:
        case GameEventType::HpHit:
        case GameEventType::Tackle:  // ShieldHit(ブロック)は今も送る。HpHit・Tackle は古い形(今は送らない)で、古いバージョンから届いた時のため。宛先とダメージを出す
            snprintf(buf, sizeof(buf), " ダメージ %.0f", e.damage);
            return "→ " + names.Player(e.targetId) + buf;
        case GameEventType::Knock:   // 吹っ飛ばし(damage=増えるふっとび%、originX=基本の距離(m))
            snprintf(buf, sizeof(buf), " +%.0f%% 距離 %.1fm", e.damage, e.originX);
            return "→ " + names.Player(e.targetId) + buf;
        case GameEventType::Parry:
            return "→ " + names.Player(e.targetId);
        case GameEventType::Kill:
        case GameEventType::CounterKill:
        case GameEventType::ShieldBreak:
            return "やった人 " + names.Player(e.targetId);  // この3つは、やられた本人が送り、宛先がやった人
        default:
            return "種類 " + std::to_string(e.type);
        }
    }

    // 記録1件の、一覧に出す1行の説明。中身の種類は、パケットの大きさで見分ける(サーバーが受け取る時と同じ)
    std::string Summarize(const PacketRecord& r, const NameBook& names)
    {
        char buf[160];
        if (r.kind == PacketKind::Lost && r.size == sizeof(LostStateRecord)) return SummarizeLostState(r);  // 届かなかった状態
        if (r.kind == PacketKind::LostDown && r.size == sizeof(LostBundleRecord)) return SummarizeLostBundle(r, names);  // サーバーから届かなかったまとめ
        // 名前・モデル・接続時刻(毎フレームの状態とは分けて、最初と変わった時だけ届く)
        if (r.size == sizeof(PlayerProfilePacket))
        {
            PlayerProfilePacket p{};
            memcpy(&p, r.data.data(), sizeof(p));
            if (r.kind == PacketKind::Rejected)
            {
                return "合言葉か目印が違う(\"" + FixedString(p.roomCode, sizeof(p.roomCode)) + "\")";
            }
            return "名前 " + FixedString(p.nickname, sizeof(p.nickname)) + " / モデル " + FixedString(p.modelId, sizeof(p.modelId));
        }
        if (r.decodedState || r.size == sizeof(PlayerStateWire))
        {
            PlayerStateWire s{};
            memcpy(&s, r.data.data(), sizeof(s));
            if (r.kind == PacketKind::Rejected)
            {
                return "合言葉が違う(\"" + FixedString(s.roomCode, sizeof(s.roomCode)) + "\")";
            }
            if (s.wantsDisconnect)
            {
                return "抜けます(ID " + std::to_string(s.playerId) + ")";
            }
            snprintf(buf, sizeof(buf), "位置(%.1f, %.1f) ふっとび %d%%%s%s", s.posX, s.posZ, s.knockPct,
                s.isGuarding ? " ガード中" : "", s.isParryWindow ? " パリィ受付" : "");
            return buf;
        }
        if (r.size == sizeof(GameEventPacket)) return SummarizeEvent(r, names);  // 合図
        if (r.size == sizeof(MatchRulesPacket))
        {
            MatchRulesPacket m{};
            memcpy(&m, r.data.data(), sizeof(m));
            if (r.kind == PacketKind::Rejected)
            {
                return "合言葉か目印が違う(\"" + FixedString(m.roomCode, sizeof(m.roomCode)) + "\")";
            }
            snprintf(buf, sizeof(buf), "マップ:%s 値%d個 擬似遅延%dms", MapSizeName(m.mapSize), m.valueCount, m.lagDelayMs);
            return buf;
        }
        if (r.size == sizeof(PingPacket))
        {
            PingPacket p{};
            memcpy(&p, r.data.data(), sizeof(p));
            if (r.kind == PacketKind::Rejected)
            {
                return "合言葉か目印が違う(\"" + FixedString(p.roomCode, sizeof(p.roomCode)) + "\")";
            }
            snprintf(buf, sizeof(buf), " 通し番号%u", p.seq);
            return (p.isPong ? "pong → " + names.Player(p.targetId) : std::string("ping(全員へ)")) + buf;
        }
        return "知らない大きさ(" + std::to_string(r.size) + "バイト)";
    }

    // 中身の表の1行
    void FieldRow(const char* label, const std::string& value)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", label);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(value.c_str());
    }

    // printf の書式で数を1つ文字にする(中身の表の値に使う)
    std::string F(const char* fmt, double a)
    {
        char buf[64];
        snprintf(buf, sizeof(buf), fmt, a);
        return buf;
    }

    // 位置・向きを (x, y, z) の形で、小数2けたにする
    std::string Vec3(float x, float y, float z)
    {
        char buf[64];
        snprintf(buf, sizeof(buf), "(%.2f, %.2f, %.2f)", x, y, z);
        return buf;
    }

    std::string Bool(bool b) { return b ? "はい" : "いいえ"; }  // はい・いいえ の文字にする

    // 届かなかった状態の中身
    void DrawLostStateFields(const PacketRecord& r)
    {
        // 中身そのものはサーバーに届いていないので、直前・直後に届いた中身を並べる
        LostStateRecord l{};
        memcpy(&l, r.data.data(), sizeof(l));
        const unsigned lastSeq = static_cast<uint16_t>(l.firstSeq + l.lostCount - 1);  // 届かなかった最後の番号
        const float dx = l.after.posX - l.before.posX;  // 前後で動いた量(横)
        const float dz = l.after.posZ - l.before.posZ;  // 前後で動いた量(奥)
        const std::string beforeLabel = "直前 #" + std::to_string(l.before.stateSeq) + " の位置";  // 直前に届いた番号
        const std::string afterLabel = "直後 #" + std::to_string(l.after.stateSeq) + " の位置";    // 直後に届いた番号
        FieldRow("型", "届かなかった状態(PlayerStateWireの通し番号 stateSeq の飛びで見つけた)");
        FieldRow("届かなかった番号", "#" + std::to_string(l.firstSeq) + " 〜 #" + std::to_string(lastSeq));
        FieldRow("届かなかった通数", std::to_string(l.lostCount) + " 通(" + std::to_string(l.lostCount * sizeof(PlayerStateWire)) + " バイト分)");
        FieldRow("直前と直後の間", F("%.0f ms", l.gapMs) + F("(いつもは約 %.0f ms)", 1000.0 / 60.0));
        FieldRow(beforeLabel.c_str(), Vec3(l.before.posX, l.before.posY, l.before.posZ));
        FieldRow(afterLabel.c_str(), Vec3(l.after.posX, l.after.posY, l.after.posZ));
        FieldRow("その間に動いた距離", F("%.2f m", std::sqrt(dx * dx + dz * dz)));
        FieldRow("向き(直前→直後)", F("%.1f 度", l.before.rotY * 57.29578) + " → " + F("%.1f 度", l.after.rotY * 57.29578));
        FieldRow("ふっとび%(直前→直後)", std::to_string(l.before.knockPct) + " → " + std::to_string(l.after.knockPct));
        FieldRow("ガード(直前→直後)", Bool(l.before.isGuarding) + " → " + Bool(l.after.isGuarding));
        FieldRow("生きている(直前→直後)", Bool(l.before.isAlive) + " → " + Bool(l.after.isAlive));
        FieldRow("どう埋めたか", "送り直さない(毎フレーム最新を送るので、古い分より次を待つ方が早い)。"
            "サーバーは直前の状態を配り続け、受け手は直後の状態が届いた所から補間でつなぐ");
    }

    // サーバーから届かなかったまとめの中身
    void DrawLostBundleFields(const PacketRecord& r, const NameBook& names)
    {
        // サーバーに残した控えから、届かなかった中身そのものを出す
        LostBundleRecord l{};
        memcpy(&l, r.data.data(), sizeof(l));
        const int shown = std::min(static_cast<int>(l.playerCount), kLostBundleKeep);  // 表に出す人数
        FieldRow("型", "サーバーから届かなかったまとめ(StateBundleHeader2 の通し番号の飛びを、受け取る側が BundleLossReport で知らせた)");
        FieldRow("届かなかった番号", "#" + std::to_string(l.firstSeq) + " 〜 #" + std::to_string(l.firstSeq + l.lostCount - 1));
        FieldRow("届かなかった通数", std::to_string(l.lostCount) + " 通");
        FieldRow("知らせが来るまで", l.playerCount > 0 ? F("%.0f ms(送ってから)", l.reportDelayMs) : std::string("不明"));
        FieldRow("最初の1通の人数", std::to_string(l.playerCount) + " 人(" + std::to_string(12 + 88 * l.playerCount) + " バイト)");
        for (int i = 0; i < shown; i++)
        {
            const PlayerStateWire& s = l.states[i];
            const std::string label = names.Player(s.playerId) + " #" + std::to_string(s.stateSeq);  // 誰のどの状態か
            char value[128];
            snprintf(value, sizeof(value), "位置(%.2f, %.2f, %.2f) 向き %.0f度 ふっとび %d%%%s", s.posX, s.posY, s.posZ,
                s.rotY * 57.29578, s.knockPct, s.isGuarding ? " ガード中" : "");
            FieldRow(label.c_str(), value);
        }
        if (l.playerCount == 0)
        {
            FieldRow("中身", "控え(直近128通)より古い番号だったので不明");
        }
        FieldRow("どう埋めたか", "送り直さない。受け手は次のまとめが届いた所から補間でつなぐ(その間は前の位置から少し先読みする)");
    }

    // 名前・モデル・接続時刻の中身
    void DrawProfileFields(const PacketRecord& r)
    {
        PlayerProfilePacket p{};
        memcpy(&p, r.data.data(), sizeof(p));
        FieldRow("型", "PlayerProfilePacket(名前・モデル・接続時刻。最初と変わった時だけ)");
        FieldRow("roomCode 合言葉", FixedString(p.roomCode, sizeof(p.roomCode)));
        FieldRow("playerId", std::to_string(p.playerId));
        FieldRow("nickname 名前", FixedString(p.nickname, sizeof(p.nickname)));
        FieldRow("modelId モデル", FixedString(p.modelId, sizeof(p.modelId)));
        FieldRow("connectedAtEpochMs 接続時刻", std::to_string(p.connectedAtEpochMs));
    }

    // 毎フレームの状態の中身
    void DrawStateFields(const PacketRecord& r)
    {
        PlayerStateWire s{};
        memcpy(&s, r.data.data(), sizeof(s));
        FieldRow("型", r.decodedState ? "詰めた状態(毎フレームの状態。" + std::to_string(r.size) + "バイトで届いた物を戻して表示。名前などはプロフィールで別に届く)"
            : std::string("PlayerStateWire(毎フレームの状態。名前などはプロフィールで別に届く)"));
        FieldRow("roomCode 合言葉", FixedString(s.roomCode, sizeof(s.roomCode)));
        FieldRow("playerId", std::to_string(s.playerId));
        FieldRow("stateSeq 通し番号", s.stateSeq == 0 ? std::string("なし(古いバージョン)") : "#" + std::to_string(s.stateSeq));
        FieldRow("sendTime 送った時刻", (s.netCaps & NET_CAP_SEND_TIME) == 0 ? std::string("なし(古いバージョン)")
            : std::to_string(s.sendTimeLo | (s.sendTimeHi << 8)) + " (ミリ秒の下16ビット)");
        FieldRow("team 陣営", TeamName(s.team));
        FieldRow("pos 位置", Vec3(s.posX, s.posY, s.posZ));
        FieldRow("rotY 向き", F("%.1f 度", s.rotY * 57.29578));  // ラジアンを度に直す(57.29578 = 180/π)
        FieldRow("knockPct", std::to_string(s.knockPct));
        FieldRow("isAlive 生きている", Bool(s.isAlive));
        FieldRow("isGuarding ガード中", Bool(s.isGuarding));
        FieldRow("isParryWindow パリィ受付", Bool(s.isParryWindow));
        FieldRow("wantsDisconnect 抜けます", Bool(s.wantsDisconnect));
        FieldRow("isReadyForMatch 準備OK", Bool(s.isReadyForMatch));
        FieldRow("matchHasStarted 試合開始", Bool(s.matchHasStarted));
        FieldRow("isPracticing 練習中", Bool(s.isPracticing));
        FieldRow("試合の人数(銃/盾)", std::to_string(s.matchGunCount) + " / " + std::to_string(s.matchShieldCount));
        FieldRow("hostCaptureProgress 制圧", F("%.1f %%", s.hostCaptureProgress));
        FieldRow("hostMatchTimeRemaining 残り", F("%.1f 秒", s.hostMatchTimeRemaining));
        FieldRow("hostMatchResult 勝敗", std::to_string(s.hostMatchResult) + "(-1=試合外 0=決着前 1=銃 2=盾)");
        FieldRow("hostTimeScale 速さ", F("x%.0f", s.hostTimeScale));
        FieldRow("interpDelayMs 補間の遅れ", std::to_string(s.interpDelayMs) + " ms");
        FieldRow("netCause 回線の原因", std::to_string(s.netCause) + "(0=問題なし 1=PCが重い 2=Wi-Fi 3=揺れ 4=ロス 5=遠い)");
        FieldRow("wifiSignal Wi-Fiの電波", s.wifiSignal < 0 ? std::string("有線か不明") : std::to_string(s.wifiSignal) + " %");
    }

    // 合図の中身
    void DrawEventFields(const PacketRecord& r, const NameBook& names)
    {
        GameEventPacket e{};
        memcpy(&e, r.data.data(), sizeof(e));
        char magic[32];
        snprintf(magic, sizeof(magic), "0x%08X", static_cast<unsigned>(e.magic));
        FieldRow("型", "GameEventPacket(1回きりの合図)");
        FieldRow("roomCode 合言葉", FixedString(e.roomCode, sizeof(e.roomCode)));
        FieldRow("magic 目印", magic);
        FieldRow("senderId 送った人", names.Player(e.senderId) + "(" + std::to_string(e.senderId) + ")");
        FieldRow("type 種類", EventTypeName(e.type));
        FieldRow("targetId 宛先", e.targetId < 0 ? std::string("なし") : names.Player(e.targetId) + "(" + std::to_string(e.targetId) + ")");
        FieldRow("damage ダメージ", F("%.1f", e.damage));
        FieldRow("origin 発射位置", Vec3(e.originX, e.originY, e.originZ));
        FieldRow("dir 発射方向", Vec3(e.dirX, e.dirY, e.dirZ));
    }

    // 試合のルールの中身
    void DrawRulesFields(const PacketRecord& r, const NameBook& names)
    {
        MatchRulesPacket m{};
        memcpy(&m, r.data.data(), sizeof(m));
        char magic[32];
        snprintf(magic, sizeof(magic), "0x%08X", static_cast<unsigned>(m.magic));
        FieldRow("型", "MatchRulesPacket(試合のルール)");
        FieldRow("roomCode 合言葉", FixedString(m.roomCode, sizeof(m.roomCode)));
        FieldRow("magic 目印", magic);
        FieldRow("senderId 送った人", names.Player(m.senderId) + "(" + std::to_string(m.senderId) + ")");
        FieldRow("mapSize マップ", MapSizeName(m.mapSize));
        FieldRow("valueCount 値の数", std::to_string(m.valueCount));
        FieldRow("lagDelayMs 擬似遅延", std::to_string(m.lagDelayMs) + " ms");
        FieldRow("lagJitterMs ゆらぎ", std::to_string(m.lagJitterMs) + " ms");
        FieldRow("lagLossPercent ロス率", std::to_string(m.lagLossPercent) + " %");
        const int shown = std::clamp(m.valueCount, 0, MATCH_RULES_VALUE_COUNT);
        for (int i = 0; i < shown; i++)
        {
            const std::string label = "values[" + std::to_string(i) + "]";
            FieldRow(label.c_str(), F("%.3f", m.values[i]));
        }
    }

    // ping/pong の中身
    void DrawPingFields(const PacketRecord& r, const NameBook& names)
    {
        PingPacket p{};
        memcpy(&p, r.data.data(), sizeof(p));
        char magic[32];
        snprintf(magic, sizeof(magic), "0x%08X", static_cast<unsigned>(p.magic));
        FieldRow("型", p.isPong ? "PingPacket(pong:返事)" : "PingPacket(ping:遅延の計測)");
        FieldRow("roomCode 合言葉", FixedString(p.roomCode, sizeof(p.roomCode)));
        FieldRow("magic 目印", magic);
        FieldRow("senderId 送った人", names.Player(p.senderId) + "(" + std::to_string(p.senderId) + ")");
        FieldRow("targetId 宛先", p.targetId < 0 ? std::string("全員") : names.Player(p.targetId) + "(" + std::to_string(p.targetId) + ")");
        FieldRow("seq 通し番号", std::to_string(p.seq));
        FieldRow("sentAtMs 送った時刻", std::to_string(p.sentAtMs) + " ms(測る人の時計)");
    }

    // 記録1件の中身を、項目ごとに表で出す
    void DrawFields(const PacketRecord& r, const NameBook& names)
    {
        if (!ImGui::BeginTable("fields", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
        {
            return;
        }
        ImGui::TableSetupColumn("項目", ImGuiTableColumnFlags_WidthFixed, 190.0f * g_uiScale);
        ImGui::TableSetupColumn("値");

        // 記録の種類ごとに、項目の並べ方が違う
        if (r.kind == PacketKind::Lost && r.size == sizeof(LostStateRecord)) DrawLostStateFields(r);
        else if (r.kind == PacketKind::LostDown && r.size == sizeof(LostBundleRecord)) DrawLostBundleFields(r, names);
        else if (r.size == sizeof(PlayerProfilePacket)) DrawProfileFields(r);
        else if (r.decodedState || r.size == sizeof(PlayerStateWire)) DrawStateFields(r);
        else if (r.size == sizeof(GameEventPacket)) DrawEventFields(r, names);
        else if (r.size == sizeof(MatchRulesPacket)) DrawRulesFields(r, names);
        else if (r.size == sizeof(PingPacket)) DrawPingFields(r, names);
        else FieldRow("型", "不明");
        ImGui::EndTable();
    }

    // パケットのバイト列をそのまま16進で出す(1行16バイト。行の頭は何バイト目か)
    void DrawHexDump(const PacketRecord& r)
    {
        const size_t n = std::min<size_t>(r.size, r.data.size());
        for (size_t row = 0; row < n; row += 16)
        {
            char line[128];
            int len = snprintf(line, sizeof(line), "%04zX  ", row);
            for (size_t i = row; i < row + 16 && i < n; i++)
            {
                len += snprintf(line + len, sizeof(line) - len, "%02X ", r.data[i]);
            }
            ImGui::TextUnformatted(line);
        }
    }
}

// ウィンドウを作り、DirectX 11(裏の絵2枚・1秒60回)と ImGui(メイリオの日本語・ゲームに寄せた色)を準備する。
// どれかに失敗したら false(main が知らせを出して終わる)
bool ServerWindow::Create()
{
    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, GetModuleHandleW(nullptr), nullptr,
        LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"PartyGunShieldServer", nullptr };
    RegisterClassExW(&wc);
    // 大きさ・文字は表示スケールに合わせる。画面の作業領域(タスクバーを除いた部分)からはみ出さないようにする
    g_dpiScale = static_cast<float>(GetDpiForSystem()) / static_cast<float>(USER_DEFAULT_SCREEN_DPI);
    g_uiScale = g_dpiScale;
    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int windowWidth = (std::min)(static_cast<int>(kBaseWindowWidth * g_dpiScale), static_cast<int>(workArea.right - workArea.left));
    const int windowHeight = (std::min)(static_cast<int>(900 * g_dpiScale), static_cast<int>(workArea.bottom - workArea.top));
    g_hwnd = CreateWindowW(wc.lpszClassName, L"PARTY GUN SHIELD サーバー", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, windowWidth, windowHeight, nullptr, nullptr, wc.hInstance, nullptr);
    if (g_hwnd == nullptr)
    {
        return false;
    }

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = g_hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL level{};
    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
        D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &level, &g_context)))
    {
        return false;
    }
    CreateRenderTarget();

    ShowWindow(g_hwnd, SW_SHOWDEFAULT);
    UpdateWindow(g_hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // 配置は毎回コードで決めるので、imgui.iniを作らない
    // 日本語はゲームと同じメイリオ(全角の漢字・かなを含めて文字の表を作る)。
    // 日本語の範囲には矢印や●が入っていないので、画面で使う記号を足す(足さないと「?」になる)
    static ImVector<ImWchar> ranges;  // フォントの作成が終わるまで残しておく必要がある
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(io.Fonts->GetGlyphRangesJapanese());
    builder.AddText("→●▶■");
    builder.BuildRanges(&ranges);
    io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\meiryo.ttc", 19.0f * g_dpiScale, nullptr, ranges.Data);
    ImGui::StyleColorsDark();
    // ゲーム本編の見た目に寄せる(ImGuiの暗い配色を元に、パネル・ふち・表・ボタン・タブの色を、ゲームのHUDに合わせて塗り直す)
    ImGuiStyle& style = ImGui::GetStyle();
    style.CellPadding = ImVec2(6.0f, 3.0f);
    style.Colors[ImGuiCol_ChildBg] = kPanelColor;
    // 枠を付けたパネルは、ゲームのHUDと同じ角丸と暗いふちにする
    style.ChildRounding = 7.0f;
    style.ChildBorderSize = 2.0f;
    style.Colors[ImGuiCol_Border] = kPanelEdgeColor;
    style.Colors[ImGuiCol_TableHeaderBg] = Rgb(32, 50, 74);
    style.Colors[ImGuiCol_TableBorderStrong] = kPanelEdgeColor;
    style.Colors[ImGuiCol_TableBorderLight] = Rgb(36, 56, 82);
    style.Colors[ImGuiCol_Separator] = Rgb(84, 116, 150);
    style.Colors[ImGuiCol_TextDisabled] = Rgb(178, 196, 218);  // 標準の灰色は灰青のパネルに沈むので明るくする
    // ボタンとタブは標準の色が半透明で、地面の上に置くと緑が混ざる。ゲームのパネルの上で見えている青を不透明で塗る
    const ImVec4 gameButton(38.0f / 255.0f, 73.0f / 255.0f, 118.0f / 255.0f, 1.0f);
    style.Colors[ImGuiCol_Button] = gameButton;
    style.Colors[ImGuiCol_Tab] = gameButton;
    style.Colors[ImGuiCol_TabHovered] = ImVec4(0.26f, 0.59f, 0.98f, 1.0f);
    style.Colors[ImGuiCol_TabDimmed] = gameButton;
    style.Colors[ImGuiCol_PlotLines] = ImVec4(0.45f, 0.70f, 1.0f, 1.0f);
    style.ScaleAllSizes(g_dpiScale);

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);
    return true;
}

// ウィンドウが閉じられるまで、メッセージを処理して1フレームずつ描く。
// Present(1, 0) で画面の書き換え(ふつう1秒60回)を待つので、描く速さはそれに合う
void ServerWindow::Run()
{
    for (;;)
    {
        MSG msg;
        bool quit = false;
        while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) quit = true;
        }
        if (quit) break;

        // 最小化中は描かない(通信は別のスレッドで動き続ける)
        if (IsIconic(g_hwnd))
        {
            Sleep(20);
            continue;
        }
        if (g_resizeWidth != 0 && g_resizeHeight != 0)
        {
            CleanupRenderTarget();
            g_swapChain->ResizeBuffers(0, g_resizeWidth, g_resizeHeight, DXGI_FORMAT_UNKNOWN, 0);
            g_resizeWidth = g_resizeHeight = 0;
            CreateRenderTarget();
        }

        // ランチャーで小さく並べた時は、ウィンドウの幅に合わせて文字を縮める(項目が切れないように。下限は読める大きさ)
        {
            RECT client{};
            GetClientRect(g_hwnd, &client);
            const float windowScale = std::clamp(static_cast<float>(client.right - client.left) / (kBaseWindowWidth * g_dpiScale), 0.65f, 1.0f);
            ImGui::GetIO().FontGlobalScale = windowScale;
            g_uiScale = g_dpiScale * windowScale;
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        DrawUi();
        ImGui::Render();

        const float clear[4] = { kFloorColor.x, kFloorColor.y, kFloorColor.z, 1.0f };  // 地面の色(タイルは描画の中で重ねる)
        g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_context->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swapChain->Present(1, 0);
    }
}

// ImGui・DirectX・ウィンドウを、作った時と逆の順に片付ける
void ServerWindow::Destroy()
{
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupRenderTarget();
    if (g_swapChain) { g_swapChain->Release(); g_swapChain = nullptr; }
    if (g_context) { g_context->Release(); g_context = nullptr; }
    if (g_device) { g_device->Release(); g_device = nullptr; }
    if (g_hwnd) { DestroyWindow(g_hwnd); g_hwnd = nullptr; }
    UnregisterClassW(L"PartyGunShieldServer", GetModuleHandleW(nullptr));
}

// 1フレーム分の画面全体を描く。ServerMonitor から今の写しを取り、地面のタイル → 上の合言葉の帯 → 「見る」「詳しく」のタブの順に描く
void ServerWindow::DrawUi()
{
    const ServerSummary summary = m_monitor.GetSummary();
    const std::vector<PeerStats> peers = m_monitor.GetPeers();

    const ImGuiIO& io = ImGui::GetIO();

    // 地面: ゲームの試合場の床と同じ、緑のタイル(1枚おきに少し暗くし、目地の線を引く)
    {
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        const float tile = 56.0f * g_dpiScale;      // タイル1枚の大きさ
        const float line = 2.0f * g_dpiScale;       // 目地の太さ
        const int columns = static_cast<int>(io.DisplaySize.x / tile) + 1;
        const int rows = static_cast<int>(io.DisplaySize.y / tile) + 1;
        for (int y = 0; y < rows; y++)
        {
            for (int x = 0; x < columns; x++)
            {
                if ((x + y) % 2 == 0) continue;  // 明るい方は地の色のまま
                bg->AddRectFilled(ImVec2(x * tile, y * tile), ImVec2((x + 1) * tile, (y + 1) * tile), ImGui::GetColorU32(kFloorAltColor));
            }
        }
        for (int x = 0; x <= columns; x++) bg->AddLine(ImVec2(x * tile, 0.0f), ImVec2(x * tile, io.DisplaySize.y), ImGui::GetColorU32(kFloorLineColor), line);
        for (int y = 0; y <= rows; y++) bg->AddLine(ImVec2(0.0f, y * tile), ImVec2(io.DisplaySize.x, y * tile), ImGui::GetColorU32(kFloorLineColor), line);
    }

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("##main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground
        | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    // 合言葉と接続コードは、地面の上に置いたパネルに出す(ゲームの上の帯と同じ)
    ImGui::BeginChild("codes", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Border);
    DrawCodes(summary);
    ImGui::EndChild();

    // 「見る」が起動した時の画面。通信の数字や記録は「詳しく」にまとめる
    // (タブの文字は押しやすいように大きくし、中身を描く間だけ元の大きさに戻す)
    constexpr float kTabFontScale = 1.25f;
    ImGui::SetWindowFontScale(kTabFontScale);
    if (ImGui::BeginTabBar("mainTabs"))
    {
        if (ImGui::BeginTabItem("見る"))
        {
            ImGui::SetWindowFontScale(1.0f);
            DrawOverview(summary, peers);
            ImGui::SetWindowFontScale(kTabFontScale);
            ImGui::EndTabItem();
        }
        // 起動オプションで頼まれた時は、最初の1回だけ「詳しく」を選んだ状態にする
        const ImGuiTabItemFlags detailFlags = m_openDetailsOnce ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
        m_openDetailsOnce = false;
        if (ImGui::BeginTabItem("詳しく", nullptr, detailFlags))
        {
            ImGui::SetWindowFontScale(1.0f);
            DrawDetails(summary, peers);
            ImGui::SetWindowFontScale(kTabFontScale);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::SetWindowFontScale(1.0f);
    ImGui::End();
}

// 画面の一番上の帯: 見ている離れたサーバー(--watch の時)・サーバーの動いている所・合言葉と接続コード(コピーボタン付き)
void ServerWindow::DrawCodes(const ServerSummary& summary)
{
    // 離れたサーバーを見ている時(--watch)は、どこを見ているかと、つながりの様子を一番上に出す。
    // 中身が動かない時、それがサーバーの静けさなのか、つながっていないのかが分かるように
    if (!summary.watchTarget.empty())
    {
        const bool watching = summary.watchState.rfind("見ている", 0) == 0;  // 様子が届き続けているか(後ろに往復の時間が付く)
        const ImVec4 color = watching ? ImVec4(0.35f, 0.75f, 0.45f, 1.0f) : ImVec4(0.95f, 0.65f, 0.25f, 1.0f);  // 見ている=緑、それ以外=橙
        ImGui::TextColored(color, "%s", watching ? "● 離れたサーバーを見ている" : "● 離れたサーバー");
        ImGui::SameLine();
        ImGui::TextDisabled("%s", summary.watchTarget.c_str());
        ImGui::SameLine();
        ImGui::TextColored(color, "%s", summary.watchState.c_str());
    }
    // サーバーが動いている所。Azureを見ている時は「Ubuntu … / aarch64 / 2コア」のように、Linuxで動いていると分かる
    if (!summary.platform.empty())
    {
        const bool isLinux = summary.platform.find("Linux") != std::string::npos;  // カーネルの名前で見分ける
        ImGui::TextColored(isLinux ? ImVec4(0.95f, 0.75f, 0.30f, 1.0f) : ImVec4(0.55f, 0.70f, 0.90f, 1.0f), "%s", isLinux ? "[Linux]" : "[Windows]");
        ImGui::SameLine();
        ImGui::TextDisabled("サーバーの動いている所: %s", summary.platform.c_str());
    }

    // 合言葉と接続コードは、遊ぶ人に伝えるので大きく出し、すぐ貼れるようにコピーボタンを付ける
    const float gap = 28.0f * g_uiScale;
    const bool justCopied = ImGui::GetTime() - g_copiedAt < 1.5;  // 押した直後は「コピーしました」にする
    float lineY = 0.0f;        // 大きい文字の行の上端(ボタンを行の真ん中に揃える基準)
    float bigLineHeight = 0.0f; // 大きい文字の行の高さ

    // 大きい文字の行の右に、普通の大きさのコピーボタンを縦の真ん中に揃えて置く
    const auto copyButton = [&](const char* label, const char* idLabel, const std::string& text, int which)
    {
        ImGui::SetWindowFontScale(1.0f);
        ImGui::SameLine();
        ImGui::SetCursorPosY(lineY + (bigLineHeight - ImGui::GetFrameHeight()) * 0.5f);
        const std::string shown = std::string(justCopied && g_copiedWhich == which ? "コピーしました" : label) + idLabel;
        if (ImGui::Button(shown.c_str()))
        {
            ImGui::SetClipboardText(text.c_str());
            g_copiedAt = ImGui::GetTime();
            g_copiedWhich = which;
        }
    };

    ImGui::SetWindowFontScale(1.5f);
    lineY = ImGui::GetCursorPosY();
    bigLineHeight = ImGui::GetFrameHeight();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("合言葉");
    ImGui::SameLine();
    const std::string room = summary.roomCode.empty() ? "----" : summary.roomCode;
    ImGui::TextColored(TeamColor(0), "%s", room.c_str());
    copyButton("コピー", "##room", room, 1);

    // 接続コードの組が右に入りきらない幅なら、次の行へ回す
    ImGui::SetWindowFontScale(1.5f);
    const std::string code = summary.connectCode.empty() ? "(取得できず)" : summary.connectCode;
    const float codeWidth = ImGui::CalcTextSize("接続コード ").x + ImGui::CalcTextSize(code.c_str()).x;
    ImGui::SetWindowFontScale(1.0f);
    const float buttonWidth = ImGui::CalcTextSize("コピーしました").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const float remaining = ImGui::GetWindowContentRegionMax().x - (ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x);
    if (remaining > gap + codeWidth + buttonWidth)
    {
        ImGui::SameLine(0.0f, gap);
        ImGui::SetCursorPosY(lineY);  // ボタンで下げた位置ではなく、行の上端から並べる
    }
    ImGui::SetWindowFontScale(1.5f);
    lineY = ImGui::GetCursorPosY();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("接続コード");
    ImGui::SameLine();
    if (summary.connectCode.empty())
    {
        ImGui::TextDisabled("%s", code.c_str());
        ImGui::SetWindowFontScale(1.0f);
    }
    else
    {
        ImGui::TextColored(TeamColor(1), "%s", code.c_str());
        copyButton("コピー", "##code", code, 2);
    }
}

// 「見る」タブ: 上から、試合の状態の帯・プレイヤーの札・出来事の欄・通信の欄を並べる
void ServerWindow::DrawOverview(const ServerSummary& summary, const std::vector<PeerStats>& peers)
{
    // 文字はウィンドウの幅に合わせる。ランチャーの狭い並び(幅640)でも読める大きさを下限にし、広い時は少し大きくする
    const float width = ImGui::GetContentRegionAvail().x;
    const float textScale = std::clamp(width / (760.0f * g_dpiScale), 0.8f, 1.15f);  // 元のフォントに対する倍率
    g_overviewFontScale = textScale / ImGui::GetIO().FontGlobalScale;
    const float unit = g_dpiScale * textScale;  // 決め打ちのピクセルに掛ける

    // 小さいウィンドウで入りきらない時だけスクロールできるように、子ウィンドウの中に描く
    ImGui::BeginChild("overview", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    ImGui::SetWindowFontScale(g_overviewFontScale);
    const float spacing = 10.0f * unit;

    DrawMatchBanner(summary, peers, unit);
    ImGui::Dummy(ImVec2(0.0f, spacing * 0.5f));
    DrawPlayerCards(peers, unit);
    ImGui::Dummy(ImVec2(0.0f, spacing * 0.5f));

    // 出来事の欄は、下の通信の欄を残した残り全部を使う
    // (通信の欄 = 余白 + 見出し1行 + グラフ。欄どうしの間はItemSpacingが2回入る)
    const ImGuiStyle& style = ImGui::GetStyle();
    const float trafficHeight = style.WindowPadding.y * 2.0f + ImGui::GetFontSize() + style.ItemSpacing.y + 44.0f * unit;
    const float feedHeight = std::max(150.0f * unit, ImGui::GetContentRegionAvail().y - trafficHeight - style.ItemSpacing.y);
    DrawFeed(unit, feedHeight);
    DrawTraffic(summary, unit, trafficHeight);
    ImGui::EndChild();
}

// 試合の状態の帯。ホストが送ってくる試合の欄(hostMatchResult など)から、停止中・待ち受け中・ロビー・試合中・決着を見分けて出す。
// unit は決め打ちのピクセルに掛ける倍率
void ServerWindow::DrawMatchBanner(const ServerSummary& summary, const std::vector<PeerStats>& peers, float unit)
{
    const PeerStats* host = FindHostPeer(peers);
    const int result = host != nullptr ? host->hostMatchResult : -1;  // ホストの画面の試合の状態

    // 見出し・右側の補足・帯の色を、今の状態から決める
    std::string title;
    std::string note;
    ImVec4 accent = kMutedColor;
    const bool inMatch = (result == 0);
    if (!summary.running)
    {
        title = "停止中";
        note = "「詳しく」のログを確認";
        accent = kBadColor;
    }
    else if (host == nullptr)
    {
        title = "待ち受け中";
        note = "まだ誰もつながっていません";
        accent = kGoodColor;
    }
    else if (inMatch)
    {
        title = "試合中";
        char capture[64];
        snprintf(capture, sizeof(capture), "拠点制圧 %.0f%%   残り ", host->hostCaptureProgress);
        note = capture + FormatMatchClock(host->hostMatchTimeRemaining);
        accent = ImVec4(0.95f, 0.95f, 1.0f, 1.0f);
    }
    else if (result == 1 || result == 2)
    {
        title = result == 1 ? "銃の陣営の勝ち！" : "盾の陣営の勝ち！";
        note = "まもなくロビーへ";
        accent = TeamColor(result == 1 ? 0 : 1);
    }
    else
    {
        // ロビー: ホストと観戦の人を除いた参加者のうち、準備OKを押した人数
        int players = 0;
        int ready = 0;
        for (const auto& p : peers)
        {
            if (!p.hasState || p.team == 2 || &p == host) continue;
            players++;
            if (p.isReady) ready++;
        }
        title = "ロビー";
        note = "準備OK " + std::to_string(ready) + " / " + std::to_string(players) + "人";
        accent = kGoodColor;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    const float titleSize = fontSize * 1.45f;               // 見出しの文字の大きさ
    const float pad = 10.0f * unit;                         // 帯の内側の余白
    const float barHeight = 20.0f * unit;                   // 制圧ゲージの太さ
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = pad * 2.0f + titleSize + (inMatch ? 8.0f * unit + barHeight : 0.0f);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const ImVec2 b(a.x + width, a.y + height);
    ImGui::Dummy(ImVec2(width, height));

    DrawPanelRect(dl, a, b, kPanelColor);
    const float left = a.x + pad + 4.0f * unit;
    const float right = b.x - pad;

    // 状態を表す点と見出し
    const float dotRadius = 6.0f * unit;
    dl->AddCircleFilled(ImVec2(left + dotRadius, a.y + pad + titleSize * 0.5f), dotRadius, ImGui::GetColorU32(accent));
    dl->AddText(font, titleSize, ImVec2(left + dotRadius * 2.0f + 8.0f * unit, a.y + pad), ImGui::GetColorU32(result == 1 || result == 2 ? accent : ImVec4(1, 1, 1, 1)), title.c_str());

    // 右寄せの補足(残り時間は目立たせる)
    const float noteSize = inMatch ? fontSize * 1.15f : fontSize;
    const ImVec2 noteExtent = font->CalcTextSizeA(noteSize, FLT_MAX, 0.0f, note.c_str());
    dl->AddText(font, noteSize, ImVec2(right - noteExtent.x, a.y + pad + (titleSize - noteExtent.y) * 0.5f),
        ImGui::GetColorU32(inMatch ? ImVec4(1, 1, 1, 1) : kMutedColor), note.c_str());

    // 試合中は制圧ゲージ(銃の陣営が拠点にいると増え、100%で銃の陣営の勝ち)
    if (inMatch)
    {
        // (ゲームの上の拠点制圧と同じ15マス。たまったマスを銃の陣営の色で埋める)
        constexpr int kCaptureCells = 15;
        const float progress = std::clamp(host->hostCaptureProgress / 100.0f, 0.0f, 1.0f);
        DrawCellGauge(dl, ImVec2(left, b.y - pad - barHeight), ImVec2(right, b.y - pad), kCaptureCells,
            static_cast<int>(progress * kCaptureCells), TeamColor(0));
    }
}

// プレイヤーの札の部品(DrawPlayerCards から使う)。ServerWindow の持ち物を使わないので、このファイルの中だけの関数にした
namespace
{
    // 札の大きさ・文字の大きさなど、どの札でも同じ値
    struct CardLayout
    {
        ImDrawList* dl;
        ImFont* font;
        float unit;         // 画面の倍率
        float nameSize;     // 名前の文字の大きさ
        float smallSize;    // 2行目の文字の大きさ
        float pad;          // カードの内側の余白
        float gap;          // カードどうしの間
        float cardHeight;   // カード1枚の高さ
        float columnWidth;  // 列の幅(=カードの幅)
    };

    // 1行目: 名前と、ホストの印(名前が長ければ印の手前で切る。試合中に倒された人の名前は薄くする)
    void DrawCardNameLine(const PeerStats& p, ImVec2 a, ImVec2 b, float left, float right, bool isHost, bool inMatch, const CardLayout& c)
    {
        ImDrawList* dl = c.dl;
        ImFont* font = c.font;
        const float unit = c.unit;
        float nameRight = right;
        if (isHost)
        {
            const char* badge = "ホスト";
            const ImVec2 extent = font->CalcTextSizeA(c.smallSize, FLT_MAX, 0.0f, badge);
            const ImVec2 badgeA(right - extent.x - 12.0f * unit, a.y + c.pad + (c.nameSize - extent.y) * 0.5f - 2.0f * unit);
            const ImVec2 badgeB(right, badgeA.y + extent.y + 4.0f * unit);
            // ゲームの「GUN」の札と同じく、色で塗った札に暗い文字
            dl->AddRectFilled(badgeA, badgeB, ImGui::GetColorU32(kHostColor), 4.0f * g_dpiScale);
            dl->AddText(font, c.smallSize, ImVec2(badgeA.x + 6.0f * unit, badgeA.y + 2.0f * unit), ImGui::GetColorU32(kPanelEdgeColor), badge);
            nameRight = badgeA.x - 6.0f * unit;
        }
        dl->PushClipRect(ImVec2(left, a.y), ImVec2(nameRight, b.y), true);
        dl->AddText(font, c.nameSize, ImVec2(left, a.y + c.pad), ImGui::GetColorU32(p.isAlive || !inMatch ? ImVec4(1, 1, 1, 1) : kMutedColor), p.nickname.c_str());
        dl->PopClipRect();
    }

    // 2行目の右: 回線の良し悪し(色と言葉で。数字は小さく添える)。2行目の左側に使える右端を返す
    float DrawCardLinkQuality(const PeerStats& p, float lineY, float right, bool hovered, const CardLayout& c)
    {
        ImDrawList* dl = c.dl;
        ImFont* font = c.font;
        const float smallSize = c.smallSize;
        const int quality = std::max(LinkQuality(p), p.netCause != 0 ? 2 : 0);  // 本人の画面で原因が見つかっていれば「悪い」にする
        char ms[16];
        snprintf(ms, sizeof(ms), " %ums", p.rttMs);
        // 原因が分かっていれば「悪い」の代わりに短く書く。詳しくはカードに乗せた時の説明に出す
        const std::string causeShort = p.netCause != 0 ? NetCauseShort(p.netCause, p.wifiSignal) : std::string();
        const char* qualityName = causeShort.empty() ? LinkQualityName(quality) : causeShort.c_str();
        if (hovered && p.netCause != 0)
        {
            ImGui::SetTooltip("%s", NetCauseLong(p.netCause, p.wifiSignal).c_str());
        }
        const float msWidth = font->CalcTextSizeA(smallSize * 0.9f, FLT_MAX, 0.0f, ms).x;
        const float qualityWidth = font->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, qualityName).x;
        const float dotRadius = 4.5f * c.unit;
        float x = right - msWidth;
        dl->AddText(font, smallSize * 0.9f, ImVec2(x, lineY + smallSize * 0.08f), ImGui::GetColorU32(kMutedColor), ms);
        x -= qualityWidth;
        dl->AddText(font, smallSize, ImVec2(x, lineY), ImGui::GetColorU32(LinkQualityColor(quality)), qualityName);
        x -= dotRadius + 5.0f * c.unit;
        dl->AddCircleFilled(ImVec2(x, lineY + smallSize * 0.55f), dotRadius, ImGui::GetColorU32(LinkQualityColor(quality)));
        return x - dotRadius - 10.0f * c.unit;
    }

    // 2行目の左: 試合中はふっとび%、ロビーでは準備の状態
    void DrawCardStatus(const PeerStats& p, float left, float lineY, float statusRight, bool isHost, bool inMatch, const CardLayout& c)
    {
        ImDrawList* dl = c.dl;
        ImFont* font = c.font;
        const float unit = c.unit;
        const float smallSize = c.smallSize;
        if (inMatch && !p.isAlive)
        {
            dl->AddText(font, smallSize, ImVec2(left, lineY), ImGui::GetColorU32(kBadColor), "倒された");
        }
        else if (inMatch)
        {
            // ふっとび%(PeerStats の hp に入っている)。200%で満タンのゲージにする(溜まるほど吹っ飛ばされやすい)
            const float ratio = std::clamp(static_cast<float>(p.hp) / 200.0f, 0.0f, 1.0f);
            char hpText[16];
            snprintf(hpText, sizeof(hpText), "%d%%", p.hp);
            const float hpTextWidth = font->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, hpText).x;
            const float barWidth = std::max(30.0f * unit, std::min(150.0f * unit, statusRight - left - hpTextWidth - 8.0f * unit));
            const float barHeight = smallSize * 0.95f;
            const ImVec2 barA(left, lineY + (smallSize - barHeight) * 0.5f);
            const ImVec2 barB(left + barWidth, barA.y + barHeight);
            // 10マスの赤いゲージ。マスの数は切り上げる
            constexpr int kHpCells = 10;
            const int filled = p.hp > 0 ? std::max(1, static_cast<int>(std::ceil(ratio * kHpCells - 0.001f))) : 0;  // 少しでも溜まっていれば1マスは出す
            DrawCellGauge(dl, barA, barB, kHpCells, filled, kHpCellColor);
            dl->AddText(font, smallSize, ImVec2(barB.x + 8.0f * unit, lineY), IM_COL32_WHITE, hpText);
        }
        else
        {
            const char* status = p.practicing ? "練習中" : isHost ? "開始を押す人" : p.isReady ? "準備OK" : "待機中";
            const ImVec4 statusColor = p.practicing ? ImVec4(0.45f, 0.85f, 0.90f, 1.0f) : isHost ? kHostColor : p.isReady ? kGoodColor : kMutedColor;
            dl->AddText(font, smallSize, ImVec2(left, lineY), ImGui::GetColorU32(statusColor), status);
        }
    }

    // カード1枚を描く(a は左上の位置)。乗せると、往復・ゆらぎ・ロスなどの細かい数字を出す
    void DrawPlayerCard(const PeerStats& p, ImVec2 a, const PeerStats* host, const CardLayout& c)
    {
        ImGui::SetCursorScreenPos(a);
        ImGui::Dummy(ImVec2(c.columnWidth, c.cardHeight));
        const bool hovered = ImGui::IsItemHovered();
        const ImVec2 b(a.x + c.columnWidth, a.y + c.cardHeight);
        const bool isHost = (&p == host);
        const bool inMatch = p.hostMatchResult >= 0;  // その人の画面で試合中か(試合の欄を送ってこない人は -1 なので試合外の扱い)

        DrawPanelRect(c.dl, a, b, hovered ? kPanelHoverColor : kPanelColor);
        // 左端の陣営の色の線(パネルのふちの内側に収める)
        const float edge = 2.0f * g_dpiScale;
        c.dl->AddRectFilled(ImVec2(a.x + edge, a.y + edge), ImVec2(a.x + edge + 5.0f * c.unit, b.y - edge),
            ImGui::GetColorU32(TeamColor(p.team)), 6.0f * g_dpiScale, ImDrawFlags_RoundCornersLeft);
        const float left = a.x + 5.0f * c.unit + c.pad;
        const float right = b.x - c.pad;

        DrawCardNameLine(p, a, b, left, right, isHost, inMatch, c);
        const float lineY = b.y - c.pad - c.smallSize;                                   // 2行目の高さ
        const float statusRight = DrawCardLinkQuality(p, lineY, right, hovered, c);     // 2行目の左側に使える右端
        DrawCardStatus(p, left, lineY, statusRight, isHost, inMatch, c);

        // 乗せると細かい数字を出す
        if (hovered)
        {
            ImGui::SetTooltip("%s  %s\n往復 %u ms ／ ゆらぎ %u ms ／ ロス %.1f %%\nふっとび %d%% ／ 受け取り %s",
                p.nickname.c_str(), p.address.c_str(), p.rttMs, p.rttVarianceMs, p.lossPercent, p.hp, FormatRate(p.inBytesPerSec).c_str());
        }
    }

    // 陣営1つ分の列(見出し + カード)を描き、使った高さを返す
    float DrawPlayerColumn(int team, const std::vector<const PeerStats*>& members, ImVec2 origin, const PeerStats* host, const CardLayout& c)
    {
        ImGui::SetCursorScreenPos(origin);
        PanelText(kPanelEdgeColor, std::string(TeamName(team)) + "  " + std::to_string(members.size()) + "人", TeamColor(team));  // ゲームの「GUN」の札と同じく陣営の色で塗る
        float y = ImGui::GetCursorScreenPos().y;
        for (const PeerStats* p : members)
        {
            DrawPlayerCard(*p, ImVec2(origin.x, y), host, c);
            y += c.cardHeight + c.gap;
        }
        if (members.empty())
        {
            ImGui::SetCursorScreenPos(ImVec2(origin.x, y));
            PanelText(kMutedColor, "まだいません");
            y = ImGui::GetCursorScreenPos().y;
        }
        return y - origin.y;
    }
}

// プレイヤーの札を、銃と盾の陣営の2列(狭い時は縦1列)に並べ、その下に観戦・つないでいる途中・合言葉の違う接続の数を出す
void ServerWindow::DrawPlayerCards(const std::vector<PeerStats>& peers, float unit)
{
    const PeerStats* host = FindHostPeer(peers);

    // 陣営ごとに分ける(状態がまだ届いていない接続と、合言葉が違う接続は数だけ出す)
    std::vector<const PeerStats*> gun;
    std::vector<const PeerStats*> shield;
    std::string spectators;  // 観戦の人の名前を「、」でつないだもの
    int spectatorCount = 0;  // 観戦の人数
    int waiting = 0;         // 名前待ちの接続
    int wrongCode = 0;       // 合言葉が違う接続
    for (const auto& p : peers)
    {
        if (!p.hasState)
        {
            if (p.count[static_cast<size_t>(PacketKind::Rejected)] > 0) wrongCode++;
            else waiting++;
            continue;
        }
        if (p.team == 0) gun.push_back(&p);
        else if (p.team == 1) shield.push_back(&p);
        else
        {
            spectators += (spectatorCount > 0 ? "、" : "") + p.nickname;
            spectatorCount++;
        }
    }

    CardLayout c{};
    c.dl = ImGui::GetWindowDrawList();
    c.font = ImGui::GetFont();
    c.unit = unit;
    const float fontSize = ImGui::GetFontSize();
    c.nameSize = fontSize * 1.1f;
    c.smallSize = fontSize * 0.88f;
    c.pad = 9.0f * unit;
    c.gap = 8.0f * unit;
    c.cardHeight = c.pad * 2.0f + c.nameSize + 6.0f * unit + c.smallSize;
    const float width = ImGui::GetContentRegionAvail().x;
    // 2列にするとカードが細くなりすぎる幅なら、縦1列に並べる
    const bool twoColumns = width >= 460.0f * unit;
    c.columnWidth = twoColumns ? (width - c.gap) * 0.5f : width;

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    float used = 0.0f;
    if (twoColumns)
    {
        used = std::max(DrawPlayerColumn(0, gun, origin, host, c), DrawPlayerColumn(1, shield, ImVec2(origin.x + c.columnWidth + c.gap, origin.y), host, c));
    }
    else
    {
        used = DrawPlayerColumn(0, gun, origin, host, c);
        used += DrawPlayerColumn(1, shield, ImVec2(origin.x, origin.y + used + c.gap * 0.5f), host, c) + c.gap * 0.5f;
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + used));

    // 観戦と、まだ名前の分からない接続
    if (spectatorCount > 0)
    {
        PanelText(TeamColor(2), "観戦 " + std::to_string(spectatorCount) + "人  " + spectators);
    }
    if (waiting > 0)
    {
        PanelText(kMutedColor, "つないでいる途中 " + std::to_string(waiting) + "人");
    }
    if (wrongCode > 0)
    {
        PanelText(kBadColor, "合言葉が違う接続 " + std::to_string(wrongCode) + "件(中継していません)");
    }
}

// 出来事の欄(入室・撃破・パリィなど、新しい順)。height はこの欄の高さ(ピクセル)
void ServerWindow::DrawFeed(float unit, float height)
{
    const std::vector<FeedEntry> feed = m_monitor.GetFeed();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanelColor);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * unit, 8.0f * unit));
    ImGui::BeginChild("feed", ImVec2(0.0f, height), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Border);
    ImGui::SetWindowFontScale(g_overviewFontScale);
    ImGui::TextDisabled("出来事");
    ImGui::Separator();
    if (feed.empty())
    {
        ImGui::TextDisabled("入室・撃破・パリィなどが起きると、ここに新しい順で流れます");
    }

    // 名前を陣営の色で出し、続けて同じ行に文を出す
    const auto name = [](const std::string& text, int team)
    {
        ImGui::TextColored(TeamColor(team), "%s", text.c_str());
        ImGui::SameLine(0.0f, 0.0f);
    };
    const auto words = [](const char* text, ImVec4 color)
    {
        ImGui::TextColored(color, "%s", text);
        ImGui::SameLine(0.0f, 0.0f);
    };
    const ImVec4 plain(0.85f, 0.87f, 0.92f, 1.0f);
    for (const auto& e : feed)
    {
        const int t = static_cast<int>(e.time);
        ImGui::TextColored(kMutedColor, "%02d:%02d", (t / 60) % 100, t % 60);  // 起動からの分:秒(分は2けたに収める)
        ImGui::SameLine(0.0f, 12.0f * unit);
        switch (e.type)
        {
        case FeedEntry::Type::Kill:
            name(e.actor, e.actorTeam); words(" が ", plain); name(e.target, e.targetTeam); words(" を撃破", KindColor(PacketKind::Kill));
            break;
        case FeedEntry::Type::CounterKill:
            name(e.actor, e.actorTeam); words(" が ", plain); name(e.target, e.targetTeam); words(" をカウンター撃破", KindColor(PacketKind::Kill));
            break;
        case FeedEntry::Type::ShieldBreak:
            name(e.actor, e.actorTeam); words(" が ", plain); name(e.target, e.targetTeam); words(" の盾を破壊", KindColor(PacketKind::ShieldBreak));
            break;
        case FeedEntry::Type::Parry:
            name(e.actor, e.actorTeam); words(" が ", plain); name(e.target, e.targetTeam); words(" の弾をパリィ", KindColor(PacketKind::Parry));
            break;
        case FeedEntry::Type::Tackle:
            name(e.actor, e.actorTeam); words(" が ", plain); name(e.target, e.targetTeam); words(" を突き飛ばした", KindColor(PacketKind::ShieldHit));
            break;
        case FeedEntry::Type::Join:
            name(e.actor, e.actorTeam); words(" が入室", kMutedColor);
            break;
        case FeedEntry::Type::Leave:
            name(e.actor, e.actorTeam); words(" が退室", kMutedColor);
            break;
        case FeedEntry::Type::MatchStart:
            words("試合開始", ImVec4(1, 1, 1, 1));
            break;
        case FeedEntry::Type::MatchEnd:
            words(e.actorTeam == 0 ? "決着  銃の陣営の勝ち" : "決着  盾の陣営の勝ち", TeamColor(e.actorTeam));
            break;
        }
        ImGui::NewLine();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

// 通信の欄: サーバー全体の受信・送信の直近60秒のグラフと、CPU・ループの時間・メモリ
void ServerWindow::DrawTraffic(const ServerSummary& summary, float unit, float height)
{
    // 受信と送信を、直近60秒のグラフで横に並べる(パネルに載せる)
    ImGui::BeginChild("traffic", ImVec2(0.0f, height), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Border, ImGuiWindowFlags_NoScrollbar);
    ImGui::SetWindowFontScale(g_overviewFontScale);
    ImGui::TextDisabled("通信(直近60秒)");
    // サーバーの重さ。CPUは1コア分を100%、ループは直近1秒で1周の処理に一番長くかかった時間(長いと中継が遅れる)
    ImGui::SameLine();
    const bool heavy = summary.cpuPercent >= 80.0f || summary.loopMsMax >= 16.0f;  // 1コアをほぼ使い切っている・1周が1フレーム(16ms)を超えた
    ImGui::TextColored(heavy ? Rgb(240, 120, 90) : Rgb(150, 170, 190), "  CPU %.0f%%  ループ最大 %.1fms", summary.cpuPercent, summary.loopMsMax);
    if (summary.memUsed > 0)  // メモリ(古いサーバーを見ている時は0なので出さない)
    {
        ImGui::SameLine();
        ImGui::TextColored(Rgb(150, 170, 190), "  メモリ %.1fMB", static_cast<double>(summary.memUsed) / (1024.0 * 1024.0));
    }
    float maxValue = 1.0f;
    for (float v : summary.inHistory) maxValue = std::max(maxValue, v);
    for (float v : summary.outHistory) maxValue = std::max(maxValue, v);
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float graphWidth = (ImGui::GetContentRegionAvail().x - gap) * 0.5f;
    const std::string inLabel = "受信 " + FormatRate(summary.inBytesPerSec);
    const std::string outLabel = "送信 " + FormatRate(summary.outBytesPerSec);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgb(32, 50, 74));
    ImGui::PlotLines("##allIn", summary.inHistory.data(), PeerStats::kHistory, 0, inLabel.c_str(), 0.0f, maxValue * 1.1f, ImVec2(graphWidth, 44.0f * unit));
    ImGui::SameLine(0.0f, gap);
    ImGui::PushStyleColor(ImGuiCol_PlotLines, TeamColor(0));
    ImGui::PlotLines("##allOut", summary.outHistory.data(), PeerStats::kHistory, 0, outLabel.c_str(), 0.0f, maxValue * 1.1f, ImVec2(graphWidth, 44.0f * unit));
    ImGui::PopStyleColor(2);
    ImGui::EndChild();
}

// 「詳しく」タブ(デバッグ用)。地面が透けないよう1枚のパネルに載せ、中身は DrawDetailsBody で描く
void ServerWindow::DrawDetails(const ServerSummary& summary, const std::vector<PeerStats>& peers)
{
    // 数字や表が多いので、地面が透けないように全体を1枚のパネルに載せる
    ImGui::BeginChild("details", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_Border);
    DrawDetailsBody(summary, peers);
    ImGui::EndChild();
}

// 「詳しく」の中身: 一番上に通信の数字の行、上半分に接続している人の一覧と選んだ人の内訳、
// 下半分にパケットの記録・ログ・ロス・メモリ・DB のタブ
void ServerWindow::DrawDetailsBody(const ServerSummary& summary, const std::vector<PeerStats>& peers)
{
    DrawHeader(summary, peers.size());

    // 上半分: 左に接続者の一覧、右に選んだ人の内訳
    const float upperHeight = std::max(220.0f, ImGui::GetContentRegionAvail().y * 0.42f);
    ImGui::BeginChild("peers", ImVec2(ImGui::GetContentRegionAvail().x * 0.62f, upperHeight), ImGuiChildFlags_Border);
    DrawPeers(peers);
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("detail", ImVec2(0.0f, upperHeight), ImGuiChildFlags_Border);
    DrawPeerDetail(peers);
    ImGui::EndChild();

    // 下半分: パケットの記録とログ
    if (ImGui::BeginTabBar("tabs"))
    {
        if (ImGui::BeginTabItem("パケットの記録"))
        {
            DrawRecords(peers);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("ログ"))
        {
            DrawLog();
            ImGui::EndTabItem();
        }
        // 起動オプションで頼まれた時は、最初の1回だけ「ロス」を選んだ状態にする
        const ImGuiTabItemFlags lossFlags = m_openLossesOnce ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
        m_openLossesOnce = false;
        if (ImGui::BeginTabItem("ロス", nullptr, lossFlags))
        {
            DrawLosses(summary, peers);
            ImGui::EndTabItem();
        }
        const ImGuiTabItemFlags memoryFlags = m_openMemoryOnce ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;  // 起動オプションで1回だけ選ぶ
        m_openMemoryOnce = false;
        if (ImGui::BeginTabItem("メモリ", nullptr, memoryFlags))
        {
            DrawMemory(summary);
            ImGui::EndTabItem();
        }
        const ImGuiTabItemFlags dbFlags = m_openDbOnce ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;  // 起動オプションで1回だけ選ぶ
        m_openDbOnce = false;
        if (ImGui::BeginTabItem("DB", nullptr, dbFlags))  // VMのMySQLに貯めた記録のまとめ
        {
            DrawDb(summary);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

// 「詳しく」の一番上の1行: 動いているか・ポート・稼働時間・接続の数・通信量・拒否とLAN探索の件数
void ServerWindow::DrawHeader(const ServerSummary& summary, size_t peerCount)
{
    // 状態・ポート・稼働時間・通信量
    if (summary.running)
    {
        ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.50f, 1.0f), "● 待ち受け中");
    }
    else
    {
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1.0f), "● 停止中(ログを確認)");
    }
    ImGui::SameLine(0.0f, 24.0f);
    // --port で決まりのポート以外にした時は、本当のポートを出し、LAN探索には答えないことを出す
    if (m_monitor.GamePort() == GAME_PORT) ImGui::Text("ゲーム UDP %d ／ LAN探索 UDP %d", GAME_PORT, PORT);
    else ImGui::Text("ゲーム UDP %d ／ LAN探索なし", m_monitor.GamePort());
    ImGui::SameLine(0.0f, 24.0f);
    ImGui::Text("稼働 %s", FormatClock(summary.uptime).c_str());
    ImGui::SameLine(0.0f, 24.0f);
    ImGui::Text("接続 %zu人", peerCount);
    ImGui::SameLine(0.0f, 24.0f);
    ImGui::Text("受信 %s ／ 送信 %s (%.2f Mbps)", FormatRate(summary.inBytesPerSec).c_str(),
        FormatRate(summary.outBytesPerSec).c_str(), summary.outBytesPerSec * 8.0f / 1000000.0f);
    ImGui::SameLine(0.0f, 24.0f);
    ImGui::Text("合言葉違いで拒否 %llu件 ／ LAN探索 応答%llu・無視%llu",
        static_cast<unsigned long long>(summary.rejectedTotal),
        static_cast<unsigned long long>(summary.discoverAnswered),
        static_cast<unsigned long long>(summary.discoverRejected));
    ImGui::Separator();
}

// 接続している人の表(名前・陣営・ホストの印・住所・往復・ゆらぎ・ロス・件数・量)。行を押すとその人を選ぶ(m_selectedPeer)
void ServerWindow::DrawPeers(const std::vector<PeerStats>& peers)
{
    ImGui::TextUnformatted("接続している人");

    const PeerStats* host = FindHostPeer(peers);

    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY
        | ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("peerTable", 10, flags))
    {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("名前", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn("陣営", ImGuiTableColumnFlags_WidthStretch, 1.2f);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 34.0f * g_uiScale);
    ImGui::TableSetupColumn("IP:ポート", ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn("往復ms", ImGuiTableColumnFlags_WidthStretch, 0.8f);
    ImGui::TableSetupColumn("ゆらぎ", ImGuiTableColumnFlags_WidthStretch, 0.7f);
    ImGui::TableSetupColumn("ロス%", ImGuiTableColumnFlags_WidthStretch, 0.7f);
    ImGui::TableSetupColumn("件/秒", ImGuiTableColumnFlags_WidthStretch, 0.7f);
    ImGui::TableSetupColumn("受け取り", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("配った量", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableHeadersRow();

    for (const auto& p : peers)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const size_t rejectedIndex = static_cast<size_t>(PacketKind::Rejected);
        const std::string shown = (p.hasState && !p.nickname.empty()) ? p.nickname
            : (p.count[rejectedIndex] > 0 ? std::string("(合言葉違い)") : std::string("(状態待ち)"));
        const std::string name = shown + "##peer" + std::to_string(p.key);
        if (ImGui::Selectable(name.c_str(), m_selectedPeer == static_cast<int>(p.key),
            ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
        {
            m_selectedPeer = static_cast<int>(p.key);
        }
        ImGui::TableNextColumn();
        if (p.hasState)
        {
            ImGui::TextColored(TeamColor(p.team), "%s%s", TeamName(p.team), p.practicing ? "(練習)" : "");
        }
        ImGui::TableNextColumn();
        if (&p == host)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.3f, 1.0f), "[H]");
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(p.address.c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%u", p.rttMs);
        ImGui::TableNextColumn();
        ImGui::Text("%u", p.rttVarianceMs);
        ImGui::TableNextColumn();
        ImGui::Text("%.1f", p.lossPercent);
        ImGui::TableNextColumn();
        float perSec = 0.0f;  // 全部の種類を合わせた、1秒あたりの件数
        for (float c : p.countPerSec) perSec += c;
        ImGui::Text("%.0f", perSec);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(FormatRate(p.inBytesPerSec).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(FormatRate(p.outBytesPerSec).c_str());
    }
    ImGui::EndTable();
}

// 選んだ人の内訳: 往復(サーバーで測った値と本人が測った値)・回線が悪い原因・送っている種類ごとの量・直近60秒のグラフ
void ServerWindow::DrawPeerDetail(const std::vector<PeerStats>& peers)
{
    const PeerStats* p = nullptr;
    for (const auto& peer : peers)
    {
        if (static_cast<int>(peer.key) == m_selectedPeer) p = &peer;
    }
    if (p == nullptr)
    {
        ImGui::TextWrapped("左の一覧から人を選ぶと、その人が送っている情報の種類と量を表示する。");
        return;
    }

    ImGui::Text("%s  ", p->hasState ? p->nickname.c_str() : "(状態待ち)");
    ImGui::SameLine();
    ImGui::TextDisabled("%s  接続番号%u  ID %d", p->address.c_str(), p->key, p->playerId);
    ImGui::Text("サーバーまでの往復: サーバーで測った値 %u ms ／ 本人が測った値 %d ms ／ 本人の補間の遅れ %d ms", p->rttMs, p->reportedPingMs, p->interpDelayMs);
    if (p->netCause != 0)  // 本人の画面で分かった、回線が悪い原因
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.4f, 1.0f), "原因: %s", NetCauseLong(p->netCause, p->wifiSignal).c_str());
        ImGui::PopTextWrapPos();
    }

    if (ImGui::BeginTable("kinds", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("送っている情報", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("件/秒", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("量/秒", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("合計件数", ImGuiTableColumnFlags_WidthStretch, 0.9f);
        ImGui::TableSetupColumn("合計量", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableHeadersRow();
        for (size_t k = 0; k < static_cast<size_t>(PacketKind::Count); k++)
        {
            const PacketKind kind = static_cast<PacketKind>(k);
            if (p->count[k] == 0 && kind != PacketKind::State) continue;  // 一度も来ていない種類は出さない
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(KindColor(kind), "%s", PacketKindName(kind));
            ImGui::TableNextColumn();
            ImGui::Text("%.1f", p->countPerSec[k]);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(FormatRate(p->bytesPerSec[k]).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%llu", static_cast<unsigned long long>(p->count[k]));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(FormatBytes(p->bytes[k]).c_str());
        }
        ImGui::EndTable();
    }

    // 直近60秒の通信量のグラフ
    float maxValue = 1.0f;
    for (float v : p->inHistory) maxValue = std::max(maxValue, v);
    for (float v : p->outHistory) maxValue = std::max(maxValue, v);
    const float graphWidth = ImGui::GetContentRegionAvail().x;
    const std::string inLabel = "受け取り " + FormatRate(p->inBytesPerSec);
    const std::string outLabel = "配った量 " + FormatRate(p->outBytesPerSec);
    ImGui::PlotLines("##in", p->inHistory.data(), PeerStats::kHistory, 0, inLabel.c_str(), 0.0f, maxValue * 1.1f, ImVec2(graphWidth, 54.0f * g_uiScale));
    ImGui::PlotLines("##out", p->outHistory.data(), PeerStats::kHistory, 0, outLabel.c_str(), 0.0f, maxValue * 1.1f, ImVec2(graphWidth, 54.0f * g_uiScale));
    ImGui::TextDisabled("直近60秒");
}

// パケットの記録のタブの部品(DrawRecords から使う)。選んだ1件は引数で受け取るので、このファイルの中だけの関数にした
namespace
{
    // 左: 記録の一覧(新しい順)。行を選ぶと selectedSeq / selected を書き換える
    void DrawRecordList(const std::vector<PacketRecord>& records, const NameBook& names, uint64_t& selectedSeq, PacketRecord& selected)
    {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::BeginChild("recordList", ImVec2(avail.x * 0.60f, 0.0f), ImGuiChildFlags_Border);
        const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
        if (ImGui::BeginTable("records", 6, flags))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("時刻", ImGuiTableColumnFlags_WidthStretch, 0.9f);
            ImGui::TableSetupColumn("送った人", ImGuiTableColumnFlags_WidthStretch, 1.1f);
            ImGui::TableSetupColumn("種類", ImGuiTableColumnFlags_WidthStretch, 0.9f);
            ImGui::TableSetupColumn("大きさ", ImGuiTableColumnFlags_WidthStretch, 0.6f);
            ImGui::TableSetupColumn("配った", ImGuiTableColumnFlags_WidthStretch, 0.5f);
            ImGui::TableSetupColumn("内容", ImGuiTableColumnFlags_WidthStretch, 2.6f);
            ImGui::TableHeadersRow();

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(records.size()));
            while (clipper.Step())
            {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
                {
                    const PacketRecord& r = records[static_cast<size_t>(i)];
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    char timeLabel[48];
                    snprintf(timeLabel, sizeof(timeLabel), "%s.%03d##rec%llu", FormatClock(r.time).c_str(),
                        static_cast<int>(std::fmod(r.time, 1.0) * 1000.0), static_cast<unsigned long long>(r.seq));
                    if (ImGui::Selectable(timeLabel, selectedSeq == r.seq, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
                    {
                        selectedSeq = r.seq;
                        selected = r;
                    }
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(r.senderName);
                    ImGui::TableNextColumn();
                    ImGui::TextColored(KindColor(r.kind), "%s", PacketKindName(r.kind));
                    ImGui::TableNextColumn();
                    if (const int lost = LostCountOf(r); lost >= 0)
                    {
                        // ロスは大きさの代わりに届かなかった通数を出し、配っていないので配った人数は出さない
                        ImGui::Text("%d通", lost);
                        ImGui::TableNextColumn();
                        ImGui::TextDisabled("-");
                    }
                    else
                    {
                        ImGui::Text("%uB", r.size);
                        ImGui::TableNextColumn();
                        ImGui::Text("%d人", r.recipients);
                    }
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(Summarize(r, names).c_str());
                }
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();
    }

    // 右: 選んだ1件の中身(項目ごと・バイト列)
    void DrawRecordDetail(uint64_t selectedSeq, const PacketRecord& r, const NameBook& names)
    {
        ImGui::BeginChild("recordDetail", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border);
        if (selectedSeq == 0)
        {
            ImGui::TextWrapped("左の記録を選ぶと、パケットの中身を項目ごとに表示する。");
        }
        else
        {
            ImGui::TextColored(KindColor(r.kind), "%s", PacketKindName(r.kind));
            ImGui::SameLine();
            if (r.kind == PacketKind::Lost || r.kind == PacketKind::LostDown)
            {
                ImGui::TextDisabled(r.kind == PacketKind::Lost ? "%s → サーバー ／ 届かなかった" : "サーバー → %s ／ 届かなかった", r.senderName);
            }
            else
            {
                ImGui::TextDisabled("%s から ／ %uバイト ／ チャンネル%u(%s) ／ %d人に配った", r.senderName, r.size, r.channel,
                    r.channel == CHANNEL_STATE ? "取りこぼしてよい" : "確実に届ける", r.recipients);
            }
            DrawFields(r, names);
            if (ImGui::CollapsingHeader("バイト列(16進)"))
            {
                DrawHexDump(r);
            }
        }
        ImGui::EndChild();
    }
}

// 「パケットの記録」タブ: 上に絞り込み(送った人・種類)と一時停止、下の左に記録の一覧(新しい順に1500件まで)、右に選んだ1件の中身
void ServerWindow::DrawRecords(const std::vector<PeerStats>& peers)
{
    const NameBook names(peers, m_monitor.GetKnownNames());

    // --- 絞り込み ---
    ImGui::SetNextItemWidth(220.0f * g_uiScale);
    const std::string current = (m_recordPeerFilter < 0) ? std::string("全員") : names.Peer(static_cast<uint32_t>(m_recordPeerFilter));
    if (ImGui::BeginCombo("送った人", current.c_str()))
    {
        if (ImGui::Selectable("全員", m_recordPeerFilter < 0)) m_recordPeerFilter = -1;
        for (const auto& p : peers)
        {
            const std::string label = names.Peer(p.key) + "##filter" + std::to_string(p.key);
            if (ImGui::Selectable(label.c_str(), m_recordPeerFilter == static_cast<int>(p.key))) m_recordPeerFilter = static_cast<int>(p.key);
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine(0.0f, 20.0f);
    for (size_t k = 0; k < static_cast<size_t>(PacketKind::Count); k++)
    {
        const PacketKind kind = static_cast<PacketKind>(k);
        bool on = (m_recordKindMask & (1u << k)) != 0;
        ImGui::PushStyleColor(ImGuiCol_Text, KindColor(kind));
        const std::string label = std::string(PacketKindName(kind)) + "##kind" + std::to_string(k);
        if (ImGui::Checkbox(label.c_str(), &on))
        {
            if (on) m_recordKindMask |= (1u << k);
            else m_recordKindMask &= ~(1u << k);
            // 毎フレームの状態やping/pongのように量が多い種類は、表示する時だけ記録する(合図が押し流されないように)
            m_monitor.SetRecordMask(m_recordKindMask);
        }
        ImGui::PopStyleColor();
        ImGui::SameLine();
    }
    ImGui::SameLine(0.0f, 20.0f);
    if (ImGui::Button(m_paused ? "記録を再開" : "記録を一時停止"))
    {
        m_paused = !m_paused;
        m_monitor.SetPaused(m_paused);
    }

    // --- 左: 記録の一覧(新しい順) / 右: 選んだ1件の中身 ---
    const std::vector<PacketRecord> records = m_monitor.GetRecords(m_recordPeerFilter, m_recordKindMask, 1500);
    DrawRecordList(records, names, m_selectedRecordSeq, m_selectedRecord);
    ImGui::SameLine();
    DrawRecordDetail(m_selectedRecordSeq, m_selectedRecord, names);
}

// ロスのタブの部品(DrawLosses から使う)。選んだ1件は引数で受け取るので、このファイルの中だけの関数にした
namespace
{
    constexpr ImGuiTableFlags kLossTableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;  // ロスのタブの表の形

    // all のうち part が占める割合(%。all が0なら0)
    double LossPercent(uint64_t part, uint64_t all) { return all > 0 ? 100.0 * static_cast<double>(part) / static_cast<double>(all) : 0.0; }

    // 上段の左: 人ごとの向き別のロス率(サーバーへ=状態の通し番号の飛び、サーバーから=まとめの通し番号の飛び)
    void DrawLossByPeerTable(const std::vector<PeerStats>& peers, const NameBook& names, float topHeight)
    {
        constexpr size_t kUp = static_cast<size_t>(PacketKind::Lost);        // サーバーへのロスの種類の番号
        constexpr size_t kDown = static_cast<size_t>(PacketKind::LostDown);  // サーバーからのロスの種類の番号
        constexpr size_t kState = static_cast<size_t>(PacketKind::State);    // 状態の種類の番号
        ImGui::BeginChild("lossPeers", ImVec2(ImGui::GetContentRegionAvail().x * 0.58f, topHeight), ImGuiChildFlags_Border);
        if (ImGui::BeginTable("lossByPeer", 6, kLossTableFlags))
        {
            ImGui::TableSetupColumn("名前", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("サーバーへ 届かず/全体", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn("ロス率", ImGuiTableColumnFlags_WidthStretch, 0.7f);
            ImGui::TableSetupColumn("サーバーから 届かず/全体", ImGuiTableColumnFlags_WidthStretch, 1.4f);
            ImGui::TableSetupColumn("ロス率", ImGuiTableColumnFlags_WidthStretch, 0.7f);
            ImGui::TableSetupColumn("ENetのロス%", ImGuiTableColumnFlags_WidthStretch, 0.8f);
            ImGui::TableHeadersRow();
            auto rateCell = [](double rate, PacketKind kind)
                {
                    // 1%以上はその向きの色で目立たせる
                    if (rate >= 1.0) ImGui::TextColored(KindColor(kind), "%.2f %%", rate);
                    else ImGui::Text("%.2f %%", rate);
                };
            for (const auto& p : peers)
            {
                if (!p.hasState) continue;  // 見る人など、状態を送らない接続は出さない
                const uint64_t upLost = p.count[kUp];                  // サーバーへ届かなかった通数
                const uint64_t upAll = p.count[kState] + upLost;       // サーバーへ送られた通数
                const uint64_t downLost = p.count[kDown];              // サーバーから届かなかった通数
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextColored(TeamColor(p.team), "%s", p.nickname.empty() ? names.Peer(p.key).c_str() : p.nickname.c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%llu / %llu", static_cast<unsigned long long>(upLost), static_cast<unsigned long long>(upAll));
                ImGui::TableNextColumn();
                rateCell(LossPercent(upLost, upAll), PacketKind::Lost);
                ImGui::TableNextColumn();
                if (p.bundlesSent == 0)
                {
                    ImGui::TextDisabled("古いバージョン(数えられない)");
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("-");
                }
                else
                {
                    ImGui::Text("%llu / %llu", static_cast<unsigned long long>(downLost), static_cast<unsigned long long>(p.bundlesSent));
                    ImGui::TableNextColumn();
                    rateCell(LossPercent(downLost, p.bundlesSent), PacketKind::LostDown);
                }
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%.1f %%", p.lossPercent);
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("どちらの向きも通し番号の飛びで数えた実際の値。ENetのロス%%は確実に届ける物だけで数えた値");
        ImGui::EndChild();
    }

    // 上段の右: 直近60秒に届かなかった通数(1秒ごと、向きごとに色を分けて並べる)
    void DrawLossGraph(const std::vector<PacketRecord>& records, double uptime, float topHeight)
    {
        ImGui::BeginChild("lossGraph", ImVec2(0.0f, topHeight), ImGuiChildFlags_Border);
        constexpr int kSeconds = 60;                  // グラフに出す秒数
        std::array<int, kSeconds> up{}, down{};       // 1秒ごとの届かなかった通数(左が古い)
        int upSum = 0, downSum = 0;                   // 60秒の合計
        for (const auto& r : records)
        {
            const double ago = uptime - r.time;  // 何秒前か
            const int lost = LostCountOf(r);
            if (ago < 0.0 || ago >= kSeconds || lost < 0) continue;
            const size_t slot = static_cast<size_t>(kSeconds - 1 - static_cast<int>(ago));
            if (r.kind == PacketKind::Lost) { up[slot] += lost; upSum += lost; }
            else { down[slot] += lost; downSum += lost; }
        }
        ImGui::TextColored(KindColor(PacketKind::Lost), "■ サーバーへ %d通", upSum);
        ImGui::SameLine(0.0f, 16.0f);
        ImGui::TextColored(KindColor(PacketKind::LostDown), "■ サーバーから %d通", downSum);
        ImGui::SameLine(0.0f, 16.0f);
        ImGui::TextDisabled("(直近60秒)");

        const ImVec2 origin = ImGui::GetCursorScreenPos();         // グラフの左上
        const ImVec2 size = ImGui::GetContentRegionAvail();        // グラフの大きさ
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), IM_COL32(20, 28, 48, 255));
        int peak = 5;  // 縦の目盛り(少なくとも5通)
        for (int i = 0; i < kSeconds; i++) peak = std::max(peak, std::max(up[static_cast<size_t>(i)], down[static_cast<size_t>(i)]));
        const float slotWidth = size.x / kSeconds;                 // 1秒分の幅
        const float barWidth = std::max(1.0f, slotWidth * 0.45f);  // 向き1本分の幅
        const ImU32 upColor = ImGui::GetColorU32(KindColor(PacketKind::Lost));
        const ImU32 downColor = ImGui::GetColorU32(KindColor(PacketKind::LostDown));
        for (int i = 0; i < kSeconds; i++)
        {
            const float x = origin.x + slotWidth * static_cast<float>(i);
            const float bottom = origin.y + size.y;
            const float hUp = size.y * static_cast<float>(up[static_cast<size_t>(i)]) / static_cast<float>(peak);
            const float hDown = size.y * static_cast<float>(down[static_cast<size_t>(i)]) / static_cast<float>(peak);
            if (hUp > 0.0f) draw->AddRectFilled(ImVec2(x, bottom - hUp), ImVec2(x + barWidth, bottom), upColor);
            if (hDown > 0.0f) draw->AddRectFilled(ImVec2(x + barWidth, bottom - hDown), ImVec2(x + barWidth * 2.0f, bottom), downColor);
        }
        char peakLabel[32];
        snprintf(peakLabel, sizeof(peakLabel), "%d通/秒", peak);
        draw->AddText(ImVec2(origin.x + 4.0f, origin.y + 2.0f), ImGui::GetColorU32(ImGuiCol_TextDisabled), peakLabel);
        ImGui::Dummy(size);
        ImGui::EndChild();
    }

    // 下段の左: ロスの一覧。行を選ぶと selectedSeq / selected を書き換える
    void DrawLossList(const std::vector<PacketRecord>& records, const NameBook& names, uint64_t& selectedSeq, PacketRecord& selected)
    {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::BeginChild("lossList", ImVec2(avail.x * 0.55f, 0.0f), ImGuiChildFlags_Border);
        if (records.empty())
        {
            ImGui::TextWrapped("まだ届かなかったパケットはありません。状態とまとめに付けた通し番号が飛ぶと、ここに出ます。");
        }
        else if (ImGui::BeginTable("lossRecords", 5, kLossTableFlags | ImGuiTableFlags_ScrollY))
        {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("時刻", ImGuiTableColumnFlags_WidthStretch, 0.9f);
            ImGui::TableSetupColumn("向き", ImGuiTableColumnFlags_WidthStretch, 1.1f);
            ImGui::TableSetupColumn("人", ImGuiTableColumnFlags_WidthStretch, 0.7f);
            ImGui::TableSetupColumn("通数", ImGuiTableColumnFlags_WidthStretch, 0.4f);
            ImGui::TableSetupColumn("内容", ImGuiTableColumnFlags_WidthStretch, 3.0f);
            ImGui::TableHeadersRow();
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(records.size()));
            while (clipper.Step())
            {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
                {
                    const PacketRecord& r = records[static_cast<size_t>(i)];
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    char timeLabel[48];
                    snprintf(timeLabel, sizeof(timeLabel), "%s.%03d##loss%llu", FormatClock(r.time).c_str(),
                        static_cast<int>(std::fmod(r.time, 1.0) * 1000.0), static_cast<unsigned long long>(r.seq));
                    if (ImGui::Selectable(timeLabel, selectedSeq == r.seq, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap))
                    {
                        selectedSeq = r.seq;
                        selected = r;
                    }
                    ImGui::TableNextColumn();
                    ImGui::TextColored(KindColor(r.kind), "%s", PacketKindName(r.kind));
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(r.senderName);
                    ImGui::TableNextColumn();
                    ImGui::Text("%d", LostCountOf(r));
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(Summarize(r, names).c_str());
                }
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();
    }

    // 下段の右: 選んだ1件の中身
    void DrawLossDetail(uint64_t selectedSeq, const PacketRecord& selected, const NameBook& names)
    {
        ImGui::BeginChild("lossDetail", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border);
        if (selectedSeq == 0)
        {
            ImGui::TextWrapped("左の一覧を選ぶと、届かなかったパケットの中身を表示する。"
                "サーバーへの向きは前後に届いた中身を、サーバーからの向きはサーバーに残した控えの中身を出す。");
        }
        else
        {
            ImGui::TextColored(KindColor(selected.kind), "%s", PacketKindName(selected.kind));
            ImGui::SameLine();
            ImGui::TextDisabled(selected.kind == PacketKind::Lost ? "%s → サーバー" : "サーバー → %s", selected.senderName);
            DrawFields(selected, names);
        }
        ImGui::EndChild();
    }
}

// 「ロス」タブ: 届かなかった状態・まとめだけを見る。上段に人ごとのロス率と直近60秒のグラフ、下段に一覧と選んだ1件の中身
void ServerWindow::DrawLosses(const ServerSummary& summary, const std::vector<PeerStats>& peers)
{
    const NameBook names(peers, m_monitor.GetKnownNames());

    // ロスの記録だけを取る(新しい順。両方の向き)
    const uint32_t lossMask = (1u << static_cast<uint32_t>(PacketKind::Lost)) | (1u << static_cast<uint32_t>(PacketKind::LostDown));
    const std::vector<PacketRecord> records = m_monitor.GetRecords(-1, lossMask, 1500);

    // 上段: 人ごとのロス率(左)と、直近60秒のグラフ(右)
    const float topHeight = 150.0f * g_uiScale;  // 上段の高さ
    DrawLossByPeerTable(peers, names, topHeight);
    ImGui::SameLine();
    DrawLossGraph(records, summary.uptime, topHeight);

    // 下段: ロスの一覧(左)と、選んだ1件の中身(右)
    DrawLossList(records, names, m_selectedLossSeq, m_selectedLoss);
    ImGui::SameLine();
    DrawLossDetail(m_selectedLossSeq, m_selectedLoss, names);
}

// 「ログ」タブ: ServerMonitor に残っているログの行を、古い順に全部出す
void ServerWindow::DrawLog()
{
    const std::vector<std::string> lines = m_monitor.GetLogLines();
    ImGui::BeginChild("logLines", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Border);
    for (const auto& line : lines)
    {
        ImGui::TextUnformatted(line.c_str());
    }
    // 一番下を見ている間は、新しい行が来たら追いかける
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f)
    {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
}

// 「メモリ」タブ: サーバーのプロセスが使っている量・一番多かった時・マシンの空き・直近60秒のグラフ・入れ物ごとの内訳
void ServerWindow::DrawMemory(const ServerSummary& summary)
{
    constexpr double kMB = 1024.0 * 1024.0;  // バイト→MB
    auto mb = [&](uint64_t bytes) { return static_cast<double>(bytes) / kMB; };
    if (summary.memUsed == 0)
    {
        ImGui::TextDisabled("メモリはまだ測れていません(1秒ごとに測ります。古いバージョンのサーバーを見ている時は出ません)");
        return;
    }

    // --- 上段: 大きな数字 ---
    const double machinePct = summary.memMachineTotal > 0 ? 100.0 * static_cast<double>(summary.memMachineTotal - summary.memMachineAvail) / static_cast<double>(summary.memMachineTotal) : 0.0;
    ImGui::Text("使っている量 %.1f MB", mb(summary.memUsed));
    ImGui::SameLine(0.0f, 24.0f * g_uiScale);
    ImGui::Text("一番多かった時 %.1f MB", mb(summary.memPeak));
    ImGui::SameLine(0.0f, 24.0f * g_uiScale);
    ImGui::Text("このサーバーだけの分 %.1f MB", mb(summary.memPrivate));
    ImGui::TextColored(machinePct >= 85.0 ? Rgb(240, 120, 90) : Rgb(150, 170, 190), "マシン全体 %.0f MB のうち、空き %.0f MB(使用 %.0f%%)",
        mb(summary.memMachineTotal), mb(summary.memMachineAvail), machinePct);
    ImGui::TextDisabled("使っている量 = 実際のメモリに載っている量(Windowsはワーキングセット、LinuxはVmRSS)。"
                        "このサーバーだけの分 = 共有のライブラリを除いて、このプロセスが確保した量");

    // --- 中段: 直近60秒のグラフ ---
    float maxValue = 1.0f;
    for (float v : summary.memHistory) maxValue = std::max(maxValue, v);
    char overlay[48];
    snprintf(overlay, sizeof(overlay), "使っている量(MB) 今 %.1f", mb(summary.memUsed));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Rgb(32, 50, 74));
    ImGui::PlotLines("##mem", summary.memHistory.data(), PeerStats::kHistory, 0, overlay, 0.0f, maxValue * 1.2f,
        ImVec2(ImGui::GetContentRegionAvail().x, 70.0f * g_uiScale));
    ImGui::PopStyleColor();

    // --- 下段: 入れ物ごとの内訳(管理の係が持っている物。大きい順) ---
    ImGui::Spacing();
    ImGui::TextDisabled("内訳(このサーバーが自分で持っている入れ物。大きい順)");
    std::vector<std::pair<std::string, uint64_t>> parts = summary.memParts;
    std::sort(parts.begin(), parts.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    uint64_t known = 0;  // 内訳で分かっている合計
    for (const auto& p : parts) known += p.second;
    const ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("memParts", 3, tableFlags))
    {
        ImGui::TableSetupColumn("入れ物", ImGuiTableColumnFlags_WidthStretch, 2.4f);
        ImGui::TableSetupColumn("大きさ", ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn("使っている量のうち", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableHeadersRow();
        auto row = [&](const std::string& name, uint64_t bytes, bool muted)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (muted) ImGui::TextDisabled("%s", name.c_str()); else ImGui::TextUnformatted(name.c_str());
                ImGui::TableNextColumn();
                if (bytes >= 1024ull * 1024ull) ImGui::Text("%.2f MB", mb(bytes));
                else ImGui::Text("%.1f KB", static_cast<double>(bytes) / 1024.0);
                ImGui::TableNextColumn();
                const float ratio = summary.memUsed > 0 ? static_cast<float>(static_cast<double>(bytes) / static_cast<double>(summary.memUsed)) : 0.0f;
                char pct[16];
                snprintf(pct, sizeof(pct), "%.1f%%", ratio * 100.0f);
                ImGui::ProgressBar(std::clamp(ratio, 0.0f, 1.0f), ImVec2(-1.0f, 0.0f), pct);
            };
        for (const auto& p : parts) row(p.first, p.second, false);
        const uint64_t rest = (summary.memUsed > known) ? summary.memUsed - known : 0;
        row("その他(ENet・審判・プログラム本体・ライブラリなど)", rest, true);
        ImGui::EndTable();
    }
    ImGui::TextDisabled("パケットの記録は、起動時に件数分をまとめて確保しています。件数(kMaxRecords)や1件の大きさを減らすと、その分を詰められます");
}

// 「DB」タブの「ブラウザで見る」を押した時に呼ぶ。show_db_web.ps1 を探して PowerShell で動かし、結果の知らせを m_dbBrowserMessage に入れる
void ServerWindow::OpenDbInBrowser(const std::string& watchTarget)
{
    namespace fs = std::filesystem;
    // スクリプトを探す。exeのフォルダから5つ上までの各フォルダで、直下(配布フォルダ)・azure\・party_gun_shiled_server\azure\(作業中のフォルダ)を見る
    fs::path script;  // 見つかった show_db_web.ps1
    fs::path dir = ExeDirectory();
    for (int up = 0; up < 6 && script.empty(); up++)
    {
        for (const fs::path& candidate : { dir / "show_db_web.ps1", dir / "azure" / "show_db_web.ps1",
                                           dir / "party_gun_shiled_server" / "azure" / "show_db_web.ps1" })
        {
            std::error_code ec;
            if (fs::exists(candidate, ec)) { script = candidate; break; }
        }
        if (!dir.has_parent_path() || dir.parent_path() == dir) break;
        dir = dir.parent_path();
    }
    if (script.empty())
    {
        m_dbBrowserMessage = "show_db_web.ps1 が見つかりません(party_gun_shiled_server\\azure に置いてあります)";
        m_dbBrowserFailed = true;
        return;
    }

    // 見ているサーバーのアドレス(「アドレス:ポート」のポートはスクリプトが外す)。英数字と . - : だけの時に渡す(コマンドの行に余計な物が混ざらないように)
    std::wstring hostArg;  // スクリプトに渡す -HostName の部分
    if (!watchTarget.empty() && watchTarget.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-:") == std::string::npos)
    {
        hostArg = L" -HostName " + std::wstring(watchTarget.begin(), watchTarget.end());
    }
    // PowerShellの窓を開いて動かす(取り出している様子と、失敗した時の理由がその窓に出る)
    const std::wstring params = L"-NoProfile -ExecutionPolicy Bypass -File \"" + script.wstring() + L"\"" + hostArg;
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", L"powershell.exe", params.c_str(), script.parent_path().c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32)
    {
        m_dbBrowserMessage = "PowerShellを動かせませんでした";
        m_dbBrowserFailed = true;
        return;
    }
    m_dbBrowserMessage = "VMから取り出しています。数秒でブラウザが開きます(だめな時は、開いた窓に理由が出ます)";
    m_dbBrowserFailed = false;
}

// DBのタブの部品(DrawDb から使う)。どれも渡した DbStats だけで描くので、このファイルの中だけの関数にした
namespace
{
    constexpr ImGuiTableFlags kDbTableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;  // DBのタブの表の形

    // 上段: 大きな数字(遊んだ人・入室・試合)
    void DrawDbBigNumbers(const DbStats& db)
    {
        const float u = g_uiScale;  // 画面の倍率
        auto bigNumber = [&](const char* label, int value)
            {
                ImGui::BeginGroup();
                ImGui::TextDisabled("%s", label);
                ImGui::SetWindowFontScale(1.8f);
                ImGui::Text("%d", value);
                ImGui::SetWindowFontScale(1.0f);
                ImGui::EndGroup();
                ImGui::SameLine(0.0f, 40.0f * u);
            };
        bigNumber("遊んだ人", db.players);
        bigNumber("入室の回数", db.sessions);
        bigNumber("決着した試合", db.matches);
        ImGui::NewLine();
    }

    // 陣営ごとの勝ちの割合(銃の陣営の色と盾の陣営の色の帯)と、終わり方の数
    void DrawDbWinBar(const DbStats& db)
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float u = g_uiScale;  // 画面の倍率
        const int decided = db.gunWins + db.shieldWins;  // 勝ち負けの付いた試合
        if (decided > 0)
        {
            const float gunRatio = static_cast<float>(db.gunWins) / static_cast<float>(decided);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x, h = 26.0f * u;  // 帯の大きさ
            const float split = p.x + w * gunRatio;                         // 銃の陣営と盾の陣営の境目
            draw->AddRectFilled(p, ImVec2(split, p.y + h), ImGui::GetColorU32(TeamColor(0)), 6.0f * u, ImDrawFlags_RoundCornersLeft);
            draw->AddRectFilled(ImVec2(split, p.y), ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(TeamColor(1)), 6.0f * u, ImDrawFlags_RoundCornersRight);
            char left[64], right[64];
            snprintf(left, sizeof(left), " 銃の陣営の勝ち %d (%.0f%%)", db.gunWins, gunRatio * 100.0f);
            snprintf(right, sizeof(right), "盾の陣営の勝ち %d (%.0f%%) ", db.shieldWins, (1.0f - gunRatio) * 100.0f);
            const float textY = p.y + (h - ImGui::GetTextLineHeight()) * 0.5f;  // 文字を帯の縦の真ん中に
            draw->AddText(ImVec2(p.x + 6.0f * u, textY), IM_COL32(20, 24, 32, 255), left);
            draw->AddText(ImVec2(p.x + w - ImGui::CalcTextSize(right).x - 6.0f * u, textY), IM_COL32(20, 24, 32, 255), right);
            ImGui::Dummy(ImVec2(w, h));
        }
        ImGui::Text("終わり方: 拠点制圧 %d 試合 / 時間切れ %d 試合", db.captureEnds, db.timeoutEnds);
    }

    // 日ごとの試合の数(直近14日の棒グラフ。棒の上に数、下に日付)
    void DrawDbPerDay(const DbStats& db)
    {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float u = g_uiScale;  // 画面の倍率
        ImGui::Spacing();
        ImGui::TextDisabled("日ごとの試合の数(直近14日・日本時間)");
        if (!db.perDay.empty())
        {
            int maxCount = 1;
            for (const auto& d : db.perDay) maxCount = std::max(maxCount, d.second);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            const float lineH = ImGui::GetTextLineHeight();
            const float chartH = 90.0f * u;                                   // 棒の一番高い所までの高さ
            const float totalH = chartH + lineH * 2.0f + 6.0f * u;            // 上の数・下の日付の分も足した高さ
            draw->AddRectFilled(p, ImVec2(p.x + w, p.y + totalH), ImGui::GetColorU32(Rgb(32, 50, 74)), 4.0f * u);
            const float slot = w / static_cast<float>(db.perDay.size());      // 1日分の幅
            const float baseY = p.y + lineH + chartH;                         // 棒の根元
            draw->AddLine(ImVec2(p.x, baseY), ImVec2(p.x + w, baseY), ImGui::GetColorU32(Rgb(90, 110, 140)));
            for (size_t i = 0; i < db.perDay.size(); i++)
            {
                const float cx = p.x + slot * (static_cast<float>(i) + 0.5f);  // 棒の真ん中
                const int count = db.perDay[i].second;
                const bool today = (i + 1 == db.perDay.size());                 // 一番右が今日
                if (count > 0)
                {
                    const float barH = chartH * static_cast<float>(count) / static_cast<float>(maxCount);
                    draw->AddRectFilled(ImVec2(cx - slot * 0.32f, baseY - barH), ImVec2(cx + slot * 0.32f, baseY),
                        ImGui::GetColorU32(today ? kHostColor : TeamColor(1)), 3.0f * u, ImDrawFlags_RoundCornersTop);
                    const std::string n = std::to_string(count);
                    draw->AddText(ImVec2(cx - ImGui::CalcTextSize(n.c_str()).x * 0.5f, baseY - barH - lineH), IM_COL32(236, 238, 242, 255), n.c_str());
                }
                // 日付は狭いと重なるので、幅が足りない時は1日おきに出す(今日は必ず出す)
                const ImVec2 labelSize = ImGui::CalcTextSize(db.perDay[i].first.c_str());
                if (today || slot >= labelSize.x + 4.0f * u || (db.perDay.size() - 1 - i) % 2 == 0)
                {
                    draw->AddText(ImVec2(cx - labelSize.x * 0.5f, baseY + 3.0f * u),
                        ImGui::GetColorU32(today ? kHostColor : kMutedColor), db.perDay[i].first.c_str());
                }
            }
            ImGui::Dummy(ImVec2(w, totalH));
        }
    }

    // ランキング(名前ごと。撃破の多い順)
    void DrawDbRanking(const DbStats& db)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("ランキング(撃破の多い順・同じならパリィの多い順。上位10人)");
        if (ImGui::BeginTable("dbRank", 8, kDbTableFlags))
        {
            ImGui::TableSetupColumn("順位", ImGuiTableColumnFlags_WidthStretch, 0.4f);
            ImGui::TableSetupColumn("名前", ImGuiTableColumnFlags_WidthStretch, 1.6f);
            ImGui::TableSetupColumn("試合", ImGuiTableColumnFlags_WidthStretch, 0.5f);
            ImGui::TableSetupColumn("勝ち", ImGuiTableColumnFlags_WidthStretch, 0.5f);
            ImGui::TableSetupColumn("勝率", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("撃破", ImGuiTableColumnFlags_WidthStretch, 0.5f);
            ImGui::TableSetupColumn("パリィ", ImGuiTableColumnFlags_WidthStretch, 0.5f);
            ImGui::TableSetupColumn("やられた", ImGuiTableColumnFlags_WidthStretch, 0.6f);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < db.ranking.size(); i++)
            {
                const DbStats::Rank& r = db.ranking[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (i < 3) ImGui::TextColored(kHostColor, "%d", static_cast<int>(i + 1)); else ImGui::Text("%d", static_cast<int>(i + 1));  // 3位までは金色
                ImGui::TableNextColumn(); ImGui::TextUnformatted(r.name.c_str());
                ImGui::TableNextColumn(); ImGui::Text("%d", r.matches);
                ImGui::TableNextColumn(); ImGui::Text("%d", r.wins);
                ImGui::TableNextColumn();
                const float rate = r.matches > 0 ? static_cast<float>(r.wins) / static_cast<float>(r.matches) : 0.0f;  // 勝率
                char pct[16];
                snprintf(pct, sizeof(pct), "%.0f%%", rate * 100.0f);
                ImGui::ProgressBar(rate, ImVec2(-1.0f, 0.0f), pct);
                ImGui::TableNextColumn(); ImGui::Text("%d", r.kills);
                ImGui::TableNextColumn(); ImGui::Text("%d", r.parries);
                ImGui::TableNextColumn(); ImGui::Text("%d", r.deaths);
            }
            ImGui::EndTable();
        }
    }

    // 最近の試合
    void DrawDbRecentMatches(const DbStats& db)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("最近の試合(新しい順に10件・日本時間)");
        if (ImGui::BeginTable("dbMatches", 5, kDbTableFlags))
        {
            ImGui::TableSetupColumn("終わった時刻", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("勝ち", ImGuiTableColumnFlags_WidthStretch, 0.8f);
            ImGui::TableSetupColumn("終わり方", ImGuiTableColumnFlags_WidthStretch, 0.9f);
            ImGui::TableSetupColumn("時間", ImGuiTableColumnFlags_WidthStretch, 0.7f);
            ImGui::TableSetupColumn("人数(銃 対 盾)", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableHeadersRow();
            for (const DbStats::Match& m : db.recentMatches)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(m.ended.c_str());
                ImGui::TableNextColumn();
                const bool gunWin = (m.winner == "gun");  // 銃の陣営の勝ちか
                ImGui::TextColored(TeamColor(gunWin ? 0 : 1), "%s", gunWin ? "銃の陣営" : "盾の陣営");
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(m.reason == "capture" ? "拠点制圧" : m.reason == "timeout" ? "時間切れ" : m.reason.c_str());
                ImGui::TableNextColumn(); ImGui::Text("%d分%02d秒", m.sec / 60, m.sec % 60);
                ImGui::TableNextColumn(); ImGui::Text("%d 対 %d", m.gun, m.shield);
            }
            ImGui::EndTable();
        }
    }

    // 最近の入室(誰が・いつ・どこから)
    void DrawDbRecentSessions(const DbStats& db)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("最近の入室(新しい順に15件・日本時間。出た時刻が「いる」の人は、今も入っている)");
        if (ImGui::BeginTable("dbSessions", 7, kDbTableFlags))
        {
            ImGui::TableSetupColumn("名前", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("入った", ImGuiTableColumnFlags_WidthStretch, 1.0f);
            ImGui::TableSetupColumn("出た", ImGuiTableColumnFlags_WidthStretch, 0.6f);
            ImGui::TableSetupColumn("家や学校の中のアドレス", ImGuiTableColumnFlags_WidthStretch, 1.3f);
            ImGui::TableSetupColumn("インターネット側", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableSetupColumn("回線", ImGuiTableColumnFlags_WidthStretch, 0.6f);
            ImGui::TableSetupColumn("ping平均", ImGuiTableColumnFlags_WidthStretch, 0.6f);
            ImGui::TableHeadersRow();
            for (const DbStats::Session& s : db.recentSessions)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(s.name.c_str());
                ImGui::TableNextColumn(); ImGui::TextUnformatted(s.joined.c_str());
                ImGui::TableNextColumn();
                if (s.left.empty()) ImGui::TextColored(kGoodColor, "いる"); else ImGui::TextUnformatted(s.left.c_str());
                ImGui::TableNextColumn(); ImGui::TextUnformatted(s.privateIp.empty() ? "-" : s.privateIp.c_str());
                ImGui::TableNextColumn(); ImGui::TextUnformatted(s.globalIp.empty() ? "-" : s.globalIp.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(s.net == "wired" ? "有線" : s.net == "wifi" ? "Wi-Fi" : "不明");
                ImGui::TableNextColumn();
                if (s.ping >= 0) ImGui::Text("%dms", s.ping); else ImGui::TextDisabled("-");
            }
            ImGui::EndTable();
        }
    }
}

// 「DB」タブ: VMのMySQLに貯めた記録のまとめ(ServerSummary::db)を出す。まとめはAzureのサーバーが作り、
// 手元のサーバーは RemoteWatcher で取ってくる(--watch で見ている時も、手元でサーバーを動かしている時も)
void ServerWindow::DrawDb(const ServerSummary& summary)
{
    const DbStats& db = summary.db;

    // --- 一番上: 全部の記録をブラウザで見る。ここはまとめだけなので、1行ずつ見たい時に使う ---
    if (ImGui::Button("ブラウザで全部の記録を見る"))
    {
        OpenDbInBrowser(summary.watchTarget);
    }
    ImGui::SameLine(0.0f, 12.0f * g_uiScale);
    if (!m_dbBrowserMessage.empty())
    {
        ImGui::TextColored(m_dbBrowserFailed ? kBadColor : kMutedColor, "%s", m_dbBrowserMessage.c_str());
    }
    else
    {
        ImGui::TextDisabled("入室記録・遊んだ人・試合・試合の成績を、並べ替えや絞り込みのできる表で開きます(SSHの鍵がいります)");
    }
    ImGui::Separator();

    if (!db.available)
    {
        // まとめが届いていない時(鍵 watch_key.txt が無い・Azureにつながらない・古いバージョンのサーバー)。
        // 手元(Windows 用)のサーバーは自分ではMySQLを使わず、Azureから取ってきたまとめだけを出す
        ImGui::TextDisabled("DBのまとめはまだありません");
        ImGui::TextDisabled("・AzureのVMのサーバーを見ている時(--watch)だけ出ます。手元のWindows用のサーバーはMySQLを使いません");
        ImGui::TextDisabled("・古いバージョンのサーバーを見ている時も出ません");
        if (!db.error.empty()) ImGui::TextColored(kBadColor, "理由: %s", db.error.c_str());
        return;
    }

    // 上から: 大きな数字 → 陣営ごとの勝ち → 日ごとの試合の数 → ランキング → 最近の試合 → 最近の入室
    ImGui::TextColored(kMutedColor, "VMのMySQL(partygun)のまとめ  %s 時点(15秒ごと・試合が終わるたびに作り直す)", db.updatedAt.c_str());
    DrawDbBigNumbers(db);
    DrawDbWinBar(db);
    DrawDbPerDay(db);
    DrawDbRanking(db);
    DrawDbRecentMatches(db);
    DrawDbRecentSessions(db);
    ImGui::TextDisabled("Azure SQLから移した昔の試合は、PCの番号と一番のふっとび%%が記録されていません");
}

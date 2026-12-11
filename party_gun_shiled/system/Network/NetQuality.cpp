// 回線の見立て(NetQuality)の中身。悪い状態に入る・戻る判定、原因の見立て、Wi-Fiの電波の調べ方、画面に出す文
#include <WinSock2.h>  // 下の ws2ipdef.h・iphlpapi.h より先に読む決まり(Windows.h の古い winsock.h とぶつからないように)
#include "NetQuality.h"
#include <ws2ipdef.h>  // iphlpapiの口の情報(MIB_IF_ROW2)は、これを先に読まないと使えない
#include <iphlpapi.h>  // GetBestInterface・GetIfEntry2(サーバーへの通り道の種類)
#include <netioapi.h>
#include <wlanapi.h>   // Wi-Fiの電波の強さ
#include <algorithm>
#include <cstdio>
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "wlanapi.lib")

namespace
{
    constexpr float kBusyFrameMs = 50.0f;     // 1フレームがこれより長ければ「このPCが重い」(20fps未満)
    constexpr float kJitterRttMs = 25.0f;     // ENetの往復の揺れがこれ以上なら「揺れが大きい」
    constexpr float kJitterArrivalMs = 15.0f; // 状態の届く間隔の揺れがこれ以上なら「揺れが大きい」
    constexpr float kLossPercent = 2.0f;      // ロスがこれ以上なら「失われている」
    constexpr int   kWeakWifiSignal = 60;     // Wi-Fiの電波がこれ未満なら「弱い」
}

// 1フレームの長さ(ミリ秒)を受け取り、今の1秒の中の一番長い値を覚える
void NetQuality::OnFrame(float frameMs)
{
    m_frameMsMax = std::max(m_frameMsMax, frameMs);
}

void NetQuality::Update(const Input& in, double now)
{
    m_last = in;
    m_lastFrameMsMax = m_frameMsMax;
    m_frameMsMax = 0.0f;

    // Wi-Fiかどうかと電波は5秒ごとに調べる(Windowsに聞くので、毎秒は聞かない)
    if (now >= m_nextWifiQueryAt)
    {
        QueryWifi(in.serverHost);
        m_nextWifiQueryAt = now + 5.0;
    }

    if (!in.connected)
    {
        m_bad = false;
        m_cause = NetCause::None;
        return;
    }

    // 悪い状態に入る: 往復が150ms以上、またはロスが5%以上(kLossPercent の2.5倍)。戻る: 往復が120ms未満でロスも小さい状態が3秒続いたら
    const bool badNow = in.rttMs >= kBadRttMs || in.lossPercent >= kLossPercent * 2.5f;
    const bool goodNow = in.rttMs < kClearRttMs && in.lossPercent < kLossPercent;
    if (badNow)
    {
        m_bad = true;
        m_goodSince = -1.0;
    }
    else if (m_bad && goodNow)
    {
        if (m_goodSince < 0.0) m_goodSince = now;
        if (now - m_goodSince >= 3.0) m_bad = false;
    }
    else
    {
        m_goodSince = -1.0;
    }

    // 原因の見立て(当てはまる物のうち、先に書いた物を選ぶ。直し方がはっきりしている順)
    const bool jittery = in.rttVarianceMs >= kJitterRttMs || in.arrivalJitterMs >= kJitterArrivalMs;
    if (m_lastFrameMsMax >= kBusyFrameMs) m_cause = NetCause::PcBusy;
    else if (m_onWifi && (jittery || (m_wifiSignal >= 0 && m_wifiSignal < kWeakWifiSignal))) m_cause = NetCause::WifiWeak;
    else if (in.lossPercent >= kLossPercent) m_cause = NetCause::Loss;
    else if (jittery) m_cause = NetCause::Jitter;
    else m_cause = NetCause::Far;
}

// サーバーへの通り道がWi-Fiかと、その電波の強さを調べて m_onWifi・m_wifiSignal に入れる(5秒ごと)
void NetQuality::QueryWifi(uint32_t serverHost)
{
    m_onWifi = false;
    m_wifiSignal = -1;
    if (serverHost == 0) return;

    // サーバーへ送る時に使われる口(LANカード)を、Windowsの経路表から調べる
    DWORD ifIndex = 0;  // 口の番号
    if (GetBestInterface(serverHost, &ifIndex) != NO_ERROR) return;
    MIB_IF_ROW2 row{};  // 口の詳しい情報
    row.InterfaceIndex = ifIndex;
    if (GetIfEntry2(&row) != NO_ERROR) return;
    if (row.Type != IF_TYPE_IEEE80211) return;  // Wi-Fiでなければ(有線・同じPCのサーバー)ここまで
    m_onWifi = true;

    // その口が今つながっているWi-Fiの電波の強さ(0〜100)
    HANDLE wlan = nullptr;
    DWORD version = 0;
    if (WlanOpenHandle(2, nullptr, &version, &wlan) != ERROR_SUCCESS) return;
    DWORD size = 0;
    WLAN_CONNECTION_ATTRIBUTES* attributes = nullptr;
    WLAN_OPCODE_VALUE_TYPE valueType{};
    if (WlanQueryInterface(wlan, &row.InterfaceGuid, wlan_intf_opcode_current_connection, nullptr, &size,
        reinterpret_cast<PVOID*>(&attributes), &valueType) == ERROR_SUCCESS && attributes != nullptr)
    {
        m_wifiSignal = static_cast<int>(attributes->wlanAssociationAttributes.wlanSignalQuality);
        WlanFreeMemory(attributes);
    }
    WlanCloseHandle(wlan, nullptr);
}

// 画面に出す1行目(往復・揺れと、ロスが2%以上ならロスも)
std::string NetQuality::Headline() const
{
    char buf[128];
    if (m_last.lossPercent >= kLossPercent)
    {
        snprintf(buf, sizeof(buf), "回線が遅い  往復 %.0fms・揺れ %.0fms・ロス %.1f%%", m_last.rttMs, m_last.rttVarianceMs, m_last.lossPercent);
    }
    else
    {
        snprintf(buf, sizeof(buf), "回線が遅い  往復 %.0fms・揺れ %.0fms", m_last.rttMs, m_last.rttVarianceMs);
    }
    return buf;
}

// 画面に出す2行目(見立てた原因と、どうすれば良くなるか)
std::string NetQuality::Advice() const
{
    char buf[256];
    switch (m_cause)
    {
    case NetCause::PcBusy:
        snprintf(buf, sizeof(buf), "原因: このPCの処理が重い(1フレーム %.0fms)。他のアプリを閉じると改善しやすい", m_lastFrameMsMax);
        break;
    case NetCause::WifiWeak:
        if (m_wifiSignal >= 0) snprintf(buf, sizeof(buf), "原因: Wi-Fiの電波が弱い・混んでいる(電波 %d%%)。有線にするか、親機に近づくと改善しやすい", m_wifiSignal);
        else snprintf(buf, sizeof(buf), "原因: Wi-Fiが混んでいて往復が揺れている。有線にすると改善しやすい");
        break;
    case NetCause::Loss:
        snprintf(buf, sizeof(buf), "原因: パケットが失われている。ケーブル・ルーターを確かめる");
        break;
    case NetCause::Jitter:
        snprintf(buf, sizeof(buf), "原因: 回線が混んでいて往復が揺れている。同じ回線で動画などを流していないか確かめる");
        break;
    default:
        snprintf(buf, sizeof(buf), "原因: サーバーまでの道のりが遠い(揺れは小さい)。近い場所のサーバーを使うと改善する");
        break;
    }
    return buf;
}

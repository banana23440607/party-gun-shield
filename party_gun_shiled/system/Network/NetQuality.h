#pragma once
#include <cstdint>
#include <string>
#include "../../../shared/NetworkTypes.h"  // NetCause(回線が悪い時の原因の番号)

// 回線の良し悪しと、悪い時の原因を見立てる係。GameScene が1つ持ち、毎フレーム OnFrame、1秒ごとに Update を呼ぶ。
// 学校のWi-Fiで遊んだ時、往復が1秒を超えてゲームの開始・攻撃・陣取りが遅れたが、画面には何も出ず、
// ゲームが悪いのか回線が悪いのか分からなかった。往復が150ms以上(かロスが5%以上)になったら、その人の画面に「原因」と「どうすれば良くなるか」を出し、
// 同じ原因を状態に乗せてサーバーの管理画面にも出す。
// 見立ての材料: サーバーとの往復・その揺れ・ロス(ENetの値)、相手の状態が届く間隔の揺れ、このPCの1フレームの長さ、
// サーバーへの通り道がWi-Fiかどうかと、その電波の強さ(Windowsに聞く)
class NetQuality
{
public:
    // 1秒ごとに渡す材料
    struct Input
    {
        bool     connected = false;      // サーバーにつながっているか(false なら悪い状態を解く)
        float    rttMs = 0.0f;            // サーバーとの往復(ミリ秒)
        float    rttVarianceMs = 0.0f;    // 往復の揺れ(ミリ秒。ENetの値)
        float    lossPercent = 0.0f;      // ロス率(%)
        float    arrivalJitterMs = 0.0f;  // 相手の状態が届く間隔の揺れ(ミリ秒)
        uint32_t serverHost = 0;          // サーバーのIPv4(ENetの並び=ネットワークの並び。Wi-Fiかどうかを調べる)
    };

    void OnFrame(float frameMs);                 // 毎フレーム呼ぶ(このPCが重いかを見る)
    void Update(const Input& in, double now);    // 1秒ごとに呼ぶ(now は秒)。良し悪しと原因を決め直す

    bool     IsBad() const { return m_bad; }     // 遊びにくいほど悪いか(往復150ms以上か、ロス5%以上)
    NetCause Cause() const { return m_bad ? m_cause : NetCause::None; }  // 悪い時の原因(悪くなければ None)
    int      WifiSignal() const { return m_onWifi ? m_wifiSignal : -1; }  // Wi-Fiの電波(0〜100%。有線・不明は-1)
    bool     OnWifi() const { return m_onWifi; }  // サーバーへの通り道がWi-Fiか
    std::string Headline() const;  // 1行目(「回線が遅い 往復320ms・揺れ80ms」)
    std::string Advice() const;    // 2行目(原因と、どうすれば良くなるか)

    static constexpr float kBadRttMs = 150.0f;    // これ以上の往復で「悪い」にする
    static constexpr float kClearRttMs = 120.0f;  // 悪い状態から戻すのは、これを下回り(ロスも2%未満で)3秒続いてから(行ったり来たりしないように)

private:
    void QueryWifi(uint32_t serverHost);  // サーバーへの通り道がWi-Fiか、その電波の強さを調べる

    float    m_frameMsMax = 0.0f;      // 今の1秒の中で一番長かったフレーム(ミリ秒)
    float    m_lastFrameMsMax = 0.0f;  // 前の1秒の値(見立てに使う)
    bool     m_bad = false;            // 悪い状態か
    double   m_goodSince = -1.0;       // 良い値が続き始めた時刻(3秒続いたら悪い状態を解く)
    NetCause m_cause = NetCause::None; // 見立てた原因
    bool     m_onWifi = false;         // サーバーへの通り道がWi-Fiか
    int      m_wifiSignal = -1;        // Wi-Fiの電波の強さ(0〜100%。分からなければ-1)
    double   m_nextWifiQueryAt = 0.0;  // 次にWi-Fiを調べる時刻(5秒ごと)
    Input    m_last;                   // 最後に受け取った材料(文を作るのに使う)
};

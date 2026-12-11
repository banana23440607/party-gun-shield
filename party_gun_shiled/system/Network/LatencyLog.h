#pragma once
#include <chrono>
#include <cstdio>
#include <string>

// 遅延の計測の記録。GameScene が1つ持つ。GameScene ごと(入室するたび)に、最初に書いた時に logs/latency_日時_プロセス番号.csv を1つ作り、GameSceneが1秒ごとに
// 相手ごと(とサーバー)の往復時間・ゆらぎ・ロス率を1行ずつ書く。自宅の回線・別の回線・擬似遅延の数値を、
// 後から表やグラフにして比べるため。Excelで日本語の名前が化けないよう、先頭にBOMを付ける
class LatencyLog
{
public:
    // 1行書く(初めて書く時にファイルを作る)。phase は今の場面("試合"・"練習"・"ロビー")、target は相手の名前(サーバーの行は「サーバー」、名前が分からなければ「ID 番号」)、
    // kindは"server"(サーバーとの往復)か"peer"(相手との往復)。時間はミリ秒、ロスは%。pseudo… はその時に効いている擬似遅延の設定
    void Write(const char* phase, const std::string& target, const char* kind,
        float rttMs, float avgRttMs, float jitterMs, float lossPercent,
        int pseudoDelayMs, int pseudoJitterMs, float pseudoLossPercent);
    void Close();  // ファイルを閉じる(作っていなければ何もしない)
    const std::string& Path() const { return m_path; }  // 作ったファイル(まだなら空)

    ~LatencyLog() { Close(); }

private:
    bool Open();   // まだならファイルを作り、見出しの行を書く。作れなければ false(一度失敗したら、もう作らない)

    FILE*       m_file = nullptr;  // 書いているファイル
    bool        m_failed = false;  // 作れなかった(書き込めない場所など)。毎秒やり直さない
    std::string m_path;            // 作ったファイルの場所
    std::chrono::steady_clock::time_point m_start;  // ファイルを作った時刻(経過秒の起点)
};

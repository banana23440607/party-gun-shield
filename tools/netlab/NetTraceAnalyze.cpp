// 画面どうしの食い違いを数える(計測用)。
// 同じPCで動かした全員の記録(クライアントの起動オプション --net-trace で書いたCSV)を読み、同じ時計で突き合わせる。
//
//   NetTraceAnalyze [--label 名前] [--csv まとめ.csv] [--smooth-csv 滑らかさ.csv] c1.csv c2.csv c3.csv c4.csv
//
// 数える物:
//   人のずれ   … 他の人の画面に出ている位置と、本人の画面の本物の位置の差(m)
//   弾のずれ   … 他の人の画面の弾の位置と、撃った本人の画面の弾の位置の差(m)
//   被弾の納得 … 弾で吹っ飛ばされたと決まった時、吹っ飛ばされた本人の画面でも、その人の弾が自分に触れていた割合
//   命中の納得 … 撃った本人の画面で自分の弾が相手に触れて見えた時、何かしらの判定(吹っ飛ばし・ブロック・パリィ)が決まった割合
//   パリィの食い違い … 守った本人の画面ではパリィが決まって見えたのに、実際は吹っ飛ばし・ブロックになった割合
//   相手の動きの滑らかさ … 他の人の画面の相手が、本人の動きを何ms遅れでなぞっているか(見た目の遅れ)と、
//     その遅れをそろえても残るずれ(ムラ)、動いているのに止まって見えたフレーム(止まり)、急に飛んだ回数(飛び)
//
// Windows: build.bat でビルド。Linux: g++ -O2 -std=c++20 NetTraceAnalyze.cpp -o NetTraceAnalyze
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX  // std::min・std::maxとWindowsのmin・maxマクロがぶつからないように
#include <Windows.h>  // 日本語の出力(SetConsoleOutputCP)
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
    // ゲームの合図の種類・吹っ飛ばしの原因の番号(party_gun_shiled/system/Network/NetworkTypes.h と同じ)
    constexpr int kShieldHit = 1, kParry = 3, kKnock = 8;
    constexpr int kCauseShot = 0, kCauseCharged = 1, kCauseGuard = 5, kCauseBlast = 6;

    constexpr long long kSec = 1000000;     // 1秒(記録の時刻はマイクロ秒)
    constexpr long long kMaxGap = kSec / 5; // 記録が0.2秒以上途切れていたら、間を補わない(撃破された・画面外になった)

    struct Sample { long long t; float x, y, z; };          // 時刻と位置
    struct SeenRow { long long t; int obs; long long netId; int victim; }; // 弾が人に触れて見えた
    struct ParryRow { long long t; int obs; long long netId; }; // 自分の画面でパリィが決まって見えた
    struct DecisionRow { long long t; int obs, type, sender, target, cause; };  // 決まった判定

    using Track = std::vector<Sample>;

    // 時刻tの位置を、前後の記録から直線で補う(記録の範囲外・途切れていればfalse)
    bool At(const Track& tr, long long t, Sample& out)
    {
        if (tr.empty() || t < tr.front().t || t > tr.back().t) return false;
        auto hi = std::lower_bound(tr.begin(), tr.end(), t, [](const Sample& s, long long v) { return s.t < v; });
        if (hi == tr.begin()) { out = *hi; return true; }
        const Sample& b = *hi;
        const Sample& a = *(hi - 1);
        if (b.t - a.t > kMaxGap) return false;
        const float k = (b.t == a.t) ? 0.0f : static_cast<float>(t - a.t) / static_cast<float>(b.t - a.t);
        out = { t, a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k };
        return true;
    }

    float DistXZ(const Sample& a, const Sample& b) { return std::hypot(a.x - b.x, a.z - b.z); }
    float Dist3(const Sample& a, const Sample& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }

    // 平均と、小さい方から95%の所の値
    struct Stat { size_t n = 0; double mean = 0.0, p50 = 0.0, p95 = 0.0; };
    Stat Summarize(std::vector<float> v)
    {
        Stat s;
        s.n = v.size();
        if (v.empty()) return s;
        std::sort(v.begin(), v.end());
        double sum = 0.0;
        for (float x : v) sum += x;
        s.mean = sum / static_cast<double>(v.size());
        s.p50 = v[v.size() / 2];
        s.p95 = v[std::min(v.size() - 1, static_cast<size_t>(static_cast<double>(v.size()) * 0.95))];
        return s;
    }

    int OwnerOf(long long netId) { return static_cast<int>(netId >> 16); }  // 弾の番号 = 撃った人のID×65536 + 通し番号

    // ---- main の部品(読み込み・数える物ごと・書き出し) ----

    // 起動の指定
    struct Options
    {
        std::string label = "run";  // 表に出す名前(条件)
        std::string csvPath;        // まとめを1行ずつ足していくCSV(空なら書かない)
        std::string smoothCsvPath;  // 滑らかさのまとめを1行ずつ足していくCSV(空なら書かない)
        bool detail = false;        // 食い違った被弾を1件ずつ出す(調べる時)
        std::vector<std::string> files;
    };

    // 全員の記録を読んだ物
    struct TraceData
    {
        std::map<int, Track> self;                       // 本人の本物の位置(人のID→記録)
        std::map<std::pair<int, int>, Track> view;       // (見ている人, 見られている人)→画面に出ている位置
        std::map<std::pair<int, long long>, Track> bullets;    // (見ている人, 弾の番号)→画面の弾の位置
        std::vector<SeenRow> seen;
        std::vector<ParryRow> parries;
        std::vector<DecisionRow> decisions;
        std::map<std::pair<int, long long>, std::vector<long long>> gone;  // (見ている人, 弾の番号)→サーバーが「当たって消えた」と決めた合図が届いた時刻
        int refereeRows = 0, modeRows = 0;               // 審判ありの印の数と、方式の行の数(多い方を方式とする)
        // 決まった判定・触れて見えた弾を、記録した人ごとに分けた物(探しやすくするため)
        std::map<int, std::vector<DecisionRow>> decisionsBy;
        std::map<int, std::vector<SeenRow>> seenBy;
    };

    // 記録の1行を読んで、種類ごとの入れ物に入れる
    void ReadTraceLine(const std::string& line, TraceData& d)
    {
        if (line.size() < 3) return;
        std::vector<std::string> f;
        std::stringstream ss(line);
        for (std::string cell; std::getline(ss, cell, ',');) f.push_back(cell);
        const char kind = f[0][0];
        const long long t = std::atoll(f[1].c_str());
        const int me = std::atoi(f[2].c_str());
        if (kind == 'M' && f.size() >= 4) { d.modeRows++; d.refereeRows += std::atoi(f[3].c_str()); }
        else if (kind == 'P' && f.size() >= 6)
        {
            const int id = std::atoi(f[3].c_str());
            const Sample s{ t, std::strtof(f[4].c_str(), nullptr), 0.0f, std::strtof(f[5].c_str(), nullptr) };
            if (id == me) d.self[id].push_back(s);
            else d.view[{ me, id }].push_back(s);
        }
        else if (kind == 'B' && f.size() >= 7)
        {
            d.bullets[{ me, std::atoll(f[3].c_str()) }].push_back({ t, std::strtof(f[4].c_str(), nullptr), std::strtof(f[5].c_str(), nullptr), std::strtof(f[6].c_str(), nullptr) });
        }
        else if (kind == 'S' && f.size() >= 5) d.seen.push_back({ t, me, std::atoll(f[3].c_str()), std::atoi(f[4].c_str()) });
        else if (kind == 'R' && f.size() >= 4) d.parries.push_back({ t, me, std::atoll(f[3].c_str()) });
        else if (kind == 'G' && f.size() >= 4) d.gone[{ me, std::atoll(f[3].c_str()) }].push_back(t);
        else if (kind == 'D' && f.size() >= 7)
        {
            d.decisions.push_back({ t, me, std::atoi(f[3].c_str()), std::atoi(f[4].c_str()), std::atoi(f[5].c_str()), std::atoi(f[6].c_str()) });
        }
    }

    // 全員の記録を読む。開けないファイルがあれば false
    bool LoadTraces(const std::vector<std::string>& files, TraceData& d)
    {
        for (const auto& path : files)
        {
            std::ifstream in(path);
            if (!in) { std::fprintf(stderr, "開けない: %s\n", path.c_str()); return false; }
            std::string line;
            while (std::getline(in, line)) ReadTraceLine(line, d);
        }
        // 記録は書いた順(=時刻順)だが、念のため並べ直す
        for (auto& [k, tr] : d.self) std::sort(tr.begin(), tr.end(), [](const Sample& a, const Sample& b) { return a.t < b.t; });
        for (auto& [k, tr] : d.view) std::sort(tr.begin(), tr.end(), [](const Sample& a, const Sample& b) { return a.t < b.t; });
        for (auto& [k, tr] : d.bullets) std::sort(tr.begin(), tr.end(), [](const Sample& a, const Sample& b) { return a.t < b.t; });
        for (const auto& x : d.decisions) d.decisionsBy[x.obs].push_back(x);
        for (const auto& s : d.seen) d.seenBy[s.obs].push_back(s);
        return true;
    }

    // 人のずれ: 他の人の画面の位置 と 本人の本物の位置
    std::vector<float> PlayerErrors(const TraceData& d)
    {
        std::vector<float> playerErr;
        for (const auto& [key, tr] : d.view)
        {
            const auto truth = d.self.find(key.second);
            if (truth == d.self.end()) continue;
            for (const Sample& s : tr)
            {
                Sample real;
                if (At(truth->second, s.t, real)) playerErr.push_back(DistXZ(s, real));
            }
        }
        return playerErr;
    }

    // 相手の動きの滑らかさの集計
    struct Smoothness
    {
        std::vector<float> residual;        // 遅れをそろえた後のずれ(m)
        double lagWeighted = 0.0;           // 見た目の遅れ×記録の数(平均を出すため)
        long long lagSamples = 0;           // 見た目の遅れを出した記録の数
        long long movingFrames = 0;         // 本人が動いていたフレーム
        long long stalls = 0;               // そのうち、画面の相手が止まって見えたフレーム
        long long jumps = 0;                // 画面の相手が急に飛んだ回数
        double viewSeconds = 0.0;           // 相手を見ていた時間の合計(秒)
    };

    // 本人の位置を何マイクロ秒前にずらすと、画面の相手と一番合うか(見つからなければ -1)。
    // 遅れを0〜400msで5msずつ試し、ずれの平均が一番小さい値を選ぶ(速くするため4点に1点で見る)
    long long BestLag(const Track& tr, const Track& truth)
    {
        long long bestLag = -1;
        double bestErr = 1e18;
        for (long long lag = 0; lag <= 400 * 1000; lag += 5000)
        {
            double sum = 0.0;
            int n = 0;
            for (size_t i = 0; i < tr.size(); i += 4)
            {
                Sample real;
                if (!At(truth, tr[i].t - lag, real)) continue;
                const float d = DistXZ(tr[i], real);
                if (d < 3.0f) { sum += d; n++; }  // 3m以上は復活などの瞬間移動なので数えない
            }
            if (n > 50 && sum / n < bestErr) { bestErr = sum / n; bestLag = lag; }
        }
        return bestLag;
    }

    // 他の人の画面の相手は、わざと少し過去を描く(補間の遅れ)。本人の位置を何ms前にずらすと一番合うかを相手ごとに探し(見た目の遅れ)、
    // ずらした後にも残るずれを「ムラ」とする。届く間隔のムラでカクつくと、遅れをそろえても合わない分が残る
    Smoothness MeasureSmoothness(const TraceData& d)
    {
        Smoothness m;
        for (const auto& [key, tr] : d.view)
        {
            const auto truth = d.self.find(key.second);
            if (truth == d.self.end() || tr.size() < 120) continue;
            const long long bestLag = BestLag(tr, truth->second);
            if (bestLag < 0) continue;
            for (size_t i = 1; i < tr.size(); i++)
            {
                const long long dt = tr[i].t - tr[i - 1].t;  // 前のフレームからの時間
                if (dt <= 0 || dt > kMaxGap) continue;
                Sample real, realPrev;
                if (!At(truth->second, tr[i].t - bestLag, real) || !At(truth->second, tr[i - 1].t - bestLag, realPrev)) continue;
                const float trueStep = DistXZ(real, realPrev);  // 同じ間に本人が動いた距離
                if (trueStep > 3.0f) continue;                  // 瞬間移動
                const float dist = DistXZ(tr[i], real);
                if (dist < 3.0f) m.residual.push_back(dist);
                m.lagWeighted += static_cast<double>(bestLag) / 1000.0;
                m.lagSamples++;
                const float viewStep = DistXZ(tr[i], tr[i - 1]);  // 画面の相手が動いた距離
                if (trueStep / (static_cast<float>(dt) / kSec) > 1.0f)  // 本人が秒速1m以上で動いていた
                {
                    m.movingFrames++;
                    if (viewStep < 0.001f) m.stalls++;
                }
                if (viewStep > 0.25f && viewStep > trueStep * 3.0f) m.jumps++;
            }
            m.viewSeconds += static_cast<double>(tr.back().t - tr.front().t) / kSec;
        }
        return m;
    }

    // 弾のずれ: 他の人の画面の弾 と 撃った本人の画面の弾
    std::vector<float> BulletErrors(const TraceData& d)
    {
        std::vector<float> bulletErr;
        for (const auto& [key, tr] : d.bullets)
        {
            const int owner = OwnerOf(key.second);
            if (key.first == owner) continue;
            const auto ownerTrack = d.bullets.find({ owner, key.second });
            if (ownerTrack == d.bullets.end()) continue;
            for (const Sample& s : tr)
            {
                Sample real;
                if (At(ownerTrack->second, s.t, real)) bulletErr.push_back(Dist3(s, real));
            }
        }
        return bulletErr;
    }

    // 被弾の納得の集計
    struct VictimResult
    {
        int hits = 0, agreed = 0;
        std::vector<float> missDist;  // 触れていなかった時、本人の画面で弾が一番近づいた距離(m)
    };

    // 触れていなかった被弾について、直前1秒に本人の画面にあった、その人の弾が一番近づいた距離を探す(--detail なら1件ずつ出す)
    void MeasureMissedHit(const TraceData& d, int obs, const DecisionRow& hit, bool detail, VictimResult& v)
    {
        float best = 1e9f;
        long long bestT = 0;   // 一番近づいた時刻
        float bestY = 0.0f;    // その時の弾の高さ
        int samples = 0;       // 見ていた弾の記録の数
        const auto me = d.self.find(obs);
        for (const auto& [key, tr] : d.bullets)
        {
            if (key.first != obs || OwnerOf(key.second) != hit.sender || me == d.self.end()) continue;
            for (const Sample& b : tr)
            {
                if (b.t < hit.t - kSec || b.t > hit.t) continue;
                samples++;
                Sample p;
                if (At(me->second, b.t, p) && DistXZ(b, p) < best) { best = DistXZ(b, p); bestT = b.t; bestY = b.y; }
            }
        }
        if (best < 1e8f) v.missDist.push_back(best);
        if (detail)
        {
            // 本人の速さ(決まった時刻の前後0.1秒の位置の差から)
            Sample a, b;
            const bool hasSpeed = (me != d.self.end()) && At(me->second, hit.t - kSec / 10, a) && At(me->second, hit.t + kSec / 10, b);
            std::printf("  食い違い: 当てた人%d → 本人%d  弾の記録%d点  最短%.2fm(%.0fms前、高さ%.2f)  本人の速さ%s\n",
                hit.sender, obs, samples, best < 1e8f ? best : -1.0f, best < 1e8f ? (hit.t - bestT) / 1000.0 : 0.0, bestY,
                hasSpeed ? (std::to_string(DistXZ(a, b) / 0.2f) + "m/s").c_str() : "不明");
        }
    }

    // 被弾の納得: 弾で吹っ飛ばされた本人の画面で、その人の弾が自分に触れていたか
    VictimResult MeasureVictims(const TraceData& d, bool detail)
    {
        VictimResult v;
        for (const auto& [obs, list] : d.decisionsBy)
        {
            long long lastT = -kSec;
            int lastSender = -1;
            for (const auto& x : list)
            {
                if (x.type != kKnock || x.target != obs || (x.cause != kCauseShot && x.cause != kCauseCharged)) continue;
                if (x.sender == lastSender && x.t - lastT < kSec / 4) continue;  // 同じ合図の重複は1回に数える
                lastSender = x.sender;
                lastT = x.t;
                v.hits++;
                bool agreed = false;
                const auto seenIt = d.seenBy.find(obs);
                if (seenIt != d.seenBy.end())
                {
                    for (const auto& s : seenIt->second)
                    {
                        if (s.victim == obs && OwnerOf(s.netId) == x.sender && s.t >= x.t - kSec && s.t <= x.t + kSec / 20) { agreed = true; break; }
                    }
                }
                if (agreed) { v.agreed++; continue; }
                MeasureMissedHit(d, obs, x, detail, v);  // 触れていなかった
            }
        }
        return v;
    }

    // 命中の納得: 撃った本人の画面で弾が相手に触れて見えた時、何か判定が決まったか。seen=触れて見えた数、agreed=判定が出た数
    void MeasureShooters(const TraceData& d, bool referee, int& seen, int& agreed)
    {
        for (const auto& [obs, list] : d.seenBy)
        {
            for (const auto& s : list)
            {
                if (OwnerOf(s.netId) != obs || s.victim == obs) continue;
                seen++;
                if (referee)
                {
                    // サーバー審判: その弾そのものを、サーバーも「当たって消えた」と決めたか(弾の番号で見るので、連射の別の弾と取り違えない)
                    const auto g = d.gone.find({ obs, s.netId });
                    if (g != d.gone.end() && std::any_of(g->second.begin(), g->second.end(),
                        [&](long long t) { return t >= s.t - kSec * 3 / 10 && t <= s.t + kSec * 6 / 10; }))
                    {
                        agreed++;
                    }
                    continue;
                }
                // 前の方式: 撃った本人の画面がその場で決める(盾の相手は最大0.35秒待つ)ので、その間に判定が出たか
                const auto decIt = d.decisionsBy.find(obs);
                if (decIt == d.decisionsBy.end()) continue;
                for (const auto& x : decIt->second)
                {
                    if (x.sender != obs || x.target != s.victim || x.t < s.t - kSec / 20 || x.t > s.t + kSec * 4 / 10) continue;
                    const bool knock = (x.type == kKnock) && (x.cause == kCauseShot || x.cause == kCauseCharged || x.cause == kCauseGuard || x.cause == kCauseBlast);
                    if (knock || x.type == kShieldHit || x.type == kParry) { agreed++; break; }
                }
            }
        }
    }

    // パリィの食い違い: 守った本人の画面ではパリィに見えたのに、実際は別の判定になった
    void MeasureParries(const TraceData& d, int& predicted, int& agreed, int& contradicted)
    {
        for (const auto& r : d.parries)
        {
            predicted++;
            const int shooter = OwnerOf(r.netId);
            int result = 0;  // 0=何も決まらなかった, 1=パリィ, 2=吹っ飛ばし・ブロック
            const auto decIt = d.decisionsBy.find(r.obs);
            if (decIt != d.decisionsBy.end())
            {
                for (const auto& x : decIt->second)
                {
                    if (x.sender != shooter || x.target != r.obs || x.t < r.t - kSec / 20 || x.t > r.t + kSec) continue;
                    if (x.type == kParry) { result = 1; break; }
                    if (x.type == kShieldHit || (x.type == kKnock && (x.cause == kCauseShot || x.cause == kCauseCharged))) result = 2;
                }
            }
            if (result == 1) agreed++;
            else if (result == 2) contradicted++;
        }
    }

    // 滑らかさの表を出し、--smooth-csv があれば1行足す
    void ReportSmoothness(const Smoothness& m, const Stat& pe, const Options& opt)
    {
        const Stat rs = Summarize(m.residual);
        const double lagMean = m.lagSamples > 0 ? m.lagWeighted / static_cast<double>(m.lagSamples) : 0.0;
        const double stallPct = m.movingFrames > 0 ? 100.0 * static_cast<double>(m.stalls) / static_cast<double>(m.movingFrames) : 0.0;
        const double jumpsPerMin = m.viewSeconds > 0.0 ? static_cast<double>(m.jumps) * 60.0 / m.viewSeconds : 0.0;
        std::printf("| 相手の見た目の遅れ(平均) | %.0f ms |\n", lagMean);
        std::printf("| 遅れをそろえても残るずれ(ムラ。平均 / 95%%) | %.3f m / %.3f m |\n", rs.mean, rs.p95);
        std::printf("| 動いているのに止まって見えたフレーム | %.1f%% (%lld/%lld) |\n", stallPct, m.stalls, m.movingFrames);
        std::printf("| 急に飛んで見えた回数 | %.1f 回/分 (%lld回) |\n\n", jumpsPerMin, m.jumps);
        if (!opt.smoothCsvPath.empty())
        {
            const bool fresh = !std::ifstream(opt.smoothCsvPath).good();
            std::ofstream out(opt.smoothCsvPath, std::ios::app);
            if (fresh) out << "label,lag_ms,residual_mean,residual_p95,stall_pct,jumps_per_min,player_mean\n";
            char row[256];
            std::snprintf(row, sizeof(row), "%s,%.1f,%.4f,%.4f,%.2f,%.2f,%.3f\n", opt.label.c_str(), lagMean, rs.mean, rs.p95, stallPct, jumpsPerMin, pe.mean);
            out << row;
        }
    }
}

int main(int argc, char** argv)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);  // 日本語の表をそのまま出す
#endif
    Options opt;
    for (int i = 1; i < argc; i++)
    {
        const std::string a = argv[i];
        if (a == "--label" && i + 1 < argc) opt.label = argv[++i];
        else if (a == "--csv" && i + 1 < argc) opt.csvPath = argv[++i];
        else if (a == "--smooth-csv" && i + 1 < argc) opt.smoothCsvPath = argv[++i];
        else if (a == "--detail") opt.detail = true;
        else opt.files.push_back(a);
    }
    if (opt.files.empty())
    {
        std::fprintf(stderr, "使い方: NetTraceAnalyze [--label 名前] [--csv まとめ.csv] c1.csv c2.csv ...\n");
        return 1;
    }

    // --- 読み込み ---
    TraceData data;
    if (!LoadTraces(opt.files, data)) return 1;
    const bool referee = (data.modeRows > 0) && (data.refereeRows * 2 > data.modeRows);

    // --- 数える ---
    const std::vector<float> playerErr = PlayerErrors(data);       // 人のずれ
    const Smoothness smooth = MeasureSmoothness(data);             // 相手の動きの滑らかさ
    const std::vector<float> bulletErr = BulletErrors(data);       // 弾のずれ
    const VictimResult victims = MeasureVictims(data, opt.detail); // 被弾の納得
    int shooterSeen = 0, shooterAgreed = 0;
    MeasureShooters(data, referee, shooterSeen, shooterAgreed);    // 命中の納得
    int predicted = 0, parryAgreed = 0, parryContradicted = 0;
    MeasureParries(data, predicted, parryAgreed, parryContradicted);  // パリィの食い違い

    // --- 出力 ---
    const Stat pe = Summarize(playerErr), be = Summarize(bulletErr), vm = Summarize(victims.missDist);
    auto pct = [](int a, int b) { return (b > 0) ? 100.0 * a / b : 0.0; };
    std::printf("## %s (%s)\n\n", opt.label.c_str(), referee ? "サーバー審判" : "前の方式(当てた側が判定)");
    std::printf("| 項目 | 値 |\n|---|---|\n");
    std::printf("| 人のずれ(平均 / 95%%) | %.2f m / %.2f m (%zu点) |\n", pe.mean, pe.p95, pe.n);
    std::printf("| 弾のずれ(平均 / 95%%) | %.2f m / %.2f m (%zu点) |\n", be.mean, be.p95, be.n);
    std::printf("| 被弾の納得(本人の画面でも触れていた) | %.0f%% (%d/%d) |\n", pct(victims.agreed, victims.hits), victims.agreed, victims.hits);
    std::printf("| 触れていなかった時の弾との距離(中央値) | %.2f m (%zu件) |\n", vm.p50, vm.n);
    std::printf("| 命中の納得(撃った人の画面で触れて、判定が出た) | %.0f%% (%d/%d) |\n", pct(shooterAgreed, shooterSeen), shooterAgreed, shooterSeen);
    std::printf("| パリィの食い違い(見えたのに別の判定) | %.0f%% (%d/%d、一致%d) |\n\n", pct(parryContradicted, predicted), parryContradicted, predicted, parryAgreed);
    ReportSmoothness(smooth, pe, opt);

    if (!opt.csvPath.empty())
    {
        const bool fresh = !std::ifstream(opt.csvPath).good();
        std::ofstream out(opt.csvPath, std::ios::app);
        if (fresh) out << "label,referee,player_mean,player_p95,bullet_mean,bullet_p95,victim_hits,victim_agreed,victim_miss_p50,shooter_seen,shooter_agreed,parry_predicted,parry_agreed,parry_contradicted\n";
        char row[512];
        std::snprintf(row, sizeof(row), "%s,%d,%.3f,%.3f,%.3f,%.3f,%d,%d,%.3f,%d,%d,%d,%d,%d\n", opt.label.c_str(), referee ? 1 : 0,
            pe.mean, pe.p95, be.mean, be.p95, victims.hits, victims.agreed, vm.p50, shooterSeen, shooterAgreed, predicted, parryAgreed, parryContradicted);
        out << row;
    }
    return 0;
}

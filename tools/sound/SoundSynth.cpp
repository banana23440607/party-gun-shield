// かわいい BGM と効果音を、プログラムで作る(「眠たくなる」と言われないよう、速く・明るく・弾むように作る)。
// 外から借りた音を使わず、楽器の音色・楽譜・効果音の作り方を全部このファイルに書いておき、いつでも同じ音を作り直せるようにする。
// 音色を変えたい時は、このファイルの値を変えて作り直すだけでよい。
//
//   使い方: build.bat でビルドして、bin\SoundSynth.exe <Assets\Sound のフォルダ> を動かす
//     → <フォルダ>\BGM\title.wav・lobby.wav・match.wav と、<フォルダ>\SE\*.wav(34個)を書く
//
// 形式: 44100Hz・16bit。BGM はステレオ(楽器ごとに少し左右に振る)、効果音はモノラル(試合では3Dの位置で鳴らすため)
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    constexpr int kRate = 44100;          // 1秒あたりの数
    constexpr double kPi = 3.14159265358979323846;

    // ---------------------------------------------------------------
    // 音の入れ物と書き出し
    // ---------------------------------------------------------------
    struct Stereo
    {
        std::vector<float> l, r;
        explicit Stereo(size_t n = 0) : l(n, 0.0f), r(n, 0.0f) {}
        size_t size() const { return l.size(); }
        void Grow(size_t n) { if (l.size() < n) { l.resize(n, 0.0f); r.resize(n, 0.0f); } }
    };
    using Mono = std::vector<float>;

    void WriteU32(FILE* f, uint32_t v) { fwrite(&v, 4, 1, f); }
    void WriteU16(FILE* f, uint16_t v) { fwrite(&v, 2, 1, f); }

    // 16bit の WAV を書く。r が nullptr ならモノラル
    bool WriteWav(const fs::path& path, const std::vector<float>& l, const std::vector<float>* r)
    {
        FILE* f = nullptr;
        if (fopen_s(&f, path.string().c_str(), "wb") != 0 || !f) { printf("書けない: %s\n", path.string().c_str()); return false; }
        const uint16_t channels = r ? 2 : 1;
        const uint32_t frames = static_cast<uint32_t>(l.size());
        const uint32_t dataBytes = frames * channels * 2;
        fwrite("RIFF", 1, 4, f); WriteU32(f, 36 + dataBytes); fwrite("WAVE", 1, 4, f);
        fwrite("fmt ", 1, 4, f); WriteU32(f, 16); WriteU16(f, 1); WriteU16(f, channels);
        WriteU32(f, kRate); WriteU32(f, kRate * channels * 2); WriteU16(f, static_cast<uint16_t>(channels * 2)); WriteU16(f, 16);
        fwrite("data", 1, 4, f); WriteU32(f, dataBytes);
        std::vector<int16_t> pcm(static_cast<size_t>(frames) * channels);
        for (uint32_t i = 0; i < frames; i++)
        {
            pcm[static_cast<size_t>(i) * channels] = static_cast<int16_t>(std::lround(std::clamp(l[i], -1.0f, 1.0f) * 32767.0f));
            if (r) pcm[static_cast<size_t>(i) * 2 + 1] = static_cast<int16_t>(std::lround(std::clamp((*r)[i], -1.0f, 1.0f) * 32767.0f));
        }
        fwrite(pcm.data(), 2, pcm.size(), f);
        fclose(f);
        printf("  %-28s %6.2f秒\n", path.filename().string().c_str(), frames / static_cast<double>(kRate));
        return true;
    }

    // 平均の大きさ(RMS)を target にそろえる。ただし一番大きい所が maxPeak を超えないようにする(割れを防ぐ)。
    // ゲームの効果音の表(SoundManager.cpp の kSeInfo)の音量は、前の音で調整してあるので、前の音と同じ平均の大きさにそろえて、つり合いを崩さない
    void NormalizeRms(std::vector<float>& a, std::vector<float>* b, double target, float maxPeak)
    {
        double sum = 0.0;
        float peak = 0.0f;
        size_t n = 0;
        for (float v : a) { sum += static_cast<double>(v) * v; peak = std::max(peak, std::fabs(v)); n++; }
        if (b) for (float v : *b) { sum += static_cast<double>(v) * v; peak = std::max(peak, std::fabs(v)); n++; }
        if (n == 0 || sum <= 0.0) return;
        const double rms = std::sqrt(sum / n);
        const double k = std::min(target / rms, static_cast<double>(maxPeak) / std::max(1e-6, static_cast<double>(peak)));
        for (float& v : a) v = static_cast<float>(v * k);
        if (b) for (float& v : *b) v = static_cast<float>(v * k);
    }

    // 前の音の平均の大きさ(RMS)。前に使っていた音のファイルから測った値(新しい音もこの大きさにそろえる)
    double TargetRms(const std::string& name)
    {
        static const std::map<std::string, double> kRms = {
            { "title", 0.050 }, { "lobby", 0.050 }, { "match", 0.071 },  // ロビーはタイトルと同じ大きさ(ロビーでもタイトルの曲を流していた頃に合わせた)
            { "blast", 0.074 }, { "block", 0.030 }, { "block_confirm", 0.055 }, { "capture_tick", 0.055 }, { "charge_loop", 0.166 },
            { "charge_ready", 0.028 }, { "countdown", 0.040 }, { "dash", 0.048 }, { "down", 0.108 }, { "fire", 0.047 },
            { "fire_arc", 0.039 }, { "fire_charged", 0.025 }, { "fuse", 0.022 }, { "go", 0.073 }, { "guard_up", 0.048 },
            { "hit_confirm", 0.046 }, { "hurt", 0.028 }, { "impact", 0.059 }, { "kill", 0.086 }, { "lose", 0.107 },
            { "parry", 0.068 }, { "pickup", 0.020 }, { "reload", 0.038 }, { "reload_done", 0.045 }, { "shield_break", 0.022 },
            { "shot_mode", 0.052 }, { "spring", 0.024 }, { "tackle_hit", 0.027 }, { "tackle_ready", 0.028 }, { "tackle_start", 0.038 },
            { "ui_click", 0.036 }, { "ui_hover", 0.064 }, { "weapon_switch", 0.045 }, { "win", 0.059 },
        };
        const auto it = kRms.find(name);
        return it != kRms.end() ? it->second : 0.05;
    }

    // 一番大きい所を peak にそろえる(小さすぎ・割れを防ぐ)
    void Normalize(std::vector<float>& a, std::vector<float>* b, float peak)
    {
        float m = 0.0f;
        for (float v : a) m = std::max(m, std::fabs(v));
        if (b) for (float v : *b) m = std::max(m, std::fabs(v));
        if (m < 1e-6f) return;
        const float k = peak / m;
        for (float& v : a) v *= k;
        if (b) for (float& v : *b) v *= k;
    }

    // ---------------------------------------------------------------
    // 音の高さと波の形
    // ---------------------------------------------------------------
    double MidiFreq(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

    // "c5" "c#5" "bb4"(シのフラット) → MIDI の番号(c4 = 60)
    int NoteMidi(const std::string& s)
    {
        static const int kBase[7] = { 9, 11, 0, 2, 4, 5, 7 };  // a b c d e f g
        const char n = static_cast<char>(std::tolower(static_cast<unsigned char>(s[0])));
        int semi = kBase[n - 'a'];
        size_t i = 1;
        if (i < s.size() && s[i] == '#') { semi++; i++; }
        else if (i + 1 < s.size() && s[i] == 'b' && std::isdigit(static_cast<unsigned char>(s[i + 1]))) { semi--; i++; }
        const int octave = std::stoi(s.substr(i));
        return (octave + 1) * 12 + semi;
    }

    enum class Wave { Sine, Triangle, Square, Saw };

    // phase は 0〜1
    double Osc(Wave w, double phase, double duty)
    {
        phase -= std::floor(phase);
        switch (w)
        {
        case Wave::Sine:     return std::sin(2.0 * kPi * phase);
        case Wave::Triangle: return 1.0 - 4.0 * std::fabs(phase - 0.5);
        case Wave::Square:   return phase < duty ? 1.0 : -1.0;
        case Wave::Saw:      return 2.0 * phase - 1.0;
        }
        return 0.0;
    }

    std::mt19937 g_rng(20261204);  // 毎回同じ音になるよう、種を決めておく
    double Noise() { return std::uniform_real_distribution<double>(-1.0, 1.0)(g_rng); }

    // 1つ前の値に寄せていく、いちばん簡単な低い音だけを通すフィルター
    struct OnePole
    {
        double a = 1.0, y = 0.0;
        void SetCutoff(double hz) { a = (hz <= 0.0) ? 1.0 : 1.0 - std::exp(-2.0 * kPi * hz / kRate); }
        double Run(double x) { y += a * (x - y); return y; }
    };

    // ---------------------------------------------------------------
    // 楽器
    // ---------------------------------------------------------------
    struct Instrument
    {
        Wave   wave = Wave::Square;
        double duty = 0.5;
        double attack = 0.005, decay = 0.12, sustain = 0.6, release = 0.06;
        double expDecay = 0.0;       // 0より大きいと、鳴らした後に自然に小さくなる(ベル・オルゴール・マリンバ)
        double gain = 0.3;
        double gate = 0.9;           // 楽譜の長さのうち、鳴らしている割合(小さいほど歯切れよく)
        double vibratoDepth = 0.0;   // 揺れの深さ(半音)
        double vibratoRate = 5.5;
        double vibratoDelay = 0.15;  // 揺れ始めるまでの秒
        double partial2 = 0.0;       // 2倍の音を足す量(明るくする)
        double partial3 = 0.0;       // 3倍の音を足す量(オルゴールらしさ)
        double partialBell = 0.0;    // 鉄琴らしい、整数でない倍音(2.76倍)を足す量
        double lowpass = 0.0;        // この高さより上をやわらげる(0 = そのまま)
        double pan = 0.0;            // -1(左)〜1(右)
        double octave = 0.0;         // 楽譜より何オクターブずらして鳴らすか
        double slide = 0.0;          // 鳴らし始めにこの半音だけ下から上がる(ぴょこっとした感じ)
    };

    // 1つの音を out に足す
    void RenderNote(Stereo& out, const Instrument& ins, double midi, double startSec, double lenSec, double vel = 1.0)
    {
        const double hold = lenSec * ins.gate;
        const double total = hold + ins.release;  // 鳴らす長さ + 離してから消えるまで
        const size_t start = static_cast<size_t>(startSec * kRate);
        const size_t count = static_cast<size_t>(total * kRate) + 1;
        out.Grow(start + count + 1);
        const double baseMidi = midi + ins.octave * 12.0;
        const double gl = ins.gain * vel * std::sqrt(0.5 * (1.0 - ins.pan));
        const double gr = ins.gain * vel * std::sqrt(0.5 * (1.0 + ins.pan));
        OnePole lp; lp.SetCutoff(ins.lowpass);
        double phase = 0.0, phase2 = 0.0, phase3 = 0.0, phaseB = 0.0;
        for (size_t i = 0; i < count; i++)
        {
            const double t = i / static_cast<double>(kRate);
            // 高さ(揺れ・始めのぴょこっ)
            double m = baseMidi;
            if (ins.slide != 0.0) m -= ins.slide * std::exp(-t * 40.0);
            if (ins.vibratoDepth > 0.0 && t > ins.vibratoDelay) m += ins.vibratoDepth * std::sin(2.0 * kPi * ins.vibratoRate * (t - ins.vibratoDelay));
            const double f = MidiFreq(m);
            phase += f / kRate; phase2 += 2.0 * f / kRate; phase3 += 3.0 * f / kRate; phaseB += 2.76 * f / kRate;
            double s = Osc(ins.wave, phase, ins.duty);
            if (ins.partial2 > 0.0) s += ins.partial2 * std::sin(2.0 * kPi * phase2);
            if (ins.partial3 > 0.0) s += ins.partial3 * std::sin(2.0 * kPi * phase3);
            if (ins.partialBell > 0.0) s += ins.partialBell * std::sin(2.0 * kPi * phaseB) * std::exp(-t * 9.0);
            s = lp.Run(s);
            // 音の大きさの形(立ち上がり → 下がる → 保つ → 離す)
            double env;
            if (t < ins.attack) env = t / ins.attack;
            else if (ins.expDecay > 0.0) env = std::exp(-(t - ins.attack) * ins.expDecay);
            else env = ins.sustain + (1.0 - ins.sustain) * std::exp(-(t - ins.attack) / std::max(0.001, ins.decay));
            if (t > hold) env *= std::max(0.0, 1.0 - (t - hold) / ins.release);
            const double v = s * env;
            out.l[start + i] += static_cast<float>(v * gl);
            out.r[start + i] += static_cast<float>(v * gr);
        }
    }

    // ---------------------------------------------------------------
    // おもちゃのドラム
    // ---------------------------------------------------------------
    void AddMono(Stereo& out, size_t start, const Mono& m, double gain, double pan)
    {
        out.Grow(start + m.size() + 1);
        const double gl = gain * std::sqrt(0.5 * (1.0 - pan)), gr = gain * std::sqrt(0.5 * (1.0 + pan));
        for (size_t i = 0; i < m.size(); i++) { out.l[start + i] += static_cast<float>(m[i] * gl); out.r[start + i] += static_cast<float>(m[i] * gr); }
    }

    Mono Kick()  // どんっ(高い所から一気に下がる音。頭に「こっ」を足して、はっきり弾むように)
    {
        Mono m(static_cast<size_t>(0.2 * kRate));
        double phase = 0.0;
        for (size_t i = 0; i < m.size(); i++)
        {
            const double t = i / static_cast<double>(kRate);
            const double f = 52.0 + 220.0 * std::exp(-t * 45.0);
            phase += f / kRate;
            const double body = std::sin(2.0 * kPi * phase) * std::exp(-t * 11.0);
            const double click = Noise() * std::exp(-t * 600.0) * 0.5;  // 頭の「こっ」(1000分の数秒)
            m[i] = static_cast<float>(std::tanh((body + click) * 1.6));     // 少し飽和させて、太く
        }
        return m;
    }
    Mono Snare()  // ぱふっ(ざらっとした音と、軽い音の高さ)
    {
        Mono m(static_cast<size_t>(0.18 * kRate));
        OnePole lp; lp.SetCutoff(6000.0);
        double phase = 0.0;
        for (size_t i = 0; i < m.size(); i++)
        {
            const double t = i / static_cast<double>(kRate);
            phase += 220.0 / kRate;
            const double body = std::sin(2.0 * kPi * phase) * std::exp(-t * 30.0) * 0.5;
            const double noise = lp.Run(Noise()) * std::exp(-t * 22.0);
            m[i] = static_cast<float>(body + noise * 0.8);
        }
        return m;
    }
    Mono Hat(double len)  // ちっ(高い所だけのざらっとした音)
    {
        Mono m(static_cast<size_t>(len * kRate));
        double prev = 0.0;
        for (size_t i = 0; i < m.size(); i++)
        {
            const double t = i / static_cast<double>(kRate);
            const double n = Noise();
            const double hp = n - prev; prev = n;  // 低い所を抜く
            m[i] = static_cast<float>(hp * std::exp(-t * (len < 0.06 ? 70.0 : 25.0)) * 0.6);
        }
        return m;
    }
    Mono Clap()  // ぱんっ(短いざらっとした音を3回重ねる)
    {
        Mono m(static_cast<size_t>(0.2 * kRate));
        OnePole lp; lp.SetCutoff(5500.0);  // 明るめ(こもると眠たく聞こえる)
        for (size_t i = 0; i < m.size(); i++)
        {
            const double t = i / static_cast<double>(kRate);
            double env = std::exp(-t * 30.0);
            for (double off : { 0.0, 0.012, 0.024 }) if (t >= off) env = std::max(env, std::exp(-(t - off) * 120.0));
            m[i] = static_cast<float>(lp.Run(Noise()) * env);
        }
        return m;
    }

    // ---------------------------------------------------------------
    // 楽譜
    //   1つの欄が1ステップ(8分音符)。"c5" = 鳴らす、"-" = 前の音を伸ばす、"." = 休み、"c4+e4+g4" = 同時に鳴らす
    // ---------------------------------------------------------------
    struct NoteEvent { int midi; int step; int len; };

    std::vector<NoteEvent> ParseNotes(const std::string& text)
    {
        std::vector<NoteEvent> out;
        std::istringstream ss(text);
        std::string tok;
        int step = 0;
        std::vector<size_t> last;  // 前の欄で鳴らし始めた音(伸ばす時に使う)
        while (ss >> tok)
        {
            if (tok == "|") continue;  // 小節の区切り(読みやすくするためだけ)
            if (tok == "-") { for (size_t i : last) out[i].len++; }
            else if (tok == ".") { last.clear(); }
            else
            {
                last.clear();
                std::stringstream parts(tok);
                std::string p;
                while (std::getline(parts, p, '+')) { last.push_back(out.size()); out.push_back({ NoteMidi(p), step, 1 }); }
            }
            step++;
        }
        return out;
    }

    void RenderPart(Stereo& out, const Instrument& ins, const std::string& text, double stepSec, double startSec = 0.0, double vel = 1.0)
    {
        for (const NoteEvent& e : ParseNotes(text)) RenderNote(out, ins, e.midi, startSec + e.step * stepSec, e.len * stepSec, vel);
    }

    // 和音の名前 → 根音(MIDI)と、和音の音(根音からの半音)
    struct Chord { int root; std::vector<int> tones; };
    Chord ChordOf(const std::string& name)
    {
        static const std::map<char, int> kRoot = { { 'C', 0 }, { 'D', 2 }, { 'E', 4 }, { 'F', 5 }, { 'G', 7 }, { 'A', 9 }, { 'B', 11 } };
        int root = kRoot.at(name[0]);
        size_t i = 1;
        if (i < name.size() && name[i] == '#') { root++; i++; }
        else if (i < name.size() && name[i] == 'b') { root--; i++; }
        const bool minor = (i < name.size() && name[i] == 'm');
        return { root, minor ? std::vector<int>{ 0, 3, 7 } : std::vector<int>{ 0, 4, 7 } };
    }

    // 和音の並び(1つの欄 = 半小節 = 4ステップ)から、ベース・刻み・分散和音を作る
    std::vector<std::string> SplitWords(const std::string& s)
    {
        std::vector<std::string> v;
        std::istringstream ss(s);
        std::string w;
        while (ss >> w) if (w != "|") v.push_back(w);
        return v;
    }

    // ---------------------------------------------------------------
    // 仕上げ: こだま・ループのつなぎ目・音量
    // ---------------------------------------------------------------
    // 左右に交互に返ってくるこだま(遠くで鳴っている感じを少し足す)
    void PingPongDelay(Stereo& s, double delaySec, double feedback, double mix)
    {
        const size_t d = static_cast<size_t>(delaySec * kRate);
        std::vector<float> bufL(d, 0.0f), bufR(d, 0.0f);
        size_t idx = 0;
        for (size_t i = 0; i < s.size(); i++)
        {
            const float dl = bufL[idx], dr = bufR[idx];
            bufL[idx] = static_cast<float>(s.l[i] * 0.5 + s.r[i] * 0.5 + dr * feedback);  // 右から返った物を左へ
            bufR[idx] = static_cast<float>(dl * feedback);
            s.l[i] += static_cast<float>(dl * mix);
            s.r[i] += static_cast<float>(dr * mix);
            idx = (idx + 1) % d;
        }
    }

    // 曲の長さより後ろにはみ出た音(伸ばした音の終わり・こだま)を、曲の頭に重ねる。こうすると繰り返した時につなぎ目が切れない
    void WrapLoop(Stereo& s, size_t loopLen)
    {
        for (size_t i = loopLen; i < s.size(); i++) { s.l[i - loopLen] += s.l[i]; s.r[i - loopLen] += s.r[i]; }
        s.l.resize(loopLen); s.r.resize(loopLen);
    }

    // 大きい所だけを、やわらかく抑える(割れないように)
    void SoftClip(Stereo& s)
    {
        for (size_t i = 0; i < s.size(); i++) { s.l[i] = static_cast<float>(std::tanh(s.l[i] * 1.1) / std::tanh(1.1)); s.r[i] = static_cast<float>(std::tanh(s.r[i] * 1.1) / std::tanh(1.1)); }
    }

    // ---------------------------------------------------------------
    // 曲の部品(遅いと「眠たくなる」と言われたので、速く・明るく・弾むようにしている)
    // ---------------------------------------------------------------
    // ドラム: 1小節(16ステップ。16分音符)の型を、小節の数だけ並べる。
    //   k=どん(キック) s=ぱしっ(スネア) c=ぱんっ(手拍子) h=ちっ(短いハイハット) o=ちー(長め) .=休み
    //   キックを鳴らした時刻は kicks に足す(ほかの音を、キックに合わせて少し引っ込めるため)
    void Drums(Stereo& out, const std::vector<std::string>& bars, double step16, double gain, std::vector<double>* kicks = nullptr)
    {
        const Mono kick = Kick(), snare = Snare(), clap = Clap(), hat = Hat(0.04), openHat = Hat(0.16);
        for (size_t b = 0; b < bars.size(); b++)
        {
            const std::string& p = bars[b];
            for (size_t k = 0; k < p.size() && k < 16; k++)
            {
                const double t = ((b * 16) + k) * step16;
                const size_t at = static_cast<size_t>(t * kRate);
                switch (p[k])
                {
                case 'k': AddMono(out, at, kick, gain * 1.0, 0.0); if (kicks) kicks->push_back(t); break;
                case 's': AddMono(out, at, snare, gain * 0.55, 0.05); break;
                case 'c': AddMono(out, at, clap, gain * 0.6, -0.05); break;
                case 'h': AddMono(out, at, hat, gain * ((k % 2 == 1) ? 0.30 : 0.18), 0.3); break;  // 裏を強く(跳ねて聞こえる)
                case 'o': AddMono(out, at, openHat, gain * 0.25, 0.3); break;
                default: break;
                }
            }
        }
    }

    // キックが鳴るたびに、ほかの音を一瞬小さくして、すぐ戻す(曲全体が「ずん・ずん」と弾んで聞こえる)
    void PumpWithKicks(Stereo& music, const std::vector<double>& kicks, double depth, double recover)
    {
        std::vector<float> gain(music.size(), 1.0f);
        for (double t : kicks)
        {
            const size_t start = static_cast<size_t>(t * kRate);
            const size_t len = static_cast<size_t>(0.25 * kRate);
            for (size_t i = 0; i < len && start + i < gain.size(); i++)
            {
                const double g = 1.0 - depth * std::exp(-(i / static_cast<double>(kRate)) * recover);
                gain[start + i] = std::min(gain[start + i], static_cast<float>(g));
            }
        }
        for (size_t i = 0; i < music.size(); i++) { music.l[i] *= gain[i]; music.r[i] *= gain[i]; }
    }

    void MixInto(Stereo& dst, const Stereo& src)
    {
        dst.Grow(src.size());
        for (size_t i = 0; i < src.size(); i++) { dst.l[i] += src.l[i]; dst.r[i] += src.r[i]; }
    }

    // 主旋律: 少し高さをずらした四角の波を2本重ねて、厚みのある明るい音にする(1本だと細く・さみしく聞こえる)
    void RenderLead(Stereo& out, const Instrument& ins, const std::string& melody, double step8)
    {
        Instrument a = ins, b = ins;
        a.pan = ins.pan - 0.25; b.pan = ins.pan + 0.25;
        b.duty = (ins.duty < 0.4) ? 0.5 : 0.25;
        for (const NoteEvent& e : ParseNotes(melody))
        {
            RenderNote(out, a, e.midi - 0.06, e.step * step8, e.len * step8);  // 6セント低く
            RenderNote(out, b, e.midi + 0.06, e.step * step8, e.len * step8);  // 6セント高く
        }
    }

    // ベース(8分): 1小節を「根音 . 上 根音 . 根音 上 .」で跳ねさせる
    void BassBounce(Stereo& out, const Instrument& ins, const std::vector<std::string>& halfBars, double step8, int octaveBase)
    {
        static const int kPattern[8] = { 0, -1, 12, 0, -1, 0, 12, -1 };  // -1 = 休み
        for (size_t h = 0; h < halfBars.size(); h += 2)
        {
            for (int k = 0; k < 8; k++)
            {
                if (kPattern[k] < 0) continue;
                const Chord c = ChordOf(halfBars[std::min(h + (k >= 4 ? 1 : 0), halfBars.size() - 1)]);
                RenderNote(out, ins, (octaveBase + 1) * 12 + c.root + kPattern[k], (h * 4 + k) * step8, step8, kPattern[k] == 12 ? 0.8 : 1.0);
            }
        }
    }
    // 刻み: 8分の裏に、和音を短く「ちゃっ」(元気な刻み)
    void OffbeatStabs(Stereo& out, const Instrument& ins, const std::vector<std::string>& halfBars, double step8, int octaveBase)
    {
        for (size_t h = 0; h < halfBars.size(); h++)
        {
            const Chord c = ChordOf(halfBars[h]);
            for (int k : { 1, 3 })
                for (int tone : c.tones) RenderNote(out, ins, (octaveBase + 1) * 12 + c.root + tone, (h * 4 + k) * step8, step8, 0.8);
        }
    }
    // キラキラ: 16分で、和音の音を上がって下がる(鉄琴で小さく)
    //   firstHalf〜endHalf の半小節だけ鳴らす(曲の一部だけ大きくしたい時のため)
    void Sparkle(Stereo& out, const Instrument& ins, const std::vector<std::string>& halfBars, double step16, int octaveBase,
                 size_t firstHalf = 0, size_t endHalf = SIZE_MAX)
    {
        static const int kOrder[8] = { 0, 1, 2, 3, 2, 1, 0, 1 };  // 根音・3度・5度・1オクターブ上…
        for (size_t h = firstHalf; h < halfBars.size() && h < endHalf; h++)
        {
            const Chord c = ChordOf(halfBars[h]);
            const int tones[4] = { c.tones[0], c.tones[1], c.tones[2], 12 };
            for (int k = 0; k < 8; k++)
                RenderNote(out, ins, (octaveBase + 1) * 12 + c.root + tones[kOrder[k]], (h * 8 + k) * step16, step16);
        }
    }
    // おもちゃの笛: 区切りの前に、下からひゅーっと上がる(盛り上げる)
    void WhistleUp(Stereo& out, double startSec, double dur, double f0, double f1, double gain)
    {
        const size_t start = static_cast<size_t>(startSec * kRate), n = static_cast<size_t>(dur * kRate);
        out.Grow(start + n + 1);
        double phase = 0.0;
        for (size_t i = 0; i < n; i++)
        {
            const double u = i / static_cast<double>(n);
            phase += f0 * std::pow(f1 / f0, u) * (1.0 + 0.01 * std::sin(2.0 * kPi * 7.0 * i / kRate)) / kRate;
            const double v = std::sin(2.0 * kPi * phase) * std::sin(kPi * u) * gain;
            out.l[start + i] += static_cast<float>(v); out.r[start + i] += static_cast<float>(v);
        }
    }
    // ざーっと上がっていく音(盛り上がる所の前)
    void NoiseRiser(Stereo& out, double startSec, double dur, double gain)
    {
        const size_t start = static_cast<size_t>(startSec * kRate), n = static_cast<size_t>(dur * kRate);
        out.Grow(start + n + 1);
        OnePole lp;
        for (size_t i = 0; i < n; i++)
        {
            const double u = i / static_cast<double>(n);
            lp.SetCutoff(500.0 * std::pow(16.0, u));
            const double v = lp.Run(Noise()) * u * u * gain;
            out.l[start + i] += static_cast<float>(v); out.r[start + i] += static_cast<float>(v);
        }
    }

    // 曲を仕上げて書く: 楽器の音(music)をキックで弾ませてからドラムと混ぜ、こだま・はみ出た音を頭へ重ね・大きさ
    void FinishSong(Stereo& music, Stereo& drums, const std::vector<double>& kicks, size_t loopLen, double step8, const fs::path& path)
    {
        const size_t total = loopLen + static_cast<size_t>(3.0 * kRate);  // こだまが鳴り終わるまでの分
        music.Grow(total); drums.Grow(total);
        PingPongDelay(music, step8 * 3.0, 0.25, 0.16);
        // キックで弾ませる(繰り返した時の頭のキックも効くよう、ループの長さの後ろにも同じ時刻を足しておく)
        std::vector<double> allKicks = kicks;
        for (double t : kicks) allKicks.push_back(t + loopLen / static_cast<double>(kRate));
        PumpWithKicks(music, allKicks, 0.35, 14.0);
        MixInto(music, drums);
        WrapLoop(music, loopLen);
        Normalize(music.l, &music.r, 0.85f);
        SoftClip(music);
        NormalizeRms(music.l, &music.r, TargetRms(path.stem().string()), 0.89f);  // 前の曲と同じ平均の大きさに
        WriteWav(path, music.l, &music.r);
    }

    // 楽器(3曲で共通の音色)
    Instrument LeadSquare(double gain, double pan)  // 主旋律: 明るい四角の波。鳴らし始めにぴょこっ、伸ばすと揺れる
    {
        Instrument i;
        i.wave = Wave::Square; i.duty = 0.25; i.gain = gain; i.lowpass = 9000.0;
        i.attack = 0.002; i.decay = 0.08; i.sustain = 0.7; i.release = 0.04; i.gate = 0.7;
        i.vibratoDepth = 0.15; i.vibratoRate = 6.5; i.vibratoDelay = 0.12; i.slide = 0.5; i.pan = pan;
        return i;
    }
    Instrument Glock(double gain, double pan, double octave)  // 鉄琴(キラキラ)
    {
        Instrument i;
        i.wave = Wave::Sine; i.partialBell = 0.6; i.partial2 = 0.3; i.expDecay = 9.0;
        i.attack = 0.001; i.release = 0.15; i.gain = gain; i.gate = 1.0; i.octave = octave; i.pan = pan;
        return i;
    }
    Instrument BassTri(double gain)  // ベース: 三角の波に少し四角の波を混ぜて、輪郭をはっきり
    {
        Instrument i;
        i.wave = Wave::Triangle; i.partial2 = 0.15; i.gain = gain;
        i.attack = 0.002; i.decay = 0.07; i.sustain = 0.6; i.release = 0.03; i.gate = 0.65;
        return i;
    }
    Instrument Stab(double gain, double pan)  // 刻み: 短い四角の波の和音
    {
        Instrument i;
        i.wave = Wave::Square; i.duty = 0.5; i.gain = gain; i.lowpass = 4500.0;
        i.attack = 0.002; i.decay = 0.05; i.sustain = 0.25; i.release = 0.03; i.gate = 0.45; i.pan = pan;
        return i;
    }

    // ---------------------------------------------------------------
    // 曲1: タイトル(ハ長調・150BPM。「さあパーティーが始まるよ」の元気でかわいい曲)
    // ---------------------------------------------------------------
    void MakeTitle(const fs::path& dir)
    {
        const double step8 = 60.0 / 150.0 / 2.0, step16 = step8 / 2.0;
        const std::string chords =
            "C C G G Am Am F F C C G G F G C C "
            "F F G G Em Em Am Am F F G G C C C C";
        const std::string melody =
            // A: ぴょこぴょこ跳ねる主題
            "c6 . g5 . e5 g5 c6 . | d6 . b5 . g5 b5 d6 . | e6 . c6 . a5 c6 e6 d6 | c6 . a5 . f5 a5 c6 . "
            "e6 . e6 g6 . e6 c6 . | d6 . d6 g6 . d6 b5 . | c6 . a5 c6 d6 . b5 d6 | c6 - e6 - g6 - c7 . "
            // B: 上がっていって盛り上がる
            "a5 c6 f6 . a5 c6 f6 . | b5 d6 g6 . b5 d6 g6 . | g6 . e6 . b5 . e6 g6 | a6 . e6 . c6 . e6 a6 "
            "a6 g6 f6 . c6 . f6 . | g6 f6 d6 . b5 . d6 g6 | e6 . c6 . g5 c6 e6 g6 | c7 - - - . . . . ";
        const auto halfBars = SplitWords(chords);
        const size_t bars = halfBars.size() / 2;
        const size_t loopLen = static_cast<size_t>(bars * 8 * step8 * kRate);
        Stereo music(loopLen), drums(loopLen);

        RenderLead(music, LeadSquare(0.11, -0.05), melody, step8);
        RenderPart(music, Glock(0.07, 0.3, 1.0), melody, step8);  // 主旋律を1オクターブ上の鉄琴でも鳴らしてキラキラ
        Sparkle(music, Glock(0.05, -0.35, 0.0), halfBars, step16, 5);
        BassBounce(music, BassTri(0.42), halfBars, step8, 2);
        OffbeatStabs(music, Stab(0.05, 0.2), halfBars, step8, 4);
        WhistleUp(music, (8 * 8 - 4) * step8, 4 * step8, 500.0, 1600.0, 0.12);  // A の終わりに「ひゅーっ」

        std::vector<double> kicks;
        std::vector<std::string> kickBars, clapBars, hatBars;
        for (size_t b = 0; b < bars; b++)
        {
            kickBars.push_back("k...k...k...k...");                                       // どん・どん・どん・どん
            clapBars.push_back((b % 8 == 7) ? "....c...c.c.cccc" : "....c.......c...");  // 2・4拍に手拍子(8小節ごとにつなぎ)
            hatBars.push_back("hhohhhohhhohhhoh");                                        // 16分のハイハット(裏に「ちー」)
        }
        Drums(drums, kickBars, step16, 0.7, &kicks);
        Drums(drums, clapBars, step16, 0.7);
        Drums(drums, hatBars, step16, 0.6);
        FinishSong(music, drums, kicks, loopLen, step8, dir / "title.wav");
    }

    // ---------------------------------------------------------------
    // 曲2: ロビー(ヘ長調・124BPM。待っている間も楽しい、ぽんぽん弾む曲)
    // ---------------------------------------------------------------
    void MakeLobby(const fs::path& dir)
    {
        const double step8 = 60.0 / 124.0 / 2.0, step16 = step8 / 2.0;
        const std::string chords =
            "F F Dm Dm Bb Bb C C F F Dm Dm Gm C F F "
            "F F Dm Dm Bb Bb C C F F Dm Dm Gm C F F";
        const std::string melody =
            "c6 . a5 . f5 a5 c6 . | d6 . a5 . f5 a5 d6 . | f6 . d6 . bb5 d6 f6 . | e6 . c6 . g5 . c6 e6 "
            "f6 e6 f6 . c6 . a5 . | d6 c6 d6 . a5 . f5 . | g5 bb5 d6 . e6 . g6 . | f6 - . . c6 . f6 . "
            "a6 . f6 . c6 f6 a6 . | a6 . f6 . d6 f6 a6 . | bb6 . f6 . d6 f6 bb6 . | g6 . e6 . c6 . e6 g6 "
            "a6 g6 a6 . f6 . c6 . | f6 e6 f6 . d6 . a5 . | bb5 d6 g6 . c6 e6 g6 . | f6 - - - . . . . ";
        const auto halfBars = SplitWords(chords);
        const size_t bars = halfBars.size() / 2;
        const size_t loopLen = static_cast<size_t>(bars * 8 * step8 * kRate);
        Stereo music(loopLen), drums(loopLen);

        Instrument marimba;  // マリンバ(丸い音をぽんっと短く。オルゴールより歯切れよく)
        marimba.wave = Wave::Sine; marimba.partial3 = 0.15; marimba.partialBell = 0.25; marimba.expDecay = 12.0;
        marimba.attack = 0.001; marimba.release = 0.08; marimba.gain = 0.22; marimba.gate = 1.0; marimba.pan = -0.15;
        RenderPart(music, marimba, melody, step8);
        Instrument pluck = LeadSquare(0.06, 0.2);  // 同じ旋律を、短い四角の波で重ねて輪郭を出す
        pluck.gate = 0.35; pluck.vibratoDepth = 0.0; pluck.slide = 0.3;
        RenderPart(music, pluck, melody, step8);
        Sparkle(music, Glock(0.04, 0.35, 0.0), halfBars, step16, 5);
        BassBounce(music, BassTri(0.4), halfBars, step8, 2);
        OffbeatStabs(music, Stab(0.045, -0.2), halfBars, step8, 4);

        std::vector<double> kicks;
        std::vector<std::string> kickBars, clapBars, hatBars;
        for (size_t b = 0; b < bars; b++)
        {
            kickBars.push_back("k.....k.k.......");       // どん・・・どん・どん(ゆるく跳ねる)
            clapBars.push_back((b % 8 == 7) ? "....c.......c.cc" : "....c.......c...");
            hatBars.push_back("h.hhh.hhh.hhh.hh");          // シェイカーのような刻み
        }
        Drums(drums, kickBars, step16, 0.55, &kicks);
        Drums(drums, clapBars, step16, 0.5);
        Drums(drums, hatBars, step16, 0.45);
        FinishSong(music, drums, kicks, loopLen, step8, dir / "lobby.wav");
    }

    // ---------------------------------------------------------------
    // 曲3: 試合中(ト長調・165BPM。走って撃ち合う、元気いっぱいの曲)
    // ---------------------------------------------------------------
    void MakeMatch(const fs::path& dir)
    {
        const double step8 = 60.0 / 165.0 / 2.0, step16 = step8 / 2.0;
        const std::string chords =
            "G G D D Em Em C C G G D D Em Em C D "      // A
            "C C D D Bm Bm Em Em C C D D G G G G "      // B
            "Em Em C C G G D D Em Em C C D D D D";      // C(主旋律は休み、キラキラと手拍子 → 最後に盛り上げて A へ)
        const std::string melody =
            // A
            "b5 . d6 . g6 . d6 b5 | a5 . d6 . f#6 . d6 a5 | g5 . b5 . e6 . g6 e6 | e6 d6 c6 . g5 . c6 . "
            "b5 . d6 . g6 a6 b6 . | a6 . f#6 . d6 e6 f#6 . | g6 f#6 e6 . b5 . e6 . | c6 . e6 . d6 . f#6 a6 "
            // B
            "g6 . e6 g6 c7 . g6 e6 | f#6 . d6 f#6 a6 . f#6 d6 | d6 . b5 d6 f#6 . d6 b5 | e6 . g6 . b6 . g6 e6 "
            "c7 b6 g6 . e6 g6 c7 . | a6 . f#6 a6 d7 . a6 f#6 | g6 . d6 . b5 . d6 g6 | g6 - - - . . . . "
            // C
            ". . . . . . . . | . . . . . . . . | . . . . . . . . | . . . . . . . . "
            ". . . . . . . . | . . . . . . . . | b5 b5 d6 d6 e6 e6 f#6 f#6 | g6 g6 a6 a6 b6 b6 d7 d7 ";
        const auto halfBars = SplitWords(chords);
        const size_t bars = halfBars.size() / 2;
        const size_t loopLen = static_cast<size_t>(bars * 8 * step8 * kRate);
        Stereo music(loopLen), drums(loopLen);

        RenderLead(music, LeadSquare(0.11, -0.05), melody, step8);
        RenderPart(music, Glock(0.06, 0.3, 1.0), melody, step8);
        // キラキラ: A・B は小さく、C は大きく(主旋律の代わりに目立たせる)
        Sparkle(music, Glock(0.045, -0.35, 0.0), halfBars, step16, 5, 0, 32);
        Sparkle(music, Glock(0.09, -0.2, 0.0), halfBars, step16, 5, 32);
        Instrument bass = BassTri(0.42);  // 8分で刻む元気なベース(根音と1オクターブ上を交互に)
        for (size_t h = 0; h < halfBars.size(); h++)
        {
            const int root = 36 + ChordOf(halfBars[h]).root;
            for (int k = 0; k < 4; k++) RenderNote(music, bass, root + ((k % 2 == 1) ? 12 : 0), (h * 4 + k) * step8, step8, (k % 2 == 1) ? 0.8 : 1.0);
        }
        OffbeatStabs(music, Stab(0.05, 0.2), halfBars, step8, 4);
        NoiseRiser(music, (22 * 8) * step8, 16 * step8, 0.08);                    // C の最後の2小節で「ざーっ」
        WhistleUp(music, (8 * 8 - 4) * step8, 4 * step8, 600.0, 1800.0, 0.10);    // A の終わりに「ひゅーっ」

        std::vector<double> kicks;
        std::vector<std::string> kickBars, snareBars, hatBars;
        for (size_t b = 0; b < bars; b++)
        {
            const bool fill = (b % 8 == 7);
            const bool breakdown = (b >= 16 && b < 22);  // C の前半はキックを減らして、ひと息つく
            kickBars.push_back(breakdown ? "k.......k......." : "k...k...k...k...");
            snareBars.push_back(fill ? "....s...s.s.ssss" : (breakdown ? "....c.......c..." : "....s.......s..."));
            hatBars.push_back(breakdown ? "h.h.h.h.h.h.h.h." : "hhohhhohhhohhhoh");
        }
        Drums(drums, kickBars, step16, 0.7, &kicks);
        Drums(drums, snareBars, step16, 0.7);
        Drums(drums, hatBars, step16, 0.6);
        FinishSong(music, drums, kicks, loopLen, step8, dir / "match.wav");
    }

    // ---------------------------------------------------------------
    // 効果音の道具
    // ---------------------------------------------------------------
    struct Se
    {
        Mono m;
        explicit Se(double sec) : m(static_cast<size_t>(sec * kRate), 0.0f) {}
    };

    // 高さを f0 → f1 へ(音程が自然に聞こえるよう、掛け算で)動かしながら鳴らす。
    // shape: 大きさの形(0〜1 の時間 → 0〜1 の大きさ)
    void Sweep(Se& se, double t0, double dur, double f0, double f1, Wave w, double duty, double gain,
               const std::function<double(double)>& shape, double vibDepth = 0.0, double vibRate = 0.0, double lowpass = 0.0)
    {
        const size_t start = static_cast<size_t>(t0 * kRate), n = static_cast<size_t>(dur * kRate);
        if (se.m.size() < start + n) se.m.resize(start + n, 0.0f);
        OnePole lp; lp.SetCutoff(lowpass);
        double phase = 0.0;
        for (size_t i = 0; i < n; i++)
        {
            const double u = i / static_cast<double>(n);
            double f = f0 * std::pow(f1 / f0, u);
            if (vibDepth > 0.0) f *= std::pow(2.0, vibDepth / 12.0 * std::sin(2.0 * kPi * vibRate * i / kRate));
            phase += f / kRate;
            se.m[start + i] += static_cast<float>(lp.Run(Osc(w, phase, duty)) * gain * shape(u));
        }
    }
    // ざらっとした音(風・はじける音)。cutoff の高さより上をやわらげる。hp=true なら低い所も抜く
    void NoiseBurst(Se& se, double t0, double dur, double gain, double cutoff0, double cutoff1, const std::function<double(double)>& shape, bool hp = false)
    {
        const size_t start = static_cast<size_t>(t0 * kRate), n = static_cast<size_t>(dur * kRate);
        if (se.m.size() < start + n) se.m.resize(start + n, 0.0f);
        OnePole lp;
        double prev = 0.0;
        for (size_t i = 0; i < n; i++)
        {
            const double u = i / static_cast<double>(n);
            lp.SetCutoff(cutoff0 * std::pow(cutoff1 / cutoff0, u));
            double x = Noise();
            if (hp) { const double y = x - prev; prev = x; x = y; }
            se.m[start + i] += static_cast<float>(lp.Run(x) * gain * shape(u));
        }
    }
    // 鉄琴・鈴の音(整数でない倍音で、金属っぽい「きん」)
    void Bell(Se& se, double t0, double freq, double dur, double gain, double decay = 7.0)
    {
        const size_t start = static_cast<size_t>(t0 * kRate), n = static_cast<size_t>(dur * kRate);
        if (se.m.size() < start + n) se.m.resize(start + n, 0.0f);
        for (size_t i = 0; i < n; i++)
        {
            const double t = i / static_cast<double>(kRate);
            const double att = std::min(1.0, t / 0.001);
            const double s = std::sin(2.0 * kPi * freq * t) + 0.5 * std::sin(2.0 * kPi * freq * 2.76 * t) * std::exp(-t * 10.0)
                           + 0.3 * std::sin(2.0 * kPi * freq * 5.4 * t) * std::exp(-t * 18.0);
            se.m[start + i] += static_cast<float>(s * att * std::exp(-t * decay) * gain);
        }
    }
    // はずむ音(ぼよん・びよよん)。三角の波で、高さが揺れながら落ち着く
    void Boing(Se& se, double t0, double dur, double f0, double f1, double wobbleRate, double wobbleDepth, double gain)
    {
        const size_t start = static_cast<size_t>(t0 * kRate), n = static_cast<size_t>(dur * kRate);
        if (se.m.size() < start + n) se.m.resize(start + n, 0.0f);
        double phase = 0.0;
        for (size_t i = 0; i < n; i++)
        {
            const double u = i / static_cast<double>(n), t = i / static_cast<double>(kRate);
            const double f = f0 * std::pow(f1 / f0, u) * (1.0 + wobbleDepth * std::exp(-t * 5.0) * std::sin(2.0 * kPi * wobbleRate * t));
            phase += f / kRate;
            const double env = std::min(1.0, t / 0.002) * std::pow(1.0 - u, 1.2);
            se.m[start + i] += static_cast<float>((Osc(Wave::Triangle, phase, 0.5) + 0.25 * Osc(Wave::Square, phase, 0.5)) * env * gain);
        }
    }
    // 音の高さを順に鳴らす(きらりん・ファンファーレ)
    void BellArp(Se& se, double t0, const std::vector<std::string>& notes, double interval, double dur, double gain, double decay = 7.0)
    {
        for (size_t i = 0; i < notes.size(); i++) Bell(se, t0 + i * interval, MidiFreq(NoteMidi(notes[i])), dur, gain, decay);
    }
    // 四角の波で音の高さを順に(ピコピコのファンファーレ)
    void SquareArp(Se& se, double t0, const std::vector<std::string>& notes, double interval, double noteLen, double gain, double duty = 0.25)
    {
        for (size_t i = 0; i < notes.size(); i++)
        {
            const double f = MidiFreq(NoteMidi(notes[i]));
            Sweep(se, t0 + i * interval, noteLen, f, f, Wave::Square, duty, gain, [](double u) { return std::min(1.0, u * 50.0) * (1.0 - u * 0.6); }, 0.0, 0.0, 9000);
        }
    }
    // 鳴り始めの「ちっ」(歯切れよく聞こえるよう、ごく短いざらっとした音を頭に足す)
    void Click(Se& se, double t0, double gain) { NoiseBurst(se, t0, 0.004, gain, 9000, 9000, [](double u) { return 1.0 - u; }, true); }

    // 大きさの形
    double Pluck(double u) { return std::min(1.0, u * 80.0) * std::pow(1.0 - u, 2.0); }       // ぽんっと鳴って消える
    double Hump(double u) { return std::sin(kPi * u); }                                       // ふくらんで消える
    double Flat(double u) { return std::min(1.0, u * 40.0) * std::min(1.0, (1.0 - u) * 15.0); }  // ほぼ一定(始めと終わりだけなめらかに)
    double Decay(double u) { return std::min(1.0, u * 100.0) * std::exp(-u * 4.0); }          // すぐ立ち上がって、ゆっくり消える
    double Snap(double u) { return std::min(1.0, u * 150.0) * std::pow(1.0 - u, 3.0); }        // ぱっと鳴ってすぐ消える(歯切れよく)

    void SaveSe(const fs::path& dir, const char* name, Se& se)
    {
        // 終わりの0.005秒をなめらかに0へ(プツッと鳴らないように)
        const size_t fade = std::min<size_t>(se.m.size(), static_cast<size_t>(0.005 * kRate));
        for (size_t i = 0; i < fade; i++) se.m[se.m.size() - 1 - i] *= static_cast<float>(i / static_cast<double>(fade));
        NormalizeRms(se.m, nullptr, TargetRms(name), 0.95f);  // 前の音と同じ平均の大きさに
        WriteWav(dir / (std::string(name) + ".wav"), se.m, nullptr);
    }

    // ---------------------------------------------------------------
    // 効果音(34個。名前はゲームの効果音の表 SoundManager.cpp の kSeInfo と同じ)。
    // 丸い波ばかりだと眠たく聞こえるので、四角・三角の波を中心にし、頭に「ちっ」を足して、余韻を短くしている
    // ---------------------------------------------------------------
    void MakeSe(const fs::path& dir)
    {
        // メニュー
        { Se s(0.035); Sweep(s, 0, 0.035, 1900, 2500, Wave::Square, 0.25, 0.8, Snap, 0, 0, 8000); SaveSe(dir, "ui_hover", s); }                      // ぴっ
        { Se s(0.08); Click(s, 0, 0.5); Sweep(s, 0, 0.06, 700, 1500, Wave::Triangle, 0.5, 1.0, Snap); Sweep(s, 0.02, 0.05, 2100, 2100, Wave::Square, 0.25, 0.3, Snap, 0, 0, 8000); SaveSe(dir, "ui_click", s); }  // ぽんっ
        // 撃つ
        { Se s(0.11); Click(s, 0, 0.6); Sweep(s, 0, 0.1, 2600, 700, Wave::Square, 0.25, 0.8, Pluck, 0, 0, 9000); Sweep(s, 0, 0.06, 900, 450, Wave::Triangle, 0.5, 0.5, Pluck); SaveSe(dir, "fire", s); }  // ぴゅっ!
        { Se s(0.32); Click(s, 0, 0.7); Sweep(s, 0, 0.28, 2000, 420, Wave::Square, 0.125, 0.7, Decay, 0.6, 16, 9000); Sweep(s, 0, 0.1, 170, 55, Wave::Sine, 0.5, 1.0, Pluck); Bell(s, 0, 2093, 0.2, 0.3, 14); SaveSe(dir, "fire_charged", s); }  // ぴゅいーん!+どすっ
        { Se s(0.16); Click(s, 0, 0.4); Sweep(s, 0, 0.06, 500, 1100, Wave::Triangle, 0.5, 1.0, Hump); Sweep(s, 0.05, 0.1, 1100, 800, Wave::Square, 0.25, 0.4, Pluck, 0, 0, 7000); SaveSe(dir, "fire_arc", s); }  // ぽんっ(上がる)
        // 溜め(繰り返し): 0.5秒で、どの音もちょうど割り切れる回数だけ揺れるので、繰り返してもつなぎ目が無い。
        // 四角い波に近い音(奇数倍の音を重ねる)を、細かく震わせて「ういーん」と溜まっていく感じに
        {
            Se s(0.5);
            for (size_t i = 0; i < s.m.size(); i++)
            {
                const double t = i / static_cast<double>(kRate);
                const double trem = 0.7 + 0.3 * std::sin(2.0 * kPi * 16.0 * t);  // 16回/秒(0.5秒で8回)
                double v = 0.0;
                for (int h = 1; h <= 7; h += 2) v += std::sin(2.0 * kPi * 660.0 * h * t) / h;  // 660Hz の奇数倍(0.5秒で割り切れる)
                v += 0.3 * std::sin(2.0 * kPi * 1320.0 * t);
                s.m[i] = static_cast<float>(v * trem);
            }
            NormalizeRms(s.m, nullptr, TargetRms("charge_loop"), 0.95f);
            WriteWav(dir / "charge_loop.wav", s.m, nullptr);  // (終わりを0へ寄せない。繰り返して鳴らすため)
        }
        { Se s(0.4); SquareArp(s, 0, { "c6", "e6", "g6", "c7" }, 0.045, 0.06, 0.4); BellArp(s, 0.13, { "c7", "g7" }, 0.05, 0.25, 0.5, 10); SaveSe(dir, "charge_ready", s); }  // ぴぴぴぴ・きらりん!
        // 込める・持ち替え
        { Se s(0.18); Click(s, 0, 0.9); Sweep(s, 0, 0.03, 1500, 1200, Wave::Square, 0.5, 0.5, Snap, 0, 0, 6000); Click(s, 0.09, 0.9); Sweep(s, 0.09, 0.04, 2000, 1600, Wave::Square, 0.5, 0.5, Snap, 0, 0, 6000); SaveSe(dir, "reload", s); }  // かちっ・かちゃっ
        { Se s(0.16); Sweep(s, 0, 0.06, 1568, 1568, Wave::Square, 0.25, 0.7, Snap, 0, 0, 9000); Sweep(s, 0.06, 0.1, 2093, 2093, Wave::Square, 0.25, 0.8, Pluck, 0, 0, 9000); SaveSe(dir, "reload_done", s); }  // ぴこん!
        { Se s(0.11); Click(s, 0, 0.6); Sweep(s, 0, 0.09, 450, 1500, Wave::Square, 0.25, 0.7, Hump, 0, 0, 7000); NoiseBurst(s, 0, 0.06, 0.4, 5000, 9000, Hump, true); SaveSe(dir, "weapon_switch", s); }  // しゃきっ
        { Se s(0.12); Sweep(s, 0, 0.045, 1400, 1400, Wave::Square, 0.25, 0.6, Snap, 0, 0, 9000); Sweep(s, 0.055, 0.05, 1900, 1900, Wave::Square, 0.25, 0.6, Snap, 0, 0, 9000); SaveSe(dir, "shot_mode", s); }  // ぴぴっ
        // 盾
        { Se s(0.13); Click(s, 0, 0.4); Sweep(s, 0, 0.1, 500, 950, Wave::Triangle, 0.5, 1.0, Hump); Bell(s, 0.02, 2637, 0.1, 0.25, 20); SaveSe(dir, "guard_up", s); }  // しゃきん
        { Se s(0.22); Click(s, 0, 0.6); Boing(s, 0, 0.22, 330, 280, 34, 0.3, 1.0); SaveSe(dir, "block", s); }  // ぼよんっ
        { Se s(0.5); Click(s, 0, 0.8); Bell(s, 0, 1760, 0.45, 0.9, 9); Sweep(s, 0, 0.08, 3520, 3520, Wave::Square, 0.25, 0.35, Snap, 0, 0, 10000); BellArp(s, 0.06, { "e7", "a7", "e8" }, 0.04, 0.2, 0.3, 14); SaveSe(dir, "parry", s); }  // きんっ!きらら
        { Se s(0.4); Click(s, 0, 0.9); NoiseBurst(s, 0, 0.14, 1.0, 10000, 2500, Decay, true); SquareArp(s, 0.02, { "g6", "d6", "b5", "g5" }, 0.045, 0.05, 0.4); SaveSe(dir, "shield_break", s); }  // ぱりーん!
        // 突進
        { Se s(0.26); NoiseBurst(s, 0, 0.24, 0.8, 1200, 7000, Hump, true); Sweep(s, 0, 0.22, 250, 900, Wave::Square, 0.25, 0.4, Hump, 0, 0, 5000); SaveSe(dir, "tackle_start", s); }  // ぶーんっ
        { Se s(0.22); Click(s, 0, 0.8); Sweep(s, 0, 0.1, 200, 60, Wave::Sine, 0.5, 1.0, Pluck); Boing(s, 0.01, 0.2, 620, 480, 24, 0.25, 0.6); SaveSe(dir, "tackle_hit", s); }  // どかっ!ぽよん
        { Se s(0.25); SquareArp(s, 0, { "g6", "c7" }, 0.07, 0.09, 0.6); Bell(s, 0.07, 2093, 0.18, 0.3, 14); SaveSe(dir, "tackle_ready", s); }  // ぴんっ!
        // 当たった・当てた
        { Se s(0.07); Click(s, 0, 0.5); Sweep(s, 0, 0.06, 1800, 2200, Wave::Square, 0.25, 0.8, Snap, 0, 0, 9000); SaveSe(dir, "hit_confirm", s); }  // ぴっ!
        { Se s(0.06); Click(s, 0, 0.5); Sweep(s, 0, 0.05, 850, 650, Wave::Triangle, 0.5, 1.0, Snap); SaveSe(dir, "block_confirm", s); }  // ぽくっ
        { Se s(0.16); Click(s, 0, 0.6); Sweep(s, 0, 0.15, 1300, 380, Wave::Square, 0.25, 0.7, Pluck, 0.4, 22, 8000); SaveSe(dir, "hurt", s); }  // ぴゅっ(下がる)
        { Se s(0.55); Sweep(s, 0, 0.5, 1600, 220, Wave::Triangle, 0.5, 1.0, Decay, 0.5, 11); Sweep(s, 0, 0.5, 1600, 220, Wave::Square, 0.25, 0.15, Decay, 0.5, 11, 5000); SaveSe(dir, "down", s); }  // ひゅるるるっ
        { Se s(0.5); SquareArp(s, 0, { "c6", "e6", "g6" }, 0.06, 0.06, 0.5); Sweep(s, 0.18, 0.3, 1047, 1047, Wave::Square, 0.25, 0.5, Decay, 0.25, 8, 9000); BellArp(s, 0.18, { "c7", "e7" }, 0.0, 0.3, 0.3, 8); SaveSe(dir, "kill", s); }  // ぱぱぱぱーん!
        { Se s(0.15); NoiseBurst(s, 0, 0.14, 0.9, 2500, 9000, Hump, true); Sweep(s, 0, 0.12, 500, 1300, Wave::Triangle, 0.5, 0.35, Hump); SaveSe(dir, "dash", s); }  // しゅっ!
        { Se s(0.09); Click(s, 0, 0.7); Sweep(s, 0, 0.08, 260, 110, Wave::Triangle, 0.5, 1.0, Snap); SaveSe(dir, "impact", s); }  // とすっ
        // 試合の進み
        { Se s(0.14); Sweep(s, 0, 0.13, 988, 988, Wave::Square, 0.25, 0.7, Pluck, 0, 0, 9000); Bell(s, 0, 1976, 0.13, 0.25, 16); SaveSe(dir, "countdown", s); }  // ぴっ
        { Se s(0.6); Click(s, 0, 0.6); Sweep(s, 0, 0.5, 1976, 1976, Wave::Square, 0.25, 0.5, Decay, 0.2, 7, 9000); SquareArp(s, 0, { "c6", "g6" }, 0.0, 0.4, 0.3, 0.5); BellArp(s, 0, { "b6", "d7", "g7" }, 0.03, 0.5, 0.3, 6); SaveSe(dir, "go", s); }  // ぴーん!
        { Se s(0.03); Sweep(s, 0, 0.03, 2200, 2200, Wave::Square, 0.25, 0.8, Snap, 0, 0, 9000); SaveSe(dir, "capture_tick", s); }  // ちっ
        {   // 勝ち: ぱっぱらぱっぱっぱーん!
            Se s(1.3);
            SquareArp(s, 0, { "c6", "c6", "e6", "g6" }, 0.1, 0.08, 0.5);
            Sweep(s, 0.4, 0.8, 1047, 1047, Wave::Square, 0.25, 0.5, Decay, 0.2, 7, 9000);
            Sweep(s, 0.4, 0.8, 1319, 1319, Wave::Square, 0.5, 0.3, Decay, 0.2, 7, 9000);
            BellArp(s, 0.4, { "c7", "e7", "g7", "c8" }, 0.05, 0.6, 0.3, 4);
            Click(s, 0.4, 0.8);
            SaveSe(dir, "win", s);
        }
        {   // 負け: ぷわっ・ぷわっ・ぷわわ〜ん(かわいくしょんぼり。前より短く歯切れよく)
            Se s(1.1);
            const double f[3] = { MidiFreq(NoteMidi("g5")), MidiFreq(NoteMidi("f#5")), MidiFreq(NoteMidi("f5")) };
            Sweep(s, 0.0, 0.16, f[0], f[0] * 0.96, Wave::Square, 0.5, 0.55, Hump, 0, 0, 3500);
            Sweep(s, 0.2, 0.16, f[1], f[1] * 0.96, Wave::Square, 0.5, 0.55, Hump, 0, 0, 3500);
            Sweep(s, 0.4, 0.65, f[2], f[2] * 0.88, Wave::Square, 0.5, 0.55, Decay, 0.4, 7, 3500);
            SaveSe(dir, "lose", s);
        }
        // 仕掛け
        { Se s(0.42); Click(s, 0, 0.9); Sweep(s, 0, 0.12, 180, 50, Wave::Sine, 0.5, 1.0, Pluck); NoiseBurst(s, 0, 0.32, 0.9, 7000, 600, Decay); Boing(s, 0.02, 0.26, 800, 500, 22, 0.2, 0.35); SaveSe(dir, "blast", s); }  // ぼかーんっ(ぽよん)
        { Se s(0.38); Click(s, 0, 0.5); Boing(s, 0, 0.38, 220, 1000, 18, 0.22, 1.0); SaveSe(dir, "spring", s); }  // びよよんっ!
        { Se s(0.5); NoiseBurst(s, 0, 0.5, 0.5, 8000, 6000, Flat, true); for (int i = 0; i < 8; i++) Click(s, 0.02 + i * 0.06, 0.9); SaveSe(dir, "fuse", s); }  // しゅわわ(ぱちぱち)
        { Se s(0.42); SquareArp(s, 0, { "g6", "c7", "e7", "g7" }, 0.04, 0.05, 0.4); BellArp(s, 0.16, { "c8" }, 0.0, 0.25, 0.4, 10); Sweep(s, 0, 0.16, 1000, 3000, Wave::Triangle, 0.5, 0.3, Hump); SaveSe(dir, "pickup", s); }  // きゅぴーん!
    }
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        printf("使い方: SoundSynth <Assets\\Sound のフォルダ>\n");
        return 1;
    }
    const fs::path root = argv[1];
    fs::create_directories(root / "BGM");
    fs::create_directories(root / "SE");
    printf("BGM\n");
    MakeTitle(root / "BGM");
    MakeLobby(root / "BGM");
    MakeMatch(root / "BGM");
    printf("効果音\n");
    MakeSe(root / "SE");
    return 0;
}

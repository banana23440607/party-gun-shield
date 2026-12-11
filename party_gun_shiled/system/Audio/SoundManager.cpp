#include "SoundManager.h"

#include <windows.h>
#include <xaudio2.h>
#include <xapofx.h>   // リミッター(音が重なって割れるのを防ぐ)
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <algorithm>
#include <array>
#include <atomic>   // 効果音を読み終えたかの印(読むのは別のスレッド)
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <thread>   // 効果音を別のスレッドで読む(起動を速くする)
#include <vector>

#include "../imgui/imgui.h"
#include "../imgui/imgui_internal.h"
#include "../UI/DebugUI.h"
#include "../UI/TuningStore.h"

// XAudio2(音を鳴らす)とMedia Foundation(mp3を読む)。どちらもWindowsに入っているので、ライブラリをつなぐだけで使える
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

float SoundManager::s_masterVolume = 0.8f;
float SoundManager::s_bgmVolume = 0.5f;
float SoundManager::s_seVolume = 0.8f;

namespace
{
    // ---------- 効果音の表 ----------
    // file: ファイル名(拡張子なし) / volume: 元の大きさ / maxInstances: 同時に鳴らす数の上限 /
    // minInterval: 前に鳴らしてから次を鳴らせるまでの秒数 / pitchJitter: 毎回ずらす高さの幅(同じ音の連続を機械っぽくしない)
    // 上限と間隔は、連射を受けた時などに音が重なりすぎてうるさくならないようにするためのもの
    struct SeInfo
    {
        const char* file;
        float volume;
        int   maxInstances;
        float minInterval;
        float pitchJitter;
    };
    const SeInfo kSeInfo[static_cast<int>(Se::Count)] =
    {
        { "ui_hover",       0.25f, 1, 0.06f, 0.0f  },  // UiHover(よく鳴るので小さく、間隔も空ける)
        { "ui_click",       0.6f,  2, 0.03f, 0.0f  },  // UiClick
        { "fire",           0.55f, 4, 0.04f, 0.03f },  // Fire
        { "fire_charged",   0.8f,  3, 0.05f, 0.03f },  // FireCharged
        { "fire_arc",       0.6f,  3, 0.04f, 0.03f },  // FireArc
        { "charge_loop",    0.35f, 1, 0.0f,  0.0f  },  // ChargeLoop
        { "charge_ready",   0.6f,  1, 0.2f,  0.0f  },  // ChargeReady
        { "reload",         0.6f,  1, 0.1f,  0.0f  },  // Reload
        { "reload_done",    0.6f,  1, 0.1f,  0.0f  },  // ReloadDone
        { "weapon_switch",  0.6f,  1, 0.05f, 0.0f  },  // WeaponSwitch
        { "shot_mode",      0.55f, 1, 0.05f, 0.0f  },  // ShotModeToggle
        { "guard_up",       0.45f, 1, 0.05f, 0.04f },  // GuardUp
        { "block",          0.7f,  4, 0.04f, 0.08f },  // Block
        { "parry",          0.9f,  3, 0.05f, 0.03f },  // Parry
        { "shield_break",   0.9f,  2, 0.1f,  0.0f  },  // ShieldBreak
        { "tackle_start",   0.7f,  3, 0.1f,  0.05f },  // TackleStart
        { "tackle_hit",     0.9f,  2, 0.1f,  0.04f },  // TackleHit
        { "hit_confirm",    0.6f,  3, 0.03f, 0.05f },  // HitConfirm
        { "block_confirm",  0.5f,  3, 0.03f, 0.05f },  // BlockConfirm
        { "hurt",           0.7f,  2, 0.06f, 0.06f },  // Hurt
        { "down",           0.9f,  1, 0.3f,  0.0f  },  // Down
        { "kill",           0.85f, 1, 0.1f,  0.0f  },  // Kill
        { "dash",           0.45f, 2, 0.1f,  0.06f },  // Dash
        { "impact",         0.25f, 2, 0.06f, 0.05f },  // Impact(数が多いので、同時に2つ・0.06秒おきまで)
        { "countdown",      0.7f,  1, 0.3f,  0.0f  },  // Countdown
        { "go",             0.85f, 1, 0.3f,  0.0f  },  // Go
        { "capture_tick",   0.35f, 1, 0.15f, 0.0f  },  // CaptureTick
        { "win",            0.9f,  1, 1.0f,  0.0f  },  // Win
        { "lose",           0.9f,  1, 1.0f,  0.0f  },  // Lose
        { "tackle_ready",   0.5f,  1, 0.3f,  0.0f  },  // TackleReady
        { "blast",          0.9f,  3, 0.05f, 0.05f },  // Blast
        { "spring",         0.7f,  2, 0.1f,  0.06f },  // Spring
        { "fuse",           0.6f,  2, 0.1f,  0.0f  },  // Fuse
        { "pickup",         0.8f,  1, 0.1f,  0.0f  },  // Pickup
    };
    const char* const kBgmFiles[static_cast<int>(Bgm::Count)] = { "title", "lobby", "match" };
    // 調整パネルに出す名前
    const char* const kBgmLabels[static_cast<int>(Bgm::Count)] = { "タイトル", "ロビー・練習", "試合中" };
    const char* const kSeLabels[static_cast<int>(Se::Count)] =
    {
        "メニュー: カーソル", "メニュー: 決定", "発射", "溜め撃ち", "曲射", "溜めている間(繰り返し)", "溜めきった",
        "リロード開始", "リロード完了", "持ち替え", "曲射/直線の切り替え", "盾を構えた", "ブロック", "パリィ", "盾が壊れた",
        "突進を出した", "突進が当たった", "自分の弾が当たった", "自分の弾が受けられた", "被弾", "やられた", "倒した",
        "ダッシュ", "弾が壁に当たった", "秒読み", "試合開始", "制圧が進んだ", "勝ち", "負け", "突進が使えるようになった",
        "ぽよん爆発", "ばね床", "爆弾の導火線", "アイテムを拾った",
    };

    // 読み込んだ音(鳴らせる形=PCMにしたもの)
    struct SoundData
    {
        WAVEFORMATEX format{};       // 音の形式(サンプリング周波数・チャンネル数など)
        std::vector<uint8_t> pcm;    // 音の中身
        bool loaded = false;         // 読み込めたか
    };

    // 鳴っている効果音1つ分
    struct ActiveVoice
    {
        IXAudio2SourceVoice* voice = nullptr;
        Se se = Se::Count;
        bool loop = false;  // 繰り返し鳴らしているか(StopLoopで止める)
        int stopFrames = 0; // 止めている途中なら、片付けるまでの残りフレーム数(いきなり切るとプツッと鳴るので、音量を0にしてから少し待つ)
    };

    // 鳴っているBGM1つ分(切り替えの時は、前の曲を小さくしながら止めるので、一時的に2つ鳴る)
    struct BgmVoice
    {
        IXAudio2SourceVoice* voice = nullptr;
        Bgm bgm = Bgm::None;
        float fade = 0.0f;    // 今の大きさ(0〜1)
        bool fadingOut = false;
    };

    IXAudio2* s_xaudio = nullptr;                  // 音の本体
    IXAudio2MasteringVoice* s_master = nullptr;    // スピーカーへの出口(全体の音量)
    IXAudio2SubmixVoice* s_seBus = nullptr;        // 効果音をまとめる所(効果音の音量)
    IXAudio2SubmixVoice* s_bgmBus = nullptr;       // BGMをまとめる所(BGMの音量)
    UINT32 s_outChannels = 2;                      // スピーカーのチャンネル数
    std::atomic<bool> s_ready{ false };            // 音を鳴らせる状態か(音の出る機器が無ければfalse。準備は別のスレッドでする)
    Bgm  s_pendingBgm = Bgm::None;                 // 準備ができる前に頼まれたBGM(準備ができたらUpdateで鳴らす)
    bool s_pendingBgmSet = false;                  // その頼みがあるか
    bool s_volumesApplied = false;                 // 準備ができた後、音量を入れたか
    bool s_comStarted = false;                     // COMを自分で始めたか(終わる時に閉じるため)
    bool s_mfStarted = false;                      // Media Foundationを始めたか

    std::array<SoundData, static_cast<int>(Se::Count)> s_sounds;        // 効果音(起動時に全部読む)
    // 効果音は起動を止めないよう、別のスレッドで読む(全部読み終えるまで待つと、画面が出るのが約0.2秒遅れるため)。
    // 読み終えた音から印を立て、鳴らす時はこの印を見る(読み終わる前に鳴らそうとした音は、鳴らさないだけ)
    std::array<std::atomic<bool>, static_cast<int>(Se::Count)> s_seReady{};  // その効果音を読み終えたか
    std::thread s_seLoader;                                                 // 効果音を読むスレッド
    std::array<SoundData, static_cast<int>(Bgm::Count)> s_bgmData;      // BGM(鳴らす時に読む。止めたら捨てる)
    std::array<SoundData, static_cast<int>(Bgm::Count)> s_bgmIntro;     // BGMの前奏(「名前_intro」のファイルがあれば、最初に1回だけ鳴らしてから本体を繰り返す)
    std::array<float, static_cast<int>(Bgm::Count)> s_bgmGain{ 1.0f, 1.0f, 1.0f };     // 曲ごとの音量(曲によって元の大きさが違うのをそろえる)
    std::array<bool, static_cast<int>(Bgm::Count)> s_bgmLoop{ true, true, true };      // 曲ごとに、繰り返すか(切ると1回流して止まる)
    std::array<float, static_cast<int>(Se::Count)> s_seGain{};          // 効果音ごとの音量(表の大きさに掛ける。起動時に1で埋める)
    std::array<double, static_cast<int>(Se::Count)> s_lastPlayTime{};   // 効果音ごとの、最後に鳴らした時刻(秒)
    std::vector<ActiveVoice> s_active;   // 鳴っている効果音
    std::vector<BgmVoice> s_bgmVoices;   // 鳴っているBGM
    Bgm s_currentBgm = Bgm::None;        // 今のBGM

    Vector3 s_listenerPos(0.0f, 0.0f, 0.0f);    // 聞く人(カメラ)の位置
    Vector3 s_listenerRight(1.0f, 0.0f, 0.0f);  // 聞く人の右向き

    std::mt19937 s_random{ 12345u };  // 高さをずらす乱数(決まった種でよい。ゲームの乱数(Random)の並びに影響させないよう、別に持つ)

    ImGuiID s_prevHoveredId = 0;  // 前のフレームでカーソルが乗っていたボタン
    ImGuiID s_prevNavId = 0;      // 前のフレームでパッド・キーで選んでいたボタン

    // 起動からの秒数
    double NowSeconds()
    {
        static const auto start = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    // ---------- 読み込み ----------

    // WAVファイルを読む(16bitのPCMだけ。ffmpegで作ったもの・ふつうに配られているものはこれ)
    bool LoadWav(const std::filesystem::path& path, SoundData& out)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file) return false;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
        {
            return false;
        }
        bool hasFormat = false;
        size_t pos = 12;
        // 中身は「名前4文字+大きさ4バイト+データ」のかたまりが並んでいる。fmt(形式)とdata(音)を探す
        while (pos + 8 <= bytes.size())
        {
            const char* id = reinterpret_cast<const char*>(bytes.data() + pos);
            uint32_t size = 0;
            std::memcpy(&size, bytes.data() + pos + 4, 4);
            const size_t body = pos + 8;
            if (body + size > bytes.size()) size = static_cast<uint32_t>(bytes.size() - body);
            if (std::memcmp(id, "fmt ", 4) == 0 && size >= 16)
            {
                std::memcpy(&out.format, bytes.data() + body, 16);
                // WAVE_FORMAT_EXTENSIBLE(チャンネル数が多い時などの書き方)も、中身が16bitのPCMならふつうのPCMとして扱う
                if (out.format.wFormatTag == WAVE_FORMAT_EXTENSIBLE) out.format.wFormatTag = WAVE_FORMAT_PCM;
                out.format.cbSize = 0;
                hasFormat = (out.format.wFormatTag == WAVE_FORMAT_PCM && out.format.wBitsPerSample == 16);
            }
            else if (std::memcmp(id, "data", 4) == 0)
            {
                out.pcm.assign(bytes.begin() + body, bytes.begin() + body + size);
            }
            pos = body + size + (size & 1);  // かたまりは2バイト区切りにそろえてある
        }
        out.loaded = hasFormat && !out.pcm.empty();
        return out.loaded;
    }

    // mp3などを、Media Foundationで16bitのPCMに直しながら読む
    bool LoadWithMediaFoundation(const std::filesystem::path& path, SoundData& out)
    {
        if (!s_mfStarted) return false;
        IMFSourceReader* reader = nullptr;
        // Media Foundationは、作業フォルダからの相対パスだと開けないことがあるので、フルパスにして渡す
        const HRESULT open = MFCreateSourceReaderFromURL(std::filesystem::absolute(path).wstring().c_str(), nullptr, &reader);
        if (FAILED(open))
        {
            printf("[Sound] %s を開けませんでした(0x%08lX)\n", path.string().c_str(), static_cast<unsigned long>(open));
            return false;
        }
        bool ok = false;
        IMFMediaType* want = nullptr;   // 欲しい形式(16bitのPCM)
        IMFMediaType* actual = nullptr; // 実際に出てくる形式
        WAVEFORMATEX* wfx = nullptr;
        UINT32 wfxSize = 0;
        do
        {
            reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
            reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);
            if (FAILED(MFCreateMediaType(&want))) break;
            want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            if (FAILED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, want))) break;
            if (FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &actual))) break;
            if (FAILED(MFCreateWaveFormatExFromMFMediaType(actual, &wfx, &wfxSize))) break;
            std::memcpy(&out.format, wfx, sizeof(WAVEFORMATEX));
            out.format.wFormatTag = WAVE_FORMAT_PCM;
            out.format.cbSize = 0;

            // 最後まで少しずつ読み、つなげていく
            while (true)
            {
                DWORD flags = 0;
                IMFSample* sample = nullptr;
                if (FAILED(reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr, &sample))) break;
                if (sample)
                {
                    IMFMediaBuffer* buffer = nullptr;
                    if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)))
                    {
                        BYTE* data = nullptr;
                        DWORD length = 0;
                        if (SUCCEEDED(buffer->Lock(&data, nullptr, &length)))
                        {
                            out.pcm.insert(out.pcm.end(), data, data + length);
                            buffer->Unlock();
                        }
                        buffer->Release();
                    }
                    sample->Release();
                }
                if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
            }
            ok = (out.format.wBitsPerSample == 16) && !out.pcm.empty();
        } while (false);
        if (wfx) CoTaskMemFree(wfx);
        if (actual) actual->Release();
        if (want) want->Release();
        reader->Release();
        out.loaded = ok;
        return ok;
    }

    // 「フォルダ/名前」の .wav か .mp3 を読む(wavを優先)
    bool LoadSound(const std::string& folder, const char* name, SoundData& out)
    {
        out = SoundData{};
        const std::filesystem::path wav = std::filesystem::path(folder) / (std::string(name) + ".wav");
        const std::filesystem::path mp3 = std::filesystem::path(folder) / (std::string(name) + ".mp3");
        if (std::filesystem::exists(wav) && LoadWav(wav, out)) return true;
        if (std::filesystem::exists(mp3) && LoadWithMediaFoundation(mp3, out)) return true;
        return false;
    }

    // ---------- 鳴らす ----------

    // 左右の振り分け(-1=左、0=真ん中、+1=右)から、モノラルの音をスピーカーへ配る割合を作る。
    // 真ん中で左右とも0.71にする(左右どちらに振っても、聞こえる大きさが変わらない分け方)
    void SetPan(IXAudio2SourceVoice* voice, const WAVEFORMATEX& format, IXAudio2Voice* destination, float pan)
    {
        if (format.nChannels != 1 || s_outChannels < 2)
        {
            return;  // ステレオの音はそのまま
        }
        const float angle = (std::clamp(pan, -1.0f, 1.0f) + 1.0f) * 0.25f * 3.14159265f;
        std::vector<float> matrix(s_outChannels, 0.0f);
        matrix[0] = std::cos(angle);  // 左
        matrix[1] = std::sin(angle);  // 右
        voice->SetOutputMatrix(destination, 1, s_outChannels, matrix.data());
    }

    // 効果音を1つ鳴らす(上限・間隔・高さのずれをここでまとめて扱う)
    IXAudio2SourceVoice* StartVoice(Se se, float volume, float pitch, float pan, bool loop)
    {
        const int index = static_cast<int>(se);
        if (!s_ready || index < 0 || index >= static_cast<int>(Se::Count) || !s_seReady[index].load(std::memory_order_acquire) || volume <= 0.001f)
        {
            return nullptr;
        }
        const SeInfo& info = kSeInfo[index];
        const double now = NowSeconds();
        if (!loop)
        {
            // 短い間に同じ音を鳴らしすぎない
            if (now - s_lastPlayTime[index] < info.minInterval) return nullptr;
            int playing = 0;  // 同じ音が今いくつ鳴っているか
            for (const ActiveVoice& a : s_active) if (a.se == se) playing++;
            if (playing >= info.maxInstances) return nullptr;
        }

        const SoundData& data = s_sounds[index];
        XAUDIO2_SEND_DESCRIPTOR send{ 0, s_seBus };
        XAUDIO2_VOICE_SENDS sends{ 1, &send };
        IXAudio2SourceVoice* voice = nullptr;
        if (FAILED(s_xaudio->CreateSourceVoice(&voice, &data.format, 0, 4.0f, nullptr, &sends)))
        {
            return nullptr;
        }
        XAUDIO2_BUFFER buffer{};
        buffer.AudioBytes = static_cast<UINT32>(data.pcm.size());
        buffer.pAudioData = data.pcm.data();
        buffer.Flags = XAUDIO2_END_OF_STREAM;
        buffer.LoopCount = loop ? XAUDIO2_LOOP_INFINITE : 0;
        voice->SubmitSourceBuffer(&buffer);

        // 高さを少しずらす(同じ音が続いても機械っぽく聞こえないように)
        float jitter = 1.0f;
        if (info.pitchJitter > 0.0f)
        {
            std::uniform_real_distribution<float> dist(-info.pitchJitter, info.pitchJitter);
            jitter += dist(s_random);
        }
        voice->SetFrequencyRatio(std::clamp(pitch * jitter, 0.25f, 4.0f));
        voice->SetVolume(info.volume * s_seGain[index] * volume);
        SetPan(voice, data.format, s_seBus, pan);
        voice->Start();

        s_lastPlayTime[index] = now;
        s_active.push_back({ voice, se, loop });
        return voice;
    }

    // BGMを鳴らし始める(大きさ0から)
    bool StartBgmVoice(Bgm bgm)
    {
        int index = static_cast<int>(bgm);
        SoundData& data = s_bgmData[index];
        if (!data.loaded && !LoadSound("Assets/Sound/BGM", kBgmFiles[index], data))
        {
            printf("[Sound] BGM「%s」が見つからないか、読み込めませんでした\n", kBgmFiles[index]);
            fflush(stdout);
            // ロビーの曲が無ければ、タイトルの曲を使う
            if (bgm != Bgm::Lobby) return false;
            index = static_cast<int>(Bgm::Title);
            if (!s_bgmData[index].loaded && !LoadSound("Assets/Sound/BGM", kBgmFiles[index], s_bgmData[index])) return false;
        }
        const SoundData& play = s_bgmData[index];
        // 前奏(「名前_intro」)があれば読む。本体と形式(周波数・チャンネル数)が同じ時だけ使う
        SoundData& intro = s_bgmIntro[index];
        if (!intro.loaded) LoadSound("Assets/Sound/BGM", (std::string(kBgmFiles[index]) + "_intro").c_str(), intro);
        const bool useIntro = intro.loaded && intro.format.nSamplesPerSec == play.format.nSamplesPerSec && intro.format.nChannels == play.format.nChannels;

        XAUDIO2_SEND_DESCRIPTOR send{ 0, s_bgmBus };
        XAUDIO2_VOICE_SENDS sends{ 1, &send };
        IXAudio2SourceVoice* voice = nullptr;
        if (FAILED(s_xaudio->CreateSourceVoice(&voice, &play.format, 0, XAUDIO2_DEFAULT_FREQ_RATIO, nullptr, &sends)))
        {
            return false;
        }
        // 前奏 → 本体の順に並べて渡す(XAudio2は並べた音を途切れずにつなげて鳴らす)。本体は「繰り返す」設定なら終わり無く繰り返す
        if (useIntro)
        {
            XAUDIO2_BUFFER introBuffer{};
            introBuffer.AudioBytes = static_cast<UINT32>(intro.pcm.size());
            introBuffer.pAudioData = intro.pcm.data();
            voice->SubmitSourceBuffer(&introBuffer);
        }
        XAUDIO2_BUFFER buffer{};
        buffer.AudioBytes = static_cast<UINT32>(play.pcm.size());
        buffer.pAudioData = play.pcm.data();
        buffer.Flags = XAUDIO2_END_OF_STREAM;
        buffer.LoopCount = s_bgmLoop[index] ? XAUDIO2_LOOP_INFINITE : 0;
        voice->SubmitSourceBuffer(&buffer);
        voice->SetVolume(0.0f);
        voice->Start();
        s_bgmVoices.push_back({ voice, static_cast<Bgm>(index), 0.0f, false });
        printf("[Sound] BGM「%s」を鳴らします(%.0f秒)\n", kBgmFiles[index],
            static_cast<double>(play.pcm.size()) / static_cast<double>(play.format.nAvgBytesPerSec));
        fflush(stdout);  // 出力をすぐ書き出す(ランチャー・ログで確かめやすいように)
        return true;
    }
}

void SoundManager::Init()
{
    // 調整した音量・繰り返しの設定を、F1の「調整値を保存」で保存できるように登録する(登録した時に、保存してあった値が入る)
    const void* owner = &s_masterVolume;  // 登録の持ち主(音の設定はゲームの間ずっと残るので、外すことは無い)
    TuningStore::BindFloat(owner, "sound.master", &s_masterVolume);
    TuningStore::BindFloat(owner, "sound.bgm", &s_bgmVolume);
    TuningStore::BindFloat(owner, "sound.se", &s_seVolume);
    for (int i = 0; i < static_cast<int>(Bgm::Count); i++)
    {
        TuningStore::BindFloat(owner, std::string("sound.bgm.") + kBgmFiles[i] + ".volume", &s_bgmGain[i]);
        TuningStore::BindBool(owner, std::string("sound.bgm.") + kBgmFiles[i] + ".loop", &s_bgmLoop[i]);
    }
    for (int i = 0; i < static_cast<int>(Se::Count); i++)
    {
        s_seGain[i] = 1.0f;
        TuningStore::BindFloat(owner, std::string("sound.se.") + kSeInfo[i].file, &s_seGain[i]);
    }
    DebugUI::RegisterDebugFunction("音", []() { DrawDebugPanel(); });

    // COMを始める(BGMのmp3を読むMedia Foundationが、このスレッドでも使う)。すでに別の形で始まっていれば、そのまま使う
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    s_comStarted = SUCCEEDED(com);
    for (int i = 0; i < static_cast<int>(Se::Count); i++) s_lastPlayTime[i] = -1000.0;

    // 開発用: 環境変数 PGS_MUTE を付けて起動すると、音の装置を始めない(=音の出る機器が無い時と同じで、何も鳴らない)。
    // Claudeが確かめのためにゲームを起動する時に付ける(使う人が自分で開いた時は付かないので、いつも通り鳴る)
    {
        char* flag = nullptr;  // 環境変数の中身
        size_t len = 0;
        if (_dupenv_s(&flag, &len, "PGS_MUTE") == 0 && flag != nullptr)
        {
            // 空・「0」の時は鳴らす(PGS_MUTE=0 と書いた時に、鳴らないと困るため)
            const bool mute = (flag[0] != '\0' && !(flag[0] == '0' && flag[1] == '\0'));
            free(flag);
            if (mute)
            {
                printf("[Sound] PGS_MUTE が付いているので、音は鳴らしません\n");
                return;
            }
        }
    }

    // 音の装置の準備と効果音の読み込みは、別のスレッドでする(起動を速くするため。ここで待つと、画面が出るのが約0.2秒遅れる)。
    // 準備ができるまでは s_ready がfalseなので、鳴らそうとした効果音は鳴らさず、BGMは覚えておいて準備ができてから鳴らす(Update)
    s_seLoader = std::thread([]()
        {
            const HRESULT threadCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // XAudio2とMedia FoundationはCOMを使う
            s_mfStarted = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));

            if (FAILED(XAudio2Create(&s_xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR)))
            {
                printf("[Sound] XAudio2を始められませんでした。音は鳴らしません\n");
                if (SUCCEEDED(threadCom)) CoUninitialize();
                return;
            }
            if (FAILED(s_xaudio->CreateMasteringVoice(&s_master)))
            {
                printf("[Sound] 音の出る機器が見つかりません。音は鳴らしません\n");
                s_xaudio->Release();
                s_xaudio = nullptr;
                if (SUCCEEDED(threadCom)) CoUninitialize();
                return;
            }
            XAUDIO2_VOICE_DETAILS details{};
            s_master->GetVoiceDetails(&details);
            s_outChannels = details.InputChannels;
            s_xaudio->CreateSubmixVoice(&s_seBus, details.InputChannels, details.InputSampleRate);
            s_xaudio->CreateSubmixVoice(&s_bgmBus, details.InputChannels, details.InputSampleRate);

            // 出口にリミッターを付ける。音がいくつも重なって大きくなりすぎた時に、割れて(バリバリ鳴って)しまわないよう自動で抑える
            IUnknown* limiter = nullptr;
            FXMASTERINGLIMITER_PARAMETERS limiterParams{ FXMASTERINGLIMITER_DEFAULT_RELEASE, FXMASTERINGLIMITER_DEFAULT_LOUDNESS };
            if (SUCCEEDED(CreateFX(__uuidof(FXMasteringLimiter), &limiter, &limiterParams, sizeof(limiterParams))))
            {
                XAUDIO2_EFFECT_DESCRIPTOR effect{ limiter, TRUE, details.InputChannels };
                XAUDIO2_EFFECT_CHAIN chain{ 1, &effect };
                s_master->SetEffectChain(&chain);
                limiter->Release();  // 効果はXAudio2が持つので、こちらの参照は手放す
            }
            // 準備ができた(ここから先、ほかのスレッドが音を鳴らせる。音量は準備ができた後、最初のUpdateで入れる)
            s_ready.store(s_seBus != nullptr && s_bgmBus != nullptr, std::memory_order_release);

            // 効果音を全部読む(無いファイルは飛ばす)。読み終えた音から鳴らせるようにする
            int loaded = 0;  // 読めた数
            for (int i = 0; i < static_cast<int>(Se::Count); i++)
            {
                if (LoadSound("Assets/Sound/SE", kSeInfo[i].file, s_sounds[i])) loaded++;
                s_seReady[i].store(s_sounds[i].loaded, std::memory_order_release);  // 中身を入れ終えてから印を立てる
            }
            printf("[Sound] 効果音を%d/%d個読み込みました\n", loaded, static_cast<int>(Se::Count));
            if (SUCCEEDED(threadCom)) CoUninitialize();
        });
}

void SoundManager::Dispose()
{
    if (s_seLoader.joinable()) s_seLoader.join();  // 効果音を読んでいる途中なら、読み終えるのを待つ(読んでいる入れ物を消さないように)
    for (auto& r : s_seReady) r.store(false);
    for (ActiveVoice& a : s_active) if (a.voice) a.voice->DestroyVoice();
    s_active.clear();
    for (BgmVoice& b : s_bgmVoices) if (b.voice) b.voice->DestroyVoice();
    s_bgmVoices.clear();
    if (s_seBus) { s_seBus->DestroyVoice(); s_seBus = nullptr; }
    if (s_bgmBus) { s_bgmBus->DestroyVoice(); s_bgmBus = nullptr; }
    if (s_master) { s_master->DestroyVoice(); s_master = nullptr; }
    if (s_xaudio) { s_xaudio->Release(); s_xaudio = nullptr; }
    s_ready = false;
    for (SoundData& d : s_sounds) d = SoundData{};
    for (SoundData& d : s_bgmData) d = SoundData{};
    if (s_mfStarted) { MFShutdown(); s_mfStarted = false; }
    if (s_comStarted) { CoUninitialize(); s_comStarted = false; }
}

void SoundManager::Update(float deltaSeconds)
{
    if (!s_ready) return;

    // 準備ができた最初のフレーム: 音量を入れ、準備の前に頼まれていたBGMを鳴らす(準備は別のスレッドでするため)
    if (!s_volumesApplied)
    {
        s_volumesApplied = true;
        ApplyVolumes();
    }
    if (s_pendingBgmSet)
    {
        s_pendingBgmSet = false;
        PlayBgm(s_pendingBgm);
    }

    // 鳴り終わった効果音を片付ける
    for (auto it = s_active.begin(); it != s_active.end(); )
    {
        // 止めている途中の音: 音量が下がりきるのを数フレーム待ってから片付ける
        if (it->stopFrames > 0)
        {
            if (--it->stopFrames == 0)
            {
                it->voice->Stop();
                it->voice->DestroyVoice();
                it = s_active.erase(it);
            }
            else
            {
                ++it;
            }
            continue;
        }
        XAUDIO2_VOICE_STATE state{};
        it->voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (state.BuffersQueued == 0)
        {
            it->voice->DestroyVoice();
            it = s_active.erase(it);
        }
        else
        {
            ++it;
        }
    }

    // BGMのフェード(新しい曲は1秒で大きく、前の曲は0.8秒で小さくして止める)
    for (auto it = s_bgmVoices.begin(); it != s_bgmVoices.end(); )
    {
        if (it->fadingOut)
        {
            it->fade -= deltaSeconds / 0.8f;
            if (it->fade <= 0.0f)
            {
                const Bgm finished = it->bgm;
                it->voice->DestroyVoice();
                it = s_bgmVoices.erase(it);
                // もう誰も鳴らしていない曲は、中身を捨てて記憶を空ける
                const bool stillUsed = std::any_of(s_bgmVoices.begin(), s_bgmVoices.end(), [&](const BgmVoice& b) { return b.bgm == finished; });
                if (!stillUsed) { s_bgmData[static_cast<int>(finished)] = SoundData{}; s_bgmIntro[static_cast<int>(finished)] = SoundData{}; }
                continue;
            }
        }
        else
        {
            it->fade = std::min(1.0f, it->fade + deltaSeconds / 1.0f);
            // 繰り返さない設定で最後まで流れきった曲は片付ける(今の曲のままにしておき、勝手に鳴らし直さない)
            XAUDIO2_VOICE_STATE state{};
            it->voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (state.BuffersQueued == 0)
            {
                it->voice->DestroyVoice();
                it = s_bgmVoices.erase(it);
                continue;
            }
        }
        it->voice->SetVolume(it->fade * s_bgmGain[static_cast<int>(it->bgm)]);  // 切り替えのフェード × 曲ごとの音量
        ++it;
    }
}

void SoundManager::Play(Se se, float volume, float pitch)
{
    StartVoice(se, volume, pitch, 0.0f, false);
}

void SoundManager::PlayAt(Se se, const Vector3& position, float volume)
{
    // 聞く人からの距離で小さくする: 4m以内はそのまま、40mで1割まで(それより遠くても1割は残す)
    Vector3 toSound = position - s_listenerPos;
    const float distance = toSound.Length();
    if (distance > 45.0f) return;  // マップの端から端より遠い音は鳴らさない(聞こえない音で同時に鳴らす数の枠を使わないように)
    const float attenuation = std::clamp(1.0f - (distance - 4.0f) / 36.0f * 0.9f, 0.1f, 1.0f);
    // 左右: 聞く人の右向きとの向きの近さ。真横でも反対側から少しは聞こえるよう、8割までにとどめる
    float pan = 0.0f;
    if (distance > 0.01f)
    {
        pan = toSound.Dot(s_listenerRight) / distance * 0.8f;
    }
    StartVoice(se, volume * attenuation, 1.0f, pan, false);
}

void SoundManager::SetListener(const Vector3& position, const Vector3& right)
{
    s_listenerPos = position;
    Vector3 r = right;
    r.y = 0.0f;
    if (r.LengthSquared() > 0.0001f)
    {
        r.Normalize();
        s_listenerRight = r;
    }
}

void SoundManager::StartLoop(Se se, float volume)
{
    if (IsLooping(se)) return;
    StartVoice(se, volume, 1.0f, 0.0f, true);
}

void SoundManager::StopLoop(Se se)
{
    for (auto it = s_active.begin(); it != s_active.end(); )
    {
        // いきなり止めるとプツッと鳴るので、音量を0にして(XAudio2が短くなめらかに下げる)、片付けは数フレーム後のUpdateに任せる
        if (it->loop && it->se == se)
        {
            it->voice->SetVolume(0.0f);
            it->loop = false;     // もう「繰り返し中」ではない(すぐ次の溜めを始められるように)
            it->stopFrames = 3;
        }
        ++it;
    }
}

void SoundManager::SetLoopPitch(Se se, float pitch)
{
    for (ActiveVoice& a : s_active)
    {
        if (a.loop && a.se == se) a.voice->SetFrequencyRatio(std::clamp(pitch, 0.25f, 4.0f));
    }
}

bool SoundManager::IsLooping(Se se)
{
    return std::any_of(s_active.begin(), s_active.end(), [&](const ActiveVoice& a) { return a.loop && a.se == se; });
}

void SoundManager::PlayBgm(Bgm bgm, bool restart)
{
    // ロビーの曲のファイルが無ければタイトルの曲を使う(タイトルからロビーへ入っても、曲を頭から鳴らし直さない)
    if (bgm == Bgm::Lobby && !std::filesystem::exists("Assets/Sound/BGM/lobby.mp3") && !std::filesystem::exists("Assets/Sound/BGM/lobby.wav"))
    {
        bgm = Bgm::Title;
    }
    if (!s_ready)
    {
        // 音の準備がまだ(起動の直後): 覚えておき、準備ができたらUpdateで鳴らす
        s_pendingBgm = bgm;
        s_pendingBgmSet = true;
        return;
    }
    if (bgm == s_currentBgm && !restart) return;  // 同じ曲を鳴らしている(音の準備ができているかは上で見た)
    // 今の曲を小さくしながら止める
    for (BgmVoice& b : s_bgmVoices) b.fadingOut = true;
    s_currentBgm = bgm;
    if (bgm != Bgm::None)
    {
        StartBgmVoice(bgm);
    }
}

void SoundManager::StopBgm()
{
    PlayBgm(Bgm::None);
}

void SoundManager::ApplyVolumes()
{
    if (!s_ready) return;
    s_master->SetVolume(s_masterVolume);
    s_seBus->SetVolume(s_seVolume);
    s_bgmBus->SetVolume(s_bgmVolume);
}

void SoundManager::DrawVolumeSliders()
{
    ImGui::Text("音量");
    // 1本分: 0〜100%で動かし、離した時に今の大きさで一度鳴らして確かめられるようにする
    auto slider = [](const char* label, float& value)
        {
            float percent = value * 100.0f;
            ImGui::SetNextItemWidth(220.0f);
            if (ImGui::SliderFloat(label, &percent, 0.0f, 100.0f, "%.0f%%"))
            {
                value = std::clamp(percent / 100.0f, 0.0f, 1.0f);
                ApplyVolumes();
            }
            if (ImGui::IsItemDeactivatedAfterEdit())
            {
                Play(Se::HitConfirm);
            }
        };
    slider("全体", s_masterVolume);
    slider("BGM", s_bgmVolume);
    slider("効果音", s_seVolume);
    if (!s_ready)
    {
        ImGui::TextDisabled("  (音の出る機器が見つかりません)");
    }
}

void SoundManager::UpdateUiSounds()
{
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (!context) return;
    ImGuiContext& g = *context;

    // カーソルが新しいボタンに乗った・パッドで別のボタンを選んだ時に、小さく鳴らす
    const ImGuiID hovered = g.HoveredId;
    if (hovered != 0 && hovered != s_prevHoveredId && g.ActiveId == 0)
    {
        Play(Se::UiHover);
    }
    s_prevHoveredId = hovered;
    const ImGuiID nav = g.NavDisableHighlight ? 0 : g.NavId;
    if (nav != 0 && nav != s_prevNavId && s_prevNavId != 0)
    {
        Play(Se::UiHover);
    }
    s_prevNavId = nav;

    // ボタンなどを押した瞬間(窓の何も無い所を押した時は鳴らさない)
    if (g.ActiveIdIsJustActivated && g.ActiveId != 0)
    {
        // 窓の何も無い所を押すと、ImGuiは「窓を動かす」ための番号を押した扱いにする(動かせない窓でも)
        const bool windowDrag = (g.ActiveIdWindow != nullptr && g.ActiveId == g.ActiveIdWindow->MoveId);
        if (!windowDrag)
        {
            Play(Se::UiClick);
        }
    }
}

// F1 の「音」タブ(見出しごとに関数に分けてあり、部品はこの下に同じ順で並ぶ)
void SoundManager::DrawDebugPanel()
{
    if (!s_ready)
    {
        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "音の出る機器が見つからないので、音は鳴りません");
    }
    DrawVolumeSliders();
    ImGui::Separator();

    DrawBgmTable();     // BGM: 曲ごとの音量・繰り返し・試し聞き
    DrawBgmPosition();  // 今流れている曲の位置
    ImGui::Separator();
    DrawSeTable();      // 効果音: 音ごとの音量・試し聞き
    ImGui::Separator();
    DrawSoundSaveButton();  // 保存
}

// 「音」タブ: BGM の表(場面・ファイル・音量・繰り返し・試し聞き)
void SoundManager::DrawBgmTable()
{
    ImGui::Text("BGM");
    ImGui::TextDisabled("曲ごとの音量と、繰り返すか。「名前_intro」のファイルがあれば、前奏を1回流してから本体を繰り返す");
    const bool lobbyHasOwn = std::filesystem::exists("Assets/Sound/BGM/lobby.wav") || std::filesystem::exists("Assets/Sound/BGM/lobby.mp3");
    if (ImGui::BeginTable("##bgmTable", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV))
    {
        ImGui::TableSetupColumn("場面");
        ImGui::TableSetupColumn("ファイル");
        ImGui::TableSetupColumn("音量");
        ImGui::TableSetupColumn("繰り返し");
        ImGui::TableSetupColumn("試し聞き");
        ImGui::TableHeadersRow();
        for (int i = 0; i < static_cast<int>(Bgm::Count); i++)
        {
            ImGui::PushID(i);
            ImGui::TableNextRow();
            const bool usesTitle = (i == static_cast<int>(Bgm::Lobby) && !lobbyHasOwn);  // ロビーの曲が無く、タイトルの曲を使っている
            const bool playing = (static_cast<int>(s_currentBgm) == i && !s_bgmVoices.empty());

            // 場面(今流れている曲には印)
            ImGui::TableNextColumn();
            if (playing) ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.55f, 1.0f), "%s(再生中)", kBgmLabels[i]);
            else         ImGui::TextUnformatted(kBgmLabels[i]);

            // ファイル(前奏と本体があるか)
            ImGui::TableNextColumn();
            if (usesTitle)
            {
                ImGui::TextDisabled("(タイトルと同じ曲)");
            }
            else
            {
                const std::string base = std::string("Assets/Sound/BGM/") + kBgmFiles[i];
                const bool hasMain = std::filesystem::exists(base + ".wav") || std::filesystem::exists(base + ".mp3");
                const bool hasIntro = std::filesystem::exists(base + "_intro.wav") || std::filesystem::exists(base + "_intro.mp3");
                if (!hasMain) ImGui::TextDisabled("%s (無し)", kBgmFiles[i]);
                else if (hasIntro) ImGui::Text("%s_intro + %s", kBgmFiles[i], kBgmFiles[i]);
                else ImGui::Text("%s", kBgmFiles[i]);
            }

            // 音量(0〜200%。曲によって元の大きさが違うのをそろえる)
            ImGui::TableNextColumn();
            if (usesTitle)
            {
                ImGui::TextDisabled("タイトルの設定");
            }
            else
            {
                float percent = s_bgmGain[i] * 100.0f;
                ImGui::SetNextItemWidth(180.0f);
                if (ImGui::SliderFloat("##gain", &percent, 0.0f, 200.0f, "%.0f%%"))
                {
                    s_bgmGain[i] = percent / 100.0f;  // 流れている曲にも、次のUpdateですぐ効く
                }
            }

            // 繰り返し(切り替えたら、その曲が流れていれば頭から鳴らし直して反映する)
            ImGui::TableNextColumn();
            if (!usesTitle && ImGui::Checkbox("##loop", &s_bgmLoop[i]) && static_cast<int>(s_currentBgm) == i)
            {
                PlayBgm(static_cast<Bgm>(i), true);
            }

            // 試し聞き
            ImGui::TableNextColumn();
            if (ImGui::Button("再生")) PlayBgm(static_cast<Bgm>(i), true);
            ImGui::SameLine();
            ImGui::BeginDisabled(!playing);
            if (ImGui::Button("停止")) StopBgm();
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

// 「音」タブ: 今流れている曲の位置(前奏の途中か、本体の何回目のどこか)。繰り返しのつなぎ目を確かめる時に見る
void SoundManager::DrawBgmPosition()
{
    for (const BgmVoice& b : s_bgmVoices)
    {
        if (b.fadingOut) continue;
        const int index = static_cast<int>(b.bgm);
        const SoundData& main = s_bgmData[index];
        const SoundData& intro = s_bgmIntro[index];
        if (!main.loaded || main.format.nBlockAlign == 0) continue;
        XAUDIO2_VOICE_STATE state{};
        b.voice->GetState(&state);
        const double rate = static_cast<double>(main.format.nSamplesPerSec);
        const uint64_t introSamples = intro.loaded ? intro.pcm.size() / intro.format.nBlockAlign : 0;
        const uint64_t mainSamples = main.pcm.size() / main.format.nBlockAlign;
        if (state.SamplesPlayed < introSamples)
        {
            ImGui::Text("再生位置: 前奏 %.1f / %.1f秒", state.SamplesPlayed / rate, introSamples / rate);
        }
        else if (mainSamples > 0)
        {
            const uint64_t inMain = state.SamplesPlayed - introSamples;
            ImGui::Text("再生位置: 本体 %.1f / %.1f秒(%llu回目)", (inMain % mainSamples) / rate, mainSamples / rate,
                static_cast<unsigned long long>(inMain / mainSamples + 1));
        }
        break;
    }
}

// 「音」タブ: 効果音の表(場面・ファイル・音量・試し聞き)
void SoundManager::DrawSeTable()
{
    ImGui::Text("効果音");
    ImGui::TextDisabled("音ごとの音量(表の大きさに掛ける倍率)。ファイルは Assets/Sound/SE/名前.wav か .mp3");
    if (ImGui::BeginTable("##seTable", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY,
        ImVec2(0.0f, ImGui::GetTextLineHeightWithSpacing() * 12.0f)))
    {
        ImGui::TableSetupScrollFreeze(0, 1);  // 見出しの行は、下へ送っても残す
        ImGui::TableSetupColumn("場面");
        ImGui::TableSetupColumn("ファイル");
        ImGui::TableSetupColumn("音量");
        ImGui::TableSetupColumn("試し聞き");
        ImGui::TableHeadersRow();
        for (int i = 0; i < static_cast<int>(Se::Count); i++)
        {
            ImGui::PushID(100 + i);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(kSeLabels[i]);
            ImGui::TableNextColumn();
            if (s_seReady[i].load(std::memory_order_acquire)) ImGui::TextUnformatted(kSeInfo[i].file);
            else                    ImGui::TextDisabled("%s (無し)", kSeInfo[i].file);
            ImGui::TableNextColumn();
            float percent = s_seGain[i] * 100.0f;
            ImGui::SetNextItemWidth(180.0f);
            if (ImGui::SliderFloat("##gain", &percent, 0.0f, 200.0f, "%.0f%%"))
            {
                s_seGain[i] = percent / 100.0f;
                // 繰り返し中の音(溜め)にもすぐ効かせる
                for (const ActiveVoice& a : s_active)
                {
                    if (a.loop && a.se == static_cast<Se>(i)) a.voice->SetVolume(kSeInfo[i].volume * s_seGain[i]);
                }
            }
            ImGui::TableNextColumn();
            const Se se = static_cast<Se>(i);
            if (se == Se::ChargeLoop)
            {
                // 繰り返す音は、押すたびに鳴らす/止めるを切り替える
                const bool looping = IsLooping(se);
                if (ImGui::Button(looping ? "止める" : "繰り返し再生")) { if (looping) StopLoop(se); else StartLoop(se); }
            }
            else if (ImGui::Button("再生"))
            {
                Play(se);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

// 「音」タブ: 保存(F1の上の「調整値を保存」と同じ。音以外の調整値もまとめて保存される)
void SoundManager::DrawSoundSaveButton()
{
    static std::string s_saveMessage;  // 保存した結果の表示
    if (ImGui::Button("音の設定を保存"))
    {
        std::string message;
        s_saveMessage = TuningStore::Save(message) ? ("保存しました: " + message) : ("保存できませんでした: " + message);
    }
    if (!s_saveMessage.empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", s_saveMessage.c_str());
    }
}

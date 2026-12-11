// GameSession(シーンをまたぐ情報)の中身。起動オプションの読み取り、このPCの番号・設定のファイルの読み書き、名前の初期値を作る
#include "GameSession.h"
#include "ModelCatalog.h"
#include "NetTrace.h"  // 計測の記録(--net-trace)
#include <Windows.h>
#include <shellapi.h>  // CommandLineToArgvW(起動オプションの読み取り)
#pragma comment(lib, "Shell32.lib")
#define SECURITY_WIN32
#include <security.h>  // GetUserNameExW(Windowsのアカウントの表示名)
#pragma comment(lib, "Secur32.lib")
#include <algorithm>  // std::clamp(設定のファイルの値を範囲に収める)
#include <cstdio>
#include <cstdint>
#include <random>   // このPCの番号(UUID)を作る

namespace
{
    // UTF-8の文字列を、文字の途中で切らずにmaxBytesバイト以内へ縮める(名前はプロフィールの16バイトの欄で送るため)
    std::string TrimUtf8(const std::string& s, size_t maxBytes)
    {
        if (s.size() <= maxBytes) return s;
        size_t cut = maxBytes;
        while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) cut--;  // 続きのバイトの所では切らない
        return s.substr(0, cut);
    }

    // ワイド文字(UTF-16)→UTF-8。変換できなければ空
    std::string ToUtf8(const wchar_t* w)
    {
        const int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
        if (len <= 1) return std::string();
        std::string out(len - 1, '\0');  // 末尾のヌル終端分を除いた長さ
        WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), len, nullptr, nullptr);
        return out;
    }

    // 遊ぶ人ごとの物を置く場所: %LOCALAPPDATA%\PartyGunShield(配布物を入れ替えても残る)。読めなければ今のフォルダ
    std::wstring PlayerDataDir()
    {
        wchar_t base[MAX_PATH]{};
        const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
        return (n > 0 && n < MAX_PATH) ? std::wstring(base) + L"\\PartyGunShield" : std::wstring(L".");
    }

    constexpr float kLookSpeedMin = 0.25f;  // 視点の速さの倍率の下限(マウス・パッド共通。設定のファイルが壊れていても、この範囲に収める)
    constexpr float kLookSpeedMax = 3.0f;   // 同じく上限
}

// 設定のファイル(settings.txt)から、マウスとパッドの視点の速さを読む。ファイルが無ければ標準のまま
void GameSession::LoadPlayerSettings()
{
    // 1行に「名前=値」。知らない名前の行は飛ばす(後から項目を足しても、前のバージョンの設定のファイルを読めるように)
    FILE* f = nullptr;  // 設定のファイル
    if (_wfopen_s(&f, (PlayerDataDir() + L"\\settings.txt").c_str(), L"r") != 0 || !f) return;  // まだ無ければ標準のまま
    char line[128]{};
    while (fgets(line, sizeof(line), f))
    {
        float value = 0.0f;  // 読んだ値
        if (sscanf_s(line, "mouse.lookSpeed=%f", &value) == 1) s_mouseLookSpeed = std::clamp(value, kLookSpeedMin, kLookSpeedMax);
        else if (sscanf_s(line, "pad.lookSpeed=%f", &value) == 1) s_padLookSpeed = std::clamp(value, kLookSpeedMin, kLookSpeedMax);
    }
    fclose(f);
}

// マウスとパッドの視点の速さを、設定のファイルへ書く(フォルダが無ければ作る)
void GameSession::SavePlayerSettings()
{
    const std::wstring dir = PlayerDataDir();
    CreateDirectoryW(dir.c_str(), nullptr);  // 既にあれば何もしない
    FILE* f = nullptr;  // 設定のファイル
    if (_wfopen_s(&f, (dir + L"\\settings.txt").c_str(), L"w") != 0 || !f) return;
    fprintf(f, "mouse.lookSpeed=%.2f\n", s_mouseLookSpeed);
    fprintf(f, "pad.lookSpeed=%.2f\n", s_padLookSpeed);
    fclose(f);
}

PlayerTeam GameSession::s_myTeam = PlayerTeam::Gun;  // 既定は銃の陣営
float GameSession::s_padLookSpeed = 1.0f;             // パッドの視点の速さ(標準)
float GameSession::s_mouseLookSpeed = 1.0f;           // マウスの視点の速さ(標準)
bool  GameSession::s_hintsEnabled = true;            // 初めての人向けのヒントは、デフォルトで出す(慣れた人はロビーの設定で消す)
bool  GameSession::s_vibrationEnabled = false;        // 振動はデフォルトで使わない(使いたい人がロビーの設定でオンにする)
float GameSession::s_vibrationStrength = 1.0f;        // 振動の強さ(最大)
std::string GameSession::s_serverIP;  // デフォルトは空文字(=自動探索)
std::string GameSession::s_roomCode;  // デフォルトは空文字
std::string GameSession::s_nickname;  // デフォルトは空文字(初回アクセス時にWindowsのアカウントの名前で埋める)
std::string GameSession::s_modelId;   // デフォルトは空文字(未設定時は陣営に応じた既定モデルを返す)
GameSession::DemoBotMode GameSession::s_demoBotMode = GameSession::DemoBotMode::Off;
bool GameSession::s_demoLaunch = false;
int  GameSession::s_demoIndex = 0;
bool GameSession::s_demoSpectate = false;
int  GameSession::s_demoAutoStartPlayers = 0;
float GameSession::s_demoTitleSeconds = 0.0f;
bool GameSession::s_netCompress = true;
bool GameSession::s_openRooms = false;  // ふだんは「はじめる」の前のタイトルから始める
bool GameSession::s_drawEveryFrame = false;  // ふだんは、裏にあるBotの窓は描く回数を減らす
std::string GameSession::s_launchRoomCode;
std::string GameSession::s_launchServer;

void GameSession::ParseLaunchArgs()
{
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return;

    for (int i = 1; i < argc; i++)
    {
        const std::wstring arg = argv[i];
        const bool hasValue = (i + 1 < argc);
        if (arg == L"--demo-bot")
        {
            s_demoLaunch = true;
            s_demoBotMode = DemoBotMode::WhenInactive;
        }
        else if (arg == L"--demo-index" && hasValue)
        {
            s_demoIndex = _wtoi(argv[++i]);
        }
        else if (arg == L"--demo-spectate")
        {
            s_demoSpectate = true;  // デモ起動で、観戦として入室する
        }
        else if (arg == L"--no-compress")
        {
            s_netCompress = false;  // 通信を圧縮しない(計測用)
        }
        else if (arg == L"--draw-every-frame")
        {
            s_drawEveryFrame = true;  // 裏にあるBotの窓でも毎フレーム描く(PrintWindowで窓の絵を撮る計測用)
        }
        else if (arg == L"--demo-title" && hasValue)
        {
            s_demoTitleSeconds = static_cast<float>(_wtof(argv[++i]));  // タイトル画面を見せる秒
        }
        else if (arg == L"--demo-autostart" && hasValue)
        {
            s_demoAutoStartPlayers = _wtoi(argv[++i]);
        }
        else if (arg == L"--open-rooms")
        {
            s_openRooms = true;  // 「部屋をさがす」を開いた状態から始める
        }
        else if (arg == L"--server" && hasValue)
        {
            // サーバーのアドレス(IP・ホスト名・接続コード。英数字と記号だけなので、ASCIIの文字だけを1文字ずつ詰め替える)
            const std::wstring addr = argv[++i];
            s_launchServer.clear();
            for (wchar_t c : addr)
            {
                if (c < 0x80) s_launchServer += static_cast<char>(c);
            }
        }
        else if (arg == L"--net-trace" && hasValue)
        {
            // 計測用: 試合中に自分の画面に見えている物をCSVへ書く(画面どうしの食い違いを測る)
            NetTrace::Open(argv[++i]);
        }
        else if (arg == L"--room" && hasValue)
        {
            // 合言葉は英数字だけなので、ASCIIの文字だけを1文字ずつ詰め替えるだけでよい
            const std::wstring code = argv[++i];
            s_launchRoomCode.clear();
            for (wchar_t c : code)
            {
                if (c < 0x80) s_launchRoomCode += static_cast<char>(c);
            }
        }
    }
    LocalFree(argv);

    // 試合を自動で始めるBot対戦(ランチャーの「試合を自動で始める」)は、前面の窓でも常にbotが動かす。
    // 前面の窓だけ人の操作に切り替えると、サーバーの画面を見ようとクリックした時などに、その窓のキャラだけ止まってしまうため。
    // 人が操作したい時は、F1の「デモ用bot」で「アクティブでない間だけbot」に戻せる
    if (s_demoLaunch && s_demoAutoStartPlayers > 0)
    {
        s_demoBotMode = DemoBotMode::Always;
    }
}

// このPCの番号(UUID、36文字)を返す。初めての時だけ作って保存し、以後は保存した物を読む(読んだ物は覚えておく)
const std::string& GameSession::GetPlayerUuid()
{
    static std::string uuid;  // 一度読んだ・作った番号
    if (!uuid.empty()) return uuid;

    // 置き場所: %LOCALAPPDATA%\PartyGunShield\player_id.txt(配布物を入れ替えても同じ番号のまま)
    const std::wstring dir = PlayerDataDir();
    const std::wstring path = dir + L"\\player_id.txt";

    // 前に作った番号があれば、それを使う
    FILE* f = nullptr;  // 読む・書くファイル
    if (_wfopen_s(&f, path.c_str(), L"rb") == 0 && f)
    {
        char buf[64]{};
        const size_t got = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        std::string text(buf, got);
        while (!text.empty() && (text.back() == '\r' || text.back() == '\n' || text.back() == ' ')) text.pop_back();
        if (text.size() == 36) uuid = text;
    }
    if (uuid.empty())
    {
        // 無ければ作る(ランダムな128ビットを、UUIDの形 xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx にする)
        std::random_device rd;
        std::mt19937_64 rng((static_cast<uint64_t>(rd()) << 32) ^ rd() ^ static_cast<uint64_t>(GetTickCount64()));
        uint8_t bytes[16];
        for (auto& b : bytes) b = static_cast<uint8_t>(rng() & 0xFF);
        bytes[6] = static_cast<uint8_t>((bytes[6] & 0x0F) | 0x40);  // UUID のバージョン4(ランダム)
        bytes[8] = static_cast<uint8_t>((bytes[8] & 0x3F) | 0x80);  // 種類(RFC 4122)
        char text[37]{};
        snprintf(text, sizeof(text), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
            bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
            bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
        uuid = text;
        CreateDirectoryW(dir.c_str(), nullptr);  // 既にあれば何もしない
        if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f)
        {
            fwrite(uuid.data(), 1, uuid.size(), f);
            fclose(f);
        }
    }
    return uuid;
}

// ゲームのバージョンの文字列を返す
const char* GameSession::GetGameVersion()
{
    // このファイルをビルドした日時(例: "Nov 20 2026 18:05:12")。配布物を作るたびに変わる
    return __DATE__ " " __TIME__;
}

// 名前を返す。まだ決まっていなければ、Windowsのアカウントの名前から初期値を作る
const std::string& GameSession::GetNickname()
{
    if (s_nickname.empty())
    {
        // まだ一度もオプションで設定されていない場合、Windowsにログインしているアカウントの表示名を初期値にする
        // (ログインIDより、表示名の方が本人の付けた名前で分かりやすい)。
        // 表示名が無い・取れない時だけ、ログインIDを使う
        wchar_t buf[256]{};
        ULONG displayLen = static_cast<ULONG>(std::size(buf));
        if (GetUserNameExW(NameDisplay, buf, &displayLen) && displayLen > 0)
        {
            s_nickname = ToUtf8(buf);
        }
        if (s_nickname.empty())
        {
            DWORD len = static_cast<DWORD>(std::size(buf));
            if (GetUserNameW(buf, &len) && len > 1) s_nickname = ToUtf8(buf);
        }
        s_nickname = TrimUtf8(s_nickname, 15);  // 送る欄(16バイト)に、文字の途中で切れずに収まるように

        if (s_nickname.empty())
        {
            s_nickname = "プレイヤー";  // ユーザー名の取得にも失敗した場合の最終フォールバック
        }
    }
    return s_nickname;
}

// 使うモデルのID(選んでいなければ陣営の既定のモデル)
std::string GameSession::GetModelId()
{
    // 明示的にモデル選択されていればそれを、されていなければ陣営に応じた既定モデルを返す
    if (!s_modelId.empty())
    {
        return s_modelId;
    }
    return ModelCatalog::DefaultForTeam(s_myTeam);
}

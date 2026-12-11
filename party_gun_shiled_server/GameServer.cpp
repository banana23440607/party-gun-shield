// ゲームのサーバー本体(GameServer)の中身: 起動の準備・部屋・受け取ったパケットの振り分けと中継・状態のまとめ送り・
// 審判の進め方・1秒ごとの片付けとログ。計測のCSVだけは GameServerMeasure.cpp に分けてある
#include "GameServer.h"
#include "../shared/ConnectCode.h"
#include "WatchProtocol.h"  // 離れた所から管理画面で見る合図
#include "ExeDir.h"         // exeの隣の watch_key.txt を読む(Windows.hを含むので、ソケットのヘッダーより後に置く)
#include "PlatformInfo.h"   // どのOSで動いているか(同じくWindows.hを含むので、この位置に置く)
#include "../shared/MapData.h"      // 試合のマップの大きさ(審判が使う)
#include "../shared/MatchRules.h"   // ホストが配る試合のルールを、審判にも当てはめる
#include "../shared/TeamScaling.h"  // 人数補正(盾の耐久値・ガードの角度など)
#include "../shared/BalanceConfig.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <thread>
#ifdef _WIN32
#define PGS_SSCANF sscanf_s  // Windowsは安全な関数(_s の付く物)を使う(普通のsscanfはエラーになる設定のため)
#else
#define PGS_SSCANF sscanf
#endif
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <cstring>
#ifndef _WIN32
#include <sys/resource.h>  // getrusage(サーバーのCPUの使用率を出す)
#endif
#ifdef _WIN32
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#endif

namespace
{
    // サーバーが同時に受け付ける接続の上限。enet_host_createのpeerCountはサーバー自身を含まない「相手側」の数。
    // ENetは enet_host_service・enet_host_flush を呼ぶたびに、送る物が無いかを枠の全部(空き枠も)で見て回る
    // (protocol.c の enet_protocol_send_outgoing_commands)。ENetの上限の4095枠にすると1回に約1.5MBを読み回すことになり、
    // 誰もいなくてもCPUを使っていた。1部屋の想定は2〜8人、負荷テストでも100人前後なので、256枠あれば足りる
    constexpr size_t MAX_PEERS = 256;
    constexpr long kIdleWaitMicros = 50000;  // ENetの接続が1つも無い時(合言葉をまだ送っていない接続・見る人も数える)の待ちの上限(マイクロ秒=50ミリ秒)
    constexpr double kUnverifiedTimeout = 15.0;  // 合言葉の合うパケットを送ってこない接続を切るまでの秒
    constexpr double kWatchInterval = 0.5;  // 見ている人へ様子を送る間隔(秒)
    constexpr double kBundleInterval = 1.0 / 60.0;  // 状態をまとめて送る間隔(秒。ゲームの1フレームと同じ)

    // このプロセスがこれまでに使ったCPUの時間(秒。全部のスレッドの合計)。1秒ごとの差から使用率を出す
    double ProcessCpuSeconds()
    {
#ifdef _WIN32
        FILETIME created{}, exited{}, kernel{}, user{};
        if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return 0.0;
        const auto toSec = [](const FILETIME& f) { return static_cast<double>((static_cast<uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime) * 1e-7; };
        return toSec(kernel) + toSec(user);
#else
        rusage usage{};
        if (getrusage(RUSAGE_SELF, &usage) != 0) return 0.0;
        return usage.ru_utime.tv_sec + usage.ru_stime.tv_sec + (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) * 1e-6;
#endif
    }


    // 外部の「今の自分のグローバルIPを教えてくれるだけの」サービス(api.ipify.org)へ問い合わせて、
    // このPCの現在のWAN側(公開)IPアドレスを取得する。取得できなければ空文字を返す。
    // 家庭用回線は固定IP契約でない限りIPが変わりうるため、決め打ちせず起動のたびに取得し直す。
    // 回線の不調で起動が固まらないよう、待ちを切り上げる(Linuxは全体で3秒。Windowsは名前解決・接続・送信・受信のそれぞれ3秒なので、合わせて12秒ほどが目安)
    std::string FetchPublicIP()
    {
        std::string result;
#ifndef _WIN32
        // Linux(Azure)では、curlコマンドで同じサービスへ問い合わせる
        if (FILE* pipe = popen("curl -s --max-time 3 https://api.ipify.org", "r"))
        {
            char buf[64] = {};
            while (fgets(buf, sizeof(buf), pipe)) result += buf;
            pclose(pipe);
        }
        while (!result.empty() && (result.back() == '\n' || result.back() == '\r' || result.back() == ' ')) result.pop_back();
        return result;
#else
        HINTERNET hSession = WinHttpOpen(L"party_gun_shiled_server",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession)
        {
            return result;
        }

        // 回線トラブルや相手サーバーの不調でサーバー起動そのものが固まらないよう、短めのタイムアウトにしておく
        WinHttpSetTimeouts(hSession, 3000, 3000, 3000, 3000);

        HINTERNET hConnect = WinHttpConnect(hSession, L"api.ipify.org", INTERNET_DEFAULT_HTTPS_PORT, 0);
        HINTERNET hRequest = hConnect
            ? WinHttpOpenRequest(hConnect, L"GET", L"/", nullptr, WINHTTP_NO_REFERER,
                WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
            : nullptr;

        if (hRequest
            && WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
            && WinHttpReceiveResponse(hRequest, nullptr))
        {
            DWORD available = 0;
            while (WinHttpQueryDataAvailable(hRequest, &available) && available > 0)
            {
                std::vector<char> buf(available);
                DWORD read = 0;
                if (!WinHttpReadData(hRequest, buf.data(), available, &read))
                {
                    break;
                }
                result.append(buf.data(), read);
            }
        }

        if (hRequest) WinHttpCloseHandle(hRequest);
        if (hConnect) WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);

        // 応答の前後に付くことがある改行・空白を取り除く(api.ipify.orgはIPだけを返す想定だが念のため)
        while (!result.empty() && (result.back() == '\n' || result.back() == '\r' || result.back() == ' '))
        {
            result.pop_back();
        }
#endif
        return result;
    }
}

// 誤読しやすい文字(0/O, 1/I等)を除いた32文字から、口頭で伝えやすい4文字の合言葉を作る(--room が無い時に Init で1回)
std::string GameServer::GenerateRoomCode()
{
#ifdef _DEBUG
    // Debugビルドは毎回ランダムだとランチャーでの動作確認が面倒なため、決まった値にする。
    // 合言葉の照合そのものは止めないので、間違った合言葉が実際に断られることも確かめられる
    return "TEST";
#else
    static const char charset[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    std::string code;
    for (int i = 0; i < 4; i++)
    {
        code += charset[rand() % (sizeof(charset) - 1)];
    }
    return code;
#endif
}

bool GameServer::RoomCodeMatches(const std::string& code) const
{
    // LAN探索で使う。Debug/Release問わず、いつも本物の照合をする(でないと間違った合言葉が断られることを確かめられない)。
    // 今ある部屋の合言葉なら通す。部屋を複数持てる時(--rooms 2以上)は、まだ部屋を作れる数なら、新しく作れる合言葉も通す
    if (m_rooms.find(code) != m_rooms.end()) return true;
    return m_maxRooms > 1 && IsValidRoomCode(code) && static_cast<int>(m_rooms.size()) < m_maxRooms;
}

bool GameServer::IsValidRoomCode(const std::string& code) const
{
    // 合言葉として使えるのは、英数字(と - _)の1〜7文字(パケットの合言葉の欄が8バイトで、終わりの印を入れるため)
    if (code.empty() || code.size() >= sizeof(PlayerProfilePacket::roomCode)) return false;
    return std::all_of(code.begin(), code.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_'; });
}

GameServer::Room* GameServer::FindRoom(const std::string& code)
{
    const auto it = m_rooms.find(code);
    return it != m_rooms.end() ? it->second.get() : nullptr;
}

GameServer::Room* GameServer::FindOrCreateRoom(const std::string& code)
{
    if (Room* room = FindRoom(code)) return room;
    // 部屋を複数持てない設定・使えない合言葉・部屋の数が上限なら作らない(知らない合言葉として断る)
    if (m_maxRooms <= 1 || !IsValidRoomCode(code) || static_cast<int>(m_rooms.size()) >= m_maxRooms) return nullptr;
    auto room = std::make_unique<Room>();  // 新しい部屋(ルール・マップの大きさは起動時の値から始める)
    room->code = code;
    room->rules = m_defaultRules;
    room->mapSize = m_defaultMapSize;
    room->referee.SetRewindScale(m_rewindScale);
    room->emptySince = m_monitor.Now();  // まだ誰も入っていない(入らないまま60秒たてば片付ける)
    Room* raw = room.get();
    m_rooms.emplace(code, std::move(room));
    m_monitor.Log("部屋「" + code + "」を作った(今" + std::to_string(m_rooms.size()) + "部屋)");
    return raw;
}

GameServer::Room* GameServer::RoomOf(ENetPeer* peer)
{
    const auto it = m_peerRoom.find(peer);
    return it != m_peerRoom.end() ? it->second : nullptr;
}

GameServer::Room* GameServer::ResolveRoom(ENetPeer* sender, const std::string& code)
{
    // もう部屋に入っている接続は、その部屋の合言葉のパケットだけ受け取る(途中で別の部屋の合言葉が来たら断る)
    if (Room* room = RoomOf(sender)) return room->code == code ? room : nullptr;
    return FindOrCreateRoom(code);
}

void GameServer::UseRoomContext(Room& room)
{
    // 試合のルール・マップの大きさ・人数補正は、プログラム全体で1つずつ持つ値なので、この部屋の物に作り直してから判定する。
    // 同じ部屋が続く時(部屋が1つの時はいつも)は何もしない。ルールが同じならマップは作り直さない(大きさだけ違えば作り直す)。
    // 部屋が替わった時は、ルールが同じでも、拠点の大きさを決める人数と人数補正を当てはめる(軽いので)
    if (m_contextRoom == &room) return;
    const bool sameRules = (m_contextRules == room.rules);
    if (!sameRules && !room.rules.empty()) MatchRules::Apply(room.rules.data(), static_cast<int>(room.rules.size()));
    if (!sameRules || MapData::CurrentSize() != room.mapSize) MapData::SetSize(room.mapSize);
    MapData::SetBaseRadiusPlayers(room.baseRadiusPlayers);
    TeamScaling::Apply(room.scaleGun, room.scaleShield);
    m_contextRules = room.rules;
    m_contextRoom = &room;
}

void GameServer::LeaveRoom(ENetPeer* peer)
{
    // 切れた接続を部屋から外し、その接続で遊んでいたプレイヤーを審判・プロフィール・状態・進み具合からも消す
    Room* room = RoomOf(peer);
    if (room == nullptr) return;
    m_peerRoom.erase(peer);
    room->peers.erase(std::remove(room->peers.begin(), room->peers.end(), peer), room->peers.end());
    for (auto it = room->playerPeers.begin(); it != room->playerPeers.end(); )
    {
        if (it->second != peer) { it = std::next(it); continue; }
        room->referee.RemovePlayer(it->first);  // 審判からも外す
        room->profiles.erase(it->first);        // 後から入る人に送るプロフィールからも外す
        room->latestStates.erase(it->first);    // まとめて送る状態からも外す
        room->playerMeta.erase(it->first);
        it = room->playerPeers.erase(it);
    }
    if (room->peers.empty()) room->emptySince = m_monitor.Now();  // 空になった(しばらくしたら片付ける)
}

std::string GameServer::GenerateFreshRoomCode() const
{
    // 誤読しやすい文字(0/O, 1/I等)を除いた4文字。Debugビルドでも毎回ランダム(GenerateRoomCodeはDebugだと決まった値なので使わない)。
    // 今ある部屋と重なったら作り直す(50回まで)
    static const char charset[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    for (int attempt = 0; attempt < 50; attempt++)
    {
        std::string code;  // 作った合言葉
        for (int i = 0; i < 4; i++) code += charset[rand() % (sizeof(charset) - 1)];
        if (m_rooms.find(code) == m_rooms.end()) return code;
    }
    return "";  // (まず起きないが、空いている合言葉が見つからなかった)
}

void GameServer::HandleRoomListRequest(ENetPeer* sender, const RoomListRequestPacket& request)
{
    // 連打されても0.5秒に1回まで
    const double now = m_monitor.Now();
    auto it = m_roomListAnsweredAt.find(sender);
    if (it != m_roomListAnsweredAt.end() && now - it->second < 0.5) return;
    m_roomListAnsweredAt[sender] = now;

    RoomListPacket reply{};
    reply.magic = ROOM_LIST_MAGIC;
    // 公開の部屋を作ってほしいと頼まれたら、まだ使われていない合言葉で作る(部屋を1つしか持てない設定・部屋の数が上限なら作らない)
    if (static_cast<RoomListAction>(request.action) == RoomListAction::CreatePublic)
    {
        const std::string code = (m_maxRooms > 1) ? GenerateFreshRoomCode() : std::string();  // 新しい部屋の合言葉
        Room* room = code.empty() ? nullptr : FindOrCreateRoom(code);
        if (room != nullptr)
        {
            room->isPublic = true;
            snprintf(reply.created, sizeof(reply.created), "%s", code.c_str());
            m_monitor.Log("「部屋をさがす」から公開の部屋「" + code + "」を作った");
        }
    }
    // 公開の部屋だけを並べる(起動時の合言葉の部屋を先に。自分で決めた合言葉の部屋は出さない。ROOM_LIST_MAX 件まで)
    std::vector<const Room*> list;  // 一覧に入れる部屋
    if (m_mainRoom != nullptr) list.push_back(m_mainRoom);
    for (const auto& [code, room] : m_rooms)
    {
        if (room.get() != m_mainRoom && room->isPublic) list.push_back(room.get());
    }
    reply.count = static_cast<int>(std::min<size_t>(list.size(), ROOM_LIST_MAX));
    for (int i = 0; i < reply.count; i++)
    {
        RoomListEntry& e = reply.rooms[i];
        snprintf(e.code, sizeof(e.code), "%s", list[static_cast<size_t>(i)]->code.c_str());
        e.players = static_cast<uint8_t>(std::min<size_t>(list[static_cast<size_t>(i)]->peers.size(), 255));
        e.inMatch = list[static_cast<size_t>(i)]->refereeMatch ? 1 : 0;
    }
    enet_peer_send(sender, CHANNEL_EVENT, enet_packet_create(&reply, sizeof(reply), ENET_PACKET_FLAG_RELIABLE));
    m_monitor.OnSentTo(sender->incomingPeerID, sizeof(reply));
}

void GameServer::CleanupEmptyRooms(double now)
{
    // 誰もいなくなってから60秒たった部屋を片付ける(起動時の合言葉の部屋は、いつも残す)
    constexpr double kEmptyRoomKeep = 60.0;  // 空の部屋を残しておく秒
    for (auto it = m_rooms.begin(); it != m_rooms.end(); )
    {
        Room* room = it->second.get();
        if (room == m_mainRoom || !room->peers.empty() || room->emptySince < 0.0 || now - room->emptySince < kEmptyRoomKeep) { ++it; continue; }
        if (m_contextRoom == room) { m_contextRoom = nullptr; m_contextRules.clear(); }  // 共有の値は次に使う部屋で作り直させる
        m_monitor.ForgetRoom(room->code);
        m_monitor.Log("部屋「" + room->code + "」を片付けた(誰もいなくなって" + std::to_string(static_cast<int>(kEmptyRoomKeep)) + "秒)");
        it = m_rooms.erase(it);
    }
}

bool GameServer::Init()
{
    NetStartup();  // ソケットの準備(WindowsはWinsockの初期化、Linuxは何もしない)

    srand(static_cast<unsigned int>(time(nullptr)));  // 合言葉のランダム生成用に毎回シードし直す
    m_roomCode = m_roomCodeOverride.empty() ? GenerateRoomCode() : m_roomCodeOverride;
    m_monitor.SetServerInfo(m_roomCode, "", "");
    m_monitor.Log("合言葉(ルームコード): " + m_roomCode + "  一緒に遊ぶ人に伝えて、接続画面で入力してもらう");

    CreateFirstRoom();     // 起動時の合言葉の部屋
    ShowConnectCode();     // 別回線の相手に伝える接続コード

    // 入室者と遊んだ中身をVMのMySQLへ書く係。MySQLの部品無しで作ったサーバー(Windows 用)では何もしない
    m_monitor.SetPlayerDb(&m_db);
    m_db.Start();

    LoadWatchKey();        // 離れた所から管理画面で見る用の鍵

    if (!CreateGameHost()) return false;  // ゲームの通信の口

    // 決まりのポート以外で動かす時(同じPC・VMに部屋の数だけサーバーを並べる時)は、LAN探索に答えない。
    // 同じ探索用のポートを何個ものサーバーが取り合うと、どれが答えるか決まらないため
    if (m_gamePort != GAME_PORT)
    {
        m_monitor.Log("決まりのポート(" + std::to_string(GAME_PORT) + ")ではないので、LAN探索には答えない(IP:ポートで直接つなぐ)");
        return true;
    }
    return OpenDiscoverSocket();  // LAN探索の口
}

// 起動時の合言葉の部屋を作る(この部屋はいつもあり、片付けない)。
// 起動した時のルールとマップの大きさを、新しく作る部屋の始まりの値として覚えておく
void GameServer::CreateFirstRoom()
{
    m_defaultRules.assign(MATCH_RULES_VALUE_COUNT, 0.0f);
    m_defaultRules.resize(static_cast<size_t>(std::max(0, MatchRules::Capture(m_defaultRules.data(), MATCH_RULES_VALUE_COUNT))));
    m_defaultMapSize = MapData::CurrentSize();
    auto firstRoom = std::make_unique<Room>();  // 起動時の合言葉の部屋
    firstRoom->code = m_roomCode;
    firstRoom->rules = m_defaultRules;
    firstRoom->mapSize = m_defaultMapSize;
    firstRoom->referee.SetRewindScale(m_rewindScale);
    firstRoom->isPublic = true;  // いつもの部屋は「部屋をさがす」に出す
    m_mainRoom = firstRoom.get();
    m_rooms.emplace(m_roomCode, std::move(firstRoom));
    if (m_maxRooms > 1) m_monitor.Log("部屋は" + std::to_string(m_maxRooms) + "個まで(知らない合言葉で入ってきたら、その合言葉の部屋を作る)");
#ifdef _DEBUG
    m_monitor.Log("[Debugビルド] 合言葉は開発用の固定値。照合自体は本番同様に行う");
#endif
}

// 別回線(自宅以外)の相手と繋ぐ時に伝える接続コード(公開IPを8文字にした物。ConnectCode)を作ってログと管理画面に出す。
// ポート開放が済んでいなくても出す(繋がるかどうかは別の問題として、まず値を見せる)
void GameServer::ShowConnectCode()
{
    const std::string publicIp = FetchPublicIP();
    std::string connectCode;
    if (!publicIp.empty())
    {
        unsigned int ipA = 0, ipB = 0, ipC = 0, ipD = 0;
        if (PGS_SSCANF(publicIp.c_str(), "%u.%u.%u.%u", &ipA, &ipB, &ipC, &ipD) == 4
            && ipA < 256 && ipB < 256 && ipC < 256 && ipD < 256)
        {
            connectCode = ConnectCode::Encode(
                static_cast<uint8_t>(ipA), static_cast<uint8_t>(ipB),
                static_cast<uint8_t>(ipC), static_cast<uint8_t>(ipD));
            m_monitor.Log("接続コード(別回線の相手に伝える用): " + connectCode + "  実際のIP: " + publicIp
                + "(ポート開放が済んでいないと別回線からは繋がらない)");
        }
    }
    else
    {
        m_monitor.Log("接続コードの自動取得に失敗(インターネット未接続、または回線側の制限)。別回線の相手にはIPアドレスを直接伝える");
    }
    m_monitor.SetServerInfo(m_roomCode, connectCode, publicIp);
}

// 離れた所から管理画面で見る用の鍵を、exeの隣の watch_key.txt から読む(63文字まで)。
// 無ければ見る機能は使わない(鍵そのものはログに出さない)
void GameServer::LoadWatchKey()
{
    m_watchKey = ReadFirstLineNextToExe("watch_key.txt");
    if (m_watchKey.size() >= sizeof(WatchHelloPacket::key)) m_watchKey.resize(sizeof(WatchHelloPacket::key) - 1);
    m_monitor.Log(m_watchKey.empty()
        ? "watch_key.txt が無いので、離れた所から管理画面で見る機能は使わない"
        : "離れた所から管理画面で見られるようにした(鍵 watch_key.txt あり)");
}

// ゲームの通信の口(ENet)を作る。ポートが使用中なら1秒おきに5回までやり直す
bool GameServer::CreateGameHost()
{
    if (enet_initialize() != 0)
    {
        m_monitor.Log("ENetの初期化に失敗しました");
        return false;
    }

    ENetAddress gameAddr{};       // ゲーム用ENetホストのバインド先
    gameAddr.host = ENET_HOST_ANY;
    gameAddr.port = static_cast<enet_uint16>(m_gamePort);  // IPを直接打って繋げるよう、決まったポートにする(--port で変えられる)

    // 直前のプロセスがまだポートを離してない場合に備えてリトライする(DISCOVER用ソケットと同じ対策)
    for (int i = 0; i < 5; i++)
    {
        m_enetServer = enet_host_create(&gameAddr, MAX_PEERS, CHANNEL_COUNT, 0, 0);
        if (m_enetServer != nullptr)
        {
            break;
        }
        m_monitor.Log("ゲーム用ポート" + std::to_string(m_gamePort) + "が使用中、リトライ中... (" + std::to_string(i + 1) + "/5)");
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));  // 1秒待ってからリトライ
    }

    // 通信の圧縮。ENetがUDPを1通送る直前に中身を丸ごと圧縮し、届いた物はゲームに渡す前に戻す。
    // 小さくならない通はそのまま送る。圧縮する側としない側は話せないので、ゲームも同じ設定にする
    if (m_enetServer != nullptr && m_compress)
    {
        enet_host_compress_with_range_coder(m_enetServer);
        m_monitor.Log("通信を圧縮する(ENetのレンジコーダー)");
    }
    else if (m_enetServer != nullptr)
    {
        m_monitor.Log("通信を圧縮しない(--no-compress)");
    }

    if (m_enetServer == nullptr)
    {
        m_monitor.Log("ゲーム用ポート" + std::to_string(m_gamePort) + "のbindに失敗しました(他のサーバーが動いていないか確認)");
        return false;
    }

    m_monitor.Log("ゲーム用ポート: " + std::to_string(m_gamePort) + " で待ち受け開始(最大" + std::to_string(MAX_PEERS) + "接続)");
    m_monitor.SetGamePort(m_gamePort);  // 管理画面に本当のポートを出す
    return true;
}

// LAN探索(DISCOVER)に答えるためのソケットを開く。ポートが使用中なら1秒おきに5回までやり直す
bool GameServer::OpenDiscoverSocket()
{
    m_discoverSock = socket(AF_INET, SOCK_DGRAM, 0);
    if (m_discoverSock == INVALID_SOCKET)
    {
        return false;
    }

    int reuse2 = 1;  // ポート再利用フラグ
    setsockopt(m_discoverSock, SOL_SOCKET, SO_REUSEADDR, (char*)&reuse2, sizeof(reuse2));

    sockaddr_in discoverAddr{};  // DISCOVER用ソケットのバインド先
    discoverAddr.sin_family = AF_INET;
    discoverAddr.sin_port = htons(PORT);
    discoverAddr.sin_addr.s_addr = INADDR_ANY;

    for (int i = 0; i < 5; i++)
    {
        if (bind(m_discoverSock, (sockaddr*)&discoverAddr, sizeof(discoverAddr)) != SOCKET_ERROR)
        {
            return true;
        }
        m_monitor.Log("LAN探索用ポート" + std::to_string(PORT) + "が使用中、リトライ中... (" + std::to_string(i + 1) + "/5)");
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));  // 1秒待ってからリトライ
    }

    m_monitor.Log("LAN探索用ポート" + std::to_string(PORT) + "のbindに失敗しました");
    closesocket(m_discoverSock);
    enet_host_destroy(m_enetServer);
    return false;
}

std::string GameServer::GetLocalIP(const sockaddr_in& peerAddr)
{
    // gethostname()で調べると、PCにWi-Fi以外の仮想アダプタ(VPN/VMware等)がある時に、
    // 関係ないアダプタのIP(相手から届かないIP)を返してしまうことがある。
    // 「相手のアドレスへUDPソケットをconnectする」と、実際にパケットを送らずに、
    // OSがその相手への経路に使うこのPCのIPを教えてくれるので、それを使う(失敗したら 127.0.0.1)
    SOCKET probeSock = socket(AF_INET, SOCK_DGRAM, 0);
    if (probeSock == INVALID_SOCKET)
    {
        return "127.0.0.1";
    }

    if (connect(probeSock, (sockaddr*)&peerAddr, sizeof(peerAddr)) == SOCKET_ERROR)
    {
        closesocket(probeSock);
        return "127.0.0.1";
    }

    sockaddr_in localAddr{};
    SockLen addrLen = sizeof(localAddr);
    getsockname(probeSock, (sockaddr*)&localAddr, &addrLen);

    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &localAddr.sin_addr, ip, sizeof(ip));
    closesocket(probeSock);

    return std::string(ip);
}

// 送ってきた本人(sender)を除く、その部屋の接続中の全員へpacketを配り、配った人数を返す。
// enet_host_broadcast()は送った本人を除けない(host.cで確認済み)ため、部屋の接続の一覧を自分で回す
// (ENetの枠を全部見るより、合言葉の合った接続だけを見る方が少なくて済む)
int GameServer::Broadcast(Room& room, ENetPeer* sender, enet_uint8 channelID, ENetPacket* packet)
{
    const size_t size = packet->dataLength;  // 送った後は解放されうるので、先に控えておく
    int recipients = 0;
    for (ENetPeer* peer : room.peers)  // その部屋の人だけに配る
    {
        if (peer->state != ENET_PEER_STATE_CONNECTED || peer == sender)
        {
            continue;  // 切れかけの接続、送信者本人には送らない
        }
        enet_peer_send(peer, channelID, packet);
        m_monitor.OnSentTo(peer->incomingPeerID, size);
        recipients++;
    }

    // 誰にも送れなかった時(自分以外に接続がいない等)は参照カウントが0のままなので、ここで解放する。
    // 1人以上に送れていれば、送り終えた時にENetが解放する
    if (packet->referenceCount == 0)
    {
        enet_packet_destroy(packet);
    }
    return recipients;
}

void GameServer::MarkVerified(ENetPeer* peer, Room& room)
{
    // ENetPeerのdataは自由に使える欄。合言葉の合うパケットを1回でも送ってきた接続に印を付け、配る相手の一覧に入れる
    if (reinterpret_cast<uintptr_t>(peer->data) == kPeerVerified)
    {
        return;
    }
    peer->data = reinterpret_cast<void*>(kPeerVerified);
    m_pendingSince.erase(peer);  // 合言葉が合ったので、待ちの一覧から外す
    // 合言葉の部屋に入れる
    room.peers.push_back(peer);
    room.emptySince = -1.0;
    m_peerRoom[peer] = &room;
    m_monitor.SetPeerRoom(peer->incomingPeerID, room.code);
    if (m_maxRooms > 1) m_monitor.Log("接続番号" + std::to_string(peer->incomingPeerID) + "が部屋「" + room.code + "」に入った(この部屋 " + std::to_string(room.peers.size()) + "人)");
}

void GameServer::DropStalePending(double now)
{
    // 合言葉の合うパケットも見る用の鍵も送ってこないまま、kUnverifiedTimeout(15)秒たった接続を切る。
    // ゲームはつないですぐプロフィールを送るので、ふつうは1秒もかからずに一覧から外れる
    for (auto it = m_pendingSince.begin(); it != m_pendingSince.end(); )
    {
        if (now - it->second < kUnverifiedTimeout) { ++it; continue; }
        ENetPeer* peer = it->first;
        m_monitor.Log("合言葉の合うパケットが" + std::to_string(static_cast<int>(kUnverifiedTimeout)) + "秒届かないので切った(接続番号" + std::to_string(peer->incomingPeerID) + ")");
        enet_peer_disconnect(peer, 0);
        it = m_pendingSince.erase(it);
    }
}

void GameServer::NotifyRoomCodeMismatch(ENetPeer* peer)
{
    // まだ合言葉の合うパケットを送ってきていない接続にだけ、1回だけ知らせる(毎フレーム送り返さない)
    if (reinterpret_cast<uintptr_t>(peer->data) != kPeerUnverified)
    {
        return;
    }
    peer->data = reinterpret_cast<void*>(kPeerNotified);

    ServerNoticePacket notice{};
    notice.magic = SERVER_NOTICE_MAGIC;
    notice.type = static_cast<int>(ServerNoticeType::RoomCodeMismatch);
    ENetPacket* packet = enet_packet_create(&notice, sizeof(notice), ENET_PACKET_FLAG_RELIABLE);
    enet_peer_send(peer, CHANNEL_EVENT, packet);
    m_monitor.OnSentTo(peer->incomingPeerID, sizeof(notice));
    m_monitor.Log("合言葉の違う接続(接続番号" + std::to_string(peer->incomingPeerID) + ")に、合言葉が違うことを知らせた");
}

void GameServer::HandleReceive(ENetPeer* sender, uint8_t channelID, ENetPacket* packet)
{
    const size_t size = packet->dataLength;
    // 記録用に中身を先に写しておく(中継した後はENetが解放しうる)
    std::array<uint8_t, sizeof(MatchRulesPacket)> copy{};
    memcpy(copy.data(), packet->data, std::min(size, copy.size()));
    const ReceivedPacket in{ sender, channelID, packet, sender->incomingPeerID, size, copy.data() };

    // 管理画面で見るだけの接続。見る用の合図(WatchHelloPacket)だけ受け取り、ほかは捨てて中継しない
    if (size == sizeof(WatchHelloPacket))
    {
        HandleWatchHello(sender, packet);
        return;
    }
    if (reinterpret_cast<uintptr_t>(sender->data) == kPeerWatcher)
    {
        enet_packet_destroy(packet);
        return;
    }

    // 「部屋をさがす」の問い合わせ。合言葉の無い接続から届くので、合言葉は確かめずに答える(中継はしない)
    if (size == sizeof(RoomListRequestPacket))
    {
        RoomListRequestPacket request{};
        memcpy(&request, packet->data, sizeof(request));
        enet_packet_destroy(packet);
        if (request.magic == ROOM_LIST_REQUEST_MAGIC) HandleRoomListRequest(sender, request);
        return;
    }

    // 毎フレームの状態(詰めた形)。大きさが毎回違うので、大きさではなく先頭の1バイトの目印(PACKED_STATE_TAG)で見分ける
    if (size >= 1 && packet->data[0] == PACKED_STATE_TAG)
    {
        ReceivePackedState(in);
        return;
    }

    // ここから下は、大きさで種類を見分ける
    if (size == sizeof(MatchRulesPacket))       ReceiveMatchRules(in);    // 試合のルール
    else if (size == sizeof(PingPacket))        ReceivePing(in);          // 遅延の計測のping/pong
    else if (size == sizeof(GameEventPacket))   ReceiveGameEvent(in);     // 発射・命中・パリィなどの合図
    else if (size == sizeof(PlayerProfilePacket)) ReceiveProfile(in);     // 名前・モデル・接続時刻
    else if (size == sizeof(ClientInfoPacket))  ReceiveClientInfo(in);    // 入室した人の情報
    else if (size == sizeof(DbStatsRequestPacket)) ReceiveDbStatsRequest(in);  // ロビーの「戦績」の頼み
    else if (size == sizeof(BundleLossReport))  ReceiveLossReport(in);    // サーバーから届かなかったまとめの知らせ
    else
    {
        // 知らない形のパケットは捨てる(毎フレームの状態は詰めた形だけを受け取る。前の88バイトの形もここで捨てる)
        m_monitor.OnPacket(in.key, PacketKind::Unknown, channelID, in.copy, size, 0);
        enet_packet_destroy(packet);
    }
}

// 合言葉・目印が合わないパケットを捨てる。記録に残し、送った人へ「合言葉が違う」と知らせる
void GameServer::RejectPacket(const ReceivedPacket& in)
{
    m_monitor.OnPacket(in.key, PacketKind::Rejected, in.channelID, in.copy, in.size, 0);
    enet_packet_destroy(in.packet);
    NotifyRoomCodeMismatch(in.sender);
}

// 毎フレームの状態。戻して、その人の部屋の処理(HandleState)へ渡す
void GameServer::ReceivePackedState(const ReceivedPacket& in)
{
    PlayerStateWire state{};  // 戻した状態
    bool hostBlock = false;   // ホストの欄が付いていたか
    size_t used = 0;          // 読んだバイト数
    // 形が合わない物と、まだ合言葉の合うパケットが届いていない(部屋に入っていない)接続からの物は捨てる
    // (状態には合言葉が入っていない。ゲームは最初の状態より先に、合言葉入りのプロフィールを必ず届く送り方で送ってくる)
    if (!UnpackStateEntry(in.packet->data + 1, in.size - 1, state, &hostBlock, used) || used != in.size - 1
        || reinterpret_cast<uintptr_t>(in.sender->data) != kPeerVerified || RoomOf(in.sender) == nullptr)
    {
        m_monitor.OnPacket(in.key, PacketKind::Unknown, in.channelID, in.copy, in.size, 0);
        enet_packet_destroy(in.packet);
        return;
    }
    HandleState(in.sender, *RoomOf(in.sender), in.channelID, in.packet, state, hostBlock);
}

// 試合のルール(ホストが試合開始時に1回だけ送る)。合言葉と目印を確かめて、そのまま全員へ中継する
void GameServer::ReceiveMatchRules(const ReceivedPacket& in)
{
    MatchRulesPacket rules{};
    memcpy(&rules, in.packet->data, sizeof(MatchRulesPacket));
    const std::string rulesRoomCode(rules.roomCode, strnlen(rules.roomCode, sizeof(rules.roomCode)));
    Room* room = (rules.magic == MATCH_RULES_MAGIC) ? ResolveRoom(in.sender, rulesRoomCode) : nullptr;  // この合言葉の部屋
    if (room == nullptr)
    {
        RejectPacket(in);
        return;
    }
    GreetVerified(in.sender, *room);
    // 審判も同じ値で判定するよう、サーバーのBalanceConfigに当てはめる。
    // その部屋の値に作り直してから当てはめ、当てはめた後の値を部屋のルールとして覚える(他の部屋には効かない)
    UseRoomContext(*room);
    MatchRules::Apply(rules.values, std::min(rules.valueCount, MATCH_RULES_VALUE_COUNT));
    room->rules.assign(MATCH_RULES_VALUE_COUNT, 0.0f);
    room->rules.resize(static_cast<size_t>(std::max(0, MatchRules::Capture(room->rules.data(), MATCH_RULES_VALUE_COUNT))));
    m_contextRules = room->rules;
    room->referee.OnRulesApplied();  // 制限時間も、まだ時間が動き出す前ならこのルールの値にする
    m_monitor.Log("試合のルールを中継(送信: プレイヤー" + std::to_string(rules.senderId) + "、値" + std::to_string(rules.valueCount) + "個"
        + (m_maxRooms > 1 ? "、部屋「" + room->code + "」" : std::string()) + ")");
    const int n = Broadcast(*room, in.sender, in.channelID, in.packet);
    m_monitor.OnPacket(in.key, PacketKind::Rules, in.channelID, in.copy, in.size, n);
}

// 遅延の計測のping/pong。pingは全員へ配り、pongは宛先(pingを送った人)にだけ届ける
void GameServer::ReceivePing(const ReceivedPacket& in)
{
    PingPacket ping{};
    memcpy(&ping, in.packet->data, sizeof(PingPacket));
    const std::string pingRoomCode(ping.roomCode, strnlen(ping.roomCode, sizeof(ping.roomCode)));
    Room* room = (ping.magic == PING_MAGIC) ? ResolveRoom(in.sender, pingRoomCode) : nullptr;  // この合言葉の部屋
    if (room == nullptr)
    {
        RejectPacket(in);
        return;
    }
    GreetVerified(in.sender, *room);
    if (ping.isPong == 0)
    {
        const int n = Broadcast(*room, in.sender, in.channelID, in.packet);
        m_monitor.OnPacket(in.key, PacketKind::Ping, in.channelID, in.copy, in.size, n);
        return;
    }

    int n = 0;
    const auto target = room->playerPeers.find(ping.targetId);  // (宛先も同じ部屋の人だけ)
    if (target != room->playerPeers.end() && target->second->state == ENET_PEER_STATE_CONNECTED
        && reinterpret_cast<uintptr_t>(target->second->data) == kPeerVerified)
    {
        enet_peer_send(target->second, in.channelID, in.packet);
        m_monitor.OnSentTo(target->second->incomingPeerID, in.size);
        n = 1;
    }
    else
    {
        enet_packet_destroy(in.packet);  // 宛先が見つからない(抜けた等)。誰にも送らないので自分で解放する
    }
    m_monitor.OnPacket(in.key, PacketKind::Pong, in.channelID, in.copy, in.size, n);
}

// 合図の種類を、管理画面で数える時の分け方に直す(PacketKind は数が少ないので、いくつかの合図を同じ枠に入れる)
static PacketKind PacketKindOfEvent(GameEventType type)
{
    switch (type)
    {
    case GameEventType::Fire:      return PacketKind::Fire;
    case GameEventType::ShieldHit: return PacketKind::ShieldHit;
    case GameEventType::HpHit:     return PacketKind::Knock;  // 古い形の命中も、当てた合図として同じ枠に数える
    case GameEventType::Parry:     return PacketKind::Parry;
    case GameEventType::Kill:
    case GameEventType::CounterKill: return PacketKind::Kill;
    case GameEventType::ShieldBreak: return PacketKind::ShieldBreak;
    case GameEventType::Tackle:    return PacketKind::Knock;  // 古いバージョンの突進の合図。当てた合図として Knock の枠に数える(出来事の欄には「突き飛ばした」と出す)
    case GameEventType::Knock:     return PacketKind::Knock;  // 吹っ飛ばし(突進で当てた分は「突き飛ばした」と出す)
    // 爆弾積み木・アイテム・爆発の見た目は、発射と同じく「何かが起きた」合図として Fire の枠に数える
    case GameEventType::BombIgnite:
    case GameEventType::BombMove:
    case GameEventType::ItemSpawn:
    case GameEventType::ItemPickup:
    case GameEventType::BlastFx:   return PacketKind::Fire;
    default:                       return PacketKind::Unknown;
    }
}

// 発射・パリィ・撃破などの合図(起きた時だけ1件ずつ届く)。合言葉と目印を確かめて、送った本人以外のその部屋の全員へ中継する
void GameServer::ReceiveGameEvent(const ReceivedPacket& in)
{
    GameEventPacket gameEvent{};
    memcpy(&gameEvent, in.packet->data, sizeof(GameEventPacket));
    const std::string eventRoomCode(gameEvent.roomCode, strnlen(gameEvent.roomCode, sizeof(gameEvent.roomCode)));
    Room* room = (gameEvent.magic == GAME_EVENT_MAGIC) ? ResolveRoom(in.sender, eventRoomCode) : nullptr;  // この合言葉の部屋
    if (room == nullptr)
    {
        RejectPacket(in);
        return;
    }
    GreetVerified(in.sender, *room);
    UseRoomContext(*room);  // 審判が弾を作る時に、その部屋のルール(弾の速さなど)を使う

    // 審判へ渡す: 発射は弾を作り(弾の通し番号 targetId のある物だけ)、ばね床の着地は周りを吹っ飛ばす(着地の合図は他の人へは中継しない)。
    // 審判が試合中でない時は、審判の側で何もしない
    const auto evType = static_cast<GameEventType>(gameEvent.type);
    if (evType == GameEventType::Fire && gameEvent.targetId >= 0)
    {
        // 他の人の画面でも、撃った人の画面と同じ所から弾を飛ばせるよう、撃った人の片道の遅れ(秒)を書き込んで中継する
        gameEvent.damage = static_cast<float>(in.sender->roundTripTime) / 2000.0f;
        memcpy(in.packet->data, &gameEvent, sizeof(GameEventPacket));
        room->referee.OnFire(gameEvent.senderId, gameEvent.targetId, Pgs::V3(gameEvent.originX, gameEvent.originY, gameEvent.originZ),
            Pgs::V3(gameEvent.dirX, gameEvent.dirY, gameEvent.dirZ), gameEvent.shotKind, m_monitor.Now());
    }
    if (evType == GameEventType::SpringLand)
    {
        room->referee.OnSpringLand(gameEvent.senderId, Pgs::V3(gameEvent.originX, gameEvent.originY, gameEvent.originZ));
        m_monitor.OnPacket(in.key, PacketKind::Unknown, in.channelID, in.copy, in.size, 0);
        enet_packet_destroy(in.packet);
        return;
    }
    const int n = Broadcast(*room, in.sender, in.channelID, in.packet);
    m_monitor.OnPacket(in.key, PacketKindOfEvent(evType), in.channelID, in.copy, in.size, n);
}

// 名前・モデル・接続時刻(プロフィール)。最初と変わった時だけ届く。全員へ中継し、後から入った人にも送れるよう最新の物を覚えておく
void GameServer::ReceiveProfile(const ReceivedPacket& in)
{
    PlayerProfilePacket profile{};
    memcpy(&profile, in.packet->data, sizeof(profile));
    const std::string profileRoomCode(profile.roomCode, strnlen(profile.roomCode, sizeof(profile.roomCode)));
    Room* room = (profile.magic == PLAYER_PROFILE_MAGIC) ? ResolveRoom(in.sender, profileRoomCode) : nullptr;  // この合言葉の部屋
    if (room == nullptr)
    {
        RejectPacket(in);
        return;
    }
    GreetVerified(in.sender, *room);
    room->playerPeers[profile.playerId] = in.sender;
    room->profiles[profile.playerId] = profile;
    room->playerMeta[profile.playerId].connectedAt = profile.connectedAtEpochMs;  // ホスト(その部屋で一番早く接続した人)を決めるのに使う
    const int n = Broadcast(*room, in.sender, in.channelID, in.packet);
    m_monitor.OnPacket(in.key, PacketKind::Profile, in.channelID, in.copy, in.size, n);
}

// 入室した人の情報。PCの番号・家や学校の中のアドレス・回線の種類・ゲームのバージョン。中継はせず、記録にだけ使う
void GameServer::ReceiveClientInfo(const ReceivedPacket& in)
{
    ClientInfoPacket info{};
    memcpy(&info, in.packet->data, sizeof(info));
    const std::string infoRoomCode(info.roomCode, strnlen(info.roomCode, sizeof(info.roomCode)));
    if (info.magic != CLIENT_INFO_MAGIC || ResolveRoom(in.sender, infoRoomCode) == nullptr)
    {
        RejectPacket(in);
        return;
    }
    info.playerUuid[sizeof(info.playerUuid) - 1] = 0;  // 終わりの印を必ず付けておく(外から来た文字なので)
    info.privateIp[sizeof(info.privateIp) - 1] = 0;
    info.gameVersion[sizeof(info.gameVersion) - 1] = 0;
    m_monitor.OnClientInfo(in.key, info);
    enet_packet_destroy(in.packet);
}

// ロビーの「戦績」の頼み。中継はせず、頼んだ人にだけまとめを返す
void GameServer::ReceiveDbStatsRequest(const ReceivedPacket& in)
{
    DbStatsRequestPacket request{};
    memcpy(&request, in.packet->data, sizeof(request));
    const std::string requestRoomCode(request.roomCode, strnlen(request.roomCode, sizeof(request.roomCode)));
    if (request.magic != DB_STATS_REQUEST_MAGIC || ResolveRoom(in.sender, requestRoomCode) == nullptr)
    {
        RejectPacket(in);
        return;
    }
    enet_packet_destroy(in.packet);
    HandleDbStatsRequest(in.sender);
}

// サーバーから届かなかったまとめの知らせ(受け取った側が番号の飛びで見つけて送ってくる)。記録にだけ使い、中継はしない
void GameServer::ReceiveLossReport(const ReceivedPacket& in)
{
    BundleLossReport report{};
    memcpy(&report, in.packet->data, sizeof(report));
    const std::string reportRoomCode(report.roomCode, strnlen(report.roomCode, sizeof(report.roomCode)));
    if (report.magic != BUNDLE_LOSS_MAGIC || ResolveRoom(in.sender, reportRoomCode) == nullptr)
    {
        RejectPacket(in);
        return;
    }
    HandleBundleLossReport(in.sender, report);
    enet_packet_destroy(in.packet);
}

// 毎フレームの状態1人分。審判と試合の進み具合へ渡し、最新の状態として覚える(配るのは FlushStateBundles)。
// 抜ける合図(wantsDisconnect)だけは、すぐその部屋の全員へ中継する
void GameServer::HandleState(ENetPeer* sender, Room& room, uint8_t channelID, ENetPacket* packet, const PlayerStateWire& state, bool hostBlock)
{
    const uint32_t key = sender->incomingPeerID;
    const size_t size = packet->dataLength;
    std::array<uint8_t, sizeof(MatchRulesPacket)> copy{};  // 記録用に、届いたままの中身を写しておく
    memcpy(copy.data(), packet->data, std::min(size, copy.size()));

    GreetVerified(sender, room);
    room.playerPeers[state.playerId] = sender;  // pongを宛先にだけ届けるため、この接続が誰かを覚える
    // 通し番号付きのまとめを受け取れるバージョンなら、その接続の番号と控えを用意する(1回だけ。今は FlushStateBundles が全員の分を作るので、ここが無くても同じに動く)
    if ((state.netCaps & NET_CAP_BUNDLE_SEQ) != 0 && m_bundleTracks.find(sender) == m_bundleTracks.end())
    {
        m_bundleTracks.emplace(sender, BundleTrack{});
    }

    // 審判へ今の状態を渡し、試合の進み具合(試合開始・人数・時間の速さ)を覚える(ホストを決める接続時刻はプロフィールで入れる)
    if (!state.wantsDisconnect)
    {
        Pgs::RefPlayer rp;
        rp.pos = Pgs::V3(state.posX, state.posY, state.posZ);
        rp.rotY = state.rotY;
        rp.team = state.team;
        rp.alive = state.isAlive;
        rp.guarding = state.isGuarding;
        rp.parryWindow = state.isParryWindow;
        rp.practicing = state.isPracticing;
        rp.heldWeapon = state.heldWeapon;
        rp.weaponFlags = state.weaponFlags;
        room.referee.UpdatePlayer(state.playerId, rp, m_monitor.Now());
        // その人が今使っている補間の遅れ(ミリ秒→秒。回線の揺れに合わせて変わる)。審判はこの分も相手を巻き戻す
        if (state.interpDelayMs > 0) room.referee.SetInterpDelay(state.playerId, static_cast<float>(state.interpDelayMs) / 1000.0f);
        PlayerMeta& meta = room.playerMeta[state.playerId];  // (接続時刻はプロフィールで入れる)
        meta.matchHasStarted = state.matchHasStarted;
        meta.matchGun = state.matchGunCount;
        meta.matchShield = state.matchShieldCount;
        // 時間の速さ(確かめ用の倍速。試合の時計と勝敗はサーバーの審判が持つので、残り時間・勝敗は受け取らない)
        meta.timeScale = std::clamp(state.hostTimeScale, kMinHostTimeScale, kMaxHostTimeScale);
    }
    const PacketKind kind = state.wantsDisconnect ? PacketKind::Disconnect : PacketKind::State;
    if (state.wantsDisconnect)
    {
        m_monitor.Log("プレイヤー" + std::to_string(state.playerId) + "が切断の合図を送った");  // ピア自体の解放はDISCONNECTイベント側で行われる
    }

    // 抜ける合図は、必ず届く送り方ですぐ全員へ中継する。packetの所有権はBroadcast()に渡る(自前でdestroyしない)
    if (state.wantsDisconnect)
    {
        room.latestStates.erase(state.playerId);
        const int n = Broadcast(room, sender, channelID, packet);
        m_monitor.OnPacket(key, kind, channelID, copy.data(), size, n, &state);
        return;
    }

    // 毎フレームの状態は、すぐには中継せず「その人の最新の状態」として覚えておき、1/60秒ごとに全員分をまとめて送る(FlushStateBundles)。
    // 記録の「配った人数」は、まとめで届く人数(部屋の人数−1)にしておく
    LatestState& latest = room.latestStates[state.playerId];
    latest.wire = state;
    latest.hostBlock = hostBlock;
    latest.from = sender;
    latest.dirty = true;
    enet_packet_destroy(packet);
    m_monitor.OnPacket(key, kind, channelID, copy.data(), size, std::max(0, static_cast<int>(room.peers.size()) - 1), &state);
}

void GameServer::FlushStateBundles(Room& room)
{
    // 前回から新しく届いた状態だけを集める(誰からも届いていなければ何も送らない)
    std::vector<const LatestState*>& dirty = m_flushDirty;  // (毎回確保し直さないよう、入れ物は使い回す)
    dirty.clear();
    for (const auto& [id, latest] : room.latestStates)
    {
        if (latest.dirty) dirty.push_back(&latest);
    }
    if (dirty.empty()) return;

    // 1人ずつ、その人以外の分を1通にまとめて送る(人数が多ければSTATE_BUNDLE_MAX人ずつに分ける)。
    // 詰めた形で送る(見出し6バイト + 1人27バイト。ホストの欄の付いた人は+11バイト)
    std::vector<uint8_t>& buffer = m_flushBuffer;  // 1通の中身(見出し+状態の並び)
    for (ENetPeer* peer : room.peers)  // その部屋の人へ、その部屋の人の状態だけ送る
    {
        if (peer->state != ENET_PEER_STATE_CONNECTED) continue;
        BundleTrack& track = m_bundleTracks[peer];  // 全員に通し番号を付ける(無ければここで作る。詰めた形を使うバージョンは、どれも届かなかった分を知らせられる)
        size_t i = 0;  // 次に入れる状態
        while (i < dirty.size())
        {
            int count = 0;  // この1通に入れた人数
            const LatestState* picked[STATE_BUNDLE_MAX] = {};  // この1通に入れた状態(届かなかった時のための控えにする)
            buffer.assign(PACKED_BUNDLE_HEADER_SIZE, 0);
            for (; i < dirty.size() && count < STATE_BUNDLE_MAX; i++)
            {
                if (dirty[i]->from == peer) continue;  // 自分の状態は自分へ送らない
                uint8_t entry[PACKED_STATE_MAX_SIZE];  // 1人分を詰めた物
                const size_t n = PackStateEntry(dirty[i]->wire, dirty[i]->hostBlock, entry);
                buffer.insert(buffer.end(), entry, entry + n);
                picked[count++] = dirty[i];
            }
            if (count == 0) break;
            // 番号を付け、届かなかった時に中身を引けるよう控えを残す
            const uint32_t seq = track.nextSeq++;
            PackBundleHeader(buffer.data(), count, seq);
            SentBundle& keep = track.sent[seq % kSentBundleKeep];
            keep.seq = seq;
            keep.sentAt = m_monitor.Now();
            keep.count = count;
            for (int k = 0; k < count; k++) keep.states[static_cast<size_t>(k)] = picked[k]->wire;
            m_monitor.OnBundleSent(peer->incomingPeerID);
            // 毎フレームの状態と同じく、取りこぼしてよい送り方で送る(古い物はENetが捨てる)
            ENetPacket* packet = enet_packet_create(buffer.data(), buffer.size(), 0);
            enet_peer_send(peer, CHANNEL_STATE, packet);
            m_monitor.OnSentTo(peer->incomingPeerID, buffer.size());
            m_measure.bundleBytes += buffer.size();  // 計測の記録で、配った量のうち状態のまとめの分を分けて出す
            m_measure.bundlePackets++;
        }
    }
    for (const LatestState* latest : dirty)
    {
        const_cast<LatestState*>(latest)->dirty = false;
    }
}

GameServer::WireTotals GameServer::ReadWireTotals() const
{
    WireTotals t;
    if (m_enetServer == nullptr) return t;
    t.sent = m_enetServer->totalSentData;
    t.sentPackets = m_enetServer->totalSentPackets;
    t.received = m_enetServer->totalReceivedData;
    t.receivedPackets = m_enetServer->totalReceivedPackets;
    return t;
}

std::string GameServer::DescribeWire(const WireTotals& from, const WireTotals& to, double seconds) const
{
    constexpr double kIpUdpHeader = 28.0;  // IPv4(20バイト)+UDP(8バイト)の見出し。ENetは数えていないので通数から足す
    const double sec = std::max(seconds, 0.001);
    const uint32_t sentPk = to.sentPackets - from.sentPackets;        // 送った通数(差なので、数があふれて0に戻っても正しい)
    const uint32_t recvPk = to.receivedPackets - from.receivedPackets;  // 受け取った通数
    const double sentKB = (static_cast<double>(to.sent - from.sent) + kIpUdpHeader * sentPk) / 1024.0;          // 送った量(見出し込み)
    const double recvKB = (static_cast<double>(to.received - from.received) + kIpUdpHeader * recvPk) / 1024.0;  // 受け取った量(見出し込み)
    char line[256];
    snprintf(line, sizeof(line), "実際のUDP(%s・見出し込み): 送信 %.1fKB/s(%.0f通/s、1通 %.0fバイト) 受信 %.1fKB/s(%.0f通/s、1通 %.0fバイト)",
        m_compress ? "圧縮あり" : "圧縮なし", sentKB / sec, sentPk / sec, sentPk > 0 ? sentKB * 1024.0 / sentPk : 0.0,
        recvKB / sec, recvPk / sec, recvPk > 0 ? recvKB * 1024.0 / recvPk : 0.0);
    return line;
}

void GameServer::LogMatchTraffic(Room& room)
{
    // この試合の間に受け取った・送った量と、受け取った物の種類ごとの内訳(資料用に、1試合でどれだけ通信するかを出す)
    const ServerMonitor::TrafficTotals now = m_monitor.GetTrafficTotals();
    const double seconds = std::max(1.0, m_monitor.Now() - room.matchTrafficStartAt);  // 試合の長さ(秒)
    const double inKB = static_cast<double>(now.inBytes - room.matchTrafficStart.inBytes) / 1024.0;     // 受け取った量
    const double outKB = static_cast<double>(now.outBytes - room.matchTrafficStart.outBytes) / 1024.0;  // 送った量
    const uint64_t outPackets = now.outPackets - room.matchTrafficStart.outPackets;                      // 送った通数
    char line[256];
    snprintf(line, sizeof(line), "試合の通信(%.0f秒): 受信 %.0fKB・送信 %.0fKB(%llu通)、合計 %.0fKB = 1分あたり %.0fKB",
        seconds, inKB, outKB, static_cast<unsigned long long>(outPackets), inKB + outKB, (inKB + outKB) * 60.0 / seconds);
    std::string detail = "試合の通信の内訳(受信):";
    for (size_t k = 0; k < static_cast<size_t>(PacketKind::Count); k++)
    {
        const uint64_t count = now.count[k] - room.matchTrafficStart.count[k];  // この種類の通数
        if (count == 0) continue;
        char part[96];
        snprintf(part, sizeof(part), " %s %llu通 %.1fKB /", PacketKindName(static_cast<PacketKind>(k)),
            static_cast<unsigned long long>(count), static_cast<double>(now.bytes[k] - room.matchTrafficStart.bytes[k]) / 1024.0);
        detail += part;
    }
    m_monitor.Log(line);
    m_monitor.Log(detail);
    m_monitor.Log("試合の" + DescribeWire(room.matchWireStart, ReadWireTotals(), seconds));  // 圧縮後の、実際に出入りした量
}

void GameServer::HandleBundleLossReport(ENetPeer* sender, const BundleLossReport& report)
{
    // 控えに最初の1通が残っていれば、その中身を記録に付ける(古すぎて上書きされていたら人数0で記録する)
    const SentBundle* lost = nullptr;
    const auto trackIt = m_bundleTracks.find(sender);
    if (trackIt != m_bundleTracks.end())
    {
        const SentBundle& keep = trackIt->second.sent[report.firstSeq % kSentBundleKeep];
        if (keep.seq == report.firstSeq) lost = &keep;
    }
    const float delayMs = lost != nullptr ? static_cast<float>((m_monitor.Now() - lost->sentAt) * 1000.0) : 0.0f;
    m_monitor.OnBundleLoss(sender->incomingPeerID, sizeof(BundleLossReport), report.firstSeq, report.lostCount,
        lost != nullptr ? lost->states.data() : nullptr, lost != nullptr ? lost->count : 0, delayMs);
}

void GameServer::HandleWatchHello(ENetPeer* sender, ENetPacket* packet)
{
    WatchHelloPacket hello{};
    memcpy(&hello, packet->data, sizeof(WatchHelloPacket));
    enet_packet_destroy(packet);
    const std::string key(hello.key, strnlen(hello.key, sizeof(hello.key)));  // 送ってきた鍵

    // 鍵の機能を使っていない・目印やバージョンが違う・鍵が違う時は、理由をログに残して切る(鍵の中身は出さない)
    const char* why = nullptr;
    if (m_watchKey.empty()) why = "このサーバーには watch_key.txt が無い";
    else if (hello.magic != WATCH_HELLO_MAGIC) why = "目印が違う";
    else if (hello.version != WATCH_VERSION) why = "バージョンが違う(管理画面とサーバーのバージョンをそろえる)";
    else if (key != m_watchKey) why = "鍵が違う";
    if (why != nullptr)
    {
        m_monitor.Log(std::string("管理画面で見たいという接続を断った(接続番号") + std::to_string(sender->incomingPeerID) + "、" + why + ")");
        enet_peer_disconnect_later(sender, 0);
        return;
    }

    // 見る人として覚える。プレイヤーではないので、接続している人の一覧からは外す
    if (reinterpret_cast<uintptr_t>(sender->data) != kPeerWatcher)
    {
        sender->data = reinterpret_cast<void*>(kPeerWatcher);
        m_pendingSince.erase(sender);  // 鍵が合ったので、待ちの一覧から外す
        Watcher watcher{ sender };
        watcher.dbOnly = (hello.dbOnly == 1);  // 手元のサーバーが、MySQLのまとめだけを取りに来た
        m_watchers.push_back(watcher);
        m_monitor.ForgetPeer(sender->incomingPeerID);
        m_monitor.Log(std::string(watcher.dbOnly ? "手元のサーバーがMySQLのまとめを取りに来た" : "管理画面で見る人がつないだ") + "(接続番号" + std::to_string(sender->incomingPeerID) + "、今" + std::to_string(m_watchers.size()) + "人)");
    }
    SendWatchSnapshots();  // つないですぐ映るよう、待たずに1回送る
}

void GameServer::HandleDbStatsRequest(ENetPeer* sender)
{
    // 連打されても1秒に1回まで(まとめは数KBあるので、送りすぎないように)
    const double now = m_monitor.Now();
    auto it = m_dbStatsAnsweredAt.find(sender);
    if (it != m_dbStatsAnsweredAt.end() && now - it->second < 1.0) return;
    m_dbStatsAnsweredAt[sender] = now;

    // 入室の記録(誰がどのアドレスから入ったか)はゲームには出さないので、抜いて送る
    const std::vector<uint8_t> body = BuildDbStatsPacket(m_monitor.GetDbStats(), false);
    enet_peer_send(sender, CHANNEL_EVENT, enet_packet_create(body.data(), body.size(), ENET_PACKET_FLAG_RELIABLE));
}

void GameServer::SendWatchSnapshots()
{
    for (auto& w : m_watchers)
    {
        if (w.peer->state != ENET_PEER_STATE_CONNECTED) continue;
        if (w.dbOnly)
        {
            // まとめだけの相手には、集計し直された時だけ送る(入室の記録も含める。鍵の合った相手なので)
            const DbStats stats = m_monitor.GetDbStats();
            if (!stats.available || stats.updatedAt == w.dbSentAt) continue;
            const std::vector<uint8_t> body = BuildDbStatsPacket(stats, true);
            enet_peer_send(w.peer, CHANNEL_EVENT, enet_packet_create(body.data(), body.size(), ENET_PACKET_FLAG_RELIABLE));
            w.dbSentAt = stats.updatedAt;
            continue;
        }
        const std::vector<uint8_t> body = m_monitor.BuildWatchSnapshot(w.logCursor, w.recordCursor);  // 今の様子(まだ送っていないログ・記録を含む)
        ENetPacket* packet = enet_packet_create(body.data(), body.size(), ENET_PACKET_FLAG_RELIABLE);
        enet_peer_send(w.peer, CHANNEL_EVENT, packet);
        // (この送信量は、ゲームの通信量のグラフには数えない。見ているだけで数字が変わらないように)
    }
}

void GameServer::SampleEnetStats()
{
    for (size_t i = 0; i < m_enetServer->peerCount; i++)
    {
        const ENetPeer* peer = &m_enetServer->peers[i];
        if (peer->state != ENET_PEER_STATE_CONNECTED)
        {
            continue;
        }
        // packetLossはENET_PEER_PACKET_LOSS_SCALE(65536)が100%の固定小数
        const float loss = static_cast<float>(peer->packetLoss) * 100.0f / static_cast<float>(ENET_PEER_PACKET_LOSS_SCALE);
        m_monitor.UpdateEnetStats(peer->incomingPeerID, peer->roundTripTime, peer->roundTripTimeVariance, loss);
    }
}

// サーバーの周回。1周 = 届くのを待つ → LAN探索・ENetの処理 → 審判 → 状態のまとめ送り → 送り出し →
// 往復時間などを読む(0.25秒ごと)・1秒ごとの処理・見ている人へ様子を送る → 決着した試合の記録。running が false になるまで繰り返す。
// Run のためだけに分けた部品(WaitForTraffic〜RecordFinishedMatches)は、この下に同じ順で並ぶ
void GameServer::Run(const std::atomic<bool>& running)
{
    m_monitor.SetRunning(true);
    // 動いている所を管理画面とログに出す(AzureのLinuxで動いていることを、見る専用の管理画面からも確かめられる)
    const std::string platform = DescribePlatform();
    m_monitor.SetPlatform(platform);
    m_monitor.Log("動いている所: " + platform);
    m_monitor.Log("サーバー起動、待機中...");

    RunClock clock;  // 周回の中の「次にする時刻」と、重さを測るための値
    clock.lastCpu = ProcessCpuSeconds();
    clock.lastLoadAt = m_monitor.Now();

    while (running.load())
    {
        fd_set readSet;
        const int ready = WaitForTraffic(readSet, clock.nextBundleAt);  // 何か届くか、次にまとめて送る時刻まで待つ
        const double workStart = m_monitor.Now();  // ここから周回の終わりまでが「処理」の時間(待ちは含めない)
        if (ready > 0 && m_discoverSock != INVALID_SOCKET && FD_ISSET(m_discoverSock, &readSet))
        {
            AnswerDiscover();  // LAN探索(DISCOVER:合言葉)に答える
        }
        ServiceEnetEvents();   // ENet側に溜まっている、つないだ・切れた・届いたを全部処理する

        const double now = m_monitor.Now();
        TickRoomReferees(now);  // 部屋ごとに審判を進め、出た合図を全員へ送る

        // 新しく届いた状態を、1/60秒ごとにまとめてその部屋の全員へ送る
        if (now >= clock.nextBundleAt)
        {
            for (auto& [code, roomPtr] : m_rooms) FlushStateBundles(*roomPtr);
            clock.nextBundleAt += kBundleInterval;
            if (now - clock.nextBundleAt > 0.1) clock.nextBundleAt = now + kBundleInterval;  // 大きく遅れたら、取り戻そうとまとめて送らない
        }

        // 中継で積んだパケット(enet_peer_send)は、次のenet_host_serviceまで実際には送られない。
        // 次の周回の待ちを挟まないよう、ここで送り出す
        enet_host_flush(m_enetServer);

        // 管理画面に出す値。ENetの値は通信のスレッドでしか読めないので、ここで写して渡す
        if (now >= clock.nextStatsAt)
        {
            SampleEnetStats();
            UpdateRefereeLatencies();
            clock.nextStatsAt = now + 0.25;
        }
        if (now >= clock.nextTickAt)
        {
            OnEverySecond(now, clock);  // 1秒ごと: 片付け・重さ・メモリ・試合中の様子の1行
        }
        // 管理画面で見ている人へ、0.5秒ごとに様子を送る
        if (!m_watchers.empty() && now >= clock.nextWatchAt)
        {
            SendWatchSnapshots();
            clock.nextWatchAt = now + kWatchInterval;
        }

        RecordFinishedMatches();  // 決着した試合があれば、ログに残して記録する係に渡す

        // この周回の処理にかかった時間(待ちを除く)。長い周回があると、その間に届いたパケットの中継が遅れる
        const double workMs = (m_monitor.Now() - workStart) * 1000.0;
        clock.loopMsMax = std::max(clock.loopMsMax, workMs);
        clock.loopMsSum += workMs;  // 平均を出すため(計測の記録)
        clock.loopCount++;
    }

    m_monitor.SetRunning(false);
}

// DISCOVERのソケットとENet(ゲームの通信)のソケットの両方で待ち、どちらかに届いた瞬間に起きる。届いたソケットの数を返す(0なら待ちが明けただけ)。
// 片方のソケットだけで待つと、もう片方にゲームのパケットが届いても待ちが明けるまで気づかず、中継が遅れる
// (前にDISCOVER側だけで待っていた時は、相手との往復がWindowsの待ちの刻み約15.6msの倍数(31/47/62ms)に揃っていた)
int GameServer::WaitForTraffic(fd_set& readSet, double nextBundleAt)
{
    FD_ZERO(&readSet);
    const bool hasDiscover = (m_discoverSock != INVALID_SOCKET);  // LAN探索に答えるか(決まりのポート以外では答えない)
    if (hasDiscover) FD_SET(m_discoverSock, &readSet);
    FD_SET(m_enetServer->socket, &readSet);

    timeval selectTimeout{};
    // 何も届かない時の待ちは、次に状態をまとめて送る時刻まで(最大5ミリ秒。管理画面への値の受け渡しを止めないため)。
    // 5ミリ秒ずつ決まって起きるだけだと、まとめて送るのが最大5ミリ秒遅れるので、送る時刻に合わせて起きる
    const double untilBundle = nextBundleAt - m_monitor.Now();
    selectTimeout.tv_usec = static_cast<long>(std::clamp(untilBundle * 1e6, 0.0, 5000.0));
    // ENetの接続が1つも無く(合言葉をまだ送っていない接続も数える)、見る人もいない時は、50ミリ秒まで寝る。Azureで誰もいないのに通信のスレッドが1秒に約240回起きていて、
    // 1週間で約2時間分のCPUを何もせずに使っていた。つなぎに来たパケットが届けば、その瞬間に起きるので入室は遅れない
    const bool nobody = (m_enetServer->connectedPeers == 0) && m_watchers.empty();  // 接続も見る人も無いか
    if (nobody) selectTimeout.tv_usec = kIdleWaitMicros;

    // 1つ目の引数はLinuxでは「一番大きいソケットの番号+1」が要る(Windowsでは無視される)
    const SOCKET enetSock = static_cast<SOCKET>(m_enetServer->socket);  // ゲームの通信のソケット
    const int maxFd = static_cast<int>(hasDiscover ? std::max<SOCKET>(m_discoverSock, enetSock) : enetSock);
    return select(maxFd + 1, &readSet, nullptr, nullptr, &selectTimeout);
}

// LAN探索に答える。"DISCOVER:合言葉" 形式で、合言葉が一致した時だけ、このサーバーのアドレスを返す
void GameServer::AnswerDiscover()
{
    char buf[BUF_SIZE]{};       // DISCOVER受信バッファ(生UDPのまま)
    sockaddr_in clientAddr{};   // DISCOVER送信元アドレス
    SockLen addrLen = sizeof(clientAddr);
    int received = recvfrom(m_discoverSock, buf, BUF_SIZE - 1, 0, (sockaddr*)&clientAddr, &addrLen);
    if (received <= 0) return;
    buf[received] = '\0';
    const std::string msg(buf);
    const std::string prefix = "DISCOVER:";  // "DISCOVER:合言葉" 形式(合言葉が一致した時だけ応答する)
    if (msg.substr(0, prefix.size()) == prefix && RoomCodeMatches(msg.substr(prefix.size())))
    {
        std::string reply = "DISCOVER_ACK:" + GetLocalIP(clientAddr) + ":" + std::to_string(m_gamePort);  // 応答メッセージ
        sendto(m_discoverSock, reply.c_str(), (int)reply.size(), 0, (sockaddr*)&clientAddr, addrLen);
        m_monitor.OnDiscover(true);
        m_monitor.Log("LAN探索に応答した");
    }
    else
    {
        // 合言葉が違う/形式が違うDISCOVER要求は、存在自体を教えないよう黙って無視する
        m_monitor.OnDiscover(false);
    }
}

// ENet側に溜まっているイベントを、無くなるまで(タイムアウト0)まとめて処理する
void GameServer::ServiceEnetEvents()
{
    ENetEvent event;
    while (enet_host_service(m_enetServer, &event, 0) > 0)
    {
        switch (event.type)
        {
        case ENET_EVENT_TYPE_CONNECT:
            OnPeerConnect(event.peer);
            break;
        case ENET_EVENT_TYPE_DISCONNECT:
            OnPeerDisconnect(event.peer);
            break;
        case ENET_EVENT_TYPE_RECEIVE:
            HandleReceive(event.peer, event.channelID, event.packet);
            break;
        default:
            break;
        }
    }
}

// 新しくつないできた: 合言葉の合うパケットが届くまでは、他の人の情報を配らない
void GameServer::OnPeerConnect(ENetPeer* peer)
{
    char ip[64] = {};
    enet_address_get_host_ip(&peer->address, ip, sizeof(ip));
    const std::string address = std::string(ip) + ":" + std::to_string(peer->address.port);
    peer->data = reinterpret_cast<void*>(kPeerUnverified);  // 合言葉の合うパケットが届くまでは、他の人の情報を配らない
    m_pendingSince[peer] = m_monitor.Now();                 // 合言葉が届くのを待つ(届かなければ kUnverifiedTimeout 秒で切る)
    m_monitor.OnConnect(peer->incomingPeerID, address);
    m_monitor.Log("新しい接続: " + address);
}

// 切れた: 正常な切断・タイムアウトどちらもここに来る(ENet標準のping/timeoutに一任している)。
// 配る相手の一覧から外し、印を消す(同じ枠が次の人に使い回されるので)
void GameServer::OnPeerDisconnect(ENetPeer* peer)
{
    // 管理画面で見ていた人なら、見る人の一覧から外すだけ
    if (reinterpret_cast<uintptr_t>(peer->data) == kPeerWatcher)
    {
        m_watchers.erase(std::remove_if(m_watchers.begin(), m_watchers.end(), [&](const Watcher& w) { return w.peer == peer; }), m_watchers.end());
        peer->data = reinterpret_cast<void*>(kPeerUnverified);
        m_monitor.Log("管理画面で見る人が抜けた(今" + std::to_string(m_watchers.size()) + "人)");
        return;
    }
    m_pendingSince.erase(peer);
    m_bundleTracks.erase(peer);  // 同じ枠を次の人が使うので、番号と控えも消す
    peer->data = reinterpret_cast<void*>(kPeerUnverified);
    m_monitor.OnDisconnect(peer->incomingPeerID);
    LeaveRoom(peer);  // 入っていた部屋から外す(審判・プロフィール・状態からも外す)
    m_dbStatsAnsweredAt.erase(peer);     // 同じ接続口は次の人に使い回されるので、戦績に答えた時刻も忘れる
    m_roomListAnsweredAt.erase(peer);    // 「部屋をさがす」に答えた時刻も忘れる
    m_monitor.Log("接続が切れた(接続番号" + std::to_string(peer->incomingPeerID) + ")");
}

// 部屋ごとに審判を進める。その部屋のルール・マップに作り直してから、試合の始まり・終わりを見て切り替え、
// 1/60秒ずつ判定し、出た合図をその部屋の全員へ送る
void GameServer::TickRoomReferees(double now)
{
    for (auto& [code, roomPtr] : m_rooms)
    {
        Room& room = *roomPtr;
        if (room.peers.empty() && !room.refereeMatch) continue;  // 誰もいない部屋は進めない
        UseRoomContext(room);
        UpdateRefereeMatchState(room);
        room.referee.Tick(now);
        FlushRefereeEvents(room);
    }
}

// 審判の巻き戻し・先送りに使う、各プレイヤーとの片道の遅れ(秒。ENetが測った往復時間(ミリ秒)の半分)を審判へ渡す(0.25秒ごと)
void GameServer::UpdateRefereeLatencies()
{
    for (auto& [code, roomPtr] : m_rooms)
    {
        for (const auto& [id, peer] : roomPtr->playerPeers)
        {
            if (peer->state == ENET_PEER_STATE_CONNECTED) roomPtr->referee.SetOneWayLatency(id, static_cast<float>(peer->roundTripTime) / 2000.0f);
        }
    }
}

// 1秒ごと: 合言葉を送ってこない接続・空の部屋の片付け、サーバーの重さとメモリ、試合中の部屋の様子の1行(10秒ごと)
void GameServer::OnEverySecond(double now, RunClock& clock)
{
    m_monitor.Tick();
    DropStalePending(now);  // 合言葉を送ってこないまま待ちすぎた接続を切る
    CleanupEmptyRooms(now);  // しばらく空の部屋を片付ける
    // サーバーの重さ: 前回から使ったCPUの時間 ÷ 経った時間 = 使用率(1コア分を100%とする)
    const double cpuNow = ProcessCpuSeconds();
    const double wall = std::max(now - clock.lastLoadAt, 0.001);
    const float cpuPercent = static_cast<float>((cpuNow - clock.lastCpu) / wall * 100.0);  // 直近1秒のCPU使用率
    m_monitor.SetLoad(cpuPercent, static_cast<float>(clock.loopMsMax));
    // メモリ。管理画面の「メモリ」と、下の10秒ごとの1行に出す
    const ProcessMemory mem = ReadProcessMemory();
    m_monitor.SetMemory(mem.usedBytes, mem.peakBytes, mem.privateBytes, mem.machineTotal, mem.machineAvail);
    if (m_measure.file != nullptr) WriteMeasureRow(now, clock, cpuPercent, mem.usedBytes, mem.privateBytes);  // --measure-csv の時だけ
    // 試合中は10秒ごとに様子を1行ログへ。画面の無いLinuxではログ(journal)しか見る物が無く、
    // 出来事が無いと決着まで何も流れず、止まっているように見えるため
    // (部屋ごとに1行。受信・送信・CPU・ロス・メモリはサーバー全体の値。実際のUDPの量もサーバー全体で1行)
    bool anyMatch = false;      // 試合中の部屋があるか
    bool wroteStatus = false;   // この1秒で様子を書いたか
    for (auto& [code, roomPtr] : m_rooms)
    {
        Room& room = *roomPtr;
        anyMatch = anyMatch || room.refereeMatch;
        room.secondsSinceStatus = room.refereeMatch ? room.secondsSinceStatus + 1 : 0;
        if (room.refereeMatch && room.secondsSinceStatus >= 10 && room.referee.Result() == 0)
        {
            room.secondsSinceStatus = 0;
            wroteStatus = true;
            LogRoomStatus(room, cpuPercent, clock.statusLoss);
        }
    }
    if (!anyMatch) m_statusWireStart = ReadWireTotals();  // 試合の外では、10秒の始まりを今に合わせ続ける
    if (wroteStatus)
    {
        // この10秒に実際に出入りした量(圧縮の効き目を見る。サーバー全体)
        const WireTotals wireNow = ReadWireTotals();
        m_monitor.Log(DescribeWire(m_statusWireStart, wireNow, 10.0));
        m_statusWireStart = wireNow;
    }
    clock.lastCpu = cpuNow;
    clock.lastLoadAt = now;
    clock.loopMsMax = 0.0;
    clock.loopMsSum = 0.0;
    clock.loopCount = 0;
    clock.nextTickAt = now + 1.0;
}

// 試合中の部屋の様子を1行ログへ: 残り時間・制圧・人数・受信/送信・CPU・この10秒のロス・メモリ。
// statusLoss は前に様子を出した時の通数(この10秒のロス率を出すため。ここで今の値に進める)
void GameServer::LogRoomStatus(Room& room, float cpuPercent, ServerMonitor::LossTotals& statusLoss)
{
    const ServerSummary sum = m_monitor.GetSummary();
    const int remain = std::max(0, static_cast<int>(room.referee.TimeRemaining()));  // 残りの秒
    // この10秒で届かなかった通数と割合(向きごとに通し番号の飛びで数える。サーバー全体の値)
    const ServerMonitor::LossTotals now10 = m_monitor.GetLossTotals();
    const uint64_t upLost = now10.upLost - statusLoss.upLost;                          // サーバーへ届かなかった通数
    const uint64_t upAll = upLost + now10.upReceived - statusLoss.upReceived;          // サーバーへ送られた通数
    const uint64_t downLost = now10.downLost - statusLoss.downLost;                    // サーバーから届かなかった通数
    const uint64_t downAll = now10.downSent - statusLoss.downSent;                     // サーバーから送った通数
    auto percent = [](uint64_t part, uint64_t all) { return all > 0 ? 100.0 * static_cast<double>(part) / static_cast<double>(all) : 0.0; };
    statusLoss = now10;
    char line[512];
    constexpr double kMB = 1024.0 * 1024.0;  // バイト→MB
    snprintf(line, sizeof(line), "%s試合中: 残り %d:%02d / 制圧 %.0f%% / %d対%d / 受信 %.1fKB/s 送信 %.1fKB/s / CPU %.0f%% / ロス サーバーへ %llu通(%.1f%%) サーバーから %llu通(%.1f%%) / メモリ %.1fMB(最大 %.1fMB)",
        (m_maxRooms > 1 ? ("[" + room.code + "] ").c_str() : ""),
        remain / 60, remain % 60, room.referee.CaptureProgress(), room.matchStartGun, room.matchStartShield,
        sum.inBytesPerSec / 1024.0f, sum.outBytesPerSec / 1024.0f, cpuPercent,
        static_cast<unsigned long long>(upLost), percent(upLost, upAll),
        static_cast<unsigned long long>(downLost), percent(downLost, downAll),
        sum.memUsed / kMB, sum.memPeak / kMB);
    m_monitor.Log(line);
}

// 決着した試合があれば、ログに1行残し、MySQLへ書く係に渡す(書くのは専用のスレッドなので、ここは待たない)
void GameServer::RecordFinishedMatches()
{
    MatchResult finished;
    while (m_monitor.TakeFinishedMatch(finished))
    {
        // 決着をログに1行で残す(Bot対戦で、どちらの陣営が何回勝ったかを数えて釣り合いを見るため)
        m_monitor.Log(std::string("決着: ") + (finished.winner == 0 ? "銃の陣営" : "盾の陣営") + "の勝ち(" + (finished.endReason == "capture" ? "拠点制圧" : "時間切れ")
            + "、" + std::to_string(finished.durationSec) + "秒、" + std::to_string(finished.gunCount) + "対" + std::to_string(finished.shieldCount) + ")");
        // 全員がデモのBot(名前が「デモ」で始まる)の試合は、動作の確認なので本物の戦績に混ぜない(Azureのサーバーで試す時)
        const bool allBots = !finished.players.empty() && std::all_of(finished.players.begin(), finished.players.end(),
            [](const MatchPlayerResult& p) { return p.name.rfind("デモ", 0) == 0; });
        if (allBots)
        {
            m_monitor.Log("Botだけの試合なので、試合結果は記録しない");
            continue;
        }
        // VMのMySQLに残す(MySQLの部品無しで作ったWindows 用のサーバーでは何もしない)
        m_db.OnMatch(finished);
    }
}

void GameServer::GreetVerified(ENetPeer* peer, Room& room)
{
    const bool first = (reinterpret_cast<uintptr_t>(peer->data) != kPeerVerified);
    MarkVerified(peer, room);
    // 初めて合言葉が合った人には、先に居る人たちの名前・モデル・接続時刻をまとめて送る。
    // プロフィールは最初と変わった時だけ届くので、後から入った人はこれが無いと先に居る人の名前が分からない
    if (first)
    {
        for (const auto& [id, profile] : room.profiles)  // (同じ部屋の人だけ)
        {
            auto owner = room.playerPeers.find(id);
            if (owner == room.playerPeers.end() || owner->second == peer) continue;
            ENetPacket* packet = enet_packet_create(&profile, sizeof(profile), ENET_PACKET_FLAG_RELIABLE);
            enet_peer_send(peer, CHANNEL_EVENT, packet);
            m_monitor.OnSentTo(peer->incomingPeerID, sizeof(profile));
        }
    }
    if (!first || !m_refereeEnabled) return;  // 審判をしない設定なら知らせない(クライアントは前の方式で判定する)
    // 合言葉が合った最初の1回だけ、「このサーバーは試合中の判定(審判)をする」と知らせる。
    // 知らせを受けたクライアントは、試合中は自分では判定せず、サーバーの合図を待つ
    ServerNoticePacket notice{};
    notice.magic = SERVER_NOTICE_MAGIC;
    notice.type = static_cast<int>(ServerNoticeType::RefereeEnabled);
    ENetPacket* packet = enet_packet_create(&notice, sizeof(notice), ENET_PACKET_FLAG_RELIABLE);
    enet_peer_send(peer, CHANNEL_EVENT, packet);
    m_monitor.OnSentTo(peer->incomingPeerID, sizeof(notice));
    // 試合の途中に入ってきた人は、試合開始の合図を受け取っていないので、その人にだけ送る。
    // 「審判をする」の知らせより後に送る(同じ順番で届くので、受け取った時にはサーバーが試合を決めると分かっている)
    if (room.refereeMatch) SendMatchStart(room, peer);
}

void GameServer::UpdateRefereeMatchState(Room& room)
{
    // ホスト(その部屋で一番早く接続した人)が試合開始を押していれば試合中。
    // 同じ時刻ならIDの小さい人をホストにする(ゲームの LobbyHostId・管理画面と同じ決め方)。
    // デモ起動は起動番号を時刻の代わりにし、番号0と1はどちらも1になる。playerMeta は並びの決まらない unordered_map なので、
    // 同じ時刻の時の決め方が無いと、ゲームとサーバーで別の人をホストと思い、ホストの「試合開始」が無視されることがあった
    const PlayerMeta* host = nullptr;
    int hostId = 0;
    for (const auto& [id, meta] : room.playerMeta)
    {
        if (host == nullptr || meta.connectedAt < host->connectedAt || (meta.connectedAt == host->connectedAt && id < hostId))
        {
            host = &meta;
            hostId = id;
        }
    }
    // (練習中に開始を押した時も、サーバーの合図を待って試合へ入るので、ホストが練習中かどうかは見ない)
    const bool inMatch = m_refereeEnabled && (host != nullptr) && host->matchHasStarted;  // 審判をしない設定なら、ずっと試合外の扱い
    // 試合の時計はサーバーが持つ。ホストからは確かめ用の時間の速さだけを使う
    room.referee.SetTimeScale(inMatch ? host->timeScale : 1.0f);
    if (inMatch == room.refereeMatch) return;
    room.refereeMatch = inMatch;
    const std::string where = (m_maxRooms > 1) ? "部屋「" + room.code + "」の" : "";  // ログの頭(部屋が複数ある時だけ)
    if (inMatch)
    {
        // 試合開始の合図を、ホストも含めたその部屋の全員へ送る(全員がこれを受け取ってから試合へ入る。人数は1以上にする)
        room.matchStartGun = std::max(host->matchGun, 1);
        room.matchStartShield = std::max(host->matchShield, 1);
        SendMatchStart(room, nullptr);
        // ゲームと同じく、試合開始時の人数からマップの大きさと人数補正を決める(この部屋の値として覚える)
        const int total = host->matchGun + host->matchShield;
        room.mapSize = MapData::SizeForPlayerCount(total);
        room.baseRadiusPlayers = total;
        room.scaleGun = host->matchGun;
        room.scaleShield = host->matchShield;
        UseRoomContext(room);  // (同じ部屋なので作り直されない。下で直接当てはめる)
        MapData::SetSize(room.mapSize);
        MapData::SetBaseRadiusPlayers(total);
        TeamScaling::Apply(host->matchGun, host->matchShield);
        m_monitor.Log(where + "審判を開始(試合の人数 " + std::to_string(host->matchGun) + "対" + std::to_string(host->matchShield)
            + "、マップ " + MapData::Size(MapData::CurrentSize()).label + ")");
        // 試合ごとの通信量を出すため、始まった時の合計を覚えておく
        room.matchTrafficStart = m_monitor.GetTrafficTotals();
        room.matchWireStart = ReadWireTotals();
        room.matchTrafficStartAt = m_monitor.Now();
    }
    else
    {
        LogMatchTraffic(room);
        const auto& s = room.referee.GetStats();
        m_monitor.Log(where + "審判を終了(弾" + std::to_string(s.bullets) + " 命中" + std::to_string(s.hits) + " ブロック" + std::to_string(s.blocks)
            + " パリィ" + std::to_string(s.parries) + " 守る側を待った" + std::to_string(s.waitedHits) + " 吹っ飛ばし" + std::to_string(s.knocks)
            // 拠点の様子。どちらの陣営がどれだけ拠点を押さえていたか(釣り合いを調べるため)
            + " / 拠点: 銃の陣営だけ" + std::to_string(static_cast<int>(s.zoneGunOnly)) + "秒 盾の陣営だけ" + std::to_string(static_cast<int>(s.zoneShieldOnly))
            + "秒 両方" + std::to_string(static_cast<int>(s.zoneBoth)) + "秒 誰も" + std::to_string(static_cast<int>(s.zoneEmpty)) + "秒"
            + " / 盾の陣営の居場所(人×秒): 倒されて" + std::to_string(static_cast<int>(s.shieldDown)) + " 拠点の中" + std::to_string(static_cast<int>(s.shieldIn))
            + " 近く" + std::to_string(static_cast<int>(s.shieldNear)) + " 遠く" + std::to_string(static_cast<int>(s.shieldFar)) + ")");
    }
    room.referee.SetActive(inMatch);
}

void GameServer::SendMatchStart(Room& room, ENetPeer* only)
{
    GameEventPacket ev{};
    snprintf(ev.roomCode, sizeof(ev.roomCode), "%s", room.code.c_str());
    ev.magic = GAME_EVENT_MAGIC;
    ev.senderId = -1;  // サーバー
    ev.type = static_cast<int>(GameEventType::MatchStart);
    ev.targetId = room.matchStartGun;      // 銃の陣営の人数(マップの大きさ・人数補正をこの数で決める)
    ev.shotKind = room.matchStartShield;   // 盾の陣営の人数
    ev.damage = (only != nullptr) ? 1.0f : 0.0f;  // 1=試合の途中で入ってきた人(その人は、この試合を観戦で見る)
    ENetPacket* packet = enet_packet_create(&ev, sizeof(ev), ENET_PACKET_FLAG_RELIABLE);
    if (only != nullptr)
    {
        // 試合の途中で入ってきた人には、その人にだけ送る(試合へ引き込む)
        enet_peer_send(only, CHANNEL_EVENT, packet);
        m_monitor.OnSentTo(only->incomingPeerID, sizeof(ev));
        return;
    }
    const int n = Broadcast(room, nullptr, CHANNEL_EVENT, packet);
    m_monitor.Log(std::string(m_maxRooms > 1 ? "部屋「" + room.code + "」の" : "") + "試合開始の合図を全員へ送った(" + std::to_string(n) + "人、"
        + std::to_string(room.matchStartGun) + "対" + std::to_string(room.matchStartShield) + ")");
}

void GameServer::FlushRefereeEvents(Room& room)
{
    for (const auto& e : room.referee.TakeEvents())
    {
        GameEventPacket ev{};
        snprintf(ev.roomCode, sizeof(ev.roomCode), "%s", room.code.c_str());
        ev.magic = GAME_EVENT_MAGIC;
        ev.senderId = e.senderId;
        ev.type = e.type;
        ev.targetId = e.targetId;
        ev.damage = e.damage;
        ev.originX = e.origin.x; ev.originY = e.origin.y; ev.originZ = e.origin.z;
        ev.dirX = e.dir.x; ev.dirY = e.dir.y; ev.dirZ = e.dir.z;
        ev.shotKind = e.shotKind;
        // 審判の合図は、撃った本人も含めて全員へ送る(本人の画面にも結果を出すため)
        ENetPacket* packet = enet_packet_create(&ev, sizeof(ev), ENET_PACKET_FLAG_RELIABLE);
        const int n = Broadcast(room, nullptr, CHANNEL_EVENT, packet);
        // パリィ・吹っ飛ばしは管理画面の記録にも残す(出来事の欄に出るのは、パリィと突進での吹っ飛ばし)。
        // 送ったのは審判なので、接続番号はどの接続でもない UINT32_MAX にする
        if (e.type == Pgs::Referee::EvParry || e.type == Pgs::Referee::EvKnock)
        {
            m_monitor.OnPacket(UINT32_MAX, e.type == Pgs::Referee::EvParry ? PacketKind::Parry : PacketKind::Knock, CHANNEL_EVENT,
                reinterpret_cast<const uint8_t*>(&ev), sizeof(ev), n);
        }
    }
}

void GameServer::Dispose()
{
    if (m_enetServer != nullptr)
    {
        enet_host_destroy(m_enetServer);
        m_enetServer = nullptr;
    }
    enet_deinitialize();

    if (m_discoverSock != INVALID_SOCKET)
    {
        closesocket(m_discoverSock);
        m_discoverSock = INVALID_SOCKET;
    }
    NetCleanup();
    if (m_measure.file != nullptr)
    {
        fclose(m_measure.file);
        m_measure.file = nullptr;
    }
}

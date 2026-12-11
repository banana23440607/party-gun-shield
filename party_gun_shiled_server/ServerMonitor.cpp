// 管理画面の情報を集める係(ServerMonitor)の中身: 受け取ったパケットから様子・出来事・成績を拾う所、記録の輪、
// 1秒ごとの計算、離れた所から見る用のまとめの書き方と読み方、MySQLへの入室の記録の頼み方
#include "ServerMonitor.h"
#include "PlayerDb.h"  // 入室者の記録
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace
{
    // 戻らない時計の今の値(秒。起点は決まっていないので、差にして使う)
    double SteadySeconds()
    {
        using namespace std::chrono;
        return duration<double>(steady_clock::now().time_since_epoch()).count();
    }

    constexpr size_t kMaxLogLines = 500;  // ログ欄に残す行数
    constexpr size_t kMaxFeed = 80;  // 出来事の欄に残す件数
}

const PeerStats* FindHostPeer(const std::vector<PeerStats>& peers, const std::string* room)
{
    const PeerStats* host = nullptr;
    for (const auto& p : peers)
    {
        if (!p.hasState || p.connectedAtEpochMs == 0) continue;  // 接続時刻(プロフィール)がまだ届いていない人はホストの候補にしない
        if (room != nullptr && p.room != *room) continue;          // 別の部屋の人は選ばない
        if (host == nullptr || p.connectedAtEpochMs < host->connectedAtEpochMs
            || (p.connectedAtEpochMs == host->connectedAtEpochMs && p.playerId < host->playerId))
        {
            host = &p;
        }
    }
    return host;
}

const char* PacketKindName(PacketKind kind)
{
    switch (kind)
    {
    case PacketKind::State:      return "状態";
    case PacketKind::Fire:       return "発射";
    case PacketKind::ShieldHit:  return "盾の命中";
    case PacketKind::Knock:      return "吹っ飛ばし";
    case PacketKind::Parry:      return "パリィ";
    case PacketKind::Kill:       return "撃破";
    case PacketKind::ShieldBreak: return "盾破壊";
    case PacketKind::Rules:      return "試合のルール";
    case PacketKind::Disconnect: return "切断";
    case PacketKind::Ping:       return "ping";
    case PacketKind::Pong:       return "pong";
    case PacketKind::Profile:    return "プロフィール";
    case PacketKind::Rejected:   return "拒否";
    case PacketKind::Unknown:    return "不明";
    case PacketKind::Lost:       return "ロス(サーバーへ)";
    case PacketKind::LostDown:   return "ロス(サーバーから)";
    default:                  return "?";
    }
}

ServerMonitor::ServerMonitor()
    : m_startTick(SteadySeconds())
{
    m_records.resize(kMaxRecords);
}

double ServerMonitor::Now() const
{
    return SteadySeconds() - m_startTick + m_timeOffset.load();
}

PeerStats* ServerMonitor::FindPeer(uint32_t peerKey)
{
    for (auto& p : m_peers)
    {
        if (p.key == peerKey) return &p;
    }
    return nullptr;
}

void ServerMonitor::PushFeed(FeedEntry entry)
{
    entry.time = Now();
    m_feed.push_back(std::move(entry));
    while (m_feed.size() > kMaxFeed)
    {
        m_feed.pop_front();
    }
}

void ServerMonitor::AnnounceJoinIfReady(PeerStats& peer)
{
    TryDbJoin(peer);  // MySQLへの入室の記録(出来事の欄とは別に、名前と入室した人の情報がそろった時)
    // 名前(プロフィール)と陣営(状態)の両方が分かった最初の1回だけ、出来事の欄に入室を出す。
    // 名前と状態は別々のパケットで届くので、どちらが先に届いてもよいようにする
    if (peer.joinAnnounced || !peer.hasState || peer.nickname.empty())
    {
        return;
    }
    peer.joinAnnounced = true;
    FeedEntry e;
    e.type = FeedEntry::Type::Join;
    e.actor = peer.nickname;
    e.actorTeam = peer.team;
    PushFeed(std::move(e));
}

void ServerMonitor::LookupPlayer(int playerId, std::string& name, int& team) const
{
    // つながっている人なら今の名前と陣営、抜けた人なら覚えている名前だけ
    for (const auto& p : m_peers)
    {
        if (p.hasState && p.playerId == playerId)
        {
            name = p.nickname;
            team = p.team;
            return;
        }
    }
    auto it = m_knownNames.find(playerId);
    name = (it != m_knownNames.end()) ? it->second : ("ID " + std::to_string(playerId));
    team = 2;
}

void ServerMonitor::Log(const std::string& text)
{
    // 先頭に「起動からの時刻」を付けて、ログ欄に1行足す
    const double t = Now();
    char stamp[32];
    snprintf(stamp, sizeof(stamp), "[%02d:%02d:%02d] ",
        static_cast<int>(t) / 3600, (static_cast<int>(t) / 60) % 60, static_cast<int>(t) % 60);

    if (m_echoToStdout)
    {
        printf("%s%s\n", stamp, text.c_str());
        fflush(stdout);
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    m_logLines.push_back(stamp + text);
    m_logTotal++;
    while (m_logLines.size() > kMaxLogLines)
    {
        m_logLines.pop_front();
    }
}

void ServerMonitor::SetServerInfo(const std::string& roomCode, const std::string& connectCode, const std::string& publicIp)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_summary.roomCode = roomCode;
    m_summary.connectCode = connectCode;
    m_summary.publicIp = publicIp;
}

void ServerMonitor::SetRunning(bool running)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_summary.running = running;
}

void ServerMonitor::OnConnect(uint32_t peerKey, const std::string& address)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // 同じ番号の接続が残っていれば(前の人が抜けた枠の使い回し)、作り直す
    m_peers.erase(std::remove_if(m_peers.begin(), m_peers.end(), [&](const PeerStats& p) { return p.key == peerKey; }), m_peers.end());
    PeerStats p;
    p.key = peerKey;
    p.address = address;
    p.connectedAt = Now();
    m_peers.push_back(p);
}

void ServerMonitor::OnDisconnect(uint32_t peerKey)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // MySQLへ退室を書くよう頼む(いた間のpingの平均も。測れていなければ -1)
    if (const PeerStats* peer = FindPeer(peerKey); peer != nullptr && peer->dbJoined && m_db != nullptr)
    {
        m_db->OnLeave(peer->dbSessionKey, peer->pingCount > 0 ? static_cast<int>(peer->pingSum / peer->pingCount) : -1);
    }
    // 名前が分かっている人なら、出来事の欄に退室を出す
    if (const PeerStats* peer = FindPeer(peerKey); peer != nullptr && peer->hasState && !peer->nickname.empty())
    {
        FeedEntry e;
        e.type = FeedEntry::Type::Leave;
        e.actor = peer->nickname;
        e.actorTeam = peer->team;
        PushFeed(std::move(e));
    }
    m_peers.erase(std::remove_if(m_peers.begin(), m_peers.end(), [&](const PeerStats& p) { return p.key == peerKey; }), m_peers.end());
}

void ServerMonitor::OnPacket(uint32_t peerKey, PacketKind kind, uint8_t channel, const uint8_t* data, size_t size, int recipients, const PlayerStateWire* decoded)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_totalIn += size;
    m_traffic.inBytes += size;
    m_traffic.count[static_cast<size_t>(kind)]++;
    m_traffic.bytes[static_cast<size_t>(kind)] += size;
    if (kind == PacketKind::Rejected)
    {
        m_summary.rejectedTotal++;
    }

    PeerStats* peer = FindPeer(peerKey);
    if (peer != nullptr)
    {
        const size_t k = static_cast<size_t>(kind);
        peer->count[k]++;
        peer->bytes[k] += size;

        // プロフィールからは、名前と、ホストの判定に使う接続時刻が分かる(毎フレームの状態には乗っていない)
        if (kind == PacketKind::Profile && size == sizeof(PlayerProfilePacket))
        {
            NoteProfile(*peer, data);
        }

        // 状態からは、陣営・試合の進み具合・回線の様子などが分かる
        if (kind == PacketKind::State && (decoded != nullptr || size == sizeof(PlayerStateWire)))
        {
            PlayerStateWire s{};
            if (decoded != nullptr) s = *decoded;  // 詰めた形から戻した物
            else memcpy(&s, data, sizeof(s));
            NoteState(*peer, peerKey, channel, s);
        }
    }

    // 突進で当てた吹っ飛ばし(Knock の枠に数えた吹っ飛ばし・古いバージョンの Tackle)は、出来事の欄に「突き飛ばした」と出す
    if (kind == PacketKind::Knock && size == sizeof(GameEventPacket))
    {
        NoteTackleFeed(data);
    }

    // 撃破・盾破壊・パリィは、出来事の欄に出し、試合の途中なら成績に数える
    if ((kind == PacketKind::Kill || kind == PacketKind::ShieldBreak || kind == PacketKind::Parry) && size == sizeof(GameEventPacket))
    {
        NoteCombatEvent(data);
    }

    RecordPacket(peer, peerKey, kind, channel, data, size, recipients, decoded);  // パケットの記録の欄に残す
}

// プロフィールから、名前・プレイヤーID・接続時刻を覚える(ロック中に呼ぶ)
void ServerMonitor::NoteProfile(PeerStats& peer, const uint8_t* data)
{
    PlayerProfilePacket p{};
    memcpy(&p, data, sizeof(p));
    peer.playerId = p.playerId;
    peer.nickname.assign(p.nickname, strnlen(p.nickname, sizeof(p.nickname)));
    peer.connectedAtEpochMs = p.connectedAtEpochMs;
    if (!peer.nickname.empty())
    {
        m_knownNames[p.playerId] = peer.nickname;
    }
    AnnounceJoinIfReady(peer);
}

// 毎フレームの状態から、その人の様子を覚え、試合の始まり・決着を見つけて、成績の表に載せる(ロック中に呼ぶ)
void ServerMonitor::NoteState(PeerStats& peer, uint32_t peerKey, uint8_t channel, const PlayerStateWire& s)
{
    DetectLostStates(peer, peerKey, channel, s);  // 通し番号が飛んでいたら、届かなかった分を記録する
    const int prevResult = peer.hostMatchResult;                       // 前の状態の勝敗(試合の区切りを見つける)
    peer.hasState = true;
    peer.playerId = s.playerId;
    peer.team = s.team;
    peer.practicing = s.isPracticing;
    peer.interpDelayMs = s.interpDelayMs;
    peer.netCause = s.netCause;
    peer.wifiSignal = s.wifiSignal;
    peer.hostMatchResult = s.hostMatchResult;
    peer.reportedPingMs = s.pingToServerMs;
    if (s.pingToServerMs > 0) { peer.pingSum += s.pingToServerMs; peer.pingCount++; }  // いた間のpingの平均を出す
    peer.hp = s.knockPct;  // ふっとび%(前はHPだったので、入れ物の名前は hp のまま)
    peer.isAlive = s.isAlive;
    peer.isReady = s.isReadyForMatch;
    peer.hostCaptureProgress = s.hostCaptureProgress;
    peer.hostMatchTimeRemaining = s.hostMatchTimeRemaining;
    // 試合に入った時は、見た%の一番大きい値を測り直す
    if (prevResult < 0 && s.hostMatchResult >= 0) peer.maxHpSeen = s.knockPct;
    peer.maxHpSeen = std::max(peer.maxHpSeen, s.knockPct);
    AnnounceJoinIfReady(peer);
    // 試合の始まりと決着は、ホスト(その部屋の)が送ってくる試合の状態の変わり目で分かる
    RoomTally& rt = m_roomTallies[peer.room];  // その人の部屋の試合の集計(無ければ作る)
    if (&peer == FindHostPeer(m_peers, &peer.room) && prevResult != s.hostMatchResult)
    {
        OnHostResultChanged(peer, rt, prevResult, s);
    }

    // 試合に出ている人(練習に抜けていない銃の陣営・盾の陣営)は、撃破などが無くても成績の表に載せる
    if (rt.active && !s.isPracticing && (s.team == 0 || s.team == 1))
    {
        MatchPlayerResult& row = TallyFor(rt, s.playerId);
        row.team = s.team;
        if (!peer.nickname.empty()) row.name = peer.nickname;
        if (!peer.playerUuid.empty()) row.playerUuid = peer.playerUuid;  // PCに保存した番号
        row.maxPct = std::max(row.maxPct, static_cast<int>(s.knockPct));     // 一番溜まったふっとび%
    }
}

// ホストの勝敗が変わった所: 出来事の欄に試合の始まり・決着を出し、成績の集計を始める・締める(ロック中に呼ぶ)
void ServerMonitor::OnHostResultChanged(const PeerStats& host, RoomTally& rt, int prevResult, const PlayerStateWire& s)
{
    const bool started = prevResult < 0 && s.hostMatchResult == 0;                                       // ロビー → 試合
    const bool decided = prevResult == 0 && (s.hostMatchResult == 1 || s.hostMatchResult == 2);           // 試合 → 決着
    if (started)
    {
        FeedEntry e;
        e.type = FeedEntry::Type::MatchStart;
        PushFeed(std::move(e));
    }
    else if (decided)
    {
        FeedEntry e;
        e.type = FeedEntry::Type::MatchEnd;
        e.actorTeam = s.hostMatchResult == 1 ? 0 : 1;
        PushFeed(std::move(e));
    }

    // 成績の集計も同じ変わり目で始めて、決着で締める
    if (started)
    {
        rt.active = true;
        rt.tally.clear();
        rt.startRemaining = s.hostMatchTimeRemaining;
    }
    else if (rt.active && decided)
    {
        rt.active = false;
        FinishMatchTally(host, rt, s);
    }
    else if (rt.active && s.hostMatchResult < 0)
    {
        rt.active = false;  // 決着の前にロビーへ戻った試合は残さない
    }
}

// 決着した試合の集計を締めて、記録する係へ渡す列に積む(ロック中に呼ぶ)
void ServerMonitor::FinishMatchTally(const PeerStats& host, const RoomTally& rt, const PlayerStateWire& s)
{
    MatchResult result;
    result.roomCode = host.room.empty() ? m_summary.roomCode : host.room;
    result.winner = s.hostMatchResult == 1 ? 0 : 1;
    // ゲージが満タンなら拠点制圧、そうでなければ時間切れ(盾の陣営の守り切り)
    result.endReason = s.hostCaptureProgress >= 100.0f ? "capture" : "timeout";
    result.durationSec = std::max(0, static_cast<int>(rt.startRemaining - s.hostMatchTimeRemaining + 0.5f));
    for (const auto& [id, player] : rt.tally)
    {
        if (player.team != 0 && player.team != 1) continue;  // 観戦の人は残さない
        result.players.push_back(player);
        (player.team == 0 ? result.gunCount : result.shieldCount)++;
    }
    if (!result.players.empty())
    {
        m_finishedMatches.push_back(std::move(result));
    }
}

// 突進で当てた合図を、出来事の欄に「突き飛ばした」と出す(ロック中に呼ぶ)。
// どちらも送った人(senderId)=突進した人、宛先(targetId)=当たった人(審判ありなら審判が、なしなら突進した本人が送る)
void ServerMonitor::NoteTackleFeed(const uint8_t* data)
{
    GameEventPacket ev{};
    memcpy(&ev, data, sizeof(GameEventPacket));
    // 今は吹っ飛ばしの合図(Knock)で原因が「突進」の物。古いバージョンの突進の合図(Tackle)も同じく出す
    const auto evType = static_cast<GameEventType>(ev.type);
    if (evType == GameEventType::Tackle || (evType == GameEventType::Knock && ev.shotKind == static_cast<int>(KnockCause::Tackle)))
    {
        FeedEntry e;
        LookupPlayer(ev.senderId, e.actor, e.actorTeam);
        LookupPlayer(ev.targetId, e.target, e.targetTeam);
        e.type = FeedEntry::Type::Tackle;
        PushFeed(std::move(e));
    }
}

// 撃破・盾破壊・パリィの合図を出来事の欄に出し、試合の途中なら成績に数える(ロック中に呼ぶ)
void ServerMonitor::NoteCombatEvent(const uint8_t* data)
{
    GameEventPacket ev{};
    memcpy(&ev, data, sizeof(GameEventPacket));
    FeedEntry e;
    const auto type = static_cast<GameEventType>(ev.type);
    // 撃破・盾破壊はやられた本人が送る(送った人=やられた人、宛先=やった人)。
    // パリィは送った人=撃った人、宛先=パリィした人(審判ありなら審判が出す)。どちらも「宛先がやった人」になる
    LookupPlayer(ev.targetId, e.actor, e.actorTeam);
    LookupPlayer(ev.senderId, e.target, e.targetTeam);
    e.type = type == GameEventType::CounterKill ? FeedEntry::Type::CounterKill
        : type == GameEventType::Kill ? FeedEntry::Type::Kill
        : type == GameEventType::ShieldBreak ? FeedEntry::Type::ShieldBreak
        : FeedEntry::Type::Parry;
    PushFeed(std::move(e));

    // 試合の途中なら成績に数える(宛先がやった人、送った人がやられた人)。合図に入っている合言葉の部屋の集計に数える
    RoomTally& rt = m_roomTallies[std::string(ev.roomCode, strnlen(ev.roomCode, sizeof(ev.roomCode)))];
    if (!rt.active) return;
    if (type == GameEventType::Kill || type == GameEventType::CounterKill)
    {
        TallyFor(rt, ev.targetId).kills++;
        TallyFor(rt, ev.senderId).deaths++;
    }
    else if (type == GameEventType::ShieldBreak)
    {
        TallyFor(rt, ev.targetId).shieldBreaks++;
    }
    else if (type == GameEventType::Parry)
    {
        TallyFor(rt, ev.targetId).parries++;
    }
}

// パケットの記録の欄に1件残す(ロック中に呼ぶ)。
// 一時停止中・その種類を記録しない設定の時は、数えるだけで残さない
void ServerMonitor::RecordPacket(const PeerStats* peer, uint32_t peerKey, PacketKind kind, uint8_t channel, const uint8_t* data, size_t size,
    int recipients, const PlayerStateWire* decoded)
{
    if (m_paused || (m_recordMask & (1u << static_cast<uint32_t>(kind))) == 0)
    {
        return;
    }
    // 合言葉の違う接続は何度も送ってくる(ping など)ので、拒否は最初の1件と、その後は60件に1件だけ残す(件数は全部数える)
    if (kind == PacketKind::Rejected && peer != nullptr)
    {
        const uint64_t rejected = peer->count[static_cast<size_t>(PacketKind::Rejected)];
        if (rejected != 1 && rejected % 60 != 0)
        {
            return;
        }
    }
    PacketRecord r;
    r.seq = ++m_recordSeq;
    r.time = Now();
    r.peerKey = peerKey;
    r.kind = kind;
    r.channel = channel;
    r.size = static_cast<uint32_t>(size);
    r.recipients = recipients;
    // 送った人の名前。UINT32_MAXはサーバーの審判が自分で出した合図(パリィ・吹っ飛ばし)なので、接続の番号ではなく「サーバー(審判)」と出す
    const std::string sender = peerKey == UINT32_MAX ? std::string("サーバー(審判)")
        : (peer != nullptr && peer->hasState && !peer->nickname.empty()) ? peer->nickname
        : ("接続" + std::to_string(peerKey));
    snprintf(r.senderName, sizeof(r.senderName), "%s", sender.c_str());  // (strncpy_sはWindowsだけなので、Linuxでも使える書き方に)
    if (decoded != nullptr)
    {
        // 詰めた状態は、戻した形で残す(管理画面で欄ごとに見られるように)
        memcpy(r.data.data(), decoded, sizeof(PlayerStateWire));
        r.decodedState = true;
    }
    else
    {
        memcpy(r.data.data(), data, std::min(size, r.data.size()));
    }
    PushRecord(r);
}

void ServerMonitor::PushRecord(const PacketRecord& record)
{
    // 輪の次の場所に書いて、一周したら古い物から上書きする
    m_records[m_recordHead] = record;
    m_recordHead = (m_recordHead + 1) % kMaxRecords;
    m_recordCount = std::min(m_recordCount + 1, kMaxRecords);
}

void ServerMonitor::DetectLostStates(PeerStats& peer, uint32_t peerKey, uint8_t channel, const PlayerStateWire& s)
{
    // 番号の無い古いバージョンの状態(0)と、抜ける合図は数えない
    if (s.stateSeq == 0 || s.wantsDisconnect)
    {
        return;
    }
    const double now = Now();
    if (peer.hasStateSeq)
    {
        // 前の番号からいくつ進んだか(16ビットで一周しても引き算で正しく出る。送る側は0を飛ばすので、0をまたいだら1引く)
        int advance = static_cast<uint16_t>(s.stateSeq - peer.lastStateSeq);
        if (s.stateSeq < peer.lastStateSeq) advance -= 1;
        // 2つ以上進んでいたら、その間の分が届いていない(大きすぎる飛びは、送る側がやり直した等なので数えない)
        constexpr int kMaxGap = 600;  // 60Hzで10秒分
        if (advance >= 2 && advance <= kMaxGap)
        {
            const int lost = advance - 1;  // 届かなかった通数
            peer.count[static_cast<size_t>(PacketKind::Lost)] += static_cast<uint64_t>(lost);
            m_lossTotals.upLost += static_cast<uint64_t>(lost);
            LostStateRecord lostRecord;
            lostRecord.firstSeq = static_cast<uint16_t>(peer.lastStateSeq + 1 == 0 ? 1 : peer.lastStateSeq + 1);
            lostRecord.lostCount = static_cast<uint16_t>(lost);
            lostRecord.gapMs = static_cast<float>((now - peer.lastStateTime) * 1000.0);
            lostRecord.before = peer.lastState;
            lostRecord.after = s;
            PushLossRecord(peer, peerKey, PacketKind::Lost, channel, &lostRecord, sizeof(lostRecord));
        }
    }
    m_lossTotals.upReceived++;
    peer.hasStateSeq = true;
    peer.lastStateSeq = s.stateSeq;
    peer.lastStateTime = now;
    peer.lastState = s;
}

void ServerMonitor::OnSentTo(uint32_t peerKey, size_t size)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_totalOut += size;
    m_traffic.outBytes += size;
    m_traffic.outPackets++;
    if (PeerStats* peer = FindPeer(peerKey))
    {
        peer->sentToBytes += size;
    }
}

void ServerMonitor::PushLossRecord(const PeerStats& peer, uint32_t peerKey, PacketKind kind, uint8_t channel, const void* payload, size_t size)
{
    // 一時停止中・その種類を記録しない設定なら、数えるだけで残さない
    if (m_paused || (m_recordMask & (1u << static_cast<uint32_t>(kind))) == 0)
    {
        return;
    }
    PacketRecord r;
    r.seq = ++m_recordSeq;
    r.time = Now();
    r.peerKey = peerKey;
    r.kind = kind;
    r.channel = channel;
    r.size = static_cast<uint32_t>(size);
    const std::string name = peer.nickname.empty() ? ("接続" + std::to_string(peerKey)) : peer.nickname;
    snprintf(r.senderName, sizeof(r.senderName), "%s", name.c_str());
    memcpy(r.data.data(), payload, std::min(size, r.data.size()));
    PushRecord(r);
}

void ServerMonitor::OnBundleSent(uint32_t peerKey)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_lossTotals.downSent++;
    if (PeerStats* peer = FindPeer(peerKey))
    {
        peer->bundlesSent++;
    }
}

void ServerMonitor::OnBundleLoss(uint32_t peerKey, size_t reportSize, uint32_t firstSeq, uint32_t lostCount,
    const PlayerStateWire* states, int stateCount, float reportDelayMs)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_totalIn += reportSize;
    m_lossTotals.downLost += lostCount;
    PeerStats* peer = FindPeer(peerKey);
    if (peer == nullptr)
    {
        return;
    }
    const size_t k = static_cast<size_t>(PacketKind::LostDown);
    peer->count[k] += lostCount;   // 届かなかった通数(知らせの件数ではない)
    peer->bytes[k] += reportSize;  // 知らせ自体の大きさ

    LostBundleRecord lostRecord;
    lostRecord.firstSeq = firstSeq;
    lostRecord.lostCount = lostCount;
    lostRecord.playerCount = static_cast<uint32_t>(std::max(stateCount, 0));
    lostRecord.reportDelayMs = reportDelayMs;
    const int keep = std::clamp(stateCount, 0, kLostBundleKeep);  // 記録に残す人数
    for (int i = 0; i < keep; i++) lostRecord.states[i] = states[i];
    PushLossRecord(*peer, peerKey, PacketKind::LostDown, CHANNEL_STATE, &lostRecord, sizeof(lostRecord));
}

void ServerMonitor::OnDiscover(bool answered)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (answered) m_summary.discoverAnswered++;
    else m_summary.discoverRejected++;
}

void ServerMonitor::UpdateEnetStats(uint32_t peerKey, uint32_t rttMs, uint32_t rttVarianceMs, float lossPercent)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (PeerStats* peer = FindPeer(peerKey))
    {
        peer->rttMs = rttMs;
        peer->rttVarianceMs = rttVarianceMs;
        peer->lossPercent = lossPercent;
    }
}

void ServerMonitor::Tick()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    const double now = Now();
    const double elapsed = std::max(now - m_lastTick, 0.001);
    m_lastTick = now;
    const float inv = static_cast<float>(1.0 / elapsed);

    // 前回からの増え方 ÷ 経過時間 = 1秒あたり
    for (auto& p : m_peers)
    {
        uint64_t inBytes = 0;
        for (size_t k = 0; k < static_cast<size_t>(PacketKind::Count); k++)
        {
            p.countPerSec[k] = static_cast<float>(p.count[k] - p.prevCount[k]) * inv;
            p.bytesPerSec[k] = static_cast<float>(p.bytes[k] - p.prevBytes[k]) * inv;
            inBytes += p.bytes[k] - p.prevBytes[k];
            p.prevCount[k] = p.count[k];
            p.prevBytes[k] = p.bytes[k];
        }
        p.inBytesPerSec = static_cast<float>(inBytes) * inv;
        p.outBytesPerSec = static_cast<float>(p.sentToBytes - p.prevSentToBytes) * inv;
        p.prevSentToBytes = p.sentToBytes;

        // グラフは古い方へずらして、末尾に今の値を足す
        std::rotate(p.inHistory.begin(), p.inHistory.begin() + 1, p.inHistory.end());
        std::rotate(p.outHistory.begin(), p.outHistory.begin() + 1, p.outHistory.end());
        p.inHistory.back() = p.inBytesPerSec;
        p.outHistory.back() = p.outBytesPerSec;
    }

    m_summary.inBytesPerSec = static_cast<float>(m_totalIn - m_prevTotalIn) * inv;
    m_summary.outBytesPerSec = static_cast<float>(m_totalOut - m_prevTotalOut) * inv;
    m_prevTotalIn = m_totalIn;
    m_prevTotalOut = m_totalOut;
    std::rotate(m_summary.inHistory.begin(), m_summary.inHistory.begin() + 1, m_summary.inHistory.end());
    std::rotate(m_summary.outHistory.begin(), m_summary.outHistory.begin() + 1, m_summary.outHistory.end());
    m_summary.inHistory.back() = m_summary.inBytesPerSec;
    m_summary.outHistory.back() = m_summary.outBytesPerSec;
}

void ServerMonitor::SetPlatform(const std::string& platform)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_summary.platform = platform;
}

void ServerMonitor::SetLoad(float cpuPercent, float loopMsMax)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_summary.cpuPercent = cpuPercent;
    m_summary.loopMsMax = loopMsMax;
}

void ServerMonitor::SetMemory(uint64_t used, uint64_t peak, uint64_t privateBytes, uint64_t machineTotal, uint64_t machineAvail)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_summary.memUsed = used;
    m_summary.memPeak = peak;
    m_summary.memPrivate = privateBytes;
    m_summary.memMachineTotal = machineTotal;
    m_summary.memMachineAvail = machineAvail;
    std::rotate(m_summary.memHistory.begin(), m_summary.memHistory.begin() + 1, m_summary.memHistory.end());
    m_summary.memHistory.back() = static_cast<float>(static_cast<double>(used) / (1024.0 * 1024.0));

    // 入れ物ごとの大きさ(確保してある分。文字列は中身の分も足す)
    auto strBytes = [](const std::string& s) { return static_cast<uint64_t>(sizeof(std::string) + (s.capacity() > 15 ? s.capacity() + 1 : 0)); };  // 短い文字列は本体の中に入る
    uint64_t logBytes = 0;     // ログの行
    for (const auto& line : m_logLines) logBytes += strBytes(line);
    uint64_t feedBytes = 0;    // 出来事の欄
    for (const auto& e : m_feed) feedBytes += sizeof(FeedEntry) + strBytes(e.actor) + strBytes(e.target) - 2 * sizeof(std::string);
    uint64_t peerBytes = static_cast<uint64_t>(m_peers.capacity()) * sizeof(PeerStats);  // 接続している人
    for (const auto& p : m_peers) peerBytes += strBytes(p.address) + strBytes(p.nickname) - 2 * sizeof(std::string);
    uint64_t nameBytes = 0;    // これまでに見た名前
    for (const auto& [id, name] : m_knownNames) nameBytes += sizeof(int) + strBytes(name) + 16;  // 16はハッシュの表の1件分のめやす
    uint64_t matchBytes = 0;   // 試合の集計と、送る前の結果
    for (const auto& [code, rt] : m_roomTallies) for (const auto& [id, r] : rt.tally) matchBytes += sizeof(r) + 16;
    for (const auto& r : m_finishedMatches) matchBytes += sizeof(r) + r.players.capacity() * sizeof(MatchPlayerResult);

    m_summary.memParts.clear();
    m_summary.memParts.emplace_back("パケットの記録(" + std::to_string(kMaxRecords) + "件×" + std::to_string(sizeof(PacketRecord)) + "B)",
                                    static_cast<uint64_t>(m_records.capacity()) * sizeof(PacketRecord));
    m_summary.memParts.emplace_back("ログ(" + std::to_string(m_logLines.size()) + "行)", logBytes);
    m_summary.memParts.emplace_back("出来事の欄(" + std::to_string(m_feed.size()) + "件)", feedBytes);
    m_summary.memParts.emplace_back("接続している人(" + std::to_string(m_peers.size()) + "人×" + std::to_string(sizeof(PeerStats)) + "B)", peerBytes);
    m_summary.memParts.emplace_back("見た名前(" + std::to_string(m_knownNames.size()) + "人)", nameBytes);
    m_summary.memParts.emplace_back("試合の集計・送る前の結果", matchBytes);
}

ServerMonitor::TrafficTotals ServerMonitor::GetTrafficTotals()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_traffic;
}

ServerMonitor::LossTotals ServerMonitor::GetLossTotals()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lossTotals;
}

ServerSummary ServerMonitor::GetSummary()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    ServerSummary s = m_summary;
    s.uptime = Now();
    return s;
}

std::vector<PeerStats> ServerMonitor::GetPeers()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_peers;
}

std::vector<std::string> ServerMonitor::GetLogLines()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return std::vector<std::string>(m_logLines.begin(), m_logLines.end());
}

void ServerMonitor::SetRecordMask(uint32_t kindMask)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_recordMask = kindMask;
}

void ServerMonitor::SetPaused(bool paused)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_paused = paused;
}

std::unordered_map<int, std::string> ServerMonitor::GetKnownNames()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_knownNames;
}

MatchPlayerResult& ServerMonitor::TallyFor(RoomTally& rt, int playerId)
{
    auto it = rt.tally.find(playerId);
    if (it == rt.tally.end())
    {
        MatchPlayerResult row;
        LookupPlayer(playerId, row.name, row.team);
        it = rt.tally.emplace(playerId, std::move(row)).first;
    }
    return it->second;
}

void ServerMonitor::SetPeerRoom(uint32_t peerKey, const std::string& room)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (PeerStats* peer = FindPeer(peerKey)) peer->room = room;
}

void ServerMonitor::ForgetRoom(const std::string& room)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_roomTallies.erase(room);
}

bool ServerMonitor::TakeFinishedMatch(MatchResult& out)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_finishedMatches.empty())
    {
        return false;
    }
    out = std::move(m_finishedMatches.front());
    m_finishedMatches.pop_front();
    return true;
}

std::vector<FeedEntry> ServerMonitor::GetFeed()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return std::vector<FeedEntry>(m_feed.rbegin(), m_feed.rend());
}

std::vector<PacketRecord> ServerMonitor::GetRecords(int peerFilter, uint32_t kindMask, size_t maxCount)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<PacketRecord> out;
    out.reserve(std::min(maxCount, m_recordCount));
    // 新しい物から古い物へたどる
    for (size_t i = 0; i < m_recordCount && out.size() < maxCount; i++)
    {
        const size_t index = (m_recordHead + kMaxRecords - 1 - i) % kMaxRecords;
        const PacketRecord& r = m_records[index];
        if (peerFilter >= 0 && r.peerKey != static_cast<uint32_t>(peerFilter)) continue;
        if ((kindMask & (1u << static_cast<uint32_t>(r.kind))) == 0) continue;
        out.push_back(r);
    }
    return out;
}

// ---------------------------------------------------------------------------
// 離れたサーバーを手元の管理画面で見る
// サーバーは管理画面の中身をバイトの列に並べて送り、見る側はそれを読んで自分の中身にする。
// 両方ともリトルエンディアン(x64/ARM64)なので、数値は並びを変えずにそのまま書く
// ---------------------------------------------------------------------------
namespace
{
    // バイトの列に書いていく係
    class SnapshotWriter
    {
    public:
        // 数値1つ(そのままコピーできる物)
        template <class T> void Pod(const T& v)
        {
            const auto* p = reinterpret_cast<const uint8_t*>(&v);
            m_buf.insert(m_buf.end(), p, p + sizeof(T));
        }
        // std::arrayの中身をまとめて
        template <class T, size_t N> void Array(const std::array<T, N>& a)
        {
            const auto* p = reinterpret_cast<const uint8_t*>(a.data());
            m_buf.insert(m_buf.end(), p, p + sizeof(T) * N);
        }
        // 文字列(先頭に長さ2バイト)
        void Str(const std::string& s)
        {
            const uint16_t n = static_cast<uint16_t>(std::min<size_t>(s.size(), 0xFFFF));
            Pod(n);
            m_buf.insert(m_buf.end(), s.begin(), s.begin() + n);
        }
        // 生のバイト(先頭に長さ2バイト)
        void Bytes(const uint8_t* data, uint16_t n)
        {
            Pod(n);
            m_buf.insert(m_buf.end(), data, data + n);
        }
        std::vector<uint8_t>& Buffer() { return m_buf; }
    private:
        std::vector<uint8_t> m_buf;  // 書いた中身
    };

    // バイトの列を読んでいく係。足りなくなったら以後ずっと失敗にする
    class SnapshotReader
    {
    public:
        SnapshotReader(const uint8_t* data, size_t size) : m_data(data), m_size(size) {}
        template <class T> T Pod()
        {
            T v{};
            if (!Need(sizeof(T))) return v;
            memcpy(&v, m_data + m_pos, sizeof(T));
            m_pos += sizeof(T);
            return v;
        }
        template <class T, size_t N> void Array(std::array<T, N>& a)
        {
            if (!Need(sizeof(T) * N)) return;
            memcpy(a.data(), m_data + m_pos, sizeof(T) * N);
            m_pos += sizeof(T) * N;
        }
        std::string Str()
        {
            const uint16_t n = Pod<uint16_t>();
            if (!Need(n)) return "";
            std::string s(reinterpret_cast<const char*>(m_data + m_pos), n);
            m_pos += n;
            return s;
        }
        // 生のバイトを入れ物の大きさまで写す(はみ出た分は読み飛ばす)
        void Bytes(uint8_t* out, size_t capacity)
        {
            const uint16_t n = Pod<uint16_t>();
            if (!Need(n)) return;
            memcpy(out, m_data + m_pos, std::min<size_t>(n, capacity));
            m_pos += n;
        }
        bool Ok() const { return m_ok; }
        size_t Remaining() const { return (m_pos < m_size) ? m_size - m_pos : 0; }  // まだ読んでいないバイト数
    private:
        bool Need(size_t n)
        {
            if (!m_ok || m_pos + n > m_size) { m_ok = false; return false; }
            return true;
        }
        const uint8_t* m_data;  // 読む中身
        size_t m_size;          // 中身の大きさ
        size_t m_pos = 0;       // 次に読む場所
        bool m_ok = true;       // ここまで読めたか
    };

    constexpr size_t kMaxWatchRecords = 600;    // 1回のまとめに入れる記録の上限(新しい方から)
    constexpr int kSnapshotMagic = 0x50414E53;  // WATCH_SNAPSHOT_MAGIC と同じ値
    constexpr int kSnapshotVersion = 5;         // WATCH_VERSION と同じ値(並びを変えたら上げる。違えば見せない)

    // --- 見る用のまとめの、区画ごとの書き方と読み方。書く順と読む順は必ず同じにする ---

    // 上の帯(サーバー全体の様子)
    void WriteSummaryBand(SnapshotWriter& w, const ServerSummary& s)
    {
        w.Str(s.roomCode);
        w.Str(s.connectCode);
        w.Str(s.publicIp);
        w.Str(s.boardUrl);
        w.Pod(static_cast<uint8_t>(s.running ? 1 : 0));
        w.Pod(s.inBytesPerSec);
        w.Pod(s.outBytesPerSec);
        w.Pod(s.rejectedTotal);
        w.Pod(s.discoverRejected);
        w.Pod(s.discoverAnswered);
        w.Array(s.inHistory);
        w.Array(s.outHistory);
        w.Pod(s.cpuPercent);
        w.Pod(s.loopMsMax);
    }
    void ReadSummaryBand(SnapshotReader& rd, ServerSummary& s)
    {
        s.roomCode = rd.Str();
        s.connectCode = rd.Str();
        s.publicIp = rd.Str();
        s.boardUrl = rd.Str();
        s.running = rd.Pod<uint8_t>() != 0;
        s.inBytesPerSec = rd.Pod<float>();
        s.outBytesPerSec = rd.Pod<float>();
        s.rejectedTotal = rd.Pod<uint64_t>();
        s.discoverRejected = rd.Pod<uint64_t>();
        s.discoverAnswered = rd.Pod<uint64_t>();
        rd.Array(s.inHistory);
        rd.Array(s.outHistory);
        s.cpuPercent = rd.Pod<float>();
        s.loopMsMax = rd.Pod<float>();
    }

    // つながっている人1人(前回の値は見る側では使わないので送らない)
    void WritePeer(SnapshotWriter& w, const PeerStats& p)
    {
        w.Pod(p.key);
        w.Str(p.address);
        w.Pod(p.connectedAt);
        w.Pod(static_cast<uint8_t>(p.hasState ? 1 : 0));
        w.Pod(p.playerId);
        w.Str(p.nickname);
        w.Pod(p.team);
        w.Pod(p.connectedAtEpochMs);
        w.Pod(static_cast<uint8_t>(p.practicing ? 1 : 0));
        w.Pod(p.hostMatchResult);
        w.Pod(p.reportedPingMs);
        w.Pod(p.hp);
        w.Pod(p.maxHpSeen);
        w.Pod(static_cast<uint8_t>(p.isAlive ? 1 : 0));
        w.Pod(static_cast<uint8_t>(p.isReady ? 1 : 0));
        w.Pod(p.hostCaptureProgress);
        w.Pod(p.hostMatchTimeRemaining);
        w.Pod(p.interpDelayMs);
        w.Pod(p.netCause);
        w.Pod(p.wifiSignal);
        w.Pod(p.rttMs);
        w.Pod(p.rttVarianceMs);
        w.Pod(p.lossPercent);
        w.Array(p.count);
        w.Array(p.bytes);
        w.Pod(p.sentToBytes);
        w.Pod(p.bundlesSent);
        w.Array(p.countPerSec);
        w.Array(p.bytesPerSec);
        w.Pod(p.inBytesPerSec);
        w.Pod(p.outBytesPerSec);
        w.Array(p.inHistory);
        w.Array(p.outHistory);
    }
    void ReadPeer(SnapshotReader& rd, PeerStats& p)
    {
        p.key = rd.Pod<uint32_t>();
        p.address = rd.Str();
        p.connectedAt = rd.Pod<double>();
        p.hasState = rd.Pod<uint8_t>() != 0;
        p.playerId = rd.Pod<int>();
        p.nickname = rd.Str();
        p.team = rd.Pod<int>();
        p.connectedAtEpochMs = rd.Pod<long long>();
        p.practicing = rd.Pod<uint8_t>() != 0;
        p.hostMatchResult = rd.Pod<int>();
        p.reportedPingMs = rd.Pod<int>();
        p.hp = rd.Pod<int>();
        p.maxHpSeen = rd.Pod<int>();
        p.isAlive = rd.Pod<uint8_t>() != 0;
        p.isReady = rd.Pod<uint8_t>() != 0;
        p.hostCaptureProgress = rd.Pod<float>();
        p.hostMatchTimeRemaining = rd.Pod<float>();
        p.interpDelayMs = rd.Pod<int>();
        p.netCause = rd.Pod<int>();
        p.wifiSignal = rd.Pod<int>();
        p.rttMs = rd.Pod<uint32_t>();
        p.rttVarianceMs = rd.Pod<uint32_t>();
        p.lossPercent = rd.Pod<float>();
        rd.Array(p.count);
        rd.Array(p.bytes);
        p.sentToBytes = rd.Pod<uint64_t>();
        p.bundlesSent = rd.Pod<uint64_t>();
        rd.Array(p.countPerSec);
        rd.Array(p.bytesPerSec);
        p.inBytesPerSec = rd.Pod<float>();
        p.outBytesPerSec = rd.Pod<float>();
        rd.Array(p.inHistory);
        rd.Array(p.outHistory);
    }

    // 出来事1件
    void WriteFeedEntry(SnapshotWriter& w, const FeedEntry& e)
    {
        w.Pod(e.time);
        w.Pod(static_cast<uint8_t>(e.type));
        w.Str(e.actor);
        w.Pod(e.actorTeam);
        w.Str(e.target);
        w.Pod(e.targetTeam);
    }
    void ReadFeedEntry(SnapshotReader& rd, FeedEntry& e)
    {
        e.time = rd.Pod<double>();
        const uint8_t type = rd.Pod<uint8_t>();
        e.type = static_cast<FeedEntry::Type>(std::min<uint8_t>(type, static_cast<uint8_t>(FeedEntry::Type::Tackle)));
        e.actor = rd.Str();
        e.actorTeam = rd.Pod<int>();
        e.target = rd.Str();
        e.targetTeam = rd.Pod<int>();
    }

    // パケットの記録1件(中身は実際の大きさの分だけ)
    void WriteRecord(SnapshotWriter& w, const PacketRecord& r)
    {
        w.Pod(r.seq);
        w.Pod(r.time);
        w.Pod(r.peerKey);
        w.Pod(static_cast<uint8_t>(r.kind));
        w.Pod(r.channel);
        w.Pod(r.size);
        w.Pod(r.recipients);
        w.Str(std::string(r.senderName, strnlen(r.senderName, sizeof(r.senderName))));
        w.Bytes(r.data.data(), static_cast<uint16_t>(std::min<size_t>(r.size, r.data.size())));
    }
    void ReadRecord(SnapshotReader& rd, PacketRecord& r)
    {
        r.seq = rd.Pod<uint64_t>();
        r.time = rd.Pod<double>();
        r.peerKey = rd.Pod<uint32_t>();
        const uint8_t kind = rd.Pod<uint8_t>();
        r.kind = kind < static_cast<uint8_t>(PacketKind::Count) ? static_cast<PacketKind>(kind) : PacketKind::Unknown;
        r.channel = rd.Pod<uint8_t>();
        r.size = rd.Pod<uint32_t>();
        r.recipients = rd.Pod<int>();
        const std::string sender = rd.Str();
        snprintf(r.senderName, sizeof(r.senderName), "%s", sender.c_str());
        rd.Bytes(r.data.data(), r.data.size());
    }

    // メモリ(後から一番後ろへ足した区画。入れ物ごとの内訳は32個まで)
    void WriteMemory(SnapshotWriter& w, const ServerSummary& s)
    {
        w.Pod(s.memUsed);
        w.Pod(s.memPeak);
        w.Pod(s.memPrivate);
        w.Pod(s.memMachineTotal);
        w.Pod(s.memMachineAvail);
        w.Array(s.memHistory);
        w.Pod(static_cast<uint8_t>(std::min<size_t>(s.memParts.size(), 32)));
        for (size_t i = 0; i < s.memParts.size() && i < 32; i++)
        {
            w.Str(s.memParts[i].first);
            w.Pod(s.memParts[i].second);
        }
    }
    void ReadMemory(SnapshotReader& rd, ServerSummary& s)
    {
        s.memUsed = rd.Pod<uint64_t>();
        s.memPeak = rd.Pod<uint64_t>();
        s.memPrivate = rd.Pod<uint64_t>();
        s.memMachineTotal = rd.Pod<uint64_t>();
        s.memMachineAvail = rd.Pod<uint64_t>();
        rd.Array(s.memHistory);
        const int parts = rd.Pod<uint8_t>();  // 入れ物の数
        for (int i = 0; i < parts && rd.Ok(); i++)
        {
            std::string name = rd.Str();
            const uint64_t bytes = rd.Pod<uint64_t>();
            s.memParts.emplace_back(std::move(name), bytes);
        }
    }
}

// 見る用のまとめを作る。並び: 目印・バージョン → 起動からの秒 → 上の帯 → 接続している人 → 見た名前 → 出来事 → まだ送っていないログ →
// まだ送っていない記録 → 動いている所 → メモリ → MySQLのまとめ。logCursor・recordCursor は、送った所まで進める
std::vector<uint8_t> ServerMonitor::BuildWatchSnapshot(uint64_t& logCursor, uint64_t& recordCursor)
{
    SnapshotWriter w;
    w.Pod(kSnapshotMagic);
    w.Pod(kSnapshotVersion);
    const double uptime = Now();

    std::lock_guard<std::mutex> lock(m_mutex);

    // 上の帯(サーバー全体の様子)
    w.Pod(uptime);
    WriteSummaryBand(w, m_summary);

    // つながっている人
    w.Pod(static_cast<uint16_t>(m_peers.size()));
    for (const auto& p : m_peers) WritePeer(w, p);

    // これまでに見た名前(抜けた人の分も)
    w.Pod(static_cast<uint16_t>(m_knownNames.size()));
    for (const auto& [id, name] : m_knownNames)
    {
        w.Pod(id);
        w.Str(name);
    }

    // 出来事(件数が少ないので毎回全部)
    w.Pod(static_cast<uint16_t>(m_feed.size()));
    for (const auto& e : m_feed) WriteFeedEntry(w, e);

    // ログは、まだ送っていない行だけ(もう消えた古い行は飛ばす)
    const uint64_t firstKept = m_logTotal - m_logLines.size();  // 残っている一番古い行の通し番号
    const uint64_t logFrom = std::max(logCursor, firstKept);    // 今回送り始める行
    w.Pod(static_cast<uint16_t>(m_logTotal - logFrom));
    for (uint64_t i = logFrom; i < m_logTotal; i++)
    {
        w.Str(m_logLines[static_cast<size_t>(i - firstKept)]);
    }
    logCursor = m_logTotal;

    // パケットの記録も、まだ送っていない物だけ。新しい方から最大kMaxWatchRecords件を、古い順に並べる
    std::vector<size_t> pick;  // 送る記録の場所(新しい順に集める)
    for (size_t i = 0; i < m_recordCount && pick.size() < kMaxWatchRecords; i++)
    {
        const size_t index = (m_recordHead + kMaxRecords - 1 - i) % kMaxRecords;
        if (m_records[index].seq <= recordCursor) break;
        pick.push_back(index);
    }
    w.Pod(static_cast<uint16_t>(pick.size()));
    for (auto it = pick.rbegin(); it != pick.rend(); ++it) WriteRecord(w, m_records[*it]);
    recordCursor = m_recordSeq;

    // サーバーが動いている所。後から一番後ろに足したので、前のバージョンの見る側は読まずに済み、バージョンの番号を上げなくてよい
    w.Str(m_summary.platform);

    // メモリ。これも一番後ろに足したので、前のバージョンの見る側は読まずに済む
    WriteMemory(w, m_summary);

    // VMのMySQLの記録のまとめ(これも一番後ろに足した。前のバージョンの見る側は読まないだけ)
    WriteDbStats(w.Buffer(), m_summary.db);  // 並べ方は shared/DbStats.h(ゲームへ送る時と同じ)

    return std::move(w.Buffer());
}

bool ServerMonitor::ApplyWatchSnapshot(const uint8_t* data, size_t size)
{
    SnapshotReader rd(data, size);
    const int magic = rd.Pod<int>();
    const int version = rd.Pod<int>();
    if (!rd.Ok() || magic != kSnapshotMagic || version != kSnapshotVersion)
    {
        return false;
    }

    // いったん全部読んでから、まとめて入れ替える(途中で読めなくなったら何も変えない)
    const double remoteUptime = rd.Pod<double>();  // サーバーの起動からの秒
    ServerSummary s;
    ReadSummaryBand(rd, s);

    std::vector<PeerStats> peers(rd.Pod<uint16_t>());
    for (auto& p : peers)
    {
        ReadPeer(rd, p);
        if (!rd.Ok()) return false;
    }

    std::unordered_map<int, std::string> names;  // プレイヤーID→名前
    const uint16_t nameCount = rd.Pod<uint16_t>();
    for (uint16_t i = 0; i < nameCount && rd.Ok(); i++)
    {
        const int id = rd.Pod<int>();
        names[id] = rd.Str();
    }

    std::deque<FeedEntry> feed(rd.Pod<uint16_t>());
    for (auto& e : feed)
    {
        ReadFeedEntry(rd, e);
        if (!rd.Ok()) return false;
    }

    std::vector<std::string> logs(rd.Pod<uint16_t>());
    for (auto& line : logs)
    {
        line = rd.Str();
        if (!rd.Ok()) return false;
    }

    std::vector<PacketRecord> records(rd.Pod<uint16_t>());
    for (auto& r : records)
    {
        ReadRecord(rd, r);
        if (!rd.Ok()) return false;
    }
    // ここから下は後から一番後ろへ足した区画。前のバージョンのサーバーは送ってこないので、残りがある時だけ読む
    if (rd.Ok() && rd.Remaining() > 0)
    {
        s.platform = rd.Str();  // サーバーが動いている所
    }
    if (rd.Ok() && rd.Remaining() > 0)
    {
        ReadMemory(rd, s);  // メモリ
    }
    if (rd.Ok() && rd.Remaining() > 0)
    {
        // VMのMySQLの記録のまとめ(並べ方は shared/DbStats.h)
        size_t pos = size - rd.Remaining();  // まとめが始まる場所(一番後ろの区切り)
        if (!ReadDbStats(data, size, pos, s.db)) return false;
    }

    if (!rd.Ok())
    {
        return false;
    }

    // 時計を、離れたサーバーの起動からの秒に合わせる(ログの時刻・出来事の「何秒前」がサーバーと揃う)
    m_timeOffset.store(remoteUptime - (SteadySeconds() - m_startTick));
    CommitWatchSnapshot(std::move(s), std::move(peers), std::move(names), std::move(feed), std::move(logs), records);
    return true;
}

// 読み終えたまとめを、鍵をかけて一度に入れ替える
void ServerMonitor::CommitWatchSnapshot(ServerSummary&& s, std::vector<PeerStats>&& peers, std::unordered_map<int, std::string>&& names,
    std::deque<FeedEntry>&& feed, std::vector<std::string>&& logs, const std::vector<PacketRecord>& records)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    // 見ている先の住所と様子は、こちらで持っている物を残す
    s.watchTarget = m_summary.watchTarget;
    s.watchState = m_summary.watchState;
    m_summary = std::move(s);
    m_peers = std::move(peers);
    m_knownNames = std::move(names);
    m_feed = std::move(feed);
    for (auto& line : logs)
    {
        m_logLines.push_back(std::move(line));
        m_logTotal++;
    }
    while (m_logLines.size() > kMaxLogLines)
    {
        m_logLines.pop_front();
    }
    // 記録は一時停止中なら足さない(再開すると、その時に届いた分から入る)
    if (!m_paused)
    {
        for (const auto& r : records)
        {
            PushRecord(r);
            m_recordSeq = std::max(m_recordSeq, r.seq);
        }
    }
}

void ServerMonitor::ForgetPeer(uint32_t peerKey)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_peers.erase(std::remove_if(m_peers.begin(), m_peers.end(), [&](const PeerStats& p) { return p.key == peerKey; }), m_peers.end());
}

void ServerMonitor::ClearWatchedHistory()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_logLines.clear();
    m_recordHead = 0;
    m_recordCount = 0;
    m_recordSeq = 0;
}

void ServerMonitor::SetWatchState(const std::string& target, const std::string& state)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_summary.watchTarget = target;
    m_summary.watchState = state;
}

// ---------- 入室者の記録(MySQLへ書くのは PlayerDb の係。ここは書くよう頼むだけ) ----------
void ServerMonitor::OnClientInfo(uint32_t peerKey, const ClientInfoPacket& info)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    PeerStats* peer = FindPeer(peerKey);
    if (peer == nullptr) return;
    peer->hasClientInfo = true;
    peer->playerUuid.assign(info.playerUuid, strnlen(info.playerUuid, sizeof(info.playerUuid)));
    peer->privateIp.assign(info.privateIp, strnlen(info.privateIp, sizeof(info.privateIp)));
    peer->gameVersion.assign(info.gameVersion, strnlen(info.gameVersion, sizeof(info.gameVersion)));
    peer->netType = info.netType;
    TryDbJoin(*peer);
}

void ServerMonitor::TryDbJoin(PeerStats& peer)
{
    // 名前(プロフィール)と、入室した人の情報の両方がそろった最初の1回だけ、入室を書くよう頼む
    if (m_db == nullptr || peer.dbJoined || !peer.hasClientInfo || peer.nickname.empty() || peer.playerUuid.empty()) return;
    peer.dbJoined = true;
    peer.dbSessionKey = ++m_dbSessionCounter;
    PlayerDb::Join j;
    j.sessionKey = peer.dbSessionKey;
    j.playerUuid = peer.playerUuid;
    j.name = peer.nickname;
    j.room = peer.room.empty() ? m_summary.roomCode : peer.room;  // 入った部屋の合言葉(まだ分からなければ起動時の部屋)
    j.privateIp = peer.privateIp;
    j.globalIp = peer.address.substr(0, peer.address.find_last_of(':'));  // 「IP:ポート」のIPだけ
    j.netType = (peer.netType == 1) ? "wired" : (peer.netType == 2) ? "wifi" : "unknown";
    j.wifiSignal = peer.wifiSignal;
    j.gameVersion = peer.gameVersion;
    m_db->OnJoin(j);
}

void ServerMonitor::SetDbStats(DbStats stats)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_summary.db = std::move(stats);
}

DbStats ServerMonitor::GetDbStats()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_summary.db;
}

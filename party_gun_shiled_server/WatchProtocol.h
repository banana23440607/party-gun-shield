#pragma once
#include <cstdint>
#include "../shared/NetworkTypes.h"

// 離れたサーバー(Azure)の様子を、手元の管理画面で見るための合図。
// 画面の無いサーバー(Linux)には管理画面が無いので、手元のWindowsの管理画面を「見る専用」で起動し(--watch)、
// ゲームと同じポートへENetでつなぐ。見る用の鍵(watch_key.txt)が合えば、サーバーは管理画面の中身を1秒に2回送ってくる。
// 見る用の接続はプレイヤーとして扱わない(ゲームの状態も合図も配らない)

constexpr int WATCH_HELLO_MAGIC = 0x48435457;     // 'WTCH'(取り違え防止の目印)
constexpr int WATCH_SNAPSHOT_MAGIC = 0x50414E53;  // 'SNAP'
constexpr int WATCH_VERSION = 5;                  // 中身の並びを変えたら上げる(違えば見せない)

// 見る側が、つないだ直後に送る(Reliable)。サーバーは鍵とバージョンが合えば見る人として登録し、合わなければ切る
struct WatchHelloPacket
{
    int  magic;          // WATCH_HELLO_MAGIC
    int  version;        // WATCH_VERSION
    char key[64];        // 見る用の鍵(サーバーの watch_key.txt と同じ物)
    // 1なら「MySQLのまとめだけ欲しい」(手元のサーバーがAzureから取ってくる時)。
    // 様子のまとめの代わりに、まとめが集計し直された時だけ shared/DbStats.h のパケットを送ってもらう。この欄が予備だった頃の見る側は、ここを0で送ってくる(0=様子のまとめが欲しい、として扱う)
    char dbOnly;
    char reserved[43];   // 予備(他のパケットと大きさが重ならないようにする分も兼ねる)
};
static_assert(sizeof(WatchHelloPacket) != sizeof(DbStatsRequestPacket) && sizeof(WatchHelloPacket) != sizeof(ClientInfoPacket)
    && sizeof(WatchHelloPacket) != sizeof(BundleLossReport), "WatchHelloPacketの大きさが他のメッセージと重なっている");

// サーバーは受け取ったパケットを大きさで見分けるので、ゲームのパケットと同じ大きさにしてはいけない
static_assert(sizeof(WatchHelloPacket) != sizeof(PlayerStateWire), "WatchHelloPacketの大きさがPlayerStateWireと重なっている");
static_assert(sizeof(WatchHelloPacket) != sizeof(PlayerProfilePacket), "WatchHelloPacketの大きさがPlayerProfilePacketと重なっている");
static_assert(sizeof(WatchHelloPacket) != sizeof(GameEventPacket), "WatchHelloPacketの大きさがGameEventPacketと重なっている");
static_assert(sizeof(WatchHelloPacket) != sizeof(MatchRulesPacket), "WatchHelloPacketの大きさがMatchRulesPacketと重なっている");
static_assert(sizeof(WatchHelloPacket) != sizeof(PingPacket), "WatchHelloPacketの大きさがPingPacketと重なっている");
static_assert(sizeof(WatchHelloPacket) != sizeof(ServerNoticePacket), "WatchHelloPacketの大きさがServerNoticePacketと重なっている");

// サーバーが送る様子のまとめは、先頭に WATCH_SNAPSHOT_MAGIC と WATCH_VERSION(各int)、その後に
// ServerMonitor::BuildWatchSnapshot が並べた中身が続く(大きさは毎回違う)

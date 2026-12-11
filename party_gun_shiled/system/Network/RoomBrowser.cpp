// 「部屋をさがす」の問い合わせ(RoomBrowser)の中身。別のスレッドで、つなぐ→頼む→答えを待つ→切る、を1回だけ行う
#include "RoomBrowser.h"
#include <enet/enet.h>                    // ENet(WinSock2 も読むので、Windows.h より先に)
#include "../../../shared/NetworkTypes.h"  // 部屋の一覧のパケット
#include "GameSession.h"                   // 通信を圧縮するか(サーバーと合わせる)
#include <chrono>
#include <cstring>

RoomBrowser::~RoomBrowser()
{
    if (m_thread.joinable()) m_thread.join();  // 問い合わせは長くても数秒で終わる
}

// 問い合わせのスレッドを立てる(前のスレッドが終わっていれば片付けてから)
void RoomBrowser::Request(const std::string& host, int port, bool createPublic)
{
    if (m_state.load() == State::Busy) return;  // 前の問い合わせがまだ終わっていない
    if (m_thread.joinable()) m_thread.join();
    m_state = State::Busy;
    m_thread = std::thread(&RoomBrowser::Run, this, host, port, createPublic);
}

std::vector<RoomBrowser::Room> RoomBrowser::GetRooms()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_rooms;
}

std::string RoomBrowser::TakeCreatedCode()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::string code = m_created;  // 取り出す合言葉
    m_created.clear();
    return code;
}

std::string RoomBrowser::GetError()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_error;
}

// 別のスレッドの中身。使い捨てのENetでつなぎ、頼みを1回送り、答え(RoomListPacket)を待つ。
// 答えが来れば一覧と作った合言葉を入れて Done、来なければ理由を入れて Failed にする
void RoomBrowser::Run(std::string host, int port, bool createPublic)
{
    auto fail = [this](const char* why)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_error = why;
            m_state = State::Failed;
        };
    if (enet_initialize() != 0) { fail("通信の準備ができませんでした"); return; }
    ENetHost* client = enet_host_create(nullptr, 1, CHANNEL_COUNT, 0, 0);  // 使い捨ての接続
    if (client == nullptr) { enet_deinitialize(); fail("通信の準備ができませんでした"); return; }
    if (GameSession::IsNetCompress()) enet_host_compress_with_range_coder(client);  // サーバーと同じ設定にする(違うと話せない)

    ENetAddress address{};
    address.port = static_cast<enet_uint16>(port);
    ENetPeer* peer = nullptr;  // サーバーへの接続
    if (enet_address_set_host(&address, host.c_str()) == 0) peer = enet_host_connect(client, &address, CHANNEL_COUNT, 0);

    bool connected = false;  // つながったか
    bool answered = false;   // 答えが来たか
    RoomListPacket reply{};
    const auto start = std::chrono::steady_clock::now();
    // つながるまで・答えが来るまで、合わせて4秒まで待つ
    while (peer != nullptr && !answered && std::chrono::steady_clock::now() - start < std::chrono::seconds(4))
    {
        ENetEvent event;
        if (enet_host_service(client, &event, 50) <= 0) continue;
        if (event.type == ENET_EVENT_TYPE_CONNECT)
        {
            connected = true;
            RoomListRequestPacket request{};
            request.magic = ROOM_LIST_REQUEST_MAGIC;
            request.action = static_cast<int>(createPublic ? RoomListAction::CreatePublic : RoomListAction::List);
            enet_peer_send(peer, CHANNEL_EVENT, enet_packet_create(&request, sizeof(request), ENET_PACKET_FLAG_RELIABLE));
        }
        else if (event.type == ENET_EVENT_TYPE_RECEIVE)
        {
            // 答えの形と目印が合う物だけ受け取る(つないだ直後に届く「審判をする」などの知らせは無視する)
            if (event.packet->dataLength == sizeof(RoomListPacket))
            {
                memcpy(&reply, event.packet->data, sizeof(reply));
                answered = (reply.magic == ROOM_LIST_MAGIC);
            }
            enet_packet_destroy(event.packet);
        }
        else if (event.type == ENET_EVENT_TYPE_DISCONNECT)
        {
            break;
        }
    }
    // 切って片付ける(切れたことが相手に届くよう、最大300ミリ秒だけ回す)
    if (peer != nullptr && connected)
    {
        enet_peer_disconnect(peer, 0);
        ENetEvent event;
        const auto bye = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - bye < std::chrono::milliseconds(300) && enet_host_service(client, &event, 30) >= 0)
        {
            if (event.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(event.packet);
            if (event.type == ENET_EVENT_TYPE_DISCONNECT) break;
        }
    }
    enet_host_destroy(client);
    enet_deinitialize();

    if (!answered) { fail(connected ? "サーバーが答えませんでした(古いサーバーの可能性)" : "サーバーにつながりませんでした"); return; }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_rooms.clear();
    const int count = (reply.count < 0) ? 0 : (reply.count > ROOM_LIST_MAX ? ROOM_LIST_MAX : reply.count);  // 届いた部屋の数(外から来た値なので範囲に収める)
    for (int i = 0; i < count; i++)
    {
        const RoomListEntry& e = reply.rooms[i];
        Room r;
        r.code.assign(e.code, strnlen(e.code, sizeof(e.code)));
        r.players = e.players;
        r.inMatch = e.inMatch != 0;
        m_rooms.push_back(std::move(r));
    }
    m_created.assign(reply.created, strnlen(reply.created, sizeof(reply.created)));
    m_error.clear();
    m_state = State::Done;
}

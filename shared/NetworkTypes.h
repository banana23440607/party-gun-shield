#pragma once
#include <cstdint>  // 詰めた形のバイトの並び
#include <cstring>  // memcpy(詰めた形の小数)
#include <cmath>    // 向きを0〜2πへ折り返す
#include <cstddef>  // offsetof(隙間に入れた欄の位置を確かめる)
#include "WeaponFlags.h"  // weaponFlags のビットの名前

// ゲーム(クライアント)とサーバーの両方が使う、通信の形(ポート・チャンネル・パケットの構造体・詰める/戻す関数)。
// 送るのは大きく分けて2種類: 毎フレーム送る「状態」(PlayerState → 送る時は詰めた形)と、何かが起きた時だけ送る「合図」(GameEventPacket)。
// 受け取った側は、先頭の1バイトの目印(詰めた形)か、パケットの大きさでどの形かを見分ける。
// そのため、構造体の大きさが他と同じにならないよう static_assert で確かめている。

// LAN 探索(「DISCOVER:合言葉」を送ってサーバーを探す)のポート。ENet ではなく、生の UDP で使う
constexpr int PORT = 12345;

// ゲームの通信(ENet)の決まりのポート。サーバーはこのポートで待ち受ける。
// IP を直接入力してつなぐ時に、LAN 探索を経ずにこのポートへつなげるよう、決まった番号にしている
constexpr int GAME_PORT = 12346;

// LAN 探索の生の UDP で使う、送受信の場所の大きさ(バイト)。ENet は自分で持つので使わない
constexpr int BUF_SIZE = 1024;

// ENet のチャンネル番号。「毎フレームの状態」と「1回きりの合図」を、届け方を変えて送り分ける
// (ENet の enet_uint8 と同じ大きさ。この形のファイルは ENet を読まないので、std::uint8_t で書く)
constexpr std::uint8_t CHANNEL_STATE = 0;  // 毎フレーム上書きされる状態(PlayerState)。取りこぼしてよい送り方(古い物は捨てられる)
constexpr std::uint8_t CHANNEL_EVENT = 1;  // 発射・パリィ・吹っ飛ばし(GameEventPacket)・試合のルールなど1回きりの合図。必ず届ける送り方
constexpr size_t      CHANNEL_COUNT = 2;

// 時間の速さの倍率(確かめ用の倍速)の範囲。サーバー(審判)が決まりを持ち、ゲームの選べる倍率もこの範囲にそろえる
constexpr float kMinHostTimeScale = 1.0f;
constexpr float kMaxHostTimeScale = 4.0f;

// プレイヤー1人の状態。ゲームの中ではこの形で持ち、送る時は PlayerStateWire → 詰めた形にする
// (名前・モデル・入った時刻は PlayerProfilePacket で別に送る)
struct PlayerState
{
    // 合言葉。サーバーの部屋の合言葉と合わないパケットは、サーバーが相手にしない。
    // 暗号の強さは無い、簡単な見分け(知らない人が同じ LAN などから迷い込んでこないようにする程度)
    char  roomCode[8];

    int   playerId;          // プレイヤー ID
    float posX, posY, posZ;  // 足元の位置(m)
    float rotY;              // 体の向き(ラジアン。上から見て、モデルの正面 -Z を 0 とする)
    int   knockPct;          // ふっとび%。高いほど遠くへ吹っ飛ぶ。落とし穴・場外へ落ちると0に戻る
    bool  isAlive;           // 生きているか(落ちて復活を待っている間は false)
    bool  isGuarding;        // ガード中か
    bool  wantsDisconnect;   // true なら「これを最後に抜ける」という知らせ
    int   team;              // 陣営(0=銃の陣営, 1=盾の陣営, 2=観戦。PlayerTeam を int にした物)

    // ロビーのオプションで決めた名前(UTF-8)。終わりの 0 が入らない場合に備えて、長さは strnlen で数えること。
    // 15バイト+終わりの 0。日本語は1文字3バイトのことがあるので、5文字くらいまでしか入らない
    char  nickname[16];

    // タイトルで選んだキャラのモデル ID("カテゴリ/名前" の形、例 "Flying/Dragon_Evolved")。
    // 受け取った側がこのモデルを読み込んで描く。31バイト+終わりの 0(今ある一番長い物は23文字くらい)
    char  modelId[32];

    // 使っていない欄(観戦の人が、陣営を Bot に任せたいという昔の希望)。サーバーとゲームで構造体の形をそろえるため、欄だけ残している
    bool  neutralWantsGunBot;
    bool  neutralWantsShieldBot;

    // ロビー。一番早く入った人(connectedAtEpochMs が一番小さい人)をホストにし、ホストが試合開始を押すと
    // matchHasStarted が true になって、その後もずっと true を送る
    long long connectedAtEpochMs;  // この人が入った時刻(1970年からのミリ秒)。ホストを決めるのに使う
    bool      isReadyForMatch;     // 準備OKを押したか
    bool      matchHasStarted;     // ホストが試合開始を押したか(押した後は true を送り続ける)
    bool      isPracticing;        // 練習中か。ロビーの名簿の「練習中」の表示と、練習中の人どうしだけを 3D で見せるのに使う

    // 人数による補正。ホストが試合開始を押した瞬間の、銃の陣営・盾の陣営の人数(観戦を除く)。
    // 全員がこの人数から同じ補正の値を計算する(各自で数えると、受け取った時の差でずれ得るので、ホストの数にそろえる)
    int       matchGunCount;
    int       matchShieldCount;

    bool  isParryWindow;  // パリィの受付中か(盾を構え始めてから猶予の時間以内)

    // ホストの画面の試合の状態(欄は全員にあるが、詰めた形で送るのはホストと試合開始を押した人だけ)。
    // ・審判なし: ホストだけが計算して送り、ほかの人はホストの値をそのまま使う(各自が自分の画面で計算すると、
    //   相手の位置が少し遅れて届くので画面ごとにずれるため)
    // ・審判あり: ホストはサーバーの CaptureState の合図を写した値を送る
    // ・どちらでも: サーバーの管理画面は試合の始まり・決着・長さの記録と表示に、ゲームは決着の後に「ホストがロビーへ戻ったか(hostMatchResult が -1)」を見るのに使う
    float hostCaptureProgress;     // 制圧ゲージ(0〜100)
    float hostMatchTimeRemaining;  // 試合の残り時間(秒)
    int   hostMatchResult;         // -1=試合中でない, 0=決着前, 1=銃の陣営の勝ち, 2=盾の陣営の勝ち
    // ゲーム全体の時間の速さの倍率(確かめを早く回すための倍速)。ホストが F1 で選び、全員がホストの値にそろえる
    // (画面ごとに速さが違うと、移動・弾・時計の進みがずれて判定が食い違うため)
    float hostTimeScale;

    // 自分とサーバーの間の往復時間(ms。ENet が測っている値)。ロビーの名簿やサーバーの画面に出す
    int   pingToServerMs;

    // 武器。どちらの陣営も銃と盾を持ち替えて使う。陣営は得意技と勝ち方だけを決める
    int   heldWeapon;   // 今持っている武器(0=銃, 1=盾)
    int   weaponFlags;  // 武器とアイテムの状態のビット。名前は WeaponFlag(shared/WeaponFlags.h)。見た目と判定に使う

    // 回線の様子。自分の画面で分かった回線の悪さと原因を、サーバーの管理画面にも出すために送る
    int   interpDelayMs;  // 今使っている補間の遅れ(ms)。回線の揺れに合わせて変わる。審判は、撃った人のこの値ぶん相手を巻き戻す
    int   netCause;       // 回線が悪い時の原因(NetCause を int にした物。0=問題なし)
    int   wifiSignal;     // Wi-Fi の電波の強さ(0〜100%。有線・分からない時は -1)
};

// 回線が悪い時の原因。往復時間が長いなど遊びにくくなった時に、画面とサーバーの管理画面に出す
enum class NetCause : int
{
    None = 0,      // 問題なし
    PcBusy = 1,    // この PC の処理が重い(1フレームが長く、届いた物を処理するのが遅れる)
    WifiWeak = 2,  // Wi-Fi の電波が弱い・混んでいる(往復時間が大きく揺れる)
    Jitter = 3,    // 回線の揺れが大きい(有線でも、混んでいる回線で起きる)
    Loss = 4,      // パケットが失われている
    Far = 5,       // 揺れは小さいが、往復時間そのものが長い(サーバーまでの道のりが遠い)
};

// ---------------------------------------------------------------------------
// 毎フレーム送る分の状態(PlayerStateWire、88バイト)。PlayerState には名前・モデル・入った時刻のように、ほとんど変わらない物がある。
// それは PlayerProfilePacket で最初と変わった時だけ(必ず届く送り方で)送り、毎フレームはこの形(さらに下の「詰めた形」にして)だけ送る。
// 人数が増えるとサーバーの送る量は「人数 ×(人数 − 1)」で増えるので、毎フレームの分を小さくしている。
// サーバーは最新のプロフィールを覚えておき、後から入った人にもまとめて送る
// ---------------------------------------------------------------------------
struct PlayerStateWire
{
    char  roomCode[8];
    int   playerId;
    float posX, posY, posZ;
    float rotY;
    int   knockPct;
    bool  isAlive;
    bool  isGuarding;
    bool  wantsDisconnect;
    unsigned char netCaps;         // このバージョンのできること(NET_CAP_* のビット)。構造体の並びの隙間の1バイトに入れた(古いバージョンは0)
    int   team;
    bool  isReadyForMatch;
    bool  matchHasStarted;
    bool  isPracticing;
    unsigned char sendTimeLo;      // 送った時刻(ms の下16ビット)の下の1バイト。並びの隙間に入れた(NET_CAP_SEND_TIME のバージョンだけ)
    int   matchGunCount;
    int   matchShieldCount;
    bool  isParryWindow;
    unsigned char sendTimeHi;      // 送った時刻の上の1バイト(隙間が離れているので2つに分けた)
    unsigned short stateSeq;       // 送るたびに1増える通し番号(0は番号の無い古いバージョン)。並びの隙間の2バイトに入れたので88バイトのまま
    float hostCaptureProgress;
    float hostMatchTimeRemaining;
    int   hostMatchResult;
    float hostTimeScale;
    int   pingToServerMs;
    int   heldWeapon;
    int   weaponFlags;
    unsigned short interpDelayMs;  // 補間の遅れ(ms)
    unsigned char  netCause;       // NetCause
    signed char    wifiSignal;     // Wi-Fi の電波(0〜100、有線・不明は -1)
};
static_assert(sizeof(PlayerStateWire) == 88, "毎フレームの状態は88バイト(通し番号は隙間に入れた。大きさが変わると種類の見分けがずれる)");
static_assert(offsetof(PlayerStateWire, sendTimeLo) == 43 && offsetof(PlayerStateWire, sendTimeHi) == 53 && offsetof(PlayerStateWire, stateSeq) == 54,
    "送った時刻と通し番号は、古いバージョンでは隙間だった所に入れる(古いバージョンと並びを合わせる)");

// 状態のまとめ(古い形)。サーバーは 1/60 秒ごとに、その間に届いた全員分の最新の状態を1通にまとめて、1人に1通だけ送る
// (1人分が届くたびに全員へ1通ずつ中継すると、8人で毎秒3360通。まとめると毎秒480通)。
// 1通ごとに付く見出し(UDP・IP・ENet で約40バイト)と通数が減り、通数が多いと遅くなる Wi-Fi にやさしい。
// 今のサーバーは下の「詰めた形」(PACKED_BUNDLE_TAG)で送る。この形と STATE_BUNDLE2 は、ゲームが古いサーバーから受け取るためだけに残している
constexpr int STATE_BUNDLE_MAGIC = 0x4C444E42;  // 'BNDL'(取り違え防止の目印)
constexpr int STATE_BUNDLE_MAX = 14;            // 1通に入れる人数の上限(14人分で約1.2KB。1つの UDP に収まる大きさ)
struct StateBundleHeader
{
    int magic;  // STATE_BUNDLE_MAGIC
    int count;  // 後ろに並ぶ PlayerStateWire の数
};

// 通し番号付きのまとめ(古い形)。届かなかった分を受け取る側が番号の飛びで見つけて BundleLossReport で知らせる仕組みは、今の詰めた形のまとめでも使う
constexpr unsigned char NET_CAP_BUNDLE_SEQ = 1;   // できること: 通し番号付きのまとめを受け取れて、届かなかった分を知らせられる
// できること: 状態に送った時刻を入れている。受け取る側は、届いた時刻ではなく送った時刻で並べて補間する(Wi-Fi でまとめて届いてもカクつかない)
constexpr unsigned char NET_CAP_SEND_TIME = 2;
constexpr int STATE_BUNDLE2_MAGIC = 0x32444E42;  // 'BND2'
struct StateBundleHeader2
{
    int          magic;  // STATE_BUNDLE2_MAGIC
    int          count;  // 後ろに並ぶ PlayerStateWire の数
    unsigned int seq;    // その人へ送ったまとめの通し番号(1から。人ごとに数える)
};

// サーバーから届かなかったまとめの知らせ。ゲーム → サーバーだけ。必ず届ける送り方で送る
constexpr int BUNDLE_LOSS_MAGIC = 0x52534F4C;  // 'LOSR'
struct BundleLossReport
{
    char         roomCode[8];  // 合言葉
    int          magic;        // BUNDLE_LOSS_MAGIC
    int          senderId;     // 知らせた人
    unsigned int firstSeq;     // 届かなかった最初の番号
    unsigned int lostCount;    // 届かなかった通数
};

// プロフィール(ほとんど変わらない物)。最初と変わった時だけ、必ず届く送り方で送る
constexpr int PLAYER_PROFILE_MAGIC = 0x464F5250;  // 'PROF'(取り違え防止の目印)
struct PlayerProfilePacket
{
    char      roomCode[8];
    int       magic;               // PLAYER_PROFILE_MAGIC
    int       playerId;
    long long connectedAtEpochMs;  // 入った時刻(一番早い人がホスト)
    char      nickname[16];
    char      modelId[32];
};

// PlayerState から、毎フレームの欄だけを PlayerStateWire へ写す(名前・モデル・入った時刻は写さない)。
// 欄の大きさが小さくなる物は、入る範囲に収める
inline PlayerStateWire ToWire(const PlayerState& s)
{
    PlayerStateWire w{};
    for (int i = 0; i < 8; i++) w.roomCode[i] = s.roomCode[i];
    w.playerId = s.playerId;
    w.posX = s.posX; w.posY = s.posY; w.posZ = s.posZ;
    w.rotY = s.rotY;
    w.knockPct = s.knockPct;
    w.isAlive = s.isAlive; w.isGuarding = s.isGuarding; w.wantsDisconnect = s.wantsDisconnect;
    w.team = s.team;
    w.isReadyForMatch = s.isReadyForMatch; w.matchHasStarted = s.matchHasStarted; w.isPracticing = s.isPracticing;
    w.matchGunCount = s.matchGunCount; w.matchShieldCount = s.matchShieldCount;
    w.isParryWindow = s.isParryWindow;
    w.hostCaptureProgress = s.hostCaptureProgress; w.hostMatchTimeRemaining = s.hostMatchTimeRemaining;
    w.hostMatchResult = s.hostMatchResult; w.hostTimeScale = s.hostTimeScale;
    w.pingToServerMs = s.pingToServerMs;
    w.heldWeapon = s.heldWeapon; w.weaponFlags = s.weaponFlags;
    w.interpDelayMs = static_cast<unsigned short>(s.interpDelayMs < 0 ? 0 : (s.interpDelayMs > 65535 ? 65535 : s.interpDelayMs));
    w.netCause = static_cast<unsigned char>(s.netCause);
    w.wifiSignal = static_cast<signed char>(s.wifiSignal < -1 ? -1 : (s.wifiSignal > 100 ? 100 : s.wifiSignal));
    return w;
}

// 届いた毎フレームの欄を、PlayerState へ写す(名前・モデル・入った時刻はそのまま残す。プロフィールから ApplyProfile で入れる)
inline void FromWire(const PlayerStateWire& w, PlayerState& s)
{
    for (int i = 0; i < 8; i++) s.roomCode[i] = w.roomCode[i];
    s.playerId = w.playerId;
    s.posX = w.posX; s.posY = w.posY; s.posZ = w.posZ;
    s.rotY = w.rotY;
    s.knockPct = w.knockPct;
    s.isAlive = w.isAlive; s.isGuarding = w.isGuarding; s.wantsDisconnect = w.wantsDisconnect;
    s.team = w.team;
    s.isReadyForMatch = w.isReadyForMatch; s.matchHasStarted = w.matchHasStarted; s.isPracticing = w.isPracticing;
    s.matchGunCount = w.matchGunCount; s.matchShieldCount = w.matchShieldCount;
    s.isParryWindow = w.isParryWindow;
    s.hostCaptureProgress = w.hostCaptureProgress; s.hostMatchTimeRemaining = w.hostMatchTimeRemaining;
    s.hostMatchResult = w.hostMatchResult; s.hostTimeScale = w.hostTimeScale;
    s.pingToServerMs = w.pingToServerMs;
    s.heldWeapon = w.heldWeapon; s.weaponFlags = w.weaponFlags;
    s.interpDelayMs = w.interpDelayMs;
    s.netCause = w.netCause;
    s.wifiSignal = w.wifiSignal;
}

// ---------------------------------------------------------------------------
// 詰めた形。毎フレームの状態を、送る時だけ小さく詰める(1人分 88バイト → 27バイト。ホストの欄を足す人は +11バイト)。
// ・位置は 1cm 刻みの2バイト(±327m)、向きは一周を65536に分けた2バイト、true/false は1ビットずつ
// ・合言葉は入れない(サーバーは、合言葉の合うプロフィールが届いた接続からの状態しか受け取らない)
// ・ホストの時計・試合開始の人数は、使われるのがホストの値だけなので、ホスト(と、試合開始を押した人)だけが足す
// ・先頭の1バイトの目印で見分ける(大きさでは見分けない)。0xF8・0xF9 は UTF-8 の文字にも、他のパケットの先頭
//   (合言葉の文字・目印の数の下のバイト)にも出てこない値。ゲームとサーバーの中では、PlayerStateWire に戻して使う
// ---------------------------------------------------------------------------
constexpr unsigned char PACKED_STATE_TAG = 0xF8;   // 1人分の状態(ゲーム → サーバー。抜ける知らせはサーバーがそのまま全員へ配る)
constexpr unsigned char PACKED_BUNDLE_TAG = 0xF9;  // 何人分かをまとめた状態(サーバー → ゲーム)
constexpr size_t PACKED_STATE_BASE_SIZE = 27;      // 1人分(ホストの欄なし)のバイト数
constexpr size_t PACKED_STATE_HOST_SIZE = 11;      // ホストの欄(ホストと試合開始を押した人だけが足す)のバイト数
constexpr size_t PACKED_STATE_MAX_SIZE = PACKED_STATE_BASE_SIZE + PACKED_STATE_HOST_SIZE;
constexpr size_t PACKED_BUNDLE_HEADER_SIZE = 6;    // まとめの見出し: 目印1 + 人数1 + 通し番号4

namespace PackDetail
{
    // 小さい方の桁から順に書く・読む(リトルエンディアン。PC の種類によらず同じ並びにする)。p は書いた・読んだ分だけ進む
    inline void Put8(uint8_t*& p, uint32_t v) { *p++ = static_cast<uint8_t>(v); }
    inline void Put16(uint8_t*& p, uint32_t v) { *p++ = static_cast<uint8_t>(v); *p++ = static_cast<uint8_t>(v >> 8); }
    inline void Put32(uint8_t*& p, uint32_t v) { Put16(p, v & 0xFFFF); Put16(p, v >> 16); }
    inline uint32_t Get8(const uint8_t*& p) { return *p++; }
    inline uint32_t Get16(const uint8_t*& p) { const uint32_t v = p[0] | (p[1] << 8); p += 2; return v; }
    inline uint32_t Get32(const uint8_t*& p) { const uint32_t lo = Get16(p); return lo | (Get16(p) << 16); }
    // 0〜65535 に収めた整数(小数は四捨五入)
    inline uint32_t ClampU16(float v) { return v <= 0.0f ? 0u : (v >= 65535.0f ? 65535u : static_cast<uint32_t>(v + 0.5f)); }
    inline uint32_t ClampU16(int v) { return v <= 0 ? 0u : (v >= 65535 ? 65535u : static_cast<uint32_t>(v)); }
    // 位置(m)を 1cm 刻みの符号つき2バイトに(±327.67m で止める)
    inline uint32_t PosToCm(float m)
    {
        float cm = m * 100.0f;
        cm = cm < -32767.0f ? -32767.0f : (cm > 32767.0f ? 32767.0f : cm);
        return static_cast<uint16_t>(static_cast<int16_t>(std::lround(cm)));
    }
    inline float CmToPos(uint32_t v) { return static_cast<float>(static_cast<int16_t>(static_cast<uint16_t>(v))) * 0.01f; }
    // 向き(ラジアン)を、一周を65536に分けた2バイトに(受け取る側は一周またぎに対応して補間するので、0〜2π に折り返してよい)
    inline uint32_t AngleToU16(float rad)
    {
        constexpr float kTwoPi = 6.28318530718f;
        float t = std::fmod(rad, kTwoPi);
        if (t < 0.0f) t += kTwoPi;
        return static_cast<uint32_t>(std::lround(t / kTwoPi * 65536.0f)) & 0xFFFF;
    }
    inline float U16ToAngle(uint32_t v) { return static_cast<float>(v) * (6.28318530718f / 65536.0f); }
}

// 1人分を詰める(out に PACKED_STATE_MAX_SIZE バイト以上の場所を渡す)。書いたバイト数を返す。withHost=ホストの欄も入れるか
inline size_t PackStateEntry(const PlayerStateWire& w, bool withHost, uint8_t* out)
{
    using namespace PackDetail;
    uint8_t* p = out;
    Put32(p, static_cast<uint32_t>(w.playerId));
    Put16(p, PosToCm(w.posX)); Put16(p, PosToCm(w.posY)); Put16(p, PosToCm(w.posZ));
    Put16(p, AngleToU16(w.rotY));
    Put16(p, ClampU16(w.knockPct));
    // true/false の欄を1ビットずつ(8ビット目=ホストの欄が後ろに付いているか)
    Put8(p, (w.isAlive ? 1u : 0u) | (w.isGuarding ? 2u : 0u) | (w.wantsDisconnect ? 4u : 0u) | (w.isReadyForMatch ? 8u : 0u)
          | (w.matchHasStarted ? 16u : 0u) | (w.isPracticing ? 32u : 0u) | (w.isParryWindow ? 64u : 0u) | (withHost ? 128u : 0u));
    // 陣営(2ビット)・持っている武器(2ビット)・回線が悪い原因(4ビット)
    Put8(p, (static_cast<uint32_t>(w.team) & 3u) | ((static_cast<uint32_t>(w.heldWeapon) & 3u) << 2) | ((w.netCause & 15u) << 4));
    Put16(p, static_cast<uint32_t>(w.weaponFlags) & 0xFFFF);
    Put16(p, w.sendTimeLo | (w.sendTimeHi << 8));
    Put16(p, w.stateSeq);
    Put16(p, ClampU16(w.pingToServerMs));
    Put16(p, w.interpDelayMs);
    Put8(p, static_cast<uint8_t>(w.wifiSignal));
    if (withHost)
    {
        Put16(p, ClampU16(w.hostCaptureProgress * 100.0f));  // 制圧ゲージ(0.01 刻み)
        uint32_t timeBits = 0;                                // 残り時間は小数のまま4バイトで送る(負荷を測る道具 party_gun_shiled_loadtest がこの欄に送った時刻を入れて遅れをミリ秒で測るので、丸めない。審判なしのゲストの時計と、管理画面の試合の長さにも使う)
        std::memcpy(&timeBits, &w.hostMatchTimeRemaining, sizeof(timeBits));
        Put32(p, timeBits);
        Put8(p, static_cast<uint8_t>(static_cast<int8_t>(w.hostMatchResult)));
        Put16(p, ClampU16(w.hostTimeScale * 1000.0f));       // 時間の速さの倍率(0.001 刻み)
        Put8(p, static_cast<uint32_t>(w.matchGunCount < 0 ? 0 : (w.matchGunCount > 255 ? 255 : w.matchGunCount)));
        Put8(p, static_cast<uint32_t>(w.matchShieldCount < 0 ? 0 : (w.matchShieldCount > 255 ? 255 : w.matchShieldCount)));
    }
    return static_cast<size_t>(p - out);
}

// 1人分を戻す。avail=data から読めるバイト数。used に読んだバイト数、hadHost にホストの欄が付いていたかを返す。足りなければ false
inline bool UnpackStateEntry(const uint8_t* data, size_t avail, PlayerStateWire& w, bool* hadHost, size_t& used)
{
    using namespace PackDetail;
    if (avail < PACKED_STATE_BASE_SIZE) return false;
    const uint8_t* p = data;
    w = PlayerStateWire{};
    w.playerId = static_cast<int>(Get32(p));
    w.posX = CmToPos(Get16(p)); w.posY = CmToPos(Get16(p)); w.posZ = CmToPos(Get16(p));
    w.rotY = U16ToAngle(Get16(p));
    w.knockPct = static_cast<int>(Get16(p));
    const uint32_t flags = Get8(p);
    w.isAlive = (flags & 1u) != 0; w.isGuarding = (flags & 2u) != 0; w.wantsDisconnect = (flags & 4u) != 0;
    w.isReadyForMatch = (flags & 8u) != 0; w.matchHasStarted = (flags & 16u) != 0; w.isPracticing = (flags & 32u) != 0;
    w.isParryWindow = (flags & 64u) != 0;
    const bool host = (flags & 128u) != 0;
    const uint32_t kinds = Get8(p);
    w.team = static_cast<int>(kinds & 3u);
    w.heldWeapon = static_cast<int>((kinds >> 2) & 3u);
    w.netCause = static_cast<unsigned char>(kinds >> 4);
    w.weaponFlags = static_cast<int>(Get16(p));
    const uint32_t sendTime = Get16(p);
    w.sendTimeLo = static_cast<unsigned char>(sendTime & 0xFF);
    w.sendTimeHi = static_cast<unsigned char>(sendTime >> 8);
    w.stateSeq = static_cast<unsigned short>(Get16(p));
    w.pingToServerMs = static_cast<int>(Get16(p));
    w.interpDelayMs = static_cast<unsigned short>(Get16(p));
    w.wifiSignal = static_cast<signed char>(Get8(p));
    w.netCaps = NET_CAP_BUNDLE_SEQ | NET_CAP_SEND_TIME;  // 詰めた形を使うバージョンは、どちらもできる
    // ホストの欄が無い時の値(ホスト以外の人のこの欄は使われない)
    w.hostMatchResult = -1;
    w.hostTimeScale = 1.0f;
    if (host)
    {
        if (avail < PACKED_STATE_MAX_SIZE) return false;
        w.hostCaptureProgress = static_cast<float>(Get16(p)) / 100.0f;
        const uint32_t timeBits = Get32(p);
        std::memcpy(&w.hostMatchTimeRemaining, &timeBits, sizeof(timeBits));
        w.hostMatchResult = static_cast<int8_t>(static_cast<uint8_t>(Get8(p)));
        w.hostTimeScale = static_cast<float>(Get16(p)) / 1000.0f;
        w.matchGunCount = static_cast<int>(Get8(p));
        w.matchShieldCount = static_cast<int>(Get8(p));
    }
    if (hadHost != nullptr) *hadHost = host;
    used = static_cast<size_t>(p - data);
    return true;
}

// まとめた状態の見出し(目印・人数・通し番号)を書く・読む。読む時は、目印が違う・人数が多すぎる時に false
inline void PackBundleHeader(uint8_t* out, int count, uint32_t seq)
{
    uint8_t* p = out;
    PackDetail::Put8(p, PACKED_BUNDLE_TAG);
    PackDetail::Put8(p, static_cast<uint32_t>(count));
    PackDetail::Put32(p, seq);
}
inline bool UnpackBundleHeader(const uint8_t* data, size_t size, int& count, uint32_t& seq)
{
    if (size < PACKED_BUNDLE_HEADER_SIZE || data[0] != PACKED_BUNDLE_TAG) return false;
    const uint8_t* p = data + 1;
    count = static_cast<int>(PackDetail::Get8(p));
    seq = PackDetail::Get32(p);
    return count <= STATE_BUNDLE_MAX;
}

// プロフィールの欄を、PlayerState へ写す
inline void ApplyProfile(const PlayerProfilePacket& p, PlayerState& s)
{
    s.connectedAtEpochMs = p.connectedAtEpochMs;
    for (int i = 0; i < 16; i++) s.nickname[i] = p.nickname[i];
    for (int i = 0; i < 32; i++) s.modelId[i] = p.modelId[i];
}

// 試合のルール。F1 の調整の値(BalanceConfig)は各ウィンドウが自分の値で動いているので、ホストが変えてもほかの人には効かない。
// そこでホストが試合開始を押した瞬間に、自分の調整の値と試合のマップの大きさを、この形で1回だけ全員へ送る(必ず届く送り方)。
// 全員が試合開始の暗転の中でこの値を使い始め、試合中はずっと守る。受け取った側は大きさで見分ける
constexpr int MATCH_RULES_MAGIC = 0x454C5552;       // 'RULE'(取り違え防止の目印)
constexpr int MATCH_RULES_VALUE_COUNT = 128;        // 値を入れる枠の数(実際に使う数は valueCount)
struct MatchRulesPacket
{
    char  roomCode[8];    // 合言葉(合わない物はサーバーが中継しない)
    int   magic;          // MATCH_RULES_MAGIC
    int   senderId;       // 送ったホストのプレイヤー ID
    int   mapSize;        // 試合で使うマップの大きさ(0=小, 1=中, 2=大)
    int   valueCount;     // values に入っている値の数(並び順はゲームの MatchRules が決める)
    // 擬似遅延。ホストがロビーで決めた値。試合中だけ、全員の受け取りに効かせる
    int   lagDelayMs;     // 遅れ(片道、ms)
    int   lagJitterMs;    // 揺れ(±ms)
    float lagLossPercent; // 取りこぼす割合(%)
    float values[MATCH_RULES_VALUE_COUNT];
};
static_assert(sizeof(MatchRulesPacket) != sizeof(PlayerStateWire), "MatchRulesPacketとPlayerStateは大きさで見分けるので、同じ大きさにしてはいけない");

// 合図(1回きりの知らせ)。何かが起きた時だけ、1件ごとに必ず届く送り方で1通送る。
// 判定に使う材料(位置・向き・ガード中かなど)は状態で毎フレーム送り、合図には起きた事と結果だけを乗せる。
// 下の「送った人」は senderId、「宛先」は targetId。damage・origin・dir・shotKind の意味は種類ごとに違う
constexpr int GAME_EVENT_MAGIC = 0x544E5645;  // 'EVNT'(取り違え防止の目印)
enum class GameEventType : int
{
    // 発射。撃った人が送る。origin=撃った位置、dir=撃った向き(長さ1)、shotKind=弾の種類(0=普通, 1=溜め撃ち, 2=曲射)、
    // targetId=撃った人が付けた弾の通し番号(審判が弾を見分けるため。古いバージョンは -1)。
    // damage=撃った人とサーバーの間の片道の遅れ(秒)。サーバーが書き込んでから中継する(ほかの人の画面で、弾をその分先へ進めて出すため)
    Fire = 0,
    ShieldHit = 1,  // ブロックした。宛先の盾の耐久から damage を引く
    HpHit = 2,      // 古い形(ガード無しで当たった)。今は送らない。古いバージョンから届いた物は、受け取った側が捨てる
    Parry = 3,      // パリィした。宛先(パリィした人)は演出と、パリィのごほうびを受け取る
    // ここから3つは、やられた本人が全員へ知らせる合図。送った人=やられた人、宛先=やった人。キルログ・戦績・演出に使う
    Kill = 4,        // 撃破された(落とし穴・場外へ落とされた)
    CounterKill = 5, // 自分が撃った弾をパリィで跳ね返され、そのパリィ返しの弾で撃破された(宛先は跳ね返した人)
    ShieldBreak = 6, // 盾を壊された
    Tackle = 7,      // 古い形(突進が当たった)。今は送らない(突進は Knock の原因 Tackle で送る)。サーバーの画面は、古いバージョンから届いた物も数える
    // 吹っ飛ばした。送った人=吹っ飛ばした人、宛先=吹っ飛ぶ人。審判ありの試合ではサーバー、審判なしでは当てた側が送る。
    // damage=増えるふっとび%、originX=基本の距離(m)、dirX・dirZ=吹っ飛ぶ向き(長さ1の水平の向き)、shotKind=吹っ飛ばした原因(KnockCause)。
    // 受け取った本人が、自分のふっとび%を増やして自分を吹っ飛ばす
    Knock = 8,
    // 爆弾積み木に火を付けた。送った人=火を付けた人、宛先=爆弾積み木の番号、originX=爆発までの秒、shotKind=火を付けた人の陣営。
    // 受け取った人も同じ爆弾積み木に火を付ける。審判なしでは、爆発で誰がどれだけ吹っ飛ぶかを火を付けた人の画面で決めて Knock で送る
    BombIgnite = 9,
    // 爆発の見た目だけ。ばね床の着地のように、ほかの人の画面では起きたことが分からない爆発を知らせる。
    // originX〜Z=爆発の中心、damage=半径(m)、shotKind=爆発の種類(0=曲射, 1=爆弾積み木, 2=ばね床)。吹っ飛ばしは別に Knock で送る
    BlastFx = 10,
    // アイテムが出た。審判ありの試合ではサーバー、審判なしではホストが送る。
    // targetId=アイテムの番号、originX〜Z=置き場所、shotKind=種類(BalanceConfig のアイテムの種類の番号)
    ItemSpawn = 11,
    // アイテムを拾った(targetId=アイテムの番号、shotKind=種類)。審判ありではサーバー、審判なしでは拾った本人が送る。受け取った人はそのアイテムを消す
    ItemPickup = 12,
    // ここから下は、審判ありの試合で使う合図
    // 弾の様子が変わった(パリィで跳ね返された)。サーバーが送る。senderId=撃った人、targetId=弾の通し番号、originX〜Z=位置、
    // dirX〜Z=速さ(m/秒)、shotKind=1 ならパリィ返しの弾(撃った人へ向かう)、damage=跳ね返した人の ID
    BulletUpdate = 13,
    // 弾が消えた(何かに当たった・撃ち落とされた)。サーバーが送る。senderId=撃った人、targetId=弾の通し番号
    BulletGone = 14,
    // ばね床で跳ねて着地した。着地した本人がサーバーへ送る(originX〜Z=着地した所)。周りの吹っ飛ばしはサーバーが決める
    SpringLand = 15,
    // 試合の時計。試合中、サーバーが 0.1 秒ごと(制圧の完了・決着の時はすぐ)送る。
    // damage=制圧ゲージ(0〜100)、shotKind=1 なら制圧完了、originX=残り時間(秒)、originY=決着(0=まだ, 1=銃の陣営の勝ち, 2=盾の陣営の勝ち)、
    // originZ=1 なら時間が動いている(開始の暗転と演出の間と、決着の後は0)。ホストの画面で数えると、ホストの回線が遅い時に全員が遅れ、ホストが抜けると時計が止まるため、サーバーが決める
    CaptureState = 16,
    // 試合開始。ホストが開始を押したのをサーバーが見つけて、ホストも含めた全員へ送る。全員がこれを受け取ってから試合へ入る
    // (ホストだけ先に始まらないように)。targetId=銃の陣営の人数、shotKind=盾の陣営の人数。
    // damage=1 なら、試合の途中で部屋に入ってきた人にだけ送った物(その人は、この試合を観戦で見る。古いサーバーは0のまま)
    MatchStart = 17,
    // 爆弾積み木が転がった。targetId=爆弾積み木の番号、originX・Z=今の位置(足元)、dirX・Z=転がる速さ(m/秒)、
    // damage=向き(ラジアン。転がった分だけ回る。見た目と当たりの箱の向き)。
    // shotKind=0 なら転がっている・止まった、1 なら落とし穴・場外へ落ちて消えた、2 ならその位置で爆発した(相手にぶつかった時など)。
    // 審判ありの試合ではサーバーが、撃たれた・押された時・爆弾積み木どうしがぶつかった時・落ちた時・爆発した時と、
    // 転がっている間は 0.2 秒ごと・止まった時に送る(置き場所から動いて止まっている物も、2秒ごとに送り直す)。
    // 審判なしでは、撃った人・押した人が送る。受け取った人は、自分の画面の爆弾積み木をその位置と速さにそろえて、続きを同じ式で転がす
    BombMove = 18,
};

// 吹っ飛ばした原因(Knock の合図の shotKind に入れる。表示・戦績・キルログに使う)
enum class KnockCause : int
{
    Shot = 0,      // 普通の弾
    Charged = 1,   // 溜め撃ち
    Tackle = 2,    // 突進(スターで触れた時もこれ)
    Bowling = 3,   // 巻き込み(吹っ飛んでいる人にぶつかられた)
    Counter = 4,   // パリィ返しの弾
    Guard = 5,     // ガードの上から押された(ふっとび%は増えない)
    Blast = 6,     // 爆発(曲射・爆弾積み木・ばね床の着地)
};
struct GameEventPacket
{
    char  roomCode[8];  // 合言葉(合わない物はサーバーが中継しない)
    int   magic;        // GAME_EVENT_MAGIC
    int   senderId;     // 合図を出した人・起こした人(種類ごとの意味は GameEventType)
    int   type;         // GameEventType を int にした物
    int   targetId;     // 宛先(人・弾・爆弾積み木・アイテムの番号。種類ごとの意味は GameEventType)
    float damage;       // 量(増えるふっとび%・盾の耐久の減り・半径・制圧ゲージなど。種類ごとの意味は GameEventType)
    float originX, originY, originZ;  // 位置など(撃った位置・爆発の中心など。種類ごとの意味は GameEventType)
    float dirX, dirY, dirZ;           // 向き・速さ(撃った向き・吹っ飛ぶ向き・弾の速さなど)
    int   shotKind;     // 種類の番号(弾の種類・吹っ飛ばした原因・アイテムの種類など)
};
static_assert(sizeof(GameEventPacket) != sizeof(PlayerStateWire) && sizeof(GameEventPacket) != sizeof(MatchRulesPacket),
    "GameEventPacketは大きさで見分けるので、PlayerState・MatchRulesPacketと同じ大きさにしてはいけない");

// 遅れの計測。1秒に1回、自分の時刻を入れた ping を全員へ送り、受け取った人はすぐ同じ時刻を入れた pong を返す。
// 返ってきた時刻と今の時刻の差が、その相手との往復時間(サーバーの中継込み)。自分の時計だけで測れるので、相手の時計がずれていてもよい。
// 取りこぼしてよい送り方で送る(必ず届ける送り方だと、送り直しの時間まで往復時間に入ってしまう。落ちた分はロス率として数える)。
// pong はサーバーが宛先の人にだけ届ける
constexpr int PING_MAGIC = 0x474E4950;  // 'PING'(取り違え防止の目印)
struct PingPacket
{
    char         roomCode[8];  // 合言葉(合わない物はサーバーが中継しない)
    int          magic;        // PING_MAGIC
    int          senderId;     // このパケットを送った人(ping なら測る人、pong なら返した人)
    int          targetId;     // pong の宛先(= ping を送った人)。ping は -1(全員)
    int          isPong;       // 0=ping, 1=pong
    unsigned int seq;          // ping の通し番号(ロス率を数える)
    unsigned int sentAtMs;     // ping を送った時の、送った人の時計(ms)。pong はこれをそのまま返す
};

// サーバーからゲームへの知らせ。
// 合言葉の違うパケットを受け取ったサーバーは、その接続に1回だけ RoomCodeMismatch を送る(黙って無視すると、
// 相手は誰も見えないまま自分をホストだと思い込んでしまうため)。LAN 探索(DISCOVER)は黙って無視する
constexpr int SERVER_NOTICE_MAGIC = 0x45544F4E;  // 'NOTE'(取り違え防止の目印)
enum class ServerNoticeType : int
{
    RoomCodeMismatch = 1,  // このサーバーでは別の合言葉で部屋が作られている
    RefereeEnabled = 2,    // このサーバーは審判をする。ゲームは試合中、自分では判定せず見た目だけにする
};
struct ServerNoticePacket
{
    int magic;  // SERVER_NOTICE_MAGIC
    int type;   // ServerNoticeType を int にした物
};
static_assert(sizeof(ServerNoticePacket) != sizeof(PlayerStateWire) && sizeof(ServerNoticePacket) != sizeof(MatchRulesPacket)
    && sizeof(ServerNoticePacket) != sizeof(GameEventPacket),
    "ServerNoticePacketは大きさで見分けるので、他のメッセージと同じ大きさにしてはいけない");
static_assert(sizeof(PingPacket) != sizeof(PlayerStateWire) && sizeof(PingPacket) != sizeof(MatchRulesPacket)
    && sizeof(PingPacket) != sizeof(GameEventPacket) && sizeof(PingPacket) != sizeof(ServerNoticePacket),
    "PingPacketは大きさで見分けるので、他のメッセージと同じ大きさにしてはいけない");
static_assert(sizeof(PlayerProfilePacket) != sizeof(PlayerStateWire) && sizeof(PlayerProfilePacket) != sizeof(MatchRulesPacket)
    && sizeof(PlayerProfilePacket) != sizeof(GameEventPacket) && sizeof(PlayerProfilePacket) != sizeof(ServerNoticePacket)
    && sizeof(PlayerProfilePacket) != sizeof(PingPacket),
    "PlayerProfilePacketは大きさで見分けるので、他のメッセージと同じ大きさにしてはいけない");
static_assert(sizeof(BundleLossReport) != sizeof(PlayerStateWire) && sizeof(BundleLossReport) != sizeof(MatchRulesPacket)
    && sizeof(BundleLossReport) != sizeof(GameEventPacket) && sizeof(BundleLossReport) != sizeof(ServerNoticePacket)
    && sizeof(BundleLossReport) != sizeof(PingPacket) && sizeof(BundleLossReport) != sizeof(PlayerProfilePacket),
    "BundleLossReportは大きさで見分けるので、他のメッセージと同じ大きさにしてはいけない");

// 入った人の情報(入った人の記録を VM の MySQL に残すため)。つないだ後に1回だけ、サーバーへ送る(サーバーは中継しない)。
// サーバーからは見えない「家や学校の中のアドレス」と、PC に保存した番号・回線の種類・ゲームのバージョンを知らせる
constexpr int CLIENT_INFO_MAGIC = 0x4F464E49;  // 'INFO'(取り違え防止の目印)
struct ClientInfoPacket
{
    char roomCode[8];
    int  magic;            // CLIENT_INFO_MAGIC
    int  playerId;
    char playerUuid[40];   // ゲームが初めて起動した時に作って PC に保存した番号(36文字+終わりの 0)
    char privateIp[48];    // サーバーへつなぐのに使っている、この PC のアドレス(例: 192.168.0.12)
    char gameVersion[32];  // ゲームのバージョン(ビルドした日時)
    int  netType;          // 0=不明, 1=有線, 2=Wi-Fi
};
static_assert(sizeof(ClientInfoPacket) != sizeof(PlayerStateWire) && sizeof(ClientInfoPacket) != sizeof(MatchRulesPacket)
    && sizeof(ClientInfoPacket) != sizeof(GameEventPacket) && sizeof(ClientInfoPacket) != sizeof(ServerNoticePacket)
    && sizeof(ClientInfoPacket) != sizeof(PingPacket) && sizeof(ClientInfoPacket) != sizeof(PlayerProfilePacket)
    && sizeof(ClientInfoPacket) != sizeof(BundleLossReport),
    "ClientInfoPacketは大きさで見分けるので、他のメッセージと同じ大きさにしてはいけない");

// ロビーの「戦績」を開いた時に、サーバーへ「記録のまとめをちょうだい」と頼む。サーバーは中継せず、
// MySQL のまとめ(shared/DbStats.h。入った人の記録=アドレスは抜く)を、頼んだ人にだけ返す
constexpr int DB_STATS_REQUEST_MAGIC = 0x51525453;  // 'STRQ'(取り違え防止の目印)
struct DbStatsRequestPacket
{
    char roomCode[8];
    int  magic;          // DB_STATS_REQUEST_MAGIC
    int  reserved[4];    // 予備(全部で28バイトにして、他のメッセージと大きさが重ならないようにする分も兼ねる)
};
static_assert(sizeof(DbStatsRequestPacket) != sizeof(PlayerStateWire) && sizeof(DbStatsRequestPacket) != sizeof(MatchRulesPacket)
    && sizeof(DbStatsRequestPacket) != sizeof(GameEventPacket) && sizeof(DbStatsRequestPacket) != sizeof(ServerNoticePacket)
    && sizeof(DbStatsRequestPacket) != sizeof(PingPacket) && sizeof(DbStatsRequestPacket) != sizeof(PlayerProfilePacket)
    && sizeof(DbStatsRequestPacket) != sizeof(BundleLossReport) && sizeof(DbStatsRequestPacket) != sizeof(ClientInfoPacket),
    "DbStatsRequestPacketは大きさで見分けるので、他のメッセージと同じ大きさにしてはいけない");

// 部屋の一覧。タイトルの「部屋をさがす」が、合言葉を持たないまま一瞬だけつないで問い合わせる。
// サーバーは公開の部屋(起動時の合言葉の部屋と、ここから作った部屋)だけを答える。自分で決めた合言葉の部屋は一覧に出さない(友達だけの部屋)
constexpr int ROOM_LIST_REQUEST_MAGIC = 0x51524D52;  // 'RMRQ'(取り違え防止の目印)
enum class RoomListAction : int
{
    List = 0,          // 公開の部屋の一覧がほしい
    CreatePublic = 1,  // 新しい公開の部屋を作ってほしい(合言葉はサーバーが決めて、一覧と一緒に返す)
};
struct RoomListRequestPacket
{
    int magic;          // ROOM_LIST_REQUEST_MAGIC
    int action;         // RoomListAction を int にした物
    int reserved[9];    // 予備(全部で44バイトにして、他のメッセージと大きさが重ならないようにする分も兼ねる)
};
static_assert(sizeof(RoomListRequestPacket) != sizeof(PlayerStateWire) && sizeof(RoomListRequestPacket) != sizeof(MatchRulesPacket)
    && sizeof(RoomListRequestPacket) != sizeof(GameEventPacket) && sizeof(RoomListRequestPacket) != sizeof(ServerNoticePacket)
    && sizeof(RoomListRequestPacket) != sizeof(PingPacket) && sizeof(RoomListRequestPacket) != sizeof(PlayerProfilePacket)
    && sizeof(RoomListRequestPacket) != sizeof(BundleLossReport) && sizeof(RoomListRequestPacket) != sizeof(ClientInfoPacket)
    && sizeof(RoomListRequestPacket) != sizeof(DbStatsRequestPacket),
    "RoomListRequestPacketは大きさで見分けるので、他のメッセージと同じ大きさにしてはいけない");

constexpr int ROOM_LIST_MAGIC = 0x54534D52;  // 'RMST'(サーバーの答え。取り違え防止の目印)
constexpr int ROOM_LIST_MAX = 8;             // 一覧に入れる部屋の数の上限
struct RoomListEntry
{
    char    code[8];      // 合言葉(公開の部屋なので、これで入れる)
    uint8_t players;      // 入っている人数
    uint8_t inMatch;      // 試合中なら1
    uint8_t reserved[2];  // 予備
};
struct RoomListPacket
{
    int  magic;           // ROOM_LIST_MAGIC
    int  count;           // 入っている部屋の数(0〜ROOM_LIST_MAX)
    char created[8];      // 作ってほしいと頼まれて作った部屋の合言葉(作れなかった・頼まれていない時は空)
    RoomListEntry rooms[ROOM_LIST_MAX];
};

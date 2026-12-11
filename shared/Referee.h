#pragma once
#include <algorithm>
#include <deque>
#include <random>
#include <unordered_map>
#include <vector>
#include "PgsMath.h"
#include "BombRoll.h"  // 爆弾積み木を転がす計算(ゲームと同じ式)

// サーバーの審判(Referee)。試合中の弾・爆発・突進・巻き込み・爆弾積み木・アイテム・拠点の制圧ゲージ・残り時間・決着を、
// 全員に同じ規則で決め、結果を合図(RefEvent。サーバーが GameEventPacket にして送る)で全員へ知らせる。
// ゲーム(クライアント)は見た目を動かし、自分宛ての合図を自分に反映する(自分の移動は各自が決めて、状態で送る)。
// サーバーが決めるのは、撃った人の画面やホストの画面で決めると、その人だけが有利になるため。
// サーバーの部屋(GameServer::Room)ごとに1つ持ち、状態・合図を受け取るたびに知らせ、毎回のループで Tick を呼ぶ。
//
// 回線の遅れへの対策:
// - 巻き戻し: 撃った人の画面に映っていた相手の位置(届いた位置の記録を、撃った人の片道の遅れ+補間の遅れぶん戻した位置)で当たりを調べる。
//   戻す量には上限(kMaxRewind)を付け、回線がとても悪い人だけが得をしないようにする
// - 先送り: 発射の合図が届くまでの片道の遅れぶん、弾を先へ進めてから飛ばし始める(撃った人の画面の弾とそろえる)
// - 守る側への猶予: 盾を持っている人に当たった時は、守る側の操作(パリィ)が届くまでの間だけ結果を待つ
//
// DirectX やネットワークの型に頼らない(Linux のサーバーでもビルドする)。合図の種類の番号は NetworkTypes.h の GameEventType と同じ値を使う
namespace Pgs
{
    // 審判に渡すプレイヤーの状態(PlayerState のうち、判定に使う分だけ)。サーバーが状態を受け取るたびに作って UpdatePlayer へ渡す
    struct RefPlayer
    {
        V3    pos;                  // 足元の位置(m)
        float rotY = 0.0f;          // 体の向き(ラジアン。上から見て、モデルの正面 -Z を 0 とする)
        int   team = 0;             // 陣営(0=銃の陣営, 1=盾の陣営, 2=観戦)
        bool  alive = true;         // 生きているか(落とし穴・場外へ落ちて、復活を待っている間は false)
        bool  guarding = false;     // ガード中か
        bool  parryWindow = false;  // パリィの受付中か(盾を構え始めてすぐの短い間)
        bool  practicing = false;   // 練習中か(練習中の人は審判しない)
        int   heldWeapon = 0;       // 持っている武器(0=銃, 1=盾)
        int   weaponFlags = 0;      // 武器とアイテムの状態のビット(名前は WeaponFlag。突進中・吹っ飛び中・ダンベル・ジャンボ・スターなど)
    };

    // 審判が出す合図。サーバーが GameEventPacket にして、部屋の全員へ送る。
    // damage・origin・dir・shotKind の意味は合図の種類ごとに違う(NetworkTypes.h の GameEventType の説明と同じ)
    struct RefEvent
    {
        int   type = 0;        // 合図の種類(GameEventType と同じ番号)
        int   senderId = -1;   // 起こした人(吹っ飛ばした人・撃った人・拾った人。サーバーそのものは -1)
        int   targetId = -1;   // 宛先(吹っ飛ぶ人・弾の通し番号・爆弾積み木の番号・アイテムの番号)
        float damage = 0.0f;   // 吹っ飛ばし=増えるふっとび%、ブロック=盾の耐久の減り、爆発の見た目=半径(m)、跳ね返し=跳ね返した人、など
        V3    origin;          // 位置(m)。吹っ飛ばしでは origin.x に基本の距離(m)を入れる
        V3    dir;             // 向き(吹っ飛ばし)・速さ(弾・爆弾積み木、m/秒)
        int   shotKind = 0;    // 吹っ飛ばした原因・弾の種類・アイテムの種類など
    };

    class Referee
    {
    public:
        // 合図の種類(GameEventType と同じ値)
        enum EventType
        {
            EvFire = 0, EvShieldHit = 1, EvParry = 3, EvKnock = 8, EvBombIgnite = 9, EvBlastFx = 10,
            EvItemSpawn = 11, EvItemPickup = 12, EvBulletUpdate = 13, EvBulletGone = 14, EvSpringLand = 15,
            EvCaptureState = 16, EvBombMove = 18,
        };
        // 吹っ飛ばした原因(KnockCause と同じ値)
        enum Cause { CauseShot = 0, CauseCharged = 1, CauseTackle = 2, CauseBowling = 3, CauseCounter = 4, CauseGuard = 5, CauseBlast = 6 };

        // 審判を入れる・切る(サーバーは、ホストが試合開始を押した時に true、ホストがロビーへ戻った時に false にする。決着の後の演出の間も審判は動く)。
        // 切り替えた時に、飛んでいる弾・爆弾積み木・アイテム・制圧ゲージ・試合の時計を片付ける
        void SetActive(bool active);

        // 状態を受け取った時に呼ぶ。最新の状態と、巻き戻しに使う記録(kHistorySeconds 秒分)を更新する。now=サーバーの時計(秒)
        void UpdatePlayer(int id, const RefPlayer& p, double now);
        // 部屋から抜けた人を外す
        void RemovePlayer(int id);
        // その人とサーバーの間の片道の遅れ(秒)。巻き戻し・先送りの量に使う。サーバーが往復時間の半分を定期的に渡す
        void SetOneWayLatency(int id, float seconds);
        // その人が今使っている補間の遅れ(秒)。その人の画面に映る相手はこの分だけ過去の位置なので、巻き戻しに足す。0〜0.3 秒に収める
        void SetInterpDelay(int id, float seconds);
        // 巻き戻しの効き(0〜1)。1=撃った人の画面どおりに当てる(撃った側に寄せる)、0=サーバーに届いた一番新しい位置で当てる
        // (当てられた側に寄せる)。間の値はその割合だけ戻す。どちらの画面とも食い違いが少ない値を、計測で探すために変えられる
        void SetRewindScale(float scale) { m_rewindScale = std::clamp(scale, 0.0f, 1.0f); }

        // 発射の合図を受け取った時に呼ぶ。seq=撃った人が付けた弾の通し番号、origin=撃った位置(m)、dir=撃った向き、kind=弾の種類(0=普通, 1=溜め撃ち, 2=曲射)
        void OnFire(int shooterId, int seq, const V3& origin, const V3& dir, int kind, double now);
        // ばね床で跳ねた人が着地した合図を受け取った時に呼ぶ。着地した所(pos)で爆発させる
        void OnSpringLand(int id, const V3& pos);

        // 試合の時計。試合に入ってから kMatchStartWait 秒待って時間を動かし、制圧完了・時間切れの決着も審判が決める
        static constexpr float kMatchStartWait = 4.9f;  // ゲームの、試合へ入る暗転(1.4秒)+自分の陣営を見せる開始演出(3.5秒)。全員が動けるようになるまで時計を止める
        void SetTimeScale(float timeScale) { m_captureTimeScale = timeScale; }  // ホストが選んだ時間の速さの倍率(確かめ用の倍速。1〜4倍)
        // 試合のルール(制限時間)が届いた時に呼ぶ。まだ時間が動き出す前なら、残り時間をその制限時間にする(ルールと開始のどちらが先に届いてもよいように)
        void OnRulesApplied();
        float CaptureProgress() const { return m_captureProgress; }  // 制圧ゲージ(0〜100)
        float TimeRemaining() const { return m_timeRemaining; }      // 試合の残り時間(秒)
        int   Result() const { return m_result; }  // 決着(0=まだ, 1=銃の陣営の勝ち, 2=盾の陣営の勝ち)

        // 時間を now(サーバーの時計、秒)まで進める。サーバーの毎回のループで呼ぶ。中では 1/60 秒の刻みに分けて進める
        void Tick(double now);

        // 出した合図を取り出す(取り出したら空になる)。サーバーが Tick の後に呼んで、全員へ送る
        std::vector<RefEvent> TakeEvents();

        // 弾の番号。撃った人の ID と、その人の弾の通し番号から作る(ゲームも同じ式で作る)。
        // プレイヤー ID はプロセス ID なので 32768 以上にもなる。32 ビットではあふれるので 64 ビットにしている
        static long long BulletNetId(int shooterId, int seq) { return static_cast<long long>(shooterId) * 65536 + (seq & 0xFFFF); }
        // 合図で送るのは弾の通し番号(下 16 ビット)だけ(撃った人は合図の senderId に入っている)。受け取った人は BulletNetId で元に戻す
        static int SeqOf(long long netId) { return static_cast<int>(netId & 0xFFFF); }

        // 1試合分の数(サーバーの画面に出し、試合の終わりに記録に残す)。SetActive(true) で0に戻す
        struct Stats
        {
            int bullets = 0;     // 審判した弾の数
            int hits = 0;        // ガード無しで当たった数
            int blocks = 0;      // ブロックされた数
            int parries = 0;     // パリィされた数
            int waitedHits = 0;  // 守る側への猶予の分だけ待ってから決めた数
            int knocks = 0;      // 吹っ飛ばしの合図を出した数
            // 拠点の様子(時間が動いている間の秒数)。どちらの陣営がどれだけ拠点を押さえていたかを見て、釣り合いを調べる
            float zoneGunOnly = 0.0f;     // 銃の陣営だけがいた(制圧が進む)
            float zoneShieldOnly = 0.0f;  // 盾の陣営だけがいた
            float zoneBoth = 0.0f;        // 両方いた(押し合い)
            float zoneEmpty = 0.0f;       // 誰もいなかった
            // 盾の陣営の1人ずつがどこにいたか(人数ぶんの秒の合計)
            float shieldDown = 0.0f;  // 落ちていた(復活待ち)
            float shieldIn = 0.0f;    // 拠点の中
            float shieldNear = 0.0f;  // 拠点の近く(縁から5m以内)
            float shieldFar = 0.0f;   // 遠く
        };
        const Stats& GetStats() const { return m_stats; }

    private:
        // 1人分の記録
        struct Track
        {
            std::deque<std::pair<double, RefPlayer>> history;  // 受け取った時刻(秒)つきの状態(古い順、kHistorySeconds 秒分)。巻き戻しに使う
            RefPlayer latest;             // 一番新しい状態
            float oneWay = 0.0f;          // 片道の遅れ(秒)
            float interpDelay = -1.0f;    // その人が使っている補間の遅れ(秒。回線の揺れに合わせて変わる。-1=まだ届いていないので BalanceConfig の値を使う)
            int   lastKnockBy = -1;       // 最後にふっとび%を増やした人(巻き込みの手柄に使う)
            bool  wasTackling = false;    // 前の刻みで突進中だったか(突進を出した瞬間に、当てた相手を空にするため)
            std::vector<int> tackleHits;  // 今の突進で当てた相手(同じ相手に2回当てない)
            float bowlCooldown = 0.0f;    // 巻き込みを続けて起こさない残り時間(秒)
            std::unordered_map<int, float> starCooldown;  // スターで触れた相手の ID → また吹っ飛ばせるまでの残り時間(秒)
        };
        // 飛んでいる弾1つ
        struct Bullet
        {
            long long netId = 0;  // 弾の番号(BulletNetId)
            int   owner = -1;      // 撃った人
            int   ownerTeam = 0;   // 撃った人の陣営(撃った時の)
            int   kind = 0;        // 弾の種類(0=普通, 1=溜め撃ち, 2=曲射)
            V3    pos;             // 今の位置(m)
            V3    vel;             // 速さ(m/秒)
            float age = 0.0f;      // 撃ってからの時間(秒)。BalanceConfig::bulletLifeTime で消える
            bool  homing = false;  // パリィ返しの弾か(撃った人へ向き直りながら戻っていく)
            int   parriedBy = -1;  // 跳ね返した人(その人には当てない)
        };
        // 守る側への猶予の間、結果を待っている当たり
        struct PendingHit
        {
            Bullet bullet;             // 当たった時の弾
            int    target = -1;        // 当たった人
            double contactTime = 0.0;  // 当たった時刻(秒)
            double decideAt = 0.0;     // 結果を決める時刻(秒)
        };
        // 爆弾積み木1つ。state: 0=置いてある・転がっている, 1=火が付いている, 2=爆発した・落ちて消えている。
        // timer: state 1 では導火線の残り(秒)、state 2 では元の置き場所に戻るまでの残り(秒)。
        // igniter・igniterTeam: 火を付けた人とその陣営(爆発の手柄と、味方には%を足さない判定に使う)。
        // body: 位置・速さ・向き。sendTimer: 転がっている間に、次に位置を送るまでの残り(秒)。wasRolling: 前の刻みで転がっていたか(止まった時に1回送る)
        struct BombState
        {
            int state = 0; float timer = 0.0f; int igniter = -1; int igniterTeam = 0;
            BombRoll::Body body; float sendTimer = 0.0f; bool wasRolling = false;
        };
        // 床に出ているアイテム1つ(uid=番号, kind=種類, pos=置き場所, age=出てからの時間(秒))
        struct Item { int uid; int kind; V3 pos; float age; };

        void Step(double now, float dt);  // 1刻み分、下の Step〜 を順に進める
        void StepBullets(double now, float dt);
        void ResolvePending(double now);
        void StepBombs(float dt);
        void StepTackles();
        void StepStars(float dt);    // スターが効いている人に触れた敵を吹っ飛ばす
        void StepBowling(double now, float dt);
        void StepItems(float dt);
        void StepCapture(float dt);  // 拠点の制圧ゲージ・残り時間・決着(全員の今の位置から数える)

        bool StateAt(int id, double t, RefPlayer& out) const;  // 時刻 t の状態(前後の記録の間をつなぐ)。記録が無ければ false
        bool ParryWithin(int id, double from, double to) const; // from〜to の間にパリィの受付が開いていたか
        V3   ChestOf(const RefPlayer& p) const;                  // 背丈の真ん中の位置(足元+浮き+背丈の半分。体の箱と頭の箱を合わせた高さの真ん中)
        bool SphereHitsPlayer(const V3& c, float r, const RefPlayer& p) const;  // 中心 c・半径 r の球が、その人の体に触れるか
        bool SphereHitsMap(const V3& c, float r) const;                         // 球が地面・壁・遮蔽物に触れるか
        int  SphereHitsBomb(const V3& c, float r) const;      // 球が触れた爆弾積み木の番号(-1=無し)
        float BulletRadius(int kind) const;                   // 弾の種類ごとの当たりの半径(m)
        float Rewind(int shooter) const;                       // 撃った人の弾の判定で、相手を何秒戻すか
        bool InMatch(const RefPlayer& p) const;                // 審判の対象か(試合に出ている人。練習中・観戦は外す)

        // 弾と人の当たりを、撃った人が見ていた時刻(seenAt)の位置で調べる。当たれば結果を決める(盾を持っている人なら、守る側への猶予の分だけ待つ)。
        // 弾がなくなったら true(OnFire の先送りの途中と、毎刻みの StepBullets の両方から呼ぶ)
        bool HitPlayers(const Bullet& b, double seenAt, double now);
        // 弾が人に当たった結果(パリィ・ブロック・吹っ飛ばし)を決めて合図を出す。waited=猶予を待った後か、contactTime=当たった時刻
        void DecideBulletOnPlayer(const Bullet& b, int target, double now, bool waited, double contactTime);
        // center を中心に半径 radius(m)の爆発を起こす。範囲の人を吹っ飛ばし(相手の陣営には addPct のふっとび%を足す。
        // ふっとび%も基本の距離も、真ん中で1倍・ふちで0.5倍に減る)、
        // 近くの爆弾積み木にも火を付ける。byId・byTeam=爆発を起こした人とその陣営、excludeId=巻き込まない人(-1=無し)
        void Explode(const V3& center, float radius, float addPct, float baseDist, int byId, int byTeam, int excludeId);
        // 置いてある爆弾積み木に火を付ける(fuse=爆発までの秒)。火が付いている・消えている物には何もしない
        void IgniteBomb(int index, int igniter, int igniterTeam, float fuse);
        void ResetBombs();                                       // 全部の爆弾積み木を、元の置き場所に止めて置き直す
        void KickBomb(int index, const V3& dir, float speed);    // 爆弾積み木を dir の向きへ speed(m/秒)で転がし、すぐ全員へ知らせる
        void PushBombsByBodies(size_t index);                    // 体で触れている人がいれば、その人から離れる向きへ押す
        bool BombTouchesEnemy(const BombState& s) const;         // 火が付いて転がっている爆弾積み木が、火を付けた人の相手に触れているか
        void ExplodeBomb(size_t index);                          // 爆弾積み木を今の場所で爆発させる(盾の陣営が火を付けた物が拠点の中で爆発したら、制圧ゲージを bombBaseShake だけ戻す)
        void EmitBombMove(size_t index, int kind);               // 爆弾積み木の位置と速さを全員へ送る(kind: 0=転がっている・止まった, 1=落ちて消えた, 2=ここで爆発した)
        // 吹っ飛ばしの合図を出す(吹っ飛ぶ人にスターが効いていたら出さない)。ダンベル・拠点で踏ん張る・爆発へのガードの補正をここで掛ける。
        // addPct=増えるふっとび%、baseDist=基本の距離(m)、cause=吹っ飛ばした原因
        void EmitKnock(int target, int attacker, const V3& dir, float addPct, float baseDist, int cause);
        void Emit(const RefEvent& e) { m_out.push_back(e); }
        void ClearWorld();  // 弾・爆弾積み木・アイテム・制圧ゲージ・試合の時計を、試合の始まりの形に戻す

        bool m_active = false;            // 審判しているか(試合中だけ true)
        float m_rewindScale = 1.0f;       // 巻き戻しの効き(SetRewindScale)
        float m_startWait = 0.0f;         // 時間が動き出すまでの残り(秒。試合に入った時に kMatchStartWait)
        float m_timeRemaining = 0.0f;     // 試合の残り時間(秒)
        int   m_result = 0;               // 決着(0=まだ, 1=銃の陣営の勝ち, 2=盾の陣営の勝ち)
        float m_captureTimeScale = 1.0f;  // ホストが選んだ時間の速さの倍率(確かめ用の倍速。1〜4倍)
        float m_captureProgress = 0.0f;   // 制圧ゲージ(0〜100)
        bool  m_captureDone = false;      // 制圧が完了したか(完了したら、それ以上は進めない)
        float m_captureSendTimer = 0.0f;  // 次に制圧ゲージ・残り時間を送るまでの残り(秒)
        double m_lastTick = -1.0;         // 前に Tick を呼んだ時刻(秒。-1=まだ呼ばれていない)
        float m_accum = 0.0f;             // まだ刻みに使っていない時間(秒。1刻みに満たない端数)
        std::unordered_map<int, Track> m_players;  // プレイヤー ID → 記録
        std::vector<Bullet> m_bullets;             // 飛んでいる弾
        std::vector<PendingHit> m_pending;         // 守る側への猶予で、結果を待っている当たり
        std::vector<BombState> m_bombs;            // 爆弾積み木(MapData::Bombs() と同じ並び)
        float m_bombResyncTimer = 0.0f;  // 止まっている爆弾積み木の位置を、次に送り直すまでの残り(秒)
        std::vector<Item> m_items;       // 床に出ているアイテム
        float m_itemSpawnTimer = 6.0f;   // 次にアイテムを出すまでの残り(秒)
        int m_itemSerial = 0;            // アイテムの番号を作る通し番号
        std::mt19937 m_rng{ 20261111u }; // アイテムの種類と置き場所を選ぶ乱数(種は決まった値)
        std::vector<RefEvent> m_out;     // まだ取り出されていない合図(TakeEvents で渡す)
        Stats m_stats;                   // 1試合分の数
    };
}

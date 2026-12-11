#pragma once
#include <vector>
#include "IPlayerController.h"
#include "../system/Network/GameSession.h"

// デモBot: 人の代わりに自分のキャラを動かす自動操作。PC1台に複数ウィンドウを並べて見せる時やBot対戦で、
// 操作していないウィンドウのキャラを動かす(Botに任せるかどうかは GameScene::SwitchBotOrHuman が決める)。
//
// 仕組み:
//   1. 判断: 陣営ごとの状態(有限状態機械)。
//      銃の陣営 … 前進(攻めルートの経由地点をたどる) → 遮蔽物で待機(左右に顔を出して撃つ) → … →
//                 拠点の手前で仲間を待つ(せーので突入) → 制圧(拠点に居座る)
//      盾の陣営 … 持ち場(拠点の中の、攻め手が来る側)で見張る ⇔ 迎撃(近くまで来た攻め手へ詰め寄って塞ぐ)
//                 攻め手が拠点に近づいてきたら、どちらからでも拠点を守る(拠点の中に立ち、入ってきた相手は押し出す)へ
//   2. 経路: 攻めはMapLayoutの手置きの経由地点を順にたどる。目的地へまっすぐ行けない時はBotNav(A*)で回り込む道を探す。
//      進む先に壁があれば左右に角度を振って避け、それでも進めなければ横へ避ける→次の地点かルートを選び直す
//   3. 索敵: 射程内で、目線から相手の胸への線が壁に当たらない(見えている)敵から、近さ・ふっとび%・落とせる場所にいるかで選ぶ
//   4. 照準: 1秒に回れる角度の上限・見つけてから撃つまでの反応の遅れ・狙いのブレ。狙いが合っている時だけ撃つ
//      (弾が本当に飛ぶ向き(銃口→照準の先)を見ながら合わせ、相手の動く先を撃つ。docs/code_guide/88)
//   5. 出力: 進みたい方向(ワールド)を今の視点の向きで前後左右の入力に直し、人の操作と同じPlayerIntentにまとめて返す。
//      移動速度・壁との当たり・弾数・待ち時間・通信は全部本物を通るので、Botだけが得をすることは無い
//
// 毎フレーム、Player::update()より前にGameSceneがSetFrame()で自分と周りの様子を渡す。
// このファイルの「狙う」(wantAim)は、走らずに相手の方を向くこと。銃を持っていれば、少し(kAimRaiseTime)続けてから撃ち始める
class DemoBotController : public IPlayerController
{
public:
    // 強さの調整値(F1の「デモ」タブ。全ウィンドウ共通ではなく、そのウィンドウのBotだけに効く)
    struct Tuning
    {
        float reactionTime = 0.35f;    // 敵を見つけてから撃ち始めるまで(秒)
        float aimErrorDeg = 4.0f;      // 狙いのブレの最大(度)。時々ずらし直す(小さくするとほぼ全弾当たり、人どうしの試合より攻める側が強く見える)
        float turnSpeedDeg = 220.0f;   // 1秒に振り向ける角度(度)
        float fireRange = 22.0f;       // この距離以内の見えている敵を狙う(小マップ基準のm。マップの倍率を掛ける)
        float fireIntervalMin = 0.35f; // 撃つ間隔の最小(秒。実際の連射間隔の下限はBalanceConfig::fireCooldown)
        float fireIntervalMax = 0.8f;  // 撃つ間隔の最大(秒)
        float threatRange = 12.0f;     // 守り: 自分へ向かってくる敵の弾にこの距離で気付いてガードする(m)
        float parryReach = 3.0f;       // 守り: パリィを出せる時、敵の弾がこの距離まで来たらパリィを出す(m)
        float baseDefendRange = 12.0f; // 守り: 攻め手が拠点の縁からこの距離まで来たら、見張り・迎撃をやめて拠点を守る(小マップ基準のm)
        // せーので攻める。銃の陣営が1人ずつばらばらに拠点へ入ると順に吹っ飛ばされ、見ていて「今攻めている」が分からないため
        float rallyRing = 7.0f;        // 攻め: 拠点の縁からこの距離まで来たら、仲間がそろうまで待つ(小マップ基準のm)
        float rallyWaitMax = 6.0f;     // 攻め: 待つのはこの秒まで(仲間が来なくても行く)
        float pushTime = 2.5f;         // 攻め: 突入してからこの秒は、撃ち合いより拠点へ走り込むのを優先する
        // 場外を狙う。吹っ飛ばして落とすのが一番の見せ場なので、%の高い敵・穴や柵のそばの敵を優先して狙う
        float finisherPct = 70.0f;     // 敵のふっとび%がこれ以上で穴や柵のそばにいたら、落とせる向きへ回り込み、溜め撃ちを狙う
        float ringOutReach = 6.0f;     // 敵から穴のふち・柵までこの距離以内なら「落とせる」とみなす(m)
    };
    static Tuning& GetTuning();

    // 自分の様子(GameScene::MakeBotSelfInfo が作る)
    struct SelfInfo
    {
        Vector3    pos{};             // 足元
        Vector3    eye{};             // 目線(カメラの高さ。見えるかどうかを調べる所)
        float      yaw = 0.0f;
        float      pitch = 0.0f;
        float      pitchMin = -0.3f;
        float      pitchMax = 0.3f;
        PlayerTeam team = PlayerTeam::Gun;
        int        spawnSlot = 0;     // 陣営の中での並び順(攻めルート・持ち場を散らすのに使う)
        int        ammo = 0;
        bool       reloading = false;
        bool       guarding = false;
        bool       shieldBroken = false;
        float      parryCharge = 0.0f;    // 今パリィを出せるか(1で出せる。空振りの待ち時間の戻り具合)
        bool       parryWindow = false;   // パリィの受付が開いているか(開いている間は、ガードを出し直さない)
        bool       tackleReady = false;   // 突進を出せるか(盾の陣営で、盾を持っていて、使えない時間が明けている)
        int        heldWeapon = 0;    // 今持っている武器(0=銃, 1=盾)
        bool       switching = false; // 持ち替えの途中か
        float      knockPct = 0.0f;   // 今のふっとび%(銃の陣営が、追い込まれた時だけ盾に持ち替えるのに使う)
        bool       arcMode = false;   // 撃つ向きが曲射(山なり)か(盾を構えた敵には、ガードの効かない曲射の爆発を狙う)
        // 今撃ったら弾が出る所と向き(GameScene::ComputeMuzzle で求める)。
        // 肩越しのカメラでは、弾は目線からではなく手の銃口から「カメラの照準の先」へ飛ぶので、目線で狙うと1mほど右へずれる
        Vector3    muzzle{};
        Vector3    shotDir{ 0.0f, 0.0f, 1.0f };
    };
    // 周りのプレイヤー1人分
    struct OtherInfo
    {
        int        id = -1;   // プレイヤーID(動く速さを、前のフレームの位置から見積もるのに使う)
        Vector3    pos{};     // 足元
        Vector3    center{};  // 胸(狙う点)
        PlayerTeam team = PlayerTeam::Gun;
        bool       guarding = false;  // 盾を構えてガードしているか(銃の陣営のBotが、溜め撃ちで盾を割りにいくのに使う)
        bool       charging = false;  // 溜め撃ちを溜めているか(盾の陣営のBotが、ガードを構えてパリィを取っておくのに使う)
        float      knockPct = 0.0f;   // ふっとび%(高い敵ほど落としやすいので優先して狙う)
    };
    // 自分に当たりうる敵の弾1発分
    struct ShotInfo
    {
        Vector3 pos{};            // 今の位置
        Vector3 vel{};            // 速さ(m/秒)
        bool    charged = false;  // 溜め撃ちの大きな弾か(盾の陣営のBotは、これをパリィで返すことを優先する)
        bool    arc = false;      // 曲射の山なりの弾か(落ちた所で爆発する。落ちる所を読んで避ける・ガードするのに使う)
    };

    // このフレームの自分・周りの人・敵の弾の様子を受け取る(GameSceneが毎フレーム、Player::update より前に呼ぶ)。
    // active=falseの間(ロビー・暗転・開始演出・落ちている間・決着後)は何もしない。再びtrueになった時に行動を最初から選び直す
    void SetFrame(bool active, const SelfInfo& self, std::vector<OtherInfo> others, std::vector<ShotInfo> enemyShots);
    void SetItems(std::vector<Vector3> items) { m_items = std::move(items); }  // 置いてあるアイテムの場所

    void Update(uint64_t delta) override;
    PlayerIntent GetIntent() const override { return m_intent; }
    bool IsBotControlled() const override { return true; }

    const char* StateName() const;  // F1の表示用

private:
    enum class State { Advance, HoldCover, Capture, GuardPost, Intercept, HoldBase, Rally };

    void  ResetForSpawn();                  // 出現・復活した時に、陣営に応じて最初の行動を選ぶ
    // 狙う敵を選ぶ(一番近い敵ではなく、近さ・ふっとび%・落とせる場所にいるかで点を付けて選ぶ)。いなければ-1
    int   PickTarget(float range) const;
    // 敵を落とせる所(一番近い穴の真ん中か、柵の上の点)を探す。敵から ringOutReach 以内に無ければ false
    bool  RingOutPoint(const Vector3& enemyPos, Vector3& drop) const;
    // せーので攻める: 見えている仲間の攻め手が、みんな拠点の手前に集まったか(遠くにいる仲間・復活したての仲間は待たない)
    bool  AlliesGathered() const;
    Vector3 m_rallySpot{};      // 攻め: 待っている場所
    bool    m_pushed = false;   // 攻め: この命で、もう突入したか(復活したら、また集まってから行く)
    float   m_pushTimer = 0.0f; // 攻め: 突入してからの残り(秒。この間は走り込むのを優先)
    bool  CanSee(const Vector3& from, const Vector3& to) const;  // from から to まで、壁・遮蔽物に遮られずに見えるか
    // 銃の陣営の考え。進みたい向き(ワールド、長さは強さ)を返し、wantAim(狙う)・wantDash(走る)を決める
    Vector3 UpdateGun(float dt, int target, bool& wantAim, bool& wantDash);
    // ---- UpdateGun の部品(状態ごと) ----
    Vector3 GunAdvance(int target, bool canShoot, float baseDist, bool& wantAim, bool& wantDash);  // ルートに沿って前進
    Vector3 GunHoldCover(bool canShoot, bool& wantAim);         // 遮蔽物の裏で顔を出す
    Vector3 GunRally(float dt, bool canShoot, bool& wantAim);   // 拠点の手前で仲間を待つ
    Vector3 GunCapture(bool canShoot, bool& wantAim);           // 拠点に居座る
    // 盾の陣営の考え。返す物と引数は UpdateGun と同じ
    Vector3 UpdateShield(float dt, int target, bool& wantAim, bool& wantDash);
    // ---- UpdateShield の部品 ----
    int     ClosestEnemyTo(const Vector3& point, float within) const;  // point から within(m)以内で一番近い敵(いなければ-1)
    void    ReactToShots(int target, float dt);                         // 弾に気付いたらガード・撃ってきた方へ盾を向ける
    Vector3 ShieldHoldBase(int approaching, int target, bool& wantAim, bool& wantDash);  // 拠点を守る
    Vector3 ShieldIntercept(int inZone, bool& wantAim);                 // 詰め寄る
    Vector3 ShieldGuardPost(const Vector3& post, int inZone, int target, bool& wantAim);  // 持ち場で見張る
    Vector3 ApplyUnstick(float dt, const Vector3& wish);  // 進めていない時は横へ避ける・ルートを選び直す
    // ---- Update() の部品(見出しごとに分けた。呼ぶ順は Update() を見る) ----
    int   UpdateTarget(float range, float dt);                  // 索敵(狙う相手。いなければ-1)
    void  SeekItem(int target, Vector3& wish);            // 近くのアイテムを拾いに行く
    bool  SeekRingOut(int target, Vector3& wish);               // 場外を狙う(落としにいく場面かを返す)
    void  WatchIncomingBlast(float dt, Vector3& wish);          // 曲射の爆発への備え
    void  TestBumpIntoOthers(float dt);                         // 確かめ用: PGS_TEST_BUMP=1 なら一番近い相手へ突っ込み続ける
    void  KeepApartFromAllies(Vector3& wish) const;             // 味方と間を空ける(押し合ってカメラが揺れないように)
    void  WatchChargeThreat(int target, float range);           // 溜め撃ちへの備え(盾の陣営)
    void  ChooseWeapon(int target, float dt, bool& wantAim);    // 武器の持ち替え
    float AimAt(int target, const Vector3& wish, float dt, float& outYawDelta);  // 照準(回りきれずに残る差を返す)
    void  WishToMoveAxis(const Vector3& wish, float yawDelta);  // 進みたい方向を前後左右の入力に直す
    void  TryTackle(int target, float aimMiss);                 // 突進(盾の陣営)
    void  ChooseShotMode(int target, float dt);                 // 曲射(銃の陣営)
    void  PressButtons(int target, bool finisher, float aimMiss, float dt);  // 撃つ・ガード・パリィ・リロード
    void  PressGunButtons(int target, bool finisher, float aimMiss, float dt, bool& fireDown, bool& reloadDown);  // 銃: 撃つ・溜め・リロード
    void  PressShieldButtons(bool& fireDown);                   // 盾: ガード・パリィ
    // 足元の高さで、体の幅を見込んでfrom→toを壁に当たらずにまっすぐ進めるか
    bool  PathClear(const Vector3& from, const Vector3& to) const;
    // 攻め: 今いる場所からまっすぐ行ける経由地点があるルートを選ぶ(復活した時・詰まった時)。
    // (決め打ちのルートだと、今いる所から見て経由地点がレーンの壁の向こうになることがあるため)
    void  SelectRoute(int preferredRoute);
    // 進む方向のすぐ先に壁があれば、左右に角度を振って通れる向きへ曲げる
    Vector3 SteerAroundWalls(const Vector3& wish);
    Vector3 AvoidHoles(const Vector3& wish) const;  // 落とし穴へ向かって進もうとしていたら、穴を避ける向きへ曲げる
    float   LobPitch(const Vector3& targetFoot) const;  // 曲射の弾がtargetFootの辺りに落ちる上下の向き(pitch、プラスで見下ろし)
    // 敵の曲射の弾のうち、自分の近く(爆発の届く所)に落ちる物を探す。見つかればtrueで、落ちる所・その弾が今いる所・落ちるまでの秒を返す
    bool    FindIncomingBlast(Vector3& landing, Vector3& from, float& timeToLand) const;
    float   m_blastWatchTimer = 0.0f;   // 曲射の落ちる所を向いてガードし続ける残り時間(秒)
    bool    m_rushingBack = false;      // 盾の陣営が、拠点へ急いで戻っている途中か(この間はガードも狙いもしない。ガード中は歩きが遅く、狙う間は走らないので)
    Vector3 m_blastPoint{};             // 最後に読んだ曲射の落ちる所
    Vector3 m_blastFrom{};              // その弾が今いる所(盾はこちらへ向ける。落ちる所が足元だと向きが決まらないので)
    std::vector<Vector3> m_items;       // 置いてあるアイテムの場所(近くにあれば拾いに行く)
    float   m_arcWantTimer = 0.0f;      // 曲射で撃ちたい残り時間(秒。敵のガードが一瞬解けても、すぐ直線に戻さないため)
    bool    m_prevShotModeDown = false; // 前のフレームで撃つ向きの切り替えを押していたか(押した瞬間で切り替わるため、押し直す)

    // 入力(SetFrame で受け取った物)
    bool      m_active = false;      // 動いてよいか
    bool      m_needsReset = true;   // 次に動ける様になった時に、行動を最初から選び直すか
    SelfInfo  m_self{};
    std::vector<OtherInfo> m_others;
    std::vector<ShotInfo>  m_shots;

    // 判断
    State m_state = State::Advance;
    int   m_route = 0;             // 攻め: 今たどっている攻めルート(0=西, 1=中央, 2=東)
    int   m_waypoint = 0;          // 攻め: 次に向かう経由地点
    int   m_lives = 0;             // 出現した回数(復活のたびにルートを変える)
    float m_stateTimer = 0.0f;     // 状態ごとの時間(秒)。遮蔽物で待つ間は残り時間、せーの待ちでは待った秒
    float m_strafeTimer = 0.0f;    // 左右へ揺れる向きを変えるまでの残り(秒)
    float m_strafeSign = 1.0f;     // 今揺れている向き(+1か-1)
    bool  m_dashSegment = false;   // 攻め: 今の区間をダッシュで移動するか
    Vector3 m_interceptPos{};      // 守り: 詰め寄っている相手の位置(周りの一覧は毎フレーム作り直すので、位置で同じ相手を探し直す)
    bool  m_hasFacePoint = false;  // 狙う敵が見えていない時に向く点があるか(迎撃中の相手・弾が飛んできた方)
    Vector3 m_facePoint{};

    // 照準
    int   m_target = -1;           // 今狙っている相手(m_othersの添字)
    Vector3 m_targetPos{};         // 狙っている相手の位置(添字は毎フレーム作り直すので、位置で同じ相手かを見分ける)
    float m_reactTimer = 0.0f;     // 見つけてから撃ち始めるまでの残り(秒)
    float m_aimHeld = 0.0f;        // 狙う(wantAim)を続けている秒
    bool  m_aimRaised = false;     // 狙い始めて少し(kAimRaiseTime)たったか。たつまでは撃たない
    float m_aimErrYaw = 0.0f;      // 今の狙いのブレ(ラジアン)
    float m_aimErrPitch = 0.0f;
    float m_aimErrTimer = 0.0f;    // ブレをずらし直すまでの残り(秒)
    // なめらかに回す(カメラがガクガクしないように)
    float m_aimErrYawGoal = 0.0f;   // ブレをずらし直す先(今のブレはここへゆっくり寄せる)
    float m_aimErrPitchGoal = 0.0f;
    float m_aimBiasYaw = 0.0f;      // 弾の向き − 視点の向き(肩越しのカメラのずれ)をならした物(左右)
    float m_aimBiasPitch = 0.0f;    // (上下)
    float m_yawVel = 0.0f;          // 今、左右に回っている速さ(ラジアン/秒)
    float m_pitchVel = 0.0f;        // 今、上下に回っている速さ
    Vector3 m_faceDir{};            // 進む向きをならした物(相手がいない時はこちらを見る)
    Vector3 m_moveDir{};            // 実際に入力する進む向き(進みたい向きをならした物。左右のステップで足元がガクッとしないように)
    // 道さがし(BotNav)。壁の向こうの目的地へ回り込む
    std::vector<Vector3> m_navPath;  // 今たどっている道
    Vector3 m_navGoal{};             // その道の行き先
    int     m_navIndex = 0;          // 道のどこまで来たか
    float   m_navTimer = 0.0f;       // 道を探し直すまでの残り(秒)
    Vector3 NavToward(const Vector3& goal);  // goal へ向かう向き(まっすぐ行けなければ回り込む道の先へ)。長さは goal までの距離
    float m_trackTime = 0.0f;      // 同じ相手を狙い続けている秒(長く狙うほどブレが小さくなる)
    Vector3 m_leadPoint{};         // 偏差撃ちで狙う点(相手が弾の届くまでに動く先)
    bool  m_lineBlocked = false;   // 銃口から狙う点までに壁がある(撃っても壁に当たるだけなので撃たない)
    // 相手の動く速さの見積もり(偏差撃ち)。周りの一覧は毎フレーム作り直すので、IDで前の位置を覚えておく
    struct Track { int id = -1; Vector3 lastPos{}; Vector3 vel{}; float seen = 0.0f; };
    std::vector<Track> m_tracks;
    void    UpdateTracks(float dt);                 // 毎フレーム、見えている相手の速さを見積もり直す
    Vector3 VelocityOf(const OtherInfo& o) const;   // 見積もった速さ(分からなければ0)
    Vector3 LeadPoint(int target) const;            // 弾が届くまでに相手が動く先(胸の高さ)
    float m_fireTimer = 0.0f;      // 次に撃てるまでの残り(秒)
    bool  m_prevFireDown = false;  // 前フレームに発射(ガード)ボタンを押していたか(押した瞬間で発動するので、押し直しに使う)
    bool  m_prevReloadDown = false;  // 前フレームにリロードのボタンを押していたか

    // 守り: ガード
    float m_guardReact = -1.0f;    // 弾に気付いてからガードするまでの残り(秒)。-1で気付いていない
    float m_guardHold = 0.0f;      // ガードを続ける残り時間(秒)
    Vector3 m_threatPoint{};       // 最後に気付いた敵の弾の位置(撃ってきた相手が見えていなくても、その方へ盾を向ける)
    float m_threatTimer = 0.0f;    // その方を向き続ける残り時間(秒)

    // 武器の持ち替え
    float m_weaponHoldTimer = 0.0f;  // 持ち替えた後、次に持ち替えるまで待つ残り時間(秒。行ったり来たりしないように)
    float m_underFireTimer = 0.0f;   // 銃の陣営: 最後に自分へ向かってくる弾を見てからの残り時間(秒)。0より大きい間は撃たれている
    float m_calmTimer = 0.0f;        // 盾の陣営: 弾が飛んできていない時間が続いている長さ(秒)。長く続いたら銃で撃ち返す
    float m_chargeTimer = 0.0f;      // 銃の陣営: 溜め撃ちのために押し続ける残り時間(秒)。0より大きい間は発射ボタンを押したまま
    bool  m_chargeThreat = false;    // 盾の陣営: 溜め撃ちを溜めている敵がいる・大きな弾が飛んできている(パリィを取っておく)
    bool  m_prevTackleDown = false;  // 前フレームに突進のボタンを押していたか(突進は押した瞬間に出るので、押し直しに使う)

    // 詰まり対策
    Vector3 m_progressAnchor{};    // 一定時間ごとに記録する位置
    float m_progressTimer = 0.0f;  // 前に位置を記録してからの秒
    int   m_stuckCount = 0;        // 進めていないと続けて分かった回数
    float m_sidestepTimer = 0.0f;  // 横へ避けている残り時間(秒)
    Vector3 m_sidestepDir{};       // 横へ避ける向き
    float m_steerSign = 1.0f;      // 壁を避ける時にまず試す側(うまくいった側を覚えて、左右に迷って震えないようにする)

    PlayerIntent m_intent{};       // このフレームに Player へ渡す入力(Update で作り、GetIntent で返す)
};

#pragma once
#include <memory>
#include <vector>
#include <string>
#include "../../system/SceneCore/IScene.h"
#include "../../system/GameSystems/camera.h"
#include "../../system/Rendering/CBoxMesh.h"
#include "../../system/Rendering/CSphereMesh.h"
#include "../../system/Rendering/CCylinderMesh.h"
#include "../../system/Rendering/CMeshRenderer.h"
#include "../../system/Rendering/CMaterial.h"
#include "../../system/Rendering/SkyDome.h"
#include "../../system/Animation/CAnimationObject.h"
#include "../../system/Core/transform.h"   // Vector3
#include "../ArenaView.h"                  // 試合と同じマップの見た目
#include "../../system/Network/RoomBrowser.h"  // 「部屋をさがす」

// タイトル画面(起動して最初に出る画面)。ゲーム名のロゴ・接続フォーム(合言葉/サーバーのアドレス/部屋をさがす)・
// オプション(ニックネーム/陣営/音量)・モデル選び・はじめ方/遊び方/ルールを出し、接続が決まったら GameScene へ切り替える。
// 背景では試合本番と同じマップ(MapLayout)で、銃の陣営と盾の陣営に分かれたBotの模擬戦を流し続ける。
// 模擬戦は見た目だけの演出で、通信も本当の試合の結果も無い(当たり・吹っ飛ばしの値は本編と同じ BalanceConfig を使う)。
// 部品は TitleScene*.cpp に分けてある(本体・メニュー・背景の模擬戦・Botの動き・モデル選びの見本)
class CAnimationMeshBlender;  // 背景のBotのアニメーション(中身は TitleScenePch.h で読む)

class TitleScene : public IScene
{
public:
    // IScene の4つ。SceneManager が呼ぶ(delta は前のフレームからの時間、マイクロ秒)
    void init() override;                // 画面に入った時に1回: 背景の模擬戦・モデルを読み、画面の表示を DebugUI に登録する
    void update(uint64_t delta) override;  // 毎フレーム: 接続の切り替え・F3・デモ起動の自動入室・模擬戦かモデル選びの見本・ロゴと紙吹雪
    void draw(uint64_t delta) override;    // 毎フレーム: 背景の模擬戦か、モデル選びの見本を描く
    void dispose() override;             // 画面を抜ける時に1回: 登録した表示を外す

private:
    // ---- init()で DebugUI::RegisterHudFunction に登録し、DebugUI が毎フレーム呼ぶ画面(TitleSceneMenu.cpp) ----
    void DrawDemoHud();           // 背景のBotの頭の上の「ふっとび%」・吹っ飛ばした時の文字・紙吹雪
    void DrawTitlePanel();        // ロゴと、左下の操作パネル(「はじめる」か接続フォーム・メニューのボタン)
    // タイトルの札の部品。押された接続は ConnectRequest に入れ、画面の切り替えは DrawTitlePanel の最後で予約する
    struct ConnectRequest
    {
        bool        wants = false;  // 接続が押されたか(遷移は DrawTitlePanel の最後で予約する)
        std::string roomCode;       // 合言葉
        std::string serverIP;       // サーバーのアドレス(空なら LAN を自動でさがす)
    };
    void DrawTitleLogo();                          // ロゴと、その下のひとことの札
    void DrawTitleStart();                         // 1段目: 「はじめる」
    void DrawConnectForm(ConnectRequest& req);     // 2段目: 接続フォーム
    void DrawRoomBrowser(ConnectRequest& req);     // 部屋をさがす
    void ResolveBrowseServer(std::string& browseServer, std::string& browseHost, int& browsePort) const;  // 部屋をさがす先(入る時の接続先・問い合わせる先とポート)
    void DrawTitleMenuButtons();                   // オプション・モデル選択・はじめ方・遊び方・ルール
    void ToggleOnlyPanel(bool& which);             // 押したパネルだけを開く
    void DrawOptionsPanel();      // オプション(ニックネーム・陣営・視点の速さ・音量)と、はじめ方・遊び方・ルールの窓
    void DrawModelSelectPanel();  // モデル選び(前へ・次へで見本を切り替える)

    void CreateBackgroundWorld();               // 背景の模擬戦のマップ・輪郭線の色・弾・光の柱・Botとモデルを準備する(init から)
    void UpdateBackgroundDemo(uint64_t delta);   // 背景のBot・弾と演出用カメラを毎フレーム動かす(delta はマイクロ秒)
    void DrawBackgroundDemo(uint64_t delta);     // 背景のマップ・Bot・弾を描画する

    void LoadModelCandidates();                  // モデル選びの候補一覧を作る(ロビーと同じ ModelCatalog::SelectableModels)
    void LoadNextDemoBot();                      // 背景のBotを1体読む(CreateBackgroundWorld が kTitleBotCount 回続けて呼ぶ)
    int  m_demoBotsLoaded = 0;                   // 背景のBotを何体読んだか(次に読む Mini Characters の番号)
    int  m_demoTeamCounts[2] = { 0, 0 };         // 読んだBotの、仮の陣営ごとの人数(陣営内の番号に使う。参加する時に決め直す)
    void UpdateModelPreview(uint64_t delta);     // モデル選択中、見本のアニメーション・カメラを進める
    void DrawModelPreview();       // モデル選択中、床と選んでいるモデル1体を描画する

    // --- 背景演出(見た目重視。通信も本当の試合の結果も無い) ---
    Camera m_camera;                     // 背景の模擬戦を撮るカメラ(拠点のまわりを回り、数秒ごとにカットを変える)。モデル選び中は見本を正面から撮る
    SkyDome m_sky;                       // 空(試合画面と同じ)

    std::unique_ptr<CBoxMesh> m_groundMesh;       // モデル選択のプレビューの床
    std::unique_ptr<CMeshRenderer> m_groundRenderer;
    CMaterial m_groundMaterial;          // 空とプレビューの床(テクスチャ無し、頂点カラーをそのまま使う)

    // 試合本番と同じマップの見た目(ポップ柄の壁・遮蔽物・拠点・落とし穴・爆弾積み木・ばね床・影)。
    // 試合の画面と見た目がずれないよう、試合と共通の部品を使う
    ArenaView m_arena;

    // 陣営の色の輪郭線(GameSceneと同じインバーテッドハル方式)。銃の陣営=オレンジ、盾の陣営=ブルー
    CMaterial m_gunOutlineMaterial;
    CMaterial m_shieldOutlineMaterial;

    // 背景の模擬戦のBotの状態。攻め(銃の陣営)は攻めのルートのどれかで拠点を目指し、守り(盾の陣営)は持ち場を守る
    enum class DemoState
    {
        Advance,    // 攻め: ルートに沿って前進(ときどきダッシュ)
        HoldCover,  // 攻め: 遮蔽物の裏で止まり、左右に顔を出しながら撃つ
        Capture,    // 攻め: 拠点に居座る(5〜8秒たったら、自陣のスポーン地点から攻め直す)
        GuardPost,  // 守り: 持ち場で左右に動きながらガードを構え直す
        Intercept,  // 守り: 近くに来た攻め手へ詰め寄って体で塞ぐ
        Down,       // 共通: 落とし穴・場外へ落ちた後(ringOutRespawnDelay 秒たったら自陣のスポーン地点から戻る)
    };
    // 背景の模擬戦のBot 1人。m_demoBots が持ち、毎フレーム UpdateDemoBot が動かす
    struct DemoBot
    {
        std::string      modelId;          // "Mini/xxx"(Mini Characters のモデルID)
        CAnimationObject animator;
        aiAnimation*     lastAnim = nullptr;  // 前フレームのクリップ(切り替わった瞬間に混ぜ始めるため)
        aiAnimation*     fromAnim = nullptr;  // 混ぜる元のクリップ(歩く↔待機などの切り替えをなめらかにする)
        bool             fromLoop = true;     // 混ぜる元をループさせるか(撃破から戻る時は1回きり)
        float            animBlend = 1.0f;    // 混ぜる途中(0→1。1なら混ぜていない)
        float            blendTime = 0.25f;   // 今の混ぜに掛ける秒(撃破へは0.1秒)
        float            holdWeight = 0.0f;   // 持つ腕を構えに固定する強さ(0〜1、少しずつ変える)
        int              team = 0;         // 0=攻め(銃の陣営), 1=守り(盾の陣営)
        int              teamSlot = 0;     // 陣営内での番号(スポーン地点・持ち場の割り当てに使う)
        Vector3          pos{};            // 足元の位置(m。y は 0 のまま。浮いている高さは flyHeight)
        Vector3          vel{};            // 歩く速さ(m/秒)
        float            yaw = 0.0f;       // 向き(ラジアン。0=南を向く)
        float            scale = 1.0f;          // 表示スケール
        float            bodyHeight = 1.5f;     // 表示スケール込みの体の高さ(狙う位置・命中判定に使う)
        float            bodyRadius = 0.6f;     // 表示スケール込みの横幅の半分(壁・他Botとの押し合いと命中判定に使う)
        float            groundOffset = 0.0f;   // 表示スケール込みの足元オフセット(ModelCatalog::GroundOffsetForModel)
        float            visualLift = 0.0f;     // 描く時に上下へずらす量(表示スケール込み。体の下端を全員同じ高さへそろえる)
        float            outlinePivot = 0.75f;  // アウトラインを膨らませる中心の高さ(スケール適用前のモデル空間)
        DemoState        state = DemoState::Advance;
        float            stateTimer = 0.0f;     // 今の状態の残り秒(遮蔽物の裏で粘る・拠点に居座る・落ちてから戻るまで)
        int              route = 0;             // 攻め: MapLayout::AttackRouteの番号
        int              waypoint = 0;          // 攻め: 次に向かう経由地点
        bool             dashing = false;       // 攻め: 今の区間をダッシュで移動しているか
        int              target = -1;           // 守り: 迎撃中の相手(m_demoBotsのインデックス)
        float            strafeSign = 1.0f;     // 左右移動の向き
        float            strafeTimer = 0.0f;    // 左右移動の向きを切り替えるまでの残り秒
        float            fireTimer = 1.0f;      // 攻め: 次に撃つまでの残り秒
        float            guardTimer = 0.0f;     // 守り: ガードのON/OFFを切り替えるまでの残り秒
        bool             guarding = false;      // 守り: ガード中か
        float            guardElapsed = 0.0f;   // 守り: ガードを構えてからの経過秒(構えた直後だけパリィになる)
        // 吹っ飛ばし(本編と同じ): 当たるほど%が増え、多いほど遠くへ吹っ飛ぶ。落とし穴・場外へ落ちたら Down になる
        float            pct = 0.0f;            // ふっとび%
        bool             flying = false;        // 吹っ飛んでいる最中か(この間は動けず、撃たない)
        Vector3          flyVel{};              // 吹っ飛ぶ水平の速さ(m/秒)
        float            flyHeight = 0.0f;      // 吹っ飛んで浮いている高さ(m)
        float            flyVy = 0.0f;          // 浮く速さ(m/秒。上向きが+)
        bool             fell = false;          // 落とし穴・場外へ落ちたか(Downの間、沈みながら縮んで見える)
        // 本編と同じルールにするための状態
        bool             hopping = false;       // 吹っ飛んで外周の柵を越えている途中(柵で止めず、場外まで飛ばす)
        float            sinceKnock = 99.0f;    // 最後に%を増やされてからの秒(盾の陣営が拠点で立て直すのに使う)
        float            parryLock = 0.0f;      // 守り: パリィを空振りした後、次のパリィが出ない残り秒(本編のparryWhiffCooldown)
        bool             parriedThisGuard = false; // 守り: 今の構えでパリィが決まったか(決まらずに猶予が過ぎたら空振り)
        float            chargeTimer = 0.0f;    // 攻め: 溜め撃ちを溜めている残り秒(0より大きい間は撃たずに溜める)
        int              chargeTarget = -1;     // 攻め: 溜め撃ちで狙っている相手

        // 参加・退出の演出。「次々にプレイヤーが接続してくる」様子を見せるため、最初は誰もおらず、
        // サイクルに合わせて1人ずつ参加・退出する
        bool             active = false;        // 今マップに参加しているか(参加していないBotは描画も判定もしない)
        float            joinAnim = 0.0f;       // 参加演出の残り秒(光の柱と一緒に上から降りてくる。この間は撃たれない)
        float            leaveAnim = 0.0f;      // 退出演出の残り秒(光の柱と一緒に縮んで消える。この間は撃たれない)

        // 動きを実際のプレイヤーに寄せるための状態
        int              ammo = 6;              // 攻め: 弾倉の残弾(リロードが終わった時・RespawnDemoBot で BalanceConfig::magazineSize へ戻す)
        float            reloadTimer = 0.0f;    // 攻め: リロードの残り秒(この間は撃たず、遮蔽物の裏では顔を出さない)
        float            reactTimer = -1.0f;    // 守り: 向かってくる弾に気付いてからガードを構えるまでの残り秒(-1で未反応)

        // 手の位置(モデル空間。銃・盾を持たせるため)。腕のボーンがあるモデルだけ
        bool             hasHands = false;      // 手の位置が取れたか(取れない時は持ち物を描かない)
        Vector3          handRight{};           // 銃を持つ手
        Vector3          handLeft{};            // 盾を持つ手
        float              guardBlend = 0.0f;  // 盾を構える途中(0=手、1=体の正面)。なめらかに出し入れする
    };
    // CAnimationObject(内部のBoneCombMatrixがNonCopyable)を含むためムーブ/コピー不可。
    // vectorの再確保でムーブが要求されないよう、実体はunique_ptrでヒープに置く
    std::vector<std::unique_ptr<DemoBot>> m_demoBots;

    // 背景の模擬戦の弾1発
    struct DemoBullet
    {
        Vector3 pos{};              // 位置(m)
        Vector3 vel{};              // 速さ(m/秒)
        float   age = 0.0f;         // 飛んでいる秒(BalanceConfig::bulletLifeTime で消える。跳ね返すと0に戻す)
        int     team = 0;           // 今どちらの陣営の弾として飛んでいるか(パリィで跳ね返されると入れ替わる)
        int     owner = -1;         // 撃ったBot(m_demoBotsの番号。パリィで跳ね返された弾は、このBotへ向き直りながら戻る)
        bool    reflected = false;  // パリィ返しの弾か(色を変え、撃った本人へ向き直りながら飛ぶ)
        bool    charged = false;    // 溜め撃ちの大きな弾か(本編と同じく、%も距離も大きく、弾も大きく速い)
    };
    std::vector<DemoBullet> m_demoBullets;

    float m_demoCamSway = 0.0f;   // カメラがマップの周りをゆっくり回る角度(ラジアン)

    void RespawnDemoBot(DemoBot& bot);  // 状態を戻し、自陣のスポーン地点から始めさせる(参加した時・落ちて戻る時・拠点に居座った後)

    // --- 参加・退出のサイクル ---
    // 1対1から始め、出し物の間隔で人数の少ない陣営から1人ずつ参加して、出し物の人数(最大4対4)まで増える。
    // しばらく撃ち合ったら後から来た人から1人ずつ退出し、誰もいなくなったら出し物と顔ぶれを選び直して、また1対1から始める
    enum class CyclePhase { Joining, Full, Leaving };  // 参加していく途中 / 全員そろって見せている / 退出していく途中
    CyclePhase m_cyclePhase = CyclePhase::Joining;
    float m_cycleTimer = 0.0f;                 // 次の参加・退出(または段階の切り替え)までの残り秒
    std::vector<int> m_cycleGunOrder;          // 今回のサイクルで銃の陣営として参加するBotの順番(m_demoBotsのインデックス)
    std::vector<int> m_cycleShieldOrder;       // 同、盾の陣営
    int  m_cycleJoinedGun = 0;                 // 今回のサイクルで参加済みの人数(銃の陣営)
    int  m_cycleJoinedShield = 0;              // 同、盾の陣営
    std::vector<int> m_cycleLeaveOrder;        // 参加した順(退出は後から来た人から)
    void StartDemoCycle();                     // 出し物と顔ぶれを選び直し、1対1で始める
    void JoinDemoBot(int index, int team);     // 1人を参加させる(光の柱と一緒に降りてくる)
    void UpdateDemoCycle(float dt);            // 参加・退出の演出とサイクルを進める(dt は秒)

    // --- 背景の模擬戦の「出し物」。サイクルごとに1つ選び、人数・動き・カメラ・演出を変える
    //     (毎回同じ流れだと、起動するたびに同じ動きに見えるため) ---
    enum class DemoShow
    {
        Gradual,    // 次々参戦!: 1対1から1人ずつ増えて4対4
        Brawl,      // 大乱闘!: 8人が0.35秒おきに次々と降ってきて、すぐに4対4になる
        Duel,       // タイマン!: 1対1だけ。カメラが2人に寄って回る
        Rush,       // 拠点ラッシュ!: 攻め4人が同じルートを走って突っ込む(守りは2人)
        ParryFest,  // パリィ祭り!: 守り4人がパリィしやすく、跳ね返しが飛び交う(攻めは3人)
        Homerun,    // ホームラン祭り!: よく吹っ飛ぶ。落とし穴に落ちると「ホームラン!」
        Count,
    };
    // 出し物ごとの決まり
    struct ShowRule
    {
        const char* title = "";          // 出し物の名前(画面には出さない。コードを読む時の目印)
        int   gunCount = 4;              // 銃の陣営の人数
        int   shieldCount = 4;           // 盾の陣営の人数
        float joinInterval = 3.0f;       // 1人ずつ参加する間隔(秒)
        float holdTime = 45.0f;          // 全員そろってから見せる時間(秒)
        float camRadius = 36.0f;         // カメラが回る半径(m)
        float camHeight = 15.0f;         // カメラの高さ(m)
        float camSpeed = 0.05f;          // カメラが回る速さ(ラジアン/秒)
        bool  camFollow = false;         // true: 参加中の人たちの真ん中を中心に回る(タイマン用)
        // (吹っ飛ぶ距離とパリィの猶予は、出し物ごとに変えない。本編と同じルールで見せるため)
        float chargeChance = 0.12f;      // 攻め: 撃つ時に溜め撃ちを選ぶ確率(ホームラン祭りは多め。溜め撃ちは本編の技)
        float reactMul = 1.0f;           // 守り: 弾に気付いて構えるまでの時間の倍率
        float fireMul = 1.0f;            // 攻め: 撃つ間隔の倍率(小さいほど連射)
        float dashChance = 0.5f;         // 攻め: 区間をダッシュで動く確率
        float coverMul = 1.0f;           // 攻め: 遮蔽物の裏で粘る時間の倍率
        bool  sameRoute = false;         // 攻め: 全員同じルートを通る
        float highlightPct = 70.0f;      // この%以上で吹っ飛んだら見どころカメラで寄る
        float highlightCooldown = 9.0f;  // 見どころカメラの間隔(秒)
    };
    static const ShowRule& RuleFor(DemoShow show);  // 出し物の決まりを引く
    void PickDemoShow();                         // 今回の出し物を選ぶ(前と同じ物は続けない。PGS_TITLE_SHOW で最初の1回を決められる)
    void PickDemoLineup(const ShowRule& rule);   // 顔ぶれ(銃の陣営・盾の陣営に入る人と順番)を選ぶ
    void JoinNextDemoBot(const ShowRule& rule);  // 参加の順番が来た: 1人参加させる
    void LeaveNextDemoBot();                     // 退出の順番が来た: 1人退出させる
    void AgeDemoPopups(float dt);                // 吹っ飛ばしの文字を進め、時間が来たら消す
    DemoShow m_show = DemoShow::Gradual;         // 今の出し物
    DemoShow m_lastShow = DemoShow::Count;       // 前の出し物(同じ物が続かないようにする)
    int   m_showRound = 0;                       // 何回目の出し物か(最初の1回だけ、環境変数で出し物を決められる)
    int   m_rushRoute = 0;                       // 拠点ラッシュで全員が通るルート

    // カメラのカット: 数秒ごとに撮り方を変える。どのカットも同じ角度で回り続け、半径・高さ・中心だけを
    // ばねのようになめらかに寄せるので、カットが変わってもカメラは飛ばずに、すーっと寄ったり上がったりする
    enum class CamShot
    {
        Wide,   // 引き: マップ全体を斜め上から(出し物の始まりはこれ)
        Low,    // 低め: 戦っている所の近くを、低い所から速めに流す
        Bird,   // 俯瞰: 高い所からゆっくり見下ろす
        Close,  // 寄り: 1人を決めて、その人のまわりを回る
        Count,
    };
    CamShot m_camShot = CamShot::Wide;           // 今のカット
    float m_camShotTimer = 0.0f;                 // 今のカットの残り秒
    int   m_camStar = -1;                        // 寄りのカットで追う人(m_demoBotsの番号。-1は決まっていない)
    float m_camTime = 0.0f;                      // カメラのゆらぎに使う秒
    float m_camRadius = 36.0f;                   // 今のカメラの半径(m)
    float m_camHeight = 15.0f;                   // 今のカメラの高さ(m)
    float m_camSpeedMul = 1.0f;                  // 今の回る速さの倍率
    Vector3 m_camFocus{};                        // 今のカメラが回る中心
    float m_camRadiusVel = 0.0f;                 // 半径を寄せる速さ(ばねの動き)
    float m_camHeightVel = 0.0f;                 // 高さを寄せる速さ
    float m_camSpeedVel = 0.0f;                  // 回る速さの倍率を寄せる速さ
    Vector3 m_camFocusVel{};                     // 中心を寄せる速さ
    bool  m_camFocusReady = false;               // m_camFocusを入れたか(最初のフレームは一気に合わせる)
    void PickCamShot(bool establishing);         // 次のカットを選ぶ(establishing=trueなら引きから始める)

    // 参加・退出の光の柱(陣営色、加算合成)
    std::unique_ptr<CCylinderMesh>  m_pillarMesh;
    std::unique_ptr<CMeshRenderer>  m_pillarRenderer;
    CMaterial m_pillarMaterial;

    // 吹っ飛ばした時に出る文字(「+10%」「パリィ!」「ドボン!」など。本編と同じく、当たった所から浮かんで消える)
    struct DemoPopup
    {
        Vector3     pos;          // 出す場所(ワールド座標)
        std::string text;
        unsigned int color = 0;   // 文字の色(ImU32)
        float       age = 0.0f;   // 出てからの秒数
        float       size = 1.0f;  // 文字の大きさの倍率
    };
    std::vector<DemoPopup> m_popups;
    float KnockDemoBot(DemoBot& bot, const Vector3& dir, float addPct, float baseDist);  // 本編と同じ式で吹っ飛ばす(addPct=増やす%、baseDist=基本の距離 m)。実際に増えた%を返す
    int m_demoHudFunctionId = -1;  // Botの%・吹っ飛ばしの文字・紙吹雪の表示(DrawDemoHud)の登録ID(dispose()で解除する)

    // --- ワクワクさせる演出 ---
    float m_sceneTime = 0.0f;   // タイトルを開いてからの秒(ロゴが1文字ずつ落ちてくる登場演出と、デモ起動の自動入室の待ちに使う)
    float m_logoHop = 0.0f;     // ロゴがぴょんと跳ねる強さ(大きく吹っ飛んだ時に1になり、だんだん0へ戻る)
    bool  m_introBurstDone = false;  // ロゴが落ち切った時の紙吹雪を、もう出したか
    // 紙吹雪(画面の上から舞い落ちる色紙)。位置は画面の幅・高さを1とした割合で持つ(窓の大きさが変わっても同じに見える)
    struct Confetti
    {
        float x = 0.0f, y = 0.0f;    // 位置(画面の割合)
        float vx = 0.0f, vy = 0.0f;  // 速さ(画面の割合/秒)
        float rot = 0.0f;            // 回転(ラジアン)
        float spin = 0.0f;           // 回る速さ(ラジアン/秒)
        float size = 1.0f;           // 大きさの倍率
        float life = 0.0f;           // 残りの秒
        unsigned int color = 0;      // 色(ImU32)
    };
    std::vector<Confetti> m_confetti;
    void BurstConfetti(float x, float y, int count, float dirX);  // (x,y)から紙吹雪を出す。dirXは横へ飛ぶ向き(-1〜1)
    void UpdateConfetti(float dt);                                // 紙吹雪を落とし、時間が来た物・画面の下へ出た物を消す(dt は秒)

    // 見どころカメラ: 大きく吹っ飛んだ人へ一瞬寄って、スローにする(試合の見どころを見せる)
    float    m_highlightTimer = 0.0f;     // 残りの秒(1.8秒から減る。0なら普段のカメラ)
    float    m_highlightCooldown = 3.0f;  // 次に寄れるまでの秒(何度も寄ると酔うので間を空ける)
    DemoBot* m_highlightBot = nullptr;    // 寄る相手(Botは最初に作ったまま消さないので、指したままでよい)
    Vector3  m_orbitPos{};                // 普段のカメラの位置(マップのまわりを回る)
    Vector3  m_orbitLook{};               // 普段のカメラの見る所
    void StartHighlight(DemoBot& bot);    // 見どころカメラを始める(待ち時間中なら何もしない)
    float HighlightTimeScale() const;     // 今の時間の速さ(寄っている間はスロー)
    void ApplyHighlightCamera(float dt);  // 普段のカメラと寄るカメラを混ぜて置く(dt は本当の時間の秒)

    // --- UpdateBackgroundDemo の部品 ---
    // Bot 1人がこのフレームでしたいこと
    struct DemoIntent
    {
        Vector3 wish{};           // このフレームで向かいたい速度
        int     faceTarget = -1;  // 体を向ける相手(m_demoBotsの番号。-1なら進行方向)
    };
    // カメラのカットごとの「こうしたい」値(ここへばねのように寄せる)
    struct DemoCamWant
    {
        Vector3 focus{};        // 回る中心にしたい所
        float   radius = 0.0f;  // 回る半径にしたい長さ
        float   height = 0.0f;  // 高さにしたい長さ
        float   speed = 1.0f;   // 回る速さの倍率にしたい値
    };
    // 背景の模擬戦を描く部品(TitleSceneDemo.cpp。DrawBackgroundDemo がこの順に呼ぶ)
    static bool DemoBotWorld(const DemoBot& b, Matrix4x4& out);  // Bot の描く位置・向き・大きさ(描かない時は false)
    void DrawDemoShadowPass();   // 本物の影(太陽から見た深度)
    void DrawDemoArena();        // 空・マップ・空の飾り・足元の丸い影
    void DrawDemoBullets();      // 弾
    void DrawDemoBots();         // Bot(輪郭線と本体)
    void DrawDemoHeldItems();    // 手に持った銃・盾
    void DrawDemoPillars();      // 参加・退出の光の柱
    // Bot 1人の動き(TitleSceneDemoBot.cpp)
    static Vector3 DemoBodyCenter(const DemoBot& b);                  // 体の真ん中(狙う所・弾の出る所)
    static bool    IsDemoPresent(const DemoBot& b);                   // 撃ち合い・押し合いの相手になるか
    static bool    DemoCanSee(const Vector3& from, const Vector3& to); // 壁に遮られずに見えるか
    int  NearestVisibleEnemy(size_t self, float range) const;         // 見えている一番近い敵(いなければ-1)
    void UpdateDemoBot(size_t i, const ShowRule& rule, float dt);     // Bot 1人を1フレーム動かす
    DemoIntent ThinkDemoBot(size_t i, const ShowRule& rule);          // 状態ごとに、向かいたい速度と向く相手を決める
    DemoIntent ThinkAdvance(size_t i, const ShowRule& rule);          // 攻め: ルートに沿って前進
    DemoIntent ThinkHoldCover(size_t i);                              // 攻め: 遮蔽物の裏で顔を出す
    DemoIntent ThinkCapture(size_t i);                                // 攻め: 拠点に居座る
    DemoIntent ThinkGuardPost(size_t i);                              // 守り: 持ち場を見張る
    DemoIntent ThinkIntercept(size_t i);                              // 守り: 近くの攻め手へ詰め寄る
    void UpdateDemoGuard(DemoBot& b, const ShowRule& rule, bool transitioning, float dt);  // 守り: ガードの構え直し・パリィの空振り
    void UpdateDemoRecover(DemoBot& b, float dt);                     // 拠点で立て直す(%が下がる)
    void UpdateDemoFire(size_t i, const ShowRule& rule, bool transitioning, int& faceTarget, float dt);  // 攻め: リロード・溜め撃ち・撃つ
    void FireDemoBullet(size_t i, int enemy, bool charged);           // 1発撃つ
    void AvoidOtherDemoBots(size_t i, Vector3& wish) const;           // 他のBotとぶつからないよう、間を空ける・横へよける
    void CollideDemoBots();                                           // 体のぶつかり: 重なった2人を押し戻す(全員が動いた後)
    void FlyDemoBot(DemoBot& b, float dt);                            // 吹っ飛んでいる間の動き(柵・壁・落とし穴)
    void RingOutDemoBot(DemoBot& b);                                  // 落とし穴・場外に落ちた
    void WalkDemoBot(DemoBot& b, const Vector3& wish, float dt);      // 歩く(壁と落とし穴をよける)
    void TurnDemoBot(DemoBot& b, int faceTarget, float dt);           // 向きを変える
    void AnimateDemoBot(DemoBot& b, float dt);                        // アニメーション・持つ腕・手の位置・盾の構え
    static aiAnimation* PickDemoAnim(const DemoBot& b, CAnimationMeshBlender* mesh, bool& loop);  // 今の状態で流すクリップ
    static void SwitchDemoAnim(DemoBot& b, CAnimationMeshBlender* mesh, aiAnimation* anim, bool loop);  // クリップが変わったら混ぜ始める
    // 弾とカメラ(TitleSceneDemo.cpp)
    void UpdateDemoBullets(const ShowRule& rule, float dt);           // 弾を進め、壁・Bot・ガードに当てる
    void ParryDemoBullet(DemoBullet& bullet, DemoBot& victim);        // パリィで跳ね返す
    void HitDemoBotWithBullet(DemoBullet& bullet, DemoBot& victim, const Vector3& dir, const ShowRule& rule);  // 当たった: %が増えて吹っ飛ぶ
    void UpdateDemoCamera(const ShowRule& rule, float dt);            // カメラのカットを選び、拠点のまわりを回す
    void FindDemoAction(Vector3& action, float& spread) const;        // 戦っている所の真ん中と広がり
    DemoCamWant MakeDemoCamWant(CamShot shot, const ShowRule& rule, const Vector3& action, float spread) const;  // カットごとの撮り方

    // --- 接続フォーム ---
    // 2段階タイトル: 0=ロゴ+「はじめる」だけ(背景のBot対戦を主役にする) / 1=接続フォーム
    int  m_titleStage = 0;
    char m_roomCodeInputBuf[16] = {};   // 合言葉入力欄のバッファ(入れられるのは7文字まで)
    char m_ipInputBuf[128] = {};        // サーバーアドレス入力欄のバッファ
    int  m_titleFunctionId = -1;        // タイトルパネルの登録ID(dispose()で解除するために保持)
    bool m_pendingConnect = false;      // 接続が決まった印(接続のボタン・部屋に入る・F3)。画面の切り替えは次の update() の先頭で行う
    // 「部屋をさがす」。サーバー(アドレスの欄が空ならAzureのサーバー)に、公開の部屋の一覧を聞く・公開の部屋を作ってもらう
    RoomBrowser m_roomBrowser;          // 問い合わせの係(別のスレッドで一瞬だけつなぐ)
    bool m_roomBrowserOpen = false;     // 一覧を開いているか
    bool m_roomCreateAsked = false;     // 公開の部屋を作ってほしいと頼んだ所か(答えが来たらその部屋に入る)

    // --- オプション(ニックネーム・陣営) ---
    bool m_optionsOpen = false;                 // オプションの窓を開いているか
    char m_nicknameEditBuf[16] = {};            // ニックネームの入力欄のバッファ
    bool m_nicknameEditBufInitialized = false;  // 入力欄へ GameSession の今の名前を入れたか(最初に開いた時に1回だけ入れる)
    int  m_optionsFunctionId = -1;      // オプションパネルの登録ID(dispose()で解除するために保持)

    bool m_howToPlayOpen = false;       // 「はじめ方」(始めるまでの手順)を開いているか
    bool m_controlsOpen = false;        // 「遊び方」(操作の一覧。ロビーと同じ)を開いているか
    bool m_rulesOpen = false;           // 「ルール」(勝ち方・ふっとび%などの決まり)を開いているか

    // --- モデル選択(前へ・次へで見本を切り替える。ロビーでも選び直せる) ---
    bool m_modelSelectOpen = false;              // モデル選びを開いているか(開いている間は背景の模擬戦の代わりに見本を出す)
    std::vector<std::string> m_modelCandidates;  // 選べるモデルID一覧("カテゴリ/名前")
    int  m_modelSelectIndex = 0;                 // m_modelCandidates内の現在プレビュー中インデックス
    CAnimationObject m_modelPreviewAnimator;     // プレビュー用のアニメーター
    std::string m_modelPreviewLoadedId;          // 今アニメーターにセットしているモデルID(切替検出用)
    float m_modelPreviewSpin = 0.0f;             // プレビューモデルの回転角(ラジアン)。正面から1周ぐるっと見せる。モデル切替で0に戻す
    int  m_modelSelectFunctionId = -1;           // モデル選択パネルの登録ID(dispose()で解除するために保持)
};

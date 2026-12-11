#pragma once
// 対戦の画面(GameScene)のクラスの宣言。ロビー・練習・試合の3つの場面を、サーバーとの接続を保ったまま1つのシーンで受け持つ。
// 中身(メンバー関数の定義)は役目ごとに GameScene*.cpp へ分けてある(例: 弾は GameSceneBullets.cpp、カメラは GameSceneCamera.cpp)。
// どの .cpp もこのヘッダーを GameScenePch.h 経由で読むので、宣言の横のコメントで「何をするか・いつ呼ばれるか」が分かるようにしている
#include "../../system/Network/NetworkClient.h"   // WinSock2.hを他のWindows系ヘッダーより先に読み込む
#include "../../system/Network/LatencyLog.h"  // 往復時間の集計とCSVへの記録
#include "../../system/Network/NetQuality.h"  // 回線が悪い時の原因の見立て
#include "../../system/Network/NetTrace.h"  // 画面どうしの食い違いを測る記録(--net-trace)
#include "../ArenaView.h"  // マップの見た目(タイトルと共通)
#include "../../../shared/BombRoll.h"  // 爆弾積み木を転がす計算(サーバーの審判と同じ式)
#include <memory>
#include <vector>
#include <string>
#include <unordered_map>
#include "../../system/SceneCore/IScene.h"
#include "../../system/GameSystems/camera.h"
#include "../../system/Rendering/CBoxMesh.h"
#include "../../system/Rendering/CCylinderMesh.h"
#include "../../system/Rendering/CMeshRenderer.h"
#include "../../system/Rendering/CMaterial.h"
#include "../../system/Rendering/CParticle.h"
#include "../../system/Rendering/CSphereMesh.h"
#include "../../system/Rendering/SkyDome.h"
#include "../../gameobject/Player.h"
#include "../../gameobject/HumanController.h"
#include "../../gameobject/DemoBotController.h"
#include "../../system/Rendering/CStaticMesh.h"
#include "../../system/Rendering/CStaticMeshRenderer.h"
#include "../../system/Animation/CAnimationMeshBlender.h"
#include "../../system/Animation/CAnimationObject.h"
#include "../../system/GameSystems/collision.h"
#include "../../system/GameSystems/MapLayout.h"
// ImGuiの型(ImVec2・ImU32・ImDrawList)。宣言の中で使っているので、ほかのヘッダーの読み込み順に頼らず、ここで読む
#include "../../system/imgui/imgui.h"

struct STYLE;  // 見た目の値(中身は renderer.h。F1 の見た目のタブの部品が参照で受け取るだけなので、前方宣言で足りる)
namespace HeldItemView { struct HandRig; }  // モデルごとの持ち方(中身は HeldItemView.h。アニメの部品が参照で受け取るだけなので、前方宣言で足りる)

// 対戦の画面。SceneManager が作り、init → 毎フレーム update・draw → dispose の順に呼ぶ。
// 自分のキャラ(m_player)の操作・カメラ・弾・吹っ飛ばし・アイテム・HUD を動かし、サーバー(m_network)と状態や合図をやりとりする。
// 試合中に審判ありのサーバーへつないでいる時は、当たりや決着をサーバーの合図に従い、自分の画面では見た目だけを動かす(RefereeOn)
class GameScene : public IScene
{
public:
    void init() override;                // シーンに入った時に1回だけ: モデル・マップ・HUDの登録・サーバーへの接続(GameScene.cpp)
    void update(uint64_t delta) override;  // 毎フレーム: 入力→自分の移動→アニメ・カメラ→試合の進み→届いた合図→弾→送信。delta は前のフレームからの時間(マイクロ秒)
    void draw(uint64_t delta) override;    // 毎フレーム、update の後: 影の深度→空とマップ→足元の影→キャラ→光の柱→持ち物→パーティクル・弾・爆発の順に描く(GameSceneDraw.cpp)
    void dispose() override;             // シーンを抜ける時: 切断の合図を送り、HUD・F1のタブの登録を外し、通信を閉じる

private:
    // シーンの中の3つの場面。サーバーとの接続を保ったまま、暗転を挟んで行き来する(StartPhaseTransition)。
    // LobbyMenu(既定): メニュー画面。キャラはロビーのステージに立っているだけで、動かせない
    // Practice: マップを自由に動いて撃ち合える練習。試合の勝ち負けは数えない。「練習へ」ボタンで入る
    // Match: 拠点を取り合う本番の試合。ホストが試合開始を押すと、暗転を挟んで全員が入る
    enum class GamePhase { LobbyMenu, Practice, Match };

    // ---- 画面表示(HUD)。init()でDebugUI::RegisterHudFunctionに登録し、毎フレームDebugUI::Render()が登録順に呼ぶ ----
    // (init()は「何を登録するか」だけを並べ、描く中身はこの名前の付いた関数に置く)
    void DrawLobbyMenu();      // ロビーの画面(設定・練習へ・準備OK/試合開始・仲間と敵の一覧)と、練習中の「ロビーに戻る」
    // ---- DrawLobbyMenu の部品(札ごとに分けた。GameSceneLobbyHud.cpp) ----
    // ロビーの名簿の1人分(MakeLobbyFrame が自分と届いた全員の状態から作る)
    struct LobbyEntry
    {
        int id;                 // プレイヤーID
        std::string nickname;   // ニックネーム
        std::string modelId;    // 選んだモデル("カテゴリ/名前")
        int team;               // 陣営(PlayerTeamのint)
        bool isReady;           // 準備OKか
        long long epoch;        // 接続した時刻(エポックからのms。ホストの決め方に使う)
        bool isSelf;            // 自分か
        bool isPracticing;      // 練習中か
        int pingMs;             // サーバーまでの往復時間(ms)
    };
    // ロビーの札を置くのに要る値(毎フレーム MakeLobbyFrame で作り、札を描く関数へ順に渡す)。
    // 後の札は、先に置いた札の端(topBarBottom など)を見て場所を決める
    struct LobbyFrame
    {
        float W = 0.0f, H = 0.0f;          // 画面の幅・高さ
        float dt = 0.0f;                   // 前のフレームからの秒(名簿のカードを広げる動きに使う)
        float lobbyFontScale = 1.0f;       // ロビーだけの文字の倍率
        float ui = 1.0f;                   // ピクセルの値に掛ける倍率
        float margin = 0.0f;               // 画面の端からの余白
        std::vector<LobbyEntry> roster;    // 自分+相手の名簿(自分が先頭)
        int minId = 0;                     // ホストのID
        bool isHost = false;               // 自分がホストか
        int guestCount = 0;                // 自分以外の人数(観戦の人も入れる。部屋にいる人数を出すのに使う)
        int myTeam = 0;                    // 自分の陣営
        float topBarBottom = 0.0f;         // 左上の帯の下の端(DrawLobbyTopBar が書く。名簿はここから並べる)
        float gearRight = 0.0f;            // 左上の帯の右の端(DrawLobbyTopBar が書く。上の真ん中の札はこれより右)
        float startPanelTop = 0.0f;        // 右下の開始ボタンの上の端(DrawLobbyStartPanel が書く。右の名簿はこれより上)
    };
    void DrawPracticeBar();                          // 練習中、上の「練習中」の札と「ロビーに戻る」
    LobbyFrame MakeLobbyFrame();                     // 画面の大きさ・倍率・名簿・ホストか
    static ImGuiWindowFlags LobbyPanelFlags();       // ロビーの札の窓の設定
    static void BeginLobbyPanel(const LobbyFrame& f, const char* id, ImVec2 pos, ImVec2 pivot, bool autoResize);  // 札を始める
    static void EndLobbyPanel();                     // 札を終わる
    void DrawLobbyTopBar(LobbyFrame& f);             // 左上: 設定・キャラ・遊び方・ルール・戦績
    void DrawLobbyRoomInfo(const LobbyFrame& f);     // 上の真ん中: 合言葉・人数・ホストか
    void DrawLobbyPracticeButton(const LobbyFrame& f);  // 右上: 練習へ
    void DrawLobbyStartPanel(LobbyFrame& f);         // 右下: 準備完了 / 試合開始
    void DrawLobbyRoster(const LobbyFrame& f);       // 左右: 陣営を変えるボタンと名簿
    // 名簿の1人分のカード(返すのは高さ)
    float DrawLobbyBanner(const LobbyFrame& f, const LobbyEntry& e, float x, float y, float pivotX, bool isAlly, bool oneLineRows);
    // DrawLobbyBanner の部品
    static std::string BannerModelName(const std::string& modelId);  // 「カテゴリ/名前」から名前だけ
    void DrawBannerTopLine(const LobbyEntry& e, const ImVec4& teamCol, bool entryIsHost, bool oneLineRows, float w, float ui);  // 1行目
    void DrawBannerStatus(const LobbyEntry& e, bool entryIsHost);                        // 2行目: 今の状態
    void DrawBannerExpanded(float anim, bool isAlly, const std::string& modelName);       // 広げた所
    // 名簿の列の見出し(「仲間 GUN 2人」など。返すのは高さ)
    float DrawLobbyColumnHeading(const LobbyFrame& f, const char* id, float x, float y, float pivotX, int team, bool showRelation);
    void DrawNetPanel();       // F4の「通信」パネル(サーバーと相手ごとの往復時間・ゆらぎ・ロス率)
    void DrawLobbyOptions();   // ロビーの「オプション」パネル(ニックネーム・陣営・操作の設定・タイトルに戻る)
    // オプションとロビーの窓の部品(GameSceneLobbyHud.cpp)
    void DrawRoomCodeRejectedNotice();   // 「合言葉が違います」の案内(タイトルに戻るボタン)
    void DrawLobbySidePanels();          // 遊び方・戦績・キャラ・ルールの窓(ロビーにいる間だけ)
    void OpenLobbyPanelsOnFirstVisit();  // 初めてロビーに来た時に、遊び方(または PGS_LOBBY_PANEL のパネル)を開く
    void DrawOptionsNickname();          // ニックネーム
    void DrawOptionsTeam();              // 陣営
    void DrawOptionsPad();               // パッド(視点の速さ・振動)
    void DrawOptionsHints();             // ヒントを出すか
    void DrawOptionsLag();               // 擬似遅延(ホストだけが決める)
    void DrawOptionsFooter();            // タイトルに戻る・閉じる
    void DrawPhaseCover();     // ロビー/練習/試合を切り替える時の暗転(フェード)
    void DrawOutcomeBanner();  // 出来事の文字(パリィ・ガード・ヒット・撃破・決着など。ShowOutcomeBanner で出す)を画面の上に大きく出す
    void DrawBaseHud();        // 拠点の制圧ゲージと試合の残り時間(画面の上の真ん中)と、拠点の中にいる時の「制圧中 / 阻止中」
    void DrawStatsHud();       // 左上の自分の板(ふっとび%)と、右下の装備パネル(ダッシュ・突進)
    void DrawNameTags();       // キャラの頭の上のニックネーム
    // 名札の部品(GameSceneNameTags.cpp)。1フレーム分の、名札どうしで同じに使う値
    struct NameTagFrame
    {
        Matrix4x4   viewProj;          // 世界の位置→画面の位置
        float       W = 0.0f;          // 画面の幅
        float       H = 0.0f;          // 画面の高さ
        ImDrawList* dl = nullptr;      // 描く先(HUDより手前)
        ImFont*     font = nullptr;    // 名前の文字
        float       fontSize = 0.0f;   // 名前の文字の基準の大きさ(HUDの配置の倍率込み)
    };
    // 1人分の名札の置き場所(DrawNameTag が名前の位置を決め、%・アイテム・武器の部品がその周りに描く)
    struct NameTagPlate
    {
        ImVec2 pos;           // 名前の文字の左上
        ImVec2 ts;            // 名前の文字の大きさ
        float  sx = 0.0f;     // 頭の上の画面のx(札の真ん中)
        float  fs = 0.0f;     // 名前の文字の大きさ(距離で変えた後)
        float  alpha = 1.0f;  // 濃さ(遠いほど薄い)
    };
    void DrawReconnectNotice();  // 「サーバーとの接続が切れました」の知らせ
    void DrawLobbyStageTags();   // ロビーの舞台に並んだ人の名前の札・準備OK・ホストの印
    void DrawNameTag(const NameTagFrame& f, const Vector3& footPos, float modelHeight, const std::string& rawName, int team, int heldWeapon, int weaponFlags, float knockPct, bool dizzy);  // 1人分の名札
    void DrawNameTagPct(const NameTagFrame& f, const NameTagPlate& p, float knockPct);                // ふっとび%(名前の右)
    void DrawNameTagItem(const NameTagFrame& f, const NameTagPlate& p, int weaponFlags);              // 効いているアイテム(名前の下)
    void DrawNameTagDizzy(const NameTagFrame& f, const NameTagPlate& p);                              // 目を回している星(頭の上)
    void DrawNameTagWeapon(const NameTagFrame& f, const NameTagPlate& p, int heldWeapon, int weaponFlags);  // 持っている武器(名前の左)
    void DrawReticle();        // 銃を持っている間の照準(画面の真ん中。練習・試合で生きている時だけ)
    // DrawReticle の部品(s は HUD の大きさの倍率)
    void DrawReticleCross(ImDrawList* drawList, ImVec2 center, float s);  // 丸い粒の十字と真ん中の点
    void DrawChargeRing(ImDrawList* drawList, ImVec2 center, float s);    // 溜め撃ちの輪
    void DrawArcPreview(ImDrawList* drawList, float s);                   // 曲射の弾の飛ぶ道と落ちる所
    void DrawStateHud();       // 練習・試合中の自分の様子(ガードの演出・盾の耐久・パリィの受付・復活までの秒数・弾の数・武器スロット。下の部品を順に呼ぶ)
    // DrawStateHud の部品(呼ぶ順番 = 重なる順番。後に呼ぶ物ほど手前)
    void DrawGuardEdgeFx();            // ガード中、画面の四辺を盾の色でにじませる
    void DrawStatusTags();             // 右上の札(AUTO PLAY・SPEED xN)
    void DrawFirstPersonShield();      // 一人称の盾(盾を持つと画面下に控え、ガードでせり上がる。盾越しの一人称の時だけで、肩越しの既定では出さない)
    void DrawParryFlash();             // パリィが決まった瞬間、画面が一瞬白く光る
    void DrawScreenSparks();           // ブロック/パリィの火花
    void DrawShieldGauge();            // 盾の耐久
    void DrawGuardIcon();              // 盾アイコン(パリィ受付・盾破壊のリング)
    // DrawGuardIcon の部品(c=アイコンの真ん中、ringRadius=輪の半径(ピクセル)、ringRatio=輪の満ち具合(0〜1)、s=倍率、time=点滅に使う時刻(秒))
    enum class GuardHud { None, Ready, Guard, Parry, Broken };  // 盾アイコンで出す状態
    GuardHud PickGuardHud(bool isShield, bool preview, float time, float& ringRatio);  // どの状態を出すか(輪の満ち具合も返す)
    void DrawGuardIconBroken(ImDrawList* dl, ImVec2 c, float ringRadius, float ringRatio, float s, float time);  // 盾破壊中
    void DrawGuardIconParry(ImDrawList* dl, ImVec2 c, float ringRadius, float ringRatio, float s, float time);   // パリィ受付中
    void DrawGuardIconReady(ImDrawList* dl, ImVec2 c, float ringRadius, float s, bool guarding);                // ガード中・構え
    void DrawRespawnCountdown();       // 復活までの秒数
    void DrawAmmoCount();              // 弾数とリロード
    void DrawIncomingBulletMarkers();  // 自分へ向かってくる敵の弾の印
    void DrawWeaponSlots();            // 左下の武器スロット(銃と盾)
    // 武器スロットの部品。枠どうしで同じに使う値(DrawWeaponSlots が1フレームに1回作る)
    struct WeaponSlotFrame
    {
        ImDrawList*    dl = nullptr;            // 描く先(一番手前)
        ImFont*        displayFont = nullptr;   // 英数字の文字
        ImFont*        jpFont = nullptr;        // 日本語の文字(得意技の名前)
        float          s = 1.0f;                // 画面の大きさに合わせる倍率
        bool           padHints = false;        // パッドで遊んでいるか(キーの代わりにパッドのボタンを出す)
        Player::Weapon held = Player::Weapon::Gun;       // 今持っている武器
        Player::Weapon specialty = Player::Weapon::Gun;  // 陣営の得意な武器
        float          switchProgress = 1.0f;   // 持ち替えの進み具合(1なら持ち替えていない)
    };
    void DrawWeaponSlot(const WeaponSlotFrame& f, Player::Weapon weapon, const char* key, ImU32 color, ImVec2 p0, ImVec2 p1, float size);  // 枠1つ
    void DrawWeaponSlotInfo(const WeaponSlotFrame& f, Player::Weapon weapon, ImVec2 c, float infoY, float size, ImU32 slotBoard, float alpha);  // 枠の下の残弾・盾の耐久
    void DrawWeaponSkillChips(const WeaponSlotFrame& f, Player::Weapon weapon, ImU32 color, ImVec2 c, ImVec2 p0, ImVec2 p1);  // 得意技の札
    void DrawHitMarker();              // 自分の弾が当たった時の×印

    // ---- F1のデバッグタブの中身(RegisterDebugTabs で登録し、F1の窓を開いている間だけ毎フレーム呼ばれる。ImGui::Begin/Endは呼ばない。Debug フォルダの GameSceneDebug*.cpp) ----
    void DebugTabCamera();         // 「カメラ」: 感度・反転・距離・壁よけ・上下の範囲・体の向き
    void DebugTabCollision();      // 「当たり判定」: 判定の箱の表示・触れている相手・受信の様子
    void DebugTabBulletLook();     // 「弾の見た目」: 弾の大きさと色
    void DebugTabDemo();           // 「デモ」: このウィンドウのキャラをBotに動かしてもらう
    void DebugTabBalance();        // 「バランス」: 数値の調整
    void DebugTabPracticeDummy();  // 「練習ダミー」: 練習で撃ってくるダミーの設定
    void DebugTabMap();            // 「マップ」: マップの大きさと人数での段階分け
    void DebugTabLook();           // 「見た目」: 陰影・空・霧・模様・ライト・カメラ
    // F1 のデモ・マップのタブの見出しごとの部品(inMatch=試合中か。試合中はルールを変えられないようにする)
    void DebugDemoBotMode();  void DebugDemoTimeScale();  void DebugDemoSkipMatch();
    void DebugDemoTryEffects();  void DebugDemoThisWindow();  void DebugDemoBotStrength();
    void RebuildLobbyMap();   // 今の大きさでマップを作り直して、自分をスポーン位置へ戻す
    void DebugMapLobbySize(bool inMatch);  void DebugMapRespawn();  void DebugMapPlayerTiers();  void DebugMapBaseScaling();
    void DebugMapPerSize(MapLayout::MapSize current, bool inMatch);
    // F1 のバランス・見た目のタブの見出しごとの部品(style=書き換える見た目の値、changed=値を変えたら true にして、まとめて反映させる)
    void DebugBalanceShield();  void DebugBalanceGun();  void DebugBalanceKnock();  void DebugBalanceBlast();
    void DebugBalanceItems();   void DebugBalanceDash(); void DebugBalanceBase();   void DebugBalanceNetwork();
    void DebugBalanceModelHitbox();
    void DebugLookPreset(STYLE& style);
    void DebugLookDrawing();
    void DebugLookToyBox(STYLE& style, bool& changed);
    void DebugLookPattern(STYLE& style, bool& changed);
    void DebugLookToon(STYLE& style, bool& changed);
    void DebugLookSky(STYLE& style, bool& changed);
    void DebugLookLight();
    void DebugLookCamera();
    void DebugTabFeel();           // 「手応え」: 揺れ・反動・ヒットマーカー・火花の強さ
    void DebugTabTeamScaling();    // 「人数補正」: 想定人数での実際の値と目安
    void DebugTabAnimation();      // 「アニメーション」: クリップを選んでループ再生して確かめる

    // ---- init()の部品(準備することごとに分けた。呼ぶ順番はinit()を見る。GameScene.cpp) ----
    void ReadDevEnvFlags();      // 開発用の環境変数(PGS_SHOW_HITBOX・PGS_HUD_PREVIEW)
    void CreateShaders();        // 3Dモデル用のシェーダー(スキン無し・スキン有り)
    void LoadMyModel();          // 自分が選んだモデルと、練習ダミーのアニメーター
    void CreateMyPlayer();       // 操作キャラ・調整値・マップの大きさ・スポーン位置
    void RecordMyConnectTime();  // ロビーのホスト判定に使う、自分の接続時刻
    void CreateEffectAssets();   // 光の柱・ダミー・陣営の縁取り・盾の光・足元の輪・爆発・アイテム・パリィの光
    void RegisterDebugTabs();    // F1 の調整の窓のタブを登録する(登録した順に並ぶ)
    void RegisterHuds();         // 画面表示(HUD)を登録する(登録した順に描く。後ほど手前)
    void ConnectToServer();      // サーバーへつなぐ(見つからなくてもオフラインで続ける)

    // ---- update()の段階(どれも毎フレーム1回。呼ぶ順番はupdate()を見る) ----
    // このフレームでゲームを進める時間(マイクロ秒)を返す。倍速・パリィのヒットストップ・決着のスローをかける。
    // delta=実際に過ぎた時間(マイクロ秒)、realSeconds=同じ物を秒で(ヒットストップと決着後の残り時間は実時間で減らす)
    uint64_t ScaleFrameTime(uint64_t delta, float realSeconds);
    void UpdateCursorAndInput();                     // Escでカーソルを出し入れ・操作を受け付けるか・視点の速さ・ホイールの持ち替え・Tabの戦績表
    void HandleDebugKeys();                          // F1(調整の窓)・F2(当たり判定の箱)・F4(通信パネル)
    void HandleLobbyKeys();                          // ロビーの準備OK(Space)・試合開始(Enter)をキー・パッドでも
    void UpdateDemoAutoStart(float realSeconds);     // デモ起動の自動試合開始(--demo-autostart)
    void UpdateMyCharacter(uint64_t delta, float deltaSeconds);  // 自分のキャラを動かす(デモBot・見上げの範囲・移動・突進・動きの音)
    void ApplyReceivedEvents();                      // 届いた合図(切断・他の人の弾・盾・パリィ・撃破・吹っ飛ばし)を反映する
    void UpdateParticles(float deltaSeconds);        // パーティクルを進め、寿命が切れた物を取り除く
    void RemoveExpiredBullets();                     // 寿命が切れた弾・サーバーが消した弾を取り除く
    void UpdateAnimations(float animDeltaSeconds);   // 自分と相手全員のアニメーションを進める(animDeltaSeconds=倍速・ヒットストップをかけた後の秒)
    // 1人分のアニメーションを選んで進める(相手のモデルは初めて見た時にここで読む)。
    // flying=吹っ飛んでいる途中か、guarding=盾を構えているか、heldWeapon=持っている武器(0=銃, 1=盾)
    void DriveOneAnimation(int playerId, const std::string& modelId, bool isAlive, bool isSelf, int heldWeapon, bool flying, bool guarding, float animDeltaSeconds);
    void CheckMatchStartSignal();                    // 試合開始の合図を探し、見つかったら暗転を挟んで試合へ(ホストが押した時は人数とルールを送る)
    void UpdateDefenderRecover(float deltaSeconds);  // 盾の陣営が拠点の中でしばらく吹っ飛ばされずにいると、ふっとび%が少しずつ下がる
    void UpdateReconnect(float realSeconds);         // サーバーとの接続が切れたら、つなぎ直す(1秒後から3秒ごと。realSeconds=実時間の秒)
    void SpawnRemoteBullets();                       // 他の人が撃った弾(発射の合図)を、自分の画面にも出す
    void ApplyShieldHitEvents();                     // 盾で受けた合図(ブロック)を、自分の盾の耐久と演出に反映する
    void ApplyParryEvents();                         // パリィの合図を、戦績・演出・ご褒美(盾の耐久が戻る。%を減らす量 parryRewardHeal は既定0)に反映する
    void UpdateDustTrails(float deltaSeconds);       // 突進・ダッシュしている人の足元の土煙
    void SendMyState();                              // 自分の状態と、このフレームの合図をサーバーへ送る(update の最後)

    // ---- draw()の段階(GameSceneDraw.cpp。描く順番は draw() を見る) ----
    void DrawArena();           // 空・マップ・空の飾り・ロビーのステージ・置いてあるアイテム
    void DrawBlobShadows();     // キャラの足元の丸い影
    void DrawCharacters();      // 自分・相手・練習のダミー(手に持つ物は m_heldItemDraws に集める)
    void DrawSelf();            // 自分のキャラ(一人称寄りの時・カメラが寄りすぎた時は描かない)
    void DrawRemotePlayers();   // 相手のキャラ(そのフェーズで見える人だけ)
    void DrawPracticeDummy();   // 練習のダミー
    void DrawHeldItems();       // 手に持った銃・盾
    void DrawCollisionBoxes();  // F2: 当たり判定の箱
    void DrawParticles();       // パーティクル(加算合成)
    void DrawBullets();         // 弾(飴玉)
    // キャラに重ねる一回り大きい殻(縁取り・パリィの光・アイテムの光)
    bool CharacterShellsVisible() const;  // 縁や光を出すか(試合・練習の間だけ)
    // 体の真ん中を中心に grow 倍ふくらませた行列(殻を描く場所)
    static Matrix4x4 ShellWorld(const Matrix4x4& baseWorld, float modelHeight, float modelScale, float grow);
    void DrawGlowShell(CAnimationObject& anim, const Matrix4x4& shellWorld, const Color& emission);  // 加算合成の光る殻
    void DrawTeamOutline(CAnimationObject& anim, const Matrix4x4& baseWorld, int team, float modelHeight, float modelScale);  // 陣営の色の縁取り
    void DrawParryAura(CAnimationObject& anim, const Matrix4x4& baseWorld, int playerId, float modelHeight, float modelScale);  // パリィ受付中の光
    // アイテムが効いている間の光(remainsは自分の時だけ、種類ごとの残り秒。相手はnullptr)
    void DrawItemAura(CAnimationObject& anim, const Matrix4x4& baseWorld, int weaponFlags, const float* remains, float modelHeight, float modelScale);

    // ロビーの集まり具合(試合開始のキー操作とデモの自動開始で同じ数え方を使う)
    struct LobbyReadiness
    {
        bool isHost = true;   // 自分がホスト(一番早く入った人)か
        int guests = 0;       // 自分以外の、遊ぶ人(観戦でない人)の人数
        int readyGuests = 0;  // そのうち準備OKの人数
        int players = 0;      // 遊ぶ人の人数(自分も入れる。観戦の人は数えない)
        bool CanStart() const { return players >= 1 && readyGuests >= guests; }  // 試合を始められるか(遊ぶ人が1人以上いて、全員が準備OK)
    };
    LobbyReadiness CountLobbyReadiness();  // 今のロビーの集まり具合を数える(GameSceneLobby.cpp)
    std::string SpectatorNames(int maxNames);  // 観戦の人の名前を「・」でつないだ物(ロビーの上の札と Tab の表。GameSceneLobby.cpp)

    void UpdateCamera(uint64_t delta);  // 毎フレーム、自分の視点の角度と場面に合わせてカメラの位置を決め直す(下の段階を順に呼ぶ)
    void LogCameraForCheck(float deltaSeconds, const Vector3& cameraPos, const Vector3& lookat);  // 確かめ用: 環境変数 PGS_CAM_LOG の時だけ、カメラを毎フレーム CSV へ書く
    // ---- UpdateCamera の段階(GameSceneCamera.cpp) ----
    void UpdateLobbyCamera();                          // ロビー: ステージに並んだ人を正面から映す固定カメラ
    void UpdateGuardFx(float deltaSeconds);            // ガードしている感(盾の押し込みと画面のふちの色)
    void UpdateFirstPersonBlend(float deltaSeconds);   // ガード中は肩越し(または盾越しの一人称)へなめらかに寄せる(m_cameraBlend。突進中は寄せない)
    float CameraArmLength(float deltaSeconds);         // カメラの腕の長さ(m。ガードで寄ると短く、吹っ飛ぶと少し長く)
    // 回り込みの中心を肩の上へずらす(右が狭ければ左肩)。返すのはずらした後の中心
    Vector3 ApplyShoulderOffset(Vector3 focusPoint, float yaw, const Vector3& backDirection, float currentDistance, float deltaSeconds);
    void UpdateCameraFov(float deltaSeconds);          // 視野角(ガードで少し狭め、突進・ダッシュ・吹っ飛びで少し広げる)
    // 壁よけ(後ろが壁なら腕を起こす・なめらかに寄せる・寄ったら持ち上げる)。返すのはカメラの位置
    Vector3 SolveCameraAgainstWalls(const Vector3& focusPoint, float yaw, const Vector3& backDirection, float currentDistance, float deltaSeconds);
    float UpdateLandingDip(float footY, float deltaSeconds);  // 着地した時の沈み(footY=足元の高さ(m)。返すのは沈ませる量(m))
    void ApplyIntroShot(Vector3& cameraPos, Vector3& lookat, float deltaSeconds);  // 試合開始の演出のカメラ
    void ApplyFallShot(Vector3& cameraPos, Vector3& lookat, const Vector3& backDirection);  // 落ちた時のカメラ
    void UpdateSelfModelVisibility(const Vector3& cameraPos, float deltaSeconds);  // 寄りすぎたら自分のキャラを透かす・隠す
    void CreateWorld();              // 地面・壁・遮蔽物の当たり判定の箱を、今のマップの配置(MapLayout)から作り直す
    // マップの大きさを切り替え、壁・遮蔽物・拠点を作り直す(試合開始の暗転の中、またはF1の「マップ」タブから)
    void ApplyMapSize(MapLayout::MapSize size);
    // 自分のスポーン枠の番号。同じ陣営のプレイヤーを接続した順(同時刻ならID順)に並べた時の自分の位置。
    // 全員が同じ情報から同じ結果を出せるので、同じ枠に2人が重なることが無い
    int  MySpawnSlot();
    void CreateBase();               // 拠点の中心と半径をマップの配置から取り、マップの見た目(m_arena)を作り直す
    // F2の当たり判定の箱の見た目を返す(無ければ作って覚えておく)。キーはモデルID(モデルごとに大きさが違うため)。
    // "#body"・"#head" は弾の当たりの体・頭の箱、"#wallhead|モデルID" は壁とぶつける頭の箱
    CMeshRenderer* GetCollisionBoxVisual(const std::string& modelId);
    void CheckCollision();           // 自分の体とマップ・ほかの人・爆弾積み木の当たり判定と押し出し(毎フレーム)
    // 当たったOBB(壁でも他プレイヤーでも)から自分を押し出す。回転を考慮した分離軸(SAT)で一番浅い向きへ押すので、
    // 回転の無い壁からY軸回転したプレイヤーまで同じ関数で扱える
    void ResolvePushBack(const PGS::GE::Collision::BoundingBoxOBB& moverOBB, const PGS::GE::Collision::BoundingBoxOBB& blockOBB, bool isWall = false);  // isWall=壁・遮蔽物・爆弾積み木(上へは押し出さず、吹っ飛んでぶつかったら跳ね返る)
    void CreateParticleAssets();     // パーティクル用の共有メッシュ・マテリアルを生成する
    void SpawnDisconnectBurst(const Vector3& position);  // 切断演出: 指定位置に、ランダムな形(ハート・星・花など)のパーティクルを弾けさせる
    void CreateBulletAssets();       // 弾用の共有メッシュ・マテリアルを生成する
    void SpawnBullet();              // 自分の弾を1発、銃口から狙った向きへ出す(撃った瞬間に1回。発射の合図も予約する)
    void CheckBulletCollisions();    // 全部の弾の当たり判定(地形・爆弾積み木・相手・自分)。消える弾はここで消す
    // 弾の移動と当たり判定。倍速で1フレームの進みが大きくなっても薄い壁や体をすり抜けないよう、1/60秒以下に刻んで進める
    void StepBullets(float deltaSeconds);
    // パリィで跳ね返されて発射者へ戻る弾と、跳ね返されていない普通の弾(だれが撃った物でも)が当たったら両方消す(相殺)。
    // 弾同士は速いので、このフレームの動きを線で見て、一番近づく瞬間の距離で判定する(すれ違いの見逃しを防ぐ)
    void CancelParriedBullets(float deltaSeconds);

    void ShowOutcomeBanner(const std::string& text, float r, float g, float b);  // 出来事の文字を画面の上の真ん中に一定時間大きく出す(r,g,b=文字の色 0〜1)
    void OnGuardImpact(bool parry);                      // 自分がブロック/パリィした瞬間の手応え(カメラの揺れ・画面の火花・画面下の盾の押し下げ)
    void OnMyBulletResult(const std::string& outcome);   // 自分の弾が相手に当たった瞬間の手応え(ヒットマーカー。outcomeは"Hit"/"Block"/"Parry")
    void UpdateFeedback(float deltaSeconds);             // 揺れ・反動・火花・ヒットマーカー・画面下の盾のせり上がりを時間経過で更新する
    void UpdatePracticeMode(float deltaSeconds);  // 練習ダミーの発射の間隔を数え、時間が来たら自分へ向けて1発撃つ(当たりは弾の判定で調べる)
    void UpdateBaseCapture(float deltaSeconds);   // 拠点の制圧ゲージ・試合の残り時間を進め、勝敗を決める(下の①〜③のどれか1つを使う)
    // 拠点の制圧の部品(GameScenePhase.cpp)
    void FollowHostBackToLobby();                                           // 決着後、ホストが先にロビーへ戻ったら一緒に戻る
    bool IsInBase(const Vector3& pos) const;                                // 拠点の中にいるか
    void CountPlayersInBase();                                              // 拠点の中の人数を陣営ごとに数える
    void UseServerCaptureJudgment();                                        // ① サーバーの審判の値を使う
    bool FollowHostCaptureJudgment(float deltaSeconds, bool playersCanMove);  // ② ホストの値を使う(ホストがいれば true)
    static float CaptureRatePerSecond(int gunCountInZone, int shieldCountInZone);  // 制圧ゲージが1秒に進む量
    void StepCaptureAsHost(float deltaSeconds);                             // ③ ホストが自分で計算する

    // 暗転(カバー)を挟んで場面を切り替える予約をする。fullBlack=true なら真っ黒(1.4秒。ロビー⇔試合)、false なら軽いフェード(1.0秒。ロビー⇔練習)。
    // 切り替えの途中に呼ばれた時は何もしない
    void StartPhaseTransition(GamePhase target, bool fullBlack);
    void ApplyPhase(GamePhase p);                                 // 暗転の真ん中で1回だけ呼ぶ、実際の場面の切り替え(配置・ゲージ・カーソルなどを場面に合わせて戻す)
    // 場面の切り替えの段階(ApplyPhase が上から順に呼ぶ。GameScenePhase.cpp)
    void ResetPhaseEffects(GamePhase p);   // 登場の演出・結果画面・ヒント・BGM をやり直す
    void ApplyPhaseRules(GamePhase p);     // 試合のルールと擬似遅延
    void ApplyPhaseMapSize(GamePhase p);   // マップの大きさ
    void ApplyPhaseScaling(GamePhase p);   // 人数補正
    void ResetMatchProgress();             // 制圧ゲージ・タイマー・戦績・告知などを最初に戻す
    void EnterMatchPhase();                // 試合に入る(開始演出・光の柱・カーソルを隠す)
    void StartMatchSpawnFx(int id, int team, long long connectedAt);  // 1人の光の柱(同じ陣営の中で早く入った順に、少しずつ遅らせて始める)
    void EnterPracticePhase();             // 練習に入る
    void EnterLobbyPhase();                // ロビーに入る(カーソルを出す)
    void HideCursorForPlay();              // 練習・試合中はカーソルを隠して窓に閉じ込める
    void UpdatePhaseCover(float deltaSeconds);                    // 毎フレーム、暗転の残り時間を減らす(真ん中を過ぎた時に ApplyPhase を1回だけ呼ぶ)
    // その相手を3Dの世界に描くか(当たり判定・演出の対象にするか)。練習中は練習している人だけ、試合中は練習に抜けていない人全員、
    // ロビーでは誰も出さない(ロビーのステージに並べる人は ShowInLobby で別に決める)
    bool ShouldShowRemotePlayer(const PlayerState& s) const;

    // 地面・壁・遮蔽物の当たり判定の箱1個分(CreateWorld が MapLayout から作る)。見た目は ArenaView が描くので、ここは位置と大きさだけ
    struct WorldObject
    {
        Vector3 position;                  // 箱の真ん中の位置
        Vector3 size;                      // 当たり判定用の幅・高さ・奥行(m。回転の無い箱)
        std::string name;                  // HIT表示・デバッグ用の名前("外周"で始まる名前は柵)
        bool skipPushBack = false;         // trueなら押し返し応答をしない(地面など、HIT表示はするが押し出しはしない対象)
        bool isFence = false;              // 外周の柵か(勢いよく吹っ飛んできたら越えさせる)
    };
    float m_fenceHopTimer = 0.0f;          // 柵を越えている途中の残り時間(秒)。この間は柵に押し返されない
    // マップの見た目(地面・壁・遮蔽物・拠点・落とし穴・爆弾積み木・ばね床・足元の影・本物の影)。タイトルと同じ物を使う
    ArenaView m_arena;
    std::vector<ArenaView::BombLook> BombLooks() const;  // 爆弾積み木の今の見た目(消えているか・点滅の明るさ)

    // 飛んでいる弾1発分の状態。自分の弾も、届いた発射の合図から作った他の人の弾も、同じ形で m_bullets に入れる
    struct Bullet
    {
        Vector3 position;    // 今の位置(弾の真ん中)
        Vector3 velocity;    // 速さと向き(m/秒)
        float age = 0.0f;   // 生成からの経過時間(秒)
        bool fromPracticeDummy = false;  // 練習モードのダミーが自分に向けて撃った弾か(trueなら自分自身との当たり判定対象になる)
        int ownerId = -1;   // この弾を発射したプレイヤーのID。パリィ成立後、追尾で戻っていく先として使う
        bool isReflectedHoming = false;  // パリィで跳ね返された弾か(trueの間、毎フレーム発射者(ownerId)の現在位置へ向き直りながら飛ぶ)
        int parriedById = -1;  // この弾を跳ね返したプレイヤーのID(その本人には当てない)
        int ownerTeam = -1;    // 撃った人の陣営(PlayerTeam を int にした物。どちらの陣営も撃てるので、味方に当てない判定に使う)
        int kind = 0;          // 弾の種類(Player::ShotKind を int にした物。0=普通, 1=溜め撃ち, 2=曲射)
        long long netId = -1;  // 弾の番号(撃った人のIDと通し番号から作る64ビット。サーバーの審判の合図(跳ね返し・消滅)で、どの弾かを見分ける)
        bool tracedSelf = false;  // 計測: この弾が自分に触れて見えたことを、もう記録したか(1発1回だけ書く)
        // サーバーの審判が「この弾は当たって消えた」と決めたか、と消すまでの残り時間(秒)。
        // この画面の弾はサーバーの弾より少し後ろにあるので、合図が来た瞬間に消すと、当たった人の目の前で消えて見える。
        // そこで少しの間だけ飛ばし続け、この画面でも人や壁に触れた所で消す
        bool  serverGone = false;
        float goneTimer = 0.0f;
    };
    // 計測の記録(--net-trace)をする時か。画面どうしの食い違いを測るため、試合中だけ書く
    bool Tracing() const { return NetTrace::Enabled() && m_phase == GamePhase::Match; }
    void TraceFrame(float deltaSeconds);  // 試合中の毎フレーム、自分の画面に出している人と弾の位置を書く
    float m_traceFlushTimer = 0.0f;       // 記録をファイルへ出すまでの残り時間(強制終了で消えないよう0.5秒ごとに出す)
    float BulletRadius(const Bullet& bullet) const;  // 弾の当たりと見た目の半径(m。溜め撃ちは大きい)
    // 当たった所で爆発する曲射の弾か(パリィで跳ね返された弾は、爆発せず普通の弾として持ち主へ戻る)
    static bool IsArcBlastBullet(const Bullet& bullet) { return bullet.kind == static_cast<int>(Player::ShotKind::Arc) && !bullet.isReflectedHoming; }
    // 曲射の弾が、盾の正面から来ているか(曲射はパリィでだけ跳ね返せる)。曲射は上から落ちてくるので、
    // 高さの差は見ずに水平の向きだけで見る(真上から落ちてきた時は正面とみなす)。centerは守る人の体の真ん中、rotYはその人の向き(ラジアン)
    static bool ArcFacesShield(const Vector3& bulletPos, const Vector3& center, float rotY);
    // サーバーが審判をしている試合中か。この間は、当たり・爆発・突進・巻き込み・アイテムを自分では決めず、
    // 見た目だけを動かして、サーバーの合図を自分に反映する(練習中と審判の無いサーバーでは、自分の画面で決める)
    bool RefereeOn() const { return m_phase == GamePhase::Match && m_network.IsServerReferee(); }
    int  m_bulletSeq = 0;  // 自分の弾の通し番号(0〜65535で一周。発射の合図に付けて、サーバーと他の人が弾を見分けられるようにする)
    Bullet* FindBulletByNetId(long long netId);  // 弾の番号で、飛んでいる弾を探す(無ければnullptr)
    // ---- CheckBulletCollisions の調べ方(GameSceneBullets.cpp) ----
    // 1発の弾について当たりを順に調べる。返すのは「この弾を消すか」。
    // remotePlayers=補間した他の人の位置(見えている位置で当てる)、rawPlayers=受信した一番新しい状態(パリィ受付中かを見るのに使う)
    bool CheckOneBullet(Bullet& bullet, const std::unordered_map<int, PlayerState>& remotePlayers, const std::unordered_map<int, PlayerState>& rawPlayers);
    bool BulletHitsTerrain(const Bullet& bullet, const PGS::GE::Collision::BoundingSphere& bulletSphere);  // 地面・壁・遮蔽物に当たったか
    int  BulletHitsBomb(const Bullet& bullet, const PGS::GE::Collision::BoundingSphere& bulletSphere);     // 爆弾積み木に当たったか(番号。無ければ-1)
    // 相手に当たったか(結果を待つ・跳ね返し・爆発もここで決める)。返すのは「消すか」
    bool BulletHitsRemotePlayers(Bullet& bullet, const PGS::GE::Collision::BoundingSphere& bulletSphere, bool isMyBullet,
        const std::unordered_map<int, PlayerState>& remotePlayers, const std::unordered_map<int, PlayerState>& rawPlayers);
    bool EnemyArcHitsMe(const Bullet& bullet, const PGS::GE::Collision::BoundingSphere& bulletSphere);  // 敵の曲射が自分に当たったか(見た目の爆発)
    bool BulletHitsSelf(Bullet& bullet, const PGS::GE::Collision::BoundingSphere& bulletSphere);  // 練習ダミーの弾・跳ね返った自分の弾が自分に当たったか
    // 敵の弾がパリィ受付中の自分の盾の正面に当たった瞬間の先出し
    void PredictMyParry(Bullet& bullet, const PGS::GE::Collision::BoundingSphere& bulletSphere, const std::unordered_map<int, PlayerState>& remotePlayers);
    // 敵の弾が自分に触れて見えたか(計測の記録・サーバーが当てた弾を消す)。返すのは「消すか」
    bool MarkBulletTouchingMe(Bullet& bullet, const PGS::GE::Collision::BoundingSphere& bulletSphere, bool isMyBullet, bool hit);
    void ReflectBulletOffShield(Bullet& bullet, const Vector3& defenderForward);  // 盾の正面を鏡にして弾を跳ね返す
    Vector3 SelfBodyCenter();  // 自分の体の真ん中
    // 弾の種類と狙った向きから、撃った瞬間の速さと向きを求める(自分の弾も、届いた相手の弾も同じ式で作る)
    static Vector3 InitialBulletVelocity(int kind, const Vector3& forward);
    // 今撃ったら弾が出る位置と向き(SpawnBulletと、曲射の落下点の予測・デモBotの狙いで共通に使う)
    void  ComputeMuzzle(Vector3& outMuzzle, Vector3& outForward) const;

    // 盾を持っている相手に当たり、結果を往復時間だけ待っている自分の弾(審判なしの時だけ使う)。
    // 相手の画面で押したパリィの知らせがここへ届くまで待ってから、パリィ/ブロック/ヒットを決める
    struct PendingHit
    {
        Bullet bullet;           // 当たった時の弾の写し
        int targetId;            // 当たった相手のプレイヤーID
        Vector3 targetCenter;    // 当たった時の相手の中心(弾が盾の正面から来たかを見るのに使う)
        float remainingSeconds;  // 結果を出すまでの残り時間(秒、実時間)
    };
    std::vector<PendingHit> m_pendingHits;
    // 命中の結果(パリィ/ブロック/ヒット)を決めて反映する。弾が消えるならtrue(パリィは跳ね返すのでfalse)。
    // state=結果を決めるのに使う相手の状態、raw=もう一方の状態(無ければnullptr)、remoteCenter=相手の体の真ん中。
    // 当たった瞬間は state=補間した状態・raw=受信した一番新しい状態、結果を待ち終えた時(ResolvePendingHits)は逆に渡す
    bool  ApplyBulletHit(Bullet& bullet, int id, const PlayerState& state, const PlayerState* raw, const Vector3& remoteCenter);
    // ApplyBulletHit の部品(id=当たった相手、isMyBullet=自分の撃った弾か)
    void  ApplyBulletParry(Bullet& bullet, int id, bool isMyBullet, const Vector3& defenderForward);  // パリィ: 弾き返して、撃った人を追う弾にする
    void  ApplyBulletBlock(const Bullet& bullet, int id, bool isMyBullet);  // ブロック: 盾の耐久値を削り、少しだけ押す
    void  QueueBulletHitKnock(const Bullet& bullet, int id);                 // ガード無しで当たった自分の弾の吹っ飛ばし
    float HitResultWaitSeconds(int targetId) const;  // 結果を待つ時間(秒)= 相手との一番新しい往復時間+ゆらぎ(最大0.35秒。まだ測れていなければ0)
    void  ResolvePendingHits(float realSeconds);     // 毎フレーム、待ち時間を実時間で減らし、待ち終わった弾の結果を出す

    Camera m_camera;                    // 3D描画用カメラ（ビュー・投影行列を管理）
    std::unique_ptr<Player> m_player;   // 操作キャラクター
    std::unique_ptr<HumanController> m_humanController;  // m_playerを動かす人間入力コントローラー(所有はこちら側)
    // デモ用bot。展示で1台のPCに複数の窓を並べて見せるため、窓ごとに「常にbot」「前面でない間だけbot」を選べる(F1の「デモ」タブ)
    std::unique_ptr<DemoBotController> m_demoBot;  // m_playerを動かす自動操作コントローラー
    bool m_isBotMode = false;              // 今botが動かしているか(F1の「デモ」タブの設定とウィンドウのアクティブ状態で毎フレーム決める)
    unsigned long long m_lastPadTouchMs = 0;  // パッドを最後に触った時刻(GetTickCount64のms。前面の窓でも、人が触っていなければbotにする判断に使う)
    void UpdateDemoBot();                  // bot操作にするかを決めて切り替え、bot操作中なら自分と周りの様子をbotへ渡す(毎フレーム、Player::updateの前に呼ぶ)
    // ---- UpdateDemoBot の部品(GameSceneInput.cpp) ----
    void SwitchBotOrHuman();               // botが動かすか人が動かすかを決め、操作する物を差し替える
    void TestFallIntoHole();               // 確認用: PGS_TEST_FALL=1 のBotを8秒ごとに落とし穴へ移す
    DemoBotController::SelfInfo MakeBotSelfInfo();  // botに渡す自分の様子
    std::vector<DemoBotController::OtherInfo> CollectBotOthers(std::unordered_map<int, int>& teamOf);       // 周りの人(teamOf に全員の陣営も入れる)
    std::vector<DemoBotController::ShotInfo> CollectBotShots(const std::unordered_map<int, int>& teamOf);  // 自分に当たりうる敵の弾
    NetworkClient m_network;            // サーバーとの通信担当
    int m_myPlayerId = 0;               // 自分のプレイヤーID（プロセスIDから生成）
    // 他の人の補間した状態。1フレームに数十か所から使うので、フレームごとに1回だけ作り直して使い回す
    const std::unordered_map<int, PlayerState>& RemotePlayers();
    std::unordered_map<int, PlayerState> m_remoteCache;  // このフレームの他の人の状態
    uint64_t m_frameCount = 0;                           // update()の回数(フレームの番号)
    uint64_t m_remoteCacheFrame = UINT64_MAX;            // m_remoteCacheを作ったフレーム

    // 遅延の計測。1秒に1回pingを送り、集計をここに写して画面(F4の通信パネル)とCSVに使う
    LatencyLog m_latencyLog;            // 往復時間をCSVへ書く係
    float m_latencyTimer = 0.0f;        // 次にpingを送るまでの実時間(秒)
    std::vector<NetworkClient::PeerLatency> m_peerLatencies;  // 相手ごとの往復時間(1秒ごとに更新)
    NetworkClient::ServerLatency m_serverLatency;             // サーバーとの往復時間(1秒ごとに更新)
    void UpdateLatency(float realSeconds);  // 毎フレーム: 1秒ごとにping・集計・CSVへの記録(realSeconds=実時間の秒)
    // 回線の良し悪しと原因。往復が150ms以上(かロスが5%以上)になったら、画面の上に原因と直し方を出し、サーバーの管理画面にも知らせる
    NetQuality m_netQuality;
    int  m_netWarnFunctionId = -1;      // 回線の知らせの描画の登録ID(dispose()で解除するために保持)
    void DrawNetWarning();              // 回線が悪い時の知らせを描く
    bool m_netPanelOpen = false;        // F4の「通信」パネルを開いているか
    int  m_netPanelFunctionId = -1;     // 「通信」パネルの登録ID(dispose()で解除するために保持)
    NetworkClient::StateSendCounts m_prevStateCounts;  // 1秒前の、状態を送った/省いた数の合計
    int  m_statesSentPerSec = 0;        // 直近1秒に送った状態の数(F4の通信パネル用)
    int  m_statesSkippedPerSec = 0;     // 直近1秒に変化が無く省いた状態の数

    // カメラの値(F1の「カメラ」タブで調整し、保存できる)
    float m_cameraDistance = 7.5f;      // 注視点からカメラまでの距離(m。三人称の時の基準)
    float m_cameraHeight = 3.0f;        // 足元から注視点までの高さ(m。キャラの頭の上あたり。デモBotの目線にも使う)
    float m_cameraBlend = 0.0f;         // 三人称(0)↔肩越し・一人称(1)のブレンド係数。ガードでなめらかに切り替える

    // カメラの壁回避(注視点とカメラの間に壁が入ったら壁の手前まで寄せる)。寄る時は短い時間でなめらかに、
    // 戻る時は壁が外れてから少し待ってゆっくり戻す(柱の脇を横切った瞬間などにカメラがガクッと往復しないように)
    float m_cameraWallMargin = 0.6f;    // カメラを壁面からどれだけ離すか(m)。小さすぎるとニアクリップで壁が透ける

    // 上下の視点角度の制限(度)。見下ろしすぎると壁越しに隣のレーンが見え、見上げすぎるとカメラが地面にめり込むため。
    // 30°/30° は、テストプレイで上下が狭すぎないと確かめた値(見上げてもカメラが床にもぐらないよう、床の手前で止める)
    float m_pitchLimitDownDeg = 30.0f;  // 見下ろし(カメラが上に回り込む)側の上限
    float m_pitchLimitUpDeg = 30.0f;    // 見上げ(カメラが下に回り込む)側の上限
    float m_cameraReturnSpeed = 5.0f;   // 壁が外れた後に本来の距離へ戻る速さ(大きいほど速い。1秒で約1-e^-speedまで戻る)
    float m_cameraClipRatio = 1.0f;     // 本来の距離に対して今どれだけ縮めているか(1=壁の影響なし)
    // 壁に背中を付けた時に、カメラが寄ったり戻ったりを細かく繰り返して視界が騒がしくならないよう、
    // 寄る時も一瞬ではなく短い時間でなめらかに寄せ、戻るのは「壁が外れた」状態がしばらく続いてからにする
    float m_cameraPullInTime = 0.07f;   // 壁に寄る時の速さ(秒。小さいほど速い)
    float m_cameraReturnDelay = 0.35f;  // 壁が外れてから戻り始めるまでの秒(少し動いただけで戻らない)
    float m_cameraClipHold = 0.0f;      // 壁が外れた状態が続いている秒
    float m_shoulderClip = 1.0f;        // 肩の横へずらす量の、今の割合(横が壁の時に縮める。これもなめらかに動かす)
    float m_cameraHideSelfDistance = 1.2f;  // カメラが自分の当たり判定の箱からこれ以内に寄ったら、自分のモデルを隠す(m)
    bool  m_selfHiddenByCamera = false;      // カメラが寄りすぎて自分を隠しているか(境目でちらつかないよう、幅と時間を持たせて切り替える)
    float m_selfHideSwitchTimer = 0.0f;     // 隠す・見せるの状態が変わりそうになってからの秒
    // 三人称の時の体の向き(F1の「カメラ」タブで切り替え)。ガード中・撃つ時は必ずカメラの方向を向くため、
    // それ以外は移動方向を向き、止まったら向きを保つ(視点方向を相手に悟られにくい)方式を既定にしている
    Player::BodyFacing m_bodyFacing = Player::BodyFacing::MoveOnly;

    // 見た目。ポップなおもちゃ風に寄せるためのカメラ設定と空
    SkyDome m_sky;                         // 空(雲の浮かぶドーム)
    float m_cameraFovDeg = 60.0f;          // 三人称の視野角(度)。45度だと周りが見えにくかったので広め
    float m_aimFovDeg = 50.0f;             // ガード中の視野角(度)。少し狭めて盾越しに構えている感じを出す
    float m_cameraShoulderOffset = 0.8f;   // 三人称のカメラを右肩越しにずらす量(m)。画面中央がキャラの体でふさがらないように
    // ガード中のカメラを肩越しにするか。盾を手に持つ姿を見せたいので、一人称にせず肩の後ろへ寄るだけにする
    // (falseで盾越しの一人称。どちらもガードの時だけ寄る)
    bool  m_shoulderAim = true;
    float m_aimShoulderDistance = 4.2f;    // 肩越しの構えの時のカメラの距離(m)。近すぎると頭の大きいちびキャラが画面をふさぐ
    // 肩の自動の持ち替え。右がすぐ壁の時、右肩越しのままだとカメラが壁に張り付いて、体が壁にめり込んで見えるので、
    // 右の方が狭い時は左肩越しへすっと移り、右が空いたら右へ戻る
    bool  m_cameraAutoSwap = true;         // 自動で持ち替えるか(F1の「カメラ」で切り替え)
    float m_cameraSide = 1.0f;             // 今の肩の向き(+1=右肩、-1=左肩。途中はなめらかに動いている所)
    int   m_cameraSideTarget = 1;          // 向かっている肩(+1か-1)
    float m_cameraSideHold = 0.0f;         // 持ち替えてからの秒(すぐ戻って行ったり来たりしないよう、少しの間は替えない)
    // 肩の持ち替えを決めて、m_cameraSideをなめらかに動かす(focus=回り込みの中心、right/back=カメラの右・後ろの向き、shoulder=肩へずらす量、distance=カメラの距離)
    void  UpdateShoulderSide(const Vector3& focus, const Vector3& right, const Vector3& back, float shoulder, float distance, float deltaSeconds);
    // カメラの演出。それぞれF1の「カメラ」で切り替えられる
    // 後ろが壁の時に、カメラの腕を上へ起こして斜め上から見下ろすか(既定は切り)。
    // 起こすと向き(=照準)が操作と関係なく下を向き、壁際で撃つと弾が床へ向かうので、既定は向きを変えずに持ち上げる方式(m_cameraWallRaise)
    bool  m_cameraWallLift = false;
    float m_cameraWallRaise = 0.45f;       // 後ろが壁で寄った時に、カメラと見る先を一緒に持ち上げる高さ(m。向きは変わらない)
    float m_selfDither = 0.0f;             // 自分のキャラを網目で透かしている割合(0〜1。カメラが寄るほど透ける)
    float m_cameraLift = 0.0f;             // カメラを今持ち上げている高さ(m。なめらかに変える。壁際で寄った時と、観戦の追うカメラで使う)
    float m_cameraWallTilt = 0.0f;         // 後ろが壁の時に、カメラの腕を上へ起こしている角度(ラジアン。なめらかに変える)
    float m_cameraWallTiltMaxDeg = 45.0f;  // 腕を起こす一番大きい角度(度)。大きいほど真上から見下ろす
    bool  m_cameraFlyPull = true;          // 吹っ飛ばされている間は少し引いて、飛んでいく様子を見せる
    float m_cameraFlyZoom = 0.0f;          // その引き具合(0〜1。なめらかに変える)
    bool  m_cameraLandDip = true;          // 着地した時に、カメラを軽く沈ませる
    float m_landDipTime = -1.0f;           // 着地してからの秒(負なら沈ませていない)
    float m_landDipAmount = 0.0f;          // 沈ませる深さ(m。落ちてきた速さで決める)
    float m_camPrevFootY = 0.0f;           // 前のフレームの足元の高さ(落ちる速さを求める)
    float m_camAirTime = 0.0f;             // 浮いている秒
    float m_camFallSpeed = 0.0f;           // 浮いている間の一番速い落ちる速さ(m/秒)
    float m_introDuration = 3.5f;          // 試合開始時の、自陣のスポーン地点を見せるカメラ演出の長さ(秒)。0で無し
    float m_introHoldRatio = 0.55f;        // そのうち、スポーン地点を映したままにする割合(残りでいつものカメラへ寄っていく)
    float m_introShotHeight = 5.0f;        // スポーン地点を映すカメラの高さ(m)
    float m_introShotDistance = 11.0f;     // スポーン地点のどれだけ前(敵の側)から振り返って映すか(m)
    float m_introFovDeg = 55.0f;           // スポーン地点を映す時の視野角(度)。味方が全員入るように少し広め
    float m_introTimer = 0.0f;             // 試合開始のカメラ演出の残り時間(秒)。この間は操作を受け付けない
    float m_cameraToSelfDistance = 0.0f;    // 今フレームのカメラ⇔自分の箱の距離(m。F1の調整用の表示)
    bool  m_selfModelHidden = false;        // 今フレーム自分のモデル・ネームタグを隠すか(一人称寄り、または壁際でカメラが寄りすぎ)

    std::vector<int> m_debugTabIds;     // DebugUIに登録したF1デバッグタブのID一覧（dispose()でまとめて解除するために保持）
    int m_hudFunctionId = -1;           // DebugUIに登録したHUD表示関数(レティクル)のID（dispose()で解除するために保持）

    // プレイヤーごとのアニメーション(骨格アニメーション。キーはプレイヤーID、自分も含む)。
    // メッシュ本体(CAnimationMeshBlender)はMeshManagerで全体に1つ持ち、CAnimationObjectは人ごとに作る(中身は定数バッファと再生位置だけで軽い)。
    // 人ごとに分けているので、同じ陣営の人どうしでも、生きている・撃破された・走っているを別々に出せる
    struct PlayerAnimSlot
    {
        CAnimationObject animator;        // この人の再生位置と骨の行列
        aiAnimation* lastAnim = nullptr;  // 前フレームで再生していたクリップ(切り替わった瞬間の判定用)
        bool  isBlending = false;         // 撃破→待機・歩き→走りなど、2つのクリップを混ぜて切り替えている途中か
        float blendTimer = 0.0f;          // ブレンド経過時間(秒)。blendDurationに達したら完了
        // 待機・歩き・走りの切り替えも混ぜる。メッシュは同じモデルの人どうしで共有なので、
        // 混ぜている間は毎フレーム「元」と「先」を設定し直す(他の人の設定で上書きされていても正しく混ざるように)
        aiAnimation* fromAnim = nullptr;  // 混ぜる元のクリップ
        bool  fromLoop = true;            // 混ぜる元をループさせるか(撃破は1回きり)
        float blendDuration = 0.15f;      // 今の混ぜに掛ける時間(秒)
        bool  resetAfterBlend = false;    // 混ぜ終わった時に再生位置を先頭へ戻すか(撃破から戻る時だけ)
        // 一瞬だけ流すモーション(被弾・突進)。0=無し、1=被弾、2=突進
        int   oneShotKind = 0;
        float oneShotTimer = 0.0f;        // 残り時間(秒)
        // 手の位置(モデル空間。銃と盾を持たせるため)。handRight=銃を持つ手、handLeft=盾を持つ手(腕のボーンがあるモデルだけ)
        bool    hasHands = false;    // 手の位置が読めたか(腕のボーンが無いモデルは false で、何も持たせない)
        Vector3 handRight{};
        Vector3 handLeft{};
        float   guardBlend = 0.0f;   // 盾を構える途中(0=手に持つ、1=体の正面)。ガードのON/OFFで盾がパッと飛ばないよう、なめらかに動かす
        float   holdWeight = 0.0f;   // 持つ腕を構えの姿勢に固定する強さ(0〜1。少しずつ変えて腕がパッと動かないように)
        int     holdArm = -1;        // 今固定している持ち物(0=銃、1=盾。持ち替えたら新しい腕で始め直す)
    };
    // 今のフレームに描く持ち物(キャラを描く時に集め、スキン無しのシェーダーに切り替えてからまとめて描く)。
    // kind=0銃/1盾、hand=持つ手の位置(ワールド)、forward=体の正面、height=背丈(持ち物の大きさを決める)、
    // dither=網目で透かす割合(自分の持ち物だけ)、glow=ガード中の盾の光るふち(0〜1)
    struct HeldItemDraw { int kind = 0; Vector3 hand{}; Vector3 forward{}; float height = 1.0f; float dither = 0.0f; float glow = 0.0f; };
    // ガードしている感
    float     m_guardImpact = 0.0f;   // 盾で弾を受けた瞬間の押し込み(1→0へ戻る)
    float     m_guardFx = 0.0f;       // ガード中の画面のふちの色の濃さ(0〜1。なめらかに出し入れ)
    CMaterial m_shieldGlowMaterial;   // 構えた盾の光るふちの単色
    std::vector<HeldItemDraw> m_heldItemDraws;  // このフレームに描く持ち物(DrawCharacters が最初に空にしてから積み、DrawHeldItems が描く)
    // 自分の銃を持つ手の位置(弾を画面の真ん中ではなく銃口から出すため)。体の位置と向きから見た位置で覚え、
    // 撃った瞬間の位置・向きで置き直す(描くのは撃つ処理より後なので、そのまま使うと1フレーム古くなる)
    Vector3 m_myHandLocal{};      // 手の位置(体の足元を原点、体の向きを戻した空間)
    float   m_myHandHeight = 0.0f; // その時の背丈(銃の大きさを決める)
    bool    m_hasMyHand = false;   // 手の位置が分かっているか(腕のボーンが無いモデルはfalse)
    // 自分の持ち物(銃か盾)の置き方。前のフレームに描いた物を、体の向きを戻した空間で覚えておき、壁とぶつける(SelfItemOBB)
    int     m_myItemKind = -1;     // 持っている物(0=銃 1=盾 -1=持っていない・描いていない)
    Vector3 m_myItemHandLocal{};   // 持ち物を持つ手の位置(体の足元を原点、体の向きを戻した空間)
    float   m_myItemHeight = 0.0f; // 持ち物の大きさを決める背丈(構えた盾は少し大きい)
    // 1人分の持ち物(銃は右手、盾は左手。ガード中は体の正面)を、このフレームに描く物として m_heldItemDraws に積む。
    // world=体のワールド行列、rotY=体の向き(ラジアン)、weapon=0銃/1盾、bodyHeight=背丈(m)
    void QueueHeldItem(int playerId, const Matrix4x4& world, float rotY, int weapon, bool guarding, float bodyHeight);
    std::unordered_map<int, PlayerAnimSlot> m_playerAnimators;  // playerId -> そのプレイヤー専用のアニメーター一式
    void TriggerOneShot(int playerId, int kind);                 // 被弾(1)・突進(2)のモーションを一瞬流す
    // ---- DriveOneAnimation の部品(GameSceneAnimation.cpp。呼ぶ順は DriveOneAnimation を見る) ----
    // 1人・1フレーム分の、流すクリップの選び方
    struct AnimChoice
    {
        aiAnimation* anim = nullptr;  // 流すクリップ(nullptr=まだ決まっていない)
        bool  loop = true;            // ループさせるか(撃破・一瞬のモーションは1回きり)
        float playRate = 1.0f;        // 再生の速さ(移動の速さに合わせて、足が滑って見えないように)
        bool  oneShot = false;        // 一瞬だけ流すモーション(被弾・突進)を流しているか
    };
    PlayerAnimSlot& AnimSlotFor(int playerId, CAnimationMeshBlender* animMesh);  // この人のアニメーター一式(無ければ作る)
    AnimChoice PickEventAnim(int playerId, CAnimationMeshBlender* animMesh, bool isAlive, bool isSelf, PlayerAnimSlot& slot);  // 撃破・穴・調整の窓・一瞬のモーション
    AnimChoice PickMoveAnim(int playerId, CAnimationMeshBlender* animMesh, bool flying) const;  // 待機・歩き・走り・吹っ飛び
    void SwitchAnimClip(PlayerAnimSlot& slot, CAnimationMeshBlender* animMesh, const AnimChoice& pick);  // 切り替わった瞬間(混ぜ始める)
    void HoldItemArm(PlayerAnimSlot& slot, CAnimationMeshBlender* animMesh, const HeldItemView::HandRig& rig, bool wantHold, int heldWeapon, float animDeltaSeconds);  // 持つ腕を構えに固定
    void PlayAnimFrame(PlayerAnimSlot& slot, CAnimationMeshBlender* animMesh, const AnimChoice& pick, float advance, float animDeltaSeconds);  // 姿勢を1フレーム進める
    void ReadHandPositions(PlayerAnimSlot& slot, CAnimationMeshBlender* animMesh, const HeldItemView::HandRig& rig);  // 手の位置を読む

    // 動いてる感。位置の変化から速さを求め、アニメの選び方・体の傾き・伸び縮みに使う。
    // 自分も相手も同じ仕組みで動かす(相手のダッシュは送られてこないので、速さから見分ける)
    struct MotionState
    {
        Vector3 prevPos{};          // 前のフレームの位置
        bool    hasPrev = false;    // 前の位置があるか(最初のフレーム・瞬間移動の直後はfalse)
        Vector3 velocity{};         // なめらかにした速さ(m/秒、水平)
        Vector3 prevVelocity{};     // 前のフレームの速さ(加速度を求めるため)
        Vector3 accel{};            // なめらかにした加速度(m/秒²、水平)
        Vector3 lean{};             // 体の傾き(傾ける向き×角度(ラジアン)の水平ベクトル)
        Vector3 leanVel{};          // 傾きが変わる速さ(ばねで少し行き過ぎて戻る、柔らかい揺れにする)
        float   squash = 0.0f;      // 伸び縮み(+で縦に伸び、-で縦に縮む)
        float   squashVel = 0.0f;   // 伸び縮みが変わる速さ(ばね)
        bool    moving = false;     // 動いているとみなしているか(止まる・動くの境目でパタパタ切り替わらないよう、幅を持たせて決める)
        bool    dashing = false;    // ダッシュしているとみなしているか
    };
    std::unordered_map<int, MotionState> m_motion;  // playerId -> 動きの様子
    // 1人分の動きの様子を、今の位置から更新する(毎フレーム、アニメを選ぶ前)。pos=足元の位置、
    // dashHint: 1=ダッシュ中, 0=していない, -1=分からない(速さで見分ける)
    void UpdateMotion(int playerId, const Vector3& pos, int dashHint, float deltaSeconds);
    Matrix4x4 MotionWorld(int playerId, const SRT& srt) const;  // 傾き・伸び縮みを足した描画用のワールド行列
    // 落とし穴・場外へ前のめりに飛び込む見た目。撃破のモーションのまま後ろ向きに倒れると不自然なので、穴の真ん中(柵の外へ
    // 落ちた時は外の方)を向かせて、前へ倒れながら頭から落ちていくようにする。位置から分かるので、自分も相手も同じ仕組み
    struct HoleDive
    {
        float yaw;        // 向かせる向き(体の向きの決まり rot.y = atan2(-d.x, -d.z))
        Vector3 dir;      // 倒れる向き(水平、長さ1)
        float startTime;  // 落ち始めた時刻(ImGui::GetTime)
    };
    std::unordered_map<int, HoleDive> m_holeDives;  // 今穴へ落ちている人(プレイヤーID → 様子)
    void UpdateHoleDives();                           // 落ち始め・戻ってきたのを見て、一覧を作り直す(毎フレーム、アニメより先)
    bool IsHoleDiving(int playerId) const { return m_holeDives.count(playerId) > 0; }
    // 穴へ落ちている人なら、向きと前へ倒す傾きを入れたワールド行列にする(srtは足元・大きさ込み)
    void ApplyHoleDive(int playerId, const SRT& srt, Matrix4x4& world) const;
    float m_dashFov = 0.0f;                                     // ダッシュ中に広げる視野角(度)。なめらかに広げ・戻す
    float m_tackleFov = 0.0f;                                   // 突進中に広げる視野角(度)。速く広げて、ゆっくり戻す
    bool  m_dashDustToggle = false;                             // ダッシュ中の土煙を、突進の半分の頻度で出すための切り替え
    CAnimationObject m_dummyAnimator;                          // 練習モードのダミー専用(ネットワークプレイヤーではないため別枠)
    std::vector<aiAnimation*> m_myModelAnimations;             // 自分が選んだモデルに含まれる全アニメーション一覧(F1の「アニメーション」タブ用)
    int m_animTestSelectedIndex = -1;                          // チェック中のアニメーションのインデックス(-1なら再生しない、自分のモデルのリストに対応)
    bool m_animTestLoop = true;                                 // false時は最後のキーで止める(撃破モーション等、1回きりの確認用)

    std::vector<WorldObject> m_worldObjects;  // 地面・壁・遮蔽物のリスト(配置はMapLayout)
    // 当たり判定の部品(CheckCollision が呼ぶ。GameSceneCollision.cpp)
    PGS::GE::Collision::BoundingBoxOBB SelfWholeOBB();                 // 自分の体全体の箱(ほかの人とぶつかる時)
    PGS::GE::Collision::BoundingBoxOBB SelfPartOBB(int part);          // 自分の体(0)・頭(1)の箱
    bool SelfItemOBB(PGS::GE::Collision::BoundingBoxOBB& out);         // 持ち物の箱(持っていなければ false)
    void CollideWithWorldObjects();                                    // 地面・壁・遮蔽物・外周の柵
    bool PassThroughFence(const WorldObject& obj);                     // 柵を越えている途中・越え始めた時は true(押し出さない)
    void CollideWithRemotePlayers();                                   // ほかの人(押し返すのは自分だけ)
    void CollideWithBombs();                                           // 爆弾積み木
    void KeepInsideArena();                                            // 最後の保険: 外周の内側に収める
    CMaterial m_worldMaterial;                // 空を描く時に使う共通マテリアル(テクスチャなし、頂点カラーをそのまま使う)

    // 「おもちゃ箱・ジオラマ風」の見た目。キャラの足元の丸い影・輪郭線の太さと色・見た目のプリセット
    std::unique_ptr<CCylinderMesh> m_blobShadowMesh;     // 半径1mの薄い円盤(アイテムの足元の輪に使う)
    std::unique_ptr<CMeshRenderer> m_blobShadowRenderer;
    bool  m_blobShadowEnabled = true;                    // 足元の影を出すか
    float m_blobShadowAlpha = 0.28f;                     // 足元の影の濃さ
    float m_outlineGrow = 1.022f;                        // 輪郭線の太さ(モデルを何倍に膨らませて裏面を描くか)
    Color m_gunOutlineColor = Color(0.85f, 0.33f, 0.05f, 1.0f);   // 銃の陣営の輪郭線の色
    Color m_shieldOutlineColor = Color(0.10f, 0.42f, 0.90f, 1.0f); // 盾の陣営の輪郭線の色
    int   m_lookPreset = 1;                              // 今の見た目のプリセット(0=素の見た目、1=おもちゃ箱・ジオラマ風。既定は1)
    void  ApplyLookPreset(int preset);                   // 見た目のプリセットを切り替える(陰影・空・模様・ライト・影・輪郭線をまとめて変える)
    void  UpdateOutlineMaterials();                      // 輪郭線の色を、マテリアルへ送り直す
    void  DrawBlobShadow(const Vector3& foot);           // 足元に丸い影を描く

    // 本物の影: 太陽から見た深度(シャドウマップ)に、壁・遮蔽物・キャラを描く。範囲はマップ全体を囲む(draw の最初)
    void  DrawShadowMap();

    Vector3   m_baseCenter{ 0.0f, 0.0f, 0.0f };  // 拠点の中心(足元基準)
    float     m_baseRadius = 3.0f;               // 拠点の半径(m)

    // 拠点の制圧(勝敗の条件)。決め方は3通りで、UpdateBaseCapture が1つを選ぶ:
    // ① 審判ありの試合中はサーバーの値を使う ② ホスト以外はホストが状態で配る値を使う ③ ホストは自分で計算する
    float m_baseCaptureProgress = 0.0f;    // 制圧ゲージ(0〜100)。銃の陣営が制圧しきると100になる
    float m_matchTimeRemaining = 0.0f;     // 残り時間(秒)。0になったら盾の陣営の勝利(初期化はinit()でBalanceConfigから)
    bool  m_matchOver = false;             // 勝敗が決まった後はゲージ・タイマーの更新を止める
    // 審判なしの時、試合の判定はホストだけが行う。各自が独立に計算すると、相手の位置・生死が遅れて届く分だけ画面ごとにずれ、
    // 勝敗まで食い違うため。ホストは制圧ゲージ・残り時間・勝敗をPlayerStateで配り、他の人はホストの最新の値を使う
    int   m_matchWinner = 0;               // 1=銃の陣営の勝ち, 2=盾の陣営の勝ち(決着後だけ意味を持つ。ホストが送る)
    bool  m_usingHostJudgment = false;     // 今フレーム、ホストから受け取った値を使ったか(F1の表示用)
    // サーバーが計算した拠点の制圧ゲージ(審判ありの試合中はホストの計算の代わりに使う)
    bool  m_serverCaptureSeen = false;     // この試合で、もう届いたか
    float m_serverCaptureProgress = 0.0f;  // ゲージ(0〜100)
    bool  m_serverCaptureDone = false;     // 制圧が完了した(銃の陣営の勝ち)とサーバーが決めたか
    // サーバーが持つ試合の時計(審判ありの試合中は、ホストの代わりにサーバーが時間と決着を決める)
    float m_serverTimeRemaining = 0.0f;    // 残り時間(秒)
    int   m_serverResult = 0;              // 決着(0=まだ 1=銃の陣営の勝ち 2=盾の陣営の勝ち)
    // 自分より先に接続した人がいれば、その中で一番早い人(=ホスト)の、受信した一番新しい状態を outHost に入れて true を返す
    // (自分がホストなら false。補間で遅らせた状態ではなく生の最新値を見るのは、判定に使う値だから)
    bool  FindRemoteHost(PlayerState& outHost);
    void  EndMatch(PlayerTeam winner);     // 決着(勝敗の表示とロビーへ戻るまでの猶予の開始)

    // 試合のルール。ホストが試合開始時に1回だけ送ってくるバランス値とマップの大きさ(MatchRules)。
    // 試合開始の暗転の中で適用し、試合中はずっと守る(試合中はF1のバランス・人数補正・マップの値を変えられないようにする)
    MatchRulesPacket m_pendingRules{};     // 次の試合で使うルール
    bool  m_hasPendingRules = false;       // 次の試合で使うルールを受け取っているか(ホストは自分で作った分)
    bool  m_rulesApplied = false;          // 今の試合でルールを適用し終えたか(暗転までに届かなかった時は、届いた時点で適用する)

    // 擬似遅延。ホストがロビーで決める値(m_lag…)と、今この画面で効いている値(m_appliedLag…。試合中だけ0以外になる)
    int   m_lagDelayMs = 0;                // 足す遅れ(ms)
    int   m_lagJitterMs = 0;               // 遅れの揺れ(ms)
    float m_lagLossPercent = 0.0f;         // 取りこぼす割合(%)
    int   m_appliedLagDelayMs = 0;
    int   m_appliedLagJitterMs = 0;
    float m_appliedLagLossPercent = 0.0f;
    void  ApplyPseudoLag(const MatchRulesPacket* rules);  // rulesの値を効かせる(nullptrなら切る)
    void  ReceiveMatchRules();             // 毎フレーム、届いたルールを取り込む(試合中にまだ適用していなければその場で適用する)
    // F1の「バランス」「人数補正」「マップ」タブの中身を、試合中は変更できないようにする(Begin〜Endで囲む)
    void  BeginRuleLock();
    void  EndRuleLock();

    // 倍速。毎回5分の試合を等速で待つのが大変なため、ゲーム全体(移動・弾・時計・アニメ)を速くする。
    // ホストがF1の「デモ」タブで選び、PlayerState.hostTimeScaleで全員に配る(全員がホストの倍率に揃える)
    int   m_localTimeScale = 1;            // ホストとして選んでいる倍率(1〜4。サーバーの範囲 kMaxHostTimeScale まで)
    float m_timeScale = 1.0f;              // 今フレーム実際に使っている倍率
    float m_matchEndReturnTimer = 0.0f;    // 決着後、ロビーへ自動で戻るまでのカウントダウン(秒)
    int   m_baseHudFunctionId = -1;        // 制圧ゲージ・タイマーの常時表示HUDの登録ID(dispose()で解除するために保持)
    int   m_statsHudFunctionId = -1;       // ふっとび%・装備パネルの常時表示HUDの登録ID(同上)
    int   m_nameTagFunctionId = -1;        // キャラ頭上のニックネーム表示HUDの登録ID(同上)
    int   m_stateHudFunctionId = -1;       // 自分の様子のHUD(盾の耐久値・盾アイコン・復活までの秒数・弾数・武器スロット)の登録ID(同上)
    int   m_gunCountInZone = 0;            // 直近のUpdateBaseCaptureで数えた、拠点の中の銃の陣営の人数(制圧中/阻止中の表示・制圧の速さに使う)

    // 人数補正。ホストが試合開始を押した瞬間の陣営ごとの人数(ホストは自分で数え、他の人はホストのPlayerStateから受け取る)。
    // 試合開始の暗転の中でTeamScaling::Applyに渡し、試合中は切断があっても計算し直さない
    int   m_matchGunCount = 1;             // 銃の陣営の人数
    int   m_matchShieldCount = 1;          // 盾の陣営の人数
    bool  IsLocalHost();                   // 自分がホスト(一番最初に接続した人)か
    int   LobbyHostId();                   // ホスト(一番最初に接続した人。同じ時刻ならIDの小さい人)のID
    // ロビー・練習のマップの大きさ(F1の「マップ」タブで変更)。試合の大きさは開始時の合計人数で決まる
    MapLayout::MapSize m_lobbyMapSize = MapLayout::MapSize::Medium;
    // ロビー・練習の大きさを、今いる人数から試合と同じ決め方で選ぶか(練習と本番で見え方がそろうよう、既定でON)。
    // OFFの時はm_lobbyMapSizeに固定する
    bool m_lobbyMapAuto = true;
    MapLayout::MapSize LobbyMapSize();     // ロビー・練習で使うマップの大きさ(自動なら観戦を除いた今の人数から決める)

    // 登場の演出(タイトル背景の参加演出と同じ見せ方)。陣営色の光の柱と一緒に上から降り立つ。
    // 試合開始(全員)・練習に入った時(自分と、後から入ってきた人)に降り立ち、復活は降りずに光の柱だけ出す
    // (復活の光は自分と味方にだけ見せる。敵に見えると復活のタイミングがばれるため)
    struct SpawnFx
    {
        int   team = 0;        // 光の柱の色にする陣営
        float delay = 0.0f;    // 演出が始まるまでの待ち(試合開始では1人ずつ少しずらして、次々に降り立つように見せる)
        float elapsed = 0.0f;  // 演出が始まってからの秒
        bool  drop = false;    // 上から降りてくるか(falseなら光の柱だけ)
    };
    std::unordered_map<int, SpawnFx> m_spawnFx;          // プレイヤーID→演出の状態
    std::unique_ptr<CCylinderMesh> m_pillarMesh;         // 光の柱の形(円柱)
    std::unique_ptr<CMeshRenderer> m_pillarRenderer;
    CMaterial m_pillarMaterial;                          // 光の柱の色(描くたびに陣営色と強さで書き換える)
    void  StartSpawnFx(int playerId, int team, bool drop, float delay);  // 1人の登場の演出を始める(delay秒待ってから)
    void  UpdateSpawnFx(float deltaSeconds);             // 毎フレーム、演出の時間を進め、終わった物を消す
    // そのプレイヤーを描く時の高さのずらし(降りてくる途中)と、まだ見せないか(降りてくる前)
    void  GetSpawnFxPose(int playerId, float& outDropY, bool& outHidden) const;
    void  DrawSpawnPillars();                            // 光の柱を描く(加算合成。キャラの後)

    // 復活: その場で復活するとすぐまた狙われかねないため、撃破された場所から自陣のスポーン地点の方へ戻して復活させる
    // (戻す距離はBalanceConfig::respawnPullback。試合のルールとしてホストから配る)。落とし穴・場外へ落ちた時は、スポーン地点まで戻す
    bool  m_selfWasAlive = true;           // 前フレームに生きていたか(復活した瞬間の検出用)
    std::unordered_map<int, bool> m_remoteWasAlive;    // 相手ごとの前フレームの生存状態(味方の復活の光を出すため)
    std::unordered_map<int, bool> m_remoteWasVisible;  // 相手ごとの前フレームの表示状態(練習に後から入ってきた人を検出するため)
    bool  m_remoteTrackingPrimed = false;  // フェーズが変わった直後の1フレームは記録だけする(既にいる人を「入ってきた」と扱わないため)
    void  UpdateArrivals();                // 自分の復活・味方の復活・練習への参加を検出して、位置の調整と演出を行う

    // F1で調整できる値を、保存・読み込みの仕組み(TuningStore)へ登録する。保存した値があれば、ここで既定値として読み込まれる(init の中で1回)
    void  BindTuningValues();
    // BindTuningValues の部品(F1 のタブの種類ごと。結び付ける順は BindTuningValues を見る。Debug/GameSceneDebugTuning.cpp)
    void  BindDemoBotTuning();   // デモ用botの強さ
    void  BindCameraTuning();    // カメラ
    void  BindFeelTuning();      // 手応え
    void  BindMapTuning();       // マップ
    void  BindBalanceTuning();   // バランス(最後に人数補正を計算し直す)
    void  BindLookExtras();      // 見た目(足元の影・輪郭線・プリセット)
    // F1の「人数補正」タブ(ホストのみ)。想定人数を入れると、その人数での実際の値と目安(何発で盾が壊れるか等)を一覧で見られる
    int   m_scalingSimGun = 4;             // 想定する銃の陣営の人数
    int   m_scalingSimShield = 4;          // 想定する盾の陣営の人数
    bool  m_scalingSimInPractice = false;  // 練習中にシミュレーションの人数の値を使う(このPCのみ。手触りの確認用)
    int   m_shieldCountInZone = 0;         // 直近のUpdateBaseCaptureで数えた、拠点の中の盾の陣営の人数(m_gunCountInZone と対で使う)

    // 試合・練習中、キャラモデルに陣営色のアウトラインを付けるための単色マテリアル(インバーテッドハル用)
    CMaterial m_gunOutlineMaterial;
    CMaterial m_shieldOutlineMaterial;

    // パリィの演出。初見でも「今パリィしている」と分かるよう相手の画面にも出す。
    // 光る殻や立ち上る粒子は回復・強化の演出に見えて誤解されるので、「構えて弾く」見た目にしている。
    // 受付中: 白金色の薄い縁(脈打たない)。
    // 成立の瞬間: 当たった点から放射状の鋭い火花、パリィした本人の画面は一瞬白く光り、ゲームの進みを一瞬止める
    // (ヒットストップ。撃った側は理由が分からず操作が止まるだけになるので、パリィした本人の画面だけにかける)
    CMaterial m_parryAuraMaterial;                     // 光る殻(パリィ・アイテムの縁)を描く単色(色は描くたびに書き換える)
    std::unordered_map<int, float> m_parryAuraTimers;  // プレイヤーID→縁の光の残り時間(秒)
    float m_parryAuraLinger = 0.2f;                    // パリィ受付が終わってから縁の光が消えるまでの時間(秒)
    float m_parryAuraGrow = 0.03f;                     // 縁の光をモデルよりどれだけ大きくするか(割合)
    void  UpdateParryAura(float deltaSeconds);         // 毎フレーム、盾の陣営の人のパリィ受付から縁の光の残り時間を更新する
    float ParryAuraIntensity(int playerId) const;      // 縁の光の強さ(0〜1)
    void  SpawnParryBurst(const Vector3& pos);         // 当たった点に放射状の火花を出す(全員の画面で出る)

    // 突進(盾の陣営の得意技)。審判なしの時は、当たったかを突進した本人の画面で決め、当たった相手へ吹っ飛ばしの合図を送る。
    // 審判ありの試合中は、当たったかをサーバーが決める(こちらは狙いアシストと見た目だけ)
    void  UpdateMyTackle(float deltaSeconds);                            // 毎フレーム: 自分の突進の狙いアシストと、敵に当たったかの判定
    void  SteerTackleAssist(bool tackleStarted, float deltaSeconds);    // 狙いアシスト(出した瞬間に前方の近い敵を選び、その敵へ向けて追いかける)
    void  CheckMyTackleHits();                                           // 突進が当たったか(当たったら合図と手応えを出して止まる)
    // 吹っ飛ばし: 当たると「ふっとび%」が溜まり、%が多いほど遠くへ吹っ飛ぶ。落とし穴・場外へ落ちたら撃破
    void  ApplyKnockEvents();                          // 吹っ飛ばしの合図を受け取り、自分宛てなら自分を吹っ飛ばす(他の人宛てなら演出だけ)
    // 相手を吹っ飛ばす合図を予約する(当てた側が呼ぶ)。dir=吹っ飛ぶ向き、addPct=増える%、baseDist=基本の距離(m。ふっとび%が0の時の距離)
    void  QueueKnock(int targetId, const Vector3& dir, float addPct, float baseDist, KnockCause cause);
    // 自分を吹っ飛ばす(受け取った合図と、練習ダミー・跳ね返った自分の弾の分)。byId=吹っ飛ばした人(-1=いない)
    void  KnockMe(const Vector3& dir, float addPct, float baseDist, int byId, KnockCause cause);
    void  UpdateKnockWorld(float deltaSeconds);        // 毎フレーム: 自分の巻き込み(吹っ飛んで人にぶつかる)と、落とし穴・場外へ落ちたかを調べる
    void  ShowKnockPopup(const Vector3& pos, float addPct, KnockCause cause);  // 吹っ飛んだ人の頭の上に「+8%」等の文字を出す
    void  DrawKnockOverlay(ImDrawList* dl);            // 吹っ飛びの文字・目を回した星を画面に描く

    // 吹っ飛んだ人の頭の上に、ふわっと出して消える「+8%」などの文字1つ
    struct KnockPopup
    {
        Vector3     pos;    // 出した場所(頭の上)
        std::string text;   // 出す文字
        unsigned int color; // 文字の色(ImU32)
        float       age;    // 出してからの時間(秒)
        float       scale;  // 文字の大きさの倍率
    };
    std::vector<KnockPopup> m_knockPopups;              // 今出ている吹っ飛びの文字
    std::unordered_map<int, float> m_bowlingCooldown;   // 巻き込んだ相手→次に巻き込めるまでの時間(秒。同じ相手へ続けて当てない)
    bool  m_selfRingOut = false;                        // 自分が落とし穴・場外へ落ちて、まだ戻っていないか(戻る時は自分の陣地のスポーン地点から)

    // 落ちた時のアイリスアウト。落ちた体をカメラが追うと床の下へもぐってマップの裏側が見えてしまうので、
    // 落ちた瞬間にカメラをその場で止め、穴の所へ丸くすぼまって暗くなる(アニメの終わり方)。戻ってきたら丸く開く
    float   m_irisCloseTime = -1.0f;   // 落ちてからの秒(負=閉じていない)
    float   m_irisOpenTime = -1.0f;    // 戻ってからの秒(負=開き終わった)
    Vector3 m_irisWorld{};             // すぼまる中心(落ちた穴の上の、ワールド座標)
    bool    m_irisPrevAlive = true;    // 前のフレームで生きていたか(落ちた・戻ったの瞬間を見つける)
    bool    m_camFrozen = false;       // カメラを止めているか
    Vector3 m_frozenCamPos{};          // 止めたカメラの位置
    Vector3 m_frozenCamLookat{};       // 止めたカメラの注視点
    void  UpdateIris(float deltaSeconds);                 // 落ちた・戻ったを見つけて、時間を進める
    float IrisRadius(float screenW, float screenH) const;  // 今の丸の半径(ピクセル。負=アイリスを出さない)
    void  DrawIris(ImDrawList* dl);                       // 星の形に抜いた暗幕を描く
    ImVec2 IrisScreenCenter(float screenW, float screenH) const;  // アイリスの中心(画面のピクセル。復活のカウントダウンを避けて置くのにも使う)
    float  FallCountdownCenterY() const;  // 落ちた時の、復活までの数字の丸の真ん中の高さ(ピクセル。「落ちた!」の下)
    float  IrisTargetScreenY() const;     // 落ちた時に星の真ん中を置く画面の高さ(0〜1。数字の丸に重ならない所)

    // 観戦。観戦の人は体を持たないので、試合・練習の間は「選んだ人を後ろから追う」か「カメラを自由に飛ばす」の2つの見方で見る
    enum class SpectateMode { Follow, Free };
    SpectateMode m_specMode = SpectateMode::Follow;  // 今の見方
    int     m_specTargetId = -1;         // 追っている人のid(-1=まだ決めていない)
    Vector3 m_specCamPos{};              // 自由カメラの位置(追う見方の間も、今のカメラの位置を入れておく。切り替えた時に続きから動かすため)
    bool    m_specCamValid = false;      // m_specCamPosに値が入っているか
    Vector3 m_specFocus{};               // 追う見方の注視点(追う人を替えた時に、すっと寄っていくよう追いかける)
    bool    m_specFocusValid = false;    // m_specFocusに値が入っているか
    float   m_specSwitchTime = -1.0f;    // 追う人・見方を切り替えた時刻(ImGuiの秒。名前の札をぽよんと出す)
    Vector2 m_specMove{};                // 自由カメラを動かす入力(左右・前後)
    bool    m_specFast = false;          // 自由カメラを速く動かすか(ダッシュのボタン)
    float   m_specRise = 0.0f;           // 自由カメラの上下(+1=上がる・-1=下がる)
    bool    m_specPrevNext = false;      // 前のフレームで「次の人」のボタンを押していたか(押した瞬間を見つける)
    bool    m_specPrevPrev = false;      // 前のフレームで「前の人」のボタンを押していたか
    bool    m_specPrevToggle = false;    // 前のフレームで「見方の切り替え」のボタンを押していたか
    int     m_spectateHudFunctionId = -1;  // 観戦の表示のHUDの登録ID(dispose()で解除する)
    // 右下の装備パネルの段の位置(ピクセル)。下から「ダッシュ → 今持っている武器の状態(弾数か盾の耐久) → 突進のアイコン」と積み、
    // 位置をお互いから決める(別々の基準点に置くと、持ち替えた時にアイコンと数字が重なるため)
    struct EquipRows
    {
        float  s;            // 大きさの倍率
        ImVec2 corner;       // 右下の角(ダッシュのゲージの右下)
        float  dashTop;      // ダッシュの段の上端(「DASH」の文字の上)
        float  resTop;       // 武器の状態の段の上端
        float  resBottom;    // 同じく下端
        float  skillBottom;  // 突進のアイコンの段の下端
        float  width;        // パネルの幅
    };
    EquipRows EquipLayout() const;   // 今の HUD の配置と持っている武器から、装備パネルの段の位置を求める
    void EquipPanelBounds(const EquipRows& rows, ImVec2& p0, ImVec2& p1) const;  // 装備パネル(右下の板)の左上・右下
    // ふっとび%と装備パネルの部品(DrawStatsHud が呼ぶ。GameSceneHud.cpp)
    void DrawKnockPctBoard();                      // 左上の自分の板(名前・ふっとび%)
    void DrawDashPanel();                          // 右下の装備パネル(ダッシュのゲージと突進のボタン)
    void DrawTackleButton(const EquipRows& rows);  // 突進の丸いボタン(盾の陣営)
    void DrawTackleVeil(ImDrawList* dl, ImVec2 c, float round, float s, Player::TackleState state);  // 溜まっていない分の暗幕
    void DrawTackleLabels(ImDrawList* dl, ImVec2 c, ImVec2 p0, ImVec2 p1, float s, Player::TackleState state, ImU32 rim);  // 押すボタンの名前と出せない理由
    // 右下の装備パネルの積み木の板の色(陣営のパステル。銃=ピーチ、盾=空色)
    ImU32 EquipBoardColor() const;
    // 上の拠点のHUDの並び(ピクセル): 左に包み紙の付いた飴の時計、右に積み木の板(拠点のゲージ)
    struct BaseHudLayout
    {
        ImVec2 card0, card1;   // 板の左上・右下
        float  midY;           // 板の縦の真ん中
        ImVec2 candyCenter;    // 飴の玉の真ん中
        float  candyR;         // 飴の玉の半径
        float  wrapLen;        // 包み紙の長さ
        float  wrapOverlap;    // 右の包み紙が板にかかる長さ
    };
    BaseHudLayout BaseHudGeometry() const;  // 今の HUD の配置から、上の拠点のHUDの並びを求める
    // 自分が拠点の中にいる時の「制圧中 / 阻止中」の文字と色(拠点の外ならfalse。F1のプレビュー中は見本を返す)
    bool ZoneStatusLabel(const char*& text, ImU32& color) const;

    // ロビーのステージ。遊び場の南の空に浮かぶ丸い台に、ロビーにいる人を入った順に横一列に並べ、
    // 正面から全員を映す(並び順は誰の画面でも同じ。GameSceneLobby.cpp)
    std::vector<int> m_lobbyLineup;            // ステージに並ぶ人のid(入った順。自分はm_myPlayerId)
    void    UpdateLobbyLineup();               // 毎フレーム、ロビーにいる人を数え直して、並び順を決める(ロビー以外では空にする)
    bool    ShowInLobby(const PlayerState& s) const;  // 相手をロビーのステージに出すか(ロビーにいて、練習していない、観戦でない人)
    Vector3 LobbyStageCenter() const;          // ステージの上面の真ん中(遊び場の南の柵から30m外)
    float   LobbyStageRadius() const;          // ステージの半径(m。人数で広げる)
    Vector3 LobbySlotOf(int id) const;         // その人の立つ場所(並んでいなければステージの真ん中)
    // 観戦の見方(GameSceneSpectate.cpp)
    bool IsSpectating() const;             // 観戦の陣営で、試合・練習の中にいるか
    std::vector<int> SpectateCandidates(); // 追える人のid(銃の陣営→盾の陣営、それぞれid順)
    void UpdateSpectate();                 // 毎フレーム、ボタンで追う人と見方を切り替える
    void SpectateCamera(float deltaSeconds);  // 観戦のカメラを置く(UpdateCamera から)
    void DrawSpectateHud();                // 誰を見ているかと、操作の案内を出す
    // ---- DrawSpectateHud の部品 ----
    // 1フレーム分の、部品どうしで同じ値(描く先・文字・画面の大きさ・誰を追っているか)
    struct SpectateHudFrame
    {
        ImDrawList* dl = nullptr;            // 描く先(HUDより手前)
        ImFont*     jpFont = nullptr;        // 日本語の文字
        ImFont*     displayFont = nullptr;   // 英字の札
        float W = 0.0f;                      // 画面の幅
        float H = 0.0f;                      // 画面の高さ
        float s = 1.0f;                      // 画面の高さに合わせた倍率
        float now = 0.0f;                    // 今の時刻(秒。ゆらゆら・ぽよんに使う)
        bool  pad = false;                   // 最後に触ったのがパッドか(ボタン名をパッドの物にする)
        bool  following = false;             // 人を追っているか(false=自由カメラ)
        const PlayerState* target = nullptr; // 追っている人(自由カメラの時は nullptr)
    };
    void DrawSpectateNamePlate(const SpectateHudFrame& f, bool anyone, ImVec2& p0, ImVec2& p1);  // 下の真ん中の名前の板(p0・p1 に板の角を返す)
    void DrawSpectateSwitchArrows(const SpectateHudFrame& f, const ImVec2& p0, const ImVec2& p1); // 板の左右の「前の人」「次の人」
    void DrawSpectateGuide(const SpectateHudFrame& f);  // 下の段の操作の案内
    void DrawSpectateList(const SpectateHudFrame& f, const std::vector<int>& ids, const std::unordered_map<int, PlayerState>& remote);  // 右の見られる人の一覧

    // 爆発・爆弾積み木・ばね床(GameSceneProps.cpp)。爆発はガードの上からでも吹っ飛ばす。
    // 審判なしの時は、誰がどれだけ吹っ飛ぶかを「爆発を起こした人」(曲射を撃った人・爆弾積み木に火を付けた人・ばね床で跳ねた人)の画面で決め、
    // Knockの合図で送る。他の人の画面では、同じ場所に爆発の見た目だけを出す。審判ありの試合中は、吹っ飛ぶ人をサーバーが決める
    enum class BlastKind : int { Arc = 0, Bomb = 1, Spring = 2 };  // 爆発の種類(曲射・爆弾積み木・ばね床の着地)。見た目と音を変える
    // centerで爆発させる(radius=半径(m)、addPct=真ん中で増える%、baseDist=真ん中での基本の距離(m)。ふちでは半分)。
    // decide=trueなら自分が吹っ飛ばす人を決める(byId・byTeamは起こした人)。hitSelf=falseなら自分は巻き込まない
    void  Explode(const Vector3& center, float radius, float addPct, float baseDist, int byId, int byTeam, bool decide, BlastKind kind, bool hitSelf);
    void  AddBlastFx(const Vector3& center, float radius, BlastKind kind);  // 爆発の見た目(広がって消える球と火花・音)を出す
    void  IgniteBomb(int index, int igniterId, int igniterTeam, bool sendEvent, float fuse);  // 爆弾積み木に火を付ける(fuse秒で爆発。sendEvent=trueなら全員へ知らせる)
    void  ApplyBombAndBlastEvents();                   // 毎フレーム、他の人やサーバーから届いた物の合図(制圧ゲージ・爆弾積み木・爆発の見た目・アイテム・弾の様子)を反映する
    void  UpdateBombsAndSprings(float deltaSeconds);   // 毎フレーム: 導火線・爆弾積み木の復活・ばね床で跳ねる・着地の爆発を進める
    // UpdateBombsAndSprings の部品
    void  AgeBlastFx(float deltaSeconds);              // 爆発の見た目を進める
    void  UpdateBombBlocks(float deltaSeconds);        // 爆弾積み木の導火線と復活
    void  UpdateSpringPads(float deltaSeconds);        // ばね床の板の沈み・飛び出し
    void  TryMySpringLaunch(const Vector3& pos);       // 自分がばね床に乗ったら跳ねる
    void  MySpringLandingBlast(const Vector3& pos);    // 跳ねて着地したら、着地した所で爆発する

    void  DrawBlastFx();                               // 爆発の球を描く(半透明なので最後の方で描く)
    void  ResetProps();                                // 爆弾・ばね床・爆発の状態を最初に戻す(試合・練習の始まり)
    // 今見えている爆発1つの見た目(広がって消える半透明の球)
    struct BlastFx
    {
        Vector3 pos;     // 爆発の中心
        float   radius;  // 爆発の半径(m)
        float   age;     // 出してからの時間(秒)
        int     kind;    // BlastKind
    };
    std::vector<BlastFx> m_blastFx;                     // 今見えている爆発
    // 爆弾積み木1つの状態
    struct BombState
    {
        int   state = 0;         // 0=置いてある, 1=火が付いている, 2=爆発した後(元に戻るのを待っている)
        float timer = 0.0f;      // 火が付いている時は爆発までの残り、爆発した後は元に戻るまでの残り(秒)
        int   igniterId = -1;    // 火を付けた人(爆発で誰を吹っ飛ばすかを決める人。手柄もこの人)
        int   igniterTeam = 0;   // 火を付けた人の陣営(味方は%が増えない)
        // 転がる爆弾積み木。サーバーの審判と同じ式(shared/BombRoll.h)で転がす
        Pgs::BombRoll::Body body;  // 今の位置(足元)・転がる速さ・向き(見た目と当たりの箱の向き。止まっても直さない)
        // 審判ありの時に、この画面だけで「落ちた」と先に決めて消したか。サーバーでは落ちずに止まっていたら、
        // その知らせ(止まった位置)で元に戻す(消えたままだと、元の置き場所に戻る時にサーバーの爆弾とずれるため)
        bool fellHere = false;
    };
    std::vector<BombState> m_bombStates;                // 爆弾積み木ごとの状態(MapLayout::Bombs()と同じ並び)
    // 転がる爆弾積み木の部品(GameSceneProps.cpp。index は m_bombStates の番号)
    Vector3 BombPos(size_t index) const;                // 爆弾の今の足元(転がった先)
    void  ResetBombs();                                 // 全部の爆弾を元の置き場所に止めて置き直す
    void  KickBombLocal(int index, const Vector3& dir, float speed, bool send);  // 爆弾を dir の向きへ speed(m/秒)で転がす(send=trueなら全員へ知らせる)
    void  SendBombMove(int index, int kind);            // 爆弾の位置と速さを全員へ知らせる(kind: 0=転がる, 1=落ちて消えた, 2=ここで爆発した)
    void  PushBombsWithMyBody();                        // 自分の体で触れている爆弾を押して転がす
    bool  BombTouchesEnemyOfIgniter(const BombState& b);  // 火を付けた人の相手に、転がる爆弾がぶつかったか(審判なしの時、火を付けた人の画面で見る)
    void  ExplodeBombLocal(size_t index, bool decide);  // 爆弾を今の場所で爆発させる(decide=trueなら吹っ飛ぶ人をこの画面で決める)
    void  ApplyBombMove(const GameEventPacket& ev);     // 届いた「爆弾が転がった」の合図を反映する
    std::vector<float> m_springSquash;                  // ばね床ごとの、跳ねた時に縮む見た目の残り時間(秒)
    float m_springCooldown = 0.0f;                      // 自分がばね床でまた跳ねられるまでの時間(秒。乗ったまま連続で跳ねないように)
    CMaterial m_blastMaterial;                          // 爆発の球の色(半透明。描く時に濃さを書き換える)

    // アイテム(GameSceneItems.cpp。試合中だけ出る)。審判なしの時はホストが決まった場所に出し(ItemSpawn)、拾った本人が全員へ知らせる(ItemPickup)。
    // 審判ありの試合中は、出す・拾うをサーバーが決めて合図で知らせる。
    // 効き目は拾った本人が持ち、weaponFlags(16=ダンベル, 64=ジャンボ, 128=スニーカー, 256=スター)で周りへ見せる
    // 種類の番号は通信で使うので、出さなくなったじしゃく(Magnet)の番号も残している
    enum class ItemKind : int { Dumbbell = 0, Magnet = 1, Jumbo = 2, Sneaker = 3, Star = 4, Bandage = 5, Count };
    // 置いてあるアイテム1つ
    struct FieldItem
    {
        int     uid;    // アイテムの番号(出したホスト・サーバーが付ける。拾った合図で、どれを消すかに使う)
        int     kind;   // ItemKind
        Vector3 pos;    // 置いてある場所(足元)
        float   age;    // 出てからの時間(秒)
    };
    std::vector<FieldItem> m_fieldItems;                // 今置いてあるアイテム
    float m_itemSpawnTimer = 6.0f;                      // ホストが次のアイテムを出すまでの時間(秒)
    int   m_itemSerial = 0;                             // ホストが付けるアイテムの番号の通し番号
    // 自分に効いているアイテムの残り秒(種類ごと。0なら効いていない)。違う種類は重ねて効く(ダンベル+ジャンボ、など)。
    // 同じ種類をもう一度拾ったら、残り時間を満タンに戻す
    float m_myItemTimers[static_cast<int>(ItemKind::Count)] = {};
    void  ClearMyItems();                               // 自分のアイテムを全部消す(落ちた時・試合の始まり)
    static float ItemDurationOf(int kind);              // アイテムの効く時間(秒。スターだけ短い)
    // アイテムを拾った瞬間の演出。画面のふちが光り、名前と説明がぽんと出て、紙吹雪が舞う
    float m_itemFxTime = -1.0f;                        // 拾ってからの秒(負なら演出なし)
    int   m_itemFxKind = 0;                             // 拾ったアイテム
    // 紙吹雪1枚(位置 x,y は画面の割合、vx,vy はその速さ、rot・spin は回転と回る速さ、life は残りの秒)
    struct ItemConfetti { float x, y, vx, vy, rot, spin, life; unsigned int color; };
    std::vector<ItemConfetti> m_itemConfetti;          // 今舞っている紙吹雪
    std::unordered_map<int, float> m_starHitCooldown;   // スターで触れた相手 → また吹っ飛ばせるまでの秒(審判をしないサーバーの時だけ使う)
    void StartItemPickupFx(int kind);                   // 拾った瞬間の演出を始める(音・振動・旗も)
    float m_selfBodyScale = 1.0f;                       // 自分の体の大きさの倍率(ジャンボの間は大きい。当たり判定と見た目に掛ける。g_selfBodyScale にも写す)
    bool  HasMyItem(ItemKind kind) const { return m_myItemTimers[static_cast<int>(kind)] > 0.0f; }  // その種類のアイテムが今自分に効いているか
    int   MyItemFlags() const;                           // 自分のアイテムを状態のビットにする(WeaponFlag::Dumbbell・Jumbo・Sneaker・Star)
    void  ApplyItemPickup(int kind);                    // 拾ったアイテムの効き目を受け取る(ばんそうこうはその場で%を減らす)
    static const char* ItemName(int kind);              // アイテムの名前(画面に出す)
    static unsigned int ItemColor(int kind, int alpha); // アイテムの色(ImU32)
    void  UpdateItems(float deltaSeconds);              // 毎フレーム: 拾った演出・効き目の時間を進め、試合中ならホストがアイテムを出し、触れた物を拾う
    void  DrawItems();                                  // 置いてあるアイテムを描く
    void  DrawItemOverlay(ImDrawList* dl);              // アイテムの名前の札と、自分のアイテムの残り時間を画面に描く
    // ---- UpdateItems・DrawItemOverlay の部品(W・H は画面の幅・高さ(ピクセル)) ----
    void  UpdateItemPickupFx(float deltaSeconds);       // 拾った瞬間の演出と紙吹雪を進める
    void  TickItemTimers(float deltaSeconds);           // 自分のアイテムの効き目の時間・置いてあるアイテムの寿命
    void  SpawnItemsAsHost(float deltaSeconds);         // ホスト: 空いている場所にアイテムを出す(審判ありの試合中はサーバーが出すので何もしない)
    void  PickUpTouchedItem();                          // 触れたアイテムを拾う(審判なしの時だけ。審判ありはサーバーが拾ったと決める)
    void  UpdateStarKnock(float deltaSeconds);          // スター: 触れた敵を吹っ飛ばす(審判なしの時だけ)
    void  DrawItemNameTags(ImDrawList* dl, ImFont* font, float W, float H);  // 置いてあるアイテムの名前の札
    void  DrawItemPickupFx(ImDrawList* dl, ImFont* font, float W, float H);  // 拾った瞬間の演出
    static void ItemPickupDescription(int kind, char* desc, size_t size);    // 拾った時に何が起きるかの説明の文
    void  DrawItemConfetti(ImDrawList* dl, float W, float H);                // 紙吹雪
    void  DrawMyItemGauges(ImDrawList* dl, ImFont* font, float W, float H);  // 自分のアイテムの残り時間のゲージ
    CMaterial m_itemMaterial;                           // アイテムの玉の色(描く時に種類の色へ書き換える)
    CMaterial m_itemRingMaterial;                       // アイテムの足元の輪の色(半透明)
    void  SpawnTackleDust(const Vector3& foot, const Vector3& dir);  // 突進中の足元に、後ろへ流れる土煙を出す
    bool  m_wasTackling = false;                       // 前フレームに自分が突進中だったか(出した瞬間を見分ける)
    std::vector<int> m_tackleHitIds;                   // 今の突進で、もう当てた相手(同じ相手に2回当てない)
    int   m_tackleTargetId = -1;                       // 狙いアシストで追いかけている敵(-1=いない)
    bool  m_tackleWasReady = true;                     // 前のフレームに突進を出せる状態だったか(使えるようになった瞬間の合図に使う)
    float m_tackleReadyFlash = 0.0f;                   // 突進が使えるようになった瞬間に、ゲージと札を光らせる残り時間(秒、実時間)
    float m_tackleDustTimer = 0.0f;                    // 土煙を次に出すまでの残り時間(秒)

    // 音(GameSceneSounds.cpp)。自分の操作の音は「前のフレームと比べて変わった瞬間」に鳴らすので、前のフレームの様子を覚えておく
    void  UpdateActionSounds();                        // 持ち替え・構え・ダッシュ・リロード・溜めの音
    void  UpdateMatchSounds();                         // 試合開始・残り5秒の秒読み・制圧が進んだ音
    int   m_sndPrevWeapon = -1;                        // 前のフレームに持っていた武器(-1=まだ見ていない)
    bool  m_sndPrevArc = false;                        // 前のフレームの撃つ向き(曲射か)
    bool  m_sndPrevGuard = false;                      // 前のフレームに構えていたか
    bool  m_sndPrevDash = false;                       // 前のフレームにダッシュしていたか
    bool  m_sndPrevReload = false;                     // 前のフレームにリロードしていたか
    bool  m_sndPrevChargeFull = false;                 // 前のフレームに溜めきっていたか
    bool  m_sndIntroRunning = false;                   // 前のフレームに試合開始の演出中だったか(終わった瞬間に開始の音)
    int   m_sndCountdownSec = 99;                      // 最後に秒読みを鳴らした残り秒数
    int   m_sndCaptureStep = 0;                        // 最後に音を鳴らした制圧の段階(10%ごと)
    std::unordered_map<int, bool> m_sndRemoteTackling; // 相手ごとの、前のフレームに突進していたか(出した瞬間に音)
    float m_parryFlashTimer = 0.0f;                    // パリィした本人の画面の白い光の残り時間(秒、実時間)
    float m_hitStopTimer = 0.0f;                       // ヒットストップの残り時間(秒、実時間)。この間はゲームの進みを止める
    float m_parryHitStop = 0.08f;                      // パリィのヒットストップの長さ(秒。F1の「手応え」で調整。0.15は重すぎた)

    GamePhase m_phase = GamePhase::LobbyMenu;

    // フェーズ切替のカバー演出(パッと切り替わるとショボいので、必ず短い遷移を挟む)。
    // m_coverTimerがm_coverDurationから0へ減っていく。中間点で実際のフェーズ切替(ApplyPhase)を行う
    float     m_coverTimer = 0.0f;
    float     m_coverDuration = 0.0f;
    bool      m_coverApplied = false;                       // 中間点でApplyPhaseを済ませたか
    bool      m_coverFullBlack = true;                      // 完全な黒(ロビー↔試合) or 軽いフェード(ロビー↔練習)
    GamePhase m_coverTargetPhase = GamePhase::LobbyMenu;    // 切替先
    int       m_coverFunctionId = -1;                       // カバー描画HUDの登録ID

    // ロビー(待機)。複数クライアントの参加タイミングがズレても試合クロックが揃うよう、
    // 全員の合図が揃うまで制圧ゲージ・タイマーを進めない
    bool      m_matchStarted = false;         // m_phase==Match と同じ(古い処理がこの名前で見ているので残している。ApplyPhaseで同期)
    long long m_myConnectedAtEpochMs = 0;     // 自分が接続した時刻(エポックミリ秒)。ホスト判定の材料としてinit()で記録
    bool      m_localReadyForMatch = false;   // 自分の準備OK状態(ホスト以外が押す)
    bool      m_localWantsMatchStart = false; // ホストが試合開始を押したか(押したら以後ずっとtrueを送り続ける)
    bool      m_startRequestSent = false;     // 開始を押した時のルールを送ったか(サーバーの合図を待つ間に何度も送らないため)
    float     m_demoAutoStartTimer = 0.0f;    // デモの自動試合開始: 人数と準備OKがそろってからの秒(3秒で始める)
    int       m_lobbyFunctionId = -1;         // ロビーGUIの登録ID(dispose()で解除するために保持)
    std::unordered_map<int, float> m_bannerAnim;  // playerId -> 名簿のカードを、マウスを乗せて広げる動きの進み(0=ふだん, 1=広げきった)

    // ロビーの「オプション」パネル(ニックネーム変更・陣営変更)。試合開始前だけ開けるようにする
    bool      m_lobbyOptionsOpen = false;     // オプションパネルを開いているか
    bool      m_lobbyHowToOpen = false;       // 「遊び方」(操作の一覧)を開いているか
    bool      m_lobbyStatsOpen = false;       // 「戦績」(サーバーのMySQLのまとめ)を開いているか
    bool      m_lobbyModelOpen = false;       // 「キャラ」(モデルを変える)を開いているか
    bool      m_lobbyRulesOpen = false;       // 「ルール」(勝ち方・ふっとび%などの決まり)を開いているか
    void      DrawLobbyModelPicker();         // 「キャラ」の窓: ◀▶で選ぶと、その場で自分のモデルが変わる
    double    m_lobbyStatsRequestedAt = -100.0;  // 最後にサーバーへ戦績を頼んだ時刻(ImGuiの時計。開いている間は10秒おきに頼み直す)
    char      m_nicknameEditBuf[16]{};        // ニックネーム編集欄の入力バッファ(PlayerState.nicknameと同じ長さ)
    bool      m_nicknameEditBufInitialized = false;  // 上記バッファに現在のニックネームを一度だけ流し込んだか
    int       m_lobbyOptionsFunctionId = -1;  // オプションパネルの登録ID(dispose()で解除するために保持)
    bool      m_pendingReturnToTitle = false; // オプションの「タイトルに戻る」が押されたフラグ。実際の遷移はupdate()で行う

    bool m_cursorHidden = false;        // マウスカーソルを非表示にしているかどうか（Escでトグル）

    std::vector<std::string> m_collidingNames;  // 今フレーム当たっている全オブジェクトの名前

    bool m_showCollisionBoxes = false;                    // 当たり判定箱をワイヤーフレーム表示するかどうか(F2)。自分だけでなく通信中の相手も表示する

    // F2可視化用の当たり判定ボックス一式(メッシュ+描画)。モデルIDをキーにキャッシュする
    struct CollisionBoxVisual
    {
        std::unique_ptr<CBoxMesh> mesh;
        std::unique_ptr<CMeshRenderer> renderer;
    };
    std::unordered_map<std::string, CollisionBoxVisual> m_collisionBoxVisuals;

    std::vector<CParticle> m_particles;                 // 現在有効なパーティクル一覧
    std::unique_ptr<CBoxMesh> m_particleMesh;           // パーティクル共有の箱メッシュ(色は白、Materialで着色する)
    std::unique_ptr<CMeshRenderer> m_particleRenderer;  // 上記の描画担当
    CMaterial m_particleMaterial;                        // パーティクル用マテリアル(色を毎回SetMaterialで更新する)

    std::vector<Bullet> m_bullets;                      // 現在飛んでいる弾一覧
    std::unique_ptr<CSphereMesh> m_bulletMesh;          // 弾の共有球メッシュ
    std::unique_ptr<CMeshRenderer> m_bulletRenderer;    // 上記の描画担当
    CMaterial m_bulletMaterial;                          // 弾用マテリアル
    CMaterial m_chargedBulletMaterial;                   // 溜め撃ちの弾用マテリアル(普通の弾と見分けられるよう、白に近い明るい色)
    float m_bulletRadius = 0.25f;                        // 弾の見た目の半径(ImGuiでリアルタイム調整、変更時はメッシュ再生成が必要)
    Vector3 m_bulletColor = Vector3(1.0f, 0.9f, 0.3f);   // 弾の色(ImGuiでリアルタイム調整)

    // このフレームで起きた、まだ送っていない合図(自分の発射・自分の弾のブロック/被弾/パリィの通知)。
    // フレームの終わりに全部をGameEventPacketで1件1通ずつ送る(1フレームに同じ種類が何件起きても落とさないため)
    std::vector<GameEventPacket> m_pendingEvents;
    void QueueEvent(GameEventType type, int targetId, float damage);  // 宛先・ダメージ量だけの合図(命中・パリィ)を予約する

    // 試合の見せ場(GameSceneMatchHud.cpp)。終盤の告知、撃破・盾破壊・連続パリィの演出、キルログ、決着のスローと戦績
    struct MatchStats
    {
        std::string name;      // 表示名(抜けた後も戦績に残すので写しておく)
        int team = 0;          // 陣営(PlayerTeam を int にした物)
        int kills = 0;         // 撃破した数(跳ね返した弾での撃破も含む)
        int shieldBreaks = 0;  // 盾を壊した数
        int parries = 0;       // パリィした数
        int deaths = 0;        // 撃破された数
    };
    struct KillLogEntry
    {
        std::string attacker;  // やった人の名前
        int attackerTeam;      // やった人の陣営
        std::string victim;    // やられた人の名前
        int victimTeam;        // やられた人の陣営
        const char* verb;      // 名前の後ろに付ける言葉(「を撃破」など)
        bool involvesMe;       // 自分が関わっている行か(目立たせる)
        float age;             // 出てからの時間(秒、実時間)
    };
    std::unordered_map<int, MatchStats> m_matchStats;  // プレイヤーIDごとの戦績
    std::vector<KillLogEntry> m_killLog;   // キルログ(新しいものが後ろ)
    int   m_matchHudFunctionId = -1;       // 告知・カウントダウン・キルログ・戦績の描画HUD関数の登録ID(dispose()で解除するために保持)
    std::string m_announceText;            // 終盤の告知の文字
    uint32_t m_announceColor = 0;          // 終盤の告知の色
    float m_announceTimer = 0.0f;          // 終盤の告知の残り表示時間(秒、実時間)
    bool  m_announcedTime60 = false;       // 残り60秒の告知を出したか
    bool  m_announcedTime30 = false;       // 残り30秒の告知を出したか
    bool  m_announcedCapture75 = false;    // 制圧75%の告知を出したか(ゲージが大きく戻ったらまた出す)
    bool  m_announcedCapture90 = false;    // 制圧90%の告知を出したか(同上)
    int   m_killStreak = 0;                // 続けて倒した数
    float m_killStreakTimer = 0.0f;        // 連続撃破が途切れるまでの残り時間(秒)
    int   m_parryChain = 0;                // 続けてパリィした数
    float m_parryChainTimer = 0.0f;        // 連続パリィが途切れるまでの残り時間(秒)
    float m_matchEndSlowTimer = 0.0f;      // 決着のスローの残り時間(秒、実時間)
    bool  m_scoreboardHeld = false;        // 試合中にTabを押している間だけtrue(戦績の表を出す)
    bool  m_lateJoinSpectating = false;    // 試合の途中に入ったので、この試合だけ観戦にしているか(ロビーへ戻る時にロビーで選んでいた陣営へ戻す)
    float m_outcomeBannerScale = 1.0f;     // 判定バナーの大きさの倍率(決着の時だけ大きくする)
    bool  m_outcomeBannerLocked = false;   // 決着の表示を、後から届いた判定で上書きしないための印
    void UpdateMatchHighlights(float realSeconds);  // 終盤の告知を判定し、演出のタイマーと戦績の名前を更新する

    // --- 決着後の結果画面 ---
    // 結果を出す間はHUD(%・ゲージ・武器)を隠し、陣営ごとのカード・MVP・紙吹雪で、コミカルに締める
    // (HUDが残ったままだと、だれが活躍したかが目に入らないため)
    bool IsResultScreen() const { return m_matchOver && m_matchEndSlowTimer <= 0.0f; }  // 決着のスローが終わり、結果画面を出している間
    bool IsBoardOpen() const { return IsResultScreen() || m_scoreboardHeld; }            // 結果画面か、試合中にTabで戦績の表を出している間(照準・盾のマークを隠す)
    void DrawResultScreen();                 // 結果画面を描く(ほかのHUDより手前。下の部品を順に呼ぶ)
    // ---- DrawResultScreen の部品(GameSceneMatchHud.cpp) ----
    // 結果画面の部品が使う値
    struct ResultFrame
    {
        ImDrawList* dl = nullptr;      // 一番手前の描画リスト
        ImFont* jpFont = nullptr;      // 名前・日本語
        ImFont* displayFont = nullptr; // 見出し・数字(英数字だけ)
        float W = 0.0f, H = 0.0f;      // 画面の幅・高さ
        float s = 1.0f;                // 画面の高さに合わせた倍率
        float now = 0.0f;              // 実時間(決着のスローに関係なく進む)
        float dt = 0.0f;               // 紙吹雪を動かす時間
        float t = 0.0f;                // 結果画面を出してからの秒
        int winnerTeam = 0;            // 勝った陣営
        bool spectator = false;        // 観戦の人か
        bool won = false;              // 自分から見て勝ったか(観戦の人は勝ちと同じ演出)
        ImU32 winColor = 0;            // 勝った陣営の色
        ImVec2 titleCenter;            // 見出しの真ん中
        float coverProgress = -1.0f;   // ロビーへ戻る暗転の進み(-1=暗転していない)
    };
    struct ResultRow { int id; MatchStats stats; int score; };  // 名簿の1人分(score=活躍の点)
    struct ResultTeams
    {
        std::vector<ResultRow> teams[2];  // 0=銃の陣営, 1=盾の陣営(活躍の点の高い順)
        int mvpId = -1;                   // MVPの人(いなければ-1)
        int mvpScore = 0;                 // MVPの点
    };
    struct ResultCardLayout  // カードの並べ方
    {
        float cardW = 0, cardGap = 0, headerH = 0, columnHeaderH = 0, rowH = 0, cardH = 0, cardTop = 0, columnW = 0, innerPad = 0, mvpAt = 0;
    };
    ResultFrame MakeResultFrame(float coverProgress);
    static ImU32 ResultTeamColor(int team);                 // 陣営の色(銃の陣営=ピーチ、盾の陣営=空色)
    void StartResultScreenOnce(const ResultFrame& f);       // 出始めの1回だけ(時刻を覚える・勝った時の紙吹雪)
    void DrawResultBackground(const ResultFrame& f);        // 暗くして、見出しの後ろに回る光の筋
    void DrawResultTitle(const ResultFrame& f);             // VICTORY! / DEFEAT... と、何で決まったか
    ResultTeams BuildResultTeams(int winnerTeam);           // 陣営ごとの名簿とMVP
    void DrawResultTeamCards(const ResultFrame& f);         // 陣営ごとのカード
    void DrawResultTeamCard(const ResultFrame& f, const ResultCardLayout& L, const ResultTeams& rt, int ti);  // カード1枚
    // ---- DrawResultTeamCard の部品 ----
    struct ResultCardPlace  // カード1枚の置き場所と色(出てくる途中の値も入る)
    {
        ImVec2 c0{}, c1{};        // カードの左上・右下
        ImU32  color = 0;         // 陣営の色
        float  alpha = 1.0f;      // 出てくる途中の濃さ
        float  columnsLeft = 0.0f; // 数字の列の左の端
    };
    void DrawResultCrown(const ResultFrame& f, const ResultCardLayout& L, const ResultCardPlace& c);  // 勝った方の王冠と WIN!
    void DrawResultColumnHeaders(const ResultFrame& f, const ResultCardLayout& L, const ResultCardPlace& c, float y);  // 数字の列の見出し
    void DrawResultRow(const ResultFrame& f, const ResultCardLayout& L, const ResultCardPlace& c, const ResultTeams& rt, const ResultRow& row, float rowY, float rp);  // 1人分の段
    void DrawResultReturnCountdown(const ResultFrame& f);   // ロビーへ戻るまでの秒
    void DrawResultConfetti(const ResultFrame& f);          // 紙吹雪
    void DrawResultCoverOverlay(const ResultFrame& f);      // ロビーへ戻る暗転を、結果画面の上にも重ねる
    struct Confetti
    {
        float x, y;      // 位置(画面のピクセル)
        float vx, vy;    // 速さ(ピクセル/秒)
        float angle;     // 回転(ラジアン)
        float spin;      // 回る速さ(ラジアン/秒)
        float w, h;      // 紙の大きさ(ピクセル)
        float sway;      // ひらひら揺れる位相
        uint32_t color;  // 色
    };
    std::vector<Confetti> m_confetti;        // 結果画面で降らせる紙吹雪
    float m_resultShownAt = -1.0f;           // 結果画面を出し始めた時刻(ImGuiの時刻。-1=まだ出していない)
    bool  m_resultMvpSounded = false;        // MVPの札が出た時の音を鳴らしたか
    int   m_resultHudFunctionId = -1;        // 結果画面のHUD関数の登録ID(dispose()で解除する)

    // --- 初めての人向けのヒント ---
    // 遊び方の画面を開かない人でも、得意技や「%」の意味に気づけるよう、きっかけが来た時に画面の下へ一言ずつ出す。
    // 同じヒントは起動してから1回だけ(練習で見たら試合では出さない)。ロビーの設定で消せる
    enum class HintId { GunCharge = 0, ShieldTackle, GunArc, ShieldParry, KnockHigh, Count };
    void ShowHint(HintId id);                // まだ出していないヒントなら、出す順番に並べる
    void UpdateHints(float realSeconds);     // きっかけを見張り、出ているヒントの残り時間を減らす
    void DrawHint();                         // 画面の下の真ん中に、押すボタンの札と一言を出す
    bool CanShowHint() const;                // 今ヒントを出してよい場面か(練習・試合中で、生きていて、決着前)
    bool HintFitsMyTeam(int index) const;    // そのヒントの技を、今の自分の陣営が使えるか(曲射・溜め撃ちは銃、突進・パリィは盾だけ)
    int   m_hintCurrent = -1;                // 今出しているヒント(HintIdの番号。-1=無し)
    float m_hintTimer = 0.0f;                // 今のヒントの残り表示時間(秒)
    float m_hintShownAt = 0.0f;              // 今のヒントが出た時刻(ImGuiの時刻。ぽよんと出る演出の起点)
    float m_hintPhaseTime = 0.0f;            // 練習・試合に入ってからの時間(最初のヒントは少し落ち着いてから出す)
    int   m_hintBlockedShots = 0;            // 自分の弾が盾に止められた回数(曲射のヒントのきっかけ)
    int   m_hintPlainBlocks = 0;             // パリィにならずにガードした回数(パリィのヒントのきっかけ)
    std::vector<int> m_hintQueue;            // 出す順番を待っているヒント
    int   m_hintHudFunctionId = -1;          // ヒントのHUD関数の登録ID(dispose()で解除する)
    // サーバーとの接続が切れた時のつなぎ直し
    bool  m_hadConnection = false;   // 一度でもサーバーにつながったか(つながっていないオフラインの時は何もしない)
    bool  m_netLost = false;         // 今、接続が切れているか(画面の上に知らせを出す)
    float m_reconnectWait = 0.0f;    // 次につなぎ直しを試すまでの秒
    int   m_reconnectTries = 0;      // つなぎ直しを試した回数
    void Announce(const std::string& text, uint32_t color);  // 終盤の告知を出す
    void OnMyParry();  // 自分のパリィの演出(続けて決めるほど表示と揺れが大きくなる)
    void ApplyHighlightEvent(GameEventType type, int victimId, int attackerId);  // 撃破・盾破壊を戦績とキルログに反映し、自分がやった人なら演出を出す
    void AddKillLog(GameEventType type, const std::string& attacker, int attackerTeam, const std::string& victim, int victimTeam, bool involvesMe);  // キルログに1行足す
    void ShowMyHighlight(GameEventType type);  // 自分がやった時の演出(撃破は続けて倒すと連続の表示になる)
    void TestHighlight(GameEventType type);    // F1の「演出を試す」。自分の画面にだけ演出とログの行を出す(全員には知らせず、戦績にも数えない)
    void ReportMyLoss(GameEventType type, int attackerId);  // 自分がやられたことを全員へ知らせ、自分の画面にも反映する
    std::string HighlightName(int playerId);  // 戦績に写してある表示名を返す
    void DrawLobbyStats();  // ロビーの「戦績」のパネルを描く
    // 戦績のパネルの部品。f は描く先・文字・倍率・中身の幅
    struct LobbyStatsFrame
    {
        ImDrawList* dl = nullptr;       // 描く先
        ImFont*     display = nullptr;  // 見出し・大きな数字の文字
        float       s = 1.0f;           // 画面の大きさに合わせる倍率
        float       fontSize = 0.0f;    // ふつうの文字の大きさ
        float       w = 0.0f;           // 中身の幅(スクロールする中身の窓を開いてから入れる)
    };
    void DrawStatsHeader(const LobbyStatsFrame& f, const DbStats& db, bool have);  // 見出しと閉じるボタン
    void DrawStatsWaiting(bool have, double now);                                  // まだ届いていない・記録が無い
    void DrawStatsTotals(const LobbyStatsFrame& f, const DbStats& db);             // 大きな数字(試合・遊んだ人・入室)
    void DrawStatsWinRatio(const LobbyStatsFrame& f, const DbStats& db);           // 銃の陣営と盾の陣営の勝ちの割合
    void DrawStatsPerDay(const LobbyStatsFrame& f, const DbStats& db);             // 日ごとの試合の数(棒グラフ)
    void DrawStatsRanking(const LobbyStatsFrame& f, const DbStats& db);            // ランキングの表
    void DrawStatsRankRow(const LobbyStatsFrame& f, const DbStats::Rank& r, size_t i, bool me);  // ランキングの1行
    void DrawStatsRecent(const LobbyStatsFrame& f, const DbStats& db);             // 最近の試合の表
    void DrawMatchHud();  // 告知・カウントダウン・キルログ・戦績を描く
    // 試合のHUDの部品(DrawMatchHud が順に呼ぶ)
    void DrawMatchEndDim();                   // 決着のスローの間、画面を暗くする
    void DrawAnnouncement();                  // 終盤の告知(「拠点が危険!」など)
    void DrawFinalCountdown(bool counting);   // 残り10秒のカウントダウン
    void DrawKillLog();                       // 右上のキルログ
    void DrawScoreboard(bool preview);        // 途中のスコアの表(Tab)
    static int ActivityScore(const MatchStats& stats);  // 活躍の点(撃破×2+盾破壊+パリィ)

    // 判定バナー: パリィ・ガード・ヒット・撃破・決着・つなぎ直しなどの結果を、画面の上の真ん中に大きく一定時間出す(練習・試合の両方)。
    // 防御側も、自分がパリィできたかがすぐ分かるようにするため
    std::string m_outcomeBannerText;    // 表示するテキスト(空なら非表示)
    float       m_outcomeBannerColor[3] = { 1.0f, 1.0f, 1.0f };  // テキスト色(RGB、0〜1。例: パリィ=緑, ガード=黄, ヒット=赤)
    float       m_outcomeBannerTimer = 0.0f;  // 残り表示時間(秒)。0以下で非表示
    float       m_outcomeBannerShownAt = -100.0f;  // バナーを出した時刻(ImGuiの実時間。出た瞬間にぽよんと膨らませるため)
    int         m_outcomeBannerFunctionId = -1;  // バナー描画HUD関数の登録ID(dispose()で解除するために保持)

    // 攻防の手応え(GameSceneFeedback.cpp)。ガードできているか・当たったかを画面で分かるようにする。
    // 盾を持つ時はブロック/パリィでのカメラの揺れと火花(一人称の時は画面下の半透明の盾も)、
    // 銃を持つ時はヒットマーカー+発射の反動で伝える。どれも3Dモデルを増やさず、HUDと同じ2D描画だけで作っている
    struct ScreenSpark { float x, y, vx, vy, life, maxLife; uint32_t color; };  // 画面座標で飛ぶ火花1粒
    std::vector<ScreenSpark> m_screenSparks;
    float    m_shakeTimer = 0.0f;          // カメラの揺れの残り時間(秒)
    float    m_shakeAmplitudeDeg = 0.0f;   // 今回の揺れの強さ(度)
    float    m_shakeYawOffset = 0.0f;      // 今フレームの揺れ(ラジアン)。UpdateCameraで視点角度に足す(見た目だけで弾道は変えない)
    float    m_shakePitchOffset = 0.0f;
    float    m_recoilKick = 0.0f;          // 発射の反動による見た目上の見上げ量(ラジアン)。時間で0へ戻る
    float    m_hitMarkerTimer = 0.0f;      // ヒットマーカーの残り表示時間(秒)
    // 自分の画面でパリィが決まったのが見えて、演出とパリィが決まった印(空振りの待ち時間を付けない)を先に出してからの残り時間(秒)。
    // この間に撃った側からパリィ通知が届いたら、演出は出し直さずにパリィのご褒美(盾の耐久が戻る。%を減らす量 parryRewardHeal は既定0)だけ受け取る
    float    m_predictedParryTimer = 0.0f;
    uint32_t m_hitMarkerColor = 0xFFFFFFFF;
    float    m_shieldOverlayRaise = 0.0f;  // 画面下の盾のせり上がり具合(0=構えただけ、1=ガード中)
    float    m_shieldOverlayKick = 0.0f;   // ブロック/パリィで画面下の盾が押し下げられた量(時間で0へ戻る)
    float    m_feedbackTime = 0.0f;        // 揺れの波形を作るための経過時間(秒)
    // 以下はF1の「手応え」タブで調整する値
    float m_blockShakeDeg = 0.6f;          // ブロックした時の揺れの強さ(度)
    float m_parryShakeDeg = 1.4f;          // パリィした時の揺れの強さ(度)
    float m_shakeDuration = 0.25f;         // 揺れが収まるまでの時間(秒)
    float m_recoilDeg = 1.0f;              // 1発ごとの反動の跳ね上がり(度)
    float m_recoilRecoverSpeed = 14.0f;    // 反動が戻る速さ(大きいほど早く戻る)
    float m_hitMarkerDuration = 0.25f;     // ヒットマーカーの表示時間(秒)
    int   m_sparkCount = 16;               // ブロック1回で出す火花の数(パリィはこの1.5倍)
    float m_shieldRaiseSpeed = 16.0f;      // 画面下の盾がせり上がる/下がる速さ

    // 練習のダミー(F1の練習タブで出す。ガードの確かめ用): 固定位置のダミーが一定間隔で自分に向けて撃ってくる。
    // 相手のプレイヤーが居なくても、1人でガード・パリィの判定を試せる
    bool    m_practiceModeEnabled = false;    // ダミーが有効か
    Vector3 m_practiceDummyPos{};             // ダミーの位置(足元)。有効にした瞬間の自分の8m前(壁があれば手前)に固定する
    float   m_practiceFireTimer = 0.0f;       // 次にダミーが発射するまでの残り時間(秒)
    float   m_practiceFireInterval = 1.0f;    // ダミーの発射間隔(秒)。実際の銃のBalanceConfig::fireCooldownとは別に、検証用に自由に調整できるようにする
    CMaterial m_practiceDummyMaterial;        // ダミーの見た目用。自分のモデルを単色に塗り替えて表示する(実プレイヤーと見分けが付くように)

    int m_bulletHitCount = 0;              // 弾が何かにHITした回数(デバッグ表示用の累計)
    std::string m_lastBulletHitName;       // 直近で弾が当たった相手の名前(デバッグ表示用)
    std::string m_lastBulletOutcome;       // 直近の判定結果(Hit/Parry/Block/Blast、デバッグ表示用)
};
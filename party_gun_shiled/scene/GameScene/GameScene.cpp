// ゲーム画面(GameScene)の入口: init(準備)・update(毎フレームの進行)・draw(3D描画)・dispose(後片付け)。
// 細かい処理は GameScene*.cpp に分けてあり、このファイルは順番に呼ぶ役と、準備の部品だけを持つ
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../system/GameSystems/meshmanager.h"      // 読み込んだメッシュとシェーダーの置き場(MeshManager / ShaderManager)
#include <assimp/anim.h>                               // クリップの中身(aiAnimation の名前・長さ)
#include "../../../shared/ConnectCode.h"          // 接続コード(別回線のつなぎ先)
#include "../../system/UI/TuningStore.h"               // F1で調整した値の保存
#include "../../system/Rendering/CShader.h"            // シェーダー
#include "../../system/SceneCore/scenemanager.h"       // シーンの切り替え
#include "../../system/SceneCore/SceneClassFactory.h"  // 名前でシーンを作る登録

using namespace GameSceneHelpers;

// ゲーム画面に入った時に1回だけ呼ばれる(シーンの切り替えから)。準備することごとの関数を順に呼ぶ。部品はこの下に同じ順で並ぶ
void GameScene::init()
{
    printf("[GameScene] init : モデル読込テスト\n");
    ReadDevEnvFlags();  // 開発用の環境変数(PGS_SHOW_HITBOX・PGS_HUD_PREVIEW)

    m_myPlayerId = static_cast<int>(GetCurrentProcessId());  // プロセスIDを自分のプレイヤーIDにする

    // カメラの基本設定（位置・注視点は毎フレームUpdateCamera()で上書きされる）
    m_camera.Init();
    m_camera.SetUP(Vector3(0.0f, 1.0f, 0.0f));
    m_sky.Init();

    CreateShaders();       // 3Dモデル用のシェーダー(スキン無し・スキン有り)
    LoadMyModel();         // 自分が選んだモデルと、練習ダミーのアニメーター
    CreateMyPlayer();      // 操作キャラ・調整値・マップの大きさ・スポーン位置

    CreateWorld();             // 地面・壁・遮蔽物を生成(配置はMapLayout)
    CreateBase();              // 拠点(制圧対象)のゾーンを生成
    m_matchTimeRemaining = BalanceConfig::matchTimeLimit;  // 試合タイマーを制限時間で初期化
    RecordMyConnectTime();     // ロビーのホスト判定に使う、自分の接続時刻

    // 当たり判定可視化用の箱はモデルIDごとに遅延生成するため、ここでの事前生成は不要(GetCollisionBoxVisual参照)
    CreateParticleAssets();    // 切断演出用のパーティクル共有メッシュ・マテリアルを生成
    CreateBulletAssets();      // 弾の共有メッシュ・マテリアルを生成
    CreateEffectAssets();      // 光の柱・ダミー・陣営の縁取り・盾の光・足元の輪・爆発・アイテム・パリィの光
    UpdateCamera(0);           // 初期フレーム用にカメラ位置を一度計算しておく

    RegisterDebugTabs();  // F1 の調整の窓のタブ
    RegisterHuds();       // 画面の表示(HUD)。登録した順に描く(後ほど手前)
    ConnectToServer();    // サーバーへつなぐ(見つからなくてもオフラインで続ける)

    // 開始時はロビーメニュー(m_phaseの既定値)。メニュー操作用にカーソルを表示しておく。
    // カーソルの非表示切替は、練習・試合フェーズへ移る時にApplyPhase()内で行う
    m_phase = GamePhase::LobbyMenu;
    m_cursorHidden = false;
    SetCursorShown(true);
    ClipCursor(nullptr);
}

// 開発用の環境変数を読む
void GameScene::ReadDevEnvFlags()
{
    // 開発用: 環境変数 PGS_SHOW_HITBOX を付けて起動すると、最初から当たり判定の枠を出す(F2と同じ)。
    // F2はDirectInputで読むので外から押せず、当たり判定をモデルに合わせる時に画面を撮って確かめるため
    {
        char* flag = nullptr;  // 環境変数の中身
        size_t len = 0;
        if (_dupenv_s(&flag, &len, "PGS_SHOW_HITBOX") == 0 && flag != nullptr) { m_showCollisionBoxes = true; free(flag); }
    }
    // 開発用: 環境変数 PGS_HUD_PREVIEW を付けて起動すると、F1の「HUD」タブの「プレビュー表示」をONにした状態で始める。
    // 普段は出ない状態のHUD(撃破中・盾破壊・リロード・弾数など)も見本の値で全部出るので、HUDを直した後に画面を撮って確かめられる
    {
        char* flag = nullptr;  // 環境変数の中身
        size_t len = 0;
        if (_dupenv_s(&flag, &len, "PGS_HUD_PREVIEW") == 0 && flag != nullptr) { HudLayout::SetPreview(true); free(flag); }
    }
}

// 3Dモデル用のシェーダーを作って名前付きで登録する(プロセスで初回だけ。タイトルで作ってあれば何もしない)
void GameScene::CreateShaders()
{
    // 3Dモデル用シェーダーを生成し名前付きで登録(スキンなし。地面・拠点ゾーン・弾等に使う)
    if (!ShaderManager::Get<CShader>("Shader3D"))
    {
        auto shader = std::make_unique<CShader>();  // 頂点・ピクセルシェーダーの保持先
        shader->Create("shader/toonVS.hlsl", "shader/toonPS.hlsl");  // トゥーン調(くっきりした陰影で、おもちゃっぽく見せる)
        ShaderManager::Register<CShader>("Shader3D", std::move(shader));
    }

    // ボーンスキニング用シェーダー(キャラクター用。骨に合わせて頂点を動かす)を名前付きで登録
    if (!ShaderManager::Get<CShader>("Shader3DSkin"))
    {
        auto shader = std::make_unique<CShader>();
        shader->Create("shader/toonSkinVS.hlsl", "shader/toonPS.hlsl");  // トゥーン調(上と同じピクセルシェーダー)
        ShaderManager::Register<CShader>("Shader3DSkin", std::move(shader));
    }
}

// 自分が選んだモデルをassimp経由で読み込む(相手のモデルは、そのプレイヤーIDを初めて見た時にupdate()側で遅延読み込みする)。
// メッシュ本体(CAnimationMeshBlender)はMeshManagerで「初回のみ」読み込みプロセス全体で使い回す。
// AssimpPerse.cpp側はアニメーション用ポインタを無効にしないためAssimp::Importerをプロセス終了まで
// ずっと保持し続ける仕様のため、もし毎回(=ロビー再入場のたびに)再読み込みするとImporterが際限なく
// 積み上がりメモリを圧迫し、フリーズする不具合の原因になる(複数クライアントでの
// 再入場テストで見つかった。詳細はparty_gun_shiled_解説メモ.docx参照)。
// 各プレイヤー専用のCAnimationObject(m_playerAnimators)はGameSceneインスタンスごとに毎回作り直すが、
// 中身はGPU定数バッファと現在フレームだけの軽いオブジェクトなので、キャッシュ済みメッシュを
// SetAnimationMesh()で指すだけでよい。
// CAnimationMeshBlenderは専用のMeshRendererを別登録しない(描画は内部のm_StaticMeshRendererで完結する)ため、
// キャッシュ済みかどうかはContainsRenderer()ではなくContainsMesh()で判定する(ModelCatalog::EnsureLoaded内で対応)
void GameScene::LoadMyModel()
{
    auto* myMesh = ModelCatalog::EnsureLoaded(GameSession::GetModelId());
    if (myMesh)
    {
        m_myModelAnimations = myMesh->GetAnimations();  // Animation Testパネル(自分のモデルのクリップ一覧)用
    }

    // 練習モードのダミー専用アニメーター(ネットワークプレイヤーではないので固定でIdleを回す)。
    // 見た目は自分のモデルを流用する(色を変えて実プレイヤーと見分ける)
    m_dummyAnimator.Init();
    m_dummyAnimator.SetAnimationMesh(ModelCatalog::EnsureLoaded(GameSession::GetModelId()));
}

// 操作キャラクターを生成し初期化(人間入力コントローラーを差し込み、自分の選んだ陣営を設定する)
void GameScene::CreateMyPlayer()
{
    m_humanController = std::make_unique<HumanController>();
    m_demoBot = std::make_unique<DemoBotController>();
    m_isBotMode = false;
    m_player = std::make_unique<Player>(this);
    m_player->SetController(m_humanController.get());
    m_player->SetTeam(GameSession::GetMyTeam());
    m_player->init();

    // 陣営別・人数分散のスポーン地点へ配置し直す(Player::init()の既定は原点固定のため)。
    // 全員が同じ座標に重なったままだと、プレイヤー同士の押し合いで強制ワープの原因になる
    BindTuningValues();                  // F1で保存した調整値を読み込む(以下のマップ作成・カメラ設定より先に)
    MapLayout::SetSize(LobbyMapSize());  // ロビー・練習のマップの大きさ(移動速度・弾の射程もこれに合わせて決まる)
    SRT spawnSrt = m_player->getSRT();
    spawnSrt.pos = MapLayout::SpawnPosition(m_player->GetTeam(), 0);  // まだ相手の情報が無いので先頭の枠
    m_player->setSRT(spawnSrt);
}

// ロビーのホスト判定(「一番最初に接続した人」)に使う、自分の接続時刻を記録しておく
void GameScene::RecordMyConnectTime()
{
    m_myConnectedAtEpochMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    // ランチャーのデモ起動は全員がほぼ同時に接続するので、時刻で決めると起動のたびにホストが変わる。
    // 時刻の代わりに起動順を使い、デモ1を必ずホストにする(試合開始やF1の操作でホストの画面を探さなくて済むように)。
    // 実際の時刻よりずっと小さい値なので、後から手で入った人がホストを奪うこともない
    if (GameSession::IsDemoLaunch())
    {
        m_myConnectedAtEpochMs = std::max(1, GameSession::GetDemoIndex());
    }
}

// 演出・キャラに重ねる物の形と色(光の柱・練習ダミー・陣営の縁取り・盾の光・足元の輪・爆発・アイテム・パリィの光)
void GameScene::CreateEffectAssets()
{
    // 登場の演出の光の柱(色は描画のたびに陣営色と強さで書き換える)
    m_pillarMesh = std::make_unique<CCylinderMesh>();
    m_pillarMesh->Init(16, 1.0f, kSpawnPillarHeight, Color(1.0f, 1.0f, 1.0f, 1.0f));
    m_pillarRenderer = std::make_unique<CMeshRenderer>();
    m_pillarRenderer->Init(*m_pillarMesh);
    {
        MATERIAL m{};
        m.Emission = Color(1.0f, 1.0f, 1.0f, 1.0f);
        m.TextureEnable = FALSE;
        m_pillarMaterial.Create(m);
    }

    // 練習ダミー用マテリアル(ダミーは自分のモデルを使うので、赤系の単色に塗り替えて実プレイヤーと見分ける)
    {
        MATERIAL dummyMtrl{};
        dummyMtrl.Diffuse = Color(1.0f, 0.25f, 0.2f, 1.0f);
        dummyMtrl.Ambient = dummyMtrl.Diffuse;  // 光源の影響を受けず、常に発色するようにする
        dummyMtrl.TextureEnable = FALSE;
        m_practiceDummyMaterial.Create(dummyMtrl);
    }

    // 陣営色アウトライン用の単色マテリアル。Emissionだけに色を入れ Diffuse/Ambient は0にすることで、
    // シェーダーのライティング計算の影響を一切受けず「常に指定色そのまま」で出る
    // (Diffuse経由だとシーンのライトDiffuse=1.5倍で持ち上がり、明るい面が黄色っぽく飽和してしまう)
    {
        MATERIAL m{};
        m.Emission = m_gunOutlineColor;  // 銃の陣営=オレンジ(色は調整値。おもちゃ箱風のプリセットで濃くする)
        m.TextureEnable = FALSE;
        m_gunOutlineMaterial.Create(m);
    }
    {
        // 構えた盾の光るふち: 白に近い水色を、光を受けずにそのまま出す
        MATERIAL m{};
        m.Emission = Color(0.88f, 0.97f, 1.0f, 1.0f);
        m.TextureEnable = FALSE;
        m_shieldGlowMaterial.Create(m);
    }
    {
        MATERIAL m{};
        m.Emission = m_shieldOutlineColor;  // 盾の陣営=ブルー
        m.TextureEnable = FALSE;
        m_shieldOutlineMaterial.Create(m);
    }
    {
        // 半径1mの薄い円盤(アイテムの足元の輪に使う。足元の影・落とし穴・ばね床はArenaViewが描く)
        m_blobShadowMesh = std::make_unique<CCylinderMesh>();
        m_blobShadowMesh->Init(32, 1.0f, 0.01f, Color(1.0f, 1.0f, 1.0f, 1.0f));  // 白(色はマテリアルで付ける。黒だと色が出ない)
        m_blobShadowRenderer = std::make_unique<CMeshRenderer>();
        m_blobShadowRenderer->Init(*m_blobShadowMesh);
    }
    {
        // 爆発の球・アイテムの色(爆弾積み木・ばね床の見た目はArenaViewが持つ)
        MATERIAL m{};
        m.TextureEnable = FALSE;
        m.Diffuse = Color(1.0f, 0.62f, 0.9f, 0.5f);
        m_blastMaterial.Create(m);
        m_itemMaterial.Create(m);        // アイテムの玉(色は描く時に書き換える)
        m_itemRingMaterial.Create(m);  // アイテムの足元の輪(色は描く時に書き換える)
    }
    {
        // 光る殻(パリィ・アイテムの縁。最初は金)。色は描画時に強さに合わせて毎回書き換える(加算合成なので暗くするほど薄く見える)
        MATERIAL m{};
        m.Emission = Color(1.0f, 0.78f, 0.2f, 1.0f);
        m.TextureEnable = FALSE;
        m_parryAuraMaterial.Create(m);
    }
}

// F1のデバッグタブ群を登録(ウィンドウ1枚にタブで並ぶ。DebugUI::RenderDebugWindow参照)。登録した順にタブが並ぶ
void GameScene::RegisterDebugTabs()
{
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("カメラ", [this]() { DebugTabCamera(); }));

    // 当たり判定: 当たり判定箱の表示切替・接触中の相手・通信相手の受信状況・自分のふっとび%/盾の状態
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("当たり判定", [this]() { DebugTabCollision(); }));

    // 弾の見た目(大きさ・色)をリアルタイム調整する。銃の陣営の時だけ調整できる
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("弾の見た目", [this]() { DebugTabBulletLook(); }));

    // デモ用bot。このウィンドウのキャラをbotに動かしてもらうか。審査会でPC1台に複数ウィンドウを並べて見せる時用
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("デモ", [this]() { DebugTabDemo(); }));

    // バランス調整。数値チューニング専用
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("バランス", [this]() { DebugTabBalance(); }));

    // 練習ダミー(ガードの確かめ用)。固定位置のダミーが一定間隔で自分に撃ってくるので、相手プレイヤーが居なくてもガードを試せる
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("練習ダミー", [this]() { DebugTabPracticeDummy(); }));

    // マップの大きさ(小・中・大)を切り替えて試す、人数での段階分けと大きさごとの値を調整する
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("マップ", [this]() { DebugTabMap(); }));

    // 見た目(トゥーン調の陰影・空・霧・マップの模様・ライト・カメラ)を実機で調整する
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("見た目", [this]() { DebugTabLook(); }));

    // 攻防の手応え(揺れ・反動・ヒットマーカー・火花)の強さを実機で調整する
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("手応え", [this]() { DebugTabFeel(); }));

    // 人数補正タブ(ホストのみ)。想定人数を入れると、その人数での値と目安を一覧で見られる(8人を集めて試すのは難しいため)
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("人数補正", [this]() { DebugTabTeamScaling(); }));

    // HUDの表示・位置・大きさの調整(内容はHudLayout側。保存するとAssets/Config/hud_layout.txtに書き出される)
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("HUD", []()
        {
            HudLayout::DrawEditorTab();
        }));

    // アニメーション確認用チェックリストGUI(チェックを入れてる間、そのアニメーションをループ再生する)
    m_debugTabIds.push_back(DebugUI::RegisterDebugFunction("アニメーション", [this]() { DebugTabAnimation(); }));
}

// 画面表示(HUD)を登録する。毎フレーム DebugUI::Render() が登録順に呼ぶので、後に登録した物ほど手前に描かれる
void GameScene::RegisterHuds()
{
    // ロビーメニュー画面(ユナイト/DBD型)。左上=設定 / 右上=練習へ / 右下=準備完了・試合開始 / 左右=仲間と相手の名簿
    m_lobbyFunctionId = DebugUI::RegisterHudFunction([this]() { DrawLobbyMenu(); });

    // 「通信」パネル(F4で開閉)。サーバーとの往復時間と、相手ごとの往復時間・ゆらぎ・ロス率を出す。
    m_netPanelFunctionId = DebugUI::RegisterHudFunction([this]() { DrawNetPanel(); });

    // ロビーの「オプション」パネル。ニックネーム変更と陣営変更をここでまとめて行う。
    m_lobbyOptionsFunctionId = DebugUI::RegisterHudFunction([this]() { DrawLobbyOptions(); });

    // フェーズ切替のカバー演出。フェードイン→(中間点でupdate()側が実際の切替を実行)→フェードアウト。
    m_coverFunctionId = DebugUI::RegisterHudFunction([this]() { DrawPhaseCover(); });

    // HUDの配置(F1の「HUD」タブで調整・保存した値)と差し替え用テクスチャを読み込む(プロセスで初回だけ)
    HudLayout::EnsureLoaded();

    // 判定バナー(パリィ・ガード・ヒット・撃破・決着など)を画面の上の真ん中に大きく出す。F1でのデバッグ表示切替に関係なく常に描画する
    m_outcomeBannerFunctionId = DebugUI::RegisterHudFunction([this]() { DrawOutcomeBanner(); });

    // 終盤の告知・残り10秒のカウントダウン・キルログ・決着後の戦績
    m_matchHudFunctionId = DebugUI::RegisterHudFunction([this]() { DrawMatchHud(); });
    m_netWarnFunctionId = DebugUI::RegisterHudFunction([this]() { DrawNetWarning(); });  // 回線が悪い時の知らせ

    // 拠点制圧ゲージ・試合タイマーを画面上部中央に常時表示する(F1でのデバッグ表示切替に関係なく常に見える)
    m_baseHudFunctionId = DebugUI::RegisterHudFunction([this]() { DrawBaseHud(); });

    // ふっとび%・装備の欄(ダッシュ・突進の残り)を常時表示する(F1でのデバッグ表示切替に関係なく常に見える)。
    m_statsHudFunctionId = DebugUI::RegisterHudFunction([this]() { DrawStatsHud(); });

    // キャラの頭上にニックネームを表示する(マイクラのネームタグ風)。試合・練習中のみ、常時表示のHUD扱い。
    m_nameTagFunctionId = DebugUI::RegisterHudFunction([this]() { DrawNameTags(); });

    // 銃を持っている時だけ、画面中央にレティクル(照準)を表示する(F1でデバッグ表示を隠しても消えないHUD扱い)
    m_hudFunctionId = DebugUI::RegisterHudFunction([this]() { DrawReticle(); });

    // 攻撃・防御の状態のHUD。ガード中の画面のふち・盾の耐久・盾のマーク・復活のカウントダウン・弾数・武器の枠など
    m_stateHudFunctionId = DebugUI::RegisterHudFunction([this]() { DrawStateHud(); });

    // 初めての人向けのヒントと、決着後の結果画面。ほかのHUDより後に登録して、一番手前に描く
    m_hintHudFunctionId = DebugUI::RegisterHudFunction([this]() { DrawHint(); });
    m_spectateHudFunctionId = DebugUI::RegisterHudFunction([this]() { DrawSpectateHud(); });  // 観戦の表示(結果画面より奥に描く)
    m_resultHudFunctionId = DebugUI::RegisterHudFunction([this]() { DrawResultScreen(); });
}

// サーバーに接続を試みる（見つからなくてもオフラインで続行）
// タイトル画面でアドレスが入力されていればそこへ直接接続、空欄ならLAN内をブロードキャストで自動探索する
// 手入力は "host:port"(playit.gg等のトンネル用) と "IPのみ"(ポート省略、GAME_PORT扱い)の両方に対応
void GameScene::ConnectToServer()
{
    const std::string& serverInput = GameSession::GetServerIP();
    bool connected = false;
    if (serverInput.empty())
    {
        connected = m_network.Init();
        m_network.SetRoomCode(GameSession::GetRoomCode());  // DISCOVER要求に合言葉を乗せるため、探索前に設定しておく
        connected = connected && m_network.DiscoverServer();
    }
    else
    {
        std::string host;
        int port = GAME_PORT;

        // 入力欄には「生のIP/host:port」と「ConnectCodeで符号化された8文字のコード」の両方を受け付ける。
        // まずコードとして解読を試み、成功すればそのIPを使う。失敗したら生の入力として扱う
        // (符号化はあくまで入力の手間を減らすためのもので、コード自体に暗号的な意味は無い)
        uint8_t codeIpA = 0, codeIpB = 0, codeIpC = 0, codeIpD = 0;
        if (ConnectCode::TryDecode(serverInput, codeIpA, codeIpB, codeIpC, codeIpD))
        {
            host = std::to_string(codeIpA) + "." + std::to_string(codeIpB) + "."
                 + std::to_string(codeIpC) + "." + std::to_string(codeIpD);
            port = GAME_PORT;
            printf("[GameScene] 接続コードを解読しました: %s\n", host.c_str());
        }
        else
        {
            ParseHostPort(serverInput, host, port, GAME_PORT);
        }

        connected = m_network.Init();
        m_network.SetRoomCode(GameSession::GetRoomCode());  // 以降のPlayerState送信に合言葉を乗せるため設定しておく
        // ランチャーのデモ起動はサーバーを同時に起動するので、ポートが開くまで長めに待つ。通常の起動はサーバーが無い時に待たせない
        connected = connected && m_network.ConnectDirect(host, port, GameSession::IsDemoLaunch() ? 10000 : 5000);
    }

    m_network.SetLocalPlayerId(m_myPlayerId);  // 遅延の計測のping/pongで、自分宛てかを見分けるため
    if (connected)
    {
        printf("[GameScene] サーバーへの接続に成功 (id=%d)\n", m_myPlayerId);
    }
    else
    {
        printf("[GameScene] サーバーが見つからないためオフラインで続行\n");
    }
}

// init()で登録する画面表示(HUD)の中身は GameSceneHud.cpp、F1のデバッグタブの中身は Debug フォルダ(GameSceneDebug*.cpp。タブの種類ごとに6つ)にある

// 地面・壁・遮蔽物の当たり判定の箱を作る(init と、マップの大きさを切り替えた時に呼ぶ)
void GameScene::CreateWorld()
{
    m_worldObjects.clear();  // マップの大きさを切り替えた時に作り直すため

    // ワールド用マテリアル：テクスチャなし、頂点カラーをそのまま使う設定(空を描く時に使う。マップの見た目はArenaView)
    MATERIAL mtrl{};
    mtrl.Ambient = Color(0.5f, 0.5f, 0.5f, 1.0f);
    mtrl.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    mtrl.Specular = Color(0.0f, 0.0f, 0.0f, 1.0f);
    mtrl.Emission = Color(0.0f, 0.0f, 0.0f, 1.0f);
    mtrl.TextureEnable = FALSE;
    m_worldMaterial.Create(mtrl);

    // 地面(広く薄い箱。外周壁の外まで敷いておく)の当たり判定
    {
        constexpr float kGround = MapLayout::kGroundSize;
        WorldObject ground;
        ground.position = Vector3(0.0f, -0.1f, 0.0f);
        ground.size = Vector3(kGround, 0.2f, kGround);  // 当たり判定用サイズ
        ground.name = "地面";
        ground.skipPushBack = true;  // 常に接地しているため、押し返しは行わない(HIT表示はする)
        m_worldObjects.push_back(std::move(ground));
    }

    // 壁・遮蔽物の当たり判定(配置データはMapLayoutに集約。見た目はArenaViewが描く)
    for (const auto& block : MapLayout::Blocks())
    {
        WorldObject wall;
        wall.position = block.center;
        wall.size = block.size;
        wall.name = block.name;
        wall.isFence = (wall.name.rfind("外周", 0) == 0);  // 外周の柵(名前が「外周」で始まる)
        m_worldObjects.push_back(std::move(wall));
    }
}

// 拠点の位置・半径を決め、マップの見た目を作り直す
void GameScene::CreateBase()
{
    // 位置・半径はマップ配置(MapLayout)に合わせる
    m_baseCenter = MapLayout::BaseCenter();
    m_baseRadius = MapLayout::BaseRadius();

    // マップの見た目(地面・壁・拠点の円盤など)を、今の配置と拠点の広さで作り直す(CreateWorldの後は必ずここを通る)
    m_arena.Build();
}

// マップの大きさを切り替え、当たり判定と見た目を作り直す
void GameScene::ApplyMapSize(MapLayout::MapSize size)
{
    MapLayout::SetSize(size);
    CreateWorld();
    CreateBase();
    printf("[Map] マップの大きさ: %s (x%.2f)\n", MapLayout::Size(size).label, MapLayout::Size(size).scale);
}

// ロビー・練習で使うマップの大きさ(F1で固定していればその大きさ、自動なら今の人数で決める)
MapLayout::MapSize GameScene::LobbyMapSize()
{
    if (!m_lobbyMapAuto)
    {
        return m_lobbyMapSize;
    }
    // 今接続している人数(観戦を除く)で、試合開始時と同じ決め方をする
    int players = (m_player->GetTeam() != PlayerTeam::Neutral) ? 1 : 0;
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team != static_cast<int>(PlayerTeam::Neutral)) players++;
    }
    return MapLayout::SizeForPlayerCount(players);
}

// 自分のスポーン地点の枠の番号(0から。同じ陣営の中で何番目に接続したか)
int GameScene::MySpawnSlot()
{
    // 同じ陣営のプレイヤーを(接続時刻, ID)の順に並べ、自分より前にいる人数を数える
    const int myTeam = static_cast<int>(m_player->GetTeam());
    int slot = 0;
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team != myTeam) continue;
        const bool before = (state.connectedAtEpochMs < m_myConnectedAtEpochMs)
            || (state.connectedAtEpochMs == m_myConnectedAtEpochMs && id < m_myPlayerId);
        if (before) slot++;
    }
    return slot;
}

// パーティクルが共有する箱のメッシュとマテリアルを作る
void GameScene::CreateParticleAssets()
{
    // パーティクル共有の箱メッシュ：白色にしておき、色の変化はMaterial側で制御する
    m_particleMesh = std::make_unique<CBoxMesh>();
    m_particleMesh->Init(0.15f, 0.15f, 0.15f, Color(1.0f, 1.0f, 1.0f, 1.0f));
    m_particleRenderer = std::make_unique<CMeshRenderer>();
    m_particleRenderer->Init(*m_particleMesh);

    MATERIAL mtrl{};
    mtrl.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    mtrl.Ambient = Color(1.0f, 1.0f, 1.0f, 1.0f);  // 光源の影響を受けず、常に発色するようにする
    mtrl.TextureEnable = FALSE;
    m_particleMaterial.Create(mtrl);
}

// 自分のフェーズごとに、その相手を3D空間へ描画するか(当たり判定・演出の対象にするか)。
// 練習=練習中の相手だけ、試合=練習に抜けていない相手全員、ロビーメニュー=誰も出さない(ステージに並べる人は ShowInLobby で別に決める)
bool GameScene::ShouldShowRemotePlayer(const PlayerState& s) const
{
    switch (m_phase)
    {
    case GamePhase::Practice: return s.isPracticing;
    case GamePhase::Match:    return !s.isPracticing;
    default:                  return false;  // LobbyMenu
    }
}

// 毎フレーム呼ばれる(delta は前のフレームからの時間、マイクロ秒)。下の 1.〜8. の順に進める
void GameScene::update(uint64_t delta)
{
    m_frameCount++;  // 他の人の状態を、このフレームの分で作り直させる
    // ロビーで待っている間に、まだ読んでいない選べるモデルを1フレームに1体ずつ読んでおく。
    // 試合で知らないモデルの人が入った時に、その場で読んで(1体約30ms)止まらないように。試合と練習の間は読まない
    if (m_phase == GamePhase::LobbyMenu) ModelCatalog::PreloadNextSelectable();
    // ロビーオプションの「タイトルに戻る」が押されていたら、ここで(HUD描画ループの外で)遷移する。
    // SceneManager::SetCurrentScene()はthisを即deleteするので、これ以降thisに触らないよう即return
    if (m_pendingReturnToTitle)
    {
        SceneManager::SetCurrentScene("TitleScene");
        return;
    }

    // ---- 1. このフレームの時間を決める ----
    // 時間は2種類ある。
    //   realSeconds  … 実際に過ぎた秒。通信の計測・つなぎ直し・告知など「現実の時計」で数える物に使う
    //   delta / deltaSeconds … ゲームを進める時間。倍速(ホストが選ぶ1〜3倍)・パリィのヒットストップ(0倍)・
    //                          決着のスロー(0.3倍)をかけた後の値。移動・弾・アニメ・演出に使う
    const float realSeconds = static_cast<float>(delta) / 1000000.0f;  // このフレームの実時間(秒)
    delta = ScaleFrameTime(delta, realSeconds);                       // ここから下の delta は「ゲームを進める時間」(マイクロ秒)
    const float deltaSeconds = static_cast<float>(delta) / 1000000.0f;  // 同じ物を秒で

    // ---- 2. 入力(キー・カーソル・ロビーの操作) ----
    UpdateCursorAndInput();  // カーソルの出し入れ・操作を受け付けるか・Tabの戦績表
    HandleDebugKeys();       // F1・F2・F4

    // 遅延の計測(倍速・ヒットストップに関係なく、実時間で1秒ごと)
    m_netQuality.OnFrame(realSeconds * 1000.0f);  // このPCの1フレームの長さ(回線が悪い時の原因の見立てに使う)
    UpdateLatency(realSeconds);

    // 往復時間だけ待っていた自分の弾の結果を出す(倍速でも通信は速くならないので、実時間で数える)
    ResolvePendingHits(realSeconds);

    HandleLobbyKeys();                 // ロビーの準備OK・試合開始をキーでも
    UpdateDemoAutoStart(realSeconds);  // デモ起動の自動試合開始

    // ---- 3. 自分のキャラを動かす ----
    UpdateMyCharacter(delta, deltaSeconds);  // デモBot・見上げの範囲・スニーカー → 入力と移動 → 突進 → 動きの音

    // ---- 4. アニメーション・撃つ・演出・カメラ ----
    // 自分+相手プレイヤー全員分、それぞれ専用のアニメーターを毎フレーム進める。
    // プレイヤーID単位(m_playerAnimators)で持つのは、同じ陣営に複数人いても1人ずつ違う動き
    // (倒された人だけデスモーションなど)を出すため。相手のisAlive/team等、届いた状態から各画面で選ぶ
    UpdateHoleDives();  // 落とし穴・場外へ落ちている人(アニメの選び方と体の傾きに使う)
    UpdateAnimations(deltaSeconds);

    // 発射入力の検知(銃を持っている時だけ・クールダウン管理込み)
    if (m_player->TryFire())
    {
        SpawnBullet();
        PadRumble(0.0f, 0.3f, 0.05f);  // 撃った反動を、軽い振動で短く返す
    }

    CheckCollision();          // 自分の体の当たり判定と押し出し(壁・ほかの人・爆弾積み木)

    UpdateFeedback(deltaSeconds);   // 揺れ・反動・火花・ヒットマーカーを進める(カメラより先に)
    UpdateParryAura(deltaSeconds);  // パリィ受付中の縁の光(光る殻)の残り時間を進める
    UpdateSpawnFx(deltaSeconds);    // 登場の演出(光の柱・降り立ち)を進める
    UpdateArrivals();                                        // 復活・練習への参加を検出して、位置の調整と演出を行う
    UpdateLobbyLineup();       // ロビー: ステージに並ぶ人と並び順(カメラを置く前に)
    UpdateSpectate();          // 観戦: ボタンで見る人・見方を切り替える(カメラを置く前に)
    UpdateCamera(delta);       // 更新後のプレイヤー状態に合わせてカメラ位置を再計算
    // 音を聞く人はカメラ。右向きは「上」と「見ている向き」から求める(左手系なので 上×前 = 右)
    SoundManager::SetListener(m_camera.GetPosition(), Vector3(0.0f, 1.0f, 0.0f).Cross(m_camera.GetLookat() - m_camera.GetPosition()));

    // ---- 5. 画面の切り替えと試合の進み(ロビー/練習/試合・拠点・時間) ----
    // 判定結果バナーの残り表示時間を減らす(決着の表示はロビーへ戻るまで出し続ける)
    if (m_outcomeBannerTimer > 0.0f && !m_outcomeBannerLocked)
    {
        m_outcomeBannerTimer -= deltaSeconds;
    }

    // 練習ダミー(ガードの確かめ用)の自動発射を進める
    UpdatePracticeMode(deltaSeconds);

    // フェーズ切替のカバー演出を進める(中間点でApplyPhaseが実行される)
    UpdatePhaseCover(deltaSeconds);

    CheckMatchStartSignal();  // 試合開始の合図を探す

    // ホストが試合開始時に送ってくる試合のルールを取り込む
    ReceiveMatchRules();

    // 拠点制圧ゲージ・試合タイマーを更新する(勝敗が決まればロビーへ戻る処理もここで行う)
    UpdateBaseCapture(deltaSeconds);

    UpdateDefenderRecover(deltaSeconds);  // 盾の陣営は拠点で立て直す

    // 終盤の告知を判定し、見せ場の演出を進める
    UpdateMatchHighlights(realSeconds);
    UpdateHints(realSeconds);  // 初めての人向けのヒントのきっかけを見張る

    // ---- 6. 通信: つなぎ直しと、届いた合図の反映 ----
    UpdateReconnect(realSeconds);  // 接続が切れたらつなぎ直す(実時間で数える)
    UpdateMatchSounds();  // 試合開始・残り5秒の秒読み・制圧が進んだ音

    ApplyReceivedEvents();           // 届いた合図(切断 → 他の人の弾 → 盾 → パリィ → 撃破 → 吹っ飛ばし)
    UpdateKnockWorld(deltaSeconds);  // 巻き込みと落とし穴
    ApplyBombAndBlastEvents();       // 物の合図(制圧ゲージ・爆弾積み木・アイテム・弾の様子・爆発の見た目)
    UpdateBombsAndSprings(deltaSeconds);  // 導火線・爆弾の復活・ばね床
    UpdateItems(deltaSeconds);            // アイテムを出す・拾う・効き目

    // ---- 7. 物を進める(土煙・パーティクル・弾) ----
    UpdateDustTrails(deltaSeconds);  // 突進・ダッシュの土煙
    UpdateParticles(deltaSeconds);   // パーティクルを進め、寿命が切れた物を取り除く

    // 弾の移動と当たり判定(倍速でもすり抜けないよう細かく刻んで進める)
    StepBullets(deltaSeconds);
    TraceFrame(deltaSeconds);  // 計測(--net-trace)の時だけ、今の画面の人と弾の位置を書く
    RemoveExpiredBullets();    // 何にも当たらなかったが寿命が切れた弾を取り除く

    // ---- 8. 送る ----
    // 自分の状態と、このフレームで起きた合図をサーバーへ送る(全部を動かし終えた後に、最新の状態を送る)
    SendMyState();

    // 決着後の演出待ちが終わっていたら、暗転を挟んでロビーメニューへ戻る。
    // シーンは抜けず(接続・ニックネーム等は維持)、ApplyPhase(LobbyMenu)で内部状態だけロビー待機へ戻す。
    // 接続を切らずに戻すので、同じ顔ぶれですぐ次の試合を始められる
    if (m_matchOver && m_matchEndReturnTimer <= 0.0f && m_phase == GamePhase::Match && m_coverTimer <= 0.0f)
    {
        StartPhaseTransition(GamePhase::LobbyMenu, true);  // 完全な黒を挟んでロビーへ
    }
}

// ==========================================================================================
// update()の中の段階(update()から1つずつ呼ぶ、名前の付いた塊)。
// 呼ぶ順番はupdate()を見る。順番に意味がある所(先に動かしてからカメラを置く、など)はupdate()側に書いた
// ==========================================================================================

// 自分のキャラを動かす(update() の「3.」)。
// デモBotが動かすかを先に決めてから、見上げの範囲・体の向き・スニーカーの速さを渡し、入力と移動を進める
void GameScene::UpdateMyCharacter(uint64_t delta, float deltaSeconds)
{
    // デモ用bot: このフレームbotが動かすかを決め、bot操作中なら自分と周りの様子を渡す
    UpdateDemoBot();

    if (IsSpectating())
    {
        m_player->SetPitchLimits(DirectX::XMConvertToRadians(-70.0f), DirectX::XMConvertToRadians(80.0f));  // 観戦は、真下近くまで見下ろせて、見上げも広く(自由カメラで上から見るため)
    }
    else
    {
        m_player->SetPitchLimits(DirectX::XMConvertToRadians(-m_pitchLimitUpDeg), DirectX::XMConvertToRadians(m_pitchLimitDownDeg));
    }
    m_player->SetBodyFacing(m_bodyFacing);
    m_player->SetSpeedBoost(HasMyItem(ItemKind::Sneaker) ? BalanceConfig::sneakerSpeedMul : 1.0f, HasMyItem(ItemKind::Sneaker));  // スニーカー(足が速くなる)
    m_player->update(delta);  // プレイヤーの入力・移動・視点角度を更新
    UpdateMyTackle(deltaSeconds);  // 自分の突進の狙いアシストと、敵に当たったか
    UpdateActionSounds();     // 持ち替え・構え・ダッシュ・リロード・溜めの音
}

// 届いた合図を反映する(update() の「6.」)。
// 順番: 切断 → 他の人の弾 → 盾 → パリィ → 撃破 → 吹っ飛ばし(盾で受けた後に吹っ飛ばしを見る)
void GameScene::ApplyReceivedEvents()
{
    // 誰かが切断した瞬間の最後の位置を受け取り、そこにバースト(形はハート・星などからランダム)を発生させる
    for (const auto& disconnected : m_network.GetAndClearDisconnectEvents())
    {
        // 受信した座標は足元基準なので、頭の上あたりまで持ち上げて見やすくする
        Vector3 burstPos(disconnected.posX, disconnected.posY + RemoteGroundOffset(disconnected) + RemoteBounds(disconnected).y + 0.5f, disconnected.posZ);
        SpawnDisconnectBurst(burstPos);
    }

    SpawnRemoteBullets();    // 他の人の弾

    ApplyShieldHitEvents();  // 盾で受けた合図(自分の盾の耐久はここだけで減る)

    // 命中はふっとび%の吹っ飛ばしの合図(ApplyKnockEvents)で受け取るので、HpHit の合図(古い形)は使わない
    m_network.GetAndClearHpHitEvents();  // 古いバージョンから届いた分は捨てる

    ApplyParryEvents();      // パリィの合図

    // 撃破・盾破壊の合図を、戦績とキルログと演出に反映する
    for (const auto& notify : m_network.GetAndClearHighlightEvents())
    {
        ApplyHighlightEvent(static_cast<GameEventType>(notify.type), notify.senderId, notify.targetId);
    }

    // 吹っ飛ばしの合図を受け取り、自分宛てなら自分を吹っ飛ばす(突進で当てた合図もここに来る)
    ApplyKnockEvents();
}

// パーティクルを進め、寿命が切れたものを取り除く(update() の「7.」)
void GameScene::UpdateParticles(float deltaSeconds)
{
    for (auto& particle : m_particles)
    {
        particle.Update(deltaSeconds);
    }
    m_particles.erase(
        std::remove_if(m_particles.begin(), m_particles.end(),
            [](const CParticle& p) { return !p.IsAlive(); }),
        m_particles.end());
}

// 何にも当たらなかったが寿命が切れた弾・サーバーが消した弾(消える演出が終わった物)を取り除く(update() の「7.」)
void GameScene::RemoveExpiredBullets()
{
    m_bullets.erase(
        std::remove_if(m_bullets.begin(), m_bullets.end(),
            [](const Bullet& b) { return b.age >= BalanceConfig::bulletLifeTime || (b.serverGone && b.goneTimer <= 0.0f); }),
        m_bullets.end());
}

// このフレームでゲームを進める時間(マイクロ秒)を決める。倍速・パリィのヒットストップ・決着のスローをかける。
// realSecondsは実際に過ぎた秒(通信の計測や演出の時計に使う。倍速の影響を受けない)
uint64_t GameScene::ScaleFrameTime(uint64_t delta, float realSeconds)
{
    {
        PlayerState host{};
        const float scale = FindRemoteHost(host) ? host.hostTimeScale : static_cast<float>(m_localTimeScale);
        m_timeScale = std::clamp(scale, kMinHostTimeScale, kMaxHostTimeScale);  // サーバーと同じ範囲
        delta = static_cast<uint64_t>(static_cast<double>(delta) * m_timeScale);
    }

    // パリィのヒットストップ: 決まった瞬間、自分の画面のゲームの進み(自分の操作・弾・アニメ・演出・時計)を
    // 一瞬止めて「弾いた」重みを出す。長さは実時間で数える。通信(自分の状態の送信・相手の表示)は止めない
    if (m_hitStopTimer > 0.0f)
    {
        m_hitStopTimer -= realSeconds;
        delta = 0;
    }

    // 決着の瞬間: 少しの間(0.3倍の速さで)ゆっくり見せて、決まった重みを出す。もう勝敗は決まっているので、遅くしても試合に影響しない
    if (m_matchOver)
    {
        m_matchEndReturnTimer -= realSeconds;
        if (m_matchEndSlowTimer > 0.0f)
        {
            m_matchEndSlowTimer -= realSeconds;
            delta = static_cast<uint64_t>(static_cast<double>(delta) * 0.3);
        }
    }
    return delta;
}

// ゲーム画面を抜ける時に1回だけ呼ばれる。登録したHUD・タブを外し、切断を知らせて通信を閉じる
void GameScene::dispose()
{
    ClipCursor(nullptr);  // ウィンドウへの閉じ込めを解除(隠したままシーンを抜けても外に出れるようにする)
    SetCursorShown(true);  // 隠したままシーンを抜けないよう必ず表示状態に戻す(カウンタも正常化)
    CGamepad::GetInstance().StopRumble();  // 振動が鳴ったままシーンを抜けないように止める
    SoundManager::StopLoop(Se::ChargeLoop);  // 溜めの音が鳴ったままシーンを抜けないように止める
    m_cursorHidden = false;

    m_network.SendDisconnect(m_myPlayerId);  // サーバー・他クライアントに切断を通知する

    for (int id : m_debugTabIds)
    {
        DebugUI::RemoveDebugFunction(id);                 // 登録したデバッグタブを全て解除（古いthisが残らないように）
    }
    m_debugTabIds.clear();
    DebugUI::RemoveHudFunction(m_hudFunctionId);          // 登録したHUD表示関数(レティクル)を解除（古いthisが残らないように）
    DebugUI::RemoveHudFunction(m_outcomeBannerFunctionId); // 登録した判定結果バナーを解除（古いthisが残らないように）
    DebugUI::RemoveHudFunction(m_netWarnFunctionId);       // 回線の知らせを解除
    DebugUI::RemoveHudFunction(m_matchHudFunctionId);      // 登録した告知・カウントダウン・キルログ・戦績を解除（同上）
    DebugUI::RemoveHudFunction(m_baseHudFunctionId);       // 登録した制圧ゲージ・タイマー表示を解除（古いthisが残らないように）
    DebugUI::RemoveHudFunction(m_statsHudFunctionId);      // 登録したふっとび%・装備の欄の表示を解除（同上）
    DebugUI::RemoveHudFunction(m_nameTagFunctionId);       // 登録した頭上ニックネーム表示を解除（同上）
    DebugUI::RemoveHudFunction(m_stateHudFunctionId);      // 登録した状態HUD(盾のマーク・復活のカウントダウン等)を解除（同上）
    DebugUI::RemoveHudFunction(m_hintHudFunctionId);       // 登録したヒントを解除(同上)
    DebugUI::RemoveHudFunction(m_resultHudFunctionId);     // 登録した結果画面を解除(同上)
    DebugUI::RemoveHudFunction(m_spectateHudFunctionId);   // 登録した観戦の表示を解除(同上)
    TuningStore::UnbindOwner(this);                        // 調整値の登録を外す(このシーンのメンバーを指したままにならないように)

    DebugUI::RemoveHudFunction(m_lobbyFunctionId);         // 登録したロビーGUIを解除（古いthisが残らないように）
    DebugUI::RemoveHudFunction(m_lobbyOptionsFunctionId);  // 登録したロビーオプションGUIを解除（同上）
    DebugUI::RemoveHudFunction(m_netPanelFunctionId);      // 登録した「通信」パネルを解除（同上）
    DebugUI::RemoveHudFunction(m_coverFunctionId);           // 登録したフェーズ切替カバー演出を解除（古いthisが残らないように）
    m_network.Dispose();  // ソケットを閉じてWinsockを解放
}

REGISTER_CLASS(GameScene)

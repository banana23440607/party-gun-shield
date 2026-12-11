// タイトル画面の本体(init・update・draw・dispose と、背景の模擬戦のマップ・Botを準備する所)。
// メニューは TitleSceneMenu.cpp、背景の模擬戦は TitleSceneDemo.cpp・TitleSceneDemoBot.cpp、モデル選びの見本は TitleSceneModelPreview.cpp
#include "TitleScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace TitleSceneHelpers;  // このシーンだけで使う決まった値と小さな道具(TitleSceneHelpers.h)

// 画面に入った時に1回、SceneManager から呼ばれる。見た目の設定 → 背景の模擬戦のマップとBot → 最初の出し物 → モデル選びの候補 → 曲、
// 前に入れた合言葉・アドレスを戻し、画面の表示(Botの%・タイトルの札・オプション・モデル選び)を DebugUI に登録する
void TitleScene::init()
{
    // 開発用: 環境変数 PGS_DUMP_BODY にファイル名を入れて起動すると、Mini Charactersの体の形(輪切り)を書き出して終わる。
    // 当たり判定をモデルに沿わせる時に、実際の形を数字で見るため
    char* dumpPath = nullptr;  // 書き出すファイル名(環境変数)
    size_t dumpLen = 0;
    if (_dupenv_s(&dumpPath, &dumpLen, "PGS_DUMP_BODY") == 0 && dumpPath != nullptr)
    {
        FILE* f = nullptr;  // 書き出すファイル
        if (fopen_s(&f, dumpPath, "w") == 0 && f != nullptr)
        {
            for (const char* id : kMiniModelIds)
            {
                std::fprintf(f, "== %s\n%s", id, ModelCatalog::DescribeBodyProfile(id).c_str());
            }
            std::fclose(f);
        }
        free(dumpPath);
        PostQuitMessage(0);
    }
    printf("[TitleScene] init : 合言葉/サーバーアドレスを入力して接続、または空欄のままLAN内を自動探索します\n");

    // (乱数の種は Random(system/Core/Random.h)が最初に使った時に起動ごとに違う値を入れるので、ここでは決めない)
    ArenaView::ApplyToyBoxStyle();  // 試合と同じおもちゃ箱・ジオラマ風の見た目から始める
    TuningStore::BindLook(this);  // F1で保存した見た目(陰影・空・霧・模様・ライト)があれば、その上に重ねる
    CreateBackgroundWorld();  // (背景のBotのモデルもここで読む)
    StartDemoCycle();         // 最初の出し物を選び、1対1から始める
    LoadModelCandidates();
    SoundManager::PlayBgm(Bgm::Title);  // タイトルの曲
    // 確認・動画撮り用: 環境変数 PGS_TITLE_PANEL=start / controls / rules で、そのパネル(はじめ方・遊び方・ルール)を開いた状態で始める
    {
        char panel[16] = {};  // 環境変数の値
        size_t len = 0;       // その長さ
        if (getenv_s(&len, panel, sizeof(panel), "PGS_TITLE_PANEL") == 0 && len > 0)
        {
            const std::string p = panel;  // 開くパネルの名前
            m_howToPlayOpen = (p == "start");
            m_controlsOpen = (p == "controls");
            m_rulesOpen = (p == "rules");
        }
    }

    // 背景のBotの頭の上の「ふっとび%」と、吹っ飛ばした時の文字(「+11%」「ドボン!」)・紙吹雪。本編の画面と同じ見せ方にする。
    m_demoHudFunctionId = DebugUI::RegisterHudFunction([this]() { DrawDemoHud(); });
    m_modelPreviewAnimator.Init();

    // ロビーから「タイトルに戻る」で戻ってきた場合など、前回の合言葉・アドレスが残っていれば入力欄に復元しておく
    // (モデルを変えたいだけなのに毎回打ち直すのは面倒なため)
    strncpy_s(m_roomCodeInputBuf, GameSession::GetRoomCode().c_str(), sizeof(m_roomCodeInputBuf) - 1);
    strncpy_s(m_ipInputBuf, GameSession::GetServerIP().c_str(), sizeof(m_ipInputBuf) - 1);

    // 起動オプション「--open-rooms」(動作の確認用): 接続の画面で「部屋をさがす」を開いた状態から始める。
    // --server があれば、そのサーバーをさがす(アドレスの欄に入れておく。上で前回の値を戻した後に入れる)
    if (GameSession::IsOpenRoomsOnStart())
    {
        m_titleStage = 1;
        m_roomBrowserOpen = true;
        snprintf(m_ipInputBuf, sizeof(m_ipInputBuf), "%s", GameSession::GetLaunchServer().c_str());
    }

    // 現在のモデル選択が候補一覧にあれば、そのインデックスから始める
    {
        const std::string cur = GameSession::GetModelId();
        for (int i = 0; i < static_cast<int>(m_modelCandidates.size()); i++)
        {
            if (m_modelCandidates[i] == cur) { m_modelSelectIndex = i; break; }
        }
    }

    // タイトルパネル(ロゴ+「はじめる」か接続フォーム)。接続はこの画面1つで行う
    m_titleFunctionId = DebugUI::RegisterHudFunction([this]() { DrawTitlePanel(); });

    // オプションパネル(ニックネーム・陣営・視点の速さ・音量)と、はじめ方・遊び方・ルールの窓
    m_optionsFunctionId = DebugUI::RegisterHudFunction([this]() { DrawOptionsPanel(); });

    // モデル選択パネル(前へ・次へで見本を切り替える)
    m_modelSelectFunctionId = DebugUI::RegisterHudFunction([this]() { DrawModelSelectPanel(); });
}

// 背景の模擬戦の準備(init から1回)。カメラ・空・マップ(小)・シェーダー・見本の床・試合と同じマップの見た目・
// 陣営の色の輪郭線・弾の見た目・光の柱を作り、背景のBotと、選べるモデルを全部読んでおく
void TitleScene::CreateBackgroundWorld()
{
    m_camera.Init();
    m_sky.Init();
    // 背景の模擬戦はカメラの構図を小マップ(倍率1.0)に合わせて作ってあるため、タイトルでは小マップに固定する
    // (試合のマップは人数で小・中・大が変わる)
    MapLayout::SetSize(MapLayout::MapSize::Small);
    m_camera.SetUP(Vector3(0.0f, 1.0f, 0.0f));

    // 3Dモデル用シェーダーを生成し名前付きで登録(GameScene::init()と同じガード付きパターン。
    // ShaderManager/MeshManagerはシーンをまたいだグローバルな登録先なので、二重登録にはならない)
    if (!ShaderManager::Get<CShader>("Shader3D"))
    {
        auto shader = std::make_unique<CShader>();
        shader->Create("shader/toonVS.hlsl", "shader/toonPS.hlsl");  // トゥーン調の陰影(試合と同じ)
        ShaderManager::Register<CShader>("Shader3D", std::move(shader));
    }
    if (!ShaderManager::Get<CShader>("Shader3DSkin"))
    {
        auto shader = std::make_unique<CShader>();
        shader->Create("shader/toonSkinVS.hlsl", "shader/toonPS.hlsl");  // トゥーン調の陰影(ボーンで動くキャラ用)
        ShaderManager::Register<CShader>("Shader3DSkin", std::move(shader));
    }

    // モデル選びの見本の床(緑がかった薄い箱。kGroundSize 四方)。背景の模擬戦の地面は m_arena が描く
    m_groundMesh = std::make_unique<CBoxMesh>();
    m_groundMesh->Init(MapLayout::kGroundSize, 0.2f, MapLayout::kGroundSize, Color(0.3f, 0.5f, 0.3f, 1.0f));
    m_groundRenderer = std::make_unique<CMeshRenderer>();
    m_groundRenderer->Init(*m_groundMesh);

    MATERIAL groundMtrl{};
    groundMtrl.Ambient = Color(0.5f, 0.5f, 0.5f, 1.0f);
    groundMtrl.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    groundMtrl.Specular = Color(0.0f, 0.0f, 0.0f, 1.0f);
    groundMtrl.Emission = Color(0.0f, 0.0f, 0.0f, 1.0f);
    groundMtrl.TextureEnable = FALSE;
    m_groundMaterial.Create(groundMtrl);

    // 試合本番と同じマップの見た目(試合と共通のArenaView)。壁は上から見渡せるよう見た目だけ低くする。
    // 試合から戻ってきた時に、試合の人数で広げた拠点のままにならないよう、拠点の広さも基本に戻してから作る
    MapLayout::SetBaseRadiusPlayers(0);
    m_arena.Build(kTitleWallHeightScale, kTitleOuterWallHeightScale);

    // 陣営の色の輪郭線(GameSceneと同じ色。Emissionだけに色を入れて、ライティングの影響を受けない単色にする)
    {
        MATERIAL m{};
        m.Emission = Color(0.85f, 0.33f, 0.05f, 1.0f);  // 攻め(銃の陣営)=オレンジ(試合のおもちゃ箱風と同じ色)
        m.TextureEnable = FALSE;
        m_gunOutlineMaterial.Create(m);
    }
    {
        MATERIAL m{};
        m.Emission = Color(0.10f, 0.42f, 0.90f, 1.0f);  // 守り(盾の陣営)=ブルー(試合と同じ色)
        m.TextureEnable = FALSE;
        m_shieldOutlineMaterial.Create(m);
    }

    // 弾の見た目(本編と同じ飴玉。BulletLookが丸と色を持つ)
    BulletLook::Init();

    // 参加・退出の光の柱(色は描画のたびに陣営色と強さで書き換える)
    m_pillarMesh = std::make_unique<CCylinderMesh>();
    m_pillarMesh->Init(16, 0.9f, kPillarHeight, Color(1.0f, 1.0f, 1.0f, 1.0f));
    m_pillarRenderer = std::make_unique<CMeshRenderer>();
    m_pillarRenderer->Init(*m_pillarMesh);
    {
        MATERIAL m{};
        m.Emission = Color(1.0f, 1.0f, 1.0f, 1.0f);
        m.TextureEnable = FALSE;
        m_pillarMaterial.Create(m);
    }

    // 背景のBot(Mini Characters の先頭から kTitleBotCount 体)を、ここでまとめて読む。
    // 画面が出てから1フレームに1体ずつ読むと、読むフレームが長くなり(Release で最大約20ms、Debug で約200ms)、
    // ちょうどロゴの文字が落ちてくる最初の1〜2秒に引っかかって、ちらついて見えるため。
    // 窓は準備と最初の1枚を描き終えてから出す(Application::ShowMainWindow)ので、ここで待つ間は真っ黒な窓も見えない。
    // (多数のモデルを一度に読むとメモリが増えるが、タイトルは起動時に1回読むだけ・再入場では読み済みの物を使うので許容範囲)
    m_demoBots.reserve(kTitleBotCount);
    while (m_demoBotsLoaded < kTitleBotCount) LoadNextDemoBot();
    // 残りの選べるモデルも、ここで読んでおく(試合で知らないモデルの人が入った時に、その場で読んで止まらないように)。
    // 2回目からは読み済みなので、すぐ終わる
    while (ModelCatalog::PreloadNextSelectable()) {}
}

// 毎フレーム、SceneManager から呼ばれる(delta は前のフレームからの時間、マイクロ秒)。
// 接続が決まっていたら GameScene へ切り替える → F3 → デモ起動の自動入室 → 背景の模擬戦かモデル選びの見本を進める → ロゴと紙吹雪
void TitleScene::update(uint64_t delta)
{
    // 接続が決まっていたら(前のフレームの表示の中で予約した)、ここで(HUD描画ループの外で)遷移する。
    // SceneManager::SetCurrentScene()はthisを即deleteするので、これ以降thisに触らないよう即return
    if (m_pendingConnect)
    {
        SceneManager::SetCurrentScene("GameScene");
        return;
    }

    // F3キー: Azureのサーバーへ、入力せずにすぐつなぐ(タイトルのどの段階からでも)。
    // 次のフレームの先頭(上)でつなぐので、ここでは予約だけ立てる
    if (CInputManager::GetInstance().IsKeyTriggered(DIK_F3))
    {
        snprintf(m_roomCodeInputBuf, sizeof(m_roomCodeInputBuf), "%s", kAzureRoom);
        snprintf(m_ipInputBuf, sizeof(m_ipInputBuf), "%s", kAzureHost);
        GameSession::SetRoomCode(kAzureRoom);
        GameSession::SetServerIP(kAzureHost);
        m_pendingConnect = true;
    }

    // ランチャーのデモ起動(botを使う)では、入室まで自動で進める。発表などで何枚ものウィンドウを1枚ずつ設定するのは
    // 大変なため。ニックネームは「デモN」、陣営は起動順に銃の陣営・盾の陣営を交互、合言葉はランチャーがサーバーと揃えたもの。
    // 最初の1回だけ(「タイトルに戻る」で戻ってきた時は、手で操作できるようにそのまま止まる)
    static bool s_demoAutoJoined = false;
    // ランチャーで「タイトル画面から始める」を選んだ時(--demo-title 秒)は、ロゴの登場・背景の模擬戦をその秒数だけ見せてから入室する
    if (GameSession::IsDemoLaunch() && !s_demoAutoJoined && m_sceneTime >= GameSession::GetDemoTitleSeconds())
    {
        s_demoAutoJoined = true;
        const int index = std::max(1, GameSession::GetDemoIndex());
        GameSession::SetNickname("デモ" + std::to_string(index));
        GameSession::SetMyTeam(GameSession::IsDemoSpectate() ? PlayerTeam::Neutral : (index % 2 == 1) ? PlayerTeam::Gun : PlayerTeam::Shield);  // --demo-spectate なら観戦
        // モデルは起動順で Mini Characters の一覧(kMiniModelIds)から1体ずつ割り当て、同じモデルが並ばないようにする
        // (一覧の数を超えた時だけ一巡する)
        if (!m_modelCandidates.empty())
        {
            GameSession::SetModelId(kMiniModelIds[(index - 1) % (sizeof(kMiniModelIds) / sizeof(kMiniModelIds[0]))]);
        }
        GameSession::SetRoomCode(GameSession::GetLaunchRoomCode().empty() ? "TEST" : GameSession::GetLaunchRoomCode());
        // 同じPCのサーバーへ直接つなぐ(LAN内の自動探索より確実)。--server を付けた時はそのサーバーへ(Azureで試す時)
        GameSession::SetServerIP(GameSession::GetLaunchServer().empty() ? "127.0.0.1" : GameSession::GetLaunchServer());
        SceneManager::SetCurrentScene("GameScene");
        return;
    }

    // モデル選択中はプレビュー用の1体だけを回す。それ以外は背景のBot対戦演出
    if (m_modelSelectOpen)
    {
        UpdateModelPreview(delta);
    }
    else
    {
        // 見どころカメラの間はスローにする(Botの動き・弾・カメラの回転をまとめて遅くする)
        const uint64_t scaled = static_cast<uint64_t>(static_cast<double>(delta) * HighlightTimeScale());
        UpdateBackgroundDemo(scaled);
        ApplyHighlightCamera(static_cast<float>(delta) / 1000000.0f);  // カメラの寄り・戻りは本当の時間で進める
    }

    // ロゴの登場と紙吹雪。ロゴが落ち切ったら、左右の上の隅から紙吹雪を吹き上げる
    {
        // 秒。読み込みで最初のフレームが長くかかっても、ロゴの登場を飛ばさないよう1フレーム0.05秒までにする
        const float dt = std::min(static_cast<float>(delta) / 1000000.0f, 0.05f);
        m_sceneTime += dt;
        constexpr float kIntroLanded = 1.45f;  // 最後の文字が落ち切るころ(PopUI::Logoの登場に合わせる)
        if (!m_introBurstDone && m_sceneTime >= kIntroLanded)
        {
            m_introBurstDone = true;
            BurstConfetti(0.02f, 0.25f, 70, 1.0f);   // 左の上から右へ
            BurstConfetti(0.98f, 0.25f, 70, -1.0f);  // 右の上から左へ
            m_logoHop = 0.6f;
        }
        UpdateConfetti(dt);
    }

#ifdef _DEBUG
    // 開発用: モンスターパックのモデル確認用の一時シーンへ(Debug ビルドだけ。配る物には出さない)
    if (CInputManager::GetInstance().IsKeyTriggered(DIK_F9))
    {
        SceneManager::SetCurrentScene("ModelViewerScene");
        return;
    }

    // 開発用の隠しショートカット: Ctrl+Enterで、合言葉は TEST、アドレスは今の入力欄のままで、すぐ接続を試みる
    if (CInputManager::GetInstance().IsKeyPressed(DIK_LCONTROL) &&
        CInputManager::GetInstance().IsKeyTriggered(DIK_RETURN))
    {
        GameSession::SetRoomCode("TEST");
        GameSession::SetServerIP(std::string(m_ipInputBuf));
        SceneManager::SetCurrentScene("GameScene");
        return;
    }
#endif
}

// 毎フレーム、SceneManager から呼ばれる。モデル選びを開いている間は見本、それ以外は背景の模擬戦を描く
// (ロゴ・パネル・紙吹雪などの2Dの表示は、DebugUI に登録した関数が描く)
void TitleScene::draw(uint64_t delta)
{
    if (m_modelSelectOpen)
    {
        DrawModelPreview();
    }
    else
    {
        DrawBackgroundDemo(delta);
    }
}

// 画面を抜ける時に1回、SceneManager から呼ばれる。init で登録した表示と、見た目の調整値の登録を外す
void TitleScene::dispose()
{
    DebugUI::RemoveHudFunction(m_titleFunctionId);        // 登録したタイトルパネルを解除（古いthisが残らないように）
    DebugUI::RemoveHudFunction(m_demoHudFunctionId);      // 登録したBotの%・吹っ飛ばしの文字・紙吹雪の表示を解除（同上）
    TuningStore::UnbindOwner(this);                        // 見た目の調整値の登録を外す
    DebugUI::RemoveHudFunction(m_optionsFunctionId);      // 登録したオプションパネルを解除（同上）
    DebugUI::RemoveHudFunction(m_modelSelectFunctionId);  // 登録したモデル選択パネルを解除（同上）
}
REGISTER_CLASS(TitleScene)

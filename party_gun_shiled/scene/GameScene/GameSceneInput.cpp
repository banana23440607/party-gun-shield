// GameSceneの部品: 入力: カーソルの出し入れ・操作を受け付けるか・F1/F2/F4のキー・デモ用Bot(自分のキャラをbotに動かさせる)。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// Escでカーソルを出し入れし、操作を受け付けるか・視点の速さ・Tabの戦績表を決める
void GameScene::UpdateCursorAndInput()
{
    // 練習・試合フェーズ中のEsc(パッドはメニューボタン)はカーソルの表示・非表示を切り替える(ロビーメニューは常にカーソル表示なので対象外)。
    // 練習からロビーへ戻る時は、カーソルを出した状態で上部の「ロビーに戻る」ボタンを押す(パッドは十字キーで選んでA)
    if ((m_phase == GamePhase::Practice || m_phase == GamePhase::Match) && m_coverTimer <= 0.0f
        && (CInputManager::GetInstance().IsKeyTriggered(DIK_ESCAPE) || CGamepad::GetInstance().IsTriggered(CGamepad::Start)))
    {
        m_cursorHidden = !m_cursorHidden;
        SetCursorShown(!m_cursorHidden);

        // 非表示中はウィンドウ内に閉じ込め、表示中は自由に動かせるようにする
        if (m_cursorHidden)
        {
            ConfineCursorToWindow();
        }
        else
        {
            ClipCursor(nullptr);
        }
    }

    // プレイヤー操作を受け付けるのは「練習」「試合」フェーズで、かつカーソル非表示中、かつフェーズ切替のカバー中でない時だけ。
    // ロビーメニューは移動不可(メニュー画面のため)、カバー中は暗転が消えるまで動かせない
    bool inPlayablePhase = (m_phase == GamePhase::Practice || m_phase == GamePhase::Match);
    bool isCovered = (m_coverTimer > 0.0f);
    m_humanController->SetInputEnabled(inPlayablePhase && m_cursorHidden && !isCovered && m_introTimer <= 0.0f);

    // パッド・マウスの視点の速さをオプションの値に合わせる
    m_humanController->SetPadLookSpeed(GameSession::GetPadLookSpeed());
    m_humanController->SetMouseLookSpeed(GameSession::GetMouseLookSpeed());
    // マウスホイールで武器を持ち替える(DirectInputのラッパーはホイールを読まないので、ImGuiが受け取った量を使う。ゲーム操作中だけ)
    m_humanController->SetMouseWheel(m_cursorHidden ? ImGui::GetIO().MouseWheel : 0.0f);

    // カーソル非表示中はマウスをImGuiに渡さず、カメラ操作専有にする(裏のImGuiを誤操作させないため)
    DebugUI::SetMouseExclusive(m_cursorHidden);

    // ClipCursorはウィンドウがフォーカスを失うと自動的に解除される仕様のため、
    // 非表示中は毎フレーム再適用して閉じ込めを保つ(2窓でフォーカスを行き来する場合の対策)
    if (m_cursorHidden)
    {
        ConfineCursorToWindow();
    }

    // 試合中にTab(パッドはビューボタン)を押している間は、決着後と同じ戦績の表を出す(途中の撃破数などを確かめられるように)
    // (確かめ用: 環境変数 PGS_CHECK_SCOREBOARD=1 で起動すると、押さなくても出し続ける。表の見た目を撮るため)
    static const bool s_forceBoard = [] { char* v = nullptr; size_t n = 0; const bool on = _dupenv_s(&v, &n, "PGS_CHECK_SCOREBOARD") == 0 && v != nullptr && v[0] == '1'; free(v); return on; }();
    m_scoreboardHeld = (m_phase == GamePhase::Match) && !m_matchOver
        && (s_forceBoard || CInputManager::GetInstance().IsKeyPressed(DIK_TAB) || CGamepad::GetInstance().IsPressed(CGamepad::Back));
}

// F1(調整の窓)・F2(当たり判定の箱)・F4(通信パネル)
void GameScene::HandleDebugKeys()
{
    // F1キーが押された瞬間にImGuiデバッグ表示全体の表示・非表示を切り替える
    if (CInputManager::GetInstance().IsKeyTriggered(DIK_F1))
    {
        DebugUI::ToggleVisible();
    }


    // F2キーが押された瞬間に当たり判定ボックスの表示・非表示を切り替える
    if (CInputManager::GetInstance().IsKeyTriggered(DIK_F2))
    {
        m_showCollisionBoxes = !m_showCollisionBoxes;
    }

    // F4キーで「通信」パネル(相手ごとの往復時間・ゆらぎ・ロス率)を開く/閉じる
    if (CInputManager::GetInstance().IsKeyTriggered(DIK_F4))
    {
        m_netPanelOpen = !m_netPanelOpen;
    }
}

// デモ用bot: 毎フレーム、botが動かすかを決め、bot操作中なら自分と周りの様子をbotに渡す。
// 流れは「botか人か → 落とし穴へ落ちる確かめ → 自分の様子 → 周りの人 → 敵の弾」で、部品はこの下に同じ順で並ぶ
void GameScene::UpdateDemoBot()
{
    SwitchBotOrHuman();  // botが動かすか人が動かすかを決め、操作する物を差し替える
    TestFallIntoHole();  // 確認・動画撮り用(PGS_TEST_FALL=1 の時だけ)

    // bot操作中のウィンドウは、ロビーで自動的に準備完了にする(ホストのウィンドウで試合を始めるだけで全員が揃う)。
    // 試合の自動開始を使う時は、手前のウィンドウ(人が操作中)も準備完了にする(誰か1人が手前にいるだけで止まらないように)
    if ((m_isBotMode || GameSession::GetDemoAutoStartPlayers() > 0) && m_phase == GamePhase::LobbyMenu && !IsLocalHost())
    {
        m_localReadyForMatch = true;
    }

    if (!m_isBotMode)
    {
        return;
    }

    // 動けるのは練習・試合の中で、暗転・開始演出・撃破中・決着後でない時だけ
    const bool active = (m_phase == GamePhase::Practice || m_phase == GamePhase::Match)
        && m_coverTimer <= 0.0f && m_introTimer <= 0.0f && m_player->IsAlive() && !m_matchOver;

    const DemoBotController::SelfInfo self = MakeBotSelfInfo();  // 自分の様子
    std::unordered_map<int, int> teamOf;  // 他の人のID → 陣営(弾が敵の物かを見分ける)
    std::vector<DemoBotController::OtherInfo> others = CollectBotOthers(teamOf);
    std::vector<DemoBotController::ShotInfo> shots = CollectBotShots(teamOf);
    m_demoBot->SetFrame(active, self, std::move(others), std::move(shots));
    // 置いてあるアイテムの場所も渡す(近くにあれば拾いに行く)
    std::vector<Vector3> itemSpots;
    for (const auto& item : m_fieldItems) itemSpots.push_back(item.pos);
    m_demoBot->SetItems(std::move(itemSpots));
}

// botが動かすか: 「常にbot」、または「アクティブでない間だけbot」でこのウィンドウが前面にない時。観戦の人は動かすキャラがいない
void GameScene::SwitchBotOrHuman()
{
    using Mode = GameSession::DemoBotMode;
    const Mode mode = GameSession::GetDemoBotMode();
    const bool foreground = (GetForegroundWindow() == Application::GetWindow());
    const bool fighter = (m_player->GetTeam() == PlayerTeam::Gun || m_player->GetTeam() == PlayerTeam::Shield);
    // 前面の窓でも、人が5秒触っていなければbotが動かす。ランチャーで起動すると最後の窓が前面になるので、
    // そうしないと、その窓のキャラだけ人の操作を待って立ち止まってしまう(Bot対戦で片方の陣営が1人少なくなる)。
    // マウス・キーボード(Windowsの「最後に操作した時刻」)かパッドに触れたら、すぐ人の操作に戻る
    if (CGamepad::GetInstance().WasTouchedThisFrame()) m_lastPadTouchMs = GetTickCount64();
    LASTINPUTINFO lastInput{ sizeof(LASTINPUTINFO) };
    const ULONGLONG nowMs = GetTickCount64();
    const ULONGLONG idleKeyMouse = GetLastInputInfo(&lastInput) ? (static_cast<ULONGLONG>(static_cast<DWORD>(GetTickCount() - lastInput.dwTime))) : 0;  // マウス・キーボードを最後に触ってからのミリ秒
    const ULONGLONG idlePad = nowMs - m_lastPadTouchMs;                                                                                              // パッドを最後に触ってからのミリ秒
    constexpr ULONGLONG kIdleForBotMs = 5000;  // これだけ触られていなければ、前面の窓でもbotにする
    const bool humanIdle = idleKeyMouse >= kIdleForBotMs && idlePad >= kIdleForBotMs;
    const bool wantsBot = fighter && (mode == Mode::Always || (mode == Mode::WhenInactive && (!foreground || humanIdle)));
    if (wantsBot != m_isBotMode)
    {
        m_isBotMode = wantsBot;
        m_player->SetController(m_isBotMode
            ? static_cast<IPlayerController*>(m_demoBot.get())
            : static_cast<IPlayerController*>(m_humanController.get()));
    }
}

// 確認・動画撮り用: 環境変数 PGS_TEST_FALL=1 で起動したBotは、8秒ごとに一番近い落とし穴の真ん中へ移って落ちる
// (Botどうしではめったに穴に落ちないため。落ちた時の演出を撮って確かめるのに使う。人が動かしている時は何もしない)
void GameScene::TestFallIntoHole()
{
    static const bool testFall = []
        {
            char v[4] = {};  // 環境変数の値
            size_t n = 0;    // その長さ
            return getenv_s(&n, v, sizeof(v), "PGS_TEST_FALL") == 0 && n > 0 && v[0] == '1';
        }();
    static ULONGLONG nextTestFallMs = 0;  // 次に穴へ移る時刻
    if (!testFall || !m_isBotMode || !m_player->IsAlive() || !(m_phase == GamePhase::Match || m_phase == GamePhase::Practice))
    {
        return;
    }
    const ULONGLONG nowMs = GetTickCount64();
    if (nextTestFallMs == 0) nextTestFallMs = nowMs + 8000;
    if (nowMs < nextTestFallMs || MapLayout::Holes().empty())
    {
        return;
    }
    nextTestFallMs = nowMs + 8000;
    SRT srt = m_player->getSRT();
    // 移る穴: ほかの人がいれば、その人の正面に一番近い穴。落ちる様子を相手の画面で撮れるように
    Vector3 nearTo = srt.pos;  // この場所に近い穴を選ぶ
    for (const auto& [id, s] : RemotePlayers())
    {
        if (s.isAlive) { nearTo = Vector3(s.posX - std::sin(s.rotY) * 9.0f, 0.0f, s.posZ - std::cos(s.rotY) * 9.0f); break; }  // その人の正面9mあたり
    }
    const auto* best = &MapLayout::Holes().front();  // 選んだ穴
    float bestD = 1e9f;                               // その穴までの距離
    for (const auto& h : MapLayout::Holes())
    {
        const float d = (h.center - nearTo).Length();
        if (d < bestD) { bestD = d; best = &h; }
    }
    srt.pos.x = best->center.x;
    srt.pos.z = best->center.z;
    srt.pos.y = 0.0f;
    m_player->setSRT(srt);
}

// botに渡す、自分の様子(位置・向き・弾数・ガード・突進できるか・持っている武器など)
DemoBotController::SelfInfo GameScene::MakeBotSelfInfo()
{
    DemoBotController::SelfInfo self;
    self.pos = m_player->getSRT().pos;
    self.eye = self.pos + Vector3(0.0f, m_cameraHeight, 0.0f);  // 目線(カメラの高さ)。狙いの向きを決める基準
    self.yaw = m_player->GetYaw();
    self.pitch = m_player->GetPitch();
    self.pitchMin = DirectX::XMConvertToRadians(-m_pitchLimitUpDeg);
    self.pitchMax = DirectX::XMConvertToRadians(m_pitchLimitDownDeg);
    self.team = m_player->GetTeam();
    self.spawnSlot = MySpawnSlot();
    self.ammo = m_player->GetAmmo();
    self.reloading = m_player->IsReloading();
    self.guarding = m_player->IsGuarding();
    self.shieldBroken = m_player->IsShieldBroken();
    self.parryCharge = m_player->GetParryCharge();
    self.parryWindow = m_player->IsParryWindow();
    self.tackleReady = m_player->CanTackle() && m_player->IsHoldingShield() && !m_player->IsShieldBroken()
        && m_player->GetTackleReadyRatio() >= 1.0f && m_player->GetDashChargeRatio() * BalanceConfig::dashMaxDuration >= BalanceConfig::tackleDashCost;
    self.heldWeapon = static_cast<int>(m_player->GetWeapon());  // 今持っている武器(武器スロットの番号)
    self.switching = m_player->IsSwitchingWeapon();
    self.knockPct = m_player->GetKnockPct();
    self.arcMode = m_player->IsArcMode();
    ComputeMuzzle(self.muzzle, self.shotDir);  // 今撃ったら弾が出る所と向き(botは、これが相手へ向くように狙いを直す)
    return self;
}

// botに渡す、周りのプレイヤー(自分の画面に映っていて、生きている人だけ)。
// teamOf には、映っていない人も含めた全員の陣営を入れて返す(次の CollectBotShots で弾の持ち主を見分けるため)
std::vector<DemoBotController::OtherInfo> GameScene::CollectBotOthers(std::unordered_map<int, int>& teamOf)
{
    std::vector<DemoBotController::OtherInfo> others;
    for (const auto& [id, state] : RemotePlayers())
    {
        teamOf[id] = state.team;
        if (!state.isAlive || !ShouldShowRemotePlayer(state)) continue;
        DemoBotController::OtherInfo o;
        o.id = id;
        o.pos = Vector3(state.posX, state.posY, state.posZ);
        o.center = o.pos + Vector3(0.0f, RemoteGroundOffset(state) + RemoteBounds(state).y * 0.5f, 0.0f);
        o.team = static_cast<PlayerTeam>(state.team);
        o.guarding = state.isGuarding;
        o.charging = (state.weaponFlags & WeaponFlag::Charging) != 0;
        o.knockPct = static_cast<float>(state.knockPct);  // ふっとび%(%の高い敵を優先して落としにいく)
        others.push_back(o);
    }
    return others;
}

// botに渡す、自分に当たりうる敵の弾(相手陣営の弾・練習のダミーの弾・パリィで跳ね返されて自分へ戻ってくる弾)
std::vector<DemoBotController::ShotInfo> GameScene::CollectBotShots(const std::unordered_map<int, int>& teamOf)
{
    std::vector<DemoBotController::ShotInfo> shots;
    for (const auto& b : m_bullets)
    {
        bool enemy = b.fromPracticeDummy || (b.ownerId == m_myPlayerId && b.isReflectedHoming);
        if (!enemy && b.ownerId != m_myPlayerId)
        {
            auto it = teamOf.find(b.ownerId);
            enemy = (it != teamOf.end()) && (it->second != static_cast<int>(m_player->GetTeam()));
        }
        if (enemy)
        {
            shots.push_back({ b.position, b.velocity, b.kind == static_cast<int>(Player::ShotKind::Charged), b.kind == static_cast<int>(Player::ShotKind::Arc) });
        }
    }
    return shots;
}

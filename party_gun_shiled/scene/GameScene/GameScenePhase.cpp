// GameSceneの部品: 試合の流れ。ロビー/練習/試合の切り替え(暗転を挟んで、中間点でフェーズごとの準備をする)・試合開始の合図・
// 試合のルール(ホストが配るバランス値と擬似遅延)・復活と登場の演出・練習ダミーの発射・
// 拠点の制圧ゲージと残り時間と決着(審判あり=サーバー、審判なし=ホストが決める)を受け持つ。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../../shared/TeamScaling.h"    // 人数での補正
#include "../../../shared/MatchRules.h"     // 試合のルール(ホストが配る値)

using namespace GameSceneHelpers;

// 復活・練習への参加を見つけて、位置を直し、登場の演出(光の柱)を始める。毎フレーム、カメラを置く前に update から呼ぶ。
// 生きているか・見えているかを前のフレームと比べて、変わった瞬間を見つける
void GameScene::UpdateArrivals()
{
    const PlayerTeam myTeam = m_player->GetTeam();
    const bool inPlay = (m_phase == GamePhase::Match || m_phase == GamePhase::Practice);

    // 自分が復活した瞬間: 落ちた場所から自分の陣営のスポーン地点の方へ戻した所で復活させ、光の柱を出す
    const bool aliveNow = m_player->IsAlive();
    if (inPlay && aliveNow && !m_selfWasAlive && myTeam != PlayerTeam::Neutral)
    {
        const Vector3 bounds = SelfBounds();
        const float radius = std::max(bounds.x, bounds.z) * 0.5f;
        Vector3 pos = m_player->getSRT().pos;
        Vector3 toHome = MapLayout::SpawnPosition(myTeam, MySpawnSlot()) - pos;
        toHome.y = 0.0f;
        const float len = toHome.Length();
        // 落とし穴・場外へ落ちた時は、スポーン地点そのものから戻る。それ以外は respawnPullback(m。マップの倍率を掛ける)だけ、スポーン地点の方へ戻す
        const float pull = m_selfRingOut ? len : BalanceConfig::respawnPullback * MapLayout::Scale();
        m_selfRingOut = false;
        if (len > 0.001f)
        {
            pos += toHome * (std::min(len, pull) / len);
        }
        pos = MapLayout::PushOutOfBlocks(pos, radius);  // 戻した先が壁・遮蔽物の中にならないように
        m_player->setPosition(pos);
        StartSpawnFx(m_myPlayerId, static_cast<int>(myTeam), false, 0.0f);
    }
    m_selfWasAlive = aliveNow;

    // 相手: 味方の復活(味方にだけ光の柱を見せる)と、練習中に後から入ってきた人(光の柱と一緒に降り立つ)
    for (const auto& [id, state] : RemotePlayers())
    {
        const bool visible = inPlay && ShouldShowRemotePlayer(state) && state.team != static_cast<int>(PlayerTeam::Neutral);
        const bool alive = state.isAlive;
        if (m_remoteTrackingPrimed)  // フェーズが変わった直後の1回目は、前のフレームの記録が無いので比べない
        {
            const auto wv = m_remoteWasVisible.find(id);
            const bool wasVisible = (wv != m_remoteWasVisible.end()) && wv->second;
            if (m_phase == GamePhase::Practice && visible && !wasVisible)
            {
                StartSpawnFx(id, state.team, true, 0.0f);
            }

            const auto wa = m_remoteWasAlive.find(id);
            const bool wasAlive = (wa == m_remoteWasAlive.end()) || wa->second;
            if (visible && alive && !wasAlive && myTeam != PlayerTeam::Neutral && state.team == static_cast<int>(myTeam))
            {
                StartSpawnFx(id, state.team, false, 0.0f);
            }
        }
        m_remoteWasVisible[id] = visible;
        m_remoteWasAlive[id] = alive;
    }
    m_remoteTrackingPrimed = true;
}

// フェーズ(target)への切り替えを始める。画面を暗転(カバー)で覆い、中間点で ApplyPhase を呼ぶ(UpdatePhaseCover)。
// fullBlack=完全な黒を挟むか(試合の始まりと終わり)。切り替えの途中なら何もしない
void GameScene::StartPhaseTransition(GamePhase target, bool fullBlack)
{
    if (m_coverTimer > 0.0f)
    {
        return;
    }
    m_coverTargetPhase = target;
    m_coverFullBlack = fullBlack;
    m_coverDuration = fullBlack ? 1.4f : 1.0f;  // 完全な黒はしっかり、軽いフェードは短め
    m_coverTimer = m_coverDuration;
    m_coverApplied = false;
}

// カバーの中間点で呼ばれる、実際のフェーズ切替。配置・ゲージ・カーソル状態をフェーズに合わせてリセットする。
// 上から順に、演出 → ルール → マップ → 人数補正 → 試合の進み → スポーン地点へ戻す → 入るフェーズごとの準備
// (ルールを先に入れないと、マップの大きさや人数補正がホストの値で決まらない)
void GameScene::ApplyPhase(GamePhase p)
{
    m_phase = p;
    m_matchStarted = (p == GamePhase::Match);  // 「試合中か」の印。m_phase と同じ意味だが、多くの所がこちらを見ているので一緒に書き換える
    // 試合の途中に入って観戦にしていた人は、試合を出る時に、ロビーで選んでいた陣営へ戻す(スポーン地点を決めるより先に)
    if (p != GamePhase::Match && m_lateJoinSpectating)
    {
        m_lateJoinSpectating = false;
        m_player->SetTeam(GameSession::GetMyTeam());
    }

    ResetPhaseEffects(p);    // 登場の演出・結果画面・ヒント・BGM をやり直す
    ApplyPhaseRules(p);      // 試合のルール(ホストから受け取ったバランス値)と擬似遅延
    ApplyPhaseMapSize(p);    // マップの大きさ(試合はホストが決めた大きさで作り直す)
    ApplyPhaseScaling(p);    // 人数補正(盾の耐久値・ガードの範囲・弾倉・制圧の速さなど)
    ResetMatchProgress();    // 制圧ゲージ・タイマー・戦績・告知・ふっとび%・置いてある物を最初に戻す

    // フェーズが変わるたびに、陣営ごとのスポーン地点の自分の枠へ戻す
    // (全員を同じ場所へ置くと、重なった人どうしの押し出しで飛ばされてしまうため、1人ずつ別の枠にする)
    m_player->setPosition(MapLayout::SpawnPosition(m_player->GetTeam(), MySpawnSlot()));

    if (p == GamePhase::Match)         EnterMatchPhase();
    else if (p == GamePhase::Practice) EnterPracticePhase();
    else                               EnterLobbyPhase();
}

// 登場の演出・復活の検出・結果画面・ヒント・BGM を、フェーズごとにやり直す
void GameScene::ResetPhaseEffects(GamePhase p)
{
    // 登場の演出・復活の検出はフェーズごとにやり直す(前のフェーズの演出を持ち越さない。ResetForNewRoundで全員生き返る)
    m_spawnFx.clear();
    m_remoteTrackingPrimed = false;
    m_selfWasAlive = true;

    // 結果画面とヒントもフェーズごとにやり直す。出ていたヒントは消し、まだ出していない物は待たせたままにする
    m_resultShownAt = -1.0f;
    m_resultMvpSounded = false;
    m_confetti.clear();
    m_hintCurrent = -1;
    m_hintTimer = 0.0f;
    m_hintPhaseTime = 0.0f;

    // BGM: 試合中は試合の曲、ロビー・練習はロビーの曲。秒読みと制圧の音は数え直す
    SoundManager::PlayBgm(p == GamePhase::Match ? Bgm::Match : Bgm::Lobby);
    m_sndCountdownSec = 99;  // 最後に鳴らした秒読みの秒(99=まだ鳴らしていない)
    m_sndCaptureStep = 0;
}

// 試合のルール: ホストから受け取ったバランス値を、マップ・人数補正より先に適用する(ホストは自分で作った同じ値)。
// 全員が同じ値で動かないと、画面ごとに当たりや吹っ飛び方がずれるため。
// 暗転までに届いていなければ自分の値のまま始め、届いた時点でReceiveMatchRulesが適用する
void GameScene::ApplyPhaseRules(GamePhase p)
{
    m_rulesApplied = false;
    if (p == GamePhase::Match && m_hasPendingRules)
    {
        MatchRules::Apply(m_pendingRules.values, m_pendingRules.valueCount);
        m_rulesApplied = true;
    }
    else if (p == GamePhase::LobbyMenu)
    {
        m_hasPendingRules = false;  // 次の試合ではホストが改めて送ってくる(前の試合のルールを持ち越さない)
    }
    // 擬似遅延は試合中だけ効かせる(ロビー・練習に入ると切る)
    ApplyPseudoLag((p == GamePhase::Match && m_hasPendingRules) ? &m_pendingRules : nullptr);
}

// マップの大きさ。試合はホストが決めた大きさ(ルールが無ければホストが数えた合計人数から)で、試合開始の暗転の中(ここ)で作り直す。
// 試合では大きさが同じでも作り直す(ホストの値で大きさごとの設定=移動速度・弾の寿命・拠点の半径が変わっていることがあるため)。
// ロビー・練習はF1で選んだ大きさ
void GameScene::ApplyPhaseMapSize(GamePhase p)
{
    // 拠点の人数補正は試合だけ(ロビー・練習は人の出入りで人数が変わり続けるため広げない)
    MapLayout::SetBaseRadiusPlayers(p == GamePhase::Match ? m_matchGunCount + m_matchShieldCount : 0);

    MapLayout::MapSize size = LobbyMapSize();
    if (p == GamePhase::Match)
    {
        const int ruled = m_rulesApplied ? m_pendingRules.mapSize : -1;
        size = (ruled >= 0 && ruled < static_cast<int>(MapLayout::MapSize::Count))
            ? static_cast<MapLayout::MapSize>(ruled)
            : MapLayout::SizeForPlayerCount(m_matchGunCount + m_matchShieldCount);
    }
    if (size != MapLayout::CurrentSize() || p == GamePhase::Match)
    {
        ApplyMapSize(size);
    }
    else if (m_baseRadius != MapLayout::BaseRadius())
    {
        CreateBase();  // 試合の後、同じ大きさのロビーへ戻った時に、試合で広げた拠点を元の広さに戻す
    }
}

// 人数補正。試合開始の暗転の中(ここ)で、ホストが数えた人数から盾の耐久値・ガードの範囲・弾倉・制圧の速さなどを決め直す。
// 直後のResetForNewRoundで耐久値・弾倉が新しい最大値で満たされ、暗転が明けた時にはHUDも新しい値になっている。
// 試合以外は1対1の基準値に戻す(「人数補正」タブで「練習中はこの人数の値を使う」をONにしている時だけ、練習で想定人数の値を使う)
void GameScene::ApplyPhaseScaling(GamePhase p)
{
    if (p == GamePhase::Match)
    {
        TeamScaling::Apply(m_matchGunCount, m_matchShieldCount);
        printf("[Match] 人数補正: 銃%d 対 盾%d\n", m_matchGunCount, m_matchShieldCount);
    }
    else if (p == GamePhase::Practice && m_scalingSimInPractice)
    {
        TeamScaling::Apply(m_scalingSimGun, m_scalingSimShield);
    }
    else
    {
        TeamScaling::Apply(1, 1);
    }
}

// 制圧ゲージ・試合の残り時間・戦績・見せ場の演出・ふっとび%・置いてある物を、最初に戻す(次の試合へ持ち越さない)。
// フェーズが変わるたびに ApplyPhase から呼ぶ
void GameScene::ResetMatchProgress()
{
    // 制圧ゲージは0、残り時間は試合の制限時間(秒)に戻す(試合フェーズ以外では進めない)
    m_baseCaptureProgress = 0.0f;
    m_matchTimeRemaining = BalanceConfig::matchTimeLimit;
    m_matchOver = false;
    m_matchEndReturnTimer = 0.0f;
    m_matchEndSlowTimer = 0.0f;

    // 見せ場の演出と戦績も、次の試合へ持ち越さない
    m_matchStats.clear();
    m_killLog.clear();
    m_announceTimer = 0.0f;
    m_announcedTime60 = false;
    m_announcedTime30 = false;
    m_announcedCapture75 = false;
    m_announcedCapture90 = false;
    m_killStreak = 0;
    m_killStreakTimer = 0.0f;
    m_parryChain = 0;
    m_parryChainTimer = 0.0f;
    m_outcomeBannerScale = 1.0f;
    m_outcomeBannerLocked = false;
    m_outcomeBannerTimer = 0.0f;

    m_player->ResetForNewRound();  // ふっとび%・耐久値を最初に戻す
    ResetProps();                  // 爆弾積み木・ばね床も最初に戻す
    m_selfRingOut = false;
}

// 試合に入る: 自分の陣営のスポーン地点の向きを向いて開始演出を始め、全員を光の柱と一緒に降り立たせ、カーソルを隠す
void GameScene::EnterMatchPhase()
{
    m_player->FaceView(MapLayout::SpawnViewYaw(m_player->GetTeam()));
    m_introTimer = m_introDuration;  // 暗転が明けるのに合わせて、自分の陣営のスポーン地点を見せる演出を始める

    // 全員が光の柱と一緒に降り立つ。陣営ごとに接続順で少しずつずらし、次々に降り立つように見せる
    if (m_player->GetTeam() != PlayerTeam::Neutral)
    {
        StartMatchSpawnFx(m_myPlayerId, static_cast<int>(m_player->GetTeam()), m_myConnectedAtEpochMs);
    }
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral)) continue;
        StartMatchSpawnFx(id, state.team, state.connectedAtEpochMs);
    }
    // 試合中はカメラ操作専有(カーソル非表示)
    HideCursorForPlay();
    printf("[Match] 試合開始\n");
}

// 1人の登場の光の柱を、陣営の中で何番目に入ったか(早く入った順)だけ遅らせて始める。
// id・team=その人と陣営、connectedAt=その人の接続時刻(エポックからのms)。遅らせる秒は kMatchSpawnDelay + 順番 × kMatchSpawnStagger
// (盾の陣営だけ、さらに 0.09秒足す。両陣営の光の柱が同時に出ないようにするため)
void GameScene::StartMatchSpawnFx(int id, int team, long long connectedAt)
{
    int order = 0;  // この人より早く入った、同じ陣営の人の数
    // 並べ方は ConnectedEarlier(接続時刻が早い順、同じならIDが小さい順。ホストの決め方と同じ)
    if (m_player->GetTeam() == static_cast<PlayerTeam>(team) && m_myPlayerId != id
        && ConnectedEarlier(m_myConnectedAtEpochMs, m_myPlayerId, connectedAt, id))
    {
        order++;
    }
    for (const auto& [otherId, other] : RemotePlayers())
    {
        if (otherId == id || other.team != team) continue;
        if (ConnectedEarlier(other.connectedAtEpochMs, otherId, connectedAt, id)) order++;
    }
    const float teamOffset = (team == static_cast<int>(PlayerTeam::Shield)) ? 0.09f : 0.0f;  // 両陣営が同時に揃わないよう少しずらす
    StartSpawnFx(id, team, true, kMatchSpawnDelay + teamOffset + kMatchSpawnStagger * static_cast<float>(order));
}

// 練習に入る: 試合開始と同じ開始演出(スポーン地点の前から振り返るカメラ+光の柱と一緒に降り立つ)にして、カーソルを隠す
void GameScene::EnterPracticePhase()
{
    m_player->FaceView(MapLayout::SpawnViewYaw(m_player->GetTeam()));
    m_localReadyForMatch = false;  // 練習に抜けている間は準備OK扱いにしない(ホストが揃わないまま開始できてしまうのを防ぐ)
    m_introTimer = m_introDuration;
    if (m_player->GetTeam() != PlayerTeam::Neutral)
    {
        StartSpawnFx(m_myPlayerId, static_cast<int>(m_player->GetTeam()), true, kMatchSpawnDelay);
    }
    HideCursorForPlay();
}

// ロビーに入る: 顔をカメラに向け、試合開始・準備OKの合図を押し直してもらう状態にして、メニュー操作用にカーソルを出す
void GameScene::EnterLobbyPhase()
{
    // ロビーのカメラは南(-Z側)から映すので、顔を南へ向ける(体の向きrot.y=0で-Zを向く。視点yaw=πがその向きに対応する)
    m_player->FaceView(DirectX::XM_PI);
    m_localWantsMatchStart = false;  // 次のラウンド用にリセット(ホストが押し直す)
    m_startRequestSent = false;
    m_network.ClearServerMatchStart();  // 前の試合の合図が残っていても使わない
    m_localReadyForMatch = false;    // ゲストの準備OKも毎回押し直してもらう
    // メニュー操作用にカーソルを表示する
    m_cursorHidden = false;
    SetCursorShown(true);
    ClipCursor(nullptr);
}

// 練習・試合中はカメラ操作専有にする(カーソルを隠して、窓の中に閉じ込める)
void GameScene::HideCursorForPlay()
{
    m_cursorHidden = true;
    SetCursorShown(false);
    ConfineCursorToWindow();
}

// 暗転(カバー)のタイマーを deltaSeconds(秒)だけ進める。中間点(進行度0.5、画面が覆われた所)で一度だけ ApplyPhase を実行する。毎フレーム update から呼ぶ
void GameScene::UpdatePhaseCover(float deltaSeconds)
{
    if (m_coverTimer <= 0.0f)
    {
        return;
    }

    m_coverTimer -= deltaSeconds;

    const float t = 1.0f - (m_coverTimer / m_coverDuration);  // 0→1
    if (!m_coverApplied && t >= 0.5f)
    {
        ApplyPhase(m_coverTargetPhase);
        m_coverApplied = true;
    }

    if (m_coverTimer < 0.0f)
    {
        m_coverTimer = 0.0f;
    }
}

// 練習モードのダミーから、m_practiceFireInterval 秒ごとに自分へ向けて弾を撃つ(F1 で練習モードを入れている時だけ)。毎フレーム update から呼ぶ。
// ダミーの弾は通信に乗せず、この画面だけで当たりを見る(fromPracticeDummy)
void GameScene::UpdatePracticeMode(float deltaSeconds)
{
    if (!m_practiceModeEnabled)
    {
        return;
    }

    m_practiceFireTimer -= deltaSeconds;
    if (m_practiceFireTimer > 0.0f)
    {
        return;
    }
    m_practiceFireTimer = m_practiceFireInterval;  // 検証用に自由に調整できる、ダミー専用の発射間隔

    // ダミー自体は足元基準の固定位置。マズル(発射位置)は実際の銃と同じ胸の高さから、現在の自分の位置(胸の高さ)へ向けて撃つ
    // (ダミーは自分が選んだモデルをそのまま流用しているため、高さもSelfBounds()で揃える)
    const float practiceMuzzleHeight = SelfGroundOffset() + SelfBounds().y * 0.7f;
    Vector3 muzzlePos = m_practiceDummyPos + Vector3(0.0f, practiceMuzzleHeight, 0.0f);
    Vector3 aimPos = m_player->getSRT().pos + Vector3(0.0f, practiceMuzzleHeight, 0.0f);
    Vector3 dir = aimPos - muzzlePos;
    if (dir.LengthSquared() <= 0.0001f)
    {
        return;  // ダミーの真上にでも立たない限り起きないはずだが、念のため0ベクトル正規化を避ける
    }
    dir.Normalize();

    Bullet bullet{};
    bullet.position = muzzlePos;
    bullet.velocity = dir * BalanceConfig::bulletSpeed;
    bullet.fromPracticeDummy = true;
    m_bullets.push_back(bullet);
}

// 拠点の制圧ゲージ(0〜100)と試合の残り時間(秒)を進め、決着を決める。毎フレーム update から呼ぶ。
// 決め方は3通り: ①審判ありの試合はサーバーの値 ②ホストではない人はホストの値 ③ホストは自分で計算する
void GameScene::UpdateBaseCapture(float deltaSeconds)
{
    if (m_matchOver)
    {
        FollowHostBackToLobby();  // 決着後: ホストが先にロビーへ戻ったら、待たずに一緒に戻る
        return;
    }

    if (!m_matchStarted)
    {
        return;  // ロビー待機中はゲージ・タイマーを進めない(ホストが開始するまで足並みを揃える)
    }

    // 拠点の中の人数は全員が自分で数える(制圧中/阻止中のHUD表示用)。ゲージ・残り時間・勝敗を決めるのは、審判なしならホストだけ
    CountPlayersInBase();

    // 試合の時間は、暗転と開始演出が終わって動けるようになってから数える
    // (暗転の途中から数えると、動ける頃には数秒減ってしまうため)
    const bool playersCanMove = (m_coverTimer <= 0.0f && m_introTimer <= 0.0f);

    // ① 審判ありの試合中は、制圧ゲージ・残り時間・決着をサーバーが全員の位置から決める(サーバーの値が一度届いてから使う)
    if (RefereeOn() && m_serverCaptureSeen)
    {
        UseServerCaptureJudgment();
        return;
    }
    // ② ホスト以外: ホストの最新の値をそのまま使い、決着もホストの合図で行う(自分では決めない)
    if (FollowHostCaptureJudgment(deltaSeconds, playersCanMove))
    {
        return;
    }
    // ③ ホスト: 自分に見えている情報から計算し、勝敗を決める。
    // 動けるようになるまでは、ゲージも残り時間も止めておく(ゲストはホストのこの値を使うので、全員そろって止まる)
    if (!playersCanMove)
    {
        return;
    }
    StepCaptureAsHost(deltaSeconds);
}

// 決着後は、演出を見せる猶予(m_matchEndReturnTimer)を置いてからロビーへ自動で戻る。
// SetCurrentScene()は呼んだ瞬間に同期的にthis(GameScene)をdisposeしてdeleteするため、
// ここでは呼ばない(タイマーはスローや倍速に影響されないようupdate()の先頭で実時間で減らし、実際の遷移はupdate()の一番最後でだけ行う)
// この関数は、ホストが先にロビーへ戻ったら(F1の「ロビーへすぐ戻る」。ホストの試合結果が -1 になる)、猶予を0にして待たずに一緒に戻るようにする
void GameScene::FollowHostBackToLobby()
{
    PlayerState endedHost{};
    if (FindRemoteHost(endedHost) && endedHost.hostMatchResult < 0)
    {
        m_matchEndReturnTimer = 0.0f;
    }
}

// 拠点の中にいるか(拠点の真ん中から、水平の距離が半径以内)
bool GameScene::IsInBase(const Vector3& pos) const
{
    const float dx = pos.x - m_baseCenter.x;
    const float dz = pos.z - m_baseCenter.z;
    return (dx * dx + dz * dz) <= (m_baseRadius * m_baseRadius);
}

// 拠点の中にいる人数を陣営ごとに数える(落ちて復活を待っている人・観戦の人は数えない)。m_gunCountInZone・m_shieldCountInZone に入れる
void GameScene::CountPlayersInBase()
{
    int gunCountInZone = 0;
    int shieldCountInZone = 0;

    if (m_player->IsAlive())
    {
        Vector3 selfPos = m_player->getSRT().pos;
        if (IsInBase(selfPos))
        {
            if (m_player->GetTeam() == PlayerTeam::Gun) gunCountInZone++;
            else if (m_player->GetTeam() == PlayerTeam::Shield) shieldCountInZone++;
        }
    }

    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral) || !state.isAlive)
        {
            continue;  // 観戦の人・落ちて復活を待っている人は制圧に関わらない
        }

        if (!IsInBase(Vector3(state.posX, state.posY, state.posZ)))
        {
            continue;
        }

        if (state.team == static_cast<int>(PlayerTeam::Gun)) gunCountInZone++;
        else if (state.team == static_cast<int>(PlayerTeam::Shield)) shieldCountInZone++;
    }

    m_gunCountInZone = gunCountInZone;
    m_shieldCountInZone = shieldCountInZone;
}

// ① サーバーの審判の値を使う。制圧ゲージだけでなく、残り時間と決着(制圧完了・時間切れ)もサーバーが決める。ホストも含めて全員がサーバーの値を使うので、
// ホストの回線が遅くても全員の時計はそろい、ホストが抜けても時計は止まらない(ホストの画面で数えると、ホスト自身の出入りだけ遅れなく数えられて有利になるため)
void GameScene::UseServerCaptureJudgment()
{
    m_usingHostJudgment = false;
    m_baseCaptureProgress = m_serverCaptureProgress;
    m_matchTimeRemaining = m_serverTimeRemaining;
    if (m_serverResult == 1 || m_serverCaptureDone)
    {
        EndMatch(PlayerTeam::Gun);  // 拠点制圧完了(サーバーが決めた)
    }
    else if (m_serverResult == 2)
    {
        EndMatch(PlayerTeam::Shield);  // 時間切れ(サーバーが決めた)
    }
}

// ② ホストではない時: ホストの最新の値をそのまま使う。ホストがいれば true(自分では計算しない)。
// 試合の途中でホストが抜けた時は、次に早く接続した人がホストになり、最後に受け取った値から計算を引き継ぐ
bool GameScene::FollowHostCaptureJudgment(float deltaSeconds, bool playersCanMove)
{
    PlayerState host{};
    m_usingHostJudgment = false;
    if (!FindRemoteHost(host))
    {
        return false;  // 自分がホスト
    }
    if (host.hostMatchResult >= 0)
    {
        m_usingHostJudgment = true;
        m_baseCaptureProgress = host.hostCaptureProgress;
        m_matchTimeRemaining = host.hostMatchTimeRemaining;
        if (host.hostMatchResult == 1) EndMatch(PlayerTeam::Gun);
        else if (host.hostMatchResult == 2) EndMatch(PlayerTeam::Shield);
    }
    else
    {
        // ホストがまだ試合に入っていない(暗転のタイミングの差)間は、残り時間だけ進めて待つ(動けるようになってから)
        if (playersCanMove)
        {
            m_matchTimeRemaining = std::max(0.0f, m_matchTimeRemaining - deltaSeconds);
        }
    }
    return true;
}

// 制圧ゲージが1秒に進む量(%/秒。+は銃の陣営へ進む、-は戻る)。拠点の中の人数だけで決まる(サーバーの審判 Referee::StepCapture と同じ式)
float GameScene::CaptureRatePerSecond(int gunCountInZone, int shieldCountInZone)
{
    // 盾の陣営がいなければ、銃の陣営の人数(上限 baseCaptureMaxAttackers 人)に比例して進む。
    // 盾の陣営が1人でも拠点の中にいれば妨害成立(この速さでは進まない)
    if (shieldCountInZone == 0 && gunCountInZone > 0)
    {
        const int effectiveAttackers = (gunCountInZone < BalanceConfig::baseCaptureMaxAttackers) ? gunCountInZone : BalanceConfig::baseCaptureMaxAttackers;
        return BalanceConfig::baseCaptureRatePerAttacker * effectiveAttackers;
    }
    if (shieldCountInZone > 0 && gunCountInZone >= shieldCountInZone)
    {
        // 押し合い: 拠点の中の銃の陣営が同じ人数以上なら、(人数の差+1) × contestedCaptureRatePerExtra で進む(上限 contestedCaptureRateMax)
        return std::min(BalanceConfig::contestedCaptureRatePerExtra * static_cast<float>(gunCountInZone - shieldCountInZone + 1),
            BalanceConfig::contestedCaptureRateMax);
    }
    // 戻る: 銃の陣営が誰もいない間は baseCaptureDecayRate で少しずつ戻り、盾の陣営が人数で負けずにいれば defenderPushbackRate を足して押し戻す
    float down = 0.0f;  // 1秒あたりに戻る量
    if (gunCountInZone == 0) down += BalanceConfig::baseCaptureDecayRate;
    if (shieldCountInZone > 0 && gunCountInZone <= shieldCountInZone) down += BalanceConfig::defenderPushbackRate;
    return -down;
}

// ③ ホスト: 制圧ゲージと制限時間を deltaSeconds(秒)だけ進め、制圧完了(100)なら銃の陣営、時間切れなら盾の陣営(守り切り)の勝ち
void GameScene::StepCaptureAsHost(float deltaSeconds)
{
    const float rate = CaptureRatePerSecond(m_gunCountInZone, m_shieldCountInZone);  // 1秒に進む量
    m_baseCaptureProgress = std::clamp(m_baseCaptureProgress + rate * deltaSeconds, 0.0f, 100.0f);
    if (m_baseCaptureProgress >= 100.0f)
    {
        EndMatch(PlayerTeam::Gun);  // 拠点制圧完了
        return;
    }

    // 制限時間を消費し、0になったら盾の陣営の勝利(守り切り成功)
    m_matchTimeRemaining -= deltaSeconds;
    if (m_matchTimeRemaining <= 0.0f)
    {
        m_matchTimeRemaining = 0.0f;
        EndMatch(PlayerTeam::Shield);
    }
}

// F1 の調整画面で、試合のルールになる値(バランス値など)の入力欄を囲む始まり。試合中は欄を灰色にして触れなくする。
// 必ず EndRuleLock と組で呼ぶ
void GameScene::BeginRuleLock()
{
    // 試合中に誰かが値を変えると、また画面ごとに違う値で動いてずれるため、試合中は変えられないようにする
    const bool locked = (m_phase == GamePhase::Match);
    if (locked)
    {
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "試合中は変更できない(ホストが試合開始時に配った値で固定。変更は次の試合から)");
    }
    ImGui::BeginDisabled(locked);
}

// BeginRuleLock で始めた囲みを閉じる
void GameScene::EndRuleLock()
{
    ImGui::EndDisabled();
}

// ホストが配った試合のルール(バランス値・マップの大きさ・擬似遅延)を受け取り、試合開始の暗転の中で使うよう取っておく。毎フレーム update から呼ぶ
void GameScene::ReceiveMatchRules()
{
    for (const auto& rules : m_network.GetAndClearMatchRules())
    {
        m_pendingRules = rules;
        m_hasPendingRules = true;
        printf("[Match] 試合のルールを受信(プレイヤー%dから、値%d個、マップ%d)\n", rules.senderId, rules.valueCount, rules.mapSize);

        // 試合開始の暗転までに届かなかった(先に試合が始まった)場合は、届いた今この場で適用する。
        // マップはもう作ってあるので作り直さず、バランス値と人数補正と拠点の広さだけ合わせる
        if (m_phase == GamePhase::Match && !m_rulesApplied)
        {
            MatchRules::Apply(m_pendingRules.values, m_pendingRules.valueCount);
            TeamScaling::Apply(m_matchGunCount, m_matchShieldCount);
            CreateBase();  // 拠点の半径・人数補正の値がホストの値に変わっていることがあるため
            ApplyPseudoLag(&m_pendingRules);
            m_rulesApplied = true;
            printf("[Match] 試合のルールを遅れて適用した\n");
        }
    }
}

// 通信の確かめ用の擬似遅延(届くのを遅らせるms・ばらつきのms・捨てる割合%)を、ルールの値にそろえる。rules が nullptr なら擬似遅延を切る。
// 試合の時はホストが配った値を、全員が同じだけ使う
void GameScene::ApplyPseudoLag(const MatchRulesPacket* rules)
{
    m_appliedLagDelayMs = (rules != nullptr) ? rules->lagDelayMs : 0;
    m_appliedLagJitterMs = (rules != nullptr) ? rules->lagJitterMs : 0;
    m_appliedLagLossPercent = (rules != nullptr) ? rules->lagLossPercent : 0.0f;
    m_network.SetPseudoLag(m_appliedLagDelayMs, m_appliedLagJitterMs, m_appliedLagLossPercent);
}

// 試合を終わらせる(winner=勝った陣営)。決着の音と表示を出し、スロー(1.5秒)とロビーへ戻るまでの猶予(9秒)を始める。
// 2回目以降は何もしない(サーバー・ホストの判定が毎フレーム届いても、決着は1回だけ)
void GameScene::EndMatch(PlayerTeam winner)
{
    if (m_matchOver)
    {
        return;
    }
    m_matchOver = true;
    m_matchWinner = (winner == PlayerTeam::Gun) ? 1 : 2;
    m_matchEndReturnTimer = 9.0f;  // 演出と戦績を見せてからロビーへ戻るまでの猶予(秒、実時間)
    m_matchEndSlowTimer = 1.5f;    // 決着の瞬間のスローの長さ(秒、実時間)
    if (winner == PlayerTeam::Gun)
    {
        m_baseCaptureProgress = 100.0f;
    }
    else
    {
        m_matchTimeRemaining = 0.0f;
    }

    const PlayerTeam myTeam = m_player->GetTeam();
    // 決着の音: BGMを止めて、勝ち・負けの音を鳴らす(観戦は勝ちの音)
    SoundManager::StopBgm();
    SoundManager::Play((myTeam == PlayerTeam::Neutral || myTeam == winner) ? Se::Win : Se::Lose);
    if (myTeam == PlayerTeam::Neutral)
    {
        if (winner == PlayerTeam::Gun) ShowOutcomeBanner("銃の陣営の勝ち!", 1.0f, 0.6f, 0.25f);
        else                           ShowOutcomeBanner("盾の陣営の勝ち!", 0.3f, 0.7f, 1.0f);
    }
    else
    {
        const bool won = (myTeam == winner);
        ShowOutcomeBanner(won ? "VICTORY!" : "DEFEAT...", won ? 0.3f : 1.0f, won ? 1.0f : 0.3f, won ? 0.4f : 0.3f);
    }

    // 決着の表示はロビーへ戻るまで大きく出し続け、後から届いた判定で上書きしない
    m_outcomeBannerScale = 1.6f;
    m_outcomeBannerTimer = m_matchEndReturnTimer;
    m_outcomeBannerLocked = true;
    printf("[Match] %s\n", (winner == PlayerTeam::Gun) ? "拠点制圧完了。銃の陣営の勝利" : "制限時間終了。盾の陣営の勝利(守り切り成功)");
}

// 試合開始の合図を探し、見つかったら暗転を挟んで試合へ(ホストが押した時は人数とルールを送る)
void GameScene::CheckMatchStartSignal()
{
    // ロビーメニューまたは練習中で、まだ遷移中でなければ、試合開始の合図(自分がホストで押した、または誰かのmatchHasStartedがtrue)を探す。
    // 見つかったら暗転を挟んで試合フェーズへ。練習中に他の人が試合を始めた場合も、ちゃんと試合へ引き込まれるようにする
    if ((m_phase == GamePhase::LobbyMenu || m_phase == GamePhase::Practice) && m_coverTimer <= 0.0f)
    {
        // 審判をするサーバーなら、試合はサーバーの合図で始める。ホストが開始を押すと、それがサーバーに届き、
        // サーバーがホストも含めた全員へ合図を送る(ホストだけ自分の画面ですぐ始めると、他の人は中継の分だけ遅れるため)
        const bool serverStarts = m_network.IsServerReferee();
        bool startSignal = false;
        if (m_localWantsMatchStart && !m_startRequestSent)
        {
            m_startRequestSent = true;  // ルールを送るのは1回だけ(サーバーの合図を待つ間、毎フレームここに来るので)
            if (!serverStarts) startSignal = true;
            // 自分(ホスト)が開始した: この瞬間の銃の陣営・盾の陣営の人数を数える(観戦は数えない。0人なら1人とする)。PlayerStateで全員に配る
            int gun = 0;
            int shield = 0;
            if (m_player->GetTeam() == PlayerTeam::Gun) gun++;
            else if (m_player->GetTeam() == PlayerTeam::Shield) shield++;
            for (const auto& [id, state] : RemotePlayers())
            {
                if (state.team == static_cast<int>(PlayerTeam::Gun)) gun++;
                else if (state.team == static_cast<int>(PlayerTeam::Shield)) shield++;
            }
            m_matchGunCount = std::max(gun, 1);
            m_matchShieldCount = std::max(shield, 1);

            // 試合のルール: 自分(ホスト)のバランス値と、この人数で使うマップの大きさを1回だけ全員へ送る。自分も同じ値を暗転の中で使う
            m_pendingRules = MatchRulesPacket{};
            m_pendingRules.senderId = m_myPlayerId;
            m_pendingRules.mapSize = static_cast<int>(MapLayout::SizeForPlayerCount(m_matchGunCount + m_matchShieldCount));
            m_pendingRules.valueCount = MatchRules::Capture(m_pendingRules.values, MATCH_RULES_VALUE_COUNT);
            m_pendingRules.lagDelayMs = m_lagDelayMs;
            m_pendingRules.lagJitterMs = m_lagJitterMs;
            m_pendingRules.lagLossPercent = m_lagLossPercent;
            m_hasPendingRules = true;
            m_network.SendMatchRules(m_pendingRules);
            printf("[Match] 試合のルールを送信(値%d個、マップ%d)\n", m_pendingRules.valueCount, m_pendingRules.mapSize);
        }
        if (serverStarts)
        {
            // サーバーからの合図と、ホストが数えた人数(サーバーが中継してくる)
            int gun = 1, shield = 1;
            bool lateJoin = false;
            if (m_network.TakeServerMatchStart(gun, shield, lateJoin))
            {
                startSignal = true;
                // 試合の途中で部屋に入った: 人数とマップはもう決まっているので、この試合は観戦で見る(ロビーへ戻ると元の陣営に戻る)
                if (lateJoin && m_player->GetTeam() != PlayerTeam::Neutral)
                {
                    m_lateJoinSpectating = true;
                    m_player->SetTeam(PlayerTeam::Neutral);
                    printf("[Match] 試合の途中に入ったので、この試合は観戦で見る\n");
                }
                m_matchGunCount = std::max(gun, 1);
                m_matchShieldCount = std::max(shield, 1);
            }
        }
        else if (!startSignal)
        {
            for (const auto& [id, state] : RemotePlayers())
            {
                if (state.matchHasStarted)
                {
                    // ホストが数えた人数を受け取る(古い相手で0が来ても1として扱う)
                    startSignal = true;
                    m_matchGunCount = std::max(state.matchGunCount, 1);
                    m_matchShieldCount = std::max(state.matchShieldCount, 1);
                    break;
                }
            }
        }

        if (startSignal)
        {
            StartPhaseTransition(GamePhase::Match, true);  // 完全な黒を挟んで試合へ
        }
    }
}

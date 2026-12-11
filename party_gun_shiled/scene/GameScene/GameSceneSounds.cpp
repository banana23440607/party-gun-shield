// GameSceneの部品: 音: 持ち替え・構え・ダッシュなどの動作の音と、試合の音。
// どれも「前のフレームと比べて変わった瞬間」に1回だけ鳴らす(前のフレームの様子は m_sndPrev〜 に覚えておく)。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// 毎フレーム(自分のキャラを動かした後): 自分の動作の音と、相手が突進を出した音を鳴らす
void GameScene::UpdateActionSounds()
{
    // 音を鳴らすのは、練習・試合で自分が生きている間だけ(ロビーに戻った時・復活した時に持ち物が戻っても鳴らさない)
    const bool audible = (m_phase == GamePhase::Practice || m_phase == GamePhase::Match) && m_player->IsAlive() && m_coverTimer <= 0.0f;

    // 武器を持ち替えた
    const int weapon = static_cast<int>(m_player->GetWeapon());
    if (audible && m_sndPrevWeapon >= 0 && weapon != m_sndPrevWeapon) SoundManager::Play(Se::WeaponSwitch);
    m_sndPrevWeapon = weapon;

    // 曲射 ⇔ 直線を切り替えた
    const bool arc = m_player->IsArcMode();
    if (audible && arc != m_sndPrevArc) SoundManager::Play(Se::ShotModeToggle, 1.0f, arc ? 0.85f : 1.15f);  // 曲射は低め、直線は高めにして聞き分ける
    m_sndPrevArc = arc;

    // 盾を構えた瞬間
    const bool guard = m_player->IsGuarding();
    if (audible && guard && !m_sndPrevGuard) SoundManager::Play(Se::GuardUp);
    m_sndPrevGuard = guard;

    // ダッシュを始めた瞬間
    const bool dash = m_player->IsDashing();
    if (audible && dash && !m_sndPrevDash) SoundManager::Play(Se::Dash);
    m_sndPrevDash = dash;

    // リロードを始めた・終わった
    const bool reload = m_player->IsReloading();
    if (audible && reload && !m_sndPrevReload) SoundManager::Play(Se::Reload);
    if (audible && !reload && m_sndPrevReload) SoundManager::Play(Se::ReloadDone);
    m_sndPrevReload = reload;

    // 突進がまた使えるようになった瞬間(クールタイムが明けた・ダッシュの残りが戻った・盾が直った)に、小さく鳴らしてゲージと札を光らせる。
    // 盾を持っている時だけ(銃を持っている間に明けた時は鳴らさない。持ち替えただけでは鳴らない)
    if (m_player->CanTackle())
    {
        const bool ready = (m_player->GetTackleState() == Player::TackleState::Ready);
        if (ready && !m_tackleWasReady && audible && m_player->GetWeapon() == Player::Weapon::Shield)
        {
            SoundManager::Play(Se::TackleReady);
            m_tackleReadyFlash = 0.35f;
        }
        m_tackleWasReady = ready;
    }

    // 溜めている間は音を繰り返し鳴らし、溜まるほど高くする。溜めきった瞬間に合図の音
    if (audible && m_player->IsCharging())
    {
        const float ratio = std::clamp(m_player->GetChargeRatio(), 0.0f, 1.0f);
        SoundManager::StartLoop(Se::ChargeLoop);
        SoundManager::SetLoopPitch(Se::ChargeLoop, 0.8f + 0.7f * ratio);
        const bool full = (ratio >= 1.0f);
        if (full && !m_sndPrevChargeFull) SoundManager::Play(Se::ChargeReady);
        m_sndPrevChargeFull = full;
    }
    else
    {
        SoundManager::StopLoop(Se::ChargeLoop);
        m_sndPrevChargeFull = false;
    }

    // 相手が突進を出した瞬間(その人の場所から)
    for (const auto& [id, state] : RemotePlayers())
    {
        const bool tackling = (state.weaponFlags & WeaponFlag::Tackling) != 0 && state.isAlive && ShouldShowRemotePlayer(state);
        bool& was = m_sndRemoteTackling[id];
        if (tackling && !was)
        {
            SoundManager::PlayAt(Se::TackleStart, Vector3(state.posX, state.posY + 1.0f, state.posZ), 0.8f);
            TriggerOneShot(id, 2);  // 相手の突進も、体ごとぶつかるモーションにする
        }
        was = tackling;
    }
}

// 毎フレーム: 試合開始・残り5秒の秒読み・制圧が進んだ音を鳴らす
void GameScene::UpdateMatchSounds()
{
    // 試合開始の演出が終わった瞬間に、開始の音
    const bool introRunning = (m_phase == GamePhase::Match && m_introTimer > 0.0f);
    if (m_phase == GamePhase::Match && m_sndIntroRunning && !introRunning) SoundManager::Play(Se::Go);
    m_sndIntroRunning = introRunning;

    if (m_phase != GamePhase::Match || m_matchOver || introRunning || m_coverTimer > 0.0f)
    {
        return;
    }

    // 残り5秒からの秒読み(1秒ごと。最後の1秒ほど高く)
    const int sec = static_cast<int>(std::ceil(m_matchTimeRemaining));
    if (sec >= 1 && sec <= 5 && sec < m_sndCountdownSec)
    {
        SoundManager::Play(Se::Countdown, 1.0f, 1.0f + 0.1f * static_cast<float>(5 - sec));
        m_sndCountdownSec = sec;
    }

    // 拠点の制圧が10%進むごとに小さく鳴らす(進むほど高く)。下がった時は数え直して、また上がった時に鳴らす
    const int step = static_cast<int>(m_baseCaptureProgress / 10.0f);
    if (step > m_sndCaptureStep && step < 10)
    {
        SoundManager::Play(Se::CaptureTick, 1.0f, 1.0f + 0.05f * static_cast<float>(step));
    }
    m_sndCaptureStep = step;
}

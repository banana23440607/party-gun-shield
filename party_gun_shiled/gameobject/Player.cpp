#include "Player.h"
#include <algorithm>
#include <cmath>

namespace
{
    constexpr float kBodyTurnSpeed = 15.0f;  // 本体が1秒あたりに回頭できる量(ラジアン)。瞬時切り替えを滑らかにするための上限
    constexpr float kMoveAccelTau = 0.045f;  // 加速の速さ(秒)。この時間で目指す速度との差が約6割縮む(0.1秒で約9割)
    constexpr float kMoveDecelTau = 0.035f;  // 減速の速さ(秒)。止まる時は少しだけ早く(0.08秒で9割)
}

// 作った時に1回呼ぶ。位置を原点にする(スポーン地点へはGameSceneが置き直す)
void Player::init()
{
    m_srt.pos = Vector3(0.0f, 0.0f, 0.0f);
}

// フェーズが変わる時に、%・盾・弾・落ちている状態を戻す(Player.h を見る)
void Player::ResetForNewRound()
{
    m_knockPct = 0.0f;           // 新しい試合・ロビーでは、ふっとび%を0から始める
    m_isAlive = true;
    m_respawnTimer = 0.0f;
    m_moveVelocity = Vector3(0.0f, 0.0f, 0.0f);  // 新しい試合・ロビーへ移る時に、前の勢いを持ち越さない
    m_flyVelocity = Vector3(0.0f, 0.0f, 0.0f);
    m_flyVerticalSpeed = 0.0f;
    m_dizzyRemaining = 0.0f;
    m_fallingInHole = false;
    m_springJump = false;
    m_springLanded = false;
    m_lastKnockBy = -1;
    m_sinceLastKnock = 999.0f;
    m_srt.pos.y = 0.0f;
    m_shieldDurability = BalanceConfig::shieldMaxDurability;
    m_shieldBroken = false;
    m_shieldBrokenTimer = 0.0f;
    m_guardCooldownRemaining = 0.0f;
    m_parryWindowRemaining = 0.0f;
    m_ammo = BalanceConfig::magazineSize;
    m_reloadRemaining = 0.0f;
    m_parryCooldownRemaining = 0.0f;
    m_isGuarding = false;
    m_weapon = SpecialtyWeapon(m_team);  // 次の試合は、陣営の得意な武器を持って始める
    m_switchRemaining = 0.0f;
    m_chargeHold = 0.0f;
    // ダッシュの残量・突進の途中と待ち時間なども戻す(ロビーで使った分を持ち越すと、試合の始まりで人によって
    // ダッシュが減っていたり突進が使えなかったりして不公平になる。突進の途中なら、スポーン地点へ移った後も滑っていく)
    ResetLoadout();
}

// 武器を持ち替える。weaponSwitchTime秒の持ち替えの間は、撃てず守れない
void Player::SwitchWeapon(Weapon weapon)
{    m_weapon = weapon;
    m_switchRemaining = BalanceConfig::weaponSwitchTime;
    // 持ち替えたら、それまでの武器の動作は解く(盾を下ろしたらガードもパリィ受付も終わり、銃を下ろしたらリロードもやめる。残弾はそのまま)
    m_isGuarding = false;
    m_parryWindowRemaining = 0.0f;
    m_reloadRemaining = 0.0f;
    m_chargeHold = 0.0f;
}

// 溜め撃ちの溜まり具合(0〜1)。押してからchargeStartDelay秒を過ぎてから、chargeTime秒かけて1になる
float Player::GetChargeRatio() const
{
    if (BalanceConfig::chargeTime <= 0.0f) return 0.0f;
    return std::clamp((m_chargeHold - BalanceConfig::chargeStartDelay) / BalanceConfig::chargeTime, 0.0f, 1.0f);
}

// 視点を水平の角度yaw(ラジアン)へ向け、体も同じ向きにする(フェーズに入った時)
void Player::FaceView(float yaw)
{
    m_yaw = yaw;
    m_pitch = 0.0f;

    // update()の「進行方向→体の向き」と同じ式で、視点の正面方向から体の向きを求める
    Vector3 forward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), Matrix4x4::CreateFromYawPitchRoll(yaw, 0.0f, 0.0f));
    m_srt.rot.y = atan2f(-forward.x, -forward.z);
}

// 1フレーム分の動き(GameSceneが毎フレーム呼ぶ。delta はマイクロ秒)。することごとの関数に分けてあり、部品はこの下に同じ順で並ぶ
void Player::update(uint64_t delta)
{
    if (!m_controller)
    {
        return;  // コントローラー未設定なら何もしない(通常は起きない想定)
    }

    float deltaSeconds = static_cast<float>(delta) / 1000000.0f;  // マイクロ秒→秒

    if (!m_isAlive)
    {
        UpdateWhileDown(deltaSeconds);  // 落ちている間: 穴へ沈んでいく・復活を待つ
        return;
    }

    m_controller->Update(delta);          // コントローラー自身の内部状態(Botのタイマー等)を更新
    m_currentIntent = m_controller->GetIntent();  // このフレームの入力を受け取る(TryFire()などでも使い回す)

    // 吹っ飛んでいる間は、視点だけ動かせて、移動・撃つ・守る・持ち替えなどは受け付けない
    if (IsFlying())
    {
        const float yawDelta = m_currentIntent.lookYawDelta;      // 視点の動きだけは残す
        const float pitchDelta = m_currentIntent.lookPitchDelta;
        m_currentIntent = PlayerIntent{};
        m_currentIntent.lookYawDelta = yawDelta;
        m_currentIntent.lookPitchDelta = pitchDelta;
    }

    // 視点角度の更新（コントローラーから受け取ったデルタをそのまま加算。感度計算はコントローラー側の責務）
    m_yaw += m_currentIntent.lookYawDelta;
    m_pitch -= m_currentIntent.lookPitchDelta;  // マウスを上に動かしたら見上げる向きにしたいので符号反転

    // 上下角度が真上・真下を向きすぎないように制限
    if (m_pitch < m_pitchMin) m_pitch = m_pitchMin;
    if (m_pitch > m_pitchMax) m_pitch = m_pitchMax;

    Vector3 move(m_currentIntent.moveAxis.x, 0.0f, m_currentIntent.moveAxis.y);  // 今フレームの移動方向

    if (move.LengthSquared() > 0.0f)
    {
        move.Normalize();  // 斜め移動で速度が上がらないよう正規化
    }

    // 移動入力をカメラのyaw分だけ回転させ、カメラ基準の移動方向にする
    Matrix4x4 yawRotation = Matrix4x4::CreateFromYawPitchRoll(m_yaw, 0.0f, 0.0f);
    move = Vector3::TransformNormal(move, yawRotation);

    Vector3 aimForward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), yawRotation);
    TurnBody(move, aimForward, deltaSeconds);     // 体の向き(ガード・突進・進行方向・視点)
    UpdateTackle(aimForward, move, deltaSeconds); // 突進(出した瞬間の視点の向きへまっすぐ。突進中は移動の入力を使わない)
    // 吹っ飛び: 吹っ飛ばされた勢いで流され、浮いていれば落ちてくる(壁に当たったら、GameSceneの押し返しで跳ね返る)
    UpdateFlight(deltaSeconds);
    UpdateDash(move, deltaSeconds);               // ダッシュ(残量・クールダウン)
    ApplyMoveVelocity(move, deltaSeconds);        // 歩き・ダッシュの速さで位置を進める(加速と減速)

    // 発射クールダウンを経過時間分だけ減らす(0未満にはしない)
    if (m_fireCooldownRemaining > 0.0f)
    {
        m_fireCooldownRemaining -= deltaSeconds;
        if (m_fireCooldownRemaining < 0.0f) m_fireCooldownRemaining = 0.0f;
    }

    const bool weaponReady = UpdateWeaponSwitch(deltaSeconds);  // 持ち替え。持ち替えが終わっていて、今の武器を使えるか
    UpdateShotMode();                           // 撃つ向き(まっすぐ⇔山なり)
    UpdateCharge(weaponReady, deltaSeconds);    // 溜め撃ちの溜め
    UpdateReload(weaponReady, deltaSeconds);    // リロード
    UpdateGuard(weaponReady, deltaSeconds);     // ガード・パリィ・盾の壊れと復帰
}

// 落とし穴・場外に落ちている間は入力を受け付けず、下へ落ちていきながら復活までの時間を数える。
// 時間が来たら復活する(スポーン地点へ置き直すのはGameScene)
void Player::UpdateWhileDown(float deltaSeconds)
{
    // ガードは解除しておく(落ちた瞬間の状態のままガードが残らないように)
    m_isGuarding = false;
    m_reloadRemaining = 0.0f;
    m_parryWindowRemaining = 0.0f;
    m_parryCooldownRemaining = 0.0f;  // 復活した時はすぐパリィを出せるようにする
    m_tackleRemaining = 0.0f;         // 突進も、落ちた時点で終わり
    m_moveVelocity = Vector3(0.0f, 0.0f, 0.0f);  // 戻ってきた時に、落ちる前の勢いで滑り出さないように
    // 落ちている間は、穴の中へ沈んでいく(地面の下へ消える)。
    // アニメのように、穴の上で一瞬止まってから落ちる(アイリスアウトの小さな丸の中に、落ちる前のキャラが映るように)
    if (m_fallingInHole)
    {
        m_fallTime += deltaSeconds;
        if (m_hasFallCenter)
        {
            // 穴の真ん中へ寄せる(穴のふち近くで落ちても、くぼみの壁にめり込まずに真ん中を落ちていく。0.5秒で大体寄る)
            const float k = std::min(1.0f, deltaSeconds * 6.0f);  // このフレームで寄せる割合
            m_srt.pos.x += (m_fallCenter.x - m_srt.pos.x) * k;
            m_srt.pos.z += (m_fallCenter.z - m_srt.pos.z) * k;
        }
        if (m_fallTime > kFallHangTime)
        {
            // 落ち始めはゆっくり、だんだん速く(重力で落ちるように。同じ速さで沈むと、エレベーターのように見える)
            const float fallSpeed = 2.0f + 30.0f * (m_fallTime - kFallHangTime);  // 今の落ちる速さ(m/秒)
            m_srt.pos.y -= fallSpeed * deltaSeconds;
            if (!m_hasFallCenter) m_srt.pos += m_flyVelocity * 0.1f * deltaSeconds;  // 柵の外へ落ちた時だけ、吹っ飛んできた勢いを少し残す
        }
    }
    m_respawnTimer -= deltaSeconds;
    if (m_respawnTimer <= 0.0f)
    {
        m_isAlive = true;
        m_knockPct = 0.0f;             // 戻ってきたら、ふっとび%は0から
        m_fallingInHole = false;
        m_flyVelocity = Vector3(0.0f, 0.0f, 0.0f);
        m_flyVerticalSpeed = 0.0f;
        m_dizzyRemaining = 0.0f;
        m_lastKnockBy = -1;
        m_srt.pos.y = 0.0f;            // 戻る場所(自分の陣営のスポーン地点)へは、GameSceneが置き直す
        ResetLoadout();                // 弾・ダッシュ・突進・盾を満タンに(落ちた瞬間にもしているが、念のため戻った時にも)
        m_weapon = SpecialtyWeapon(m_team);  // 復活したら、陣営の得意な武器を持った状態に戻す
        m_switchRemaining = 0.0f;
    }
}

// 体の向き: 目指す向きを決め、一定の速さで回す
void Player::TurnBody(const Vector3& move, const Vector3& aimForward, float deltaSeconds)
{
    // 本体が目指す向きを求める。
    // - ガード中: 常に視点(カメラ)の方向。盾のガードが防げる範囲は体の向きで決まるので、見ている方向と必ず一致させる
    // - 三人称(BodyFacing::Camera): 常に視点の方向
    // - 三人称(BodyFacing::MoveThenCamera): 移動中は進行方向、止まったら視点の方向
    // - 三人称(BodyFacing::MoveOnly、既定): 移動中は進行方向、止まったら向きを変えない(視点方向を相手に悟られにくい)
    // Botは止まっている時は常に視点(狙い)方向を向く(持ち場で見張る・遮蔽物から覗く向きを体でも見せるため)
    const float cameraFacingYaw = atan2f(-aimForward.x, -aimForward.z);
    const bool moving = move.LengthSquared() > 0.0001f;

    bool hasTargetYaw = false;
    float targetYaw = m_srt.rot.y;

    // 狙っている間は体を視点の方へ向ける。ガード中・撃つボタンを押している間・撃った直後は視点の方を向く
    // (盾の守れる向きと弾の出る向きを、画面の照準に揃える)
    if (m_faceAimTimer > 0.0f) m_faceAimTimer -= deltaSeconds;
    const bool faceAim = m_isGuarding || m_faceAimTimer > 0.0f || IsTackling()
        || (m_currentIntent.fireDown && m_team != PlayerTeam::Neutral);

    if (IsTackling())
    {
        // 突進中は、突進している向きを向く(狙いアシストで視点と違う向きへ出ることがあるため。盾で守れる向きも突進の向きになる)
        targetYaw = atan2f(-m_tackleDir.x, -m_tackleDir.z);
        hasTargetYaw = true;
    }
    else if (faceAim || m_bodyFacing == BodyFacing::Camera)
    {
        targetYaw = cameraFacingYaw;
        hasTargetYaw = true;
    }
    else if (moving)
    {
        targetYaw = atan2f(-move.x, -move.z);  // 進行方向ベクトルから水平の向きを求める
        hasTargetYaw = true;
    }
    else if (m_bodyFacing == BodyFacing::MoveThenCamera || m_controller->IsBotControlled())
    {
        targetYaw = cameraFacingYaw;
        hasTargetYaw = true;
    }

    if (hasTargetYaw)
    {
        // 目標の向きへ一定速度で滑らかに回頭させる(急な切り替えでカクつかないように)
        float yawDiff = targetYaw - m_srt.rot.y;
        while (yawDiff > PI) yawDiff -= PI * 2.0f;
        while (yawDiff < -PI) yawDiff += PI * 2.0f;

        float maxYawStep = kBodyTurnSpeed * deltaSeconds;
        if (yawDiff > maxYawStep) yawDiff = maxYawStep;
        if (yawDiff < -maxYawStep) yawDiff = -maxYawStep;

        m_srt.rot.y += yawDiff;
    }
}

// 突進: 押した瞬間に出し、出ている間は突進の向きへ進む(move は突進中は0にする)
void Player::UpdateTackle(const Vector3& aimForward, Vector3& move, float deltaSeconds)
{
    // 突進(盾の陣営の得意技)。盾を持っている時に突進のボタンを押した瞬間、視点の向きへ一気に進む。
    // 盾を構えたまま突っ込む(突進中は自動でガードする)。ダッシュの残量を少し使い、しばらくは次の突進を出せない
    if (m_tackleCooldownRemaining > 0.0f)
    {
        m_tackleCooldownRemaining = std::max(0.0f, m_tackleCooldownRemaining - deltaSeconds);
    }
    // 突進のボタン(キーボードは右クリック、パッドはLT。ダッシュ(Shift/RB)とは別)を押した瞬間に出す
    const bool tacklePressed = m_currentIntent.tackleDown && !m_prevTackleDown;
    m_prevTackleDown = m_currentIntent.tackleDown;
    if (tacklePressed && CanTackle() && m_weapon == Weapon::Shield && m_switchRemaining <= 0.0f && !m_shieldBroken
        && m_tackleCooldownRemaining <= 0.0f && m_dashCooldownRemaining <= 0.0f && m_dashDurationRemaining >= BalanceConfig::tackleDashCost)
    {
        m_tackleRemaining = BalanceConfig::tackleDuration;
        m_tackleCooldownRemaining = BalanceConfig::tackleCooldown;
        m_dashDurationRemaining -= BalanceConfig::tackleDashCost;
        m_tackleDir = Vector3(aimForward.x, 0.0f, aimForward.z);  // 突進は出した瞬間の視点の向きへまっすぐ(途中で曲がれない)
        if (m_tackleDir.LengthSquared() > 0.0001f) m_tackleDir.Normalize();
        m_isGuarding = true;
    }
    if (IsTackling())
    {
        const float step = std::min(deltaSeconds, m_tackleRemaining);  // 最後のフレームで進みすぎないように
        m_tackleRemaining -= deltaSeconds;
        if (m_tackleRemaining < 0.0f) m_tackleRemaining = 0.0f;
        m_srt.pos += m_tackleDir * (BalanceConfig::tackleDistance / std::max(0.01f, BalanceConfig::tackleDuration)) * step;
        m_isDashing = true;  // 見た目(アニメーション)は走っている扱い
        move = Vector3(0.0f, 0.0f, 0.0f);  // 突進中は移動の入力を使わない
    }
}

// ダッシュ: 残量を使って速く走り、使い切ったらクールダウン
void Player::UpdateDash(const Vector3& move, float deltaSeconds)
{
    // ダッシュ処理。ダッシュのボタン(Shift・RB)を押していて、かつ実際に移動している時だけ発動する
    // (その場でボタンだけ押してもダッシュにならない)。残量(m_dashDurationRemaining)を使い切ると
    // 自動でクールダウンに入り、クールダウン明けまでは残量0のまま再発動できない。
    // ガード中はずっしり構えている見た目にするため、ダッシュできない
    bool wantsDash = m_currentIntent.dashDown && move.LengthSquared() > 0.0001f && !m_isGuarding;

    if (IsTackling())
    {
        // 突進中は、ダッシュの残量を減らしも戻しもしない(突進の分は出した瞬間にまとめて使った)
    }
    else if (m_dashCooldownRemaining > 0.0f)
    {
        m_dashCooldownRemaining -= deltaSeconds;
        if (m_dashCooldownRemaining < 0.0f) m_dashCooldownRemaining = 0.0f;
        m_isDashing = false;  // クールダウン中は発動できない
    }
    else if (wantsDash && m_dashDurationRemaining > 0.0f)
    {
        m_isDashing = true;
        if (!m_dashFree) m_dashDurationRemaining -= BalanceConfig::dashDrainRate * deltaSeconds;  // 走っている間に残量を使う速さ(dashDrainRate倍)。スニーカーの間は減らない
        if (m_dashDurationRemaining <= 0.0f)
        {
            // 使い切った瞬間、そのままクールダウンへ移行する
            m_dashDurationRemaining = 0.0f;
            m_dashCooldownRemaining = BalanceConfig::dashCooldown;
        }
    }
    else
    {
        m_isDashing = false;
        // ダッシュしていない間は、上限まで時間をかけて回復する(使ったらすぐ全回復、ではなくする)
        if (m_dashDurationRemaining < BalanceConfig::dashMaxDuration)
        {
            m_dashDurationRemaining += BalanceConfig::dashRecoverRate * deltaSeconds;
            if (m_dashDurationRemaining > BalanceConfig::dashMaxDuration) m_dashDurationRemaining = BalanceConfig::dashMaxDuration;
        }
    }
}

// 歩き・ダッシュの速さで位置を進める
void Player::ApplyMoveVelocity(const Vector3& move, float deltaSeconds)
{
    float currentSpeed = (m_isDashing ? (BalanceConfig::moveSpeed * BalanceConfig::dashSpeedMultiplier) : BalanceConfig::moveSpeed) * m_speedMul;  // (スニーカーの間は速い)
    if (m_isGuarding)
    {
        currentSpeed *= BalanceConfig::aimMoveSpeedMultiplier;  // ガード中は移動を遅くし、ずっしり構えているように見せる
    }
    // 加速と減速。押した瞬間に最高速・離した瞬間にピタッと止まると「ただ動いているだけ」に見えるので、
    // 目指す速度へ短い時間でなめらかに近づける。動き出しは約0.1秒、止まるのは約0.08秒で9割に届く(もっさりしない短さ)
    {
        const Vector3 targetVelocity = move * currentSpeed;  // 今の入力で目指す速度
        const bool speedingUp = targetVelocity.LengthSquared() >= m_moveVelocity.LengthSquared();
        const float tau = speedingUp ? kMoveAccelTau : kMoveDecelTau;  // 近づく速さの目安(秒)
        const float follow = 1.0f - std::exp(-deltaSeconds / tau);     // このフレームで差をどれだけ詰めるか
        m_moveVelocity += (targetVelocity - m_moveVelocity) * follow;
        if (IsTackling() || IsFlying()) m_moveVelocity = Vector3(0.0f, 0.0f, 0.0f);  // 突進中・吹っ飛んでいる間は入力の速度を持ち越さない
    }
    m_srt.pos += m_moveVelocity * deltaSeconds;  // 速度と経過時間から位置を更新
}

// 武器の持ち替え。持ち替えが終わっていて、今の武器を使えるかを返す
bool Player::UpdateWeaponSwitch(float deltaSeconds)
{
    // 持ち替えボタンを押した瞬間にもう一方へ、1・2キーなら選んだ方へ持ち替える。
    // 観戦は武器を持たない
    const bool switchDown = m_currentIntent.switchWeaponDown;
    const bool switchPressed = switchDown && !m_prevSwitchDown;
    m_prevSwitchDown = switchDown;
    if (m_switchRemaining > 0.0f)
    {
        m_switchRemaining = std::max(0.0f, m_switchRemaining - deltaSeconds);
    }
    if (m_team != PlayerTeam::Neutral)
    {
        if (m_currentIntent.selectWeapon >= 0 && static_cast<Weapon>(m_currentIntent.selectWeapon) != m_weapon)
        {
            SwitchWeapon(static_cast<Weapon>(m_currentIntent.selectWeapon));
        }
        else if (switchPressed)
        {
            SwitchWeapon(m_weapon == Weapon::Gun ? Weapon::Shield : Weapon::Gun);
        }
    }
    return (m_switchRemaining <= 0.0f);  // 持ち替えが終わっていて、今の武器を使えるか
}

// 撃つ向きの切り替え
void Player::UpdateShotMode()
{
    // 撃つ向き(まっすぐ⇔山なり)の切り替え。銃の陣営だけが使え、盾の陣営はいつもまっすぐ
    const bool shotModeDown = m_currentIntent.shotModeDown;
    if (shotModeDown && !m_prevShotModeDown && CanUseGunSkills())
    {
        m_arcMode = !m_arcMode;
        m_chargeHold = 0.0f;  // 山なりの間は溜められないので、溜めていた分は捨てる
    }
    m_prevShotModeDown = shotModeDown;
    if (!CanUseGunSkills())
    {
        m_arcMode = false;
    }
}

// 溜め撃ちの溜め
void Player::UpdateCharge(bool weaponReady, float deltaSeconds)
{
    // 溜め撃ちの溜め。銃の陣営が銃を持ち、まっすぐ撃つ向きで、撃つボタンを押し続けている間だけ溜まる。
    // リロード中・銃を持っていない時は溜まらない。離した瞬間に、溜まり具合を見てTryFire()が普通の弾か溜め撃ちかを決める
    const bool canCharge = CanUseGunSkills() && m_weapon == Weapon::Gun && weaponReady && !m_arcMode && !IsReloading();
    if (m_currentIntent.fireDown && canCharge)
    {
        m_chargeHold += deltaSeconds;
    }
    else if (!canCharge)
    {
        m_chargeHold = 0.0f;  // 溜められなくなった(リロードが始まった・持ち替えた等)時は捨てる
    }
    // 離した時は、TryFire()が溜まり具合を見て撃つので、ここでは残しておく
}

// リロード
void Player::UpdateReload(bool weaponReady, float deltaSeconds)
{
    // リロード(銃を持っている時だけ)。Rキーを押した瞬間、弾倉が満タンでなければリロードを始める(弾切れ時はTryFire側で自動で始める)。
    // リロード中は撃てない。ダッシュしても中断しない。盾へ持ち替えると途中でやめる(残弾はそのまま)
    const bool reloadKeyDown = m_currentIntent.reloadDown;
    const bool reloadPressed = reloadKeyDown && !m_prevReloadDown;
    m_prevReloadDown = reloadKeyDown;
    m_ammo = std::min(m_ammo, BalanceConfig::magazineSize);  // F1で弾倉を小さくした時に残弾がはみ出さないように
    if (m_weapon == Weapon::Gun && weaponReady)
    {
        if (m_ammo <= 0 && m_reloadRemaining <= 0.0f)
        {
            m_reloadRemaining = BalanceConfig::reloadTime;  // 弾切れのまま盾へ持ち替えて戻ってきた時も、自動でリロードを始める
        }
        if (m_reloadRemaining > 0.0f)
        {
            m_reloadRemaining -= deltaSeconds;
            if (m_reloadRemaining <= 0.0f)
            {
                m_reloadRemaining = 0.0f;
                m_ammo = BalanceConfig::magazineSize;
            }
        }
        else if (reloadPressed && m_ammo < BalanceConfig::magazineSize)
        {
            m_reloadRemaining = BalanceConfig::reloadTime;
        }
    }
}

// ガード・パリィ・盾の壊れと復帰
void Player::UpdateGuard(bool weaponReady, float deltaSeconds)
{
    // ガード(左クリック・RT)は押した瞬間を検出して出し、押している間だけ続ける
    const bool guardClickDown = m_currentIntent.fireDown;
    const bool guardClicked = guardClickDown && !m_prevGuardClickDown;
    m_prevGuardClickDown = guardClickDown;

    // パリィを空振りした後の待ち時間を進める
    if (m_parryCooldownRemaining > 0.0f)
    {
        m_parryCooldownRemaining = std::max(0.0f, m_parryCooldownRemaining - deltaSeconds);
    }

    // ガード状態の更新(陣営ではなく、盾を持っている時だけ)。
    // 盾が壊れた後の復帰は、銃に持ち替えていても時間で進む
    if (m_team != PlayerTeam::Neutral)
    {
        if (m_guardCooldownRemaining > 0.0f)
        {
            m_guardCooldownRemaining -= deltaSeconds;
        }

        if (m_shieldBroken)
        {
            // 破壊中はガード自体が無効。時間経過で全回復して復帰する
            m_isGuarding = false;
            EndParryWindow();

            m_shieldBrokenTimer -= deltaSeconds;
            if (m_shieldBrokenTimer <= 0.0f)
            {
                m_shieldBroken = false;
                m_shieldDurability = BalanceConfig::shieldMaxDurability;
            }
        }
        else if (m_weapon != Weapon::Shield || !weaponReady)
        {
            // 銃を持っている間・持ち替えの途中は守れない
            m_isGuarding = false;
            EndParryWindow();
        }
        else
        {
            // パリィの受付の残り時間を進め、終わったら空振りかどうかを決める
            if (m_parryWindowRemaining > 0.0f)
            {
                m_parryWindowRemaining -= deltaSeconds;
                if (m_parryWindowRemaining <= 0.0f)
                {
                    EndParryWindow();
                }
            }

            // ガード(ブロック)は、ボタンを押している間だけ続く(押すと体が視点の方を向き、カメラも盾越しの一人称になる)
            if (m_isGuarding && !guardClickDown && !IsTackling())  // 突進中は盾を構えたまま
            {
                m_isGuarding = false;
                EndParryWindow();  // ガードを解いたら受付も終わる
            }

            // 左クリックを押した瞬間にガードを出す。guardCooldown(既定は0=無し)を設定すると、出してから次に出せるまでの間隔を空けられる
            if (!m_isGuarding && guardClicked && m_guardCooldownRemaining <= 0.0f)
            {
                m_isGuarding = true;
                m_guardCooldownRemaining = BalanceConfig::guardCooldown;

                // パリィは「ガードを出した瞬間」に出る。出してからparryWindow秒がパリィの受付で、弾が来る直前にガードを出せばパリィ。
                // 受付の間に何も返せなかった(空振り)時はparryWhiffCooldown秒パリィが出ない(ガードはできる)ので、ガードの連打ではパリィし続けられない。
                // パリィは盾の陣営の得意技(銃の陣営の盾はガードだけ)
                if (CanParry() && m_parryCooldownRemaining <= 0.0f)
                {
                    m_parryWindowRemaining = BalanceConfig::parryWindow;
                    m_parryWindowOpen = true;
                    m_parryLandedInWindow = false;
                }
            }
        }
    }
}

// パリィの受付を閉じる(受付の時間切れ・ガードを解いた・盾が壊れた・持ち替えた・吹っ飛んだ時)
void Player::EndParryWindow()
{
    // 受付が開いていて、その間に1発も返せなかったら空振り。しばらくパリィが出ない
    if (m_parryWindowOpen && !m_parryLandedInWindow)
    {
        m_parryCooldownRemaining = BalanceConfig::parryWhiffCooldown;
    }
    m_parryWindowOpen = false;
    m_parryWindowRemaining = 0.0f;
}

float Player::GetParryCharge() const
{
    // HUDの盾アイコン・Botの判断で「今パリィを出せるか」(1で出せる)として使う。空振りの待ち時間の戻り具合
    if (!CanParry() || m_shieldBroken) return 0.0f;
    if (m_parryCooldownRemaining <= 0.0f || BalanceConfig::parryWhiffCooldown <= 0.0f) return 1.0f;
    return 1.0f - m_parryCooldownRemaining / BalanceConfig::parryWhiffCooldown;
}

// ブロックで盾の耐久値を減らし、0になったら盾を壊す(shieldBrokenDuration秒たつと直る)
void Player::ApplyShieldDamage(float amount)
{
    m_shieldDurability -= amount;
    if (m_shieldDurability <= 0.0f)
    {
        m_shieldDurability = 0.0f;
        m_shieldBroken = true;
        m_shieldBrokenTimer = BalanceConfig::shieldBrokenDuration;
    }
}

// パリィが決まった合図が届いた時のご褒美(Player.h を見る)
void Player::OnParrySuccess()
{
    if (!m_isAlive)
    {
        return;
    }
    OnParryLanded();
    // ご褒美: ふっとび%が減る(parryRewardHealは100%に対する割合。今の値は0なので減らない)
    m_knockPct = std::max(0.0f, m_knockPct - 100.0f * BalanceConfig::parryRewardHeal);
    if (!m_shieldBroken)
    {
        m_shieldDurability = std::min(BalanceConfig::shieldMaxDurability,
            m_shieldDurability + BalanceConfig::shieldMaxDurability * BalanceConfig::parryRewardShield);
    }
}

// パリィが決まった事を先に反映する(自分の画面で決まったのが見えた時と、合図が届いた時)
void Player::OnParryLanded()
{
    if (!m_isAlive || m_shieldBroken)
    {
        return;
    }
    // パリィで弾を返せた: 空振りではないので、待たずに次のパリィも出せる
    // (返した知らせが受付の終わった後に届いた時も、付いてしまった待ち時間を消す)
    m_parryLandedInWindow = true;
    m_parryCooldownRemaining = 0.0f;
}

// 吹っ飛ばされる。%を増やし、吹っ飛ぶ勢いを付ける(式と引数は Player.h を見る)。吹っ飛ぶ距離(m)を返す
float Player::ApplyKnock(const Vector3& dir, float addPct, float baseDist, int byId, int cause, bool scaleByPct)
{
    if (!m_isAlive)
    {
        return 0.0f;  // 落とし穴に落ちている間は吹っ飛ばない
    }
    Vector3 d(dir.x, 0.0f, dir.z);  // 吹っ飛ぶのは水平の向き(上へは、距離に合わせて少しだけ浮かせる)
    if (d.LengthSquared() < 0.0001f)
    {
        return 0.0f;
    }
    d.Normalize();

    // %を増やしてから、今の%で吹っ飛ぶ距離を決める(増えた直後の%で飛ぶので、同じ一発でも溜まっているほど遠くへ飛ぶ)
    m_knockPct = std::min(BalanceConfig::knockMaxPct, m_knockPct + std::max(0.0f, addPct));
    const float pctMul = scaleByPct ? (1.0f + m_knockPct / std::max(1.0f, BalanceConfig::knockPctScale)) : 1.0f;  // %が多いほど遠くへ(ガードの上から押された時は%に関係なく同じ)
    const float dist = std::max(0.0f, baseDist) * pctMul * BalanceConfig::knockScale;
    // 速さの落ち方(1秒あたりknockDrag)で、ちょうどこの距離で止まる速さにする(宙でも地面でも同じ落ち方なので、浮いていても距離は変わらない)
    const float speed = dist * BalanceConfig::knockDrag;
    m_flyVelocity += d * speed;
    // 強く飛ぶほど、ふわっと浮く。浮きすぎると落とし穴の上を飛び越えてばかりになるので、低めに飛ばして地面を滑る時間を残す
    m_flyVerticalSpeed = std::max(m_flyVerticalSpeed, std::min(5.0f, dist * 0.35f));
    m_dizzyRemaining = std::max(m_dizzyRemaining, std::min(1.4f, 0.2f + m_knockPct / 200.0f));
    if (addPct > 0.0f)
    {
        // %を増やした人を、落ちた時の手柄の持ち主として覚えておく(味方に押されただけ等、%が増えない時は覚え直さない)
        m_lastKnockBy = byId;
        m_lastKnockCause = cause;
        m_sinceLastKnock = 0.0f;
    }
    if (IsFlying())
    {
        // 吹っ飛び始めたら、守り・突進・溜めは解く(ばね床で跳ねている途中なら、着地の爆発も無しにする)
        m_springJump = false;
        m_isGuarding = false;
        EndParryWindow();
        m_tackleRemaining = 0.0f;
        m_chargeHold = 0.0f;
    }
    return dist;
}

// 吹っ飛んでいる間の動き(update() から毎フレーム): 浮いていたら落ち、水平の勢いでだんだん止まりながら流される
void Player::UpdateFlight(float deltaSeconds)
{
    m_dizzyRemaining = std::max(0.0f, m_dizzyRemaining - deltaSeconds);
    m_sinceLastKnock += deltaSeconds;

    // 高さ: 浮いていたら重力で落ち、勢いよく落ちたら少しはねる
    if (m_srt.pos.y > 0.0f || m_flyVerticalSpeed > 0.0f)
    {
        m_flyVerticalSpeed -= BalanceConfig::knockGravity * deltaSeconds;
        m_srt.pos.y += m_flyVerticalSpeed * deltaSeconds;
        if (m_srt.pos.y <= 0.0f)
        {
            const float landing = -m_flyVerticalSpeed;  // 地面に着いた時の落ちる速さ
            m_srt.pos.y = 0.0f;
            m_flyVerticalSpeed = (landing > 6.0f && !m_springJump) ? landing * 0.3f : 0.0f;  // ばね床の着地ははねない(着地の爆発を出す)
            if (m_springJump)
            {
                m_springJump = false;
                m_springLanded = true;
            }
        }
    }

    // 水平: 流されながら、だんだん止まっていく(宙でも地面でも同じ落ち方。宙だけ弱くすると、決めた距離の倍近く飛んでしまう)
    if (m_flyVelocity.LengthSquared() > 0.0f)
    {
        m_srt.pos += m_flyVelocity * deltaSeconds;
        m_flyVelocity *= std::exp(-BalanceConfig::knockDrag * deltaSeconds);
        if (m_srt.pos.y <= 0.0f && m_flyVelocity.Length() < 0.3f)
        {
            m_flyVelocity = Vector3(0.0f, 0.0f, 0.0f);
        }
    }
}

// 壁に当たった時に GameScene が呼ぶ。吹っ飛んでいたら跳ね返り、壁に向かっていた速さ(m/秒)を返す
float Player::BounceOffWall(const Vector3& normal)
{
    Vector3 n(normal.x, 0.0f, normal.z);
    if (n.LengthSquared() < 0.0001f) return 0.0f;
    n.Normalize();
    const float into = -m_flyVelocity.Dot(n);  // 壁に向かっている速さ
    if (into <= 0.0f) return 0.0f;
    m_flyVelocity += n * (into * 1.45f);       // 跳ね返る(勢いは半分弱に。強く跳ね返すと、壁の間を行き来して落とし穴まで届かなかった)
    return into;
}

// 弾・ダッシュ(スタミナ)・突進・盾・パリィを満タン/使える状態に戻す(落ちた時と復活した時)。
// 落ちる前のダッシュの残量や突進の待ち時間を、復活の後へ持ち越さないように全部戻す
void Player::ResetLoadout()
{
    m_ammo = BalanceConfig::magazineSize;                // 弾倉を満タン
    m_reloadRemaining = 0.0f;                            // リロードの途中なら取り消す
    m_fireCooldownRemaining = 0.0f;                      // 次の発射の待ち
    m_hasPendingShot = false;                            // 撃とうとしていた1発
    m_chargeHold = 0.0f;                                 // 溜め撃ちの溜め
    m_isDashing = false;
    m_dashDurationRemaining = BalanceConfig::dashMaxDuration;  // ダッシュの残量(スタミナ)を満タン
    m_dashCooldownRemaining = 0.0f;                      // 使い切った後の待ち
    m_tackleRemaining = 0.0f;                            // 突進の途中なら終わり
    m_tackleCooldownRemaining = 0.0f;                    // 次の突進の待ち
    m_guardCooldownRemaining = 0.0f;                     // 次のガードの待ち
    m_shieldDurability = BalanceConfig::shieldMaxDurability;  // 盾の耐久値を満タン
    m_shieldBroken = false;
    m_shieldBrokenTimer = 0.0f;
    m_parryWindowRemaining = 0.0f;                       // パリィの受付・空振りの待ち
    m_parryCooldownRemaining = 0.0f;
    m_parryWindowOpen = false;
    m_parryLandedInWindow = false;
    m_faceAimTimer = 0.0f;
}

// 落とし穴・場外に落ちる(Player.h を見る)
void Player::FallIntoHole(const Vector3* holeCenter)
{
    if (!m_isAlive) return;
    m_isAlive = false;
    m_fallingInHole = true;
    m_fallTime = 0.0f;
    m_hasFallCenter = (holeCenter != nullptr);
    if (holeCenter) m_fallCenter = *holeCenter;
    m_respawnTimer = BalanceConfig::ringOutRespawnDelay;
    ResetLoadout();  // 落ちた瞬間に、弾・ダッシュなどを満タンに戻す(待っている間のHUDも満タンで出る)
    m_springJump = false;    // ばね床で跳ねている途中でも、落ちたら着地の爆発は無し
    m_springLanded = false;
    m_isGuarding = false;
    m_flyVerticalSpeed = 0.0f;
}
// 描くのはGameSceneなので、ここでは何もしない
void Player::draw(uint64_t /*delta*/)
{}

void Player::dispose()
{}

bool Player::TryFire()
{
    // 落ちている間は撃てない(update()が早めに戻ってm_currentIntentが古いまま残っているため、ここで弾く)
    if (!m_isAlive)
    {
        return false;
    }

    // 発射ボタンの押した瞬間だけを検出する(コントローラーから受け取るのは押下の継続値のため、ここで前フレームと比較する)
    bool fireDown = m_currentIntent.fireDown;
    bool triggered = fireDown && !m_prevFireDown;
    const bool released = !fireDown && m_prevFireDown;  // 離した瞬間(溜め撃ちを放つ合図)
    m_prevFireDown = fireDown;

    // 銃を持っていない時・持ち替えの途中・観戦は撃てない(陣営ではなく持っている武器で決める)
    if (m_team == PlayerTeam::Neutral || m_weapon != Weapon::Gun || m_switchRemaining > 0.0f)
    {
        m_chargeHold = 0.0f;
        m_hasPendingShot = false;
        return false;
    }

    // 撃ち方:
    // - 銃の陣営がまっすぐ撃つ時: 離した瞬間に撃つ。短く押して離せば普通の弾、溜めきってから離せば溜め撃ち
    //   (押した瞬間に撃つと、溜め撃ちの前に必ず溜めていない1発が出てしまう)
    // - それ以外(山なり・盾の陣営の銃): 押した瞬間に撃つ(溜めがないので、待たせない)
    // 離した時がまだ連射の間隔の途中なら、間隔が空いた時に撃つ(素早く押し直した1発が消えないように)
    const bool releaseToFire = CanUseGunSkills() && !m_arcMode;
    if (releaseToFire)
    {
        if (released)
        {
            m_pendingShotKind = (GetChargeRatio() >= 1.0f && m_ammo >= BalanceConfig::chargeAmmoCost) ? ShotKind::Charged : ShotKind::Normal;
            m_hasPendingShot = true;
            m_chargeHold = 0.0f;
        }
    }
    else
    {
        m_chargeHold = 0.0f;
        if (triggered)
        {
            m_pendingShotKind = m_arcMode ? ShotKind::Arc : ShotKind::Normal;  // 撃つ向きが山なりなら、山なりの弾
            m_hasPendingShot = true;
        }
    }

    // 撃つと決めた1発を、連射の間隔が空いていれば撃つ。リロード中・弾切れは撃てない(その1発は捨てる)
    if (!m_hasPendingShot || m_fireCooldownRemaining > 0.0f)
    {
        return false;
    }
    m_hasPendingShot = false;
    if (IsReloading() || m_ammo <= 0)
    {
        return false;
    }
    const bool charged = (m_pendingShotKind == ShotKind::Charged) && (m_ammo >= BalanceConfig::chargeAmmoCost);
    m_lastShotKind = charged ? ShotKind::Charged : (m_pendingShotKind == ShotKind::Arc ? ShotKind::Arc : ShotKind::Normal);
    m_fireCooldownRemaining = BalanceConfig::fireCooldown;  // クールダウン開始
    m_ammo -= charged ? BalanceConfig::chargeAmmoCost : 1;  // 溜め撃ちは弾をchargeAmmoCost発分(今は2発)使う
    m_faceAimTimer = 0.6f;  // 撃った後しばらくは、体を視点の方へ向けたままにする(撃った向きと体の向きが食い違わないように)
    if (m_ammo <= 0)
    {
        m_reloadRemaining = BalanceConfig::reloadTime;  // 撃ち切ったら自動でリロードを始める
    }
    return true;
}

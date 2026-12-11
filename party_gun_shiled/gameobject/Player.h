#pragma once
#include "gameobject.h"
#include "IPlayerController.h"
#include "../system/Network/GameSession.h"
#include "../../shared/BalanceConfig.h"
#include <algorithm>

// 自分が動かすキャラ1人分。入力の出どころ(IPlayerController: 人の操作かBot)から1フレーム分の入力をもらい、
// 動き・視点・武器・ガード・吹っ飛びの様子を進める。GameScene が1つだけ持つ(他の人は、通信で届いた状態から描く)
class Player : public gameobject
{
public:
    explicit Player(IScene* ownerscene) : gameobject(ownerscene) {}

    void init() override;
    void update(uint64_t delta) override;
    void draw(uint64_t delta) override;
    void dispose() override;

    // このキャラクターを動かすコントローラー(人間操作 or Bot)を設定する。所有権はGameScene側が持つ(借用ポインタ)
    void SetController(IPlayerController* controller) { m_controller = controller; }

    // このキャラクターの所属陣営。テストプレイでは自分の選択陣営と無関係に設定できるようにするため、
    // GameSession(グローバルな「自分の陣営」)ではなくPlayer自身が保持する
    PlayerTeam GetTeam() const { return m_team; }
    // 陣営を変えた時は、持つ武器もその陣営の得意な武器に戻す
    void SetTeam(PlayerTeam team) { m_team = team; m_weapon = SpecialtyWeapon(team); m_switchRemaining = 0.0f; }

    // 武器。両方の陣営が銃と盾を持ち、持ち替えて使う。
    // 陣営で変わるのは「得意技」(銃の陣営=溜め撃ち・山なり、盾の陣営=パリィ・突進)と勝ち方だけ
    enum class Weapon { Gun = 0, Shield = 1 };
    Weapon GetWeapon() const { return m_weapon; }
    bool   IsHoldingGun() const { return m_weapon == Weapon::Gun; }
    bool   IsHoldingShield() const { return m_weapon == Weapon::Shield; }
    // 持ち替えの途中か(BalanceConfig::weaponSwitchTime秒。この間は撃てず、守れない)
    bool   IsSwitchingWeapon() const { return m_switchRemaining > 0.0f; }
    // 持ち替えの進み具合(0=始まった直後、1=持ち替え済み)。HUDの武器スロット用
    float  GetSwitchProgress() const { return (BalanceConfig::weaponSwitchTime > 0.0f) ? 1.0f - m_switchRemaining / BalanceConfig::weaponSwitchTime : 1.0f; }
    // パリィは盾の陣営の得意技(銃の陣営の盾は、ガードだけ)
    bool   CanParry() const { return m_team == PlayerTeam::Shield; }
    // 溜め撃ちと撃つ向きの切り替えは銃の陣営の得意技(盾の陣営の銃は、まっすぐ普通に撃つだけ)
    bool   CanUseGunSkills() const { return m_team == PlayerTeam::Gun; }

    // 突進(盾の陣営の得意技)。盾を持っている時に、突進のボタン(右クリック・LT)を押した瞬間に出る
    bool   CanTackle() const { return m_team == PlayerTeam::Shield; }
    bool   IsTackling() const { return m_tackleRemaining > 0.0f; }
    Vector3 GetTackleDirection() const { return m_tackleDir; }  // 突進の向き(水平、正規化)
    // 突進の向きを変える(狙いアシスト: 前方の近い敵へ向けて出し、途中も少し追いかける。GameSceneが敵の位置を見て決める)
    void   SetTackleDirection(const Vector3& dir) { Vector3 d(dir.x, 0.0f, dir.z); if (d.LengthSquared() > 0.0001f) { d.Normalize(); m_tackleDir = d; } }
    // 狙いアシストで、遠めの敵まで届くよう突進で進む距離を伸ばす(速さは同じまま、長く進む。最大maxDistance m)
    void   ExtendTackleDistance(float totalDistance, float maxDistance)
    {
        const float speed = BalanceConfig::tackleDistance / std::max(0.01f, BalanceConfig::tackleDuration);  // 突進の速さ(m/秒)
        const float elapsed = BalanceConfig::tackleDuration - m_tackleRemaining;  // もう進んだ時間
        const float wantedTime = std::min(totalDistance, maxDistance) / speed;    // 敵まで届くのに要る時間
        m_tackleRemaining = std::max(m_tackleRemaining, wantedTime - elapsed);
    }
    // 次の突進を出せるまでの戻り具合(1で出せる)。HUDの札を暗くするのに使う
    float  GetTackleReadyRatio() const { return (BalanceConfig::tackleCooldown > 0.0f) ? 1.0f - m_tackleCooldownRemaining / BalanceConfig::tackleCooldown : 1.0f; }
    float  GetTackleCooldownRemaining() const { return m_tackleCooldownRemaining; }  // 次の突進を出せるまでの残り秒数
    // 突進を出せるか、出せない理由(HUDのゲージで見せる)。持っている武器は見ない(盾に持ち替えればすぐ出せるかを表す)
    enum class TackleState { Ready, Cooldown, Stamina, ShieldBroken };
    TackleState GetTackleState() const
    {
        if (m_shieldBroken) return TackleState::ShieldBroken;              // 盾が壊れている(直るまで出せない)
        if (m_tackleCooldownRemaining > 0.0f) return TackleState::Cooldown;  // 前の突進から時間が経っていない
        if (m_dashCooldownRemaining > 0.0f || m_dashDurationRemaining < BalanceConfig::tackleDashCost) return TackleState::Stamina;  // ダッシュの残りが足りない
        return TackleState::Ready;
    }
    // 突進が敵に当たった時に、突進を止める(ぶつかった所で止まる)
    void   EndTackle() { m_tackleRemaining = 0.0f; }
    // 吹っ飛んでいて自分で動けないか(IsFlying と同じ。突進を当てられた時も吹っ飛ばしなので、これに含まれる)

    // 弾の種類(発射の合図 GameEventPacket の shotKind と同じ番号。0=普通, 1=溜め撃ち, 2=曲射)
    enum class ShotKind { Normal = 0, Charged = 1, Arc = 2 };
    // 直前のTryFire()で撃った弾の種類(GameSceneが弾の速さ・大きさを決めるのに使う)
    ShotKind GetLastShotKind() const { return m_lastShotKind; }
    // 撃つ向きが山なりか(Eキー・パッドのLBで切り替える)
    bool   IsArcMode() const { return m_arcMode; }
    // 溜め撃ちを溜めているか(押してからchargeStartDelay秒を過ぎた)と、溜まり具合(0〜1、1で溜めきり)
    bool   IsCharging() const { return m_chargeHold > BalanceConfig::chargeStartDelay; }
    float  GetChargeRatio() const;
    // 陣営ごとの得意な武器(試合の始まりと復活の時に、この武器を持っている)
    static Weapon SpecialtyWeapon(PlayerTeam team) { return (team == PlayerTeam::Shield) ? Weapon::Shield : Weapon::Gun; }

    // 視点角度の取得（GameSceneのカメラ追従計算に使う）
    float GetYaw() const { return m_yaw; }
    float GetPitch() const { return m_pitch; }

    // 視点を指定の水平角度へ向け直し(上下は水平に戻す)、体の向きも視点方向へ揃える。
    // フェーズに入った時に使う(試合・練習はスポーン地点から見る向き、ロビーはカメラの方)
    void FaceView(float yaw);

    // 三人称の時の体の向きの決め方(ガード中・撃っている時・突進中は、どれを選んでも決まった向き)。F1の「カメラ」タブから切り替える
    enum class BodyFacing
    {
        Camera,          // 常にカメラの方向
        MoveThenCamera,  // 移動中は進行方向、止まったらカメラの方向
        MoveOnly,        // 移動中は進行方向、止まったら向きを変えない(既定)
    };
    void SetBodyFacing(BodyFacing facing) { m_bodyFacing = facing; }
    // スニーカー: 歩く・走る速さの倍率と、ダッシュの残量を減らさないか。GameSceneがアイテムに合わせて毎フレーム設定する
    void SetSpeedBoost(float mul, bool dashFree) { m_speedMul = mul; m_dashFree = dashFree; }

    // 上下の視点角度の範囲(ラジアン)。pitchはプラスで見下ろし(カメラが上へ回り込む)、マイナスで見上げ
    void SetPitchLimits(float minPitch, float maxPitch) { m_pitchMin = minPitch; m_pitchMax = maxPitch; }

    // 撃つかを決める(GameSceneが毎フレーム、update() の後に呼ぶ)。銃を持っていて、撃つと決めた1発があり、連射の間隔が空いていて、
    // リロード中でなく弾があればtrueを返す。その時は次の間隔を数え始め、弾を減らす(溜め撃ちは chargeAmmoCost 発)。
    // 撃った弾の種類は GetLastShotKind で分かる。弾が無くなったら自動でリロードを始める
    bool TryFire();

    // 弾数・リロード(銃を持っている時だけ)。弾倉はBalanceConfig::magazineSize発、予備弾は無限で、
    // Rキーか弾切れでBalanceConfig::reloadTime秒のリロードに入り、終わると満タンに戻る
    int   GetAmmo() const { return m_ammo; }
    bool  IsReloading() const { return m_reloadRemaining > 0.0f; }
    float GetReloadProgress() const { return (IsReloading() && BalanceConfig::reloadTime > 0.0f) ? 1.0f - m_reloadRemaining / BalanceConfig::reloadTime : 0.0f; }

    // ガード中か(GameSceneが状態の送信・当たり判定に使う)
    bool IsGuarding() const { return m_isGuarding; }
    // パリィ受付中か(このフレームで弾を受けたらパリィになる)。盾の陣営がガードを出した瞬間から、
    // BalanceConfig::parryWindow秒だけ受付が開く(空振りした後の待ち時間の間は開かない)
    bool IsParryWindow() const { return m_isGuarding && !m_shieldBroken && m_parryWindowRemaining > 0.0f; }
    // 今パリィを出せるか(0.0〜1.0、1.0で出せる)。空振りした後の待ち時間の戻り具合を返す
    // (HUDの盾アイコンの「PARRY OK」とBotの判断に使う。銃の陣営はパリィを使えないので常に0)
    float GetParryCharge() const;

    // 次のガードを出せるまでの残り割合(1.0=出した直後、0.0=出せる)。HUDの盾アイコン用
    float GetGuardCooldownRatio() const { return (BalanceConfig::guardCooldown > 0.0f && m_guardCooldownRemaining > 0.0f) ? m_guardCooldownRemaining / BalanceConfig::guardCooldown : 0.0f; }
    bool IsShieldBroken() const { return m_shieldBroken; }
    float GetShieldDurability() const { return m_shieldDurability; }
    // パリィ受付の残り割合(1.0=ガードを出した直後、0.0=受付終了)。受付中でなければ0。HUDのリング表示用
    float GetParryWindowRemainingRatio() const { return (IsParryWindow() && BalanceConfig::parryWindow > 0.0f) ? m_parryWindowRemaining / BalanceConfig::parryWindow : 0.0f; }
    // 盾破壊から復帰するまでの残り割合(1.0=壊れた直後、0.0=復帰)。破壊中でなければ0。HUDのリング表示用
    float GetShieldBrokenRemainingRatio() const { return m_shieldBroken ? m_shieldBrokenTimer / BalanceConfig::shieldBrokenDuration : 0.0f; }
    float GetShieldBrokenTimeRemaining() const { return m_shieldBroken ? m_shieldBrokenTimer : 0.0f; }

    // ダッシュ状態の取得(GameSceneがダッシュ用アニメーション選択に使う)。
    // 実際にダッシュしている(移動速度が上がっている)かどうかを返す。単にボタンを押しているかではない
    bool IsDashing() const { return m_isDashing; }
    // ダッシュ残量の割合(1.0=満タン、0.0=空でクールダウン中)
    float GetDashChargeRatio() const { return m_dashDurationRemaining / BalanceConfig::dashMaxDuration; }

    // ブロックで盾の耐久値を amount だけ減らす。0になったら盾が壊れる(弾を防いだと決まった時に GameScene が呼ぶ)
    void ApplyShieldDamage(float amount);

    // パリィが決まった時のご褒美(空振りの待ち時間を消す・盾の耐久値の回復・ふっとび%を減らす。量はBalanceConfig::parryReward*。
    // %を減らす parryRewardHeal は今は0)。パリィが決まった合図を受け取った、守った本人が呼ぶ
    void OnParrySuccess();
    // パリィが決まった事だけを先に反映する(空振りの待ち時間を付けない)。自分の画面でパリィが決まったのが見えた瞬間に呼ぶ。
    // 盾の耐久の回復などのご褒美は、合図が届いた時の OnParrySuccess を待つ
    void OnParryLanded();

    // 落ちていないか(落とし穴・場外に落ちて、復活を待っている間がfalse)。GameSceneが状態の送信・描くかどうかに使う
    bool IsAlive() const { return m_isAlive; }
    float GetRespawnTimeRemaining() const { return m_isAlive ? 0.0f : m_respawnTimer; }  // 復活までの残り秒。デバッグ表示・復活のカウントダウンのHUD用

    // --- 吹っ飛ばし。当たると「ふっとび%」がたまり、%が高いほど遠くへ吹っ飛ぶ。落とし穴・場外に落ちると、スポーン地点から戻る ---
    float GetKnockPct() const { return m_knockPct; }
    void  ReduceKnockPct(float amount) { m_knockPct = std::max(0.0f, m_knockPct - amount); }  // %を下げる(盾の陣営が拠点で立て直す時・ばんそうこうを拾った時)
    // 吹っ飛ばされる。addPctだけ%を増やし、dirの向き(水平)へ「baseDist × (1 + %/knockPctScale) × knockScale」m 吹っ飛ぶ。
    // byIdは吹っ飛ばした人(落ちた時の手柄に使う。-1は誰でもない)、causeは何で当てたか(KnockCause)。
    // scaleByPct=falseなら%で距離を伸ばさない(ガードの上から押された時)。吹っ飛ぶ距離(m)を返す
    float ApplyKnock(const Vector3& dir, float addPct, float baseDist, int byId, int cause, bool scaleByPct = true);
    // 吹っ飛んでいて操作できないか(速く流されている、または浮いている。ばね床で跳ねている間は、浮いていても操作できる)
    bool  IsFlying() const { return m_flyVelocity.Length() > BalanceConfig::knockControlSpeed || (m_srt.pos.y > 0.3f && !m_springJump); }
    // ばね床で跳ねる。上向きにvzの速さ(m/秒)で跳ね、着地したらConsumeSpringLandingがtrueを1回返す
    void  SpringLaunch(float vz) { m_flyVerticalSpeed = vz; m_springJump = true; m_springLanded = false; }
    bool  IsSpringJumping() const { return m_springJump; }
    bool  ConsumeSpringLanding() { const bool landed = m_springLanded; m_springLanded = false; return landed; }
    Vector3 GetFlyVelocity() const { return m_flyVelocity; }       // 吹っ飛んでいる速さ(m/秒、水平)
    void  ScaleFlyVelocity(float k) { m_flyVelocity *= k; }        // 巻き込みで相手にぶつかった時に、勢いを落とす
    void  AddFlyVelocity(const Vector3& v) { m_flyVelocity += Vector3(v.x, 0.0f, v.z); }  // 吹っ飛んでいる勢いに足す(落とし穴の吸い込み)
    // 壁に当たった(normalは壁から離れる向き)。吹っ飛んでいたら跳ね返る。壁に向かっていた速さ(m/秒)を返す(0なら当たっていない)
    float BounceOffWall(const Vector3& normal);
    // 外周の柵を越える(柵の外へ向かって速く吹っ飛んでいる時に GameScene が呼ぶ)。柵の上をくるっと越えるよう、上向きの勢いを足す
    void  HopOverFence() { m_flyVerticalSpeed = std::max(m_flyVerticalSpeed, 6.5f); }
    float GetDizzyRemaining() const { return m_dizzyRemaining; }  // 目を回している残り時間(秒)。頭の上の星に使う
    int   GetLastKnockBy() const { return m_lastKnockBy; }        // 最後に%を増やした人(-1は誰でもない)
    int   GetLastKnockCause() const { return m_lastKnockCause; }  // 最後に%を増やした当て方(KnockCause)
    float GetSinceLastKnock() const { return m_sinceLastKnock; }  // 最後に%を増やされてからの秒数
    // 落とし穴・場外に落ちる(BalanceConfig::ringOutRespawnDelay秒たつと復活し、%は0に戻る。スポーン地点へはGameSceneが置き直す)。
    // holeCenterを渡すと、落ちながら穴の真ん中へ寄る(場外へ落ちた時は渡さない)
    void  FallIntoHole(const Vector3* holeCenter = nullptr);
    void  ResetLoadout();  // 弾・ダッシュ(スタミナ)・突進・盾・パリィを満タン/使える状態に戻す(落ちた時と戻った時)

    // フェーズが変わるたびに(ロビー・練習・試合へ移る時)GameScene::ResetMatchProgress から呼ぶ。
    // %・盾の耐久値・弾倉を戻し、落ちている途中・盾が壊れている状態も、時間を待たずにすぐ解く。持つ武器も陣営の得意な武器に戻す
    void ResetForNewRound();

private:
    // 釣り合いの調整値(パリィの受付・盾の耐久値・吹っ飛ぶ距離など)はBalanceConfig(shared/BalanceConfig.h)にまとめてある。
    // F1の調整画面から、動かしながら変えられる
    float m_yaw = 0.0f;                 // 水平方向の視点角度(ラジアン、累積値)
    float m_pitch = 0.0f;               // 上下方向の視点角度(ラジアン、累積値)。プラスで見下ろし
    float m_pitchMin = DirectX::XMConvertToRadians(-15.0f);  // 見上げの上限(GameSceneがSetPitchLimitsで上書きする)
    float m_pitchMax = DirectX::XMConvertToRadians(20.0f);   // 見下ろしの上限(同上)

    IPlayerController* m_controller = nullptr;  // このキャラクターを動かす入力の出どころ(借用ポインタ)
    BodyFacing m_bodyFacing = BodyFacing::MoveOnly;  // 三人称の時の体の向きの決め方(既定はMoveOnly)
    float m_speedMul = 1.0f;     // 歩く・走る速さの倍率(スニーカー)
    bool  m_dashFree = false;    // ダッシュの残量を減らさないか(スニーカー)
    PlayerTeam m_team = PlayerTeam::Gun;         // このキャラクターの陣営
    Weapon m_weapon = Weapon::Gun;               // 今持っている武器
    float  m_switchRemaining = 0.0f;             // 持ち替えの残り時間(秒)。0より大きい間は撃てず、守れない
    bool   m_prevSwitchDown = false;             // 持ち替えボタンの前フレーム状態(押した瞬間の検出用)

    void SwitchWeapon(Weapon weapon);            // 武器を持ち替える(ガード・パリィ受付・リロード・溜めは解く)

    // 銃の陣営の得意技(溜め撃ち・撃つ向きの切り替え)と、撃つ時の様子
    bool     m_arcMode = false;                  // 撃つ向きが山なりか
    bool     m_prevShotModeDown = false;         // 撃つ向きの切り替えボタンの前フレーム状態(押した瞬間の検出用)
    float    m_chargeHold = 0.0f;                // 溜め撃ちのために押し続けている時間(秒)。溜められない状態になったら0に戻す
    ShotKind m_lastShotKind = ShotKind::Normal;  // 直前に撃った弾の種類
    bool     m_hasPendingShot = false;           // 撃つと決めたがまだ撃っていない1発があるか(連射の間隔が空くのを待っている)
    ShotKind m_pendingShotKind = ShotKind::Normal;  // その1発の種類
    float    m_faceAimTimer = 0.0f;              // 撃った後、体を視点の方へ向けておく残り時間(秒)

    // 突進
    float    m_tackleRemaining = 0.0f;           // 突進の残り時間(秒)。0より大きい間は突進中
    float    m_tackleCooldownRemaining = 0.0f;   // 次の突進を出せるまでの残り時間(秒)
    Vector3  m_tackleDir{};                      // 突進の向き(出した瞬間の視点の水平の向き)
    bool     m_prevTackleDown = false;           // 突進のボタンの前フレーム状態(押した瞬間の検出用)
    // 歩きの速さと、吹っ飛び(突進を当てられた時も、これで吹っ飛ぶ)
    Vector3  m_moveVelocity{};                   // 歩き・ダッシュの今の速さ(m/秒、水平)。入力の速度へ短い時間でなめらかに近づける
    float    m_knockPct = 0.0f;                  // ふっとび%(高いほど遠くへ吹っ飛ぶ)
    Vector3  m_flyVelocity{};                    // 吹っ飛んでいる速さ(m/秒、水平)
    bool     m_springJump = false;               // ばね床で跳ねている途中か(着地するまで)
    bool     m_springLanded = false;             // ばね床で跳ねて着地したか(GameSceneが着地の爆発を出したら戻す)
    float    m_flyVerticalSpeed = 0.0f;          // 吹っ飛んで浮いている時の上向きの速さ(m/秒)。重力で減る
    float    m_dizzyRemaining = 0.0f;            // 目を回している残り時間(秒)
    int      m_lastKnockBy = -1;                 // 最後に%を増やした人
    int      m_lastKnockCause = 0;               // 最後に%を増やした当て方(KnockCause)
    float    m_sinceLastKnock = 999.0f;          // 最後に%を増やされてからの秒数
    bool     m_fallingInHole = false;            // 落とし穴に落ちている途中か(戻ってくるまで沈んでいく)
    float    m_fallTime = 0.0f;                  // 落ちてからの秒
    bool     m_hasFallCenter = false;            // 落ちる穴の真ん中が分かっているか(柵の外へ落ちた時は無し)
    Vector3  m_fallCenter{};                     // 落ちる穴の真ん中(くぼみの壁にめり込まないよう、落ちながら寄せる)
    static constexpr float kFallHangTime = 0.5f; // 穴の上で止まっている秒(アニメのように、一瞬止まってから落ちる)
    void     UpdateFlight(float deltaSeconds);   // 吹っ飛んでいる間の動き(流される・落ちる・止まっていく)

    // ---- update() の部品(することごとに分けた。呼ぶ順は update() を見る) ----
    void UpdateWhileDown(float deltaSeconds);                                         // 落ちている間: 穴へ沈む・復活を待つ
    void TurnBody(const Vector3& move, const Vector3& aimForward, float deltaSeconds);  // 体の向き
    void UpdateTackle(const Vector3& aimForward, Vector3& move, float deltaSeconds);    // 突進(突進中は move を0にする)
    void UpdateDash(const Vector3& move, float deltaSeconds);                         // ダッシュ
    void ApplyMoveVelocity(const Vector3& move, float deltaSeconds);                  // 歩き・ダッシュの速さで位置を進める
    bool UpdateWeaponSwitch(float deltaSeconds);                                      // 持ち替え(今の武器を使えるかを返す)
    void UpdateShotMode();                                                            // 撃つ向き(まっすぐ⇔山なり)
    void UpdateCharge(bool weaponReady, float deltaSeconds);                          // 溜め撃ちの溜め
    void UpdateReload(bool weaponReady, float deltaSeconds);                          // リロード
    void UpdateGuard(bool weaponReady, float deltaSeconds);                           // ガード・パリィ・盾の壊れと復帰

    PlayerIntent m_currentIntent{};     // 直近のupdate()で受け取った入力(TryFire()なども見る)
    bool m_prevFireDown = false;        // 撃つボタンの前フレーム状態(押した瞬間・離した瞬間の検出用)

    float m_fireCooldownRemaining = 0.0f;   // 次に発射できるまでの残り時間(発射間隔自体はBalanceConfig::fireCooldown。将来的に銃の種類で可変にする想定(No.54))
    int   m_ammo = BalanceConfig::magazineSize;  // 弾倉の残弾
    float m_reloadRemaining = 0.0f;         // リロードの残り時間(秒)。0より大きい間はリロード中で撃てない
    bool  m_prevReloadDown = false;         // リロードキーの前フレーム状態(押した瞬間の検出用)

    bool  m_isGuarding = false;                        // 現在ガード中か(盾を持っている時だけ)
    float m_parryWindowRemaining = 0.0f;               // パリィ受付の残り時間(秒)。0より大きい間に攻撃を受けるとパリィになる
    float m_parryCooldownRemaining = 0.0f;             // パリィを空振りした後、次のパリィが出ない残り時間(秒)
    bool  m_parryLandedInWindow = false;               // 今の受付の間にパリィで弾を返せたか(返せずに受付が終わったら空振り)
    bool  m_parryWindowOpen = false;                   // パリィの受付を開いてから、まだ閉じていないか
    void  EndParryWindow();                            // パリィの受付を閉じる(返せていなければ空振りの待ち時間を付ける)
    bool  m_prevGuardClickDown = false;                // ガードのボタン(左クリック・RT)の前フレーム状態(押した瞬間の検出用)
    float m_guardCooldownRemaining = 0.0f;             // 次のガードを出せるようになるまでの残り時間(秒)
    float m_shieldDurability = BalanceConfig::shieldMaxDurability;  // 現在の耐久値
    bool  m_shieldBroken = false;                       // 耐久値が0になって盾が壊れているか(直るまでガードできない)
    float m_shieldBrokenTimer = 0.0f;                  // 盾が直るまでの残り時間(秒)

    bool  m_isDashing = false;                                        // このフレーム、実際にダッシュしているか(速さとアニメーションに使う)
    float m_dashDurationRemaining = BalanceConfig::dashMaxDuration;    // ダッシュの残量(秒。0になると使い切りの待ち時間に入る)
    float m_dashCooldownRemaining = 0.0f;                             // 使い切ってから、またダッシュできるまでの残り時間(秒)

    bool  m_isAlive = true;      // 落とし穴・場外に落ちていないか
    float m_respawnTimer = 0.0f; // 復活までの残り時間(秒)
};

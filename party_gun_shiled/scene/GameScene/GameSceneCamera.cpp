// GameSceneの部品: カメラ。いつもの三人称(右肩越し・壁際は左肩へ持ち替え)、ガード中に寄る肩越し・一人称、壁よけ、
// 視野角の演出(突進・ダッシュ・吹っ飛び)、着地の沈み、試合開始と落ちた時の演出、ロビーの固定カメラを受け持つ。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// 肩の自動の持ち替え。左右それぞれの「肩の横の空き」と「そこからカメラまでの見通し」を比べ、
// 右の方がはっきり狭い時だけ左肩へ移す。右が空いたら右(いつもの側)へ戻す。替えた後0.6秒は替えない(行ったり来たり防止)。
// いつものカメラと、観戦で人を追うカメラの両方で使う。結果はm_cameraSide(+1=右肩〜-1=左肩)。
// focus=回り込みの中心、right=カメラの右向き、back=カメラの後ろ向き、shoulder=肩へずらす量(m)、distance=腕の長さ(m)
void GameScene::UpdateShoulderSide(const Vector3& focus, const Vector3& right, const Vector3& back, float shoulder, float distance, float deltaSeconds)
{
    m_cameraSideHold += deltaSeconds;
    if (m_cameraAutoSwap && shoulder > 0.0001f)
    {
        // 横の空き(肩より少し先まで調べて、壁に張り付く前に替える)と、肩の点からカメラまでの見通し。どちらも0〜1
        auto sideRoom = [&](float side, float& outLateral)
            {
                const float probe = shoulder + 0.8f;                                   // 調べる横の長さ(m)
                outLateral = MapLayout::FirstHitFraction(focus, focus + right * (side * probe), m_cameraWallMargin);
                const Vector3 sp = focus + right * (side * shoulder * std::min(1.0f, outLateral * probe / shoulder));  // 実際に置ける肩の点
                const float view = MapLayout::FirstHitFraction(sp, sp + back * distance, m_cameraWallMargin);
                return outLateral * 0.6f + view * 0.4f;                                // 横の空きを重く見る
            };
        float latR = 1.0f, latL = 1.0f;                // 右・左の横の空き
        const float roomR = sideRoom(1.0f, latR);       // 右肩の広さ
        const float roomL = sideRoom(-1.0f, latL);      // 左肩の広さ
        if (m_cameraSideHold >= 0.6f)
        {
            if (m_cameraSideTarget > 0 && latR < 0.85f && roomL > roomR + 0.15f)
            {
                m_cameraSideTarget = -1;  // 右が狭いので左肩へ
                m_cameraSideHold = 0.0f;
            }
            else if (m_cameraSideTarget < 0 && (latR >= 0.98f || roomR >= roomL + 0.05f))
            {
                m_cameraSideTarget = 1;   // 右が空いた(または右の方が広くなった)ので、いつもの右肩へ戻る
                m_cameraSideHold = 0.0f;
            }
        }
    }
    else
    {
        m_cameraSideTarget = 1;  // 自動の持ち替えを切っている時は、いつもの右肩
    }
    // 0.12秒ほどで、すっと移る(いきなり飛ぶと酔い、遅いと体の真後ろを通る間に前が見えない)
    m_cameraSide += (static_cast<float>(m_cameraSideTarget) - m_cameraSide) * (1.0f - std::exp(-deltaSeconds / 0.12f));
}

// 毎フレーム、カメラの位置と見る先を決める(delta=倍速・ヒットストップ・決着のスローを掛けた後の、このフレームの時間(マイクロ秒)。ヒットストップの間は0)。自分の動きを更新した後に update から呼ぶ。
// 段階は順番に、前の段階が出した値を受け取って直していく:
//   視点の向き → 一人称へのブレンド → 腕の長さ → 肩越しにずらす → 視野角 → 壁よけ → 着地の沈み
//   → 床・壁の面から離す → 試合開始の演出 → 落ちた時の演出 → 自分のキャラを透かす・隠す
void GameScene::UpdateCamera(uint64_t delta)
{
    float deltaSeconds = static_cast<float>(delta) / 1000000.0f;  // マイクロ秒→秒

    // ロビーメニュー中は視点操作に追従させず、ステージに並んだ全員を南から見せる固定カメラにする
    if (m_phase == GamePhase::LobbyMenu)
    {
        UpdateLobbyCamera();
        return;
    }

    UpdateIris(deltaSeconds);  // 落ちた時のアイリスアウト(カメラを止めるかもここで決まる)

    UpdateGuardFx(deltaSeconds);  // ガードしている感(盾の押し込みと、画面のふちの色)

    // 観戦: 選んだ人を後ろから追うか、自由に飛ぶカメラにする(自分のキャラを追ういつものカメラは使わない)
    if (IsSpectating())
    {
        SpectateCamera(deltaSeconds);
        return;
    }

    // 視点角度。ブロック/パリィの揺れと発射の反動を上乗せする(カメラの見た目だけで、弾道や体の向きには影響しない)
    float yaw = m_player->GetYaw() + m_shakeYawOffset;                          // 水平方向の視点角度
    float pitch = m_player->GetPitch() + m_shakePitchOffset - m_recoilKick;     // 上下方向の視点角度(反動はマイナス=見上げる向き)

    Vector3 playerPos = m_player->getSRT().pos;                           // プレイヤーの現在位置
    Vector3 focusPoint = playerPos + Vector3(0.0f, m_cameraHeight, 0.0f); // 注視点(プレイヤーの頭上あたり)

    // プレイヤー本体・移動方向と同じCreateFromYawPitchRollを使い、「正面の逆方向(-Z)」を回転させて後方ベクトルを求める
    // (自前でsin/cosを組むと本体の回転と符号がズレる可能性があるため、同じ関数に統一する)
    Matrix4x4 lookRotation = Matrix4x4::CreateFromYawPitchRoll(yaw, pitch, 0.0f);
    Vector3 backDirection = Vector3::TransformNormal(Vector3(0.0f, 0.0f, -1.0f), lookRotation);

    UpdateFirstPersonBlend(deltaSeconds);                       // ガードで肩越し(または一人称)へなめらかに寄せる
    const float currentDistance = CameraArmLength(deltaSeconds);  // カメラの腕の長さ(ガード中は短く、吹っ飛ぶと少し長く)
    focusPoint = ApplyShoulderOffset(focusPoint, yaw, backDirection, currentDistance, deltaSeconds);  // 回り込みの中心を肩の上へ
    UpdateCameraFov(deltaSeconds);                              // 視野角(ガード・突進・ダッシュ・吹っ飛び)
    Vector3 cameraPos = SolveCameraAgainstWalls(focusPoint, yaw, backDirection, currentDistance, deltaSeconds);  // 壁に埋まらない位置
    const float landDip = UpdateLandingDip(playerPos.y, deltaSeconds);  // 着地した時の沈み
    cameraPos.y -= landDip;

    // 見上げてカメラが床より下へ回り込む時は、床の少し上で止める。注視点の方へ寄せて、向きは変えない
    constexpr float kCameraMinHeight = 0.4f;  // カメラの一番低い高さ(m)
    if (cameraPos.y < kCameraMinHeight && focusPoint.y > kCameraMinHeight)
    {
        const float t = (focusPoint.y - kCameraMinHeight) / (focusPoint.y - cameraPos.y);
        cameraPos = focusPoint + (cameraPos - focusPoint) * t;
    }
    // 線の向きの余白だけでは、壁と平行に近い向きで寄った時に横・上下の壁へ近づきすぎるので、面から少し離す
    cameraPos = MapLayout::KeepPointOffBlocks(cameraPos, kCameraSurfaceClearance);
    // 見る先は、注視点の4m前。注視点そのものを見ると、後ろの壁にぴったり付いてカメラが注視点まで寄った時に、
    // 持ち上げると真下を向いてしまう。前の点を見れば、寄っても向きは視点の向きのまま。
    // 着地の沈みでは、見る先は沈んだ量の6割だけ下げる(少しうなずく)
    Vector3 lookat = focusPoint - backDirection * 4.0f;
    lookat.y += m_cameraLift - landDip * 0.6f;  // 壁際の持ち上げは、見る先も同じだけ上げる(向きを変えない=照準がずれない)

    ApplyIntroShot(cameraPos, lookat, deltaSeconds);   // 試合開始の演出(味方が降り立つ所を映してから、いつもの位置へ)
    ApplyFallShot(cameraPos, lookat, backDirection);   // 落ちた時は、落ちた所へ寄せて止める
    m_camera.SetPosition(cameraPos);
    m_camera.SetLookat(lookat);
    LogCameraForCheck(deltaSeconds, cameraPos, lookat);  // 確かめ用(PGS_CAM_LOG を付けた時だけ)

    UpdateSelfModelVisibility(cameraPos, deltaSeconds);  // カメラが寄りすぎたら、自分のキャラを透かす・隠す
}

// 確かめ用: 環境変数 PGS_CAM_LOG=ファイル で起動すると、試合中のカメラの位置・見る先・視点の向きを毎フレーム CSV へ書く。
// カメラのガクガク(向きが小刻みに行ったり来たりする・位置が急に跳ぶ)を数で比べるのに使う(tools\check\cam_shake.ps1)。
// 行: 経った秒, カメラx,y,z, 見る先x,y,z, yaw, pitch, 足元x,z, botが動かしているか(0/1), 足元y, 壁際の持ち上げ, 壁で寄せた割合
void GameScene::LogCameraForCheck(float deltaSeconds, const Vector3& cameraPos, const Vector3& lookat)
{
    static FILE* file = nullptr;   // 書き込み先(開けなければ書かない)
    static bool tried = false;     // 開こうとしたか(1回だけ)
    static double elapsed = 0.0;   // 書き始めてからの秒
    if (!tried)
    {
        tried = true;
        char path[260] = {};  // 環境変数の値(ファイルの場所)
        size_t n = 0;         // その長さ
        if (getenv_s(&n, path, sizeof(path), "PGS_CAM_LOG") == 0 && n > 0) fopen_s(&file, path, "w");
        if (file) setvbuf(file, nullptr, _IOFBF, 1 << 16);
    }
    if (!file || m_phase != GamePhase::Match) return;
    elapsed += deltaSeconds;
    const Vector3 pos = m_player->getSRT().pos;
    fprintf(file, "%.4f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.5f,%.5f,%.3f,%.3f,%d,%.3f,%.3f,%.3f\n", elapsed,
        cameraPos.x, cameraPos.y, cameraPos.z, lookat.x, lookat.y, lookat.z, m_player->GetYaw(), m_player->GetPitch(), pos.x, pos.z, m_isBotMode ? 1 : 0,
        pos.y, m_cameraLift, m_cameraClipRatio);
    static int sinceFlush = 0;  // 強制終了で消えないよう、1秒くらいごとにファイルへ出す
    if (++sinceFlush >= 60) { sinceFlush = 0; fflush(file); }
}

// ロビーメニュー中の固定カメラ(視点操作には追従させない)。ステージに並んだ全員を、南の低めの所から見せる。
// 自分もステージの自分の場所に立たせる。ロビーの間、UpdateCamera から毎フレーム呼ぶ
void GameScene::UpdateLobbyCamera()
{
    // ロビーのステージ: 自分をステージの自分の場所に立たせ、カメラの方(南)へ向ける。
    // (体を毎フレーム向けるのは、その後の体の向きの更新(botの狙い・止まった時に視点の方を向く設定など)で後ろを向いてしまうため)
    {
        SRT faceSrt = m_player->getSRT();
        faceSrt.pos = LobbySlotOf(m_myPlayerId);
        faceSrt.rot.y = 0.0f;  // 体の向きの決まり(進む向きdへ向く時 rot.y = atan2(-d.x, -d.z))で、南(-Z)を向く
        m_player->setSRT(faceSrt);
    }
    // カメラ: ステージの南から、並んだ全員が入る距離で、少し上から見る(後ろに浮かぶ遊び場と虹も映る)
    const float width = std::max(1, static_cast<int>(m_lobbyLineup.size())) * 2.4f + 1.5f;  // 並んだ幅(m)
    const float dist = std::max(7.0f, width * 0.8f + 2.0f);                                 // 横に全員が入る距離
    const Vector3 stage = LobbyStageCenter() + Vector3(0.0f, 0.0f, -LobbyStageRadius() * 0.45f);  // 並んでいる列の真ん中(ステージの手前寄り)
    const Vector3 focus = stage + Vector3(0.0f, 1.35f, 0.4f);
    const float sway = std::sin(static_cast<float>(ImGui::GetTime()) * 0.25f) * 0.6f;      // ゆっくり左右に揺らす(止まった絵にしない)
    m_camera.SetPosition(stage + Vector3(sway, 1.7f + dist * 0.05f, -dist));  // 低めから(上から見下ろすと、ステージの床ばかり映るため)
    m_camera.SetLookat(focus);
    m_camera.SetFovDeg(45.0f);
    m_cameraBlend = 0.0f;
    m_selfModelHidden = false;  // ロビーは自分のキャラを見せる画面なので常に表示
}

// ガードしている感: 弾を受けた時の盾の押し込み(m_guardImpact)を戻し、画面のふちの色(m_guardFx、0〜1)をなめらかに出し入れする。
// 出すのは0.06秒、消すのは0.18秒ほどで(どちらも指数で近づける)
void GameScene::UpdateGuardFx(float deltaSeconds)
{
    m_guardImpact = std::max(0.0f, m_guardImpact - deltaSeconds * 5.0f);  // 0.2秒で戻る
    {
        const float want = (m_player->IsAlive() && m_player->IsGuarding()) ? 1.0f : 0.0f;  // ガード中なら出す
        m_guardFx += (want - m_guardFx) * (1.0f - std::exp(-deltaSeconds / ((want > m_guardFx) ? 0.06f : 0.18f)));
    }
}

// ガード中は、カメラを肩の後ろへ少し寄せる(F1で肩越しをOFFにすると盾越しの一人称。正面から来る弾が見やすい)。
// 突進中は、勢いが見えるよう三人称のままにする。寄せ具合は m_cameraBlend(0=三人称〜1=寄り切った)
void GameScene::UpdateFirstPersonBlend(float deltaSeconds)
{
    bool wantsFirstPerson = m_player->IsGuarding() && !m_player->IsTackling();

    // 三人称/一人称を瞬時に切り替えず、なめらかにブレンドする(切り替わった瞬間の視界の飛びを抑えるため)
    float targetBlend = wantsFirstPerson ? 1.0f : 0.0f;
    float blendStep = kCameraBlendSpeed * deltaSeconds;
    if (m_cameraBlend < targetBlend)
    {
        m_cameraBlend += blendStep;
        if (m_cameraBlend > targetBlend) m_cameraBlend = targetBlend;
    }
    else if (m_cameraBlend > targetBlend)
    {
        m_cameraBlend -= blendStep;
        if (m_cameraBlend < targetBlend) m_cameraBlend = targetBlend;
    }
}

// カメラの腕の長さ(m)を返す。ガード中は短く(肩越しなら肩の後ろ、一人称なら目の位置)、吹っ飛ばされている間は少し長く
float GameScene::CameraArmLength(float deltaSeconds)
{
    // ガード中の距離: 肩越し(既定)なら肩の後ろの少し近い所、一人称なら目の位置
    const float aimDistance = m_shoulderAim ? std::min(m_aimShoulderDistance, m_cameraDistance) : kFirstPersonDistance;
    float currentDistance = m_cameraDistance + (aimDistance - m_cameraDistance) * m_cameraBlend;

    // 吹っ飛ばされている間は少し引く。水平の速さが 3m/秒を超えた分だけ引き(13m/秒で一番引く)、ばね床で跳んだ時も少し引く。
    // 引く時は0.12秒ほどで、戻す時は0.5秒ほどでゆっくり(着地した瞬間にぐっと寄ると酔うため)
    {
        float want = 0.0f;  // 引きたい具合(0〜1)
        if (m_cameraFlyPull && m_player->IsAlive() && m_player->IsFlying())
        {
            const float speed = m_player->GetFlyVelocity().Length();  // 吹っ飛んでいる水平の速さ
            want = std::clamp((speed - 3.0f) / 10.0f, 0.0f, 1.0f);
            if (m_player->IsSpringJumping()) want = std::max(want, 0.6f);
        }
        const float tau = (want > m_cameraFlyZoom) ? 0.12f : 0.5f;
        m_cameraFlyZoom += (want - m_cameraFlyZoom) * (1.0f - std::exp(-deltaSeconds / tau));
        currentDistance += m_cameraFlyZoom * 2.2f * (1.0f - m_cameraBlend);  // 一番引いて2.2m(ガードで寄っている時は引かない)
    }
    return currentDistance;
}

// 回り込みの中心を右肩(壁際では左肩)の上へずらす。ガード中は、肩越しなら少し外へ、一人称なら真後ろへ戻す。
// 肩の側がすぐ壁の時は、肩へずらす途中で壁に当たった所で止める
// 返すのは、ずらした後の回り込みの中心
Vector3 GameScene::ApplyShoulderOffset(Vector3 focusPoint, float yaw, const Vector3& backDirection, float currentDistance, float deltaSeconds)
{
    const Vector3 right = Vector3::TransformNormal(Vector3(1.0f, 0.0f, 0.0f), Matrix4x4::CreateFromYawPitchRoll(yaw, 0.0f, 0.0f));
    // 肩越しにずらす量は、自分のキャラの横幅に合わせて広げる(体の半分の幅 + 0.45m。最低 m_cameraShoulderOffset)。
    // 画面中央の照準の先(敵と飛んでくる弾)が自分の体でふさがらないよう、体の右端より外側へカメラを出す
    // (決まった量だけだと、大きいモデル(ドラゴン等)の体が画面の真ん中をふさぐため)
    const float bodyHalfWidth = std::max(SelfBounds().x, SelfBounds().z) * 0.5f;
    // (肩越しのガードでは、ガード中も肩からずらしたままにする)
    const float shoulder = std::max(m_cameraShoulderOffset, bodyHalfWidth + 0.45f) * (m_shoulderAim ? 1.0f : (1.0f - m_cameraBlend)) + (m_shoulderAim ? 0.5f * m_cameraBlend : 0.0f);  // ガード中は0.5m外へ(照準の先を体でふさがない)

    UpdateShoulderSide(focusPoint, right, backDirection, shoulder, currentDistance, deltaSeconds);  // 右が狭ければ左肩へ

    if (shoulder > 0.0001f)
    {
        const Vector3 shoulderPoint = focusPoint + right * (shoulder * m_cameraSide);
        const float f = MapLayout::FirstHitFraction(focusPoint, shoulderPoint, m_cameraWallMargin);  // 肩の点まで行ける割合
        // 縮める時は短い時間でなめらかに、広げる時は0.3秒ほどでゆっくり(毎フレームそのまま使うと、壁際で横に揺れるため)。
        // ただし壁の面そのもの(余白なし)より先へは出さない(壁の中が見えないように)
        const float tau = (f < m_shoulderClip) ? m_cameraPullInTime : 0.3f;
        m_shoulderClip += (f - m_shoulderClip) * (1.0f - std::exp(-deltaSeconds / tau));
        const float hard = MapLayout::FirstHitFraction(focusPoint, shoulderPoint, 0.05f);  // 壁の面まで行ける割合
        focusPoint = focusPoint + (shoulderPoint - focusPoint) * std::min(m_shoulderClip, hard);
    }
    return focusPoint;
}

// 視野角(度): 三人称は広め(m_cameraFovDeg)、ガード中は少し狭めて(m_aimFovDeg)盾越しに構えている感じ。突進・ダッシュ・吹っ飛びでは少し広げる
void GameScene::UpdateCameraFov(float deltaSeconds)
{
    // 突進中は視野角を10度広げて、勢いよく前へ飛び出した感じを出す。
    // 広げるのは速く(0.05秒)、戻すのはゆっくり(0.4秒)(突進が終わった瞬間に一気に戻ると、戻りが速すぎて見えるため)
    const float tackleFovTarget = m_player->IsTackling() ? 10.0f : 0.0f;  // 広げたい量(度)
    m_tackleFov += (tackleFovTarget - m_tackleFov) * (1.0f - std::exp(-deltaSeconds / ((tackleFovTarget > m_tackleFov) ? 0.05f : 0.4f)));
    const float tackleFov = m_tackleFov;
    // ダッシュ中も6度広げてスピード感を出す。いきなり変えると酔うので、なめらかに広げ・戻す(0.07秒で約6割、0.15秒ほどでほぼ届く)
    const float dashFovTarget = (m_player->IsDashing() && !m_player->IsTackling()) ? 6.0f : 0.0f;
    m_dashFov += (dashFovTarget - m_dashFov) * (1.0f - std::exp(-deltaSeconds / 0.07f));
    m_camera.SetFovDeg(m_cameraFovDeg + (m_aimFovDeg - m_cameraFovDeg) * m_cameraBlend + tackleFov + m_dashFov
                       + m_cameraFlyZoom * 5.0f);  // 吹っ飛ばされている間も少し広げる(一番引いた時に5度)
}

// 壁回避。本来の距離に対する「壁に当たらずに済む割合」を求め、縮む時は m_cameraPullInTime 秒ほどでなめらかに寄せ、
// 壁が外れた状態が m_cameraReturnDelay 秒続いたら m_cameraReturnSpeed で元の距離へ戻す(どちらもフレームレートに依存しない指数の補間 1-e^(-経過時間/時定数))。
// 距離そのものではなく割合を補間するのは、ガード⇔三人称の切り替え(m_cameraBlend)による距離変化には
// 余計な遅れを乗せず、壁による縮みだけを滑らかにしたいため
// 返すのは、壁に埋まらないカメラの位置(壁際で寄った時の持ち上げ込み)
Vector3 GameScene::SolveCameraAgainstWalls(const Vector3& focusPoint, float yaw, const Vector3& backDirection, float currentDistance, float deltaSeconds)
{
    // 壁回避(カメラがガクガクしないように):
    // ・調べる線を3本(真後ろと、その左右へ0.3mずらした先)にして、一番手前で当たった所に合わせる。
    //   1本だけだと、壁の角や遮蔽物のふちを線がかすめるたびに結果が飛び、カメラが寄ったり戻ったりするため
    // ・寄る時は一瞬ではなく、短い時間(m_cameraPullInTime)でなめらかに寄せる
    // ・戻るのは、壁が外れた状態がm_cameraReturnDelay秒続いてから(少し動いただけでは戻らない)
    // ・なめらかに寄せている途中でも、壁の面そのものより先へは出さない(壁の中・裏側が見えないように)
    const Vector3 camRight = Vector3::TransformNormal(Vector3(1.0f, 0.0f, 0.0f), Matrix4x4::CreateFromYawPitchRoll(yaw, 0.0f, 0.0f)) * 0.3f;  // 左右の線をずらす量
    // focus→endの方向へ、3本の線(真ん中と左右)で調べて、一番手前で当たった割合を返す
    auto armRoom = [&](const Vector3& end, float margin)
        {
            float r = MapLayout::FirstHitFraction(focusPoint, end, margin);
            r = std::min(r, MapLayout::FirstHitFraction(focusPoint, end + camRight, margin));
            return std::min(r, MapLayout::FirstHitFraction(focusPoint, end - camRight, margin));
        };

    // 後ろが壁の時は、カメラの腕を上へ起こす。腕の向きはそのままで真後ろから寄せるだけだと、
    // 背中を壁に付けた時に頭のすぐ後ろから前を見る形になり、自分のキャラが見えないため。真後ろがふさがっている分だけ、
    // 腕を最大m_cameraWallTiltMaxDeg度まで上へ回して、斜め上から頭越しに見下ろす(壁より高い所へ逃げるので、寄りすぎない)。
    // ふさがり具合は、真後ろへ行ける割合が0.9を切ってから0.3になるまでで0→1
    {
        const float straightRoom = armRoom(focusPoint + backDirection * currentDistance, m_cameraWallMargin);  // 真後ろへ行ける割合
        const float blocked = std::clamp((1.0f - straightRoom - 0.1f) / 0.6f, 0.0f, 1.0f);                   // 真後ろのふさがり具合(0〜1)
        const float tiltWant = m_cameraWallLift ? DirectX::XMConvertToRadians(m_cameraWallTiltMaxDeg) * blocked * (m_shoulderAim ? 1.0f : (1.0f - m_cameraBlend)) : 0.0f;
        const float tau = (tiltWant > m_cameraWallTilt) ? 0.25f : 0.6f;  // 起こすのは早めに、戻すのはゆっくり
        m_cameraWallTilt += (tiltWant - m_cameraWallTilt) * (1.0f - std::exp(-deltaSeconds / tau));
    }
    Vector3 armDirection = backDirection * std::cos(m_cameraWallTilt) + Vector3(0.0f, std::sin(m_cameraWallTilt), 0.0f);  // カメラの腕の向き
    armDirection.Normalize();

    const Vector3 desiredCameraPos = focusPoint + armDirection * currentDistance;
    const float allowedRatio = armRoom(desiredCameraPos, m_cameraWallMargin);  // 余白を残して行ける割合
    if (allowedRatio < m_cameraClipRatio - 0.001f)
    {
        m_cameraClipRatio += (allowedRatio - m_cameraClipRatio) * (1.0f - std::exp(-deltaSeconds / std::max(0.01f, m_cameraPullInTime)));
        m_cameraClipHold = 0.0f;
    }
    else
    {
        m_cameraClipHold += deltaSeconds;
        if (m_cameraClipHold >= m_cameraReturnDelay)
        {
            m_cameraClipRatio += (allowedRatio - m_cameraClipRatio) * (1.0f - std::exp(-m_cameraReturnSpeed * deltaSeconds));
        }
    }
    const float hardRatio = MapLayout::FirstHitFraction(focusPoint, desiredCameraPos, 0.05f);  // 壁の面まで行ける割合
    const float useRatio = std::min(m_cameraClipRatio, hardRatio);                             // 今フレームに使う割合

    Vector3 cameraPos = focusPoint + armDirection * (currentDistance * useRatio);
    // 後ろが壁で寄った時は、カメラと見る先を同じだけ持ち上げる(最大 m_cameraWallRaise m)。向きは操作したままで変わらない(照準もずれない)。
    // 寄ったまま真後ろにいると、頭と背中が画面の真ん中をふさぐため、少しだけ上へ逃がす
    {
        const float pull = std::clamp((1.0f - m_cameraClipRatio - 0.1f) / 0.6f, 0.0f, 1.0f);  // どれだけ寄ったか(0〜1)
        const float want = m_cameraWallRaise * pull * (m_shoulderAim ? 1.0f : (1.0f - m_cameraBlend));  // 持ち上げたい高さ
        const float tau = (want > m_cameraLift) ? 0.15f : 0.4f;  // 上げるのは早めに、下げるのはゆっくり
        m_cameraLift += (want - m_cameraLift) * (1.0f - std::exp(-deltaSeconds / tau));
        cameraPos.y += m_cameraLift;
    }
    return cameraPos;
}

// 着地した時に、カメラを軽く沈ませる。0.25秒より長く浮いていて、3m/秒より速く落ちてきた時だけ。
// 落ちてきた速さほど深く(速さ × 0.025 を 0.08〜0.3m に収める)、0.35秒で、すっと沈んでゆっくり戻る
// footY は足元の高さ。返すのは、今フレームにカメラを沈ませる量(m)
float GameScene::UpdateLandingDip(float footY, float deltaSeconds)
{
    float landDip = 0.0f;  // 今フレームの沈み(m)
    const float vy = (deltaSeconds > 0.0001f) ? (footY - m_camPrevFootY) / deltaSeconds : 0.0f;  // 上下の速さ(m/秒。+が上)
    m_camPrevFootY = footY;
    if (footY > 0.08f)  // 足元が 0.08m より上なら浮いている: 浮いている時間と、一番速く落ちた速さを覚える
    {
        m_camAirTime += deltaSeconds;
        m_camFallSpeed = std::max(m_camFallSpeed, -vy);
    }
    else
    {
        // 地面に着いた: 条件を満たせば沈みを始める(落とし穴・場外へ落ちている途中=足元が -0.2m より下では沈ませない)
        if (m_cameraLandDip && m_player->IsAlive() && m_camAirTime > 0.25f && m_camFallSpeed > 3.0f && footY > -0.2f)
        {
            m_landDipTime = 0.0f;
            m_landDipAmount = std::clamp(m_camFallSpeed * 0.025f, 0.08f, 0.3f);
        }
        m_camAirTime = 0.0f;
        m_camFallSpeed = 0.0f;
    }
    if (m_landDipTime >= 0.0f)
    {
        constexpr float kDipTime = 0.35f;  // 沈んで戻るまでの秒
        m_landDipTime += deltaSeconds;
        const float t = m_landDipTime / kDipTime;
        if (t >= 1.0f)
        {
            m_landDipTime = -1.0f;
        }
        else
        {
            // 最初の2割で沈み、残りでなめらかに戻る
            const float k = (t < 0.2f) ? std::sin(t / 0.2f * 1.5708f) : 0.5f + 0.5f * std::cos((t - 0.2f) / 0.8f * 3.1416f);
            landDip = m_landDipAmount * k;
        }
    }
    return landDip;
}

// 試合開始・練習開始の演出(m_introTimer が残っている間): 前半は自分の陣営のスポーン地点の前(敵の側)から味方の方を振り返って映し、
// 味方が光の柱と一緒に次々と降り立つ様子を顔が見える向きで見せる(ゆっくり横へ流す)。後半でいつものカメラ位置へ回り込む。
// スポーン地点の後ろから映さないのは、スポーン地点が外周の壁に近く、カメラが壁の外に出て中が見えなくなるため。
// cameraPos・lookat は、いつものカメラの位置と見る先を受け取り、演出の位置へ書き換えて返す
void GameScene::ApplyIntroShot(Vector3& cameraPos, Vector3& lookat, float deltaSeconds)
{
    if (m_introTimer > 0.0f && m_introDuration > 0.0f)
    {
        m_introTimer -= deltaSeconds;
        const float t = std::clamp(1.0f - m_introTimer / m_introDuration, 0.0f, 1.0f);  // 演出の進み(0→1)
        const PlayerTeam team = (m_player->GetTeam() == PlayerTeam::Shield) ? PlayerTeam::Shield : PlayerTeam::Gun;
        const float towardEnemy = (team == PlayerTeam::Shield) ? -1.0f : 1.0f;  // 銃の陣営は北(+Z)、盾の陣営は南(-Z)が敵の方
        // 自分の陣営のスポーン枠(4人×2列)の真ん中
        const Vector3 spawnCenter = (MapLayout::SpawnPosition(team, 1) + MapLayout::SpawnPosition(team, 6)) * 0.5f;
        const Vector3 shotLook = spawnCenter + Vector3(0.0f, 1.2f, 0.0f);
        // 敵の側へ m_introShotDistance(m)・高さ m_introShotHeight(m)の所から映し、演出の間に横へ 8m 流す
        Vector3 shotPos = spawnCenter + Vector3((-4.0f + 8.0f * t) * towardEnemy, m_introShotHeight, towardEnemy * m_introShotDistance);
        shotPos = MapLayout::ClampToInterior(shotPos, 1.0f);  // 必ずマップの内側
        // 途中に壁・遮蔽物がある時は、まず高さを1.5mずつ(最大6回)上げて見通せる位置を探す(引き戻すと遮蔽物のすぐ裏の低い位置になり、
        // 何を映しているか分からなくなるため。小マップでは集合エリアの遮蔽物がちょうど間に入る)。
        // それでも遮られる時だけ、手前で止める
        for (int attempt = 0; attempt < 6; attempt++)
        {
            if (MapLayout::FirstHitFraction(shotLook, shotPos, m_cameraWallMargin) >= 1.0f) break;
            shotPos.y += 1.5f;
        }
        shotPos = ClipCameraToWalls(shotLook, shotPos, m_cameraWallMargin);
        const float k = std::clamp((t - m_introHoldRatio) / (1.0f - m_introHoldRatio), 0.0f, 1.0f);
        const float ease = k * k * (3.0f - 2.0f * k);  // 後半でなめらかに寄っていく
        cameraPos = shotPos + (cameraPos - shotPos) * ease;
        lookat = shotLook + (lookat - shotLook) * ease;
        m_camera.SetFovDeg(m_introFovDeg + (m_cameraFovDeg - m_introFovDeg) * ease);
    }
}

// 落ちている間(アイリスアウトの間)は、落ちた瞬間のカメラから、落ちた所へすっと寄せて止める(体を追って床の下へもぐらないように)。
// 落ちた所を画面の真ん中より少し下(上の「落ちた!」と復活までの数字に重ならない所)に、少し寄って映す
// (落ちた瞬間のカメラのまま止めると、落ちた所が画面の端の方に映り、アイリスの星も端ですぼまってしまうため)
void GameScene::ApplyFallShot(Vector3& cameraPos, Vector3& lookat, const Vector3& backDirection)
{
    if (m_irisCloseTime >= 0.0f)
    {
        if (!m_camFrozen)
        {
            m_frozenCamPos = cameraPos;
            m_frozenCamLookat = lookat;
            m_camFrozen = true;
        }
        const Vector3 target = m_irisWorld;          // 落ちた所(体の真ん中)
        Vector3 away = m_frozenCamPos - target;      // 今のカメラの側から寄る(反対側へ回り込まない)
        away.y = 0.0f;
        if (away.LengthSquared() < 0.01f) away = -backDirection;
        away.y = 0.0f;
        away.Normalize();
        constexpr float kIrisCamDist = 4.0f;         // 落ちた所から水平にどれだけ離れるか(m)
        constexpr float kIrisCamHeight = 2.4f;       // 落ちた所からどれだけ上か(m)
        Vector3 closePos = target + away * kIrisCamDist + Vector3(0.0f, kIrisCamHeight, 0.0f);
        closePos = ClipCameraToWalls(target, closePos, m_cameraWallMargin);  // 間に壁があれば手前で止める
        // 見る先を少し上にずらして、落ちた所が画面の真ん中より少し下(上の数字の丸に星が重ならない高さ)に映るようにする
        const float camToTarget = (closePos - target).Length();
        const float halfFov = DirectX::XMConvertToRadians(m_cameraFovDeg) * 0.5f;
        const float below = (IrisTargetScreenY() - 0.5f) / 0.5f;  // 真ん中からどれだけ下か(画面の半分の高さを1として)
        const Vector3 closeLook = target + Vector3(0.0f, camToTarget * std::tan(halfFov) * below, 0.0f);
        const float k0 = std::clamp(m_irisCloseTime / 0.28f, 0.0f, 1.0f);  // 寄っていく割合(星が小さくなるまでに寄り切る)
        const float k = k0 * k0 * (3.0f - 2.0f * k0);
        cameraPos = m_frozenCamPos + (closePos - m_frozenCamPos) * k;
        lookat = m_frozenCamLookat + (closeLook - m_frozenCamLookat) * k;
        m_camera.SetFovDeg(m_cameraFovDeg);  // ガード・ダッシュなどで変えた視野角は戻す(映る位置がずれないように)
    }
    else
    {
        m_camFrozen = false;
    }
}

// カメラが自分のキャラへ寄りすぎた時に、網目で透かす(m_selfDither)・めり込むほどなら隠す(m_selfModelHidden)。カメラを置いた最後に呼ぶ
void GameScene::UpdateSelfModelVisibility(const Vector3& cameraPos, float deltaSeconds)
{
    // 壁際でカメラが自分のキャラへ寄りすぎると、画面が自分のモデルで埋まって前が見えなくなるため、
    // カメラが自分の当たり判定の箱に一定距離まで近づいたら自分のモデルを隠す(盾越しの一人称の時も同様に隠す)。
    // モデルごとに体の大きさが違うので、腕の長さではなく「カメラ⇔体の箱」の距離で判定する
    {
        const SRT selfSrt = m_player->getSRT();
        const Vector3 bounds = SelfBounds();
        const Vector3 center = selfSrt.pos + Vector3(0.0f, SelfGroundOffset() + bounds.y * 0.5f, 0.0f);
        const Collision::BoundingBoxOBB selfOBB = Collision::SetOBB(selfSrt.rot, center, bounds.x, bounds.y, bounds.z);
        m_cameraToSelfDistance = Collision::DistPointOBB(cameraPos, selfOBB);
    }
    // 寄るほど網目で透かす(ある距離でパッと消すと、壁際で自分のキャラが急に消えたり出たりして見えるため)。
    // 隠す距離の1.7倍から透け始め、隠す距離の半分でほぼ見えなくなる(最大9割)。透け具合もなめらかに変える
    {
        const float startDist = m_cameraHideSelfDistance * 1.7f;  // 透け始める距離
        const float endDist = m_cameraHideSelfDistance * 0.5f;    // ほぼ見えなくなる距離
        const float want = std::clamp((startDist - m_cameraToSelfDistance) / std::max(0.01f, startDist - endDist), 0.0f, 1.0f) * 0.9f;  // 透かしたい割合(少しは残す)
        m_selfDither += (want - m_selfDither) * (1.0f - std::exp(-deltaSeconds / 0.12f));
    }
    // 近すぎる時だけ隠す(カメラが体にめり込むほどの時。普段の寄りは上の透かしで見せる)。隠す距離と見せる距離に差をつけ、
    // 境目で毎フレーム出たり消えたりしないようにする(壁際をダッシュすると、自分のキャラがちらつくため)
    const bool tooClose = m_selfHiddenByCamera
        ? (m_cameraToSelfDistance < m_cameraHideSelfDistance * 0.35f + 0.25f)   // 隠している間は、0.25m 余分に離れるまで隠したまま
        : (m_cameraToSelfDistance < m_cameraHideSelfDistance * 0.35f);          // 隠すのは、隠す距離の35%まで寄った(めり込むほどの)時だけ
    // さらに、隠す・見せるの状態が一定時間続いた時だけ切り替える(一瞬寄っただけ・一瞬離れただけでは替えない)
    if (tooClose != m_selfHiddenByCamera)
    {
        m_selfHideSwitchTimer += deltaSeconds;
        const float needed = tooClose ? 0.06f : 0.25f;  // 隠すのは早め(めり込んで見えないように)、見せるのはゆっくり
        if (m_selfHideSwitchTimer >= needed)
        {
            m_selfHiddenByCamera = tooClose;
            m_selfHideSwitchTimer = 0.0f;
        }
    }
    else
    {
        m_selfHideSwitchTimer = 0.0f;
    }
    m_selfModelHidden = (!m_shoulderAim && m_cameraBlend >= 0.5f) || m_selfHiddenByCamera;  // 盾越しの一人称へ半分以上寄ったら隠す(肩越しのガードでは見せたまま)
}


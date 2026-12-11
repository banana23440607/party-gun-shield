// GameSceneの部品: 弾。自分の弾を作る(銃口と向き)・飛ばす・当たりを調べる(地形・爆弾積み木・相手・自分)・
// ガードとパリィ(ブロックで盾を削る・パリィで撃った人へ跳ね返す)・届いた発射の合図から他の人の弾を作る、を受け持つ。
// 審判ありの試合中は当たりをサーバーが決めるので、ここでは弾を見た目の上で消す・跳ね返すだけにする(結果は合図で届く)。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../system/GameSystems/HeldItemView.h"     // 手に持たせる銃と盾
#include "../../system/GameSystems/BulletLook.h"       // 弾の見た目
#include "../../system/GameSystems/ItemLook.h"         // 置いてあるアイテムの形
#include "../../../shared/Referee.h"                   // サーバーの審判と同じ式(弾の番号など)

using namespace GameSceneHelpers;

// 弾と爆発の球に使う共有の球のメッシュとマテリアル、飛んでいる弾・置いてあるアイテムの見た目を作る。シーンの初め(init)に1回だけ呼ぶ
void GameScene::CreateBulletAssets()
{
    // 共有の球のメッシュ: 白色にしておき、色はマテリアルの側で決める(爆発の球 DrawBlastFx も、これを大きくして使う)
    m_bulletMesh = std::make_unique<CSphereMesh>();
    m_bulletMesh->Init(m_bulletRadius, Color(1.0f, 1.0f, 1.0f, 1.0f), 8, 8);
    m_bulletRenderer = std::make_unique<CMeshRenderer>();
    m_bulletRenderer->Init(*m_bulletMesh);

    MATERIAL mtrl{};
    mtrl.Diffuse = Color(m_bulletColor.x, m_bulletColor.y, m_bulletColor.z, 1.0f);
    mtrl.Ambient = Color(m_bulletColor.x, m_bulletColor.y, m_bulletColor.z, 1.0f);  // 光源の影響を受けず、常に発色するようにする
    mtrl.TextureEnable = FALSE;
    m_bulletMaterial.Create(mtrl);

    // 溜め撃ちの弾は、白っぽく光る色にして普通の弾と見分けられるようにする
    MATERIAL charged{};
    charged.Diffuse = Color(1.0f, 0.98f, 0.8f, 1.0f);
    charged.Ambient = charged.Diffuse;
    charged.Emission = Color(0.6f, 0.55f, 0.3f, 1.0f);
    charged.TextureEnable = FALSE;
    m_chargedBulletMaterial.Create(charged);

    BulletLook::Init();  // 飛んでいる弾の見た目(つやとしっぽの付いた飴玉)
    ItemLook::Init();    // 置いてあるアイテムの形
}

// 弾の当たりと見た目の半径(m)。溜め撃ちは chargeRadiusMultiplier 倍に大きい(審判の Referee::BulletRadius と同じ決め方)
float GameScene::BulletRadius(const Bullet& bullet) const
{
    return (bullet.kind == static_cast<int>(Player::ShotKind::Charged)) ? m_bulletRadius * BalanceConfig::chargeRadiusMultiplier : m_bulletRadius;
}

// 撃った瞬間の弾の速度(m/秒)。kind=弾の種類(0=普通, 1=溜め撃ち, 2=曲射)、forward=長さ1の撃つ向き。
// 自分の弾・届いた発射の合図から作る他の人の弾・曲射の落ちる所の予想(GameSceneHud)で使う。
// どの画面でも同じ弾になるよう、審判の InitialVelocity(shared\Referee.cpp)と同じ式にしてある
Vector3 GameScene::InitialBulletVelocity(int kind, const Vector3& forward)
{
    if (kind == static_cast<int>(Player::ShotKind::Charged))
    {
        return forward * (BalanceConfig::bulletSpeed * BalanceConfig::chargeSpeedMultiplier);  // 溜め撃ちは速い
    }
    if (kind == static_cast<int>(Player::ShotKind::Arc))
    {
        return forward * BalanceConfig::arcSpeed + Vector3(0.0f, BalanceConfig::arcLift, 0.0f);  // 曲射は少し上へ打ち上げ、重力(arcGravity)で落とす
    }
    return forward * BalanceConfig::bulletSpeed;
}

// 今撃ったら弾が出る位置(outMuzzle)と、撃つ向き(outForward。長さ1)を求める。
// 撃つ時(SpawnBullet)・曲射の落ちる所の予想(GameSceneHud)・デモBotの狙い(GameSceneInput)から呼ぶ。
// 手順: 画面の真ん中の照準が指している先を求める → 手に持った銃の銃口からそこへ向ける(銃口が壁の向こうなら胸から)
void GameScene::ComputeMuzzle(Vector3& outMuzzle, Vector3& outForward) const
{
    // プレイヤー本体・カメラと同じCreateFromYawPitchRollを使い、正面方向(+Z)を回転させて狙い方向を求める
    const Matrix4x4 lookRotation = Matrix4x4::CreateFromYawPitchRoll(m_player->GetYaw(), m_player->GetPitch(), 0.0f);
    outForward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), lookRotation);

    // 銃を持っている間のカメラは肩越しで、体の真後ろからずれている。体の正面へそのまま撃つと照準からずれるので、
    // 画面中央の照準が指している先(カメラの視線が最初に壁・床に当たる点)を求め、そこへ向けて撃つ
    const Vector3 cameraPos = m_camera.GetPosition();
    Vector3 cameraForward = m_camera.GetLookat() - cameraPos;  // 画面中央の照準の向き
    if (cameraForward.LengthSquared() < 0.0001f) cameraForward = outForward;
    cameraForward.Normalize();
    constexpr float kAimRange = 60.0f;  // 照準の先を探す最大距離(m)。何にも当たらなければこの距離の点を狙う
    const float hit = MapLayout::FirstHitFraction(cameraPos, cameraPos + cameraForward * kAimRange, 0.0f);
    const float groundT = (cameraForward.y < -0.001f) ? (cameraPos.y / -cameraForward.y) / kAimRange : 1.0f;  // 床(高さ0)に当たる割合
    const Vector3 aimPoint = cameraPos + cameraForward * (kAimRange * std::clamp(std::min(hit, groundT), 0.0f, 1.0f));  // 照準の先(壁と床の、近い方)

    const Vector3 chest = m_player->getSRT().pos + Vector3(0.0f, SelfGroundOffset() + SelfBounds().y * 0.7f, 0.0f);  // 胸の高さ(体の高さの7割)

    // 手に持った銃の銃口から、照準の先へ向けて撃つ。
    // 体の真ん中(胸)から出すと、肩越しのカメラでは自分の頭の後ろ=画面の真ん中から弾が湧いて見えるため
    if (m_hasMyHand && !m_player->IsHoldingShield())
    {
        const SRT srt = m_player->getSRT();
        const Vector3 hand = srt.pos + Vector3::TransformNormal(m_myHandLocal, Matrix4x4::CreateRotationY(srt.rot.y));  // 銃を持つ手(前のフレームに描いた時の、体から見た位置)を、今の位置・向きで置き直す
        const Vector3 bodyForward(-std::sin(srt.rot.y), 0.0f, -std::cos(srt.rot.y));  // 体の正面(持ち物を描く時と同じ式)
        Vector3 muzzle;
        // 胸と銃口の間に壁がある(壁に張り付いている)時は、壁の向こうから撃たないよう、下の胸から撃つやり方にする
        if (HeldItemView::GunMuzzle(hand, bodyForward, m_myHandHeight, 0.0f, muzzle)
            && MapLayout::FirstHitFraction(chest, muzzle, 0.0f) >= 1.0f)
        {
            Vector3 gunDir = aimPoint - muzzle;
            // 照準の先が銃口のすぐ近く・銃口より後ろの時は、カメラの向きそのままに撃つ
            if (gunDir.LengthSquared() < 0.25f || gunDir.Dot(cameraForward) <= 0.1f) gunDir = cameraForward;
            gunDir.Normalize();
            outForward = gunDir;
            outMuzzle = muzzle;
            return;
        }
    }

    // 銃口が使えない時(盾を持っている・手の位置がまだ無い・銃口が壁の向こう): 胸から照準の先へ撃つ
    Vector3 dir = aimPoint - chest;
    // 照準の先がすぐ目の前(壁に張り付いている等)で、自分より後ろ寄りになる時は、カメラの向きそのままに撃つ
    if (dir.LengthSquared() < 0.25f || dir.Dot(cameraForward) <= 0.1f)
    {
        dir = cameraForward;
    }
    dir.Normalize();
    outForward = dir;
    outMuzzle = chest + dir * (0.6f + SelfBounds().z * 0.5f);  // 体の大きいモデルでも、自分の体の外から出す
}

// 自分の弾を1発、銃口から狙った向きへ出す。撃つ操作が通った瞬間(update の Player::TryFire が true の時)に1回呼ぶ。
// 弾を m_bullets に足し、発射の音・見た目の反動を出し、他の人とサーバーへ送る発射の合図を予約する
void GameScene::SpawnBullet()
{
    Vector3 muzzlePos;  // 弾が出る位置
    Vector3 forward;    // 狙った向き
    ComputeMuzzle(muzzlePos, forward);
    const int kind = static_cast<int>(m_player->GetLastShotKind());  // 普通・溜め撃ち・曲射

    Bullet bullet{};
    bullet.position = muzzlePos;
    bullet.velocity = InitialBulletVelocity(kind, forward);
    bullet.kind = kind;
    bullet.ownerId = m_myPlayerId;  // パリィで跳ね返された時に、戻ってくる先(撃った人)として自分を記録しておく
    bullet.ownerTeam = static_cast<int>(m_player->GetTeam());  // 味方には当てないので、撃った人の陣営も持たせる
    const int seq = m_bulletSeq;                         // この弾の通し番号(0〜65535で一周)
    m_bulletSeq = (m_bulletSeq + 1) & 0xFFFF;
    bullet.netId = Pgs::Referee::BulletNetId(m_myPlayerId, seq);  // 弾の番号 = 撃った人のID × 65536 + 通し番号(審判と同じ式)
    m_bullets.push_back(bullet);
    SoundManager::Play(ShotSound(kind));  // 自分の発射の音

    // 見た目だけの反動(カメラとレティクルを小さく跳ね上げる)。連射で際限なく上がらないよう3発分で頭打ちにする
    const float kick = DirectX::XMConvertToRadians(m_recoilDeg);
    m_recoilKick = std::min(m_recoilKick + kick, kick * 3.0f);

    // 他クライアントにも同じ弾を見せるため、発射位置・方向を合図として予約しておく(フレームの終わりに送る)
    GameEventPacket fire{};
    fire.senderId = m_myPlayerId;
    fire.type = static_cast<int>(GameEventType::Fire);
    fire.targetId = seq;  // 弾の通し番号(サーバーの審判と他の人が、この弾を見分けるのに使う)
    fire.originX = muzzlePos.x;
    fire.originY = muzzlePos.y;
    fire.originZ = muzzlePos.z;
    fire.dirX = forward.x;
    fire.dirY = forward.y;
    fire.dirZ = forward.z;
    fire.shotKind = kind;  // 受け取った人も同じ式(InitialBulletVelocity)で弾を作る
    m_pendingEvents.push_back(fire);
}

// 弾の番号(Referee::BulletNetId)で、飛んでいる弾を探す。無ければ nullptr。
// 審判が弾を跳ね返した合図(BulletUpdate)を受けた時に、自分の画面のどの弾かを見つけるのに使う
GameScene::Bullet* GameScene::FindBulletByNetId(long long netId)
{
    // 番号の無い弾(netId = -1。練習ダミーの弾など)は見つけない
    for (auto& b : m_bullets)
    {
        if (b.netId >= 0 && b.netId == netId) return &b;
    }
    return nullptr;
}

// 送る合図を1つ予約する(フレームの終わりの SendMyState でまとめて送る)。targetId=相手のプレイヤー ID、damage=合図ごとの数
// (ShieldHit なら盾の耐久を減らす量)。ブロック・パリィの結果と、撃破・盾破壊の知らせ(ReportMyLoss)から呼ぶ
void GameScene::QueueEvent(GameEventType type, int targetId, float damage)
{
    GameEventPacket gameEvent{};
    gameEvent.senderId = m_myPlayerId;
    gameEvent.type = static_cast<int>(type);
    gameEvent.targetId = targetId;
    gameEvent.damage = damage;
    m_pendingEvents.push_back(gameEvent);
    if (Tracing() && (type == GameEventType::ShieldHit || type == GameEventType::Parry))
    {
        NetTrace::Decision(m_myPlayerId, gameEvent.type, m_myPlayerId, targetId, -1);  // 計測: 自分の画面でブロック・パリィを決めた
    }
}

// 全部の弾の当たりを調べる(1発ずつ CheckOneBullet へ)。当たって消える弾はここで消す。
// StepBullets が弾を1刻み動かすたびに呼ぶ
void GameScene::CheckBulletCollisions()
{
    // 相手プレイヤーとの判定に使う、今フレームの補間済み座標(地形判定より先に1回だけ取得しておく)
    const auto& remotePlayers = RemotePlayers();
    const auto rawPlayers = m_network.GetLatestRawRemotePlayers(m_myPlayerId);  // パリィ受付中かの判定だけ、受信した一番新しい状態も見る(補間の遅れの分、守る側に寄せる)

    for (auto it = m_bullets.begin(); it != m_bullets.end(); )
    {
        const bool remove = CheckOneBullet(*it, remotePlayers, rawPlayers);  // この弾を消すか
        if (remove) it = m_bullets.erase(it);
        else        ++it;
    }
}

// 1発の弾について、当たりを順に調べる。返すのは「この弾を消すか」。
// 順番: 地形 → 爆弾積み木 → 相手 → 敵の曲射が自分に → 自分へ戻る弾(練習ダミー・跳ね返った自分の弾) → パリィの先出し → 自分に触れたか
// (どこかで当たったら、後の調べはほとんど飛ばす。パリィで跳ね返った弾は「消さない」になる)
bool GameScene::CheckOneBullet(Bullet& bullet, const std::unordered_map<int, PlayerState>& remotePlayers, const std::unordered_map<int, PlayerState>& rawPlayers)
{
    Collision::BoundingSphere bulletSphere{ bullet.position, BulletRadius(bullet) };  // 溜め撃ちは当たりも大きい

    bool hit = BulletHitsTerrain(bullet, bulletSphere);  // 地面・壁・遮蔽物
    int hitBomb = -1;  // 当たった爆弾積み木の番号(-1=当たっていない)
    if (!hit)
    {
        hitBomb = BulletHitsBomb(bullet, bulletSphere);
        hit = (hitBomb >= 0);
    }

    // 審判なしの時、当たりの結果(被弾・ブロック・パリィ)を決めて相手へ知らせるのは、その弾を撃った本人の画面だけにする。
    // 弾は全員の画面で同じように飛ばしているので、全員が知らせると、3人以上の時に同じ当たりが人数分重なり、
    // 撃った本人も(相手の画面の少し遅れた位置で)自分の弾に当たったことにされてしまう。
    // 本人以外の画面では、見た目の上で弾を消す/跳ね返すだけにする
    const bool isMyBullet = (bullet.ownerId == m_myPlayerId);

    // 曲射の弾が地面・壁・爆弾積み木に当たった: その場でぽよんと爆発する。吹っ飛ぶ人を決めるのは撃った本人(審判ありならサーバー)
    if (hit && IsArcBlastBullet(bullet))
    {
        Explode(bullet.position, BalanceConfig::arcBlastRadius, BalanceConfig::arcBlastAdd, BalanceConfig::arcBlastBase,
            bullet.ownerId, bullet.ownerTeam, isMyBullet && !RefereeOn(), BlastKind::Arc, true);  // サーバーが審判なら見た目だけ
    }
    else if (hitBomb >= 0 && isMyBullet && !RefereeOn())
    {
        // 撃たれた爆弾積み木は火が付き、弾の向きへ転がる(審判の StepBullets と同じ)。転がり出した位置と速さも全員へ知らせる
        IgniteBomb(hitBomb, m_myPlayerId, bullet.ownerTeam, true, BalanceConfig::bombFuseTime);
        KickBombLocal(hitBomb, bullet.velocity, BalanceConfig::bombShotRollSpeed, true);
    }
    else if (hitBomb >= 0 && RefereeOn())
    {
        // 審判あり: 火を付けて転がすのはサーバーが決めて知らせてくる。待つ間も止まって見えないよう、自分の画面で先に転がし始める
        KickBombLocal(hitBomb, bullet.velocity, BalanceConfig::bombShotRollSpeed, false);
    }

    if (!hit) hit = BulletHitsRemotePlayers(bullet, bulletSphere, isMyBullet, remotePlayers, rawPlayers);

    // 敵の曲射の弾が自分に当たった: 見た目の爆発だけここで出す(撃った本人の画面(審判ありならサーバー)でも自分に当たって爆発し、
    // 吹っ飛ばしは Knock の合図で届く)。自分の画面だけ弾が自分をすり抜けて、後ろの地面で爆発して見えるのを防ぐ
    if (!hit && !isMyBullet && !bullet.fromPracticeDummy && IsArcBlastBullet(bullet) && m_player->IsAlive()
        && bullet.ownerTeam != static_cast<int>(m_player->GetTeam()) && m_player->GetTeam() != PlayerTeam::Neutral)
    {
        hit = EnemyArcHitsMe(bullet, bulletSphere);
    }

    // 練習モードのダミーの弾、または自分が撃ったパリィ返しの弾(=自分へ跳ね返ってきた弾)なら、
    // 相手プレイヤーではなく自分自身との当たり判定を行う(相手一覧には自分が含まれないため)
    if (!hit && (bullet.fromPracticeDummy || (bullet.isReflectedHoming && bullet.ownerId == m_myPlayerId && !RefereeOn())))  // 跳ね返ってきた自分の弾も、審判ありならサーバーが判定する
    {
        hit = BulletHitsSelf(bullet, bulletSphere);
    }

    // 敵の弾が、パリィ受付中の自分の盾の正面に当たった瞬間の先出し。
    // パリィの成立を決めるのは撃った側の画面(審判ありならサーバー)で、その合図は「相手の画面での自分の表示の遅れ(補間の分)+通信」の分だけ
    // 遅れて届く。しかも自分の画面では敵の弾が自分をすり抜けて見えるため、待っていると、盾に当たってから少し後に PARRY! と
    // 出て、その間に受付が終わると、合図が届くまで空振りの待ち時間も付いてしまう。自分の画面で当たったのが見えたら、パリィが決まった印
    // (空振りの待ち時間を付けない)と演出を先に出し、
    // 弾も他の人の画面と同じく跳ね返す(盾の耐久値の回復などは、決める側からのパリィの合図を待つ)
    if (!hit && !isMyBullet && !bullet.fromPracticeDummy && !bullet.isReflectedHoming  // 曲射もパリィで跳ね返せるので、種類は見ない
        && m_player->IsAlive() && m_player->IsParryWindow())
    {
        PredictMyParry(bullet, bulletSphere, remotePlayers);
    }

    hit = MarkBulletTouchingMe(bullet, bulletSphere, isMyBullet, hit);  // 計測の記録と、サーバーが当てた弾を自分に届いた所で消す
    return hit;
}

// 地形(地面・壁・遮蔽物の箱 m_worldObjects)に当たったか。当たったら壁に当たった音を鳴らし、F1 の表示用に当たった物の名前を覚える
bool GameScene::BulletHitsTerrain(const Bullet& bullet, const Collision::BoundingSphere& bulletSphere)
{
    for (const auto& obj : m_worldObjects)
    {
        Collision::BoundingBoxOBB objOBB = Collision::SetOBB(Vector3(0.0f, 0.0f, 0.0f), obj.position, obj.size.x, obj.size.y, obj.size.z);

        if (Collision::CollisionSphereOBB(bulletSphere, objOBB))
        {
            m_bulletHitCount++;
            m_lastBulletHitName = obj.name;
            if (!IsArcBlastBullet(bullet)) SoundManager::PlayAt(Se::Impact, bullet.position);  // 壁や地面に当たった小さな音(曲射は爆発の音にする)
            return true;
        }
    }
    return false;
}

// 爆弾積み木に当たったか。返すのは当たった積み木の番号(当たっていなければ -1)。
// 積み木は1辺 kBombSize(m)の立方体で、転がった先の位置・今の向きの箱で見る(審判の SphereHitsBomb と同じ形)
int GameScene::BulletHitsBomb(const Bullet& bullet, const Collision::BoundingSphere& bulletSphere)
{
    for (size_t b = 0; b < m_bombStates.size(); b++)
    {
        if (m_bombStates[b].state == 2) continue;  // 爆発した・落ちて消えている
        const Collision::BoundingBoxOBB bombOBB = Collision::SetOBB(Vector3(0.0f, m_bombStates[b].body.angle, 0.0f),  // 今の向き(置き場所ごとに少し回してあり、転がるとその分回る)
            BombPos(b) + Vector3(0.0f, MapLayout::kBombSize * 0.5f, 0.0f), MapLayout::kBombSize, MapLayout::kBombSize, MapLayout::kBombSize);
        if (Collision::CollisionSphereOBB(bulletSphere, bombOBB))
        {
            if (!IsArcBlastBullet(bullet)) SoundManager::PlayAt(Se::Impact, bullet.position);
            return static_cast<int>(b);
        }
    }
    return -1;
}

// 相手プレイヤーに当たったか(体と頭の箱)。当たった時の扱い(結果を待つ・跳ね返し・爆発)もここで決める。
// 調べるのは補間した位置(この画面に見えている位置)。1発で当たるのは最初に見つかった1人だけ。
// 返すのは「この弾を消すか」(パリィで跳ね返った時は false)
bool GameScene::BulletHitsRemotePlayers(Bullet& bullet, const Collision::BoundingSphere& bulletSphere, bool isMyBullet, const std::unordered_map<int, PlayerState>& remotePlayers, const std::unordered_map<int, PlayerState>& rawPlayers)
{
    bool hit = false;
    for (const auto& [id, state] : remotePlayers)
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral))
        {
            continue;  // 観戦陣営は当たり判定の対象外
        }

        if (!state.isAlive)
        {
            continue;  // 落ちて復活を待っている相手は当たり判定の対象外
        }

        if (id == bullet.parriedById)
        {
            continue;  // この弾を跳ね返した本人には当てない
        }

        // 撃った本人には当てない(跳ね返されて戻ってきた弾だけは本人に当たる)。
        // 味方撃ちも無しにするため、撃った人と同じ陣営の人にも当てない(どちらの陣営も撃てるので、陣営は弾ごとに持つ。審判の HitPlayers と同じ)
        if (id == bullet.ownerId ? !bullet.isReflectedHoming : state.team == bullet.ownerTeam)
        {
            continue;
        }

        // 体と頭の2つの箱で見る(審判の SphereHitsPlayer と同じ形)。真ん中(remoteCenter)は、この後の盾の向き・パリィの判定に使う
        const Vector3 remoteBounds = RemoteBounds(state);
        const Vector3 remoteCenter = Vector3(state.posX, state.posY + RemoteGroundOffset(state) + remoteBounds.y * 0.5f, state.posZ);
        if (!SphereHitsBody(bulletSphere, Vector3(state.posX, state.posY, state.posZ), state.rotY, RemoteBodyScale(state)))
        {
            continue;
        }

        if (Tracing()) NetTrace::Seen(m_myPlayerId, bullet.netId, id);  // 計測: この画面で、弾がこの人に触れて見えた
        m_bulletHitCount++;
        hit = true;

        // 曲射の弾は、人に当たるとその場で爆発する(ガードでは防げない)。
        // ただし盾を持っている人には、パリィで跳ね返せる。盾を持っている人に当たった時は、普通の弾と同じく
        // 結果を待ってから(ApplyBulletHit)、パリィなら跳ね返し、そうでなければ爆発させる
        if (IsArcBlastBullet(bullet))
        {
            const bool shieldHolder = (state.heldWeapon == static_cast<int>(Player::Weapon::Shield));  // 盾を持っているか
            if (!shieldHolder)
            {
                Explode(bullet.position, BalanceConfig::arcBlastRadius, BalanceConfig::arcBlastAdd, BalanceConfig::arcBlastBase,
                    bullet.ownerId, bullet.ownerTeam, isMyBullet && !RefereeOn(), BlastKind::Arc, true);
                break;
            }
            if (RefereeOn())
            {
                // 審判ありなら結果はサーバーが決める。パリィの受付中で盾が向いていそうなら、跳ね返しの合図を待つ(弾は消すだけ)。
                // そうでなければ見た目の爆発だけ先に出す(吹っ飛ばしはサーバーの合図で届く)
                const auto raw = rawPlayers.find(id);
                const bool maybeParry = (state.isParryWindow || (raw != rawPlayers.end() && raw->second.isParryWindow))
                    && ArcFacesShield(bullet.position, remoteCenter, state.rotY);
                if (!maybeParry) AddBlastFx(bullet.position, BalanceConfig::arcBlastRadius, BlastKind::Arc);
                break;
            }
        }

        // サーバーが審判をしている試合中は、当たった弾を見た目の上で消すだけ(結果はサーバーの合図で届く)
        if (RefereeOn())
        {
            break;
        }

        // 自分の弾が盾を持っている相手に当たったら、相手との往復時間 + ゆらぎ(上限 0.35秒。HitResultWaitSeconds)だけ結果を待つ(審判の「守る側への猶予」と同じ考え)。
        // 相手の画面で弾が届くのは片道分あと、そこで押したパリィの情報がここへ届くのはさらに片道分あとなので、
        // 今の時点で決めると、見た目どおりに押したパリィが間に合わない。待っている間は弾を消すだけにして、
        // 結果が出た時に手応えをまとめて出す
        // (陣営ではなく、相手が盾を持っているかで決める。銃を持っている相手は守れないので待たない)
        const float waitSeconds = (isMyBullet && state.heldWeapon == static_cast<int>(Player::Weapon::Shield)) ? HitResultWaitSeconds(id) : 0.0f;
        if (waitSeconds > 0.0f)
        {
            m_pendingHits.push_back({ bullet, id, remoteCenter, waitSeconds });
            break;
        }

        const auto raw = rawPlayers.find(id);
        hit = ApplyBulletHit(bullet, id, state, (raw != rawPlayers.end()) ? &raw->second : nullptr, remoteCenter);
        break;
    }
    return hit;
}

// 敵の曲射の弾が自分に当たったか。当たったら見た目の爆発だけ出して true(弾を消す)。
// 吹っ飛ばしは、撃った本人の画面(審判ありならサーバー)から合図で届く
bool GameScene::EnemyArcHitsMe(const Bullet& bullet, const Collision::BoundingSphere& bulletSphere)
{
    const SRT selfSrt = m_player->getSRT();
    // パリィの受付中に盾の正面で受けた曲射は爆発させず、CheckOneBullet の後の段(パリィの先出し)で跳ね返す
    const Vector3 selfCenter = SelfBodyCenter();
    const bool parryable = m_player->IsParryWindow() && ArcFacesShield(bullet.position, selfCenter, selfSrt.rot.y);
    if (!parryable && SphereHitsBody(bulletSphere, selfSrt.pos, selfSrt.rot.y, g_selfBodyScale))
    {
        AddBlastFx(bullet.position, BalanceConfig::arcBlastRadius, BlastKind::Arc);
        return true;
    }
    return false;
}

// 自分へ戻ってくる弾(練習ダミーの弾・審判なしの時に跳ね返ってきた自分の弾)が自分に当たったか。
// この2つは撃った人が「相手」の中にいないので、自分の画面で結果まで決める(ガード・パリィ・吹っ飛び)。
// 返すのは「この弾を消すか」(パリィで跳ね返した時は false)
bool GameScene::BulletHitsSelf(Bullet& bullet, const Collision::BoundingSphere& bulletSphere)
{
    bool hit = false;
    Vector3 selfPos = m_player->getSRT().pos;
    float selfRotY = m_player->getSRT().rot.y;
    const Vector3 selfCenter = SelfBodyCenter();
    const bool selfHit = SphereHitsBody(bulletSphere, selfPos, selfRotY, g_selfBodyScale);  // 体か頭の箱に触れたか

    const bool arcParry = IsArcBlastBullet(bullet) && m_player->IsParryWindow() && ArcFacesShield(bullet.position, selfCenter, selfRotY);  // 曲射をパリィで受けたか
    if (selfHit && IsArcBlastBullet(bullet) && !arcParry)
    {
        // 練習ダミーの曲射が自分に当たった: その場で爆発する(ダミーは敵なので、自分の%も増える。パリィで受けた時は下で跳ね返す)
        hit = true;
        Explode(bullet.position, BalanceConfig::arcBlastRadius, BalanceConfig::arcBlastAdd, BalanceConfig::arcBlastBase,
            -1, -1, true, BlastKind::Arc, true);
    }
    else if (selfHit)
    {
        hit = true;
        std::string outcome = "Hit";

        if (m_player->IsGuarding())  // ガードは盾を持っている時だけできる(陣営は問わない)
        {
            // 盾の正面から来たか: 体の正面(モデルの正面は -Z)と「体の真ん中から弾への向き」の内積が guardArcCosThreshold 以上
            Matrix4x4 defenderRotation = Matrix4x4::CreateFromYawPitchRoll(selfRotY, 0.0f, 0.0f);
            Vector3 defenderForward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, -1.0f), defenderRotation);

            Vector3 toBullet = bullet.position - selfCenter;
            if (toBullet.LengthSquared() > 0.0001f)
            {
                toBullet.Normalize();
                float facing = arcParry ? 1.0f : defenderForward.Dot(toBullet);  // 曲射は上で水平の向きを見て、正面と決めてある

                if (facing >= BalanceConfig::guardArcCosThreshold)
                {
                    if (m_player->IsParryWindow())
                    {
                        outcome = "Parry";
                        SpawnParryBurst(bullet.position);

                        // 相手の弾をパリィした時と同じく、盾の正面を面の向きにして弾を跳ね返し、飛ばし続ける(消さない)。
                        // 跳ね返ってきた弾をさらにパリィし返した場合も、撃った人の方へ向き直り続ける
                        ReflectBulletOffShield(bullet, defenderForward);

                        hit = false;
                    }
                    else
                    {
                        outcome = "Block";
                        // 合図を介さず、その場で自分の盾の耐久値を減らす(撃った人が相手の中にいないので、自分で決める)
                        m_player->ApplyShieldDamage(BalanceConfig::shieldBlockDamage);
                    }
                }
            }
        }

        if (outcome == "Hit")
        {
            // パリィ返しの弾(=自分が撃った弾が跳ね返ってきて自分に命中)ならパリィ返しの強い吹っ飛ばし(手柄は跳ね返した人)、
            // 練習ダミーの弾なら普通の弾の吹っ飛ばしにする
            Vector3 knockDir = bullet.velocity;  // 弾の進む向きへ吹っ飛ぶ
            const bool counter = bullet.isReflectedHoming && !bullet.fromPracticeDummy;
            KnockMe(knockDir,
                counter ? BalanceConfig::counterKnockAdd : BalanceConfig::bulletKnockAdd,
                counter ? BalanceConfig::counterKnockBase : BalanceConfig::bulletKnockBase,
                counter ? bullet.parriedById : -1,
                counter ? KnockCause::Counter : KnockCause::Shot);
        }

        if (outcome == "Parry")      { OnMyParry(); m_player->OnParrySuccess(); }
        else if (outcome == "Block")
        {
            ShowOutcomeBanner("ガード!", 1.0f, 0.85f, 0.2f);
            OnGuardImpact(false);
            KnockMe(bullet.velocity, 0.0f, BalanceConfig::bulletKnockBase * BalanceConfig::guardKnockScale, -1, KnockCause::Guard);  // ガードの上からも少し押される
        }
        else                          ShowOutcomeBanner("ヒット!", 1.0f, 0.3f, 0.3f);

        m_lastBulletHitName = bullet.fromPracticeDummy ? "練習ダミー" : "跳ね返った自分の弾";
        m_lastBulletOutcome = outcome;
    }
    return hit;
}

// 敵の弾が、パリィ受付中の自分の盾の正面に当たった瞬間の先出し(パリィが決まった印(空振りの待ち時間を付けない)と演出を先に出し、弾を跳ね返す)。
// 撃った人が敵(別の陣営で、観戦でない)の時だけ。盾の正面かは ApplyBulletHit と同じ決め方(曲射は水平の向きだけで見る)
void GameScene::PredictMyParry(Bullet& bullet, const Collision::BoundingSphere& bulletSphere, const std::unordered_map<int, PlayerState>& remotePlayers)
{
    const auto owner = remotePlayers.find(bullet.ownerId);
    const bool fromEnemy = (owner != remotePlayers.end()) && (owner->second.team != static_cast<int>(m_player->GetTeam()))
        && (owner->second.team != static_cast<int>(PlayerTeam::Neutral));
    if (fromEnemy)
    {
        const SRT selfSrt = m_player->getSRT();
        const Vector3 selfCenter = SelfBodyCenter();
        if (SphereHitsBody(bulletSphere, selfSrt.pos, selfSrt.rot.y, g_selfBodyScale))
        {
            const Vector3 defenderForward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, -1.0f), Matrix4x4::CreateFromYawPitchRoll(selfSrt.rot.y, 0.0f, 0.0f));
            Vector3 toBullet = bullet.position - selfCenter;
            if (toBullet.LengthSquared() > 0.0001f)
            {
                toBullet.Normalize();
                const bool front = IsArcBlastBullet(bullet) ? ArcFacesShield(bullet.position, selfCenter, selfSrt.rot.y)  // 曲射は水平の向きで見る
                                                         : (defenderForward.Dot(toBullet) >= BalanceConfig::guardArcCosThreshold);
                if (front)
                {
                    SpawnParryBurst(bullet.position);
                    ReflectBulletOffShield(bullet, defenderForward);  // 他の人の画面と同じく跳ね返す

                    m_player->OnParryLanded();
                    OnMyParry();
                    m_predictedParryTimer = 1.0f;  // 1秒以内に届くパリィの合図では、演出を出し直さない(ApplyParryEvents)
                    if (Tracing()) NetTrace::PredictedParry(m_myPlayerId, bullet.netId);  // 計測: 自分の画面ではパリィが決まって見えた
                }
            }
        }
    }
}

// 敵の弾が、自分の画面で自分に触れて見えたか。返すのは、消すかどうか(hit を受け取って、消す場合だけ true にして返す)
bool GameScene::MarkBulletTouchingMe(Bullet& bullet, const Collision::BoundingSphere& bulletSphere, bool isMyBullet, bool hit)
{
    // 当たりの判定には使わず、次の2つに使う:
    // ・サーバーが「当たって消えた」と決めた弾を、自分に届いた所で消す(すり抜けて後ろで消えて見えないように)
    // ・計測(--net-trace)の時は、触れて見えた瞬間を書く(当てられた本人の画面でも触れていたかを後で突き合わせる)
    const bool traceSelf = Tracing() && !bullet.tracedSelf;
    const bool goneHere = RefereeOn() && bullet.serverGone && !hit;
    if ((traceSelf || goneHere) && !isMyBullet && !bullet.fromPracticeDummy && !bullet.isReflectedHoming && m_player->IsAlive()
        && bullet.ownerTeam != static_cast<int>(m_player->GetTeam()))
    {
        const SRT selfSrt = m_player->getSRT();
        if (SphereHitsBody(bulletSphere, selfSrt.pos, selfSrt.rot.y, g_selfBodyScale))
        {
            if (traceSelf)
            {
                NetTrace::Seen(m_myPlayerId, bullet.netId, m_myPlayerId);
                bullet.tracedSelf = true;
            }
            if (goneHere) hit = true;  // 当たったと決まった弾は、自分に届いた所で消す
        }
    }
    return hit;
}

// 盾の正面(defenderForward)を鏡にして弾を跳ね返す(パリィ)。速さはそのまま、向きだけ反射させる。
// 跳ね返した弾は撃った人へ向き直りながら戻り(isReflectedHoming)、同じ盾にすぐ当たり直さないよう盾の前へ
// (普通の弾の半径 + 0.2m)押し出し、寿命を数え直す。審判の DecideBulletOnPlayer の跳ね返しと同じ式
// (押し出す長さだけ、審判は溜め撃ちなら溜め撃ちの半径を使う)。
// 相手の盾(ApplyBulletParry)・自分の盾(BulletHitsSelf)・パリィの先出し(PredictMyParry)の3か所から使う
void GameScene::ReflectBulletOffShield(Bullet& bullet, const Vector3& defenderForward)
{
    Vector3 incidentDir = bullet.velocity;     // 入ってきた向き
    const float speed = incidentDir.Length();  // 速さ(跳ね返しても変えない)
    incidentDir.Normalize();
    Vector3 reflectedDir = incidentDir - 2.0f * incidentDir.Dot(defenderForward) * defenderForward;  // 反射の式: r = d - 2(d・n)n
    reflectedDir.Normalize();
    bullet.velocity = reflectedDir * speed;
    bullet.isReflectedHoming = true;
    bullet.position += defenderForward * (m_bulletRadius + 0.2f);
    bullet.age = 0.0f;
}

// 自分の体の真ん中(足元 + 足元のずれ + 体の高さの半分)。盾の向きと弾の向きを比べる時に使う
Vector3 GameScene::SelfBodyCenter()
{
    return m_player->getSRT().pos + Vector3(0.0f, SelfGroundOffset() + SelfBounds().y * 0.5f, 0.0f);
}

// 曲射の弾が、盾の正面から来ているか(宣言の説明は GameScene.h)。
// 体の正面と「体の真ん中から弾への水平の向き」の内積が guardArcCosThreshold(0.5 なら左右60度ずつ)以上なら正面
bool GameScene::ArcFacesShield(const Vector3& bulletPos, const Vector3& center, float rotY)
{
    const Vector3 forward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, -1.0f), Matrix4x4::CreateFromYawPitchRoll(rotY, 0.0f, 0.0f));  // 盾の正面(水平)
    Vector3 to(bulletPos.x - center.x, 0.0f, bulletPos.z - center.z);  // 体の真ん中から弾への水平の向き
    if (to.LengthSquared() < 0.0001f) return true;  // 真上から落ちてきた
    to.Normalize();
    return forward.Dot(to) >= BalanceConfig::guardArcCosThreshold;
}

// 審判なしの時、弾が相手(id)に当たった結果を決める: パリィ(跳ね返す)・ブロック(盾を削る)・被弾(吹っ飛ばす)・曲射の爆発。
// state=結果を決めるのに使う相手の状態、raw=もう一方の状態(パリィ受付中かを両方で見る。無ければ nullptr)、
// remoteCenter=当たった時の相手の体の真ん中。当たった瞬間(BulletHitsRemotePlayers)と、結果を待ち終えた時(ResolvePendingHits)に呼ぶ。
// 返すのは「この弾を消すか」(パリィで跳ね返した時は false)
bool GameScene::ApplyBulletHit(Bullet& bullet, int id, const PlayerState& state, const PlayerState* raw, const Vector3& remoteCenter)
{
    const bool isMyBullet = (bullet.ownerId == m_myPlayerId);
    bool consumed = true;

    // 曲射: ガードでは防げず、パリィの受付中に盾の正面で受けた時だけ跳ね返せる。それ以外はその場で爆発する
    if (IsArcBlastBullet(bullet))
    {
        const bool arcParryWindow = state.isParryWindow || ((raw != nullptr) && raw->isParryWindow);  // パリィの受付中か
        if (!(arcParryWindow && ArcFacesShield(bullet.position, remoteCenter, state.rotY)))
        {
            Explode(bullet.position, BalanceConfig::arcBlastRadius, BalanceConfig::arcBlastAdd, BalanceConfig::arcBlastBase,
                bullet.ownerId, bullet.ownerTeam, isMyBullet && !RefereeOn(), BlastKind::Arc, true);
            m_lastBulletHitName = "プレイヤー" + std::to_string(id);
            m_lastBulletOutcome = "Blast";
            return true;
        }
        // パリィになる: 下の普通の弾と同じ跳ね返しへ進む(向きは水平で見たので、下でも正面とみなす)
    }
    const bool arcParry = IsArcBlastBullet(bullet);  // ここまで来た曲射はパリィになる

    // ガード中なら、パリィ/ブロック/素通しを判定する。
    // パリィ受付中かどうかは「補間で遅らせた状態」と「受信した一番新しい状態」の両方で見て、どちらかで受付中ならパリィにする
    // (審判の DecideBulletOnPlayer と同じく、守る側に寄せる)。遅らせた状態だけで見ると、受付を開いた直後に当たった弾が、
    // 守る側の画面ではパリィ、この画面ではブロックと食い違い、「PARRY! が出たのに回復しない(むしろ盾が減る)」ことになる
    const bool rawParry = (raw != nullptr) && raw->isGuarding && raw->isParryWindow;
    const bool parryWindow = state.isParryWindow || rawParry || arcParry;
    std::string outcome = "Hit";  // 結果: "Hit"(被弾)・"Block"・"Parry"
    // 両方の陣営が盾を持てるので、陣営ではなくガード中かどうかだけで見る(ガードの印は盾を持っている時だけ送られてくる)
    if (state.isGuarding || rawParry || arcParry)
    {
        // 弾が守る側の正面(左右 guardArcCosThreshold の範囲)から来ているか(モデルの正面は -Z なので、-Z を回して正面の向きを作る)
        Matrix4x4 defenderRotation = Matrix4x4::CreateFromYawPitchRoll(state.rotY, 0.0f, 0.0f);
        Vector3 defenderForward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, -1.0f), defenderRotation);

        Vector3 toBullet = bullet.position - remoteCenter;
        if (toBullet.LengthSquared() > 0.0001f)
        {
            toBullet.Normalize();
            float facing = arcParry ? 1.0f : defenderForward.Dot(toBullet);  // 曲射は上で水平の向きを見て、正面と決めてある

            if (facing >= BalanceConfig::guardArcCosThreshold)
            {
                if (parryWindow)
                {
                    outcome = "Parry";  // 耐久値消費なしで、弾を実際に弾き返す(消さない)
                    ApplyBulletParry(bullet, id, isMyBullet, defenderForward);
                    consumed = false;  // 弾を消さずに飛び続けさせる
                }
                else
                {
                    outcome = "Block";
                    ApplyBulletBlock(bullet, id, isMyBullet);
                }
            }
            else
            {
                printf("[Shield] ガード方向が合わずブロック失敗。プレイヤー%d に命中\n", id);
            }
        }
    }
    else
    {
        printf("[Bullet] プレイヤー%d に命中(ガードなし)\n", id);
    }

    // ガード無しで当たった(Parry/Block以外)場合は、当たった本人へ吹っ飛ばしの合図を送る(撃った本人の画面だけ)
    // (パリィ返しの弾が当たった場合はパリィ返しとして、溜め撃ちは重い一発として、より遠くへ吹っ飛ばす)
    if (outcome == "Hit" && isMyBullet)
    {
        QueueBulletHitKnock(bullet, id);
    }

    m_lastBulletHitName = "プレイヤー" + std::to_string(id);
    m_lastBulletOutcome = outcome;
    if (outcome == "Hit")
    {
        TriggerOneShot(id, 1);  // 当たった相手に、被弾のモーションを一瞬流す
    }
    if (outcome == "Hit" && !isMyBullet)
    {
        SoundManager::PlayAt(Se::Impact, bullet.position);  // 他の人どうしの被弾は、遠くの小さな音だけにする
    }
    if (isMyBullet)
    {
        OnMyBulletResult(outcome);  // 撃った本人にだけヒットマーカーを出す
    }
    return consumed;
}

// パリィ(ApplyBulletHit から呼ぶ): 盾の正面で弾き返し、撃った人へ戻るパリィ返しの弾にする。
// id=パリィした人、isMyBullet=自分が撃った弾か(自分の弾なら、パリィした本人へ合図を送る)、defenderForward=盾の正面の向き
void GameScene::ApplyBulletParry(Bullet& bullet, int id, bool isMyBullet, const Vector3& defenderForward)
{
    SpawnParryBurst(bullet.position);  // 当たった点の放射状の火花(全員の画面で出る)

    // 盾の正面方向を法線として弾の進行方向を反射させる。以後、毎刻み撃った人(ownerId)の今の位置へ
    // 向き直りながら飛ぶ(確実に当てるため)。反射直後に同じ相手へ再ヒットしないよう、盾の前へ少し押し出す
    ReflectBulletOffShield(bullet, defenderForward);
    bullet.parriedById = id;  // 結果を待っている間に相手が動くので、跳ね返した直後に同じ相手へ当たり直さないようにする

    SoundManager::PlayAt(Se::Parry, bullet.position);  // 弾かれた音(その場所から聞こえる)

    // パリィの合図を、パリィした本人へ送る(本人はこれで演出とご褒美を受け取る。無いと自分がパリィできたことに気づけない)
    if (isMyBullet)
    {
        QueueEvent(GameEventType::Parry, id, 0.0f);
        if (m_phase == GamePhase::Match)
        {
            m_matchStats[id].parries++;  // 合図は自分には戻らないので、自分の画面の戦績はここで数える
        }
    }

    printf("[Shield] パリィ成功! プレイヤー%d が弾を弾き返した(撃った人へ向かって飛ぶ)\n", id);
}

// ブロック(ApplyBulletHit から呼ぶ): 盾の耐久値を削り、ガードの上からも少しだけ押す(審判の DecideBulletOnPlayer のブロックと同じ数)。
// id=ブロックした人、isMyBullet=自分が撃った弾か(合図を送るのは撃った本人の画面だけ)
void GameScene::ApplyBulletBlock(const Bullet& bullet, int id, bool isMyBullet)
{
    // 溜め撃ちをガードで受けると、盾の耐久値を大きく(chargeShieldDamageMultiplier 倍)削る。
    // 削りきれば、守る側本人が盾破壊の合図を出す(盾破壊の演出・戦績・画面の知らせの欄(m_killLog)はその合図で動く)
    const bool charged = (bullet.kind == static_cast<int>(Player::ShotKind::Charged));
    const float shieldDamage = BalanceConfig::shieldBlockDamage * (charged ? BalanceConfig::chargeShieldDamageMultiplier : 1.0f);
    if (isMyBullet) QueueEvent(GameEventType::ShieldHit, id, shieldDamage);  // 守る側本人へ、盾の耐久を減らす量を知らせる
    // ガードの上からも少しだけ押す(ふっとび%は増えない。基本の距離 × guardKnockScale)
    if (isMyBullet)
    {
        const float base = charged ? BalanceConfig::chargedKnockBase : BalanceConfig::bulletKnockBase;
        QueueKnock(id, bullet.velocity, 0.0f, base * BalanceConfig::guardKnockScale, KnockCause::Guard);
    }
    if (!isMyBullet) SoundManager::PlayAt(Se::Block, bullet.position, 0.8f);  // 他の人どうしのブロック(自分の弾なら、下の当てた手応えの音にする)
    printf("[Shield] ブロック%s。プレイヤー%d の耐久値へ%.0fダメージ\n", charged ? "(溜め撃ち)" : "成功", id, shieldDamage);
}

// ガード無しで当たった自分の弾: 当たった本人(id)へ吹っ飛ばしの合図を送る(ApplyBulletHit から呼ぶ)。
// パリィ返しの弾はパリィ返しとして、溜め撃ちは重い一発として、より遠くへ吹っ飛ばす(審判の DecideBulletOnPlayer と同じ数)
void GameScene::QueueBulletHitKnock(const Bullet& bullet, int id)
{
    KnockCause cause = KnockCause::Shot;               // 何で当てたか
    float addPct = BalanceConfig::bulletKnockAdd;      // 増えるふっとび%
    float baseDist = BalanceConfig::bulletKnockBase;   // 基本の距離(ふっとび%が0の時に吹っ飛ぶ距離、m)
    if (bullet.isReflectedHoming)
    {
        cause = KnockCause::Counter;
        addPct = BalanceConfig::counterKnockAdd;
        baseDist = BalanceConfig::counterKnockBase;
    }
    else if (bullet.kind == static_cast<int>(Player::ShotKind::Charged))
    {
        cause = KnockCause::Charged;
        addPct = BalanceConfig::chargedKnockAdd;
        baseDist = BalanceConfig::chargedKnockBase;
    }
    QueueKnock(id, bullet.velocity, addPct, baseDist, cause);
}

// 審判なしの時、盾を持っている相手(targetId)に自分の弾が当たってから、結果を決めるまで待つ秒。
// = 相手との往復時間 + ゆらぎ(上限 0.35秒)。まだ往復時間を測れていない相手は 0(待たない)
float GameScene::HitResultWaitSeconds(int targetId) const
{
    constexpr float kMaxWaitSeconds = 0.35f;  // 一番悪い擬似遅延のプリセット(往復約310ms)が収まり、回線が極端に悪くても待ち続けない長さ
    for (const auto& latency : m_peerLatencies)
    {
        if (latency.playerId == targetId)
        {
            // 平均(直近10秒)だと、試合が始まって擬似遅延が効き始めた直後に実際より短くなるので、一番新しい往復時間を使う。
            // ゆらぎの分を足すのは、弾が届く瞬間ギリギリで押したパリィの情報が間に合うようにするため
            return std::clamp((latency.lastRttMs + latency.jitterMs) / 1000.0f, 0.0f, kMaxWaitSeconds);
        }
    }
    return 0.0f;  // まだ測れていない相手は待たない
}

// 結果を待っている自分の弾(m_pendingHits)の残り時間を減らし、待ち終えた物の結果を決める(ApplyBulletHit)。
// 毎フレーム update から呼ぶ。realSeconds=実際に過ぎた秒(倍速でも通信は速くならないので、実時間で数える)
void GameScene::ResolvePendingHits(float realSeconds)
{
    if (m_pendingHits.empty())
    {
        return;
    }

    const auto& remotePlayers = RemotePlayers();
    const auto rawPlayers = m_network.GetLatestRawRemotePlayers(m_myPlayerId);
    for (auto it = m_pendingHits.begin(); it != m_pendingHits.end(); )
    {
        it->remainingSeconds -= realSeconds;
        if (it->remainingSeconds > 0.0f)
        {
            ++it;
            continue;
        }

        // 待っている間に抜けた・落ちた相手には何も起こさない
        const auto state = remotePlayers.find(it->targetId);
        const auto raw = rawPlayers.find(it->targetId);
        if (state != remotePlayers.end() && raw != rawPlayers.end() && raw->second.isAlive)
        {
            Bullet bullet = it->bullet;
            // 待った後は、盾の向きも受信した一番新しい状態で見る(相手の画面で弾が届いた頃の向き。遅らせた状態だと、直前に盾を向けた分が反映されない)
            if (!ApplyBulletHit(bullet, it->targetId, raw->second, &state->second, it->targetCenter))
            {
                m_bullets.push_back(bullet);  // パリィになった弾は、当たった位置から跳ね返す
            }
        }
        it = m_pendingHits.erase(it);
    }
}

// 自分の弾の結果("Hit"・"Block"・"Parry")を、撃った本人の手応え(照準のヒットマーカーの色と音)にする。
// 審判なしなら ApplyBulletHit・撃ち落とし(CancelParriedBullets)から、審判ありなら届いた吹っ飛ばし・盾で受けた(ShieldHit → "Block")・
// パリィの合図から呼ぶ。F1 の手応えのタブのボタンからも呼ぶ(試し用)
void GameScene::OnMyBulletResult(const std::string& outcome)
{
    m_hitMarkerTimer = m_hitMarkerDuration;
    // ヒットマーカーの色(パリィ=緑・ブロック=黄・被弾=赤)と、当てた手応えの音(パリィされた時は、弾かれた場所から聞こえるパリィの音だけにする)
    if (outcome == "Parry")      m_hitMarkerColor = IM_COL32(90, 255, 110, 255);
    else if (outcome == "Block") { m_hitMarkerColor = IM_COL32(255, 215, 60, 255); SoundManager::Play(Se::BlockConfirm); }
    else                         { m_hitMarkerColor = IM_COL32(255, 70, 60, 255);  SoundManager::Play(Se::HitConfirm); }

    // 初めての人向けのヒント: 直線の弾が盾に3回止められたら、盾の上を越える曲射を教える
    // (曲射は銃の陣営だけの技なので、盾の陣営の弾が止められた分は数えない)
    if ((outcome == "Block" || outcome == "Parry") && m_player->CanUseGunSkills() && !m_player->IsArcMode())
    {
        if (++m_hintBlockedShots >= 3) ShowHint(HintId::GunArc);
    }
}

// 全部の弾を動かし、当たりを調べる。毎フレーム update から呼ぶ(deltaSeconds=倍速を掛けたこのフレームの秒)。
// 倍速で1フレームの進みが大きくなっても薄い壁や体をすり抜けないよう、1/60秒以下の刻みに分けて
// 「撃ち落とし → 向き直り・重力・移動 → 当たり」をくり返す(審判の StepBullets と同じ順)
void GameScene::StepBullets(float deltaSeconds)
{
    constexpr float kMaxStep = 1.0f / 60.0f;  // 1回に進める時間の上限(秒)。弾速20m/秒なら1回0.33m、3倍速でも同じ
    const int steps = std::max(1, static_cast<int>(std::ceil(deltaSeconds / kMaxStep)));
    const float stepSeconds = deltaSeconds / static_cast<float>(steps);

    // パリィ返しの弾の向かう先(撃った人の今の体の真ん中)。見つからなければfalse。
    // 審判の ChestOf と同じ考えの高さだが、ここはモデルの箱の高さの半分、審判は BalanceConfig の背丈で出すので、少し違うことがある
    const auto& remotePlayersForHoming = RemotePlayers();
    auto homingTarget = [&](const Bullet& bullet, Vector3& outPos)
        {
            if (bullet.fromPracticeDummy)
            {
                outPos = m_practiceDummyPos + Vector3(0.0f, SelfGroundOffset() + SelfBounds().y * 0.5f, 0.0f);  // ダミーは動かない。自分のモデルを流用しているので、高さも自分の体で見る
                return true;
            }
            if (bullet.ownerId == m_myPlayerId)
            {
                outPos = m_player->getSRT().pos + Vector3(0.0f, SelfGroundOffset() + SelfBounds().y * 0.5f, 0.0f);
                return true;
            }
            auto found = remotePlayersForHoming.find(bullet.ownerId);
            if (found == remotePlayersForHoming.end())
            {
                return false;
            }
            const PlayerState& s = found->second;
            outPos = Vector3(s.posX, s.posY + RemoteGroundOffset(s) + RemoteBounds(s).y * 0.5f, s.posZ);
            return true;
        };

    for (int step = 0; step < steps; ++step)
    {
        CancelParriedBullets(stepSeconds);  // 相殺は移動の前に、この刻みの動きで判定する

        for (auto& bullet : m_bullets)
        {
            // パリィ返しの弾は、移動の前に撃った人の方へ向き直る(速さは保ったまま、向きだけ直す)
            Vector3 targetPos;
            if (bullet.isReflectedHoming && homingTarget(bullet, targetPos))
            {
                Vector3 dir = targetPos - bullet.position;
                if (dir.LengthSquared() > 0.0001f)
                {
                    dir.Normalize();
                    bullet.velocity = dir * bullet.velocity.Length();
                }
            }

            // 曲射の弾は重力で落ちる(パリィで跳ね返された後は、向きを毎回直すので落とさない)
            if (bullet.kind == static_cast<int>(Player::ShotKind::Arc) && !bullet.isReflectedHoming)
            {
                bullet.velocity.y -= BalanceConfig::arcGravity * stepSeconds;
            }

            bullet.position += bullet.velocity * stepSeconds;
            bullet.age += stepSeconds;
            if (bullet.serverGone) bullet.goneTimer -= stepSeconds;  // サーバーが消えたと決めた弾は、少し飛んだら消す
        }

        CheckBulletCollisions();  // 地形・爆弾積み木・プレイヤーとの当たり。当たった弾はここで消える
    }
}

// 撃ち落とし(相殺): パリィ返しの弾と、跳ね返されていない弾(普通・溜め撃ち・曲射。だれが撃った物でも)が、
// この刻み(deltaSeconds 秒)の間に parryCancelRadius(m)より近づいたら、両方消す。審判の StepBullets の撃ち落としと同じ式。
// 戻ってきた弾を撃ち返して身を守れるようにするため。自分の弾が撃ち落とした時は、ヒットマーカーを出す
void GameScene::CancelParriedBullets(float deltaSeconds)
{
    const float radius = BalanceConfig::parryCancelRadius;
    std::vector<bool> removed(m_bullets.size(), false);  // 消す弾の印(m_bullets と同じ並び)
    bool any = false;

    for (size_t i = 0; i < m_bullets.size(); ++i)
    {
        const Bullet& parried = m_bullets[i];
        // 撃ち落とされるのは、パリィで跳ね返されて撃った人へ戻っていく弾だけ(練習ダミーの弾はダミーへ戻るので対象外)
        if (removed[i] || !parried.isReflectedHoming || parried.fromPracticeDummy) continue;

        for (size_t j = 0; j < m_bullets.size(); ++j)
        {
            const Bullet& shot = m_bullets[j];
            // 撃ち落とす側は、跳ね返されていない弾(跳ね返された弾どうし・ダミーの弾は対象外)
            if (j == i || removed[j] || shot.isReflectedHoming || shot.fromPracticeDummy) continue;

            // この刻みの間に一番近づく瞬間の距離。2つの弾の差 p と速さの差 v から、一番近づく時刻 t = -p·v / |v|²(0〜刻みに収める)を求め、
            // その時の距離 |p + v·t| で見る
            const Vector3 p = parried.position - shot.position;
            const Vector3 v = parried.velocity - shot.velocity;
            const float vv = v.Dot(v);
            const float t = (vv > 1e-6f) ? std::clamp(-p.Dot(v) / vv, 0.0f, deltaSeconds) : 0.0f;
            if ((p + v * t).LengthSquared() > radius * radius) continue;

            removed[i] = removed[j] = true;
            any = true;

            // 弾がぶつかった所で小さく弾ける(全員の画面で出る)。14粒を横に一周、少し上向きに散らす
            const Vector3 at = parried.position + parried.velocity * t;
            for (int k = 0; k < 14; ++k)
            {
                const float a = static_cast<float>(k) / 14.0f * DirectX::XM_2PI;
                CParticle particle;
                particle.Init(at, Vector3(std::cos(a) * 4.0f, 1.5f + (k % 3), std::sin(a) * 4.0f), 0.35f,
                    Color(1.0f, 0.95f, 0.5f, 1.0f), Color(1.0f, 0.6f, 0.2f, 0.0f), 3.0f, 6.0f);
                m_particles.push_back(particle);
            }

            // 撃ち落とした本人にはヒットマーカーだけ出す(文字の表示は出さない)
            if (shot.ownerId == m_myPlayerId)
            {
                OnMyBulletResult("Block");
            }
            break;
        }
    }

    if (!any) return;
    // 印の付いた弾を消す(remove_if は前から順に1回ずつ呼ぶので、idx で m_bullets の番号を数える)
    size_t idx = 0;
    m_bullets.erase(
        std::remove_if(m_bullets.begin(), m_bullets.end(), [&](const Bullet&) { return removed[idx++]; }),
        m_bullets.end());
}

// 他の人が撃った弾を、自分の画面にも出す。届いた発射の合図(Fire)ごとに、撃った人と同じ式で弾を作る。
// 毎フレーム、届いた合図を反映する所(ApplyReceivedEvents)から呼ぶ
void GameScene::SpawnRemoteBullets()
{
    // そのフェーズでは見えない相手(練習していない相手・ロビーメニュー中など)の弾は無視する。
    // 合図には状態が乗っていないので、撃った人の受信した一番新しい状態で判断する(まだ状態が届いていない相手の弾も無視する)
    const auto senders = m_network.GetLatestRawRemotePlayers(m_myPlayerId);
    for (const auto& fired : m_network.GetAndClearFireEvents())
    {
        const auto sender = senders.find(fired.senderId);
        if (sender == senders.end() || !ShouldShowRemotePlayer(sender->second))
        {
            continue;
        }
        Bullet bullet{};
        bullet.position = Vector3(fired.originX, fired.originY, fired.originZ);
        bullet.kind = std::clamp(fired.shotKind, 0, 2);  // 弾の種類(知らない番号が来ても普通の弾として扱う範囲に収める)
        bullet.velocity = InitialBulletVelocity(bullet.kind, Vector3(fired.dirX, fired.dirY, fired.dirZ));
        bullet.ownerId = fired.senderId;  // 撃った人のID(撃った本人の画面かの見分けと、パリィ返しの弾が戻る先に使う)
        bullet.ownerTeam = sender->second.team;  // 撃った人の陣営(味方に当てない判定に使う)
        if (fired.targetId >= 0) bullet.netId = Pgs::Referee::BulletNetId(fired.senderId, fired.targetId);  // 弾の番号(合図の targetId は通し番号。無い時は -1 のまま)
        // 審判ありの試合中は、撃った人の片道の遅れ(サーバーが合図の damage に秒で書き込む)+自分の片道の遅れ(往復時間 ms の半分)ぶん、
        // 弾を先へ進めてから飛ばす(上限 0.3秒。1/120秒ずつ、重力も審判の先送りと同じ式で)。
        // サーバーの審判の弾と同じ所に見えるようにして、「当たっていないのに当たった」「当たったのに外れた」と見える差を減らす
        if (RefereeOn())
        {
            float lead = std::clamp(fired.damage + static_cast<float>(m_serverLatency.rttMs) / 2000.0f, 0.0f, 0.3f);  // 先へ進める秒
            while (lead > 0.0f)
            {
                const float dt = std::min(lead, 1.0f / 120.0f);
                lead -= dt;
                if (bullet.kind == static_cast<int>(Player::ShotKind::Arc)) bullet.velocity.y -= BalanceConfig::arcGravity * dt;
                bullet.position += bullet.velocity * dt;
                bullet.age += dt;
            }
        }
        m_bullets.push_back(bullet);
        // 他の人の発射の音は、撃った場所から少し小さめに鳴らす(自分の音と聞き分けられるように)
        SoundManager::PlayAt(ShotSound(bullet.kind), bullet.position, 0.45f);
    }
}

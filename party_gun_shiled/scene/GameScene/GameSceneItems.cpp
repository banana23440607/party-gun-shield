// GameSceneの部品: アイテム。床にアイテムを出す(審判なしの時のホスト)・触れたら拾う・効き目の残り時間・スターの吹っ飛ばし・
// 置いてあるアイテムの3Dの見た目・拾った瞬間の演出と、画面の下の残り時間のゲージを受け持つ。
// 審判ありの時は、出す・拾う・スターの当たりはサーバーが決め、届いた合図(GameSceneProps など)からここの関数を使う。
// GameSceneのメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../system/GameSystems/ItemLook.h"         // 置いてあるアイテムの形

using namespace GameSceneHelpers;

// アイテムの種類(ItemKind の番号)から、画面に出す名前を返す。名前の札・拾った演出・残り時間のゲージで使う。
// コードの名前(ItemKind)は画面の名前に合わせてある(Dumbbell=ダンベル、Jumbo=ジャンボ)
const char* GameScene::ItemName(int kind)
{
    switch (kind)
    {
    case 0:  return "ダンベル";  // ItemKind::Dumbbell。吹っ飛ばす力が強くなる
    case 1:  return "じしゃく";
    case 2:  return "ジャンボ";  // ItemKind::Jumbo。体が大きくなる
    case 3:  return "スニーカー";
    case 4:  return "スター";
    case 5:  return "ばんそうこう";
    default: return "?";
    }
}

// アイテムの種類の色(ImGui の色。alpha=不透明度 0〜255)。名前の札・ゲージ・紙吹雪・足元の輪の色に使う
unsigned int GameScene::ItemColor(int kind, int alpha)
{
    switch (kind)
    {
    case 0:  return IM_COL32(255, 96, 96, alpha);    // ダンベル: 赤
    case 1:  return IM_COL32(150, 120, 255, alpha);  // じしゃく: 紫
    case 2:  return IM_COL32(110, 215, 120, alpha);  // ジャンボ: 緑
    case 3:  return IM_COL32(80, 190, 255, alpha);   // スニーカー: 水色
    case 4:  return IM_COL32(255, 210, 50, alpha);   // スター: 金色
    case 5:  return IM_COL32(255, 160, 190, alpha);  // ばんそうこう: ピンク
    default: return IM_COL32(255, 255, 255, alpha);
    }
}

// 今効いている自分のアイテムを、状態の weaponFlags のビット(WeaponFlag::Dumbbell・Jumbo・Sneaker・Star)にして返す。
// 毎フレーム、状態を送る時(SendMyState)と、自分のアイテムの光を描く時に使う。ばんそうこうは効き続けないので入らない
int GameScene::MyItemFlags() const
{
    return (HasMyItem(ItemKind::Dumbbell) ? WeaponFlag::Dumbbell : 0) | (HasMyItem(ItemKind::Jumbo) ? WeaponFlag::Jumbo : 0)
         | (HasMyItem(ItemKind::Sneaker) ? WeaponFlag::Sneaker : 0) | (HasMyItem(ItemKind::Star) ? WeaponFlag::Star : 0);
}

// 自分のアイテムの効き目を全部切る(残り時間を0にする)。落ちた時と、試合・練習の始まり(ResetProps)に呼ぶ
void GameScene::ClearMyItems()
{
    for (float& t : m_myItemTimers) t = 0.0f;
}

// アイテムが効いている時間(秒)。スターは強いので短く(starDuration)、ほかは itemDuration
float GameScene::ItemDurationOf(int kind)
{
    return (kind == static_cast<int>(ItemKind::Star)) ? BalanceConfig::starDuration : BalanceConfig::itemDuration;  // スターは強いので短い
}

// 拾ったアイテムの効き目を受け取る(kind=ItemKind の番号)。自分で拾った時と、審判から拾った合図が届いた時に呼ぶ。
// ばんそうこうはその場でふっとび%を減らすだけで、今効いているアイテムはそのまま。
// それ以外は、その種類の残り時間を満タンにする。種類ごとに時間を持つので、別の種類と重ねて効く
void GameScene::ApplyItemPickup(int kind)
{
    if (kind == static_cast<int>(ItemKind::Bandage))
    {
        m_player->ReduceKnockPct(m_player->GetKnockPct() * BalanceConfig::bandageHealRatio);
    }
    else if (kind >= 0 && kind < static_cast<int>(ItemKind::Count))
    {
        m_myItemTimers[kind] = ItemDurationOf(kind);
    }
    StartItemPickupFx(kind);  // 音・振動・画面の演出
}

// アイテムを拾った瞬間の演出を始める(音・パッドの振動・画面の演出・紙吹雪)。
// 名前を出すだけでは何が起きたか分かりにくいので、画面全体で拾ったことと効き目を知らせる
void GameScene::StartItemPickupFx(int kind)
{
    SoundManager::Play(Se::Pickup);
    PadRumble(0.3f, 0.7f, 0.15f);
    m_itemFxKind = kind;
    m_itemFxTime = 0.0f;
    // 紙吹雪: 画面の真ん中の少し上(横0.5・縦0.38。画面の割合)から、アイテムの色と白・クリーム・レモン色の60枚を少し上向きに吹き出す
    const unsigned int colors[] = { ItemColor(kind, 255), ItemColor(kind, 255), PopUI::Cream, PopUI::Lemon, PopUI::White };
    for (int i = 0; i < 60; i++)
    {
        const float a = Random::Float01() * 6.2832f;            // 飛び出す向き
        const float sp = 0.25f + Random::Float01() * 0.55f;     // 速さ(画面の割合/秒)
        m_itemConfetti.push_back({ 0.5f, 0.38f, std::cos(a) * sp, std::sin(a) * sp - 0.35f, Random::Float01() * 6.28f, (Random::Float01() - 0.5f) * 14.0f,
                                   1.6f + Random::Float01() * 0.8f, colors[Random::Int(5)] });
    }
}

// アイテムの毎フレームの処理(update から呼ぶ。deltaSeconds=このフレームの経過秒)。
// 「演出 → 効き目の時間 → ホストが出す → 拾う → スター」の順に進める。部品はこの下に同じ順で並ぶ
void GameScene::UpdateItems(float deltaSeconds)
{
    UpdateItemPickupFx(deltaSeconds);  // 拾った瞬間の演出と紙吹雪を進める
    TickItemTimers(deltaSeconds);      // 自分のアイテムの効き目の時間・置いてあるアイテムの寿命

    if (m_phase != GamePhase::Match || m_matchOver)
    {
        return;  // アイテムは試合中だけ
    }

    SpawnItemsAsHost(deltaSeconds);    // ホスト: 決まった間隔で、空いている場所にアイテムを出す

    if (!m_player->IsAlive() || m_player->GetTeam() == PlayerTeam::Neutral)
    {
        return;  // 落ちている間と観戦の人は拾わない
    }

    PickUpTouchedItem();               // 拾う: 自分がアイテムに触れたら
    UpdateStarKnock(deltaSeconds);     // スター: 触れた敵を吹っ飛ばす
}

// 拾った瞬間の演出を進める。紙吹雪は落ちながら空気の抵抗で横の動きが止まり、ひらひら落ちる。
// 紙吹雪の位置・速さは画面の割合(0〜1、下が +y)で持つ
void GameScene::UpdateItemPickupFx(float deltaSeconds)
{
    // 演出の経過秒。2秒で終わり、-1(演出なし)に戻す
    if (m_itemFxTime >= 0.0f)
    {
        m_itemFxTime += deltaSeconds;
        if (m_itemFxTime > 2.0f) m_itemFxTime = -1.0f;
    }
    for (auto& c : m_itemConfetti)
    {
        c.vy += 0.9f * deltaSeconds;                                        // 落ちる
        c.vx -= c.vx * std::min(1.0f, 1.6f * deltaSeconds);                 // 空気の抵抗
        if (c.vy > 0.15f) c.vy -= (c.vy - 0.15f) * std::min(1.0f, 3.0f * deltaSeconds);  // ひらひら落ちる速さで頭打ち
        c.x += (c.vx + std::sin(c.rot * 0.7f) * 0.03f) * deltaSeconds;  // 回る角度に合わせて少し左右に揺らす
        c.y += c.vy * deltaSeconds;
        c.rot += c.spin * deltaSeconds;
        c.life -= deltaSeconds;
    }
    m_itemConfetti.erase(std::remove_if(m_itemConfetti.begin(), m_itemConfetti.end(),
        [](const ItemConfetti& c) { return c.life <= 0.0f || c.y > 1.1f; }), m_itemConfetti.end());  // 寿命が尽きたか、画面の下へ出た物を消す
}

// 自分のアイテムの効き目の時間(種類ごとに減らす)と、誰も拾わなかったアイテムの寿命を進める。
// 試合中かどうかに関わらず、毎フレーム進める
void GameScene::TickItemTimers(float deltaSeconds)
{
    for (float& t : m_myItemTimers) t = std::max(0.0f, t - deltaSeconds);
    m_selfBodyScale = HasMyItem(ItemKind::Jumbo) ? BalanceConfig::jumboScale : 1.0f;  // ジャンボの間だけ体を jumboScale 倍にする
    g_selfBodyScale = m_selfBodyScale;  // 当たり判定(SelfBounds)にも掛ける

    // 誰も拾わなかったアイテムは、itemLifeTime 秒たったら消える
    for (auto& item : m_fieldItems) item.age += deltaSeconds;
    m_fieldItems.erase(std::remove_if(m_fieldItems.begin(), m_fieldItems.end(),
        [](const FieldItem& item) { return item.age >= BalanceConfig::itemLifeTime; }), m_fieldItems.end());
}

// ホスト: itemSpawnInterval 秒ごとに、アイテムを置く場所(MapLayout::ItemSpots)のうち空いている所へ1つ出し、
// ItemSpawn の合図で全員へ知らせる。置いてある数が itemMaxActive に達していれば出さない。
// 審判ありならサーバーが出すので、ここは審判なしの時のホストだけ
void GameScene::SpawnItemsAsHost(float deltaSeconds)
{
    if (!IsLocalHost() || RefereeOn()) return;
    m_itemSpawnTimer -= deltaSeconds;
    if (m_itemSpawnTimer <= 0.0f)
    {
        m_itemSpawnTimer = BalanceConfig::itemSpawnInterval;
        const auto& spots = MapLayout::ItemSpots();
        if (static_cast<float>(m_fieldItems.size()) < BalanceConfig::itemMaxActive && !spots.empty())
        {
            std::vector<int> free;  // まだアイテムが置いていない場所(置いてある物から水平に1.5m以内なら使用中とみなす)
            for (int i = 0; i < static_cast<int>(spots.size()); i++)
            {
                bool used = false;
                for (const auto& item : m_fieldItems)
                {
                    if (Vector3(item.pos.x - spots[i].x, 0.0f, item.pos.z - spots[i].z).Length() < 1.5f) used = true;
                }
                if (!used) free.push_back(i);
            }
            if (!free.empty())
            {
                FieldItem item{};
                item.uid = m_myPlayerId * 10000 + (++m_itemSerial % 10000);  // 全員で同じ物を指す番号(ホストのIDを頭に付け、ほかの人の番号と重ならないようにする)
                item.kind = BalanceConfig::PickItemKind(Random::UInt());  // 種類ごとの出る割合はサーバーの審判と同じ(じしゃくは出さない)
                item.pos = spots[free[Random::Int(static_cast<int>(free.size()))]];
                item.age = 0.0f;
                m_fieldItems.push_back(item);
                GameEventPacket ev{};
                ev.senderId = m_myPlayerId;
                ev.type = static_cast<int>(GameEventType::ItemSpawn);
                ev.targetId = item.uid;
                ev.originX = item.pos.x;
                ev.originY = item.pos.y;
                ev.originZ = item.pos.z;
                ev.shotKind = item.kind;
                m_pendingEvents.push_back(ev);
            }
        }
    }
}

// 拾う: 自分がアイテムに触れたら、効き目を受け取り、ItemPickup の合図で全員へ知らせる(今効いているアイテムと重ねて効く)。
// 1フレームに拾うのは1つだけ。審判ありなら拾ったかはサーバーが決めて合図で届くので、ここでは何もしない
void GameScene::PickUpTouchedItem()
{
    const Vector3 pos = m_player->getSRT().pos;
    for (auto it = m_fieldItems.begin(); it != m_fieldItems.end() && !RefereeOn(); ++it)
    {
        // 触れた: 水平の距離が1.2m以内で、足元が高さ2m以下(高く跳んでいる時は拾わない)
        if (Vector3(it->pos.x - pos.x, 0.0f, it->pos.z - pos.z).Length() > 1.2f || pos.y > 2.0f) continue;
        GameEventPacket ev{};
        ev.senderId = m_myPlayerId;
        ev.type = static_cast<int>(GameEventType::ItemPickup);
        ev.targetId = it->uid;
        ev.shotKind = it->kind;
        m_pendingEvents.push_back(ev);
        ApplyItemPickup(it->kind);  // 効き目を受け取り、音・振動・画面の演出
        m_fieldItems.erase(it);
        break;  // erase で it が使えなくなるので、ここで抜ける
    }
}

// スター: 触れた敵を突進のように吹っ飛ばす(ふっとび%を starKnockAdd 増やし、基本の距離 starKnockBase m。QueueKnock でダンベル・守る側の補正も掛かる)。
// 審判ありならサーバーが決めるので、ここは審判なしの時だけ。同じ相手には0.6秒に1回まで(触れ続けても毎フレーム当てない)
void GameScene::UpdateStarKnock(float deltaSeconds)
{
    const Vector3 pos = m_player->getSRT().pos;  // 自分の足元
    for (auto& [id, cd] : m_starHitCooldown) cd = std::max(0.0f, cd - deltaSeconds);
    if (HasMyItem(ItemKind::Star) && !RefereeOn() && m_player->IsAlive())
    {
        const int myTeam = static_cast<int>(m_player->GetTeam());
        const float myRadius = std::max(SelfBounds().x, SelfBounds().z) * 0.5f;  // 自分の体を円とみた半径(m)
        for (const auto& [id, s] : RemotePlayers())
        {
            // 敵の陣営で、生きていて、この画面に出ている人だけ
            if (s.team == myTeam || s.team == static_cast<int>(PlayerTeam::Neutral) || !s.isAlive || !ShouldShowRemotePlayer(s)) continue;
            auto cd = m_starHitCooldown.find(id);
            if (cd != m_starHitCooldown.end() && cd->second > 0.0f) continue;
            // 触れた: 水平の距離が、2人の半径の和 + 0.3m(少し手前から当てる)以内
            Vector3 to(s.posX - pos.x, 0.0f, s.posZ - pos.z);
            const float d = to.Length();
            const float reach = myRadius + std::max(RemoteBounds(s).x, RemoteBounds(s).z) * 0.5f + 0.3f;
            if (d > reach) continue;
            // 自分から相手へ向けて吹っ飛ばす(真上に重なっている時は +Z へ)。原因は突進と同じ扱い
            QueueKnock(id, (d > 0.01f) ? to / d : Vector3(0.0f, 0.0f, 1.0f), BalanceConfig::starKnockAdd, BalanceConfig::starKnockBase, KnockCause::Tackle);
            m_starHitCooldown[id] = 0.6f;
        }
    }
}

// 置いてあるアイテムを3Dで描く(毎フレーム、ゲームの画面を描く時に呼ぶ)。
// 種類ごとの形(ItemLook: ダンベル・牛乳びん・スニーカー・スター・ばんそうこう)が浮いて回り、足元に同じ色の輪を出す
void GameScene::DrawItems()
{
    if (!m_bulletRenderer || !m_blobShadowRenderer) return;
    const float now = static_cast<float>(ImGui::GetTime());

    for (const auto& item : m_fieldItems)
    {
        // 種類の色を、ImGui の色(0〜255 の4つを詰めた物)から 0〜1 の RGB に戻す
        const ImU32 c = ItemColor(item.kind, 255);
        const float r = ((c >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f;
        const float g = ((c >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f;
        const float b = ((c >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f;
        const float fade = std::clamp((BalanceConfig::itemLifeTime - item.age) / 3.0f, 0.0f, 1.0f);  // 消える前の3秒で点滅
        const float blink = (fade < 1.0f) ? (0.5f + 0.5f * std::sin(now * 16.0f)) : 1.0f;
        // アイテムの形。ふわふわ上下しながら、くるくる回る(uid で上下と向きをずらし、並んだ物がそろって動かないようにする)
        const Vector3 center = item.pos + Vector3(0.0f, 1.0f + 0.15f * std::sin(now * 3.0f + static_cast<float>(item.uid)), 0.0f);  // 浮いている真ん中
        const float yaw = now * 1.6f + static_cast<float>(item.uid);  // 回る向き
        ItemLook::Draw(item.kind, center, yaw, 0.15f * blink, Color(r, g, b, 1.0f));

        // 足元の輪: 丸い影の板を、種類の色の半透明にして、少し大きさを揺らしながら床の少し上に描く
        MATERIAL m{};
        m.Diffuse = Color(r, g, b, 1.0f);
        m.Ambient = m.Diffuse;
        m.TextureEnable = FALSE;
        Matrix4x4 world;
        Renderer::SetDepthReadOnly();  // 半透明なので、奥行きは読むだけで書かない
        m.Diffuse = Color(r, g, b, 0.45f);
        m.Emission = Color(r * 0.5f, g * 0.5f, b * 0.5f, 1.0f);
        m_itemRingMaterial.SetMaterial(m);
        m_itemRingMaterial.SetGPU();
        SRT ring{};
        ring.pos = item.pos + Vector3(0.0f, 0.12f, 0.0f);
        const float rr = 0.8f + 0.1f * std::sin(now * 4.0f);
        ring.scale = Vector3(rr, 1.0f, rr);
        world = ring.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        m_blobShadowRenderer->Draw();
        Renderer::SetDepthEnable(true);
    }
}

// アイテムの画面(2D)の表示。毎フレーム、名前の札などと一緒に dl(画面の一番手前に描く ImGui の描き込み先)へ描く。
// 「名前の札 → 拾った瞬間 → 紙吹雪 → 自分のアイテムのゲージ」の順に重ねる。部品はこの下に同じ順で並ぶ
void GameScene::DrawItemOverlay(ImDrawList* dl)
{
    ImFont* font = ImGui::GetFont();
    const float W = ImGui::GetIO().DisplaySize.x;
    const float H = ImGui::GetIO().DisplaySize.y;

    DrawItemNameTags(dl, font, W, H);      // 置いてあるアイテムの上の名前の札
    DrawItemPickupFx(dl, font, W, H);      // 拾った瞬間の演出(画面のふち・名前・説明)
    DrawItemConfetti(dl, W, H);            // 紙吹雪
    DrawMyItemGauges(dl, font, W, H);      // 自分のアイテムの残り時間のゲージ
}

// 置いてあるアイテムの上に、名前の札を出す(何が拾えるか分かるように)
void GameScene::DrawItemNameTags(ImDrawList* dl, ImFont* font, float W, float H)
{
    const Matrix4x4 viewProj = m_camera.GetViewMatrix() * m_camera.GetProjMatrix();
    for (const auto& item : m_fieldItems)
    {
        // アイテムの1.75m上を画面の位置へ写す。カメラの後ろ(w がほぼ0以下)なら出さない
        const Vector3 at = item.pos + Vector3(0.0f, 1.75f, 0.0f);
        const Vector4 clip = Vector4::Transform(Vector4(at.x, at.y, at.z, 1.0f), viewProj);
        if (clip.w <= 0.05f) continue;
        const float sx = (clip.x / clip.w * 0.5f + 0.5f) * W;
        const float sy = (0.5f - clip.y / clip.w * 0.5f) * H;
        // 文字の大きさは、遠いほど小さく(カメラからの距離 w に反比例。ふつうの0.7〜1.2倍に収める)
        const float fs = ImGui::GetFontSize() * std::clamp(14.0f / std::max(4.0f, clip.w), 0.7f, 1.2f);
        const char* name = ItemName(item.kind);
        const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, name);
        PopUI::PillCentered(dl, font, fs, ImVec2(sx, sy), ItemColor(item.kind, 255), PopUI::Cream, name);  // アイテムの色の丸い札
    }
}

// 拾った瞬間の演出: 画面のふちが光り、名前が大きくぽんと出て、その下に何が起きるかの説明。m_itemFxTime(経過秒)で進める
void GameScene::DrawItemPickupFx(ImDrawList* dl, ImFont* font, float W, float H)
{
    if (m_itemFxTime < 0.0f) return;
    const float t = m_itemFxTime;
    const ImU32 itemCol = ItemColor(m_itemFxKind, 255);
    // 1) 画面のふちがアイテムの色でパッと光る(0.6秒で消える)
    if (t < 0.6f)
    {
        const int a = static_cast<int>(200.0f * (1.0f - t / 0.6f));
        const ImU32 edge = (itemCol & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT);
        const ImU32 clear = itemCol & ~IM_COL32_A_MASK;
        const float band = H * 0.16f;  // 光る帯の太さ
        dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W, band), edge, edge, clear, clear);              // 上
        dl->AddRectFilledMultiColor(ImVec2(0, H - band), ImVec2(W, H), clear, clear, edge, edge);          // 下
        dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(band, H), edge, clear, clear, edge);              // 左
        dl->AddRectFilledMultiColor(ImVec2(W - band, 0), ImVec2(W, H), clear, edge, edge, clear);          // 右
    }
    // 2) 名前が大きくぽんと出て(少し大きくなってから戻る)、その下に何が起きるかの説明。最後の0.4秒で薄くなる
    // pop は0.28秒で0→1。overshoot は 0 から始まり、1を少し越えてから1に落ち着く(ease-out-back の形の式)
    const float pop = std::clamp(t / 0.28f, 0.0f, 1.0f);
    const float overshoot = 1.0f + 2.7f * std::pow(pop - 1.0f, 3.0f) + 1.7f * std::pow(pop - 1.0f, 2.0f);
    const float alpha = (t < 1.6f) ? 1.0f : std::max(0.0f, 1.0f - (t - 1.6f) / 0.4f);
    const float nameSize = ImGui::GetFontSize() * 3.2f * overshoot;
    if (nameSize > 2.0f)
    {
        PopUI::StickerTextCentered(dl, font, nameSize, ImVec2(W * 0.5f, H * 0.33f), itemCol, (std::string(ItemName(m_itemFxKind)) + "!").c_str(), alpha);
    }
    char desc[96];
    ItemPickupDescription(m_itemFxKind, desc, sizeof(desc));  // 何が起きるかの説明
    if (t > 0.15f)
    {
        PopUI::PillCentered(dl, font, ImGui::GetFontSize() * 1.25f, ImVec2(W * 0.5f, H * 0.33f + ImGui::GetFontSize() * 2.6f),
            itemCol, PopUI::Cream, desc, alpha);
    }
}

// 拾った時に何が起きるかの説明の文を desc(大きさ size)へ書く(種類ごと。秒数・倍率は BalanceConfig の調整値から)。
// 最後の else は、今は出さないじしゃくの説明
void GameScene::ItemPickupDescription(int kind, char* desc, size_t size)
{
    if (kind == static_cast<int>(ItemKind::Dumbbell))
        snprintf(desc, size, "%.0f秒間  ふっとばす力 %.1f倍!", BalanceConfig::itemDuration, BalanceConfig::dumbbellKnockMul);
    else if (kind == static_cast<int>(ItemKind::Jumbo))
        snprintf(desc, size, "%.0f秒間  体が大きく重い! 突進も強い", BalanceConfig::itemDuration);
    else if (kind == static_cast<int>(ItemKind::Sneaker))
        snprintf(desc, size, "%.0f秒間  足が速い! ダッシュし放題", BalanceConfig::itemDuration);
    else if (kind == static_cast<int>(ItemKind::Star))
        snprintf(desc, size, "%.0f秒間  無敵! 触れた敵をふっとばす", BalanceConfig::starDuration);
    else if (kind == static_cast<int>(ItemKind::Bandage))
        snprintf(desc, size, (std::fabs(BalanceConfig::bandageHealRatio - 0.5f) < 0.01f) ? "ふっとび%% が半分に!" : "ふっとび%% が %.0f%% 減った!", BalanceConfig::bandageHealRatio * 100.0f);
    else
        snprintf(desc, size, "%.0f秒間  近くの敵を引き寄せる", BalanceConfig::itemDuration);
}

// 紙吹雪(細長い色紙を回しながら。裏返る時は細く見える)。寿命の最後の0.4秒で薄くなる
void GameScene::DrawItemConfetti(ImDrawList* dl, float W, float H)
{
    for (const auto& c : m_itemConfetti)
    {
        // 色紙の半分の幅と高さ(ピクセル)。高さを cos で伸び縮みさせて、紙が裏返るように見せる(+1 で消えきらない)
        const float w = H * 0.010f;
        const float h = H * 0.005f * std::fabs(std::cos(c.rot * 1.7f)) + 1.0f;
        const float cs = std::cos(c.rot), sn = std::sin(c.rot);
        const ImVec2 o(c.x * W, c.y * H);
        auto corner = [&](float u, float v) { return ImVec2(o.x + u * cs - v * sn, o.y + u * sn + v * cs); };  // 真ん中 o から (u, v) を rot だけ回した角の位置
        dl->AddQuadFilled(corner(-w, -h), corner(w, -h), corner(w, h), corner(-w, h), PopUI::WithAlpha(c.color, std::min(1.0f, c.life / 0.4f)));
    }
}

// 自分のアイテム: 画面の下の真ん中に、名前と残り時間のゲージ。切れる2秒前からは点滅して知らせる。
// アイテムは重ねて効くので、効いている分だけ下から上へ積む(残りの長いものほど下)
void GameScene::DrawMyItemGauges(ImDrawList* dl, ImFont* font, float W, float H)
{
    std::vector<int> active;  // 効いているアイテムの種類
    for (int k = 0; k < static_cast<int>(ItemKind::Count); k++)
    {
        if (m_myItemTimers[k] > 0.0f) active.push_back(k);
    }
    std::sort(active.begin(), active.end(), [&](int a, int b) { return m_myItemTimers[a] > m_myItemTimers[b]; });
    const float fs = ImGui::GetFontSize() * 1.3f;
    float bottomY = H * 0.80f;  // 次に積むゲージの上端
    for (const int kind : active)
    {
        const float remain = m_myItemTimers[kind];
        char label[48];
        snprintf(label, sizeof(label), "%s  %.1f", ItemName(kind), remain);
        const ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
        const float barW = std::max(ts.x + 40.0f, 220.0f);
        const float barH = ts.y + 16.0f;
        const ImVec2 p0(W * 0.5f - barW * 0.5f, bottomY);
        const float ratio = std::clamp(remain / std::max(0.1f, ItemDurationOf(kind)), 0.0f, 1.0f);
        // 積み木の形のゲージに、名前と残り秒数を重ねる
        const float blink = (remain < 2.0f) ? (0.55f + 0.45f * std::sin(static_cast<float>(ImGui::GetTime()) * 16.0f)) : 1.0f;  // もうすぐ切れる
        PopUI::ToyGauge(dl, p0, ImVec2(barW, barH), ratio, ItemColor(kind, 255), PopUI::BoardColor(ItemColor(kind, 255)), 1.0f, 1, blink);  // 積み木のゲージ
        PopUI::Text(dl, font, fs, ImVec2(W * 0.5f - ts.x * 0.5f, p0.y + 8.0f), PopUI::Cream, label);
        bottomY -= barH + 8.0f;  // 次は1段上へ
    }
}

// GameScene の演出のうち、プレイヤーの登場・落下・移動に付く物を受け持つ:
// 登場の光の柱と上からの降り立ち・落ちた時に画面を星の形にすぼめる暗幕(アイリス)・突進とダッシュの土煙・切断した人の所で弾ける粒。
// GameScene のメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)
// このファイルだけが使う物
#include "../../system/GameSystems/meshmanager.h"      // 読み込んだメッシュとシェーダーの置き場(MeshManager / ShaderManager)
#include "../../system/Rendering/CShader.h"            // シェーダー

using namespace GameSceneHelpers;

// 1人分の登場の演出を始める(同じ人の演出が残っていれば上書きする)。
// team=光の柱の色を決める陣営、drop=上から降りてくるか(false なら光の柱だけ)、delay=始まるまでの待ち(秒)。
// GameScenePhase.cpp(試合・練習の始まり、練習に後から入ってきた人、自分と味方の復活)と、F1 の「開始演出を試す」から呼ばれる
void GameScene::StartSpawnFx(int playerId, int team, bool drop, float delay)
{
    SpawnFx fx;
    fx.team = team;
    fx.delay = delay;
    fx.elapsed = 0.0f;
    fx.drop = drop;
    m_spawnFx[playerId] = fx;
}

// 登場の演出の時間を進め、終わった物(待ち + 降りる時間 + 光の柱が消える時間 を過ぎた物)を消す。毎フレーム呼ばれる
void GameScene::UpdateSpawnFx(float deltaSeconds)
{
    for (auto it = m_spawnFx.begin(); it != m_spawnFx.end(); )
    {
        SpawnFx& fx = it->second;
        fx.elapsed += deltaSeconds;
        const float total = fx.delay + (fx.drop ? kSpawnDropTime : 0.0f) + kSpawnPillarLinger;
        if (fx.elapsed > total)
        {
            it = m_spawnFx.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

// そのプレイヤーを描く時の、降りてくる途中の高さのずらし(outDropY、m)と、まだ見せないか(outHidden。降りてくる前の順番待ち)を返す。
// 降りてこない演出・演出の無い人は 0 と false。体・名札・影を描く時に呼ばれる
void GameScene::GetSpawnFxPose(int playerId, float& outDropY, bool& outHidden) const
{
    outDropY = 0.0f;
    outHidden = false;
    auto it = m_spawnFx.find(playerId);
    if (it == m_spawnFx.end() || !it->second.drop) return;

    const SpawnFx& fx = it->second;
    const float t = fx.elapsed - fx.delay;
    if (t < 0.0f)
    {
        outHidden = true;  // まだ降りてくる前(次々に降り立つ順番待ち)
        return;
    }
    if (t < kSpawnDropTime)
    {
        const float r = 1.0f - t / kSpawnDropTime;  // 残りの割合(1→0)。2乗するので、着地の直前ほどゆっくり降りる
        outDropY = kSpawnDropHeight * r * r;
    }
}

// 登場の演出中の人の足元に、陣営の色の光の柱(円柱のメッシュを加算合成)を描く。3D を描く時に毎フレーム呼ばれる
void GameScene::DrawSpawnPillars()
{
    if (m_spawnFx.empty()) return;

    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    Renderer::SetBlendState(BS_ADDITIVE);
    const auto& remotePlayers = RemotePlayers();
    for (const auto& [id, fx] : m_spawnFx)
    {
        const float t = fx.elapsed - fx.delay;
        if (t < 0.0f) continue;

        // 降りてくる間は明るいまま、着地(復活では出た瞬間)した後に細くなりながら消えていく
        const float dropTime = fx.drop ? kSpawnDropTime : 0.0f;
        const float intensity = (t < dropTime) ? 1.0f : std::max(0.0f, 1.0f - (t - dropTime) / kSpawnPillarLinger);
        if (intensity <= 0.0f) continue;

        // 柱を立てる足元と、体の横幅の半分(柱の太さに使う)
        Vector3 foot;
        float radius;
        if (id == m_myPlayerId)
        {
            foot = m_player->getSRT().pos;
            const Vector3 b = SelfBounds();
            radius = std::max(b.x, b.z) * 0.5f;
        }
        else
        {
            auto it = remotePlayers.find(id);
            if (it == remotePlayers.end()) continue;
            foot = Vector3(it->second.posX, it->second.posY, it->second.posZ);
            const Vector3 b = RemoteBounds(it->second);
            radius = std::max(b.x, b.z) * 0.5f;
        }

        // 盾の陣営は青、銃の陣営はオレンジ。明るさ(intensity)に合わせて光らせる
        const Color teamCol = (fx.team == static_cast<int>(PlayerTeam::Shield)) ? Color(0.25f, 0.6f, 1.0f, 1.0f) : Color(1.0f, 0.55f, 0.15f, 1.0f);
        MATERIAL m{};
        m.Emission = Color(teamCol.x * intensity * 0.8f, teamCol.y * intensity * 0.8f, teamCol.z * intensity * 0.8f, 1.0f);
        m.TextureEnable = FALSE;
        m_pillarMaterial.SetMaterial(m);
        m_pillarMaterial.SetGPU();

        // 柱の太さ(m): 体の大きさに合わせる(0.5〜1.2m に収めて1.4倍)。消えていくにつれて4割まで細くする
        const float width = std::clamp(radius, 0.5f, 1.2f) * 1.4f * (0.4f + 0.6f * intensity);
        SRT srt{};
        srt.pos = foot;
        srt.scale = Vector3(width, 1.0f, width);
        Matrix4x4 worldmtx = srt.GetMatrix();
        Renderer::SetWorldMatrix(&worldmtx);
        m_pillarRenderer->Draw();
    }
    Renderer::SetBlendState(BS_ALPHABLEND);
}

// 落ちた時のアイリスアウト(画面を星の形にすぼめて暗くし、復活したら開く。アニメの場面の終わり方)。
// 自分が落ちた・戻ったの瞬間を見つけて、閉じる/開く時間を進め、合わせて効果音を鳴らす。
// カメラを更新する時(GameSceneCamera.cpp)に毎フレーム呼ばれる
void GameScene::UpdateIris(float deltaSeconds)
{
    const bool inPlay = (m_phase == GamePhase::Match || m_phase == GamePhase::Practice) && m_player->GetTeam() != PlayerTeam::Neutral;
    const bool alive = m_player->IsAlive();
    if (!inPlay)
    {
        // 試合・練習の外では出さない(ロビーへ戻った時などに、閉じたまま残らないように)
        m_irisCloseTime = -1.0f;
        m_irisOpenTime = -1.0f;
        m_irisPrevAlive = alive;
        return;
    }
    if (m_irisPrevAlive && !alive)
    {
        // 落ちた瞬間: その場の少し上(体の真ん中あたり)へ向かってすぼめる。体は落ちていくが、丸は落ちた所に残す
        m_irisCloseTime = 0.0f;
        m_irisOpenTime = -1.0f;
        const Vector3 pos = m_player->getSRT().pos;
        m_irisWorld = Vector3(pos.x, std::max(0.0f, pos.y) + SelfBounds().y * 0.5f, pos.z);  // 体の真ん中(落ちる時は立ったままの姿で沈むので、足元より体の真ん中の方が合う)
        // 落とし穴に落ちた時は、穴の真ん中にする(体は落ちながら穴の真ん中へ寄っていくので、星の真ん中とそろえる)
        if (MapLayout::IsOverHole(pos, 0.3f))
        {
            const MapLayout::Hole* nearest = nullptr;  // 一番近い穴
            for (const auto& h : MapLayout::Holes())
            {
                if (!nearest || (h.center - pos).LengthSquared() < (nearest->center - pos).LengthSquared()) nearest = &h;
            }
            if (nearest) { m_irisWorld.x = nearest->center.x; m_irisWorld.z = nearest->center.z; }
        }
    }
    else if (!m_irisPrevAlive && alive)
    {
        // 戻った瞬間: 戻った所で丸く開く(キラッと鳴らす)
        m_irisCloseTime = -1.0f;
        m_irisOpenTime = 0.0f;
        SoundManager::Play(Se::Pickup, 0.7f, 1.25f);
    }
    m_irisPrevAlive = alive;
    if (m_irisCloseTime >= 0.0f)
    {
        const float before = m_irisCloseTime;
        m_irisCloseTime += deltaSeconds;
        // 効果音: 小さな丸でぽよんと止まる時(0.30秒)に「ぼよん」、閉じきった時(0.78秒)に「ポン」。秒は IrisRadius の区切りとそろえる
        if (before < 0.30f && m_irisCloseTime >= 0.30f) SoundManager::Play(Se::Spring, 0.55f, 1.5f);
        if (before < 0.78f && m_irisCloseTime >= 0.78f) SoundManager::Play(Se::UiClick, 0.9f, 0.65f);
    }
    if (m_irisOpenTime >= 0.0f)
    {
        m_irisOpenTime += deltaSeconds;
        if (m_irisOpenTime > 0.6f) m_irisOpenTime = -1.0f;  // 開き終わった
    }
}

// 今の丸の半径(ピクセル)。閉じる時は「すっとすぼまる → 小さな丸でぽよんと止まる → きゅっと閉じる」、
// 開く時は「小さな丸がぽんと開く → 少し待つ → 画面いっぱいへ広がる」(アニメの終わり方・始まり方)。
// 閉じても開いてもいない時は -1(アイリスを出さない)。screenW・screenH は画面の大きさ(ピクセル)
float GameScene::IrisRadius(float screenW, float screenH) const
{
    const float full = std::hypot(screenW, screenH) * 1.2f;  // 画面のどこが中心でも端まで届く大きさ
    const float smallR = screenH * 0.16f;                      // 途中で止まる小さな丸
    // 動きの緩急の曲線(どれも 0〜1 を受け取る): smooth=ゆっくり始まりゆっくり止まる、
    // backOut=少し行き過ぎてから戻る、backIn=一度逆へ少し戻ってから勢いよく進む
    auto smooth = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); };
    auto backOut = [](float x) { x = std::clamp(x, 0.0f, 1.0f); const float c = 2.2f; return 1.0f + (c + 1.0f) * std::pow(x - 1.0f, 3.0f) + c * std::pow(x - 1.0f, 2.0f); };
    auto backIn = [](float x) { x = std::clamp(x, 0.0f, 1.0f); const float c = 2.2f; return (c + 1.0f) * x * x * x - c * x * x; };
    if (m_irisCloseTime >= 0.0f)
    {
        const float t = m_irisCloseTime;
        if (t < 0.30f) return full + (smallR * 0.82f - full) * smooth(t / 0.30f);                 // すぼまる
        if (t < 0.42f) return smallR * (0.82f + 0.18f * backOut((t - 0.30f) / 0.12f));            // ぽよんと戻る
        if (t < 0.60f) return smallR * (1.0f + 0.04f * std::sin((t - 0.42f) * 40.0f));            // 小さな丸で少し止まる
        if (t < 0.78f) return std::max(0.0f, smallR * (1.0f - backIn((t - 0.60f) / 0.18f)));    // 一瞬広がってから、きゅっと閉じる
        return 0.0f;                                                                              // 真っ暗(戻るまで)
    }
    if (m_irisOpenTime >= 0.0f)
    {
        const float o = m_irisOpenTime;
        if (o < 0.18f) return smallR * backOut(o / 0.18f);                                         // ぽんと開く
        if (o < 0.30f) return smallR;                                                              // 少し待つ
        const float k = std::clamp((o - 0.30f) / 0.30f, 0.0f, 1.0f);
        return smallR + (full - smallR) * k * k * k;                                                // 一気に広がる
    }
    return -1.0f;
}

// 落ちた時の、復活までの数字の丸の真ん中の高さ(画面のピクセル)を返す。復活のカウントダウンを描く時(GameSceneHud.cpp)に呼ばれる
float GameScene::FallCountdownCenterY() const
{
    // 落ちた時の並び: 上から「落ちた!」→ キャラを囲む星(画面の真ん中)→「RESPAWN」の札 → 数字の丸。
    // 星の下にすき間を空けて、数字の丸の真ん中の高さを返す
    const float H = std::max(1.0f, ImGui::GetIO().DisplaySize.y);
    const float px = H / 1080.0f;                                                      // 1080pを基準にした大きさ
    const float s = HudLayout::Scale(HudElement::RespawnCountdown);                    // 数字の丸の大きさの倍率
    const float starOuter = H * 0.16f * 1.17f + 14.0f * px;                            // 止まった時の星の、真ん中から一番外(花びらとふちの輪)まで
    const float labelH = 24.0f * s;                                                    // 「RESPAWN」の札の文字の高さ
    const float ringRadius = 62.0f * s;                                                // 数字の丸の半径(復活のカウントダウンで描く丸と同じ値)
    return H * IrisTargetScreenY() + starOuter + 18.0f * px + labelH + 18.0f * s + ringRadius + 8.0f * s;
}

// 落ちた時に、星の真ん中を置く画面の高さ(0=上端〜1=下端)を返す。
// カメラを止める位置の計算(GameSceneCamera.cpp)と、数字の丸の高さの計算に使う
float GameScene::IrisTargetScreenY() const
{
    // 画面の真ん中。数字の丸の下に置くと、下に寄りすぎて見えるため
    return 0.5f;
}

// アイリスの中心(画面のピクセル)を返す。閉じる時は落ちた所、開く時は戻った自分の体の真ん中。
// ワールドの位置をビュー×プロジェクションの行列で画面へ写す。カメラの後ろ(w がほぼ0以下)なら画面の真ん中
ImVec2 GameScene::IrisScreenCenter(float screenW, float screenH) const
{
    const Vector3 world = (m_irisCloseTime >= 0.0f) ? m_irisWorld
        : m_player->getSRT().pos + Vector3(0.0f, SelfGroundOffset() + SelfBounds().y * 0.5f, 0.0f);
    const Matrix4x4 viewProj = m_camera.GetViewMatrix() * m_camera.GetProjMatrix();
    const Vector4 clip = Vector4::Transform(Vector4(world.x, world.y, world.z, 1.0f), viewProj);
    if (clip.w <= 0.05f) return ImVec2(screenW * 0.5f, screenH * 0.5f);
    return ImVec2((clip.x / clip.w * 0.5f + 0.5f) * screenW, (0.5f - clip.y / clip.w * 0.5f) * screenH);
}

// ---- DrawIris の部品(描く物ごとに分けた。どれも渡した値だけで描き、メンバーを読まないので、このファイルの中だけの関数にしている) ----
namespace
{
    constexpr int kIrisSeg = 160;  // 星のふちを何本の線分でつなぐか(多いほど滑らか)

    // 星の形: 角の丸い5つの山の星(花のような形)。ang(ラジアン)の向きの、中心からふちまでの長さ(ピクセル)を返す。
    // base=星の大きさ(ピクセル)、spin=回っている角度(ラジアン)。半径を cos(5θ) で ±17% 揺らして5つの山を作る
    float IrisShapeR(float ang, float base, float spin)
    {
        return base * (1.0f + 0.17f * std::cos(5.0f * (ang - spin)));
    }

    // 暗幕: 星の外側を、中心から放射状の四角で埋める(閉じきったら画面全体)。
    // 星のふちの点と、同じ向きで画面の外まで伸ばした点を、隣どうし4つずつ結んで四角にする。c=星の中心、r=星の大きさ、W・H=画面の大きさ、ink=暗幕の色
    void DrawIrisCurtain(ImDrawList* dl, ImVec2 c, float r, float spin, float W, float H, ImU32 ink)
    {
        if (r < 1.0f)
        {
            dl->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(W, H), ink);  // 閉じきった
            return;
        }
        // (つなぎ目に細い線が出ないよう、ここだけふちのぼかしを切る)
        const float farR = std::hypot(W, H) * 3.0f;  // 画面の外まで届く長さ
        const ImDrawListFlags oldFlags = dl->Flags;
        dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        ImVec2 prevIn, prevOut;
        for (int k = 0; k <= kIrisSeg; k++)
        {
            const float ang = 6.2831853f * static_cast<float>(k) / kIrisSeg;
            const ImVec2 dir(std::cos(ang), std::sin(ang));
            const float rr = IrisShapeR(ang, r, spin);
            const ImVec2 in(c.x + dir.x * rr, c.y + dir.y * rr);
            const ImVec2 out(c.x + dir.x * farR, c.y + dir.y * farR);
            if (k > 0) dl->AddQuadFilled(prevIn, in, out, prevOut, ink);
            prevIn = in;
            prevOut = out;
        }
        dl->Flags = oldFlags;
    }

    // マンガのトーン(水玉)。暗幕の上にだけ、少し明るい点をゆっくり斜めへ流す(s=1080pを基準にした大きさの倍率、now=時刻(秒))。
    // 点は1行おきに半分ずらして並べる
    void DrawIrisDots(ImDrawList* dl, ImVec2 c, float r, float spin, float W, float H, float s, float now)
    {
        const float sp = 34.0f * s;                          // 点の間隔
        const float off = std::fmod(now * 12.0f * s, sp);    // 流れる量
        const ImU32 dot = PopUI::WithAlpha(PopUI::Grape, 0.55f);
        for (float y = -sp + off; y < H + sp; y += sp)
        {
            const int row = static_cast<int>(std::floor((y - off) / sp));
            for (float x = -sp + off + ((row & 1) ? sp * 0.5f : 0.0f); x < W + sp; x += sp)
            {
                if (r >= 1.0f)
                {
                    const float dx = x - c.x, dy = y - c.y;
                    if (std::sqrt(dx * dx + dy * dy) < IrisShapeR(std::atan2(dy, dx), r, spin) + 22.0f * s) continue;  // 星の中には描かない
                }
                dl->AddCircleFilled(ImVec2(x, y), 4.5f * s, dot, 8);
            }
        }
    }

    // 星のふちのすぐ外に、陣営の色(外側)と白(内側)の2重の輪を描く(アニメっぽい縁)
    void DrawIrisRing(ImDrawList* dl, ImVec2 c, float r, float spin, float s, ImU32 team)
    {
        ImVec2 ringA[kIrisSeg], ringB[kIrisSeg];
        for (int k = 0; k < kIrisSeg; k++)
        {
            const float ang = 6.2831853f * static_cast<float>(k) / kIrisSeg;
            const float ca = std::cos(ang), sa = std::sin(ang);
            const float rr = IrisShapeR(ang, r, spin);
            ringA[k] = ImVec2(c.x + ca * (rr + 14.0f * s), c.y + sa * (rr + 14.0f * s));
            ringB[k] = ImVec2(c.x + ca * (rr + 5.0f * s), c.y + sa * (rr + 5.0f * s));
        }
        dl->AddPolyline(ringA, kIrisSeg, team, ImDrawFlags_Closed, 10.0f * s);
        dl->AddPolyline(ringB, kIrisSeg, PopUI::White, ImDrawFlags_Closed, 7.0f * s);
    }

    // 小さな星で止まっている間(閉じ始めて 0.28〜0.80 秒): 「ヒュ〜〜ン!」を星の右上に出す(closeTime=閉じ始めてからの秒)。
    // 置き場所は、止まった時の星の大きさで決めて動かさない(ぽよんと揺れる今の大きさに合わせると、文字が細かく震えて見えるため)。
    // ぽんと膨らんで出て、少しずつ上へ浮かせるだけにする
    void DrawIrisWhoosh(ImDrawList* dl, ImVec2 c, float closeTime, float H, float s)
    {
        if (!(closeTime >= 0.28f && closeTime < 0.80f)) return;
        const float since = closeTime - 0.28f;                       // 出してからの秒
        const float a = std::clamp(since / 0.08f, 0.0f, 1.0f);       // ぱっと出す
        const float popK = std::clamp(since / 0.15f, 0.0f, 1.0f);    // 膨らむ途中(0→1)
        const float pop = 1.0f + 2.2f * std::pow(popK - 1.0f, 3.0f) + 1.2f * std::pow(popK - 1.0f, 2.0f);  // 少し大きくなってから戻る
        const float smallR = H * 0.16f;                              // 止まった時の星の大きさ(IrisRadiusと同じ)
        const float baseSize = 64.0f * s;                            // 文字の大きさ
        ImFont* font = DebugUI::GetDisplayFont();
        const char* whoosh = "ヒュ〜〜ン!";                           // 「…」は表示用の字体に無いので使わない
        const ImVec2 ts = font->CalcTextSizeA(baseSize, FLT_MAX, 0.0f, whoosh);
        // 星の右上の外(上の「落ちた!」と重ならないよう、星の横寄りに置く)
        const ImVec2 at(c.x + smallR * 1.15f + ts.x * 0.5f, c.y - smallR * 0.8f - since * 30.0f * s);  // 文字の中心
        PopUI::StickerTextCentered(dl, font, baseSize * pop, at, PopUI::Lemon, whoosh, a);
    }

    // キラキラ: 閉じきった瞬間と、開き始めの瞬間に、中心から10個のひし形が弾ける(burst=弾けてからの秒。負なら出さない)。
    // 0.45秒かけて外へ飛びながら小さくなって消える。色は黄・ピンク・陣営の色を順に使う
    void DrawIrisSparkles(ImDrawList* dl, ImVec2 c, float burst, float s, ImU32 team)
    {
        if (!(burst >= 0.0f && burst < 0.45f)) return;
        const float k = burst / 0.45f;  // 進み具合(0→1)
        const ImU32 cols[3] = { PopUI::Lemon, PopUI::Pink, team };
        for (int i = 0; i < 10; i++)
        {
            const float ang = 6.2831853f * (i + 0.5f * (i & 1)) / 10.0f + 0.3f;
            const float dist = (40.0f + 260.0f * (1.0f - (1.0f - k) * (1.0f - k))) * s;  // 勢いよく飛んで、ゆっくり止まる
            const float size = (14.0f + 6.0f * (i % 3)) * s * (1.0f - k);
            const ImVec2 p(c.x + std::cos(ang) * dist, c.y + std::sin(ang) * dist);
            dl->AddQuadFilled(ImVec2(p.x, p.y - size), ImVec2(p.x + size * 0.6f, p.y), ImVec2(p.x, p.y + size), ImVec2(p.x - size * 0.6f, p.y), cols[i % 3]);
        }
    }
}

// 星の形に抜いた暗幕を描く(星の外側を放射状の四角で塗る)。中心は IrisScreenCenter、大きさは IrisRadius。
// 描く物ごとの部品(このすぐ上の無名の名前空間)を、暗幕 → 水玉 → 輪 → 文字 → キラキラ の順に重ねる。
// 名札などの画面の上の表示を描く時(GameSceneNameTags.cpp)に、試合・練習の間、背景の描画リストへ毎フレーム描く
void GameScene::DrawIris(ImDrawList* dl)
{
    const float W = ImGui::GetIO().DisplaySize.x;
    const float H = ImGui::GetIO().DisplaySize.y;
    const float r = IrisRadius(W, H);
    if (r < 0.0f) return;
    const ImU32 ink = PopUI::Ink;  // 真っ黒ではなく、HUDの縁取りと同じ濃いぶどう色
    const float s = H / 1080.0f;   // 1080pを基準にした大きさ
    const float now = static_cast<float>(ImGui::GetTime());
    const ImU32 team = (m_player->GetTeam() == PlayerTeam::Shield) ? PopUI::Sky : PopUI::Peach;  // 陣営の色

    const ImVec2 c = IrisScreenCenter(W, H);  // 星の中心(画面)
    // 閉じる時は回りながらすぼまり、開く時は逆に回る(4・5 ラジアン/秒)
    const float spin = (m_irisCloseTime >= 0.0f) ? m_irisCloseTime * 4.0f : -m_irisOpenTime * 5.0f;

    DrawIrisCurtain(dl, c, r, spin, W, H, ink);      // 暗幕
    DrawIrisDots(dl, c, r, spin, W, H, s, now);       // マンガのトーン(水玉)
    if (r >= 1.0f)
    {
        DrawIrisRing(dl, c, r, spin, s, team);        // ふちの陣営の色と白の輪
    }
    DrawIrisWhoosh(dl, c, m_irisCloseTime, H, s);     // 「ヒュ〜〜ン!」
    // キラキラの時計: 閉じきった(0.78秒)後はそこからの秒、開いている間は開き始めてからの秒、それ以外は出さない(-1)
    const float burst = (m_irisCloseTime >= 0.78f) ? (m_irisCloseTime - 0.78f) : ((m_irisOpenTime >= 0.0f) ? m_irisOpenTime : -1.0f);
    DrawIrisSparkles(dl, c, burst, s, team);          // キラキラ
}

// 足元(foot)から、進む向き(dir。長さ1)と反対へ流れる茶色っぽい土煙の粒を3つ出す。
// 粒は0.35〜0.6秒で薄くなって消える(空気抵抗が強いので、すぐ止まってその場に漂う)。
// 突進・ダッシュの間(UpdateDustTrails)と、ダッシュの出だし(GameSceneAnimation.cpp)から呼ばれる
void GameScene::SpawnTackleDust(const Vector3& foot, const Vector3& dir)
{
    // 位置を少し散らし、後ろ向き(2〜4m/秒)+少し上向きの速さを付ける
    for (int i = 0; i < 3; i++)
    {
        const Vector3 jitter((Random::Float01() - 0.5f) * 0.8f, 0.05f + Random::Float01() * 0.2f, (Random::Float01() - 0.5f) * 0.8f);
        const Vector3 vel = -dir * (2.0f + Random::Float01() * 2.0f) + Vector3((Random::Float01() - 0.5f) * 1.5f, 0.8f + Random::Float01() * 1.2f, (Random::Float01() - 0.5f) * 1.5f);
        CParticle particle;
        particle.Init(foot + jitter, vel, 0.35f + Random::Float01() * 0.25f,
            Color(0.85f, 0.78f, 0.62f, 0.75f), Color(0.75f, 0.70f, 0.60f, 0.0f), 14.0f, 22.0f);
        m_particles.push_back(particle);
    }
}

// 切断した人の最後の位置(position。頭の上あたり)で、ピンクの粒を形の輪郭に沿って弾けさせる。
// 形は丸・ハート・星・花・十字の5つから毎回でたらめに選ぶ。切断の合図を受け取った時(GameScene.cpp の ApplyReceivedEvents)に呼ばれる
void GameScene::SpawnDisconnectBurst(const Vector3& position)
{
    constexpr int kParticleCount = 60;   // 形の輪郭を描く粒の数
    constexpr float kSpeed = 3.0f;       // 飛び出す速さ(m/秒)
    constexpr float kLifeTime = 1.2f;    // 生存時間(秒)
    constexpr float kResistance = 1.5f;  // 空気抵抗(速さの減り方)

    const Color colorStart(1.0f, 0.3f, 0.6f, 1.0f);  // ピンク
    const Color colorEnd(1.0f, 0.3f, 0.6f, 0.0f);     // 同じ色でαだけ0にしてフェードアウトさせる

    BurstShapeType shape = static_cast<BurstShapeType>(Random::Int(5));  // 5種類の形からランダムに選ぶ

    for (int i = 0; i < kParticleCount; ++i)
    {
        float t = static_cast<float>(i) / kParticleCount;  // 輪郭を1周する中での位置(0〜1)
        Vector2 dir = ShapeDir(shape, t);  // 選ばれた形の輪郭上で、この粒が飛ぶ方向

        Vector3 velocity(dir.x * kSpeed, dir.y * kSpeed, 0.0f);  // XY平面(縦の面)に沿って、選んだ形に広がるように飛び出す

        CParticle particle;
        particle.Init(position, velocity, kLifeTime, colorStart, colorEnd, kResistance, 0.0f);  // 重力0でその場で弾けて消える
        m_particles.push_back(particle);
    }
}

// 突進・ダッシュしている人の足元に土煙を出す。毎フレーム呼ばれる(GameScene.cpp の update)
void GameScene::UpdateDustTrails(float deltaSeconds)
{
    // 突進している人(自分と、見えている相手)の足元に土煙を出す。出しすぎないよう、0.05秒おきにまとめて出す
    m_tackleDustTimer -= deltaSeconds;
    if (m_tackleDustTimer <= 0.0f)
    {
        m_tackleDustTimer = 0.05f;
        if (m_player->IsTackling())
        {
            SpawnTackleDust(m_player->getSRT().pos, m_player->GetTackleDirection());
        }
        // ダッシュ中も土煙を出し続ける。突進より控えめに、2回に1回(0.1秒おき)だけ出す
        m_dashDustToggle = !m_dashDustToggle;
        if (m_dashDustToggle)
        {
            const auto& remotes = RemotePlayers();  // 相手の足元の位置(1回だけ取る)
            for (const auto& [id, motion] : m_motion)
            {
                if (!motion.dashing || (id == m_myPlayerId && m_player->IsTackling())) continue;  // 突進中は上で出している
                Vector3 dir = motion.velocity;
                if (dir.LengthSquared() < 0.01f) continue;  // ほぼ止まっている(0.1m/秒未満)と向きが決まらないので出さない
                dir.Normalize();
                // 足元の位置: 自分はプレイヤーの位置、相手は受信した位置(見えていない相手は動きの様子を更新していないので出ない)
                Vector3 foot;
                if (id == m_myPlayerId) foot = m_player->getSRT().pos;
                else
                {
                    const auto r = remotes.find(id);
                    if (r == remotes.end() || !r->second.isAlive || !ShouldShowRemotePlayer(r->second) || (r->second.weaponFlags & WeaponFlag::Tackling)) continue;
                    foot = Vector3(r->second.posX, r->second.posY, r->second.posZ);
                }
                SpawnTackleDust(foot, dir);
            }
        }
        // 相手の突進(状態の weaponFlags に突進中の印が立っている、見えている相手)
        for (const auto& [id, state] : RemotePlayers())
        {
            if ((state.weaponFlags & WeaponFlag::Tackling) == 0 || !state.isAlive || !ShouldShowRemotePlayer(state)) continue;
            // 相手の突進の向きは送っていないので、体の向き(モデルの正面は-Z)を使う
            const Vector3 forward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, -1.0f), Matrix4x4::CreateFromYawPitchRoll(state.rotY, 0.0f, 0.0f));
            SpawnTackleDust(Vector3(state.posX, state.posY, state.posZ), forward);
        }
    }
}

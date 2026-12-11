// GameScene の画面表示のうち、キャラの頭の上に出す物を受け持つ:
// 試合・練習の相手の名札(名前・ふっとび%・アイテム・持っている武器・目を回した星)、ロビーの舞台に並んだ人の名前の札。
// あわせて、サーバーとの接続が切れた知らせと、落ちた時の暗幕(アイリス)を描く順番もここで決める。
// GameScene のメンバー関数の中身。クラスの宣言は GameScene.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// キャラの頭の上に名前の札を出す(マイクラのネームタグ風)。DebugUI に登録した HUD の関数として毎フレーム呼ばれる(名札を描くのは試合・練習の間だけ)。
// 名札の他に、つなぎ直しの知らせ(どの画面でも)・ロビーの舞台の札・落ちた時の暗幕・吹っ飛びの文字・アイテムの札もここから描く。
// 頭の上の位置(ワールド座標)を、カメラのビュー・プロジェクション行列で画面の位置へ写して描く
void GameScene::DrawNameTags()
{
    // サーバーとの接続が切れている間は、画面の上につなぎ直している知らせを出す(どの画面でも)
    if (m_netLost) DrawReconnectNotice();
    // ロビーの舞台: 並んだ人の頭の上に、名前の札と、準備OK・ホストの印を出す(画面の切り替えの幕・遊び方などの窓が出ている間は出さない)
    if (m_phase == GamePhase::LobbyMenu && m_coverTimer <= 0.0f && !m_lobbyHowToOpen && !m_lobbyOptionsOpen && !m_lobbyStatsOpen && !m_lobbyRulesOpen)  // (キャラを選んでいる間は、舞台の名札を出したまま)
    {
        DrawLobbyStageTags();
    }
    if (m_phase != GamePhase::Match && m_phase != GamePhase::Practice)
    {
        return;
    }
    if (IsResultScreen())
    {
        return;  // 結果画面の間は、頭の上の名前が結果のカードに重なるので出さない
    }
    // 落ちた時のアイリスアウト。HUD(%・バナー「落ちた!」)は暗幕の上に出したいので、HUDより奥の層(背景の描画リスト)に描く
    DrawIris(ImGui::GetBackgroundDrawList());
    {
        // 丸が小さい間(画面の高さの35%未満)は、名前や吹っ飛びの文字(世界に付いている物)を出さない(暗幕の上に浮いてしまうので)
        const float r = IrisRadius(ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y);
        if (r >= 0.0f && r < ImGui::GetIO().DisplaySize.y * 0.35f) return;
    }
    DrawKnockOverlay(ImGui::GetForegroundDrawList());  // 吹っ飛びの文字(+8%・ドカーン!等)は、名前を隠していても出す
    DrawItemOverlay(ImGui::GetForegroundDrawList());   // アイテムの名前の札と、自分のアイテムの残り時間
    if (!HudLayout::IsVisible(HudElement::NameTag))
    {
        return;
    }
    if ((m_matchOver && m_matchEndSlowTimer <= 0.0f) || m_scoreboardHeld)
    {
        return;  // 戦績の表(決着後・Tabを押している間)に名前が被らないようにする
    }

    NameTagFrame f;  // 名札を描く時に、どの人でも同じに使う物
    f.viewProj = m_camera.GetViewMatrix() * m_camera.GetProjMatrix();
    f.W = ImGui::GetIO().DisplaySize.x;
    f.H = ImGui::GetIO().DisplaySize.y;
    f.dl = ImGui::GetForegroundDrawList();
    f.font = ImGui::GetFont();
    f.fontSize = ImGui::GetFontSize() * HudLayout::Scale(HudElement::NameTag);

    // 名札は相手の分だけ描き、自分の頭の上には出さない(三人称のカメラでは自分の名札がいつも照準のすぐ近くに来て、照準にかぶるため。
    // 自分のふっとび%は左上の板、アイテムは画面の下のゲージに出ている)

    // 相手(このフェーズで見えている相手のうち、実際に視界に映っている相手だけ)。
    // 前景に描くタグは壁越しでも見えてしまい、遮蔽物や回り込みの意味が無くなるため、
    // カメラから胴体の真ん中・頭のてっぺんへの線が、どちらも壁に遮られている相手のタグは出さない
    const Vector3 cameraPos = m_camera.GetPosition();
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral)) continue;  // 観戦の人は体が無いので名札も無い
        if (!ShouldShowRemotePlayer(state)) continue;

        float dropY = 0.0f;
        bool fxHidden = false;
        GetSpawnFxPose(id, dropY, fxHidden);
        if (fxHidden) continue;  // 登場の演出で、まだ降りてくる前

        const Vector3 foot(state.posX, state.posY + dropY, state.posZ);
        const float groundOffset = RemoteGroundOffset(state);
        const float height = RemoteBounds(state).y;
        const Vector3 bodyCenter = foot + Vector3(0.0f, groundOffset + height * 0.5f, 0.0f);
        const Vector3 headTop = foot + Vector3(0.0f, groundOffset + height, 0.0f);
        // FirstHitFraction は、線の何割の所で最初に壁へ当たるか(どの壁にも当たらなければ1)
        const bool visible = MapLayout::FirstHitFraction(cameraPos, bodyCenter, 0.0f) >= 1.0f
                          || MapLayout::FirstHitFraction(cameraPos, headTop, 0.0f) >= 1.0f;
        if (!visible) continue;

        DrawNameTag(f, foot, groundOffset + height, ExtractNickname(state.nickname, sizeof(state.nickname)), state.team, state.heldWeapon, state.weaponFlags,
            static_cast<float>(state.knockPct), (state.weaponFlags & WeaponFlag::Flying) != 0);
    }
}

// サーバーとの接続が切れている間(m_netLost)、画面の上につなぎ直している知らせと、何回目のつなぎ直しかを出す。
// どの画面でも出すので、DrawNameTags の一番初めに呼ばれる
void GameScene::DrawReconnectNotice()
{
    const float W = ImGui::GetIO().DisplaySize.x;
    const float H = ImGui::GetIO().DisplaySize.y;
    const float pulse = 0.75f + 0.25f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f);  // 濃さを 0.5〜1.0 でゆっくり明滅させる
    // 末尾の「...」は 0.5 秒ごとに出したり消したりして、待っている感じを出す
    char text[128];
    snprintf(text, sizeof(text), "サーバーとの接続が切れました  つなぎ直しています%s(%d回目)",
        (static_cast<int>(ImGui::GetTime() * 2.0) % 2) ? "..." : "", std::max(1, m_reconnectTries));
    PopUI::PillCentered(ImGui::GetForegroundDrawList(), DebugUI::GetDisplayFont(), ImGui::GetFontSize() * 1.3f,
        ImVec2(W * 0.5f, H * 0.16f), PopUI::Mix(PopUI::Pink, PopUI::Grape, 0.35f), PopUI::Cream, text, pulse);
}

// ロビーの舞台に並んだ人(m_lobbyLineup)の頭の上に、名前の札と、ホスト・準備OK・準備中の小さな札を出す。
// ロビーにいる間、DrawNameTags から毎フレーム呼ばれる
void GameScene::DrawLobbyStageTags()
{
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImFont* jp = ImGui::GetFont();
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float s = std::max(0.6f, disp.y / 1080.0f);  // 1080pを基準にした大きさの倍率(小さい画面でも読めるよう 0.6 より小さくしない)
    const Matrix4x4 viewProj = m_camera.GetViewMatrix() * m_camera.GetProjMatrix();
    const auto& remote = RemotePlayers();
    const int hostId = LobbyHostId();  // ホスト(入った時刻が一番早い人。ロビーの名簿と同じ決め方)
    for (size_t i = 0; i < m_lobbyLineup.size(); i++)
    {
        const int id = m_lobbyLineup[i];
        const bool self = (id == m_myPlayerId);
        const auto it = remote.find(id);
        if (!self && it == remote.end()) continue;
        const std::string name = self ? GameSession::GetNickname() : ExtractNickname(it->second.nickname, sizeof(it->second.nickname));
        const int team = self ? static_cast<int>(m_player->GetTeam()) : it->second.team;
        const bool isHost = (id == hostId);
        const bool ready = self ? m_localReadyForMatch : it->second.isReadyForMatch;
        const float height = self ? SelfGroundOffset() + SelfBounds().y : RemoteGroundOffset(it->second) + RemoteBounds(it->second).y;
        // 立つ場所の、頭のてっぺんより 0.35m 上を画面へ写す(カメラの後ろなら出さない)
        const Vector3 head = LobbySlotOf(id) + Vector3(0.0f, height + 0.35f, 0.0f);
        const Vector4 clip = Vector4::Transform(Vector4(head.x, head.y, head.z, 1.0f), viewProj);
        if (clip.w <= 0.05f) continue;
        const ImVec2 p((clip.x / clip.w * 0.5f + 0.5f) * disp.x, (0.5f - clip.y / clip.w * 0.5f) * disp.y);
        const ImU32 accent = (team == static_cast<int>(PlayerTeam::Shield)) ? PopUI::Sky : PopUI::Peach;
        const float bob = std::sin(static_cast<float>(ImGui::GetTime()) * 2.0f + static_cast<float>(i)) * 3.0f * s;  // ふわふわ上下に揺らす(人ごとに揺れの時をずらす)
        // 名前の札(水玉のカード。自分の札は少し大きく、上に「YOU」)
        const float fs = (self ? 30.0f : 26.0f) * s;
        const ImVec2 ts = jp->CalcTextSizeA(fs, FLT_MAX, 0.0f, name.c_str());
        const ImVec2 c0(p.x - ts.x * 0.5f - 14.0f * s, p.y - ts.y - 16.0f * s + bob);
        const ImVec2 c1(p.x + ts.x * 0.5f + 14.0f * s, p.y - 4.0f * s + bob);
        PopUI::CuteCard(dl, c0, c1, accent, s * 0.75f, 1.0f, (c1.y - c0.y) * 0.5f);
        PopUI::CuteText(dl, jp, fs, ImVec2(p.x - ts.x * 0.5f, c0.y + (c1.y - c0.y - ts.y) * 0.5f),
            (team == static_cast<int>(PlayerTeam::Shield)) ? PopUI::Darken(PopUI::Sky, 0.35f) : PopUI::Darken(PopUI::Peach, 0.25f), name.c_str());
        if (self)
        {
            PopUI::PillCentered(dl, DebugUI::GetDisplayFont(), 18.0f * s, ImVec2(p.x, c0.y - 8.0f * s), PopUI::Pink, PopUI::Cream, "YOU");
        }
        // 札の下に、ホスト(レモン)・準備OK(ミント)・まだ(うすいラベンダー)の小さな札
        PopUI::PillCentered(dl, jp, 18.0f * s, ImVec2(p.x, c1.y + 18.0f * s),
            isHost ? PopUI::Lemon : ready ? PopUI::Mint : PopUI::WithAlpha(PopUI::Lavender, 0.85f),
            PopUI::Cream, isHost ? "ホスト" : ready ? "準備OK!" : "準備中");
    }
}

// 1人分の名札を、足元(footPos、ワールド座標)の頭の上に描く。画面の外・カメラの後ろなら何もしない。
// f=名札どうしで同じに使う値、rawName=名前(空なら「(名無し)」)、team=陣営(札の色)。
// modelHeight=足元から頭のてっぺんまでの高さ(m。モデルの足元のずれ + 当たり判定の高さ。ジャンボの間は大きい)
// heldWeaponは今持っている武器(0=銃, 1=盾)。名前の左に小さなアイコンで出す(手に持つ武器のモデルが無いので、ここで見分ける)
// weaponFlagsは武器・アイテムの状態の印(WeaponFlag)。溜め撃ちを溜めている人は名前の左の武器アイコンの周りに輪を光らせ、盾を持つ人が「パリィで返すか、よけるか」を読めるようにする
// knockPctはふっとび%(名前の右に出す)、dizzyは吹っ飛んで目を回しているか(頭の上に星を回す)
void GameScene::DrawNameTag(const NameTagFrame& f, const Vector3& footPos, float modelHeight, const std::string& rawName, int team, int heldWeapon, int weaponFlags, float knockPct, bool dizzy)
{
    const Matrix4x4& viewProj = f.viewProj;  // 世界の位置→画面の位置
    const float W = f.W;                     // 画面の幅
    const float H = f.H;                     // 画面の高さ
    ImDrawList* dl = f.dl;                   // 描く先(HUDより手前)
    ImFont* font = f.font;                   // 名前の文字
    const float fontSize = f.fontSize;       // 名前の文字の基準の大きさ
    std::string name = rawName.empty() ? "(名無し)" : rawName;
    Vector3 head = footPos + Vector3(0.0f, modelHeight + 0.55f, 0.0f);  // 頭のてっぺんより 0.55m 上
    Vector4 clip = Vector4::Transform(Vector4(head.x, head.y, head.z, 1.0f), viewProj);
    if (clip.w <= 0.05f) return;  // カメラ後方

    // 画面の位置(ピクセル)。画面から大きくはみ出していれば描かない(少しのはみ出しは、札の端が見えるので描く)
    float sx = (clip.x / clip.w * 0.5f + 0.5f) * W;
    float sy = (0.5f - clip.y / clip.w * 0.5f) * H;
    if (sx < -200.0f || sx > W + 200.0f || sy < -100.0f || sy > H + 100.0f) return;

    // 距離で少しだけ小さく&薄く(遠くの名前がうるさくならないように)。
    // 大きさは 0.7〜1.15倍(14m で等倍)、濃さは 0.35〜1(22m までは濃いまま)
    float dist = clip.w;  // カメラからの奥行き(m)
    float sizeMul = std::max(0.7f, std::min(1.15f, 14.0f / std::max(4.0f, dist)));
    float alpha = std::max(0.35f, std::min(1.0f, 22.0f / std::max(6.0f, dist)));
    float fs = fontSize * sizeMul;

    ImVec2 ts = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, name.c_str());
    ImVec2 pos(sx - ts.x * 0.5f, sy - ts.y);

    // (照準が名札に重なっても薄くしない。狙っている相手の名前と%が見えなくなるため)

    // 陣営の色の丸い札に名前(盾の陣営は水色、銃の陣営はピーチ色)
    const ImU32 teamFill = (team == static_cast<int>(PlayerTeam::Shield)) ? PopUI::Sky : PopUI::Peach;
    PopUI::Panel(dl, ImVec2(pos.x - 9.0f, pos.y - 2.0f), ImVec2(pos.x + ts.x + 9.0f, pos.y + ts.y + 2.0f),
        teamFill, (ts.y + 4.0f) * 0.5f, 2.0f, PopUI::White, alpha * 0.92f);
    PopUI::Text(dl, font, fs, pos, PopUI::Cream, name.c_str(), std::max(1.5f, fs * 0.08f), PopUI::Ink, alpha);

    const NameTagPlate p{ pos, ts, sx, fs, alpha };      // 名前の札の位置と大きさ(まわりの印はこれを見て置く)
    DrawNameTagPct(f, p, knockPct);                     // ふっとび%(名前の右)
    DrawNameTagItem(f, p, weaponFlags);                 // 効いているアイテム(名前の下)
    if (dizzy) DrawNameTagDizzy(f, p);                  // 目を回している星(頭の上)
    DrawNameTagWeapon(f, p, heldWeapon, weaponFlags);   // 持っている武器(名前の左)
}

// ふっとび%(名前の右)。溜まるほど色を変えて大きく見せる(遠くへ飛ぶ人がひと目で分かるように)。150% で一番強い見た目になる
void GameScene::DrawNameTagPct(const NameTagFrame& f, const NameTagPlate& p, float knockPct)
{
    ImDrawList* dl = f.dl;                   // 描く先(HUDより手前)
    const ImVec2 pos = p.pos;     // 名前の文字の左上
    const ImVec2 ts = p.ts;       // 名前の文字の大きさ
    const float fs = p.fs;        // 名前の文字の大きさ(距離で変えた後)
    const float alpha = p.alpha;  // 濃さ(遠いほど薄い)
    char pctText[16];
    snprintf(pctText, sizeof(pctText), "%.0f%%", knockPct);
    const float heat = std::clamp(knockPct / 150.0f, 0.0f, 1.0f);  // 0=ミント, 1=コーラル
    // 溜まるほど ミント→レモン→ピーチ→コーラル(左上の自分の%と同じ色の変わり方)
    const ImU32 pctCol = PopUI::HeatColor(heat);
    ImFont* numFont = DebugUI::GetDisplayFont();
    const float pfs = fs * (1.25f + 0.4f * heat);                 // 溜まるほど大きく(名前の 1.25〜1.65倍)
    const ImVec2 pts = numFont->CalcTextSizeA(pfs, FLT_MAX, 0.0f, pctText);
    const ImVec2 pp(pos.x + ts.x + 14.0f, pos.y + ts.y - pts.y + 2.0f);  // 名前の札の右に、下の線をそろえて置く
    PopUI::Text(dl, numFont, pfs, pp, pctCol, pctText, -1.0f, PopUI::Ink, alpha);
}

// アイテムが効いている: 名前の下に、アイテムの名前を色付きの札で出す。
// どのアイテムかは weaponFlags の印から決める(2つ以上の印が立っていたら、スター → ダンベル → ジャンボ → スニーカー → じしゃく の順で先の物)
void GameScene::DrawNameTagItem(const NameTagFrame& f, const NameTagPlate& p, int weaponFlags)
{
    ImDrawList* dl = f.dl;                   // 描く先(HUDより手前)
    ImFont* font = f.font;                   // 名前の文字
    const ImVec2 pos = p.pos;     // 名前の文字の左上
    const ImVec2 ts = p.ts;       // 名前の文字の大きさ
    const float sx = p.sx;        // 頭の上の画面のx(札の真ん中)
    const float fs = p.fs;        // 名前の文字の大きさ(距離で変えた後)
    const float alpha = p.alpha;  // 濃さ(遠いほど薄い)
    const int itemKind = (weaponFlags & WeaponFlag::Star) ? 4 : (weaponFlags & WeaponFlag::Dumbbell) ? 0 : (weaponFlags & WeaponFlag::Jumbo) ? 2 : (weaponFlags & WeaponFlag::Sneaker) ? 3 : (weaponFlags & WeaponFlag::Magnet) ? 1 : -1;  // アイテムの番号(ItemName・ItemColor に渡す。-1=効いていない)
    if (itemKind >= 0)
    {
        const char* itemLabel = ItemName(itemKind);
        const float ifs = fs * 0.8f;
        const ImVec2 its = font->CalcTextSizeA(ifs, FLT_MAX, 0.0f, itemLabel);
        const ImVec2 i0(sx - its.x * 0.5f - 6.0f, pos.y + ts.y + 4.0f);
        const ImVec2 i1(sx + its.x * 0.5f + 6.0f, i0.y + its.y + 2.0f);
        dl->AddRectFilled(i0, i1, ItemColor(itemKind, static_cast<int>(220 * alpha)), its.y * 0.5f);
        dl->AddText(font, ifs, ImVec2(sx - its.x * 0.5f, i0.y + 1.0f), IM_COL32(30, 20, 40, static_cast<int>(255 * alpha)), itemLabel);
    }
}

// 目を回している: 名前の札の上に、小さな星を3つ、横長の楕円を描くように回す
void GameScene::DrawNameTagDizzy(const NameTagFrame& f, const NameTagPlate& p)
{
    ImDrawList* dl = f.dl;                   // 描く先(HUDより手前)
    const ImVec2 pos = p.pos;     // 名前の文字の左上
    const ImVec2 ts = p.ts;       // 名前の文字の大きさ
    const float sx = p.sx;        // 頭の上の画面のx(札の真ん中)
    const float alpha = p.alpha;  // 濃さ(遠いほど薄い)
    const float tnow = static_cast<float>(ImGui::GetTime());
    const ImVec2 c(sx, pos.y - ts.y * 0.9f);
    for (int i = 0; i < 3; i++)
    {
        const float a = tnow * 6.0f + DirectX::XM_2PI * i / 3.0f;  // 回る角度(6ラジアン/秒。3つを120度ずつずらす)
        const ImVec2 sp(c.x + std::cos(a) * ts.y * 1.3f, c.y + std::sin(a) * ts.y * 0.35f);
        const float r = ts.y * 0.28f;
        ImVec2 star[10];
        for (int k = 0; k < 10; k++)
        {
            const float ang = -DirectX::XM_PIDIV2 + DirectX::XM_PI * k / 5.0f;  // 5つの尖りの星(真上から36度ずつ)
            const float rr = (k % 2 == 0) ? r : r * 0.45f;                       // 偶数番は尖りの先、奇数番はくぼみ
            star[k] = ImVec2(sp.x + std::cos(ang) * rr, sp.y + std::sin(ang) * rr);
        }
        dl->AddConvexPolyFilled(star, 10, IM_COL32(255, 232, 90, static_cast<int>(255 * alpha)));
    }
}

// 持っている武器のアイコンを、名前の札の左に出す(銃=ピーチ色のブラスター、盾=水色の盾)。溜め撃ちを溜めている間は、周りに明滅する光の輪を敷く
void GameScene::DrawNameTagWeapon(const NameTagFrame& f, const NameTagPlate& p, int heldWeapon, int weaponFlags)
{
    ImDrawList* dl = f.dl;                   // 描く先(HUDより手前)
    const ImVec2 pos = p.pos;     // 名前の文字の左上
    const ImVec2 ts = p.ts;       // 名前の文字の大きさ
    const float alpha = p.alpha;  // 濃さ(遠いほど薄い)
    if (heldWeapon == 0 || heldWeapon == 1)
    {
        const float r = ts.y * 0.62f;  // アイコンの大きさの基準(光の輪の半径もこれから決める)
        const ImVec2 c(pos.x - 5.0f - r - 4.0f, pos.y + ts.y * 0.5f);
        if (weaponFlags & WeaponFlag::Charging)
        {
            // 溜め撃ちを溜めている: 札の周りに明滅する光の輪
            const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 12.0f);
            dl->AddCircleFilled(c, r * (1.5f + 0.25f * pulse), IM_COL32(255, 230, 110, static_cast<int>((90 + 90 * pulse) * alpha)), 24);
        }
        // 左下の武器の枠と同じステッカー風のアイコン。下に丸い札は敷かず、アイコンそのものを名前の札の左に置く
        if (heldWeapon == 1) PopUI::IconShield(dl, c, r * 1.6f, PopUI::Sky, alpha);
        else                 PopUI::IconBlaster(dl, c, r * 2.3f, PopUI::Peach, alpha);
    }
}


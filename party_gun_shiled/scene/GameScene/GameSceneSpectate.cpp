// GameScene の観戦(陣営が「観戦」の人が、試合・練習を見るだけの時)を受け持つ:
// ボタンでの見る人・見方の切り替え、観戦のカメラ(選んだ人を肩越しに追う / 自由に飛ぶ)、観戦の画面表示。
// GameScene のメンバー関数の中身。クラスの宣言は GameScene.h、このシーンだけで使う小さな道具は GameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

using namespace GameSceneHelpers;

// ---------- 観戦 ----------
// 今、観戦しているか(自分の陣営が観戦で、試合か練習の間)。観戦なら自分のキャラは持たず、カメラだけを動かす
bool GameScene::IsSpectating() const
{
    return m_player->GetTeam() == PlayerTeam::Neutral && (m_phase == GamePhase::Match || m_phase == GamePhase::Practice);
}

// 観戦で見られる人のプレイヤー ID を、一覧に出す順に返す。毎フレーム、切り替えの処理と画面表示の両方から呼ばれる
std::vector<int> GameScene::SpectateCandidates()
{
    // このフェーズで見えている、観戦でない人。銃の陣営を先に、同じ陣営の中はid順(番号キーで選ぶ時に順番が変わらないように)
    std::vector<std::pair<int, int>> list;  // (陣営, id)
    for (const auto& [id, state] : RemotePlayers())
    {
        if (state.team == static_cast<int>(PlayerTeam::Neutral) || !ShouldShowRemotePlayer(state)) continue;
        list.push_back({ state.team, id });
    }
    std::sort(list.begin(), list.end());  // (陣営, id) の組で並べるので、銃の陣営(0)→盾の陣営(1)、その中はid順になる
    std::vector<int> ids;
    for (const auto& [team, id] : list) ids.push_back(id);
    return ids;
}

// 観戦の入力を読み、見る人・見方(人を追う / 自由カメラ)を切り替える。自由カメラを動かす入力もここで取っておく。
// カメラを置く前に、GameScene.cpp の update から毎フレーム呼ばれる(観戦でない時は、観戦の状態を初めに戻すだけ)
void GameScene::UpdateSpectate()
{
    if (!IsSpectating())
    {
        // 観戦をやめた・ロビーへ戻った: 次に観戦する時は、最初の人を追うところから始める
        m_specMode = SpectateMode::Follow;
        m_specTargetId = -1;
        m_specCamValid = false;
        m_specFocusValid = false;
        m_specPrevNext = m_specPrevPrev = m_specPrevToggle = false;
        return;
    }
    m_introTimer = 0.0f;  // 試合開始の「自陣を映す」演出は、観戦には自陣が無いので出さない(操作もすぐ受け付ける)

    // ボタン: 左クリック・RT=次の人 / 右クリック・LT=前の人 / Q・Y=追う⇔自由カメラ。カーソルを出している間(Esc中)は空の入力になる
    const PlayerIntent intent = m_humanController->GetIntent();
    const bool nextDown = intent.fireDown;
    const bool prevDown = intent.tackleDown;  // (構えの「切り替え方式」に左右されない、右クリック・LTそのもの)
    // 見方の切り替えはQ・パッドのYだけ(武器の持ち替えと同じボタンだが、マウスホイールでは切り替えない。回し間違えで替わらないように)
    const bool toggleDown = intent.switchWeaponDown
        && (CInputManager::GetInstance().IsKeyPressed(DIK_Q) || CGamepad::GetInstance().IsPressed(CGamepad::Y));
    // 押した瞬間だけを拾う(前のフレームで押していなくて、今押している)
    const bool nextPressed = nextDown && !m_specPrevNext;
    const bool prevPressed = prevDown && !m_specPrevPrev;
    const bool togglePressed = toggleDown && !m_specPrevToggle;
    m_specPrevNext = nextDown;
    m_specPrevPrev = prevDown;
    m_specPrevToggle = toggleDown;

    // 自由カメラを動かす入力(移動はWASD・左スティック、速くするのはShift・RB、上下はSpace/Ctrl・十字キーの上下)
    m_specMove = intent.moveAxis;
    m_specFast = intent.dashDown;
    m_specRise = 0.0f;
    if (m_cursorHidden)  // カーソルを隠して遊んでいる間だけ、上下のキーを読む(Esc でカーソルを出している間は読まない)
    {
        auto& input = CInputManager::GetInstance();
        const CGamepad& pad = CGamepad::GetInstance();
        if (input.IsKeyPressed(DIK_SPACE) || pad.IsPressed(CGamepad::DUp))      m_specRise += 1.0f;
        if (input.IsKeyPressed(DIK_LCONTROL) || pad.IsPressed(CGamepad::DDown)) m_specRise -= 1.0f;
    }

    const std::vector<int> ids = SpectateCandidates();
    const auto found = std::find(ids.begin(), ids.end(), m_specTargetId);
    const int index = (found != ids.end()) ? static_cast<int>(found - ids.begin()) : -1;  // 今追っている人が何番目か(-1=いない)
    const float now = static_cast<float>(ImGui::GetTime());
    // newId の人を追う見方にする。人か見方が変わった時だけ、名前の札をぽよんと出す時刻を記録して、クリック音を鳴らす
    auto select = [&](int newId)
        {
            if (newId != m_specTargetId || m_specMode != SpectateMode::Follow)
            {
                m_specSwitchTime = now;
                SoundManager::Play(Se::UiClick, 0.7f, 1.2f);
            }
            m_specTargetId = newId;
            m_specMode = SpectateMode::Follow;
        };

    // 見方の切り替え: 人を追う → 自由カメラ、自由カメラ → 前に追っていた人(いなくなっていれば一覧の最初の人)を追う
    if (togglePressed)
    {
        if (m_specMode == SpectateMode::Follow)
        {
            m_specMode = SpectateMode::Free;  // 今のカメラの位置から、そのまま自由に動かせるようにする
            m_specSwitchTime = now;
            SoundManager::Play(Se::UiClick, 0.7f, 0.9f);
        }
        else if (!ids.empty())
        {
            select(index >= 0 ? m_specTargetId : ids.front());
        }
    }
    // 見る人を替えるのは、人を追っている時だけ。自由カメラの時のクリックで人を追う見方へ戻すと、
    // 押し間違えでカメラが飛んでしまうため。自由カメラ⇔人を追うの切り替えは、Q・Yだけにする
    if (!ids.empty() && m_specMode == SpectateMode::Follow)
    {
        const int count = static_cast<int>(ids.size());
        // 次・前の人へ(端まで行ったら反対の端へ回る。まだ誰も追っていない時(index=-1)は、次=最初の人)
        if (nextPressed)
        {
            select(ids[(index + 1) % count]);
        }
        else if (prevPressed)
        {
            select(ids[(index - 1 + count * 2) % count]);
        }
        // 番号キー(1〜8)で、右の一覧の番号の人を直接選ぶ
        if (m_cursorHidden)
        {
            const int keys[8] = { DIK_1, DIK_2, DIK_3, DIK_4, DIK_5, DIK_6, DIK_7, DIK_8 };
            for (int i = 0; i < 8 && i < count; i++)
            {
                if (CInputManager::GetInstance().IsKeyTriggered(keys[i])) select(ids[i]);
            }
        }
        // 追っていた人が抜けた・まだ決めていない: 最初の人を追う
        if (m_specMode == SpectateMode::Follow && std::find(ids.begin(), ids.end(), m_specTargetId) == ids.end())
        {
            m_specTargetId = ids.front();
            m_specSwitchTime = now;
        }
    }
}

// 観戦のカメラを置く。人を追う見方なら、その人の肩越しの後ろから(いつものカメラと同じ壁よけ)。
// 追う人がいない・自由カメラなら、見ている向きへ自由に飛ぶ。観戦の間、カメラを更新する時(GameSceneCamera.cpp)に毎フレーム呼ばれる
void GameScene::SpectateCamera(float deltaSeconds)
{
    const float yaw = m_player->GetYaw();      // 視点の向き(ラジアン。マウス・右スティックで回す。観戦でも自分の視点の角度をそのまま使う)
    const float pitch = m_player->GetPitch();
    const Matrix4x4 lookRotation = Matrix4x4::CreateFromYawPitchRoll(yaw, pitch, 0.0f);
    const Vector3 forward = Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), lookRotation);  // 見ている向き
    const Vector3 right = Vector3::TransformNormal(Vector3(1.0f, 0.0f, 0.0f), Matrix4x4::CreateFromYawPitchRoll(yaw, 0.0f, 0.0f));  // 見ている向きの右(水平)
    m_cameraBlend = 0.0f;
    m_selfModelHidden = true;  // 観戦は自分のキャラを持たない
    m_camFrozen = false;
    m_camera.SetFovDeg(m_cameraFovDeg);

    // 追う人の今の状態(いなければ自由カメラで見る)
    const PlayerState* target = nullptr;
    if (m_specMode == SpectateMode::Follow && m_specTargetId >= 0)
    {
        const auto& remote = RemotePlayers();
        const auto it = remote.find(m_specTargetId);
        if (it != remote.end()) target = &it->second;
    }

    if (target)
    {
        // 追う見方: 選んだ人の後ろ(視点の向きの反対側)から。マウス・右スティックで、その人のまわりを回り込める
        const float height = RemoteBounds(*target).y;
        const Vector3 foot(target->posX, target->posY, target->posZ);
        const Vector3 wantFocus = foot + Vector3(0.0f, RemoteGroundOffset(*target) + height * 0.8f, 0.0f);  // 頭の少し下を見る
        // 注視点は追いかけて寄せる。人を替えた直後はゆっくり(すっと移る)、追っている間は速く(遅れて画面の端へずれないように)
        const bool switching = (static_cast<float>(ImGui::GetTime()) - m_specSwitchTime) < 0.6f;
        const float tau = switching ? 0.12f : 0.035f;  // 寄せる速さの目安(秒。この時間で残りの約63%を詰める)
        if (!m_specFocusValid)
        {
            m_specFocus = wantFocus;
            m_specFocusValid = true;
        }
        m_specFocus += (wantFocus - m_specFocus) * (1.0f - std::exp(-deltaSeconds / tau));

        const float distance = m_cameraDistance + height * 0.6f;  // 大きいモデル(ドラゴンなど)ほど、少し離れて全身が入るように

        // 肩越しに見る(いつものカメラと同じ)。真後ろだと追っている人の体で、その人が見ている先がふさがるため。
        // 右がすぐ壁の時は左肩へ持ち替える(UpdateShoulderSide が m_cameraSide を +1/-1 の間で動かす)。肩の点が壁に埋まる時は、壁の手前まで縮める
        Vector3 focus = m_specFocus;  // 回り込みの中心(肩の上)
        {
            {
                const float shoulder = 0.7f + height * 0.15f;  // 肩へずらす量(m。大きいモデルほど外へ)
                UpdateShoulderSide(m_specFocus, right, -forward, shoulder, distance, deltaSeconds);
                const Vector3 sp = m_specFocus + right * (shoulder * m_cameraSide);
                focus = m_specFocus + (sp - m_specFocus) * MapLayout::FirstHitFraction(m_specFocus, sp, m_cameraWallMargin);
            }
        }

        const Vector3 desired = focus - forward * distance;
        // 壁の向こうへ回り込まないよう、壁に当たる手前で止める(縮む時はすぐ、戻る時はゆっくり。いつものカメラと同じ)
        const float allowed = MapLayout::FirstHitFraction(focus, desired, m_cameraWallMargin);
        if (allowed < m_cameraClipRatio) m_cameraClipRatio = allowed;
        else m_cameraClipRatio += (allowed - m_cameraClipRatio) * (1.0f - std::exp(-m_cameraReturnSpeed * deltaSeconds));
        Vector3 cameraPos = focus + (desired - focus) * m_cameraClipRatio;
        // 後ろが壁で寄った時は、少し上から見る(いつものカメラと同じ。最大1.2m。上がる時は速く、下がる時はゆっくり)
        {
            const float pull = std::clamp((1.0f - m_cameraClipRatio - 0.1f) / 0.6f, 0.0f, 1.0f);
            const float want = m_cameraWallLift ? 1.2f * pull : 0.0f;
            m_cameraLift += (want - m_cameraLift) * (1.0f - std::exp(-deltaSeconds / ((want > m_cameraLift) ? 0.08f : 0.25f)));
            cameraPos.y += m_cameraLift;
        }
        constexpr float kMinHeight = 0.4f;  // カメラの一番低い高さ(m。床の下へもぐらない)
        // 低すぎる時は、注視点とカメラを結ぶ線の上で、高さがちょうど kMinHeight になる所まで注視点へ寄せる
        if (cameraPos.y < kMinHeight && focus.y > kMinHeight)
        {
            cameraPos = focus + (cameraPos - focus) * ((focus.y - kMinHeight) / (focus.y - cameraPos.y));
        }
        cameraPos = MapLayout::KeepPointOffBlocks(cameraPos, kCameraSurfaceClearance);
        m_camera.SetPosition(cameraPos);
        m_camera.SetLookat(focus + forward * 4.0f + Vector3(0.0f, m_cameraLift * 0.85f, 0.0f));  // 注視点の4m前を見る(寄っても真下を向かないように)
        m_specCamPos = cameraPos;  // 自由カメラへ切り替えたら、ここから動かす
        m_specCamValid = true;
        return;
    }

    // 自由カメラ: 見ている向きへ飛ぶ(壁はすり抜ける)。マップの外と、高すぎ・低すぎの所へは行かない
    if (!m_specCamValid)
    {
        // 初めて: マップの南の端(銃の陣営の側)の、高さ14mの所に置く
        m_specCamPos = MapLayout::ClampToInterior(Vector3(0.0f, 14.0f, -1000.0f), 2.0f);
        m_specCamValid = true;
    }
    m_specFocusValid = false;  // 次に人を追う時は、その人の所から始める
    // 前後は見ている向き(上下の傾きも含む)、左右は水平、上下はまっすぐ上下へ動かす。斜めでも速くならないよう長さを1までにする
    Vector3 move = forward * m_specMove.y + right * m_specMove.x + Vector3(0.0f, m_specRise, 0.0f);
    if (move.LengthSquared() > 1.0f) move.Normalize();
    const float speed = m_specFast ? 30.0f : 12.0f;  // m/秒(速くするボタンで2.5倍)
    m_specCamPos += move * speed * deltaSeconds;
    m_specCamPos = MapLayout::ClampToInterior(m_specCamPos, 0.5f);  // 外周の柵の内側(0.5m 内)に収める
    m_specCamPos.y = std::clamp(m_specCamPos.y, 0.6f, 40.0f);       // 高さは 0.6〜40m
    m_camera.SetPosition(m_specCamPos);
    m_camera.SetLookat(m_specCamPos + forward);
}

// 観戦の画面表示。「名前の板 → 左右の矢印 → 操作の案内 → 見られる人の一覧」の部品を順に描く(部品はこの下に同じ順で並ぶ)。
// DebugUI に登録した HUD の関数として毎フレーム呼ばれる。結果画面・画面の切り替えの幕の間は出さない
void GameScene::DrawSpectateHud()
{
    if (!IsSpectating() || IsResultScreen() || m_coverTimer > 0.0f)
    {
        return;
    }
    SpectateHudFrame f;
    f.dl = ImGui::GetForegroundDrawList();
    f.jpFont = ImGui::GetFont();                                                               // 日本語の文字
    f.displayFont = DebugUI::GetDisplayFont() ? DebugUI::GetDisplayFont() : f.jpFont;          // 英字の札
    f.W = ImGui::GetIO().DisplaySize.x;
    f.H = ImGui::GetIO().DisplaySize.y;
    f.s = std::max(0.6f, f.H / 1080.0f);  // 画面の高さに合わせた倍率
    f.now = static_cast<float>(ImGui::GetTime());
    f.pad = CInputManager::GetInstance().IsPadLastUsed();  // 最後に触ったのがパッドなら、パッドのボタン名

    const std::vector<int> ids = SpectateCandidates();
    const auto& remote = RemotePlayers();
    const auto targetIt = remote.find(m_specTargetId);
    f.following = (m_specMode == SpectateMode::Follow && targetIt != remote.end());
    f.target = f.following ? &targetIt->second : nullptr;

    ImVec2 p0, p1;  // 名前の板の左上・右下(左右の矢印を板の外に置くため)
    DrawSpectateNamePlate(f, !ids.empty(), p0, p1);
    if (f.following && ids.size() > 1)
    {
        DrawSpectateSwitchArrows(f, p0, p1);  // 左右に「前の人」「次の人」の矢印(人を追っている時だけ)
    }
    DrawSpectateGuide(f);
    if (m_lateJoinSpectating && !m_scoreboardHeld)
    {
        // 試合の途中に入った人へ: なぜ観戦なのかを上に出しておく(次の試合からは、ロビーで選んだ陣営で遊べる)
        PopUI::PillCentered(f.dl, f.jpFont, 24.0f * f.s, ImVec2(f.W * 0.5f, f.H * 0.17f), PopUI::Grape, PopUI::Cream,
            "試合の途中に入ったので、この試合は観戦です(次の試合から遊べます)");
    }
    if (!ids.empty())
    {
        DrawSpectateList(f, ids, remote);
    }
}

// 観戦の表示で使う陣営の色(銃の陣営=ピーチ色、盾の陣営=空色)
static ImU32 SpectateTeamColor(int team)
{
    return (team == static_cast<int>(PlayerTeam::Gun)) ? PopUI::Peach : PopUI::Sky;
}

// 下の真ん中: 「WATCHING」の札と、今見ている人の名前・陣営・ふっとび%(切り替えた時にぽよんと出る)。
// 自由カメラの時は「自由カメラ」と出す。anyone=見られる人がいるか。p0・p1 に板の左上・右下(ピクセル)を返す
void GameScene::DrawSpectateNamePlate(const SpectateHudFrame& f, bool anyone, ImVec2& p0, ImVec2& p1)
{
    ImDrawList* dl = f.dl;
    const float s = f.s;
    const float pop = PopUI::Bounce(std::clamp((f.now - m_specSwitchTime) / 0.35f, 0.0f, 1.0f));  // 切り替えてから0.35秒の弾み(名前の大きさに使う)
    const ImVec2 center(f.W * 0.5f, f.H * 0.80f);
    std::string name = "自由カメラ";
    ImU32 color = PopUI::Lavender;
    std::string sub;  // 名前の下の一言
    if (f.following)
    {
        const PlayerState& st = *f.target;
        name = ExtractNickname(st.nickname, sizeof(st.nickname));
        color = SpectateTeamColor(st.team);
        sub = (st.team == static_cast<int>(PlayerTeam::Gun)) ? "銃の陣営" : "盾の陣営";
        sub += st.isAlive ? ("  ふっとび " + std::to_string(static_cast<int>(st.knockPct)) + "%") : "  やられ中";
    }
    else
    {
        sub = anyone ? "好きな所へ飛んで見られます" : "まだ誰もいません";
    }
    const float nameSize = 46.0f * s * (0.85f + 0.15f * pop);
    const ImVec2 nameTs = PopUI::TextSize(f.jpFont, nameSize, name.c_str());
    const ImVec2 subTs = PopUI::TextSize(f.jpFont, 26.0f * s, sub.c_str());
    const float boxW = std::max(nameTs.x, subTs.x) + 70.0f * s;
    const float boxH = nameTs.y + subTs.y + 30.0f * s;
    p0 = ImVec2(center.x - boxW * 0.5f, center.y - boxH * 0.5f);
    p1 = ImVec2(center.x + boxW * 0.5f, center.y + boxH * 0.5f);
    PopUI::Panel(dl, p0, p1, PopUI::WithAlpha(PopUI::Grape, 0.93f), 22.0f * s, 3.5f * s, color);
    PopUI::PillCentered(dl, f.displayFont, 22.0f * s, ImVec2(center.x, p0.y - 4.0f * s), PopUI::Pink, PopUI::Cream, "WATCHING");
    PopUI::TextCentered(dl, f.jpFont, nameSize, ImVec2(center.x, p0.y + 12.0f * s + nameTs.y * 0.5f + 4.0f * s), color, name.c_str());
    PopUI::TextCentered(dl, f.jpFont, 26.0f * s, ImVec2(center.x, p1.y - 12.0f * s - subTs.y * 0.5f), PopUI::Cream, sub.c_str());
}

// 名前の板の左右に「前の人」「次の人」の矢印と、ボタン名の札
void GameScene::DrawSpectateSwitchArrows(const SpectateHudFrame& f, const ImVec2& p0, const ImVec2& p1)
{
    ImDrawList* dl = f.dl;
    const float s = f.s;
    const float centerY = f.H * 0.80f;  // 名前の板の真ん中の高さ(DrawSpectateNamePlate と同じ)
    const float bob = std::sin(f.now * 4.0f) * 4.0f * s;  // ゆらゆら(押せることが分かるように)
    const char* prevKey = f.pad ? "LT" : "右クリック";
    const char* nextKey = f.pad ? "RT" : "左クリック";
    // 矢印とボタン名の札は、板の外に置く。「右クリック」「左クリック」のような長い文字が板にかぶると読みにくいので、
    // 札の幅を測って、板から離して置く
    const float chipSize = 22.0f * s;  // 札の文字の大きさ
    const float gapOut = 14.0f * s;    // 板と札の間
    const ImVec2 prevTs = PopUI::TextSize(f.jpFont, chipSize, prevKey);
    const ImVec2 nextTs = PopUI::TextSize(f.jpFont, chipSize, nextKey);
    const float prevW = prevTs.x + chipSize * 1.1f;  // 札の幅(PopUI::Pillの余白込み)
    const float nextW = nextTs.x + chipSize * 1.1f;
    const float prevX = p0.x - gapOut - prevW * 0.5f;  // 左の札の真ん中
    const float nextX = p1.x + gapOut + nextW * 0.5f;  // 右の札の真ん中
    PopUI::TextCentered(dl, f.displayFont, 40.0f * s, ImVec2(prevX - bob, centerY - 16.0f * s), PopUI::Lemon, "<");
    PopUI::TextCentered(dl, f.displayFont, 40.0f * s, ImVec2(nextX + bob, centerY - 16.0f * s), PopUI::Lemon, ">");
    PopUI::PillCentered(dl, f.jpFont, chipSize, ImVec2(prevX, centerY + 24.0f * s), PopUI::Lemon, PopUI::Cream, prevKey);
    PopUI::PillCentered(dl, f.jpFont, chipSize, ImVec2(nextX, centerY + 24.0f * s), PopUI::Lemon, PopUI::Cream, nextKey);
}

// 下の段: 操作の案内(札 + すること)。人を追っている時と自由カメラの時で中身が変わる
void GameScene::DrawSpectateGuide(const SpectateHudFrame& f)
{
    ImDrawList* dl = f.dl;
    const float s = f.s;
    const bool pad = f.pad;
    struct Guide { const char* chip; const char* text; };
    std::vector<Guide> guides;
    if (f.following)
    {
        guides.push_back({ pad ? "RT / LT" : "クリック", "見る人を替える" });
        if (!pad) guides.push_back({ "1〜8", "番号の人を見る" });
        guides.push_back({ pad ? "右スティック" : "マウス", "まわりを見る" });
        guides.push_back({ pad ? "Y" : "Q", "自由カメラへ" });
        guides.push_back({ pad ? "ビュー" : "Tab", "メンバー" });
    }
    else
    {
        guides.push_back({ pad ? "左スティック" : "WASD", "移動" });
        guides.push_back({ pad ? "十字キー上下" : "Space / Ctrl", "上下" });
        guides.push_back({ pad ? "RB" : "Shift", "速く" });
        guides.push_back({ pad ? "Y" : "Q", "人を追う" });
        guides.push_back({ pad ? "ビュー" : "Tab", "メンバー" });
    }
    const float chipSize = 24.0f * s;  // 札の文字の大きさ
    const float textSize = 26.0f * s;  // することの文字の大きさ
    const float gap = 26.0f * s;       // 案内どうしの間
    // 全部の案内の幅を先に測り、横の真ん中にそろえてから左から順に並べる
    float total = 0.0f;
    for (const Guide& g : guides)
    {
        const ImVec2 cts = PopUI::TextSize(f.jpFont, chipSize, g.chip);
        total += cts.x + chipSize * 1.1f + 8.0f * s + PopUI::TextSize(f.jpFont, textSize, g.text).x + gap;
    }
    total -= gap;
    float x = f.W * 0.5f - total * 0.5f;
    const float y = f.H * 0.905f;
    for (const Guide& g : guides)
    {
        const ImVec2 chip = PopUI::Pill(dl, f.jpFont, chipSize, ImVec2(x, y - (PopUI::TextSize(f.jpFont, chipSize, g.chip).y + chipSize * 0.36f) * 0.5f), PopUI::Lemon, PopUI::Cream, g.chip);  // (濃い字は縁取りと同じ色でつぶれるので、白い字)
        x += chip.x + 8.0f * s;
        const ImVec2 ts = PopUI::TextSize(f.jpFont, textSize, g.text);
        PopUI::Text(dl, f.jpFont, textSize, ImVec2(x, y - ts.y * 0.5f), PopUI::Cream, g.text);
        x += ts.x + gap;
    }
}

// 右: 見られる人の一覧(番号・陣営の色の丸・名前。今見ている人の行は陣営の色で塗る)。番号は 1〜8 のキーで選ぶ時の番号と同じ
void GameScene::DrawSpectateList(const SpectateHudFrame& f, const std::vector<int>& ids, const std::unordered_map<int, PlayerState>& remote)
{
    ImDrawList* dl = f.dl;
    const float s = f.s;
    const float rowH = 40.0f * s;   // 1行の高さ
    const float listW = 330.0f * s; // 一覧の幅
    const float x1 = f.W - 24.0f * s;
    const float x0 = x1 - listW;
    const float y0 = f.H * 0.30f;
    PopUI::Panel(dl, ImVec2(x0, y0), ImVec2(x1, y0 + rowH * ids.size() + 20.0f * s), PopUI::WithAlpha(PopUI::GrapeDeep, 0.85f), 16.0f * s, 2.5f * s, PopUI::White);
    for (size_t i = 0; i < ids.size(); i++)
    {
        const auto it = remote.find(ids[i]);
        if (it == remote.end()) continue;
        const PlayerState& st = it->second;
        const float cy = y0 + 10.0f * s + rowH * (i + 0.5f);
        const bool current = f.following && ids[i] == m_specTargetId;
        if (current)
        {
            dl->AddRectFilled(ImVec2(x0 + 6.0f * s, cy - rowH * 0.45f), ImVec2(x1 - 6.0f * s, cy + rowH * 0.45f), PopUI::WithAlpha(SpectateTeamColor(st.team), 0.45f), rowH * 0.45f);
        }
        dl->AddCircleFilled(ImVec2(x0 + 26.0f * s, cy), 13.0f * s, SpectateTeamColor(st.team), 16);
        const std::string number = std::to_string(i + 1);
        PopUI::TextCentered(dl, f.jpFont, 18.0f * s, ImVec2(x0 + 26.0f * s, cy), PopUI::Cream, number.c_str());
        const std::string name = ExtractNickname(st.nickname, sizeof(st.nickname));
        const ImU32 nameColor = st.isAlive ? PopUI::Cream : PopUI::WithAlpha(PopUI::Cream, 0.45f);  // やられ中の人は薄く
        const ImVec2 ts = PopUI::TextSize(f.jpFont, 24.0f * s, name.c_str());
        dl->PushClipRect(ImVec2(x0, cy - rowH), ImVec2(x1 - 12.0f * s, cy + rowH), true);  // 長い名前は一覧の中で切る
        PopUI::Text(dl, f.jpFont, 24.0f * s, ImVec2(x0 + 46.0f * s, cy - ts.y * 0.5f), nameColor, name.c_str());
        dl->PopClipRect();
    }
}

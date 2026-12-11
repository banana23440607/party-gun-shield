// GameSceneの中だけで使う小さな道具の中身(当たり判定の箱・押し出し・カメラ・カーソル・振動・描く道具)。宣言と説明はGameSceneHelpers.h
#include "GameScenePch.h"  // よく使うヘッダーをまとめて1回だけ読んだ物(プリコンパイル済みヘッダー。必ず最初に)

namespace GameSceneHelpers
{
    // 自分の体の大きさの倍率(アイテムの「ジャンボ」の間は大きい。GameScene::UpdateItemsが毎フレーム入れる)。宣言はGameSceneHelpers.h
    float g_selfBodyScale = 1.0f;

    // ホストを決める並び順。接続した時刻が早い方、同じ時刻(ミリ秒まで同じ)ならプレイヤーIDの小さい方を先にする。
    // 時刻だけで比べると、同じ時刻の2人がどちらも自分をホストだと思ってしまうため。AがBより先ならtrue
    bool ConnectedEarlier(long long epochA, int idA, long long epochB, int idB)
    {
        return epochA < epochB || (epochA == epochB && idA < idB);
    }

    // "host:port" 形式の文字列をホストとポートに分解する(ポート省略時はdefaultPortを使う)
    // playit.gg等のトンネルはGAME_PORTと異なる外部ポートを発行するため、ポートまで入力できるようにしている
    void ParseHostPort(const std::string& input, std::string& outHost, int& outPort, int defaultPort)
    {
        const size_t colonPos = input.rfind(':');
        if (colonPos == std::string::npos)
        {
            outHost = input;
            outPort = defaultPort;
            return;
        }
        outHost = input.substr(0, colonPos);
        outPort = std::atoi(input.substr(colonPos + 1).c_str());
    }

    // PlayerState.nickname(固定長char配列)を、ヌル終端が無い場合でも安全にstd::stringへ変換する
    // (サーバー側のroomCode受信処理と同じ考え方。strlenだと未初期化領域を読み進めてしまう恐れがあるため使わない)
    std::string ExtractNickname(const char* nickname, size_t bufSize)
    {
        return std::string(nickname, strnlen(nickname, bufSize));
    }

    // PlayerState.modelId(固定長char配列)を安全にstd::stringへ変換する(nicknameと同じ理由)
    std::string ExtractModelId(const char* modelId, size_t bufSize)
    {
        return std::string(modelId, strnlen(modelId, bufSize));
    }

    // 自分が選んだモデルの当たり判定サイズ(幅・高さ・奥行(m)、ScaleForModel補正込み)を得る。
    // モデルごとに実際のサイズが大きく違う(竜と人型など)ため、全員同じ固定値ではなく、モデルを測った値を使う
    Vector3 SelfBounds()
    {
        return ModelCatalog::BoundsForModel(GameSession::GetModelId()) * g_selfBodyScale;
    }

    // 相手プレイヤーの当たり判定サイズを得る(PlayerState.modelIdから逆引き)
    Vector3 RemoteBounds(const PlayerState& state)
    {
        return ModelCatalog::BoundsForModel(ExtractModelId(state.modelId, sizeof(state.modelId))) * RemoteBodyScale(state);  // ジャンボの間は大きい
    }

    // 相手の体の大きさの倍率(ジャンボの間は大きい)
    float RemoteBodyScale(const PlayerState& state) { return BalanceConfig::BodyScaleFromFlags(state.weaponFlags); }

    // 体の当たり判定の箱(part 0=体, 1=頭)を、足元の位置・向き・大きさの倍率から作る。サーバーの審判と同じ形(BalanceConfig::BodyBoxes)
    Collision::BoundingBoxOBB BodyPartOBB(int part, const Vector3& foot, float rotY, float scale)
    {
        BalanceConfig::BodyBox b[2];
        BalanceConfig::BodyBoxes(b, scale);
        return Collision::SetOBB(Vector3(0.0f, rotY, 0.0f), foot + Vector3(0.0f, b[part].centerY, 0.0f), b[part].w, b[part].h, b[part].d);
    }

    // 壁・遮蔽物・積み木とぶつける頭の箱。モデルの頭を実際に測った形(帽子のつば・髪まで含む)で、前後左右のずれも反映する。
    // 弾の当たりに使う頭の箱(全員同じ)とは別。測れないモデルは弾と同じ箱を使い、falseを返す
    bool WallHeadShape(const std::string& modelId, float scale, Vector3& outLocalCenter, Vector3& outSize)
    {
        BalanceConfig::BodyBox b[2];
        BalanceConfig::BodyBoxes(b, scale);
        float offX = 0.0f, offZ = 0.0f, w = 0.0f, d = 0.0f;  // 測った頭の、体の真ん中からのずれと幅・奥行(倍率1)
        if (!ModelCatalog::HeadShapeForModel(modelId, offX, offZ, w, d))
        {
            outLocalCenter = Vector3(0.0f, b[1].centerY, 0.0f);
            outSize = Vector3(b[1].w, b[1].h, b[1].d);
            return false;
        }
        outLocalCenter = Vector3(offX * scale, b[1].centerY, offZ * scale);
        outSize = Vector3(w * scale, b[1].h, d * scale);
        return true;
    }

    // 上の頭の箱を、足元の位置・向きに置いたOBBにする
    Collision::BoundingBoxOBB WallHeadOBB(const std::string& modelId, const Vector3& foot, float rotY, float scale)
    {
        Vector3 local, size;  // 頭の箱の真ん中(足元から、体の向きの空間)と大きさ
        WallHeadShape(modelId, scale, local, size);
        const Vector3 center = foot + Vector3::TransformNormal(local, Matrix4x4::CreateRotationY(rotY));  // 体の向きに回して置く
        return Collision::SetOBB(Vector3(0.0f, rotY, 0.0f), center, size.x, size.y, size.z);
    }

    // 球(弾・爆発)が、体か頭の箱のどちらかに触れたか
    bool SphereHitsBody(const Collision::BoundingSphere& sphere, const Vector3& foot, float rotY, float scale)
    {
        return Collision::CollisionSphereOBB(sphere, BodyPartOBB(0, foot, rotY, scale)) || Collision::CollisionSphereOBB(sphere, BodyPartOBB(1, foot, rotY, scale));
    }

    // 自分が選んだモデルの足元オフセットを得る(オブジェクト原点が足元ちょうどにないモデルの補正用)
    float SelfGroundOffset()
    {
        return ModelCatalog::GroundOffsetForModel(GameSession::GetModelId()) * g_selfBodyScale;
    }

    // 相手プレイヤーの足元オフセットを得る
    float RemoteGroundOffset(const PlayerState& state)
    {
        return ModelCatalog::GroundOffsetForModel(ExtractModelId(state.modelId, sizeof(state.modelId))) * RemoteBodyScale(state);
    }

    // 文字の見た目の中心がcenterに来る描画位置を返す。CalcTextSizeAは行の高さ(文字の上下の余白込み)と送り幅で大きさを出すため、
    // それで中央に置くと、数字のように余白の偏った字形は円の中心から上下左右にずれて見える。字形の外形(インクの範囲)で中央に置く
    ImVec2 InkCenteredTextPos(ImFont* font, float size, const ImVec2& center, const char* text)
    {
        const float scale = size / font->FontSize;
        float penX = 0.0f;
        float minX = FLT_MAX, maxX = -FLT_MAX, minY = FLT_MAX, maxY = -FLT_MAX;
        for (const char* p = text; *p; ++p)
        {
            const ImFontGlyph* g = font->FindGlyph(static_cast<ImWchar>(static_cast<unsigned char>(*p)));
            if (!g) continue;
            minX = std::min(minX, penX + g->X0 * scale);
            maxX = std::max(maxX, penX + g->X1 * scale);
            minY = std::min(minY, g->Y0 * scale);
            maxY = std::max(maxY, g->Y1 * scale);
            penX += g->AdvanceX * scale;
        }
        if (minX > maxX)
        {
            return center;
        }
        return ImVec2(center.x - (minX + maxX) * 0.5f, center.y - (minY + maxY) * 0.5f);
    }

    // 注視点→カメラの線分上に壁があれば、壁の手前(margin分離した位置。m)までカメラを即座に引き寄せる
    // (三人称カメラが壁の裏へ回り込み、壁しか映らなくなるのを防ぐ。なめらかに戻すのは呼ぶ側の仕事)
    Vector3 ClipCameraToWalls(const Vector3& focus, const Vector3& desiredCameraPos, float margin)
    {
        const float t = MapLayout::FirstHitFraction(focus, desiredCameraPos, margin);
        return focus + (desiredCameraPos - focus) * t;
    }

    // OBB同士のめり込み量から、最小分離軸(SAT)に沿った押し出しベクトルを求める。
    // プレイヤーの回転はY軸(yaw)のみなので、XZ平面の分離軸4本(お互いのローカルX軸・Z軸)+
    // Y方向の単純な区間重なりだけで足りる(ピッチ・ロールが無いため15軸フルSATは不要)。
    // moverをblockから遠ざける向きのベクトルをoutPushへ入れ、実際に重なっていればtrueを返す
    // allowVertical=falseなら、高さ方向へは押し出さない(ばね床で跳んだ時などに壁・遮蔽物の上に乗れないよう、横へ弾き出す)
    bool ComputeOBBPushOut(const Collision::BoundingBoxOBB& mover, const Collision::BoundingBoxOBB& block, Vector3& outPush, bool allowVertical)
    {
        const Vector3 centerDelta = mover.worldcenter - block.worldcenter;

        const Vector3 candidateAxes[4] = { mover.axisX, mover.axisZ, block.axisX, block.axisZ };

        float bestOverlap = FLT_MAX;
        Vector3 bestAxis(1.0f, 0.0f, 0.0f);
        bool foundAxis = false;

        for (const auto& raw : candidateAxes)
        {
            Vector3 axis(raw.x, 0.0f, raw.z);  // 高さ成分を落としてXZ平面へ投影
            float len = axis.Length();
            if (len < 1e-5f)
            {
                continue;
            }
            axis *= (1.0f / len);

            auto projectHalfExtent = [&](const Collision::BoundingBoxOBB& box)
                {
                    return std::fabs(box.axisX.x * axis.x + box.axisX.z * axis.z) * (box.lengthx * 0.5f)
                         + std::fabs(box.axisZ.x * axis.x + box.axisZ.z * axis.z) * (box.lengthz * 0.5f);
                };

            const float distOnAxis = centerDelta.x * axis.x + centerDelta.z * axis.z;
            const float overlap = projectHalfExtent(mover) + projectHalfExtent(block) - std::fabs(distOnAxis);

            if (overlap <= 0.0f)
            {
                return false;  // このXZ軸では実際には重なっていない(呼び出し側のCollisionOBBと食い違う場合の保険)
            }

            if (overlap < bestOverlap)
            {
                bestOverlap = overlap;
                bestAxis = (distOnAxis < 0.0f) ? -axis : axis;  // moverをblockから遠ざける向きにする
                foundAxis = true;
            }
        }

        // Y方向(高さ)の単純な区間重なりも候補に入れる(高さがズレている場合はそちらを優先することもある)
        const float moverMinY = mover.worldcenter.y - mover.lengthy * 0.5f;
        const float moverMaxY = mover.worldcenter.y + mover.lengthy * 0.5f;
        const float blockMinY = block.worldcenter.y - block.lengthy * 0.5f;
        const float blockMaxY = block.worldcenter.y + block.lengthy * 0.5f;
        const float overlapY = std::min(moverMaxY, blockMaxY) - std::max(moverMinY, blockMinY);

        if (allowVertical && overlapY < bestOverlap)
        {
            bestOverlap = overlapY;
            bestAxis = Vector3(0.0f, (mover.worldcenter.y < block.worldcenter.y) ? -1.0f : 1.0f, 0.0f);
            foundAxis = true;
        }

        if (!foundAxis)
        {
            return false;
        }

        outPush = bestAxis * bestOverlap;
        return true;
    }

    // 指定した形の輪郭方向を、パラメータt(0~1)から求める(長さは正規化した半径をそのまま表す)
    Vector2 ShapeDir(BurstShapeType shape, float t)
    {
        float theta = t * DirectX::XM_2PI;
        switch (shape)
        {
        case BurstShapeType::Heart:
        {
            // 古典的なハート曲線のパラメトリック式。おおよその最大半径(17)で正規化する
            float x = 16.0f * powf(sinf(theta), 3.0f);
            float y = 13.0f * cosf(theta) - 5.0f * cosf(2.0f * theta) - 2.0f * cosf(3.0f * theta) - cosf(4.0f * theta);
            return Vector2(x / 17.0f, y / 17.0f);
        }
        case BurstShapeType::Star:
        {
            // 外側の頂点と内側の頂点を交互に線形補間して、五芒星の輪郭を作る
            const int points = 5;
            const float outerR = 1.0f;
            const float innerR = 0.42f;
            float segAngle = DirectX::XM_PI / points;
            int segIndex = static_cast<int>(theta / segAngle);
            float segT = (theta - segIndex * segAngle) / segAngle;
            float r0 = (segIndex % 2 == 0) ? outerR : innerR;
            float r1 = (segIndex % 2 == 0) ? innerR : outerR;
            float r = r0 + (r1 - r0) * segT;
            return Vector2(r * cosf(theta), r * sinf(theta));
        }
        case BurstShapeType::Flower:
        {
            // バラ曲線 r = |cos(k*θ)| で花びら模様を作る(kの数だけ花びらのペアができる)
            const float k = 5.0f;
            float r = fabsf(cosf(k * theta));
            return Vector2(r * cosf(theta), r * sinf(theta));
        }
        case BurstShapeType::Cross:
        {
            // 十字(プラス記号)の12角形の輪郭を、頂点間を補間しながらなぞる
            const float a = 0.3f, b = 1.0f;
            const Vector2 verts[12] = {
                { a, a}, { a, b}, {-a, b}, {-a, a}, {-b, a}, {-b,-a},
                {-a,-a}, {-a,-b}, { a,-b}, { a,-a}, { b,-a}, { b, a}
            };
            float segT = t * 12.0f;
            int idx = static_cast<int>(segT);
            if (idx >= 12) idx = 11;
            float localT = segT - idx;
            Vector2 v0 = verts[idx];
            Vector2 v1 = verts[(idx + 1) % 12];
            return Vector2(
                v0.x + (v1.x - v0.x) * localT,
                v0.y + (v1.y - v0.y) * localT);
        }
        default:  // BurstShapeType::Ring
            return Vector2(cosf(theta), sinf(theta));
        }
    }

    // マウスカーソルをゲームウィンドウ内に閉じ込める(マウス非表示中に他モニタ/裏画面へ出て行かないようにする)
    // 閉じ込め(ClipCursor)はOS全体で1つしか無いため、手前(フォアグラウンド)にあるウィンドウだけが行う。
    // 裏のウィンドウも閉じ込め直すと、ランチャーで2窓を並べた時に両方が奪い合い、
    // カーソルが2窓の境目(画面中央)に挟まって動かせなくなるため
    void ConfineCursorToWindow()
    {
        if (GetForegroundWindow() != Application::GetWindow())
        {
            return;
        }

        RECT clientRect{};
        GetClientRect(Application::GetWindow(), &clientRect);

        POINT topLeft{ clientRect.left, clientRect.top };
        POINT bottomRight{ clientRect.right, clientRect.bottom };
        ClientToScreen(Application::GetWindow(), &topLeft);
        ClientToScreen(Application::GetWindow(), &bottomRight);

        RECT screenRect{ topLeft.x, topLeft.y, bottomRight.x, bottomRight.y };
        ClipCursor(&screenRect);
    }

    // カーソルの表示状態を「絶対値」で設定する。
    // Win32のShowCursorは内部カウンタ方式(0以上で表示)で、ShowCursor(TRUE)/(FALSE)を対で呼ばないと
    // カウンタがズレて「FALSEを1回呼んだのにまだ見えている」状態になる。カウンタが目的の側へ回り切るまでループする
    void SetCursorShown(bool shown)
    {
        if (shown)
        {
            int c = ShowCursor(TRUE);
            while (c < 0) { c = ShowCursor(TRUE); }
        }
        else
        {
            int c = ShowCursor(FALSE);
            while (c >= 0) { c = ShowCursor(FALSE); }
        }
    }

    // パッドを震わせる。low=重い振動、high=軽い振動(0〜1)、seconds=長さ。
    // オプションの「振動」がオフなら震わせず、強さの設定を掛けてから鳴らす
    void PadRumble(float low, float high, float seconds)
    {
        CGamepad::GetInstance().Rumble(low, high, seconds, GameSession::VibrationScale(), GetTickCount());
    }

    // 弾の種類(普通・溜め撃ち・曲射)ごとの発射の音
    Se ShotSound(int kind)
    {
        if (kind == static_cast<int>(Player::ShotKind::Charged)) return Se::FireCharged;
        if (kind == static_cast<int>(Player::ShotKind::Arc))     return Se::FireArc;
        return Se::Fire;
    }

    // 中心c・横半径rx・縦半径ryの盾の形を、塗り+縁取りで描く
    void DrawShieldShape(ImDrawList* dl, ImVec2 c, float rx, float ry, ImU32 fill, ImU32 rim, float rimThickness)
    {
        ImVec2 pts[kShieldOutlineCount];
        for (int i = 0; i < kShieldOutlineCount; i++)
        {
            pts[i] = ImVec2(c.x + kShieldOutline[i].x * rx, c.y + kShieldOutline[i].y * ry);
        }
        dl->AddConvexPolyFilled(pts, kShieldOutlineCount, fill);
        dl->AddPolyline(pts, kShieldOutlineCount, rim, ImDrawFlags_Closed, rimThickness);
    }

    // 画面下に出す一人称の盾の配置。raise01は0=構えただけ(下に控える)、1=ガード中(レティクルの少し下までせり上がる)。
    // 基準点(既定は画面下辺の中央)から、盾の高さのうち画面に出ている割合だけ上に出す
    ShieldOverlayGeom ComputeShieldOverlay(float raise01)
    {
        const float s = HudLayout::Scale(HudElement::ShieldOverlay);
        const ImVec2 base = HudLayout::Position(HudElement::ShieldOverlay);
        const float height = static_cast<float>(Application::GetHeight()) * 0.62f * s;
        const float visible = 0.30f + (0.85f - 0.30f) * std::clamp(raise01, 0.0f, 1.0f);
        ShieldOverlayGeom g{};
        g.halfH = height * 0.5f;
        g.halfW = height * 0.4f;
        g.center = ImVec2(base.x, base.y - height * visible + g.halfH);
        return g;
    }
}

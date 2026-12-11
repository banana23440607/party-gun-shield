#include "HowToPlay.h"
#include "PopUI.h"  // ポップなUIの色と部品
#include "DebugUI.h"
#include "../Input/Inputmanager.h"
#include "CTexture.h"
#include "../Audio/SoundManager.h"  // アイリスが開く時の音
#include "../../../shared/BalanceConfig.h"  // ルールに出す数字(試合の調整値)
#include "../imgui/imgui_internal.h"  // 窓ごとの文字の倍率(FontWindowScale)を読むため
#include <algorithm>
#include <cmath>
#include <cstdio>  // snprintf(ルールの数字)
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// 遊び方。1枚の表にまとめると文字が小さく見づらいので、画面全体を使い、
// 「コントローラー」「コントローラーの得意技」「キーボード・マウス」「キーボードの得意技」の4ページに分けて大きな文字で出す。
// 文字は遊び方専用の36pxのフォント(DebugUIが、ここで使う文字だけを入れて作る)で描き、画面の大きさに合わせて縮める
namespace
{
    bool s_guideShown = false;  // この起動で、遊び方(操作の一覧)を開いたことがあるか

    // ---------- 色 ----------
    const ImVec4 kGunColor(1.0f, 0.6f, 0.25f, 1.0f);      // 銃の陣営(オレンジ)
    const ImVec4 kShieldColor(0.3f, 0.7f, 1.0f, 1.0f);    // 盾の陣営(水色)
    const ImVec4 kHeadColor(0.9f, 0.94f, 1.0f, 1.0f);     // 見出し
    const ImVec4 kSubColor(0.66f, 0.71f, 0.8f, 1.0f);     // 補足の文字
    const ImU32  kGunU32 = IM_COL32(255, 153, 64, 255);
    const ImU32  kShieldU32 = IM_COL32(77, 179, 255, 255);
    const ImU32  kPadChipU32 = IM_COL32(250, 215, 90, 255);   // パッドのボタン名の札(黄色)
    const ImU32  kTextU32 = IM_COL32(240, 244, 250, 255);     // 説明の文字
    const ImU32  kInkU32 = IM_COL32(18, 20, 26, 255);         // 札の上の文字

    // 陣営の区別
    enum Team { Common = 0, GunOnly = 1, ShieldOnly = 2 };

    // ---------- パッドの画像 ----------
    constexpr float kPadImageW = 440.0f;  // パッドの画像(Assets/Texture/HowToPlay/controller.png)の元の大きさ
    constexpr float kPadImageH = 295.0f;

    CTexture* PadTexture()
    {
        static std::unique_ptr<CTexture> s_texture;  // 読み込んだ画像
        static bool s_tried = false;                 // 読み込みを試したか(失敗しても毎フレーム試さない)
        if (!s_tried)
        {
            s_tried = true;
            const char* path = "Assets/Texture/HowToPlay/controller.png";
            if (std::filesystem::exists(path))
            {
                auto tex = std::make_unique<CTexture>();
                if (tex->Load(std::string(path)) && tex->GetSRV())
                {
                    s_texture = std::move(tex);
                }
            }
        }
        return s_texture.get();
    }

    // ---------- 1ページ目「コントローラー」: 全員が使う操作。パッドの図からボタンへ線を引く ----------
    struct Callout
    {
        const char* button;  // ボタン名(札にする)
        float       ax, ay;  // ボタンの位置(パッドの画像の中のピクセル)
        bool        left;    // 図の左に書くか
        const char* text;    // すること(短く)
    };
    const Callout kCallouts[] =
    {
        { "LT",           112.0f,  34.0f, true,  "突進(盾の時)" },
        { "ビュー",       194.0f,  93.0f, true,  "スコアを見る" },
        { "左スティック", 127.0f,  94.0f, true,  "移動" },
        { "十字キー",     175.0f, 158.0f, true,  "メニューで選ぶ" },
        { "RT",           328.0f,  34.0f, false, "射撃 / ガード" },
        { "RB",           280.0f,  45.0f, false, "ダッシュ" },
        { "Y",            311.0f,  71.0f, false, "武器の切り替え" },
        { "メニュー",     245.0f,  92.0f, false, "カーソルを出す" },
        { "X",            288.0f,  94.0f, false, "リロード" },
        { "A / B",        311.0f, 118.0f, false, "決定 / 戻る" },
        { "右スティック", 262.0f, 148.0f, false, "カメラ" },
    };

    // ---------- 2ページ目「コントローラーの得意技」と4ページ目「キーボードの得意技」で使う、陣営の技 ----------
    struct Skill
    {
        const char* pad;    // パッドのボタン
        const char* name;   // 技の名前
        const char* desc;   // 説明
        const char* keys;   // キーボード・マウス
        float       hx, hy; // パッドの画像で光らせるボタンの位置
    };
    const Skill kGunSkills[] =
    {
        { "RT 長押し→離す", "溜め撃ち",    "大きな弾を撃つ。ガードされても盾を大きく削る", "左クリック長押し→離す", 328.0f, 34.0f },
        { "LB",             "曲射 ⇔ 直線", "曲射は山なりに飛んで、盾の上を越える",         "E",                     160.0f, 45.0f },
    };
    const Skill kShieldSkills[] =
    {
        { "RT 押した瞬間", "パリィ", "ガードを出した瞬間に、弾を跳ね返す(曲射も)", "左クリック", 328.0f, 34.0f },
        { "LT",            "突進",   "前へ突っ込んで、敵を押し飛ばす",     "右クリック", 112.0f, 34.0f },
    };

    // ---------- 3ページ目「キーボード・マウス」 ----------
    // 全員が使う操作だけを出す(陣営の得意技のキーは「キーボードの得意技」のページにある)。
    // 1ページ目(パッド)と同じ見せ方にする: 明るい札の上にキーボードの画像を置き、使うキーを黄色で塗って、黄色い札と線で説明する。
    // (最初は役割ごとに6色で塗り分けたが、色が多すぎて見づらかったので、パッドと同じ黄色1色にした)
    constexpr float kKeyboardImageW = 690.0f;  // キーボードの画像(Assets/Texture/HowToPlay/keyboard.png。元の画像の左側・下の段を除いて切り出し、外側を透明にしたもの)
    constexpr float kKeyboardImageH = 584.0f;

    // 使うキーの位置(画像の中のピクセル)
    struct KeyBox
    {
        float x0, y0, x1, y1;
        const char* label;  // キーの文字(黄色く塗った上に書き直す)
    };
    const KeyBox kKeyEsc = { 25.0f, 20.0f, 125.0f, 108.0f, "Esc" };  // Esc(元の画像に無いので描き足す)
    const KeyBox kKeyW = { 337.0f, 245.0f, 437.0f, 345.0f, "W" };
    const KeyBox kKeyA = { 267.0f, 363.0f, 368.0f, 463.0f, "A" };
    const KeyBox kKeyS = { 389.0f, 363.0f, 489.0f, 463.0f, "S" };
    const KeyBox kKeyD = { 510.0f, 363.0f, 611.0f, 463.0f, "D" };
    const KeyBox kKeyShift = { 25.0f, 478.0f, 282.0f, 578.0f, "Shift" };
    const KeyBox kKeyQ = { 216.0f, 245.0f, 317.0f, 345.0f, "Q" };
    const KeyBox kKey1 = { 145.0f, 128.0f, 245.0f, 229.0f, "1" };
    const KeyBox kKey2 = { 267.0f, 128.0f, 367.0f, 229.0f, "2" };
    const KeyBox kKeyR = { 580.0f, 245.0f, 681.0f, 345.0f, "R" };
    const KeyBox kKeyTab = { 25.0f, 245.0f, 202.0f, 345.0f, "Tab" };

    // キーボードの説明(左に上から並べる)。
    // 線は札から、キーの段と段の間の「すき間」(laneY)を横に通って、そこから縦に各キーへ伸ばす(線がほかのキーの上を通らないように)
    struct KeyCallout
    {
        const char*   keys;          // 札に書くキーの名前
        const char*   action;        // すること
        float         laneY;         // 横の線を通す高さ(画像の中のピクセル。キーと同じ高さなら、まっすぐそのキーへ)
        const KeyBox* boxes[4];      // 黄色く塗って、線を伸ばすキー
        int           boxCount;
        float         tickX = -1.0f; // 縦の線を通す横の位置(-1ならキーの真ん中。Rだけは4と5のすき間を通す)
    };
    const KeyCallout kKeyCallouts[] =
    {
        { "Esc",       "カーソルを出す", 64.0f,  { &kKeyEsc }, 1 },
        { "R",         "リロード",       118.0f, { &kKeyR }, 1, 619.0f },                  // Escと数字の段の間を通って、4と5の間から下りる
        { "1 / 2 / Q", "武器の切り替え", 237.0f, { &kKey1, &kKey2, &kKeyQ }, 3 },          // 数字の段とQの段の間
        { "Tab",       "スコアを見る",   295.0f, { &kKeyTab }, 1 },
        { "W A S D",   "移動",           354.0f, { &kKeyW, &kKeyA, &kKeyS, &kKeyD }, 4 },  // Qの段とAの段の間
        { "Shift",     "ダッシュ",       528.0f, { &kKeyShift }, 1 },
    };

    // マウスの説明(右に並べる)
    struct MouseItem
    {
        const char* part;    // どこを
        const char* action;  // すること
    };
    const MouseItem kMouseItems[] =
    {
        { "左クリック", "射撃 / ガード" },
        { "右クリック", "突進(盾の時)" },
        { "ホイール",   "武器の切り替え" },
        { "動かす",     "カメラ" },
    };

    CTexture* KeyboardTexture()
    {
        static std::unique_ptr<CTexture> s_texture;  // 読み込んだ画像
        static bool s_tried = false;                 // 読み込みを試したか
        if (!s_tried)
        {
            s_tried = true;
            const char* path = "Assets/Texture/HowToPlay/keyboard.png";
            if (std::filesystem::exists(path))
            {
                auto tex = std::make_unique<CTexture>();
                if (tex->Load(std::string(path)) && tex->GetSRV())
                {
                    s_texture = std::move(tex);
                }
            }
        }
        return s_texture.get();
    }

    // ---------- その他の文字(大きい文字のフォントに入れるため、ここに並べておく) ----------
    const char* const kMiscTexts[] =
    {
        "遊び方", "コントローラー", "コントローラーの得意技", "キーボード・マウス", "キーボードの得意技", "閉じる", "共通", "銃の陣営", "盾の陣営",
        "銃の陣営だけ", "盾の陣営だけ", "キーボード", "あなたの陣営", "拠点を制圧したら勝ち", "制限時間まで守り切ったら勝ち",
        "陣営だけの技は「コントローラーの得意技」のページへ", "陣営だけの技のキーは「キーボードの得意技」のページへ", "練習(右上の「練習へ」)で、ひと通り試せます", "パッドの画像が見つかりません",
        "銃", "盾", "あなたは", "の陣営",
        // タイトルの遊び方
        "① 陣営を選択しよう(オプションから)", "銃:攻める", "盾:守る",
        "② モデル選択で、好きなキャラを選択しよう(ロビーの「キャラ」でも変えられる)", "③ サーバーの合言葉を入力して、ロビーへ",
        "「はじめる」→ 合言葉を入れて「接続してスタート」", "操作は「遊び方」、決まりは「ルール」で見られます",
        "銃は拠点を制圧したら勝ち、盾は時間まで守り切ったら勝ち",
        // 盾の陣営のカードの注意書き
        "気をつけて！", "パリィは連続で出せないよ！", "!",
        // タイトルのボタンとルールの見出し
        "はじめ方", "ルール",
    };

    // ---------- ルール ----------
    // 1つの決まりのカード(見出しの色と、行)。数字は試合の調整値(BalanceConfig)から作るので、値を変えても説明がずれない
    struct RuleCard
    {
        std::string              title;  // 見出し
        ImVec4                   color;  // 見出しの色
        std::vector<std::string> lines;  // 説明の行
    };
    // 数字を文字にする(小数が無ければ整数で)
    std::string Num(float v)
    {
        char buf[32];
        if (std::fabs(v - std::round(v)) < 0.01f) snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::round(v)));
        else snprintf(buf, sizeof(buf), "%.1f", v);
        return buf;
    }
    std::vector<RuleCard> BuildRules()
    {
        const ImVec4 mint(0.55f, 0.95f, 0.75f, 1.0f);    // 場外
        const ImVec4 lemon(1.0f, 0.88f, 0.4f, 1.0f);     // ふっとび%
        const ImVec4 lavender(0.78f, 0.7f, 1.0f, 1.0f);  // アイテム
        return {
            { "勝ち方", kHeadColor, {
                "銃の陣営: 拠点に入って、制圧ゲージを100%にしたら勝ち",
                "盾の陣営: 制限時間(" + Num(BalanceConfig::matchTimeLimit / 60.0f) + "分)まで守り切ったら勝ち",
                "拠点に入る銃の陣営が多いほど、ゲージは速く進む" } },
            { "ふっとび%", lemon, {
                "当たるたびに%が増え、%が多いほど遠くへ吹っ飛ぶ",
                "溜め撃ち・跳ね返された弾・突進は、普通の弾より多く増える",
                "%の上限は" + Num(BalanceConfig::knockMaxPct) + "%" } },  // (弾ごとの数字は出さない。覚える数字が多く、遊ぶのに要らないため)
            { "場外", mint, {
                "落とし穴に落ちるか、柵を越えて飛ばされたら場外",
                Num(BalanceConfig::ringOutRespawnDelay) + "秒で自分の陣地から戻り、%は0に戻る",
                "落ちる前の" + Num(BalanceConfig::knockCreditTime) + "秒以内に、最後に%を増やした人の手柄になる" } },
            { "守り方", kShieldColor, {
                "盾で受けると%は増えない(少し押されるだけ)",
                "構えた直後(" + Num(BalanceConfig::parryWindow) + "秒)に受けると、パリィで跳ね返す",
                "パリィを空振りすると、" + Num(BalanceConfig::parryWhiffCooldown) + "秒はパリィが出ない",
                "山なりの弾の爆発は、盾の上からでも吹っ飛ぶ" } },
            { "拠点", kGunColor, {
                "拠点の中にいる盾の陣営は、構えていなくても吹っ飛びにくい(増える%も飛ぶ距離も小さくなる)",
                "拠点の中で" + Num(BalanceConfig::defenderRecoverDelay) + "秒撃たれずにいると、%が少しずつ下がる" } },
            { "アイテム・しかけ", lavender, {
                "アイテムは" + Num(BalanceConfig::itemDuration) + "秒効く(ダンベル・ジャンボ・スニーカー・スター・ばんそうこう)",
                "ばね床で高く跳ねる。着地の時、近くの人を吹っ飛ばせるかも!",
                "爆弾積み木は、撃つと火が付いて転がり、少しして爆発する(転がって相手にぶつかると、すぐ爆発)",
                "爆弾積み木を体で押すと、火を付けずに転がして運べる",
                "盾の陣営が火を付けた爆弾が拠点の中で爆発すると、制圧ゲージが" + Num(BalanceConfig::bombBaseShake) + "%戻る" } },
        };
    }

    // =========================================================
    // 描く道具
    // =========================================================

    // 文字の背景に角の丸い札を敷いて描く(今の文字の大きさで)。札の大きさを返す
    ImVec2 DrawChip(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 fill, ImU32 textColor, float scale = 1.0f)
    {
        ImFont* font = ImGui::GetFont();
        const float size = ImGui::GetFontSize() * scale;
        const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
        const ImVec2 pad(size * 0.4f, size * 0.12f);
        const ImVec2 p1(pos.x + ts.x + pad.x * 2.0f, pos.y + ts.y + pad.y * 2.0f);
        dl->AddRectFilled(pos, p1, fill, size * 0.35f);
        dl->AddText(font, size, ImVec2(pos.x + pad.x, pos.y + pad.y), textColor, text);
        return ImVec2(p1.x - pos.x, p1.y - pos.y);
    }
    ImVec2 ChipSize(const char* text, float scale = 1.0f)
    {
        const float size = ImGui::GetFontSize() * scale;
        const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
        return ImVec2(ts.x + size * 0.8f, ts.y + size * 0.24f);
    }

    // パッドの画像を、明るい札の上に描く(黒いパッドが暗い窓に沈まないように)
    void DrawPadImage(ImDrawList* dl, ImVec2 pos, float w, float h)
    {
        const float r = h * 0.06f;
        dl->AddRectFilled(ImVec2(pos.x - r * 0.6f, pos.y - r * 0.3f), ImVec2(pos.x + w + r * 0.6f, pos.y + h + r * 0.3f), IM_COL32(214, 222, 236, 255), r * 1.5f);
        if (CTexture* tex = PadTexture())
        {
            dl->AddImage(reinterpret_cast<ImTextureID>(tex->GetSRV()), pos, ImVec2(pos.x + w, pos.y + h));
        }
        else
        {
            const char* msg = "パッドの画像が見つかりません";
            const ImVec2 ts = ImGui::CalcTextSize(msg);
            dl->AddText(ImVec2(pos.x + (w - ts.x) * 0.5f, pos.y + (h - ts.y) * 0.5f), kInkU32, msg);
        }
    }

    // 線(暗い窓の上でも、明るい札・黒いパッドの上でも見えるよう、黒い縁の上に明るい線を重ねる)
    void DrawLeader(ImDrawList* dl, const ImVec2* pts, int count, float th)
    {
        dl->AddPolyline(pts, count, IM_COL32(10, 12, 18, 210), ImDrawFlags_None, th * 2.4f);
        dl->AddPolyline(pts, count, IM_COL32(215, 222, 238, 235), ImDrawFlags_None, th);
        const ImVec2 end = pts[count - 1];
        dl->AddCircleFilled(end, th * 3.2f, IM_COL32(10, 12, 18, 230), 12);
        dl->AddCircleFilled(end, th * 2.2f, kPadChipU32, 12);
    }

    // キーの形(角の丸い四角)を描いてImGuiの場所を取る
    void Keycap(const char* text)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float f = ImGui::GetFontSize();
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const ImVec2 ts = ImGui::CalcTextSize(text);
        const ImVec2 pad(f * 0.4f, f * 0.12f);
        const ImVec2 p1(pos.x + ts.x + pad.x * 2.0f, pos.y + ts.y + pad.y * 2.0f);
        dl->AddRectFilled(ImVec2(pos.x, pos.y + f * 0.1f), ImVec2(p1.x, p1.y + f * 0.1f), IM_COL32(8, 10, 14, 255), f * 0.25f);  // 下の影(立体に見せる)
        dl->AddRectFilled(pos, p1, IM_COL32(228, 233, 242, 255), f * 0.25f);
        dl->AddText(ImVec2(pos.x + pad.x, pos.y + pad.y), kInkU32, text);
        ImGui::Dummy(ImVec2(p1.x - pos.x, p1.y - pos.y + f * 0.1f));
    }

    // 「・」で区切ったキーを1つずつキーの形で横に並べる
    void Keycaps(const char* keys)
    {
        const std::string all = keys;
        const std::string sep = "・";
        size_t start = 0;
        bool first = true;
        while (true)
        {
            const size_t dot = all.find(sep, start);
            const std::string part = all.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
            if (!first) ImGui::SameLine(0.0f, ImGui::GetFontSize() * 0.2f);
            Keycap(part.c_str());
            first = false;
            if (dot == std::string::npos) break;
            start = dot + sep.size();
        }
    }

    // =========================================================
    // ページ
    // =========================================================

    // 1ページ目: パッドの図と、全員が使う操作
    void DrawBasicPage(float areaW, float areaH)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImFont* font = ImGui::GetFont();
        const float f = ImGui::GetFontSize();

        // 左右の説明の列の幅と、真ん中の図の大きさ(残りの幅を図に使う)
        const float colW = f * 12.5f;
        const float gap = f * 1.2f;
        const float imgW = std::max(f * 6.0f, std::min(areaW - colW * 2.0f - gap * 2.0f, (areaH - f * 2.5f) * kPadImageW / kPadImageH));
        const float imgH = imgW * kPadImageH / kPadImageW;
        const float canvasH = std::max(imgH, f * 1.6f * 7.0f) + f * 0.5f;
        // 縦に余る分は、図を上下の真ん中に寄せる(下に大きな空きが出ないように)
        const float topSpace = std::max(0.0f, (areaH - canvasH - f * 1.8f) * 0.5f);
        ImGui::Dummy(ImVec2(1.0f, topSpace));
        const ImVec2 origin2 = ImGui::GetCursorScreenPos();
        const ImVec2 center(origin2.x + areaW * 0.5f, origin2.y + canvasH * 0.5f);
        const ImVec2 imgPos(center.x - imgW * 0.5f, center.y - imgH * 0.5f);
        DrawPadImage(dl, imgPos, imgW, imgH);

        for (int side = 0; side < 2; side++)
        {
            const bool left = (side == 0);
            std::vector<const Callout*> list;
            for (const Callout& c : kCallouts) if (c.left == left) list.push_back(&c);
            const float rowH = f * 1.6f;
            const float space = std::max(f * 0.2f, (canvasH - rowH * list.size()) / static_cast<float>(list.size() + 1));
            float y = origin2.y + space;
            const float colX = left ? center.x - imgW * 0.5f - gap - colW : center.x + imgW * 0.5f + gap;
            for (const Callout* c : list)
            {
                const ImVec2 chip = ChipSize(c->button);
                const float chipX = left ? colX + colW - chip.x : colX;
                const float chipY = y + (rowH - chip.y) * 0.5f;
                DrawChip(dl, ImVec2(chipX, chipY), c->button, kPadChipU32, kInkU32);

                // 説明: 左の列は札の左に右寄せ、右の列は札の右に
                const float textW = font->CalcTextSizeA(f, FLT_MAX, 0.0f, c->text).x;
                const float textX = left ? chipX - f * 0.4f - textW : chipX + chip.x + f * 0.4f;
                dl->AddText(font, f, ImVec2(textX, y + (rowH - f) * 0.5f), kTextU32, c->text);

                // 線: 札の端 → 図の縁の手前で折れて → ボタン
                const float rowY = y + rowH * 0.5f;
                const ImVec2 anchor(imgPos.x + c->ax / kPadImageW * imgW, imgPos.y + c->ay / kPadImageH * imgH);
                const float startX = left ? chipX + chip.x + f * 0.15f : chipX - f * 0.15f;
                const float elbowX = left ? imgPos.x - gap * 0.35f : imgPos.x + imgW + gap * 0.35f;
                const ImVec2 pts[3] = { ImVec2(startX, rowY), ImVec2(elbowX, rowY), anchor };
                DrawLeader(dl, pts, 3, f * 0.09f);
                y += rowH + space;
            }
        }
        ImGui::Dummy(ImVec2(areaW, canvasH));
        ImGui::Spacing();
        ImGui::TextColored(kSubColor, "陣営だけの技は「コントローラーの得意技」のページへ");
    }

    void DrawTwinkle(ImDrawList* dl, ImVec2 p, float size, ImU32 color);  // (下で作る。「閉じる」のボタンのキラキラに使う)

    // 盾の陣営のカードの一番下に出す注意書き。パリィの空振りには待ち時間があるので、パリィを続けて出せないことを知らせる。
    // レモン色の付箋に、赤い「!」の丸と文字(動かさない)
    void DrawWarnNote(float cardW, float cardH)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // 残っている高さに収まるよう、付箋ごと縮める(コントローラーのページはパッドの絵がある分、低い)。半分より小さくなるなら出さない
        const float f0 = ImGui::GetFontSize();
        const float avail = ImGui::GetContentRegionAvail().y;  // カードの下の端までの高さ(余白を除く)
        const float fit = std::min(1.0f, avail / (f0 * 2.85f));  // 縮める割合
        if (fit < 0.5f) return;
        const float f = f0 * fit;  // 付箋の中の大きさの基準
        const float padX = ImGui::GetStyle().WindowPadding.x;
        const ImVec2 size(cardW - padX * 2.0f, f * 2.5f);  // 付箋の大きさ
        // カードの下の端にそろえる(技の説明が長くて届かない時は、説明のすぐ下)
        const float bottomY = cardH - size.y - ImGui::GetStyle().WindowPadding.y - f * 0.3f;
        if (ImGui::GetCursorPosY() < bottomY) ImGui::SetCursorPosY(bottomY);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();  // 付箋の左上
        const ImVec2 p1(p0.x + size.x, p0.y + size.y);
        const float round = f * 0.7f;  // 角の丸み
        dl->AddRectFilled(ImVec2(p0.x, p0.y + f * 0.2f), ImVec2(p1.x, p1.y + f * 0.2f), PopUI::Ink, round);  // 下の影
        dl->AddRectFilled(p0, p1, PopUI::Lighten(PopUI::Lemon, 0.35f), round);
        dl->AddRect(p0, p1, PopUI::Ink, round, 0, f * 0.12f);
        // 左に赤い丸の「!」
        const float r = f * 0.8f;  // 丸の半径
        const ImVec2 c(p0.x + f * 1.2f, p0.y + size.y * 0.5f);
        dl->AddCircleFilled(ImVec2(c.x, c.y + f * 0.12f), r, PopUI::Ink, 32);
        dl->AddCircleFilled(c, r, PopUI::Coral, 32);
        PopUI::TextCentered(dl, DebugUI::GetDisplayFont(), f * 1.15f, c, PopUI::White, "!");
        // 文字: 見出し(赤)と本文(濃い色)の2行
        const float tx = c.x + r + f * 0.6f;  // 文字の左端
        PopUI::Text(dl, DebugUI::GetDisplayFont(), f * 0.85f, ImVec2(tx, p0.y + f * 0.22f), PopUI::Coral, "気をつけて！", f * 0.1f, PopUI::White);
        // (「連打ガードはできないよ」だと、ガードそのものができないように読める。
        //  できないのは、空振りした後に続けてパリィを出すこと(parryWhiffCooldown)なので、そちらをはっきり書く)
        dl->AddText(ImGui::GetFont(), f * 1.05f, ImVec2(tx, p0.y + f * 1.15f), kInkU32, "パリィは連続で出せないよ！");
        ImGui::Dummy(ImVec2(size.x, size.y + f * 0.3f));
    }

    // 2ページ目(コントローラーの得意技)と4ページ目(キーボードの得意技): 銃と盾のカードを左右に並べる(自分の陣営のカードは縁を太く)。
    // keyboard=falseならパッドの図とボタンの札、trueならキーの形で技を出す(1枚のカードにパッドとキーボードを両方書くと、読む所が多すぎるため)
    void DrawTeamCard(const char* id, const char* title, const char* win, const ImVec4& color, ImU32 colorU32,
        const Skill* skills, int count, bool mine, float cardW, float cardH, bool keyboard)
    {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, PopUI::ToVec4(PopUI::GrapeDeep));
        ImGui::PushStyleColor(ImGuiCol_Border, mine ? color : PopUI::ToVec4(PopUI::WithAlpha(PopUI::White, 0.5f)));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, mine ? 3.0f : 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ImGui::GetFontSize() * 0.5f);
        ImGui::BeginChild(id, ImVec2(cardW, cardH), true, ImGuiWindowFlags_NoScrollbar);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float f = ImGui::GetFontSize();

        // 見出し: 陣営の名前(大きく)と勝ち方。自分の陣営なら札を添える
        ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale * 1.25f);
        ImGui::TextColored(color, "%s", title);
        ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale / 1.25f);
        if (mine)
        {
            ImGui::SameLine(0.0f, f * 0.6f);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImVec2 sz = DrawChip(dl, ImVec2(p.x, p.y + f * 0.2f), "あなたの陣営", colorU32, kInkU32, 0.8f);
            ImGui::Dummy(sz);
        }
        ImGui::TextColored(kSubColor, "%s", win);
        ImGui::Spacing();

        if (!keyboard)
        {
            // パッドの図。この陣営の技のボタンに、陣営の色の輪を付ける(キーボードを書かなくなった分、図を大きくした)
            // (高さはカードの0.23倍まで。盾のカードの下に、注意書きの付箋を置く場所を空ける)
            const float imgW = std::min(cardW * 0.66f, (cardH * 0.23f) * kPadImageW / kPadImageH);
            const float imgH = imgW * kPadImageH / kPadImageW;
            const ImVec2 cur = ImGui::GetCursorScreenPos();
            const ImVec2 imgPos(cur.x + (cardW - imgW) * 0.5f - ImGui::GetStyle().WindowPadding.x, cur.y + f * 0.2f);
            DrawPadImage(dl, imgPos, imgW, imgH);
            for (int i = 0; i < count; i++)
            {
                const ImVec2 c(imgPos.x + skills[i].hx / kPadImageW * imgW, imgPos.y + skills[i].hy / kPadImageH * imgH);
                dl->AddCircle(c, imgH * 0.09f, IM_COL32(10, 12, 18, 220), 24, f * 0.3f);
                dl->AddCircle(c, imgH * 0.09f, colorU32, 24, f * 0.16f);
            }
            ImGui::Dummy(ImVec2(cardW - f, imgH + f * 0.6f));
        }
        else
        {
            ImGui::Spacing();
        }

        // 技: ボタンの札(キーボードならキーの形) + 技の名前、その下に説明
        for (int i = 0; i < count; i++)
        {
            if (!keyboard)
            {
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const ImVec2 chip = DrawChip(dl, p, skills[i].pad, kPadChipU32, kInkU32);
                dl->AddText(ImGui::GetFont(), f * 1.15f, ImVec2(p.x + chip.x + f * 0.5f, p.y + (chip.y - f * 1.15f) * 0.5f), colorU32, skills[i].name);
                ImGui::Dummy(ImVec2(chip.x, chip.y));
            }
            else
            {
                Keycaps(skills[i].keys);
                ImGui::SameLine(0.0f, f * 0.5f);
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + f * 0.05f);
                ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale * 1.15f);
                ImGui::TextColored(color, "%s", skills[i].name);
                ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale / 1.15f);
            }
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextUnformatted(skills[i].desc);
            ImGui::PopTextWrapPos();
            // 盾のカードの最後の技の後ろは、注意書きの付箋の場所に使うので空けない
            if (i == count - 1 && skills == kShieldSkills) continue;
            ImGui::Spacing();
            ImGui::Spacing();
            if (keyboard) ImGui::Spacing();  // キーボードは図が無いので、技どうしの間を広めに
        }
        if (skills == kShieldSkills) DrawWarnNote(cardW, cardH);  // 盾の陣営: パリィを続けて出せない注意

        ImGui::EndChild();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    }

    void DrawTeamPage(PlayerTeam myTeam, float areaW, float areaH, bool keyboard)
    {
        const float gap = ImGui::GetFontSize() * 1.0f;
        const float cardW = (areaW - gap) * 0.5f;
        const bool shieldFirst = (myTeam == PlayerTeam::Shield);  // 自分の陣営のカードを左に出す
        for (int i = 0; i < 2; i++)
        {
            const bool shield = (i == 0) ? shieldFirst : !shieldFirst;
            if (i == 1) ImGui::SameLine(0.0f, gap);
            if (shield)
            {
                DrawTeamCard("##shieldCard", "盾の陣営", "制限時間まで守り切ったら勝ち", kShieldColor, kShieldU32,
                    kShieldSkills, static_cast<int>(sizeof(kShieldSkills) / sizeof(kShieldSkills[0])), myTeam == PlayerTeam::Shield, cardW, areaH, keyboard);
            }
            else
            {
                DrawTeamCard("##gunCard", "銃の陣営", "拠点を制圧したら勝ち", kGunColor, kGunU32,
                    kGunSkills, static_cast<int>(sizeof(kGunSkills) / sizeof(kGunSkills[0])), myTeam == PlayerTeam::Gun, cardW, areaH, keyboard);
            }
        }
    }


    // 3ページ目(キーボード)の置き場所。左の説明・キーボードの画像・マウスの絵の大きさと位置
    struct KeyboardLayout
    {
        float f;            // 文字の大きさ
        float colW;         // 左の説明の列の幅
        float mouseLabelW;  // マウスの説明の幅
        float gap;          // 説明の列と図の間
        float mouseGap;     // キーボードとマウスの間
        float footH;        // 下の一言の高さ
        float imgW, imgH;   // キーボードの画像の大きさ
        float mouseW, mouseH;
        float left, top;    // 全体の左上
        ImVec2 imgPos;      // キーボードの画像の左上
        float r;            // 画像の下の札のふち

        // キーボードの画像の中のピクセルを、画面の位置にする
        ImVec2 ToScreen(float x, float y) const { return ImVec2(imgPos.x + x / kKeyboardImageW * imgW, imgPos.y + y / kKeyboardImageH * imgH); }
    };

    // 説明の線(折れ線)。全部集めてから、黒い縁 → 明るい線 → 先の点の順にまとめて描く
    struct Leader
    {
        std::vector<ImVec2> pts;  // 折れ線の点
        bool dot;                 // 先に点を付けるか(枝分かれの元には付けない)
    };

    // 大きさを決める: 横は「左の説明 + キーボード + マウス + 右の説明」、縦はキーボードの高さ
    // 説明の列の幅は、実際の文字の幅を測って決める(余計な空きを作らず、その分キーボードを大きくする)
    KeyboardLayout MeasureKeyboardPage(float areaW, float areaH, ImVec2 origin)
    {
        ImFont* font = ImGui::GetFont();
        KeyboardLayout L{};
        const float f = ImGui::GetFontSize();
        L.f = f;
        for (const KeyCallout& c : kKeyCallouts)
        {
            L.colW = std::max(L.colW, font->CalcTextSizeA(f, FLT_MAX, 0.0f, c.action).x + f * 0.4f + ChipSize(c.keys).x);
        }
        for (const MouseItem& m : kMouseItems)
        {
            L.mouseLabelW = std::max(L.mouseLabelW, ChipSize(m.part).x + f * 0.4f + font->CalcTextSizeA(f, FLT_MAX, 0.0f, m.action).x);
        }
        L.gap = f * 1.2f;
        L.mouseGap = f * 1.6f;
        const float mouseWGuess = f * 6.0f;    // マウスの絵の幅(先に見込みで置き、キーボードの大きさが決まってから合わせ直す)
        L.footH = f * 1.8f;
        L.imgW = std::max(f * 8.0f, std::min(areaW - f * 1.5f - L.colW - L.gap - L.mouseGap - mouseWGuess - L.gap * 0.7f - L.mouseLabelW,  // 左右の端に少し余白を残す
                                             (areaH - L.footH - f) * kKeyboardImageW / kKeyboardImageH));
        L.imgH = L.imgW * kKeyboardImageH / kKeyboardImageW;
        L.mouseW = std::clamp(L.imgH * 0.36f, f * 5.0f, f * 6.0f);  // マウスはキーボードの高さの3分の1くらいに
        L.mouseH = L.mouseW * 1.6f;
        const float totalW = L.colW + L.gap + L.imgW + L.mouseGap + L.mouseW + L.gap * 0.7f + L.mouseLabelW;
        L.left = origin.x + std::max(0.0f, (areaW - totalW) * 0.5f);              // 全体を横の真ん中に
        L.top = origin.y + std::max(0.0f, (areaH - L.imgH - L.footH) * 0.5f);     // 全体を縦の真ん中に
        L.imgPos = ImVec2(L.left + L.colW + L.gap, L.top);
        L.r = L.imgH * 0.04f;
        return L;
    }

    // キーボードの画像を、パッドと同じ明るい札の上に置き、使うキーを黄色(パッドの札と同じ色)で塗りつぶして、キーの文字を濃い色で書き直す
    // (透かして塗ると元の文字が濁って読みにくいため。Escは元の画像に無いので、ここで描き足す形になる)
    void DrawKeyboardImage(ImDrawList* dl, const KeyboardLayout& L)
    {
        ImFont* font = ImGui::GetFont();
        const ImVec2 imgPos = L.imgPos;
        const float r = L.r;
        dl->AddRectFilled(ImVec2(imgPos.x - r, imgPos.y - r), ImVec2(imgPos.x + L.imgW + r, imgPos.y + L.imgH + r), IM_COL32(214, 222, 236, 255), r * 1.5f);
        if (CTexture* tex = KeyboardTexture())
        {
            dl->AddImage(reinterpret_cast<ImTextureID>(tex->GetSRV()), imgPos, ImVec2(imgPos.x + L.imgW, imgPos.y + L.imgH));
        }
        const float keyRound = L.imgW * 0.012f;                  // キーの角の丸み
        const float keyLine = std::max(1.5f, L.imgW / 260.0f);   // キーの縁の太さ
        const ImU32 keyEdge = IM_COL32(150, 108, 10, 255);      // 黄色いキーの縁(濃い黄土色)
        for (const KeyCallout& c : kKeyCallouts)
        {
            for (int i = 0; i < c.boxCount; i++)
            {
                const KeyBox& k = *c.boxes[i];
                const ImVec2 p0 = L.ToScreen(k.x0, k.y0), p1 = L.ToScreen(k.x1, k.y1);
                dl->AddRectFilled(p0, p1, kPadChipU32, keyRound);
                dl->AddRect(p0, p1, keyEdge, keyRound, ImDrawFlags_None, keyLine * 1.6f);
                const float ts = (p1.y - p0.y) * (k.label[1] == '\0' ? 0.5f : 0.38f);  // 1文字のキーは大きく、Tabなどの単語は少し小さく
                const ImVec2 sz = font->CalcTextSizeA(ts, FLT_MAX, 0.0f, k.label);
                dl->AddText(font, ts, ImVec2((p0.x + p1.x - sz.x) * 0.5f, (p0.y + p1.y - sz.y) * 0.5f), kInkU32, k.label);
            }
        }
    }

    // 左の説明(札と言葉)を描き、キーへの線を leaders に足す。
    // 札の高さは、なるべく線を通す高さにそろえる(重なる時だけ上下に押し広げる)
    void DrawKeyCallouts(ImDrawList* dl, const KeyboardLayout& L, std::vector<Leader>& leaders)
    {
        ImFont* font = ImGui::GetFont();
        const float f = L.f;
        const ImVec2 imgPos = L.imgPos;
        const float r = L.r;
        const float rowH = f * 1.6f;
        const int calloutCount = static_cast<int>(sizeof(kKeyCallouts) / sizeof(kKeyCallouts[0]));
        std::vector<float> rowTop(calloutCount);
        for (int i = 0; i < calloutCount; i++)
        {
            rowTop[i] = L.ToScreen(0.0f, kKeyCallouts[i].laneY).y - rowH * 0.5f;
            if (i > 0) rowTop[i] = std::max(rowTop[i], rowTop[i - 1] + rowH);  // 上の札と重ならないように下へ
        }
        const float overflow = rowTop[calloutCount - 1] + rowH - (imgPos.y + L.imgH + r);  // 下にはみ出した分は、全体を上へ戻す
        if (overflow > 0.0f)
        {
            for (float& y : rowTop) y -= overflow;
        }
        const float colRight = imgPos.x - L.gap;  // 札の右端
        for (int i = 0; i < calloutCount; i++)
        {
            const KeyCallout& c = kKeyCallouts[i];
            const ImVec2 chip = ChipSize(c.keys);
            const float chipX = colRight - chip.x;
            const float chipY = rowTop[i] + (rowH - chip.y) * 0.5f;
            DrawChip(dl, ImVec2(chipX, chipY), c.keys, kPadChipU32, kInkU32);
            const float textW = font->CalcTextSizeA(f, FLT_MAX, 0.0f, c.action).x;
            dl->AddText(font, f, ImVec2(chipX - f * 0.4f - textW, rowTop[i] + (rowH - f) * 0.5f), kTextU32, c.action);

            // 横の線: 札 → 札の高さのまま図の手前まで → すき間の高さへ寄せて → 一番右の縦の線まで
            // (線の先はキーの縁で止める。キーの真ん中まで伸ばすと、キーの文字が隠れるため)
            const float rowY = rowTop[i] + rowH * 0.5f;
            const float laneY = L.ToScreen(0.0f, c.laneY).y;
            float endX = 0.0f;     // 横の線の終わり(画像の中のピクセル)
            bool hasTick = false;  // 縦の線が1本でもあるか
            for (int k = 0; k < c.boxCount; k++)
            {
                const KeyBox& b = *c.boxes[k];
                const float tx = (c.tickX >= 0.0f) ? c.tickX : (b.x0 + b.x1) * 0.5f;
                if (c.laneY < b.y0 || c.laneY > b.y1)
                {
                    // 縦の線: すき間から、キーのすき間側の縁へ(上のキーなら下の縁、下のキーなら上の縁)
                    const float edgeY = (c.laneY < b.y0) ? b.y0 : b.y1;
                    leaders.push_back({ { L.ToScreen(tx, c.laneY), L.ToScreen(tx, edgeY) }, true });
                    hasTick = true;
                    endX = std::max(endX, tx);
                }
                else
                {
                    // キーと同じ高さを通る線は、キーの左の縁で止める
                    endX = std::max(endX, b.x0);
                }
            }
            leaders.push_back({ { ImVec2(colRight + f * 0.15f, rowY), ImVec2(imgPos.x - r - L.gap * 0.3f, rowY),
                                  ImVec2(imgPos.x - r * 0.5f, laneY), L.ToScreen(endX, c.laneY) }, !hasTick });
        }
    }

    // マウスの絵(キーボードの右、縦の真ん中)と、その右の説明。左右のボタンとホイールは黄色で塗る(どれも使うので)
    void DrawMouseCallouts(ImDrawList* dl, const KeyboardLayout& L, std::vector<Leader>& leaders)
    {
        ImFont* font = ImGui::GetFont();
        const float f = L.f;
        const float mouseW = L.mouseW, mouseH = L.mouseH;
        const ImVec2 m0(L.imgPos.x + L.imgW + L.mouseGap, L.imgPos.y + (L.imgH - mouseH) * 0.5f);
        const ImVec2 m1(m0.x + mouseW, m0.y + mouseH);
        const float split = m0.y + mouseH * 0.42f;  // ボタンと本体の境目
        const float cx = (m0.x + m1.x) * 0.5f;
        const float inset = mouseW * 0.06f;          // ボタンの塗りを本体の縁から少し内側に
        const ImU32 mouseBody = IM_COL32(214, 222, 236, 255), mouseEdge = IM_COL32(40, 44, 54, 255);
        dl->AddRectFilled(m0, m1, mouseBody, mouseW * 0.5f);
        dl->AddRectFilled(ImVec2(m0.x + inset, m0.y + inset), ImVec2(cx, split), kPadChipU32, mouseW * 0.45f, ImDrawFlags_RoundCornersTopLeft);
        dl->AddRectFilled(ImVec2(cx, m0.y + inset), ImVec2(m1.x - inset, split), kPadChipU32, mouseW * 0.45f, ImDrawFlags_RoundCornersTopRight);
        dl->AddRect(m0, m1, mouseEdge, mouseW * 0.5f, ImDrawFlags_None, f * 0.12f);
        dl->AddLine(ImVec2(m0.x, split), ImVec2(m1.x, split), mouseEdge, f * 0.1f);
        dl->AddLine(ImVec2(cx, m0.y), ImVec2(cx, split), mouseEdge, f * 0.1f);
        const ImVec2 w0(cx - mouseW * 0.09f, m0.y + mouseH * 0.1f), w1(cx + mouseW * 0.09f, m0.y + mouseH * 0.3f);  // ホイール
        dl->AddRectFilled(w0, w1, IM_COL32(255, 240, 190, 255), mouseW * 0.09f);  // ホイールはボタンより明るくして見分ける
        dl->AddRect(w0, w1, mouseEdge, mouseW * 0.09f, ImDrawFlags_None, f * 0.08f);

        // マウスの説明(右に並べる)。線どうしが交わらないよう、札の高さと線の通り道を部分ごとに決める:
        // ホイールはマウスの上から下ろす / 右クリック・左クリック・動かすは横からまっすぐ入れる
        const float labelX = m1.x + L.gap * 0.7f;
        const float rowYs[4] = {
            m0.y + mouseH * 0.36f,   // 左クリック(右ボタンの下の方を横切って、左ボタンへ)
            m0.y + mouseH * 0.18f,   // 右クリック
            m0.y - mouseH * 0.12f,   // ホイール(マウスの上の高さ)
            m0.y + mouseH * 0.72f,   // 動かす(本体)
        };
        for (int i = 0; i < 4; i++)
        {
            const float y = rowYs[i];
            const ImVec2 chip = ChipSize(kMouseItems[i].part);
            DrawChip(dl, ImVec2(labelX, y - chip.y * 0.5f), kMouseItems[i].part, kPadChipU32, kInkU32);
            dl->AddText(font, f, ImVec2(labelX + chip.x + f * 0.4f, y - f * 0.5f), kTextU32, kMouseItems[i].action);
            const ImVec2 start(labelX - f * 0.15f, y);
            if (i == 0) leaders.push_back({ { start, ImVec2(m0.x + mouseW * 0.27f, y) }, true });
            if (i == 1) leaders.push_back({ { start, ImVec2(m1.x - mouseW * 0.27f, y) }, true });
            if (i == 2) leaders.push_back({ { start, ImVec2(cx, y), ImVec2(cx, w0.y) }, true });
            if (i == 3) leaders.push_back({ { start, ImVec2(cx, y) }, true });
        }
    }

    // 線をまとめて描く(枝分かれした所で、後の線の縁が前の線を隠さないように: 黒い縁 → 明るい線 → 先の点)
    void DrawLeaders(ImDrawList* dl, const std::vector<Leader>& leaders, float f)
    {
        const float th = f * 0.09f;
        for (const Leader& l : leaders) dl->AddPolyline(l.pts.data(), static_cast<int>(l.pts.size()), IM_COL32(10, 12, 18, 210), ImDrawFlags_None, th * 2.4f);
        for (const Leader& l : leaders) dl->AddPolyline(l.pts.data(), static_cast<int>(l.pts.size()), IM_COL32(215, 222, 238, 235), ImDrawFlags_None, th);
        for (const Leader& l : leaders)
        {
            if (!l.dot) continue;
            dl->AddCircleFilled(l.pts.back(), th * 3.2f, IM_COL32(10, 12, 18, 230), 12);
            dl->AddCircleFilled(l.pts.back(), th * 2.2f, kPadChipU32, 12);
        }
    }

    // 3ページ目: 左にキーボードの説明、真ん中にキーボードの画像(使うキーを黄色で塗る)、右にマウスの絵とその説明。
    // 色は1ページ目(パッド)とそろえる: 明るい札・黄色い札・黒い縁の付いた線
    void DrawKeyboardPage(float areaW, float areaH)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const KeyboardLayout L = MeasureKeyboardPage(areaW, areaH, origin);

        DrawKeyboardImage(dl, L);
        std::vector<Leader> leaders;
        DrawKeyCallouts(dl, L, leaders);    // 左の説明と、キーへの線
        DrawMouseCallouts(dl, L, leaders);  // マウスの絵と、右の説明と線
        DrawLeaders(dl, leaders, L.f);

        // 下の一言
        ImGui::Dummy(ImVec2(areaW, L.top - origin.y + L.imgH + L.r + L.f * 0.6f));
        ImGui::SetCursorScreenPos(ImVec2(L.left, ImGui::GetCursorScreenPos().y));
        ImGui::TextColored(kSubColor, "陣営だけの技のキーは「キーボードの得意技」のページへ");
    }

    // =========================================================
    // 出し方と「閉じる」
    // =========================================================

    float s_irisStart = -1.0f;  // アイリスを始めた時刻(ImGuiの秒。負=アイリスなし)
    bool  s_irisArmed = false;  // 次に開いた時にアイリスで見せるか(PlayOpenIrisで立てる)
    bool  s_irisSounded = false; // 星がぽんと開いた時の音を鳴らしたか

    // アイリスの時間割(秒)。落ちて戻った時のアイリス(GameScene::IrisRadius)と同じ動きを、読む人に合わせて少しゆっくりにした
    constexpr float kIrisHold = 0.30f;    // 最初に真っ暗のまま待つ(シーンの切り替わりと重ならないように)
    constexpr float kIrisPop = 0.22f;     // 小さな星がぽんと開く
    constexpr float kIrisWait = 0.28f;    // 小さな星のまま少し待つ(「遊び方」が覗いて見える)
    constexpr float kIrisGrow = 0.40f;    // 画面いっぱいへ広がる
    constexpr float kIrisTotal = kIrisHold + kIrisPop + kIrisWait + kIrisGrow;

    // 遊び方のアイリスの部品(試合の落とし穴のアイリス(GameSceneEffects.cpp)と同じ分け方)
    constexpr int kGuideIrisSeg = 160;  // 星のふちの細かさ

    // 角の丸い5つの山の星の、角度 ang の所の中心からふちまでの長さ
    float GuideStarR(float ang, float base, float spin) { return base * (1.0f + 0.17f * std::cos(5.0f * (ang - spin))); }

    // 開き始めてから o 秒の星の大きさ(まだ真っ暗 → ぽんと開く → 小さな星でぷるぷる待つ → 一気に広がる)
    float GuideIrisRadius(float o, float smallR, float full)
    {
        auto backOut = [](float x) { x = std::clamp(x, 0.0f, 1.0f); const float k = 2.2f; return 1.0f + (k + 1.0f) * std::pow(x - 1.0f, 3.0f) + k * std::pow(x - 1.0f, 2.0f); };
        if (o < 0.0f)                      return 0.0f;                                                  // まだ真っ暗
        if (o < kIrisPop)                  return smallR * backOut(o / kIrisPop);                        // ぽんと開く
        if (o < kIrisPop + kIrisWait)      return smallR * (1.0f + 0.03f * std::sin((o - kIrisPop) * 30.0f));  // 小さな星でぷるぷる待つ
        const float k = std::clamp((o - kIrisPop - kIrisWait) / kIrisGrow, 0.0f, 1.0f);
        return smallR + (full - smallR) * k * k * k;                                                     // 一気に広がる
    }

    // 暗幕: 星の外側を、中心から放射状の四角で埋める(まだ開いていなければ画面全体)
    void DrawGuideIrisCurtain(ImDrawList* dl, ImVec2 c, float r, float spin, ImU32 ink)
    {
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        if (r < 1.0f)
        {
            dl->AddRectFilled(ImVec2(0.0f, 0.0f), disp, ink);
            return;
        }
        // つなぎ目に細い線が出ないよう、ここだけふちのぼかしを切る
        const float farR = std::hypot(disp.x, disp.y) * 3.0f;
        const ImDrawListFlags oldFlags = dl->Flags;
        dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        ImVec2 prevIn, prevOut;
        for (int k = 0; k <= kGuideIrisSeg; k++)
        {
            const float ang = 6.2831853f * static_cast<float>(k) / kGuideIrisSeg;
            const ImVec2 dir(std::cos(ang), std::sin(ang));
            const float rr = GuideStarR(ang, r, spin);
            const ImVec2 in(c.x + dir.x * rr, c.y + dir.y * rr);
            const ImVec2 out(c.x + dir.x * farR, c.y + dir.y * farR);
            if (k > 0) dl->AddQuadFilled(prevIn, in, out, prevOut, ink);
            prevIn = in;
            prevOut = out;
        }
        dl->Flags = oldFlags;
    }

    // マンガのトーン(水玉)。暗幕の上にだけ、少し明るい点をゆっくり流す
    void DrawGuideIrisDots(ImDrawList* dl, ImVec2 c, float r, float spin, float s)
    {
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float sp = 34.0f * s;                                              // 点の間隔
        const float off = std::fmod(static_cast<float>(ImGui::GetTime()) * 12.0f * s, sp);  // 流れる量
        const ImU32 dot = PopUI::WithAlpha(PopUI::Grape, 0.55f);
        for (float y = -sp + off; y < disp.y + sp; y += sp)
        {
            const int row = static_cast<int>(std::floor((y - off) / sp));
            for (float x = -sp + off + ((row & 1) ? sp * 0.5f : 0.0f); x < disp.x + sp; x += sp)
            {
                if (r >= 1.0f)
                {
                    const float dx = x - c.x, dy = y - c.y;
                    if (std::sqrt(dx * dx + dy * dy) < GuideStarR(std::atan2(dy, dx), r, spin) + 22.0f * s) continue;  // 星の中には描かない
                }
                dl->AddCircleFilled(ImVec2(x, y), 4.5f * s, dot, 8);
            }
        }
    }

    // ふちに、色と白の輪(アニメっぽい縁)
    void DrawGuideIrisRing(ImDrawList* dl, ImVec2 c, float r, float spin, float s, ImU32 ringColor)
    {
        ImVec2 ringA[kGuideIrisSeg], ringB[kGuideIrisSeg];
        for (int k = 0; k < kGuideIrisSeg; k++)
        {
            const float ang = 6.2831853f * static_cast<float>(k) / kGuideIrisSeg;
            const float ca = std::cos(ang), sa = std::sin(ang);
            const float rr = GuideStarR(ang, r, spin);
            ringA[k] = ImVec2(c.x + ca * (rr + 14.0f * s), c.y + sa * (rr + 14.0f * s));
            ringB[k] = ImVec2(c.x + ca * (rr + 5.0f * s), c.y + sa * (rr + 5.0f * s));
        }
        dl->AddPolyline(ringA, kGuideIrisSeg, ringColor, ImDrawFlags_Closed, 10.0f * s);
        dl->AddPolyline(ringB, kGuideIrisSeg, PopUI::White, ImDrawFlags_Closed, 7.0f * s);
    }

    // キラキラ: 開き始めの瞬間(o が 0〜0.45秒)に、中心からひし形が弾ける
    void DrawGuideIrisSparkles(ImDrawList* dl, ImVec2 c, float o, float s, ImU32 ringColor)
    {
        const float k = o / 0.45f;
        const ImU32 cols[3] = { PopUI::Lemon, PopUI::Pink, ringColor };
        for (int i = 0; i < 10; i++)
        {
            const float ang = 6.2831853f * (i + 0.5f * (i & 1)) / 10.0f + 0.3f;
            const float dist = (40.0f + 260.0f * (1.0f - (1.0f - k) * (1.0f - k))) * s;  // 勢いよく飛んで、ゆっくり止まる
            const float size = (14.0f + 6.0f * (i % 3)) * s * (1.0f - k);
            const ImVec2 p(c.x + std::cos(ang) * dist, c.y + std::sin(ang) * dist);
            dl->AddQuadFilled(ImVec2(p.x, p.y - size), ImVec2(p.x + size * 0.6f, p.y), ImVec2(p.x, p.y + size), ImVec2(p.x - size * 0.6f, p.y), cols[i % 3]);
        }
    }

    // 遊び方の上に、星の形に抜いた暗幕を描く(星の外側を放射状の四角で塗る)。tはアイリスを始めてからの秒
    void DrawGuideIris(ImDrawList* dl, float t, ImU32 ringColor)
    {
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float W = disp.x, H = disp.y;
        const float s = H / 1080.0f;                          // 1080pを基準にした大きさ
        const float full = std::hypot(W, H) * 0.75f;           // 画面の真ん中から、四隅まで届く大きさ(星のへこみの分も込み)
        const float smallR = H * 0.16f;                        // 途中で止まる小さな星
        const ImVec2 c(W * 0.5f, H * 0.5f);                    // 星の中心(画面の真ん中。パッドの図のあたり)

        const float o = t - kIrisHold;                         // 開き始めてからの秒
        const float r = GuideIrisRadius(o, smallR, full);      // 今の星の大きさ
        const float spin = -std::max(0.0f, o) * 5.0f;          // 開きながら回る
        const ImU32 ink = PopUI::Ink;                          // 真っ黒ではなく、HUDの縁取りと同じ濃いぶどう色

        DrawGuideIrisCurtain(dl, c, r, spin, ink);
        DrawGuideIrisDots(dl, c, r, spin, s);
        if (r >= 1.0f) DrawGuideIrisRing(dl, c, r, spin, s, ringColor);
        if (o >= 0.0f && o < 0.45f) DrawGuideIrisSparkles(dl, c, o, s, ringColor);
    }

    // 4つの角を持つキラッとした星(縦横に細長いひし形を2枚重ねる)
    void DrawTwinkle(ImDrawList* dl, ImVec2 p, float size, ImU32 color)
    {
        if (size <= 0.5f) return;
        const float thin = size * 0.22f;  // 星の腕の太さ
        dl->AddQuadFilled(ImVec2(p.x, p.y - size), ImVec2(p.x + thin, p.y), ImVec2(p.x, p.y + size), ImVec2(p.x - thin, p.y), color);
        dl->AddQuadFilled(ImVec2(p.x - size, p.y), ImVec2(p.x, p.y - thin), ImVec2(p.x + size, p.y), ImVec2(p.x, p.y + thin), color);
        dl->AddCircleFilled(p, thin * 0.9f, PopUI::White, 10);  // 真ん中を白く光らせる
    }

    // 目立つ「閉じる」。ピンクのぷにっとしたボタンを、ゆっくり弾ませ、まわりに光の輪とキラキラを出し、表面に光の筋を流す。
    // (テストプレイで、遊び方を閉じるボタンがどこか分かりにくかったため)。押されたらtrue
    bool SparkleCloseButton(const char* label, ImVec2 size)
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float now = static_cast<float>(ImGui::GetTime());
        const float f = ImGui::GetFontSize();

        // ぴょこぴょこ: 1.6秒ごとに小さく跳ねる(ずっと動くとうるさいので、跳ねる時間は短く)
        const float cycle = std::fmod(now, 1.6f);                                      // 跳ねの周期の中の位置
        const float hop = (cycle < 0.35f) ? std::sin(cycle / 0.35f * 3.14159f) : 0.0f;  // 0→1→0
        const ImVec2 base = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(base.x, base.y - hop * f * 0.25f));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + size.x, p0.y + size.y);
        const float round = size.y * 0.5f;
        // 光の輪とキラキラは窓の縁からはみ出すので、ここだけ画面全体に描けるようにする(窓の縁で切れて見えないように)
        dl->PushClipRect(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, false);

        // 後ろに光の輪: ボタンの形のまま外へ広がって消える輪を、時間をずらして2つ
        for (int i = 0; i < 2; i++)
        {
            const float k = std::fmod(now * 0.8f + i * 0.5f, 1.0f);  // 0→1で広がる
            const float grow = k * f * 0.9f;
            dl->AddRect(ImVec2(p0.x - grow, p0.y - grow), ImVec2(p1.x + grow, p1.y + grow),
                PopUI::WithAlpha(i == 0 ? PopUI::Lemon : PopUI::Pink, (1.0f - k) * 0.85f), round + grow, 0, f * 0.14f * (1.0f - k) + 1.0f);
        }
        // ふんわり光る縁(明るさがゆっくり上下する)。まわりに、ぼんやりした光のもやを3枚重ねる
        const float glow = 0.5f + 0.5f * std::sin(now * 4.0f);
        for (int i = 3; i >= 1; i--)
        {
            const float g = f * 0.22f * i;  // もやの広がり
            dl->AddRectFilled(ImVec2(p0.x - g, p0.y - g), ImVec2(p1.x + g, p1.y + g),
                PopUI::WithAlpha(PopUI::Pink, (0.10f + 0.08f * glow) * (4 - i) / 3.0f), round + g);
        }
        dl->AddRect(ImVec2(p0.x - f * 0.18f, p0.y - f * 0.18f), ImVec2(p1.x + f * 0.18f, p1.y + f * 0.18f),
            PopUI::WithAlpha(PopUI::Lemon, 0.45f + 0.45f * glow), round + f * 0.18f, 0, f * 0.12f);

        dl->PopClipRect();
        const bool pressed = PopUI::Button(label, size, PopUI::Pink);

        // 表面に光の筋を流す(ボタンの中だけに描く。2.2秒に1回、斜めの白い帯が左から右へ)
        {
            const float k = std::fmod(now, 2.2f) / 0.6f;  // 0→1の間だけ流れる
            if (k < 1.0f)
            {
                const float bandW = size.y * 0.45f;                                  // 帯の幅
                const float x = p0.x - bandW * 2.0f + (size.x + bandW * 4.0f) * k;  // 帯の今の位置
                dl->PushClipRect(ImVec2(p0.x + 2.0f, p0.y + 2.0f), ImVec2(p1.x - 2.0f, p1.y - 2.0f), true);
                dl->AddQuadFilled(ImVec2(x, p0.y), ImVec2(x + bandW, p0.y), ImVec2(x + bandW - size.y * 0.5f, p1.y), ImVec2(x - size.y * 0.5f, p1.y),
                    PopUI::WithAlpha(PopUI::White, 0.35f));
                dl->PopClipRect();
            }
        }

        // まわりのキラキラ: 決まった場所で、それぞれの間隔でまたたく
        struct Spot { float x, y, speed, phase, size; ImU32 color; };
        // (x, yはボタンの大きさに対する位置。1つ目は字の右上、ボタンの縁に重ねて「キラッ」と見せる)
        const Spot spots[] =
        {
            {  0.93f, -0.05f, 2.3f, 0.0f, 1.10f, PopUI::Lemon },
            { -0.04f, -0.30f, 1.9f, 1.3f, 0.80f, PopUI::White },
            {  0.55f, -0.50f, 2.7f, 2.1f, 0.70f, PopUI::Pink  },
            {  1.12f,  0.70f, 2.1f, 0.7f, 0.85f, PopUI::White },
            {  0.30f,  1.25f, 2.5f, 3.0f, 0.70f, PopUI::Lemon },
            { -0.08f,  0.85f, 1.7f, 4.2f, 0.70f, PopUI::Mint  },
            {  1.30f, -0.15f, 2.9f, 5.0f, 0.65f, PopUI::Lemon },
            {  0.10f, -0.20f, 3.1f, 2.6f, 0.60f, PopUI::Lemon },
        };
        dl->PushClipRect(ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize, false);
        for (const Spot& sp : spots)
        {
            const float tw = std::max(0.0f, std::sin(now * sp.speed + sp.phase));  // 0→1→0でまたたく(半分の時間は消えている)
            DrawTwinkle(dl, ImVec2(p0.x + size.x * sp.x, p0.y + size.y * sp.y), f * sp.size * tw, PopUI::WithAlpha(sp.color, tw));
        }
        dl->PopClipRect();
        return pressed;  // (跳ねた分、次にSameLineで並べる物の高さもずれるので、呼ぶ側で高さを決め直す)
    }
}

std::string HowToPlay::AllText()
{
    std::string all;
    for (const Callout& c : kCallouts) { all += c.button; all += c.text; }
    for (const Skill& s : kGunSkills) { all += s.pad; all += s.name; all += s.desc; all += s.keys; }
    for (const Skill& s : kShieldSkills) { all += s.pad; all += s.name; all += s.desc; all += s.keys; }
    for (const KeyCallout& k : kKeyCallouts) { all += k.keys; all += k.action; }
    for (const MouseItem& m : kMouseItems) { all += m.part; all += m.action; }
    all += "Esc";
    for (const char* t : kMiscTexts) { all += t; }
    for (const RuleCard& r : BuildRules()) { all += r.title; for (const auto& l : r.lines) all += l; }  // ルール
    return all;
}

void HowToPlay::DrawTitleGuide(bool& open, ImVec2 pos, ImVec2 pivot)
{
    if (!open)
    {
        return;
    }
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    ImFont* font = DebugUI::GetGuideFont();
    ImGui::PushFont(font);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(0.97f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::Begin("##TitleHowToPlay", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);
    // 文字の大きさ: 画面の高さの36分の1(1080なら30px)。タイトルの左下のパネルの右に収まるよう、横幅でも抑える
    const float target = std::clamp(std::min(disp.y / 36.0f, (disp.x - pos.x - 24.0f) / 26.0f), 14.0f, 34.0f);
    ImGui::SetWindowFontScale(target / (font->FontSize * ImGui::GetIO().FontGlobalScale));
    const float f = ImGui::GetFontSize();

    ImGui::TextColored(kHeadColor, "はじめ方");
    ImGui::Separator();
    ImGui::Spacing();

    // 始めるまでの3つの手順
    ImGui::TextUnformatted("① 陣営を選択しよう(オプションから)");
    ImGui::Indent(f * 1.4f);
    ImGui::TextColored(kGunColor, "銃:攻める");
    ImGui::SameLine(0.0f, f);
    ImGui::TextColored(kShieldColor, "盾:守る");
    ImGui::TextColored(kSubColor, "銃は拠点を制圧したら勝ち、盾は時間まで守り切ったら勝ち");
    ImGui::Unindent(f * 1.4f);
    ImGui::Spacing();
    ImGui::TextUnformatted("② モデル選択で、好きなキャラを選択しよう(ロビーの「キャラ」でも変えられる)");
    ImGui::Spacing();
    ImGui::TextUnformatted("③ サーバーの合言葉を入力して、ロビーへ");
    ImGui::Indent(f * 1.4f);
    ImGui::TextColored(kSubColor, "「はじめる」→ 合言葉を入れて「接続してスタート」");
    ImGui::Unindent(f * 1.4f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kSubColor, "操作は「遊び方」、決まりは「ルール」で見られます");
    ImGui::Spacing();

    if (ImGui::Button("閉じる", ImVec2(f * 6.0f, f * 1.6f)))
    {
        open = false;
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// ---- DrawLobbyGuide の部品(見出し → ページ → 下の段 → 開く時のアイリス) ----
namespace
{
    // 見出し: 「遊び方」と、自分の陣営(f=今の文字の大きさ)
    void DrawGuideHeading(PlayerTeam myTeam, float f)
    {
        ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale * 1.3f);
        ImGui::TextColored(kHeadColor, "遊び方");
        ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale / 1.3f);
        if (myTeam == PlayerTeam::Gun || myTeam == PlayerTeam::Shield)
        {
            // 3つの文字(「あなたは」「銃」「の陣営」)を同じ高さに並べる(大きな見出しの後にSameLineすると、
            // ImGuiが見出しの文字の高さに合わせ直して、2つ目から上へずれるため。高さを決めて毎回そこへ置く)
            ImGui::SameLine(0.0f, f * 1.0f);
            const float textY = ImGui::GetCursorPosY() + f * 0.15f;  // 3つとも置く高さ
            ImGui::SetCursorPosY(textY);
            ImGui::TextColored(kSubColor, "あなたは");
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::SetCursorPosY(textY);
            ImGui::TextColored(myTeam == PlayerTeam::Gun ? kGunColor : kShieldColor, "%s", myTeam == PlayerTeam::Gun ? "銃" : "盾");
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::SetCursorPosY(textY);
            ImGui::TextColored(kSubColor, "の陣営");
        }
    }

    // ページ(タブ)。開いた瞬間は、パッドで遊んでいれば「コントローラー」、キーボードなら「キーボード・マウス」を開く
    void DrawGuidePages(bool justOpened, PlayerTeam myTeam, float f)
    {
        const float footerH = f * 2.4f;  // 下の「閉じる」の段の高さ
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(f * 0.8f, f * 0.25f));
        // 今開いているページのタブが一目で分かるよう、選んでいるタブだけ明るい青にし、ほかは暗くする
        ImGui::PushStyleColor(ImGuiCol_Tab, PopUI::ToVec4(PopUI::GrapeDeep));
        ImGui::PushStyleColor(ImGuiCol_TabHovered, PopUI::ToVec4(PopUI::Lavender));
        ImGui::PushStyleColor(ImGuiCol_TabSelected, PopUI::ToVec4(PopUI::Pink));
        ImGui::PushStyleColor(ImGuiCol_TabDimmed, PopUI::ToVec4(PopUI::GrapeDeep));
        ImGui::PushStyleColor(ImGuiCol_TabDimmedSelected, PopUI::ToVec4(PopUI::Pink));
        if (ImGui::BeginTabBar("##HowToTabs"))
        {
            const bool pad = CInputManager::GetInstance().IsPadLastUsed();
            auto tab = [&](const char* label, bool selectNow) -> bool
                {
                    return ImGui::BeginTabItem(label, nullptr, (justOpened && selectNow) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None);
                };
            // ページごとに、空いている高さに合わせて文字をもう一回り大きくする(2・3ページ目は縦に余裕があるため)。
            // 1ページ目はパッドの図の横幅で文字の大きさが決まるので、図を上下の真ん中に置いて余白を散らす
            const float baseScale = ImGui::GetCurrentWindow()->FontWindowScale;
            auto pageScale = [&](float wantH, float wantW, float areaW, float areaH)
                {
                    const float k = std::clamp(std::min(areaH / (f * wantH), areaW / (f * wantW)), 1.0f, 1.6f);  // 今の文字の大きさの何倍まで入るか
                    ImGui::SetWindowFontScale(baseScale * k);
                };
            // (ページは「コントローラー」「コントローラーの得意技」「キーボード・マウス」「キーボードの得意技」の4つ。
            //  パッドとキーボードを1枚のカードへ両方書くと、パッドで遊ぶ人には読む所が多すぎるため)
            if (tab("コントローラー", pad))
            {
                ImGui::Spacing();
                const float areaH = ImGui::GetContentRegionAvail().y - footerH;
                DrawBasicPage(ImGui::GetContentRegionAvail().x, areaH);
                ImGui::EndTabItem();
            }
            if (tab("コントローラーの得意技", false))
            {
                ImGui::Spacing();
                const float areaW = ImGui::GetContentRegionAvail().x;
                const float areaH = ImGui::GetContentRegionAvail().y - footerH;
                pageScale(18.0f, 37.0f, areaW, areaH);  // カード2枚: 1枚の中身はおよそ文字18行分の高さ・18文字分の幅
                DrawTeamPage(myTeam, areaW, areaH, false);
                ImGui::SetWindowFontScale(baseScale);
                ImGui::EndTabItem();
            }
            if (tab("キーボード・マウス", !pad))
            {
                ImGui::Spacing();
                const float areaW = ImGui::GetContentRegionAvail().x;
                const float areaH = ImGui::GetContentRegionAvail().y - footerH;
                pageScale(14.0f, 54.0f, areaW, areaH);  // 左の説明・キーボードの図・右のマウスの説明が横に並ぶ大きさまで
                DrawKeyboardPage(areaW, areaH);
                ImGui::SetWindowFontScale(baseScale);
                ImGui::EndTabItem();
            }
            if (tab("キーボードの得意技", false))
            {
                ImGui::Spacing();
                const float areaW = ImGui::GetContentRegionAvail().x;
                const float areaH = ImGui::GetContentRegionAvail().y - footerH;
                pageScale(13.0f, 34.0f, areaW, areaH);  // 図が無い分、文字を大きくする
                DrawTeamPage(myTeam, areaW, areaH, true);
                ImGui::SetWindowFontScale(baseScale);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::PopStyleColor(5);
        ImGui::PopStyleVar();
    }

    // 下の段: 閉じるボタン(キラキラ光らせて目立たせる)と、練習の案内(窓の下に揃える)
    void DrawGuideFooter(bool& open, bool inLobby, float f)
    {
        const float footerY = ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - f * 1.7f;  // 下の段の高さ(ボタンが跳ねても案内は動かさない)
        ImGui::SetCursorPosY(footerY);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + f * 0.3f);  // 光の輪がはみ出す分、窓の縁から少し離す
        if (SparkleCloseButton("閉じる##howto", ImVec2(f * 6.0f, f * 1.7f)))
        {
            open = false;
        }
        if (inLobby)
        {
            // 練習の案内はロビーだけ(タイトルでは「練習へ」のボタンが無く、初めて見た人には何のことか分からないため)
            ImGui::SameLine(0.0f, f * 1.2f);
            ImGui::SetCursorPosY(footerY + f * 0.3f);
            ImGui::TextColored(kSubColor, "練習(右上の「練習へ」)で、ひと通り試せます");
        }
    }

    // 起動して最初に自動で開いた時は、星の形の穴が開いていくアイリスで見せる(落ちて戻った時のアイリスと同じ動き)
    void UpdateGuideIris(bool justOpened, PlayerTeam myTeam)
    {
        if (justOpened && s_irisArmed)
        {
            s_irisArmed = false;
            s_irisStart = static_cast<float>(ImGui::GetTime());
            s_irisSounded = false;
        }
        if (s_irisStart >= 0.0f)
        {
            const float t = static_cast<float>(ImGui::GetTime()) - s_irisStart;
            if (t >= kIrisTotal)
            {
                s_irisStart = -1.0f;  // 開き終わった
            }
            else
            {
                if (!s_irisSounded && t >= kIrisHold)
                {
                    s_irisSounded = true;
                    SoundManager::Play(Se::Pickup, 0.7f, 1.25f);  // 星がぽんと開く時の「キラッ」(戻った時のアイリスと同じ音)
                }
                const ImU32 ring = (myTeam == PlayerTeam::Gun) ? PopUI::Peach : (myTeam == PlayerTeam::Shield ? PopUI::Sky : PopUI::Pink);  // 輪は自分の陣営の色
                DrawGuideIris(ImGui::GetForegroundDrawList(), t, ring);
            }
        }
    }
}

// 遊び方(画面全体の窓。ロビーとタイトルの「遊び方」から開く)(部品はこのすぐ上に並ぶ)
void HowToPlay::DrawLobbyGuide(bool& open, PlayerTeam myTeam, float /*fontScale*/, bool inLobby)
{
    static bool s_wasOpen = false;  // 前のフレームに開いていたか(開いた瞬間を見分け、その時だけページを選び直す)
    if (!open)
    {
        s_wasOpen = false;
        return;
    }
    const bool justOpened = !s_wasOpen;
    s_wasOpen = true;
    s_guideShown = true;  // この起動で、もう遊び方を開いた(タイトルで開いていれば、ロビーでは自動で開かない)
    const ImVec2 disp = ImGui::GetIO().DisplaySize;

    // 後ろの3D画面を暗くして、文字と図を読みやすくする
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), disp, IM_COL32(0, 0, 0, 160));

    // 画面全体を使う
    const ImVec2 winSize = disp;  // 窓の大きさ(画面全体。少しでも小さいと、まわりに後ろの画面の端が見える)
    ImFont* font = DebugUI::GetGuideFont();
    ImGui::PushFont(font);
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSize, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(1.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));  // 画面全体なので縁は出さない
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(disp.x * 0.03f, disp.y * 0.04f));  // 画面全体なので、文字は端から少し離す
    ImGui::SetNextWindowFocus();  // タイトルの操作パネルなど、ほかの窓より前に出す
    ImGui::Begin("##LobbyHowToPlay", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    // 文字の大きさ: 画面の高さの30分の1(1080なら36px)を目安にし、1ページ目の図(文字およそ50個分の横幅)が収まる所まで縮める
    const float padX = ImGui::GetStyle().WindowPadding.x;
    const float target = std::clamp(std::min(disp.y / 30.0f, (winSize.x - padX * 2.0f) / 50.0f), 13.0f, 40.0f);
    ImGui::SetWindowFontScale(target / (font->FontSize * ImGui::GetIO().FontGlobalScale));
    const float f = ImGui::GetFontSize();

    DrawGuideHeading(myTeam, f);              // 見出し: 「遊び方」と、自分の陣営
    DrawGuidePages(justOpened, myTeam, f);    // ページ(4つのタブ)
    DrawGuideFooter(open, inLobby, f);        // 下の段: 閉じるボタンと練習の案内

    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    ImGui::PopFont();

    UpdateGuideIris(justOpened, myTeam);      // 起動して最初に自動で開いた時のアイリス
}

void HowToPlay::PlayOpenIris()
{
    s_irisArmed = true;
}

void HowToPlay::DrawRules(bool& open)
{
    if (!open)
    {
        return;
    }
    const ImVec2 disp = ImGui::GetIO().DisplaySize;

    // 後ろの3D画面を暗くして、文字を読みやすくする(遊び方と同じ)
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), disp, IM_COL32(0, 0, 0, 150));

    const ImVec2 winSize = disp;  // 窓の大きさ(画面全体。少しでも小さいと、まわりに後ろの画面の端が見える)
    ImFont* font = DebugUI::GetGuideFont();
    ImGui::PushFont(font);
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(winSize, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, PopUI::PanelBgV(1.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));  // 画面全体なので縁は出さない
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(disp.x * 0.04f, disp.y * 0.05f));  // 画面全体なので、文字は端から少し離す
    ImGui::SetNextWindowFocus();  // タイトルの操作パネルなど、ほかの窓より前に出す
    ImGui::Begin("##RulesPanel", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    // 文字の大きさ: 画面の高さの34分の1(1080なら約32px)。カード1枚の横幅に、文字がおよそ24個入る所まで縮める
    const float target = std::clamp(std::min(disp.y / 34.0f, winSize.x / 52.0f), 13.0f, 36.0f);
    ImGui::SetWindowFontScale(target / (font->FontSize * ImGui::GetIO().FontGlobalScale));
    const float f = ImGui::GetFontSize();

    // 見出し
    ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale * 1.3f);
    ImGui::TextColored(kHeadColor, "ルール");
    ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale / 1.3f);
    ImGui::Separator();
    ImGui::Spacing();

    // カードを2列に並べる(下の「閉じる」の段は残す)
    const float footerH = std::clamp(disp.y / 30.0f, 13.0f, 40.0f) * 2.4f;  // 「閉じる」の段の高さ(ボタンは遊び方と同じ大きさ)
    ImGui::BeginChild("##RulesBody", ImVec2(0.0f, -footerH), false);
    if (ImGui::BeginTable("##RulesTable", 2, ImGuiTableFlags_SizingStretchSame))
    {
        for (const RuleCard& card : BuildRules())
        {
            ImGui::TableNextColumn();
            ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale * 1.12f);
            ImGui::TextColored(card.color, "%s", card.title.c_str());
            ImGui::SetWindowFontScale(ImGui::GetCurrentWindow()->FontWindowScale / 1.12f);
            for (const std::string& line : card.lines)
            {
                ImGui::TextColored(kSubColor, "・");
                ImGui::SameLine(0.0f, f * 0.2f);
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextUnformatted(line.c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::Dummy(ImVec2(0.0f, f * 0.6f));  // カードの間をあける
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();

    // 「閉じる」は遊び方と同じ、キラキラ光るピンクのボタン(見た目をそろえる)
    // 大きさも遊び方のボタンと同じにする(遊び方の文字の大きさ = 画面の高さの30分の1で作る)
    const float bodyScale = ImGui::GetCurrentWindow()->FontWindowScale;                              // 本文の文字の倍率(後で戻す)
    const float guideSize = std::clamp(disp.y / 30.0f, 13.0f, 40.0f);                                 // 遊び方の文字の大きさ
    ImGui::SetWindowFontScale(guideSize / (font->FontSize * ImGui::GetIO().FontGlobalScale));
    const float g = ImGui::GetFontSize();                                                            // ボタンの大きさの基準
    const float footerY = ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - g * 1.7f;  // 下の段の高さ
    ImGui::SetCursorPosY(footerY);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + g * 0.3f);  // 光の輪がはみ出す分、窓の縁から少し離す
    if (SparkleCloseButton("閉じる##rules", ImVec2(g * 6.0f, g * 1.7f)))
    {
        open = false;
    }
    ImGui::SetWindowFontScale(bodyScale);
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    ImGui::PopFont();
}

bool HowToPlay::GuideWasShown()
{
    return s_guideShown;
}

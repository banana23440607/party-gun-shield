#pragma once
#include "../imgui/imgui.h"

// ポップで可愛いUIの共通部品。
// 画面に出すUI(HUD・メニュー・遊び方)を「おもちゃ箱・ジオラマ風」の見た目に合わせるため、
// 色・形・文字の縁取りをここにまとめて、どの画面も同じ作りで描く。
// 方針: ぶどう色の板に太い白のふち、角はしっかり丸く、文字は濃いぶどう色の太い縁取り、差し色はキャンディ色
namespace PopUI
{
    // --- 色(キャンディ色のパレット) ---
    constexpr ImU32 Ink       = IM_COL32(64, 34, 92, 255);     // 縁取り・影の濃いぶどう色(黒の代わり)
    constexpr ImU32 Grape     = IM_COL32(104, 68, 164, 255);   // 板の地の色
    constexpr ImU32 GrapeDeep = IM_COL32(74, 46, 124, 255);    // 板の中の、一段沈んだ所(入力欄・ゲージの溝)
    constexpr ImU32 White     = IM_COL32(255, 255, 255, 255);
    constexpr ImU32 Cream     = IM_COL32(255, 249, 238, 255);  // 文字の白(真っ白より少し温かい)
    constexpr ImU32 Pink      = IM_COL32(255, 110, 170, 255);  // 一番の差し色(決定・大事なボタン)
    constexpr ImU32 Mint      = IM_COL32(80, 225, 180, 255);   // 良い知らせ(準備OK・回復)
    constexpr ImU32 Lemon     = IM_COL32(255, 218, 74, 255);   // 注目(制圧ゲージ・ダッシュ)
    constexpr ImU32 Sky       = IM_COL32(96, 190, 255, 255);   // 盾の陣営
    constexpr ImU32 Peach     = IM_COL32(255, 150, 84, 255);   // 銃の陣営
    constexpr ImU32 Lavender  = IM_COL32(178, 150, 255, 255);  // 普通のボタン
    constexpr ImU32 Coral     = IM_COL32(255, 92, 104, 255);   // 悪い知らせ(被弾・時間切れ間近)

    // ImGuiの色(ImVec4)で欲しい時用
    ImVec4 ToVec4(ImU32 c);
    ImVec4 PanelBgV(float alpha = 0.96f);   // 窓の地(ぶどう色)
    ImVec4 AccentV(int state = 0);          // 大事なボタン(ピンク)。state: 0=普通, 1=乗せた, 2=押した

    // 色の加工
    ImU32 WithAlpha(ImU32 c, float alpha01);  // アルファだけ掛ける
    ImU32 Mix(ImU32 a, ImU32 b, float t);     // aからbへtだけ混ぜる(0=a, 1=b)
    ImU32 Lighten(ImU32 c, float t);          // 白へtだけ寄せる
    ImU32 Darken(ImU32 c, float t);           // 濃いぶどう色へtだけ寄せる
    ImU32 HeatColor(float heat01);            // 危なさの色: 0=ミント(安全)→レモン→ピーチ→1=コーラル(危ない)。ふっとび%の表示に使う

    // --- 文字 ---
    // 太い縁取り(濃いぶどう色)と、下にずらした影を付けて文字を描く。どんな背景の上でも読める。
    // outline<0なら文字の大きさから決める
    void Text(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 fill, const char* text,
              float outline = -1.0f, ImU32 outlineColor = Ink, float alpha01 = 1.0f);
    // 中心を指定して描く
    void TextCentered(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 fill, const char* text,
                      float outline = -1.0f, ImU32 outlineColor = Ink, float alpha01 = 1.0f);
    ImVec2 TextSize(ImFont* font, float size, const char* text);
    // ステッカー風の文字: 内側に白、外側に濃いぶどう色の二重の縁取り(ロゴ・大きなバナー用)
    void StickerText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 fill, const char* text, float alpha01 = 1.0f);
    void StickerTextCentered(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 fill, const char* text, float alpha01 = 1.0f);
    // 1文字ずつキャンディ色を変えて、波のように上下させるロゴ。centerは文字列の中心、timeは秒
    // intro: 出てからの秒(1文字ずつ上から落ちて弾む。大きい値なら落ち切った状態)。hop: 0〜1、ロゴ全体がぴょんと跳ねる強さ
    void Logo(ImDrawList* dl, ImFont* font, float size, ImVec2 center, const char* text, float time, float alpha01 = 1.0f,
              float intro = 100.0f, float hop = 0.0f);

    // --- 板・札 ---
    // 角の丸い板。下に濃い影、まわりに太い白のふち、上半分にうっすら光(キャンディの艶)を描く
    void Panel(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 fill, float rounding = 16.0f,
               float border = 3.0f, ImU32 borderColor = White, float alpha01 = 1.0f);
    // 文字の入った丸い札(ステッカー風)。posは左上。描いた札の大きさを返す
    ImVec2 Pill(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 fill, ImU32 textColor, const char* text,
                float alpha01 = 1.0f);
    // 中心を指定して描く札
    void PillCentered(ImDrawList* dl, ImFont* font, float size, ImVec2 center, ImU32 fill, ImU32 textColor, const char* text,
                      float alpha01 = 1.0f);

    // --- ゲージ ---
    // カプセル形のゲージ。白いふちの中に溝を掘り、満ちている所はキャンディの斜めしまを流す。
    // segments>=2なら、区切りの線を入れる(何マス分かが分かるように)
    void Gauge(ImDrawList* dl, ImVec2 pos, ImVec2 size, float ratio01, ImU32 fill, int segments = 1, float alpha01 = 1.0f);

    // --- ボタン(ImGuiのウィンドウの中で使う) ---
    // ぷにっと膨らむ丸いボタン。乗せると少し大きくなり、押すと縮む。押された瞬間にtrue
    bool Button(const char* label, ImVec2 size, ImU32 fill = Lavender, ImFont* font = nullptr, float fontSize = 0.0f);

    // --- 全体の見た目 ---
    // ImGuiのスタイル(窓・ボタン・入力欄・タブなど)をポップな色と丸みにする
    void ApplyTheme(ImGuiStyle& style);

    // 揺れ・跳ねの計算(時間tで0→1→0を繰り返す等)
    float Bounce(float t01);  // 0→1で、少し行き過ぎてから戻る(ぽよん)

    // --- かわいいHUDの部品(試合中のUI) ---
    // クリーム色のステッカーのカード。やわらかい影・アクセント色の水玉(マップの壁と同じ柄)・白い太ふち・アクセント色の細いふち
    void CuteCard(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 accent, float scale, float alpha01 = 1.0f, float rounding = -1.0f);
    // カードの上で読む文字の色(濃いぶどう色)。白いふちを付けて描く
    void CuteText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 fill, const char* text, float alpha01 = 1.0f);
    // 小さなキラキラ(4つの角の星)
    void Sparkle(ImDrawList* dl, ImVec2 center, float size, ImU32 color);
    // 5つの角の星(ふち付き)。rは外側の半径
    void Star(ImDrawList* dl, ImVec2 center, float r, ImU32 fill, ImU32 rim, float rimThickness);
    // 武器のアイコン。ステッカー風: 濃いぶどう色の太いふち・パーツごとの色・白い艶。sizeはアイコンの横幅のめやす(px)。
    // おもちゃの水鉄砲(本体の色はbody)と、紋章の付いた盾(地の色はbody)
    void IconBlaster(ImDrawList* dl, ImVec2 center, float size, ImU32 body, float alpha01 = 1.0f);
    void IconShield(ImDrawList* dl, ImVec2 center, float size, ImU32 body, float alpha01 = 1.0f);

    // --- 積み木のHUD(マップの積み木・遮蔽物と同じ見た目にそろえる) ---
    // 厚みのある積み木の板。表はcolor(パステル)に白い水玉、下に一段濃い「厚み」、外側は濃いぶどう色の太い輪郭(マップの輪郭線と同じ色)。
    // p0〜p1は表の面(厚みはその下にはみ出す)
    void ToyBlock(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 color, float scale, float alpha01 = 1.0f);
    // 積み木の板の上に彫ったゲージ。溝は板の色を少し濃くした色(暗い紫にしない)、中身はfillのキャンディのしま、輪郭は濃いぶどう色
    void ToyGauge(ImDrawList* dl, ImVec2 pos, ImVec2 size, float ratio01, ImU32 fill, ImU32 boardColor, float scale, int segments = 1, float alpha01 = 1.0f);
    // 厚みのある丸い積み木(時計など)。表はcolor、下に一段濃い厚み、濃いぶどう色の太い輪郭、上に艶
    void ToyDisc(ImDrawList* dl, ImVec2 center, float radius, ImU32 color, float scale, float alpha01 = 1.0f);
    // 包み紙の付いたうずまきの飴(試合の時計)。radiusは玉の半径、wrapLenは左右の包み紙の長さ、
    // tiltは傾き(ラジアン)、timeは秒(うずまきをゆっくり回す)
    void Candy(ImDrawList* dl, ImVec2 center, float radius, float wrapLen, ImU32 color, ImU32 wrapColor, float scale, float tilt, float time);
    // 板の色(陣営や武器の色を白へ寄せたパステル)
    inline ImU32 BoardColor(ImU32 c) { return Lighten(c, 0.5f); }
}

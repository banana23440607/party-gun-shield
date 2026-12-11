#pragma once
#include "../imgui/imgui.h"
#include <ostream>

// ゲーム中HUDの要素一覧。HudLayoutの設定配列の添字としても使う
enum class HudElement
{
    SelfBoard,         // 左上: 自分の板(名前・ふっとび%)。保存ファイルの古い名前 TeamHp も読む
    ShieldGauge,       // 盾の耐久値(盾を持っている時。右下の装備パネルに出すので、位置は使わない)
    ZoneStatus,        // 左上: 拠点の中にいる時の「制圧中/阻止中」
    BaseGauge,         // 上中央: 制圧ゲージ + 残り時間
    OutcomeBanner,     // 判定バナー(PARRY!/BLOCK/HIT!、勝敗)
    GuardIcon,         // 盾アイコン(パリィを受け付ける間の輪・盾が壊れた印。盾を持っている時。画面の真ん中で、位置は動かせない)
    RespawnCountdown,  // 落ちてから復活するまでのカウントダウン
    AmmoCount,         // 弾数(銃を持っている時。右下の装備パネルに出すので、位置は使わない)
    DashGauge,         // 右下: ダッシュ残量
    Reticle,           // 画面中央のレティクル(銃を持っている間)
    NameTag,           // 頭上のニックネーム
    ShieldOverlay,     // 一人称の盾(盾を構えている間、画面下にせり上がる半透明の盾)
    HitMarker,         // ヒットマーカー(自分の弾が当たった瞬間に画面中央に出す×印)
    Announcement,      // ゲージの下: 終盤の告知(残り60秒、拠点が危険など)
    Countdown,         // 残り10秒の大きなカウントダウン
    KillLog,           // 右上: キルログ(誰が誰を撃破したか)
    ResultPanel,       // 決着後の戦績
    WeaponSlots,       // 左下: 武器スロット(銃と盾。下中央だと照準の下で自分のキャラと重なって見えにくいので、左下)
    Count
};

// 後から見つけてきた画像に差し替えられるテクスチャ枠。ファイルが無い間はコード側で描いた仮の図形で代用する
enum class HudTexture
{
    ShieldIcon,        // 盾アイコン(白いシルエット推奨。状態に応じてコード側で色を乗算する)
    BrokenMark,        // 盾破壊時に盾アイコンへ被せる×マーク
    BannerBackground,  // 判定バナーの背景(白系推奨。PARRY=緑/BLOCK=黄/HIT=赤などを乗算する)
    ShieldOverlay,     // 一人称の盾(白系推奨。ガードの状態に応じた色を乗算する)
    Count
};

// HUD各要素の表示ON/OFF・位置・大きさを1か所にまとめ、F1の「HUD」タブから実機で調整して
// ファイル(Assets/Config/hud_layout.txt)へ保存できるようにしたもの。
// 位置は「画面比の基準点(anchor)+ピクセルのずらし(offset)」で持つので、ウィンドウサイズが変わっても
// 右下の要素は右下に、中央の要素は中央に留まる。各要素のどこが基準点に来るか(左上/中央/右下など)は
// 描画側の要素ごとに決めている
class HudLayout
{
public:
    struct Element
    {
        const char* key;    // 保存ファイル上の名前(英数字)
        const char* label;  // F1タブでの表示名
        bool  hasPosition;  // 位置を動かせる要素か(レティクル・ネームタグ・盾アイコン・ヒットマーカー・装備パネルの中の盾の耐久と弾数は、位置が決まっているので大きさのみ)
        bool  visible;      // 出すか
        ImVec2 anchor;      // 画面に対する基準点(0〜1。0,0=左上、1,1=右下)
        ImVec2 offset;      // 基準点からのずらし(ピクセル)
        float scale;        // 大きさの倍率
    };

    static Element& Get(HudElement e);  // 要素の設定(書き換えてよい)
    static bool   IsVisible(HudElement e) { return Get(e).visible; }
    static ImVec2 Position(HudElement e);  // anchor×画面サイズ+offset×全体の倍率(画面左上原点のピクセル座標)
    static float  Scale(HudElement e) { return Get(e).scale * GlobalFactor(e); }  // 要素の倍率 × 全体の倍率

    // HUD全体の大きさ(テストプレイで「UIが小さくて見にくい」と言われたため、大きくできるようにしている)。
    // 要素ごとの大きさ・ずらしに、この倍率と「画面の高さ÷1080」を掛ける(画面が小さい時は小さく、大きい時は大きく)。
    // 画面全体を覆う物(一人称の盾)には掛けない
    static float GlobalFactor(HudElement e);
    static float s_globalScale;  // 全体の倍率(F1の「HUD」タブで変えて保存できる)

    // F1の「プレビュー表示」がONの間はtrue。各HUDは普段出ない状態(撃破中・盾破壊など)もサンプル値で表示し、
    // 実際にその状態にならなくても配置を調整できるようにする
    static bool IsPreview() { return s_preview; }
    static void SetPreview(bool on) { s_preview = on; }  // 外から入れる(開発用の環境変数 PGS_HUD_PREVIEW)

    // 差し替え用テクスチャ(読み込めていなければnullptrを返すので、呼び出し側は仮の図形で代用する)。
    // outSizeには画像の実寸(ピクセル)を返す
    static ImTextureID Texture(HudTexture t, ImVec2* outSize = nullptr);

    // 保存ファイルとテクスチャを読み込む(初回だけ。2回目以降は何もしない)
    static void EnsureLoaded();

    // F1の「HUD」タブの中身を描く
    static void DrawEditorTab();

    // 今の配置をファイルへ書き出す(F1上部の「調整値を保存」からも呼ぶ)
    static bool Save();

private:
    static bool Load();
    static void WriteTo(std::ostream& ofs);  // 保存ファイルの中身を書き出す(保存先が複数あるため分けた)
    static void ResetToDefault();
    static void ReloadTextures();

    static bool s_preview;
    static bool s_loaded;
};

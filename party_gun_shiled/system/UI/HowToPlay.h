#pragma once
#include "../imgui/imgui.h"
#include "../Network/GameSession.h"
#include <string>

// 「遊び方」の画面。タイトルとロビーの両方から開く。
// - タイトル: 始めるまでの手順(陣営→モデル→合言葉)
// - ロビー: 操作の一覧。パッドのボタンを先に、キーボード・マウスを括弧で書く。
//   全員が使える操作は「共通」、陣営の得意技は陣営ごとに分けて出す
namespace HowToPlay
{
    // タイトルの「遊び方」。posは窓の置き場所、pivotは窓のどこをposに合わせるか。「閉じる」を押すとopenがfalseになる
    void DrawTitleGuide(bool& open, ImVec2 pos, ImVec2 pivot);

    // ロビーの「遊び方」(画面のほぼ全体に出す。コントローラー/コントローラーの得意技/キーボード・マウス/キーボードの得意技の4ページ)。
    // myTeamの得意技のカードには「あなたの陣営」と添える。fontScaleは使わない(画面の大きさから文字の大きさを決める)
    // inLobbyがfalse(タイトルから開いた時)なら、下の「練習で試せます」の案内は出さない(タイトルには「練習へ」が無いため)
    void DrawLobbyGuide(bool& open, PlayerTeam myTeam, float fontScale, bool inLobby = true);

    // この起動で、遊び方(操作の一覧)を一度でも開いたか(タイトルで読んでいたら、ロビーでは自動で開かない)
    bool GuideWasShown();

    // 「ルール」。勝ち方・ふっとび%・場外・守り方・拠点・アイテムの決まりを、試合の調整値(BalanceConfig)の数字で出す。
    // タイトルとロビーの両方から開く(同じ中身)。画面の真ん中に大きく出し、「閉じる」を押すとopenがfalseになる
    void DrawRules(bool& open);

    // 次に遊び方を開いた時、いきなり出さずに、星の形の穴が開いていくアイリスで見せる(起動して最初に自動で開く時に使う)
    void PlayOpenIris();

    // 遊び方で使う文字を全部つないだもの(大きい文字のフォントに、使う文字だけを入れるために使う)
    std::string AllText();
}

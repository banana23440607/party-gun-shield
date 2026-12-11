#pragma once
// ゲーム(クライアント)で使う乱数を1つにまとめた所。
// 1つの乱数(メルセンヌ・ツイスタ std::mt19937)を置き、どこからでも同じ書き方で、偏りの無い乱数を使えるようにする。
// (std::rand() は MSVC だと 0〜32767 の15ビットしか出ず、rand() % N は小さな偏りも出るので使わない)
// 種は最初に使った時に1回だけ、OSの乱数(std::random_device)と時刻から入れる(起動ごとに違う並びになる)。
//
// 使わない所(わざと別にしている):
//   - サーバーの審判(shared/Referee.h): 決まった種で、同じ試合なら同じ結果にするため
//   - 効果音の高さのゆらぎ(SoundManager): 決まった種でよく、ゲームの乱数の並びに影響させないため
//   - 回線の遅れのまね(NetworkClient): 通信のスレッドから呼ぶので、別に持つ(この乱数はメインのスレッド用)
//   - プレイヤーの番号(GameSession::GetPlayerUuid): 64ビットの値が要る
//
// 注意: メインのスレッド(update/draw)からだけ使う。別のスレッドから同時に使うと並びが壊れる
namespace Random
{
    float Float01();                    // 0以上1未満の小数
    float Range(float lo, float hi);    // lo以上hi未満の小数
    int   Int(int count);               // 0〜count-1 の整数(countが1以下なら0)
    unsigned int UInt();                // 0〜約43億の整数(重み付きの抽選などに)
}

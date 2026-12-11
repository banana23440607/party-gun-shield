#pragma once
#include <string>

// 画面どうしの食い違いを測るための記録。書き始め(Open)は起動オプションを読む時(GameSession)、書く関数は GameScene が試合中に呼ぶ(練習・ロビーでは書かない)。
// 起動オプション「--net-trace ファイル」を付けた時だけ、試合中に「自分の画面に見えている物」をCSVへ書く。
// 同じPCで動かした全員の記録を、同じ時計(Windowsの時刻)で突き合わせて、
// 「撃った人の画面と他の人の画面で、弾や人の位置がどれだけずれたか」
// 「当たったと決まった時、当てられた人の画面では弾が触れていたか」などを数える(tools/netlab/NetTraceAnalyze)。
//
// 行の形(先頭の1文字が種類、2つ目は時刻(マイクロ秒)、3つ目は書いた人のID。位置はm):
//   M,t,me,審判あり(0/1)                     … 方式(0.5秒ごと。書いた後にファイルへ出す)
//   P,t,me,id,x,z                              … 人の位置(毎フレーム。生きている人だけ。自分は本物の位置、他の人は画面に出している位置)
//   B,t,me,弾の番号,x,y,z                      … 弾の位置(毎フレーム。番号の付いた弾だけ)
//   S,t,me,弾の番号,当たった人                  … 自分の画面で、弾が人に触れて見えた(1発につき1人1回)
//   R,t,me,弾の番号                             … 自分の画面で、自分のパリィが決まって見えた(先出しの演出を出した)
//   G,t,me,弾の番号                             … サーバーの審判が「この弾は何かに当たって消えた」と決めた合図が届いた
//   D,t,me,種類,当てた人,当たった人,原因        … 決まった判定(吹っ飛ばし・ブロック・パリィ)を、自分が決めた/受け取った
//                                                 (種類は GameEventType の数、原因は吹っ飛ばした原因(KnockCause の数)。ブロック・パリィは-1)
namespace NetTrace
{
    void Open(const std::wstring& path);  // 書き始める(開けなければ記録しない)
    bool Enabled();                        // 記録中か
    void Close();                          // ファイルを閉じる(Open が前のファイルを閉じる時に使う。ほかに呼ぶ所は無く、プロセスが普通に終わる時に閉じられる)

    // 下の7つは、記録中でなければ何もしない。me は書いた人(自分)のID、netId は弾の番号、位置はm
    void Mode(int me, bool referee);       // M の行(審判ありか)
    void Player(int me, int id, float x, float z);  // P の行(人の位置)
    void Bullet(int me, long long netId, float x, float y, float z);  // B の行(弾の位置)
    void Seen(int me, long long netId, int victimId);  // S の行(弾が victimId の人に触れて見えた)
    void PredictedParry(int me, long long netId);       // R の行(自分のパリィが決まって見えた)
    void Gone(int me, long long netId);          // G の行(サーバーの審判が「この弾は当たって消えた」と決めた合図が届いた)
    void Decision(int me, int type, int senderId, int targetId, int cause);  // D の行(決まった判定)
    void Flush();                          // 溜めた分をファイルへ出す(強制終了で消えないよう、ときどき呼ぶ)
}

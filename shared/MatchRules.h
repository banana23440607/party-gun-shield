#pragma once

// 試合のルール(バランスの値)を、ホストから全員へ1回で配る仕組み。
// バランスの値は各ウィンドウが自分の値で動く(例: 復活までの時間は、落ちた本人のウィンドウが自分の値で決める)ので、
// ホストがF1で変えて保存しただけでは、ほかの人のウィンドウには効かない。
// そこで、ホストが試合開始を押した瞬間にCaptureで自分の値を並べてMatchRulesPacketで1回だけ送り、
// 全員が試合開始の暗転の中でApplyして、試合中はずっとその値を守る(試合中はF1での変更もできないようにしている)。
// サーバーの審判も同じ値を受け取って使う。
//
// 対象: 人数補正の基準値・指数・上下限(TeamScaling)、F1「バランス」の試合中の動きに関わる値(BalanceConfig)、
// マップの大きさごとの設定(MapLayout::SizeInfo)。値の並び順はMatchRules.cppの一覧(Targets)だけで決まるので、送る側と受け取る側でずれない
namespace MatchRules
{
    // 今の値を並べてoutへ入れ、入れた数を返す(maxCountを超える分は入れない)
    int  Capture(float* out, int maxCount);
    // 受け取った値を書き戻す(数が合わない時は、両方にある分だけ書き戻す)
    void Apply(const float* values, int count);
}

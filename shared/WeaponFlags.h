#pragma once
// PlayerState::weaponFlags のビットの名前(数字のまま「& 64」と書くと、何のビットか分からないため)。
// ゲームとサーバーの審判(shared/Referee.cpp、Linux でもビルドする)の両方が使うので、
// 何も読み込まない小さなヘッダーにしてある。
//
// 1つのint に「はい/いいえ」を9つ詰めている(ビットフラグ)。
//   立てる:   flags |= WeaponFlag::Jumbo;
//   調べる:   if (flags & WeaponFlag::Jumbo) { ... }
// 送る時は16ビットに詰める(NetworkTypes.h の PlayerStateWire)ので、使えるのは 1<<0 〜 1<<15 まで。
// 番号は通信の形の一部なので、今ある物の番号を変えてはいけない(古いバージョンと話が合わなくなる)。足す時は空いている番号を使う
namespace WeaponFlag
{
    constexpr int Charging = 1 << 0;  // 1   溜め撃ちを溜めている
    constexpr int ArcMode  = 1 << 1;  // 2   曲射を撃つ構え(山なりに撃つ)
    constexpr int Tackling = 1 << 2;  // 4   盾で突進している
    constexpr int Flying   = 1 << 3;  // 8   吹っ飛んでいる最中・目を回している
    constexpr int Dumbbell = 1 << 4;  // 16  アイテム: ダンベル(吹っ飛ばす距離が伸びる)
    constexpr int Magnet   = 1 << 5;  // 32  アイテム: じしゃく(今は出さない。番号だけ残している)
    constexpr int Jumbo    = 1 << 6;  // 64  アイテム: ジャンボ(体が大きくなる)
    constexpr int Sneaker  = 1 << 7;  // 128 アイテム: スニーカー(足が速い)
    constexpr int Star     = 1 << 8;  // 256 アイテム: スター(自分は吹っ飛ばず、触れた敵を吹っ飛ばす)
}

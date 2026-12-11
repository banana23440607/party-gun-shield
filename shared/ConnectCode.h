#pragma once
#include <cstdint>
#include <string>

// サーバーのWAN側(公開)IPアドレスを、口頭やチャットで伝えやすい短い文字列(接続コード)に変換するための仕組み。
// サーバー(GameServer)が起動時に作って管理画面に出し、ゲーム(GameScene)が入力された接続先を戻すのに使う。
// 両方が shared のこの1つを使う(前は同じ中身の写しを2つ持っていた)。
// 合言葉(GameServer::GenerateRoomCode)と同じ理由で、0/1やI/Oのような見間違えやすい文字を除いた
// 32種類の文字だけを使う。IPアドレス4バイト+チェックサム1バイト=5バイト=ちょうど40bitなので、
// 8文字で過不足なく(パディング無しで)表現できる。
// ※あくまで符号化であって暗号化ではない。目的は「入力の手間を減らすこと」であり、
//   このコードを知っている人にIPアドレスを隠す用途には使えない
namespace ConnectCode
{
    // IPv4アドレス(a.b.c.d)を8文字のコードに変換する(使う文字は大文字と数字だけ)
    std::string Encode(uint8_t a, uint8_t b, uint8_t c, uint8_t d);

    // Encode()で作ったコードを元のIPv4アドレスへ復元する(小文字で打たれても読める)。成功したら a〜d に入れて true を返す。
    // 桁数や文字種が合わない、チェックサムが合わない(=打ち間違い等で中身が壊れている)場合はfalseを返す。
    // 呼び出し側は失敗時、「普通のIPアドレス/ホスト名がそのまま入力された」ものとして扱うフォールバックを想定している
    bool TryDecode(const std::string& code, uint8_t& a, uint8_t& b, uint8_t& c, uint8_t& d);
}

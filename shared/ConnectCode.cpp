#include "ConnectCode.h"
#include <cctype>

namespace
{
    // 合言葉(GameServer::GenerateRoomCode)と同じ文字セット(32文字=5bit)。0/1/I/Oのような見間違えやすい文字を除いてある
    constexpr char kCharset[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    constexpr int kCharsetSize = 32;  // sizeof(kCharset)-1と同じ値だが、意図が伝わるよう定数として持たせておく

    // チェックサムに混ぜる固定値。IPが0.0.0.0のような特殊な値でもチェックサムが0にならないようにする
    constexpr uint8_t kChecksumSalt = 0xA5;

    // IPの4バイトのXORに固定値を混ぜて、簡易チェックサムを1バイト作る(暗号的な強度は無い、打ち間違い検出用。1文字の打ち間違いは必ず見つかる)
    uint8_t CalcChecksum(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
    {
        return a ^ b ^ c ^ d ^ kChecksumSalt;
    }

    // 文字→5bit値(0〜31)の逆引き。小文字は大文字に直してから探す。文字セットに無い文字ならfalseを返す
    bool CharToValue(char ch, int& outValue)
    {
        const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        for (int i = 0; i < kCharsetSize; i++)
        {
            if (kCharset[i] == upper)
            {
                outValue = i;
                return true;
            }
        }
        return false;
    }
}

namespace ConnectCode
{
    std::string Encode(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
    {
        const uint8_t checksum = CalcChecksum(a, b, c, d);

        // IPの4バイト+チェックサム1バイトを、上位ビットから順に詰めた40bit整数にまとめる
        const uint64_t value = (static_cast<uint64_t>(a) << 32)
                              | (static_cast<uint64_t>(b) << 24)
                              | (static_cast<uint64_t>(c) << 16)
                              | (static_cast<uint64_t>(d) << 8)
                              | static_cast<uint64_t>(checksum);

        std::string code;
        code.reserve(8);
        for (int i = 0; i < 8; i++)
        {
            const int shift = 35 - i * 5;  // 上位5bitから順に取り出していく(40bit ÷ 5bit = ちょうど8文字)
            const int group = static_cast<int>((value >> shift) & 0x1F);
            code += kCharset[group];
        }
        return code;
    }

    bool TryDecode(const std::string& code, uint8_t& a, uint8_t& b, uint8_t& c, uint8_t& d)
    {
        if (code.size() != 8)
        {
            return false;  // 桁数が違う時点で、コードではなく普通のIP/ホスト名の入力だと判断する
        }

        uint64_t value = 0;
        for (char ch : code)
        {
            int v = 0;
            if (!CharToValue(ch, v))
            {
                return false;  // 文字セットに無い文字(ドットや記号等)が混ざっていたら普通の入力として扱う
            }
            value = (value << 5) | static_cast<uint64_t>(v);
        }

        const uint8_t decodedA = static_cast<uint8_t>((value >> 32) & 0xFF);
        const uint8_t decodedB = static_cast<uint8_t>((value >> 24) & 0xFF);
        const uint8_t decodedC = static_cast<uint8_t>((value >> 16) & 0xFF);
        const uint8_t decodedD = static_cast<uint8_t>((value >> 8) & 0xFF);
        const uint8_t decodedChecksum = static_cast<uint8_t>(value & 0xFF);

        if (decodedChecksum != CalcChecksum(decodedA, decodedB, decodedC, decodedD))
        {
            return false;  // 打ち間違い等で中身が壊れている。誤ったIPへ接続を試みるより無効として扱う方が安全
        }

        a = decodedA;
        b = decodedB;
        c = decodedC;
        d = decodedD;
        return true;
    }
}

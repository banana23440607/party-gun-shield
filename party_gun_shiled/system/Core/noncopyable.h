#pragma once

/**
 * @class NonCopyable
 * @brief コピーを禁止するためのクラス。
 *
 * これを継承したクラスは、コピーも代入もできなくなる(書くとコンパイルの時にエラーになる)。
 * コピーコンストラクタとコピー代入演算子を削除してある。
 */
class NonCopyable {
public:
    /**
     * @brief デフォルトコンストラクタ。
     */
    NonCopyable() = default;

    /**
     * @brief コピーコンストラクタを削除。
     * @details このクラスのオブジェクトはコピーできないので、コピーコンストラクタを削除している。
     */
    NonCopyable(const NonCopyable&) = delete;

    /**
     * @brief コピー代入演算子を削除。
     * @details このクラスのオブジェクトは代入できないので、コピー代入演算子を削除している。
     */
    NonCopyable& operator=(const NonCopyable&) = delete;
};

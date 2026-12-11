#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#ifdef _WIN32
#include <Windows.h>
#else
#include <unistd.h>
#endif

// この実行ファイルが置いてあるフォルダ。設定のファイル(watch_key.txt など)を、作業フォルダに関係なく
// exeの隣から読むために使う。パスに日本語が入っても読めるよう、Windowsでは文字を広い文字のまま扱う。
// Linuxでは /proc/self/exe から調べ、読めなければ作業フォルダを返す
inline std::filesystem::path ExeDirectory()
{
#ifdef _WIN32
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return std::filesystem::path(path).parent_path();
#else
    char path[4096]{};
    const ssize_t n = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (n <= 0) return std::filesystem::current_path();
    return std::filesystem::path(std::string(path, static_cast<size_t>(n))).parent_path();
#endif
}

// exeの隣のファイルの、最初の空でない行(前後の空白・改行を除く)を返す。ファイルが無い・空なら空の文字列
inline std::string ReadFirstLineNextToExe(const char* fileName)
{
    std::ifstream in(ExeDirectory() / fileName);
    std::string line;
    while (std::getline(in, line))
    {
        const size_t b = line.find_first_not_of(" \t\r\n");
        if (b == std::string::npos) continue;
        const size_t e = line.find_last_not_of(" \t\r\n");
        return line.substr(b, e - b + 1);
    }
    return "";
}

#pragma once
// ソケットの違いを吸収する(サーバーをAzureのLinuxでも動かすため)。
// WindowsはWinSock、Linuxはふつうのソケット(BSDソケット)。名前と型をWindows側にそろえて、残りのコードは同じまま使う
#ifdef _WIN32
#include <WinSock2.h>
#include <WS2tcpip.h>
using SockLen = int;  // アドレスの長さの型
inline void NetStartup() { WSADATA wsaData{}; WSAStartup(MAKEWORD(2, 2), &wsaData); }  // ソケットを使う前に1回(WinSock 2.2 を使う)
inline void NetCleanup() { WSACleanup(); }                                          // 使い終わったら1回
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
constexpr int SOCKET_ERROR = -1;
using SockLen = socklen_t;
inline int closesocket(SOCKET s) { return close(s); }  // Linuxのソケットはファイルと同じく close で閉じる
inline void NetStartup() {}  // Linuxでは準備も後片付けも要らない
inline void NetCleanup() {}
#endif

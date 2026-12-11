# 画面の無いサーバーを、Linux(Azure)でビルドするための設定。入口は main_headless.cpp。
# Windowsでは party_gun_shiled_server.vcxproj(管理画面つき)でビルドする。
#   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
cmake_minimum_required(VERSION 3.16)
project(party_gun_shiled_server_headless C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 同梱のENet(リポジトリ直下の ThirdParty/enet。ゲーム・負荷テストの道具と共通の1か所)。Linux用のunix.cを使う。ENet本家のCMakeと同じく、使える関数を知らせる
add_library(enet STATIC
    ../ThirdParty/enet/callbacks.c
    ../ThirdParty/enet/compress.c
    ../ThirdParty/enet/host.c
    ../ThirdParty/enet/list.c
    ../ThirdParty/enet/packet.c
    ../ThirdParty/enet/peer.c
    ../ThirdParty/enet/protocol.c
    ../ThirdParty/enet/unix.c)
target_include_directories(enet PUBLIC ../ThirdParty/enet/include)
target_compile_definitions(enet PRIVATE HAS_FCNTL=1 HAS_POLL=1 HAS_GETADDRINFO=1 HAS_GETNAMEINFO=1
    HAS_INET_PTON=1 HAS_INET_NTOP=1 HAS_MSGHDR_FLAGS=1 HAS_SOCKLEN_T=1)

# サーバー本体と、クライアントと共有するコード(マップのデータ・審判・接続コード・試合のルール・人数の差の補正)
add_executable(party_gun_shiled_server
    main_headless.cpp
    GameServer.cpp
    GameServerMeasure.cpp
    ../shared/ConnectCode.cpp
    ServerMonitor.cpp
    PlayerDb.cpp
    ../shared/Referee.cpp
    ../shared/MapData.cpp
    ../shared/MatchRules.cpp
    ../shared/TeamScaling.cpp)
target_link_libraries(party_gun_shiled_server PRIVATE enet pthread)

# 入室者と遊んだ中身をVMのMySQLへ書く(PlayerDb)。MySQLの部品(libmysqlclient-dev)が入っている時だけ使う。
# 無ければ PGS_HAVE_MYSQL を付けずに作り、記録の係は何もしない(サーバーはそのまま動く)
# まずpkg-configで探し、無ければヘッダとライブラリの場所を直接探す(VMにpkg-configが無くても使えるように)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(MYSQLCLIENT QUIET mysqlclient)
endif()
if(NOT MYSQLCLIENT_FOUND)
    find_path(MYSQL_INCLUDE_DIR mysql/mysql.h)
    find_library(MYSQL_LIBRARY NAMES mysqlclient)
    if(MYSQL_INCLUDE_DIR AND MYSQL_LIBRARY)
        set(MYSQLCLIENT_FOUND TRUE)
        set(MYSQLCLIENT_INCLUDE_DIRS ${MYSQL_INCLUDE_DIR})
        set(MYSQLCLIENT_LIBRARIES ${MYSQL_LIBRARY})
    endif()
endif()
if(MYSQLCLIENT_FOUND)
    target_compile_definitions(party_gun_shiled_server PRIVATE PGS_HAVE_MYSQL=1)
    target_include_directories(party_gun_shiled_server PRIVATE ${MYSQLCLIENT_INCLUDE_DIRS})
    target_link_libraries(party_gun_shiled_server PRIVATE ${MYSQLCLIENT_LIBRARIES})
    message(STATUS "MySQL client found: player records ON")
else()
    message(STATUS "MySQL client not found: player records OFF")
endif()

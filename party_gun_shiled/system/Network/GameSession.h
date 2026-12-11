#pragma once
#include <string>

// プレイヤーが選んだ陣営
enum class PlayerTeam
{
    Gun = 0,     // 銃の陣営
    Shield = 1,  // 盾の陣営
    Neutral = 2, // 観戦。自キャラは戦いに加わらず、試合を見るだけ
};

// シーンをまたいで持ち越したい情報(陣営・合言葉・名前・設定・起動オプションなど)を保持する。
// 全部 static で、インスタンスは作らない。タイトルとロビーが書き、main が起動時に起動オプション・設定のファイルから入れる。GameScene などが読む
class GameSession
{
public:
    static PlayerTeam GetMyTeam() { return s_myTeam; }  // 自分の陣営
    static void SetMyTeam(PlayerTeam team) { s_myTeam = team; }

    // タイトル画面で入力したサーバーのアドレス(IP・ホスト名・host:port・接続コード)。空文字なら「LAN内をブロードキャストで自動探索する」という意味になる
    static const std::string& GetServerIP() { return s_serverIP; }
    static void SetServerIP(const std::string& ip) { s_serverIP = ip; }

    // タイトル画面で入力した合言葉。(部屋が1つのサーバーでは)起動時の合言葉と合わないと入れない。--rooms 2 以上のサーバーなら、部屋の数が上限に届くまでは、知らない合言葉でもその合言葉の部屋が作られる
    static const std::string& GetRoomCode() { return s_roomCode; }
    static void SetRoomCode(const std::string& code) { s_roomCode = code; }

    // ロビーのオプションで設定できるニックネーム。相手プレイヤーに表示する名前として使う。
    // 未設定(空文字)の場合、初回アクセス時にWindowsのアカウントの表示名(取れなければログインID)を初期値として自動で入れておく(15バイトまで)
    // (毎回手入力しなくても、それらしい名前が最初から入っている状態にするため)
    static const std::string& GetNickname();
    static void SetNickname(const std::string& nickname) { s_nickname = nickname; }

    // このPCのこのWindowsユーザーの番号(入室者の記録用)。初回だけランダムな番号(UUID)を作って
    // %LOCALAPPDATA%\PartyGunShield\player_id.txt に保存し、以後は同じ番号を返す(名前を変えても、同じ人だと分かるように)
    static const std::string& GetPlayerUuid();
    // ゲームのバージョン(GameSession.cpp をビルドした日時。古い配布物で入ってきた人を見分ける)
    static const char* GetGameVersion();

    // タイトルのモデル選択で選んだキャラクターモデルID("カテゴリ/名前" 形式、例 "Flying/Dragon_Evolved")。
    // 未設定(空文字)の場合は、現在の陣営に応じた既定モデルを返す(値返し。既定値は保存せず、
    // 陣営を切り替えたら既定モデルもそれに追従する)
    static std::string GetModelId();
    static void SetModelId(const std::string& modelId) { s_modelId = modelId; }

    // --- Xboxのパッド ---
    // 右スティックで視点を回す速さの倍率(1.0が標準)。マウス感度とは別に、ロビーのオプションで選ぶ
    static float GetPadLookSpeed() { return s_padLookSpeed; }
    static void  SetPadLookSpeed(float speed) { s_padLookSpeed = speed; }
    // マウスで視点を回す速さの倍率(1.0が標準)。タイトルとロビーのオプションで選ぶ。
    // 標準の速さ(F1の調整値 camera.sensitivity)に、この倍率を掛ける
    static float GetMouseLookSpeed() { return s_mouseLookSpeed; }
    static void  SetMouseLookSpeed(float speed) { s_mouseLookSpeed = speed; }

    // 遊ぶ人の設定(マウスとパッドの視点の速さ。0.25〜3倍に収める)を、%LOCALAPPDATA%\PartyGunShield\settings.txt に保存する・読む。
    // 配布物を入れ替えても残るよう、PCの番号(player_id.txt)と同じ場所に置く。読むのは起動した時に1回(main)
    static void LoadPlayerSettings();
    static void SavePlayerSettings();
    // 振動を使うか、と強さ(0〜1)。ブロック・パリィ・被弾などでパッドを震わせる時に掛ける
    static bool  IsVibrationEnabled() { return s_vibrationEnabled; }
    static void  SetVibrationEnabled(bool enabled) { s_vibrationEnabled = enabled; }
    static float GetVibrationStrength() { return s_vibrationStrength; }
    static void  SetVibrationStrength(float strength) { s_vibrationStrength = strength; }
    // 実際に振動へ掛ける倍率(使わない設定なら0)
    static float VibrationScale() { return s_vibrationEnabled ? s_vibrationStrength : 0.0f; }

    // 初めての人向けのヒント(試合中に画面の下へ一言出す)を出すか。ロビーの設定で切り替える
    static bool  IsHintsEnabled() { return s_hintsEnabled; }
    static void  SetHintsEnabled(bool enabled) { s_hintsEnabled = enabled; }

    // --- デモ用bot ---
    // 審査会などでPC1台に複数ウィンドウを並べて見せる時、キーボード・マウスはアクティブなウィンドウにしか届かないため、
    // 操作していないウィンドウのキャラをbotに動かしてもらう。ランチャーで「botを使う」を選ぶと起動オプションが付き、
    // 入室(ニックネーム・陣営・接続)まで自動で進む
    enum class DemoBotMode
    {
        Off,           // 使わない
        WhenInactive,  // ウィンドウがアクティブでない間だけbotが動かす(クリックすると人の操作に戻る)
        Always,        // 常にbotが動かす
    };
    static DemoBotMode GetDemoBotMode() { return s_demoBotMode; }
    static void SetDemoBotMode(DemoBotMode mode) { s_demoBotMode = mode; }

    // 起動オプション(ランチャーが付ける)を読む。main()の最初に1回だけ呼ぶ。知らないオプションは飛ばす。
    //   --demo-bot      : デモ用botを使う(既定を「アクティブでない間だけbot」にし、入室まで自動で進める)
    //   --demo-index N  : ランチャーでの起動順(1から)。ニックネーム「デモN」・陣営(奇数=銃の陣営、偶数=盾の陣営)・モデルと、ホストを決める順番(1番がホスト)に使う
    //   --demo-spectate : デモ起動で、陣営を観戦にして入室する(観戦の人を交えた確かめ用)
    //   --room CODE     : 合言葉(ランチャーがサーバーにも同じものを渡している)
    //   --demo-autostart N : N人そろって全員が準備OKになったら、ホストが自動で試合を始める(決着してロビーに戻った後も繰り返す)。
    //                     --demo-bot と一緒に付けると、前面の窓でも常に bot が動かす
    //   --net-trace FILE : 試合中に自分の画面に見えている物をCSVへ書く(NetTrace。計測用)
    static void ParseLaunchArgs();
    static bool IsDemoLaunch() { return s_demoLaunch; }
    static int  GetDemoIndex() { return s_demoIndex; }
    // --demo-spectate: デモ起動で、陣営を観戦にして入室する(観戦の人を交えた試合を確かめる時)
    static bool IsDemoSpectate() { return s_demoSpectate; }
    static int  GetDemoAutoStartPlayers() { return s_demoAutoStartPlayers; }  // 0なら自動で始めない
    // --demo-title 秒: デモ起動でも、タイトル画面をこの秒数だけ見せてから入室する(ランチャーの「タイトル画面から始める」。0ならすぐ入室)
    static float GetDemoTitleSeconds() { return s_demoTitleSeconds; }
    // --no-compress: 通信を圧縮しない(圧縮の効き目を比べて測る時。サーバーも --no-compress で合わせる)
    static bool IsNetCompress() { return s_netCompress; }
    // 裏にあるBotの窓でも毎フレーム描くか(「--draw-every-frame」。計測で窓の絵を撮る時に使う)
    static bool IsDrawEveryFrame() { return s_drawEveryFrame; }
    // 「--open-rooms」: タイトルの接続の画面で「部屋をさがす」を開いた状態から始める(--server があればそのサーバーをさがす。動作の確認用)
    static bool IsOpenRoomsOnStart() { return s_openRooms; }
    static const std::string& GetLaunchRoomCode() { return s_launchRoomCode; }  // --room CODE: デモ起動で使う合言葉(空なら TEST)
    // --server ADDR: デモ起動でつなぐサーバー(省略すると同じPCのサーバー。Azureのサーバーで試す時に使う)
    static const std::string& GetLaunchServer() { return s_launchServer; }

private:
    static DemoBotMode s_demoBotMode;  // デモ用botの使い方
    static bool s_openRooms;  // 「部屋をさがす」を開いた状態から始めるか
    static bool s_demoLaunch;         // ランチャーのデモ起動か(--demo-bot)
    static int  s_demoIndex;          // ランチャーでの起動順(--demo-index。0なら指定なし)
    static bool s_demoSpectate;       // デモ起動で、観戦として入室するか(--demo-spectate)
    static int  s_demoAutoStartPlayers;  // 自動で試合を始める人数(0なら始めない)
    static float s_demoTitleSeconds;  // タイトル画面を見せる秒(0ならすぐ入室)
    static bool s_netCompress;        // 通信を圧縮するか
    static bool s_drawEveryFrame;     // 裏にあるBotの窓でも毎フレーム描くか
    static std::string s_launchRoomCode;  // --room の合言葉
    static std::string s_launchServer;    // --server のアドレス
    static PlayerTeam s_myTeam;           // 自分の陣営
    static float s_padLookSpeed;          // パッドの視点の速さの倍率
    static float s_mouseLookSpeed;        // マウスの視点の速さの倍率
    static bool  s_vibrationEnabled;      // 振動を使うか
    static bool  s_hintsEnabled;          // 初めての人向けのヒントを出すか
    static float s_vibrationStrength;     // 振動の強さ(0〜1)
    static std::string s_serverIP;        // つなぐサーバー(空ならLANを探す)
    static std::string s_roomCode;        // 合言葉
    static std::string s_nickname;        // 名前(空なら、初めて読む時にWindowsの名前で埋める)
    static std::string s_modelId;         // 選んだモデル(空なら陣営の既定のモデル)
};

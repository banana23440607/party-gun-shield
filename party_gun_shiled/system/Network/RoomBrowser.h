#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// 「部屋をさがす」の問い合わせの係。TitleScene が1つ持つ。タイトルから、サーバーへ一瞬だけつないで公開の部屋の一覧を聞く(または公開の部屋を作ってもらう)。
// ゲームの通信(NetworkClient)とは別の、使い捨てのENetの接続を、別のスレッドで張る(つなぐ・待つ間にタイトルの画面を止めない)。
// 合言葉はまだ持っていないので、サーバーは合言葉を確かめずに答える(公開の部屋だけ答え、友達だけの部屋は出さない)
class RoomBrowser
{
public:
    // 一覧の1部屋分(サーバーの RoomListEntry を読みやすく直した物)
    struct Room
    {
        std::string code;     // 合言葉(公開の部屋なので、これで入れる)
        int  players = 0;     // 入っている人数
        bool inMatch = false; // 試合中か
    };
    enum class State { Idle, Busy, Done, Failed };  // 何もしていない / 問い合わせ中 / 答えが来た / うまくいかなかった(準備できない・つながらない・答えが来ない)

    ~RoomBrowser();  // 問い合わせの途中なら、終わるのを待つ(長くても約4.3秒)
    // サーバーへ問い合わせる(前の問い合わせが終わっていなければ何もしない)。createPublic=trueなら公開の部屋を作ってもらう。
    // 答えは別のスレッドで待つので、すぐ戻る。結果は GetState が Done/Failed になってから Get… で読む
    void Request(const std::string& host, int port, bool createPublic);
    State GetState() const { return m_state.load(); }  // 今の様子(毎フレーム見てよい)
    std::vector<Room> GetRooms();       // 最後に届いた一覧(公開の部屋)
    std::string TakeCreatedCode();      // 作ってもらった部屋の合言葉(1回取り出したら空になる)
    std::string GetError();             // 失敗した理由(画面に出す)

private:
    void Run(std::string host, int port, bool createPublic);  // 別のスレッドの中身
    std::thread m_thread;               // 問い合わせのスレッド
    std::atomic<State> m_state{ State::Idle };  // 今の様子(別のスレッドが書き、画面の側が読む)
    std::mutex m_mutex;                 // 下の3つを守る
    std::vector<Room> m_rooms;          // 最後に届いた一覧
    std::string m_created;              // 作ってもらった部屋の合言葉(まだ取り出していない物)
    std::string m_error;                // 失敗した理由
};

#pragma once
#include "../Core/commontypes.h"

// 音。Windowsに最初から入っているXAudio2で鳴らす(追加のインストールは要らない)。
// - 音のファイルは Assets/Sound/SE/名前.wav か .mp3、Assets/Sound/BGM/名前.mp3 か .wav。ファイルを差し替えるだけで音が変わる
// - mp3はWindowsのMedia Foundationで、起動時(BGMは鳴らす時)に読み込んでから鳴らす
// - ファイルが無い音は鳴らさないだけで、ゲームは止まらない(音の出る機器が無いPCでも同じ)

// 効果音の種類(ファイル名は SoundManager.cpp の表)
enum class Se : int
{
    UiHover,         // メニューのボタンにカーソルが乗った
    UiClick,         // メニューのボタンを押した
    Fire,            // 普通の弾を撃った
    FireCharged,     // 溜め撃ち
    FireArc,         // 曲射
    ChargeLoop,      // 溜めている間(繰り返し鳴らし、溜まるほど高くする)
    ChargeReady,     // 溜めきった
    Reload,          // リロードを始めた
    ReloadDone,      // リロードが終わった
    WeaponSwitch,    // 武器を持ち替えた
    ShotModeToggle,  // 曲射 ⇔ 直線を切り替えた
    GuardUp,         // 盾を構えた
    Block,           // 盾で弾を受けた
    Parry,           // パリィが決まった
    ShieldBreak,     // 盾が壊れた(壊した)
    TackleStart,     // 突進を出した
    TackleHit,       // 突進が当たった(当てられた)
    HitConfirm,      // 自分の弾が当たった
    BlockConfirm,    // 自分の弾が盾で受けられた
    Hurt,            // 自分が被弾した
    Down,            // 自分が落ちた
    Kill,            // 敵を撃破した
    Dash,            // ダッシュを始めた
    Impact,          // 弾が壁や他の人に当たった(遠くの音)
    Countdown,       // 試合の残り5秒の秒読み
    Go,              // 試合開始
    CaptureTick,     // 拠点の制圧が10%進んだ
    Win,             // 勝った
    Lose,            // 負けた
    TackleReady,     // 突進がまた使えるようになった
    Blast,           // ぽよんと爆発した(曲射の着地・爆弾積み木・ばね床の着地)
    Spring,          // ばね床で跳ねた
    Fuse,            // 爆弾積み木に火が付いた
    Pickup,          // アイテムを拾った
    Count
};

// BGMの種類
enum class Bgm : int
{
    None = -1,
    Title = 0,  // タイトル
    Lobby,      // ロビー・練習(ファイルが無ければタイトルの曲を使う)
    Match,      // 試合中
    Count
};

class SoundManager
{
public:
    // 起動時に1回呼ぶ(音の装置の準備と効果音の読み込みを、別のスレッドで始める)。終了時にDisposeを呼ぶ
    static void Init();
    static void Dispose();

    // 毎フレーム呼ぶ。鳴り終わった音の片付けと、BGMの切り替え(フェード)を進める。deltaSeconds は前のフレームからの秒
    static void Update(float deltaSeconds);

    // 効果音を鳴らす。volumeは0〜1、pitchは1が元の高さ
    static void Play(Se se, float volume = 1.0f, float pitch = 1.0f);
    // 3D空間の位置から鳴らす(聞く人=カメラから見た左右で鳴り分け、遠いほど小さくする)
    static void PlayAt(Se se, const Vector3& position, float volume = 1.0f);
    // 聞く人の位置と右向き(カメラ)。毎フレーム更新する
    static void SetListener(const Vector3& position, const Vector3& right);

    // 繰り返し鳴らす音(溜めている間など)。同じ音は1つだけ
    static void StartLoop(Se se, float volume = 1.0f);
    static void StopLoop(Se se);                   // 止める(プツッと鳴らないよう、音量を0にしてから数フレーム後に片付ける)
    static void SetLoopPitch(Se se, float pitch);  // 高さを変える(1が元の高さ)
    static bool IsLooping(Se se);                  // 今繰り返し鳴らしているか

    // BGMを切り替える(前の曲は小さくしながら止め、新しい曲は大きくしながら始める)。
    // 同じ曲なら何もしない(restart=trueなら頭から鳴らし直す。調整パネルの「再生」で使う)
    static void PlayBgm(Bgm bgm, bool restart = false);
    static void StopBgm();  // BGMを小さくしながら止める


    // 設定画面の音量のスライダー(タイトルのオプションとロビーの設定の両方で使う)
    static void DrawVolumeSliders();

    // メニューのボタンの音(カーソルが乗った・押した)。ImGuiのフレームを描き終えた後に呼ぶ
    static void UpdateUiSounds();

private:
    static void ApplyVolumes();  // 全体・BGM・効果音の音量を、音の装置に入れる
    // F1の「音」タブ: 曲ごとの音量・繰り返しのON/OFF・試し聞き、効果音ごとの音量・試し聞き
    static void DrawDebugPanel();
    // DrawDebugPanel の部品(見出しごと)
    static void DrawBgmTable();         // BGM の表(場面・ファイル・音量・繰り返し・試し聞き)
    static void DrawBgmPosition();      // 今流れている曲の位置
    static void DrawSeTable();          // 効果音の表
    static void DrawSoundSaveButton();  // 保存のボタン

    static float s_masterVolume;  // 全体の音量(0〜1)
    static float s_bgmVolume;     // BGMの音量(0〜1)
    static float s_seVolume;      // 効果音の音量(0〜1)
};

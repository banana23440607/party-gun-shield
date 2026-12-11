#pragma once

// キーボード・マウス・パッドがつながっているかを見て、遊べる機器が無い時に画面へ知らせる。
// - キーボードとマウスの両方があるか、パッドがあれば遊べる。どちらも無い間は「デバイスが接続されていません」を出し続ける
// - 使っていたパッドが外れた時は、キーボードとマウスがあっても、数秒だけ同じ知らせを出す
// 機器の数を数えるのは1秒に1回だけ(Windows に毎フレーム聞くと重いため)
namespace InputDeviceStatus
{
    void SetDirectInputFailed();  // キーボード・マウスの読み取りの準備に失敗した(CDirectInput::Init が false)
    void Update(unsigned long nowMs);  // 毎フレーム呼ぶ(CInputManager::Update から。パッドを読んだ後)
    void Draw();                       // 知らせを描く(ImGui のフレームの中で呼ぶ。HUD として DebugUI に載せる)
}

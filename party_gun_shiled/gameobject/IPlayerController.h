#pragma once
#include "PlayerIntent.h"

// Playerを動かす「入力の出どころ」を抽象化するインターフェース
// 人の操作(HumanController)とBotの操作(DemoBotController)を同じ形でPlayerに差し込めるようにする
class IPlayerController
{
public:
    virtual ~IPlayerController() = default;

    // コントローラー自身の中の様子(Botの行動のタイマーなど)を進める。Player::update が毎フレーム、GetIntent より前に呼ぶ
    virtual void Update(uint64_t /*delta*/) {}

    // このフレームの入力をまとめて返す
    virtual PlayerIntent GetIntent() const = 0;

    // Botの操作か(Player::TurnBody が、止まっている時の体の向きを人とBotで変えるのに使う)
    virtual bool IsBotControlled() const { return false; }
};

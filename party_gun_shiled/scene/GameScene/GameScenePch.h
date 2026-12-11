#pragma once
// GameScene のプリコンパイル済みヘッダー。
//
// GameScene*.cpp(約20個)はどれも、ここにある重いヘッダー(Windows・DirectX・ImGui・GameScene.h …)を読む。
// 1つの .cpp をコンパイルする時間のほとんどは、このヘッダーを読む時間になる(コードを作る時間は0.2〜0.3秒)。
// プリコンパイル済みヘッダーにすると、ここに書いた物を1回だけ読んで結果を保存し(GameScenePch.cpp)、
// ほかの .cpp はその保存した結果を使い回す。
//
// 決まり:
//   - GameScene*.cpp は、一番最初に #include "GameScenePch.h" を書く(これより前に書いた物は無視される)
//   - ここには「ほとんどのファイルが使う物」だけを置く。ここを直すと GameScene*.cpp が全部コンパイルし直しになる
//   - 1〜2個のファイルしか使わない物は、そのファイルの方で #include する(何に使うかコメントを付ける)
//   - 設定は party_gun_shiled.vcxproj の GameScene*.cpp ごとの PrecompiledHeader(Use / Create)

// ---- 標準ライブラリ ----
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cfloat>
#include <chrono>
#include <memory>
#include <algorithm>
#include <fstream>

// ---- このシーン(WinSock2.h を他のWindows系ヘッダーより先に読むため、GameScene.h を最初に) ----
#include "GameScene.h"           // クラスの宣言(通信・プレイヤー・カメラ・メッシュ・当たり判定・マップも中で読む)
#include "GameSceneHelpers.h"    // このシーンだけで使う小さな道具

// ---- ほとんどのファイルが使う物 ----
#include "../../Application.h"                          // 窓の大きさ(Application::GetWidth など)
#include "../../system/Core/transform.h"                 // 位置・回転・大きさ(SRT)
#include "../../system/Rendering/renderer.h"             // 描画の設定(Renderer::)
#include "../../system/Audio/SoundManager.h"             // 効果音(SoundManager:: / Se::)
#include "../../system/Input/Inputmanager.h"             // キーボード・パッド
#include "../../system/Network/GameSession.h"            // ニックネーム・選んだモデル・起動の設定
#include "../../../shared/BalanceConfig.h"               // 調整値
#include "../../system/GameSystems/ModelCatalog.h"       // キャラのモデルの大きさ・読み込み
#include "../../system/UI/DebugUI.h"                     // ImGui と HUD の登録
#include "../../system/UI/PopUI.h"                       // ポップなUIの色と部品
#include "../../system/UI/HudLayout.h"                   // HUD の位置と大きさ
#include "../../system/Core/Random.h"                     // ゲームの乱数(Random::Float01 など)

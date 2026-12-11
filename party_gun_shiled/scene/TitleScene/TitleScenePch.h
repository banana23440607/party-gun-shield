#pragma once
// TitleScene のプリコンパイル済みヘッダー(GameScenePch.h と同じ考え方)。タイトル画面の部品が共通で読むヘッダーを
// 1回だけコンパイルしておいて使い回す(.pch を作るのは TitleScenePch.cpp)。
// TitleScene*.cpp は一番最初に #include "TitleScenePch.h" を書く。ここを直すと TitleScene*.cpp が全部コンパイルし直しになる
#include "TitleScene.h"         // クラスの宣言
#include "TitleSceneHelpers.h"  // このシーンだけで使う決まった値と小さな道具
#include <cstdio>
#include "../../system/UI/PopUI.h"  // ポップなUIの色と部品
#include <cstdlib>
#include <cmath>
#include <cfloat>
#include <algorithm>
#include <string>
#include <fstream>
#include <chrono>
#include "../../system/Core/Random.h"  // ゲームの乱数(背景の模擬戦の動き・出し物・カメラのカットを選ぶ)
#include "../../system/UI/TuningStore.h"
#include "../../system/SceneCore/SceneClassFactory.h"
#include "../../system/SceneCore/scenemanager.h"
#include "../../system/Input/Inputmanager.h"
#include "../../system/Input/CDirectInput.h"
#include "../../system/Rendering/renderer.h"
#include "../../system/Rendering/CShader.h"
#include "../../system/GameSystems/meshmanager.h"
#include "../../system/Animation/CAnimationMeshBlender.h"
#include "../../system/UI/DebugUI.h"
#include "../../system/UI/HowToPlay.h"
#include "../../system/Audio/SoundManager.h"
#include "../../system/Network/GameSession.h"
#include "../../system/Animation/AnimClipFinder.h"
#include "../../system/GameSystems/ModelCatalog.h"
#include "../../system/GameSystems/HeldItemView.h"  // 手に持たせる銃と盾
#include <unordered_map>
#include "../../system/GameSystems/MapLayout.h"
#include "../../../shared/BalanceConfig.h"           // 吹っ飛ばしの式・弾・パリィの値(背景の模擬戦も本編と同じ値を使う)
#include "../../system/GameSystems/BulletLook.h"     // 弾の見た目(飴玉。本編と同じ)
#include "../../Application.h"
#include "../../system/imgui/imgui.h"

#pragma once

#include	<Windows.h>
#include	<directxmath.h>
#include	<d3d11.h>
#include	<wrl/client.h>
#include	"renderer.h"
#include	"NonCopyable.h"

// スキンメッシュのボーンの行列(ボーンコンビネーション行列)を、GPUの定数バッファ(b5)へ送るための入れ物。
// 中身(ConstantBufferMemory)はCAnimationMeshのUpdateが書き、Update()で定数バッファへ写し、SetGPU()で頂点シェーダーへ渡す
struct BoneCombMatrix : NonCopyable 
{
	CBBoneCombMatrix	 ConstantBufferMemory{};					// ボーンごとの行列(GPUへ送る形。転置してある)
	Microsoft::WRL::ComPtr<ID3D11Buffer> ConstantBuffer{};			// 定数バッファ

	BoneCombMatrix() {}
	~BoneCombMatrix() 
	{
	}

	// 定数バッファを作り、今の中身を書き込む。作れなければメッセージを出してfalse
	bool Create();

	// ConstantBufferMemoryの中身を定数バッファへ写す(描く前に呼ぶ)
	void Update();

	// 定数バッファを頂点シェーダーのb5へセットする
	void SetGPU();
};
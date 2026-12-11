#pragma once

#include	<vector>
#include	<cstdio>
#include	<wrl/client.h>
#include	"dx11helper.h"
#include	"NonCopyable.h"

#include	"renderer.h"

using Microsoft::WRL::ComPtr;

// インデックスバッファ(32ビットの番号の並び)。作った後は書き換えない
class CIndexBuffer : NonCopyable {

	ComPtr<ID3D11Buffer> m_IndexBuffer;

public:
	void Create(const std::vector<unsigned int>& indices) {

		// デバイス取得
		ID3D11Device* device = nullptr;

		device = Renderer::GetDevice();

		assert(device);

		// インデックスバッファ作成
		bool sts = CreateIndexBuffer(
			device,										// デバイス
			(unsigned int)(indices.size()),				// インデックス数
			(void*)indices.data(),						// インデックスデータ先頭アドレス
			&m_IndexBuffer);							// インデックスバッファ

		if (!sts) printf("[CIndexBuffer] インデックスバッファを作れませんでした(%u 個)\n", static_cast<unsigned int>(indices.size()));
	}

	// 描く時に使うインデックスバッファとしてセットする
	void SetGPU() {
		// デバイスコンテキスト取得
		ID3D11DeviceContext* devicecontext = nullptr;
		devicecontext = Renderer::GetDeviceContext();

		// インデックスバッファをセット
		devicecontext->IASetIndexBuffer(m_IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);

	}
};

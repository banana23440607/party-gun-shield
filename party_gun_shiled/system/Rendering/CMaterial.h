#pragma once
#include	<Windows.h>
#include	<d3d11.h>
#include	<wrl/client.h>
#include	"dx11helper.h"
#include	"renderer.h"
#include	"NonCopyable.h"


// マテリアル1つ(色・光り方・テクスチャを使うか)と、それをシェーダーのb3へ送る定数バッファ
class CMaterial : NonCopyable {

	struct ConstantBufferMaterial {
		MATERIAL	Material;
	};

	MATERIAL	m_Material{};
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_pConstantBufferMaterial;

public:
	CMaterial() {}
	CMaterial(MATERIAL mtrl) {
		Create(mtrl);
	}

	// 定数バッファを作り、mtrlの値を入れてb3へセットする。作れなければメッセージを出してfalse
	bool Create(MATERIAL mtrl) {

		ID3D11Device* dev;
		dev = Renderer::GetDevice();

		// 定数バッファ作成
		bool sts = CreateConstantBuffer(
			dev,								// デバイス
			sizeof(ConstantBufferMaterial),		// サイズ
			m_pConstantBufferMaterial.GetAddressOf());		// 作った定数バッファ
		if (!sts) {
			MessageBox(NULL, L"CreateBuffer(constant buffer Material) error", L"Error", MB_OK);
			return false;
		}

		m_Material.Ambient = mtrl.Ambient;
		m_Material.Diffuse = mtrl.Diffuse;
		m_Material.Specular = mtrl.Specular;
		m_Material.Emission = mtrl.Emission;
		m_Material.Shiness = mtrl.Shiness;
		m_Material.TextureEnable = mtrl.TextureEnable;

		Update();

		return true;
	}

	// 今の値(m_Material)を定数バッファへ写し、b3へセットする
	void Update() {
		ConstantBufferMaterial		cb{};

		cb.Material = m_Material;

		ID3D11DeviceContext* devcontext;
		devcontext = Renderer::GetDeviceContext();

		devcontext->UpdateSubresource(
			m_pConstantBufferMaterial.Get(),
			0,
			nullptr,
			&cb,
			0, 0);

		// 定数バッファをb3レジスタへセット（頂点シェーダー用）
		devcontext->VSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

		// 定数バッファをb3レジスタへセット(ピクセルシェーダー用)
		devcontext->PSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

	}

	// このマテリアルの定数バッファをb3へセットする(中身は書き換えない)
	void SetGPU() {

		ID3D11DeviceContext* devcontext;
		devcontext = Renderer::GetDeviceContext();

		// 定数バッファをb3レジスタへセット（頂点シェーダー用）
		devcontext->VSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

		// 定数バッファをb3レジスタへセット(ピクセルシェーダー用)
		devcontext->PSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());
	}

	// mtrlの値を定数バッファへ写し、b3へセットする(m_Materialは変えない)
	void SetMaterial(const MATERIAL& mtrl) {
		ConstantBufferMaterial		cb{};

		cb.Material = mtrl;

		ID3D11DeviceContext* devcontext;
		devcontext = Renderer::GetDeviceContext();

		devcontext->UpdateSubresource(
			m_pConstantBufferMaterial.Get(),
			0,
			nullptr,
			&cb,
			0, 0);

		// 定数バッファをb3レジスタへセット（頂点シェーダー用）
		devcontext->VSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

		// 定数バッファをb3レジスタへセット(ピクセルシェーダー用)
		devcontext->PSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

	}

	// 色だけ変える(GPUへ送るのは、次にUpdate()を呼んだ時)
	void SetDiffuse(DirectX::XMFLOAT4 diffuse) {
		m_Material.Diffuse = diffuse;
	}





	// テクスチャを使うマテリアルか
	bool isDiffuseTextureEnable() {
		return m_Material.TextureEnable == TRUE;
	}
};

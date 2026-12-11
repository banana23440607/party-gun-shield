#pragma once
#include	<wrl/client.h>
#include	<string>

#include	<d3d11.h>
#include	"NonCopyable.h"

using Microsoft::WRL::ComPtr;

// シェーダー1組(頂点・ピクセル・あればジオメトリ)と、頂点の並び(入力レイアウト)
class CShader : NonCopyable{
public:
	// ファイルからシェーダーを作る(gsが空ならジオメトリシェーダーは使わない)。失敗したらメッセージを出して止める
	void Create(std::string vs, std::string ps, std::string gs = "");
	void SetGPU();	// このシェーダーで描くようにセットする
private:
	ComPtr<ID3D11VertexShader> m_pVertexShader;		// 頂点シェーダー
	ComPtr<ID3D11PixelShader>  m_pPixelShader;		// ピクセルシェーダー
	ComPtr<ID3D11InputLayout>  m_pVertexLayout;		// 頂点レイアウト
	ComPtr<ID3D11GeometryShader> m_pGeometryShader;	// ジオメトリシェーダー
};


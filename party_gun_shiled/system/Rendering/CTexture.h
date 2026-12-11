#pragma once

#include	<d3d11.h>
#include	<string>
#include	<wrl/client.h>							// ComPtrの定義を含むヘッダファイル
#include	<filesystem>
#include	"NonCopyable.h"

using Microsoft::WRL::ComPtr;

// テクスチャを扱うクラス
class CTexture : NonCopyable
{
	std::string m_texname{};						// ファイル名
	ComPtr<ID3D11ShaderResourceView> m_srv{};		// シェーダーリソースビュー

	int m_width{};									// 幅
	int m_height{};									// 高さ
	int m_bpp{};									// BPP
public:
	// 画像のファイルを読んでテクスチャを作る。読めなければfalse
	bool Load(const std::string& filename);

	bool Load(const std::u8string& filename);	// パスはUTF-8
	bool LoadFromFemory(const unsigned char* data, int len);  // 画像ファイルの中身(モデルに埋め込まれたテクスチャ等)から作る

	void SetGPU();	// ピクセルシェーダーのt0へセットする

	// 画像の大きさ(ピクセル)
	int GetWidth() { return m_width; }
	int GetHeight() { return m_height; }

	// ImGui描画(ImTextureID = ID3D11ShaderResourceView*)用に、生のSRVポインタを返す。
	// SetGPU()は3Dの描画のためにシェーダーへセットする物で、ImGuiには使えない。
	// ImGuiのAddImage()などへ直接渡す時はこちらを使う(HUDで使う)
	ID3D11ShaderResourceView* GetSRV() const { return m_srv.Get(); }

};
#include	<iostream>
#include	<fstream>
#include	<vector>
#include	"CTexture.h"
#include	"stb_image.h"
#include	"renderer.h"

// ファイルを読み込んで、中身からテクスチャを作る(パスはUTF-8)
bool CTexture::Load(const std::u8string& filename)
{
	std::filesystem::path filepath = filename;
	m_texname = filepath.string();

	std::ifstream ifs(filepath, std::ios::binary | std::ios::ate);
	if (!ifs) {
		std::cerr << "Failed to open file: " << filepath << std::endl;
		return false;
	}
	const std::streamsize size = ifs.tellg();
	ifs.seekg(0, std::ios::beg);
	std::vector<unsigned char> buffer(static_cast<size_t>(size));
	if (!ifs.read(reinterpret_cast<char*>(buffer.data()), size)) {
		std::cerr << "Failed to read file: " << filepath << std::endl;
		return false;
	}
	if (!LoadFromFemory(buffer.data(), static_cast<int>(buffer.size()))) {
		std::cerr << "Failed to decode image: " << filepath << std::endl;
		return false;
	}
	return true;
}

bool CTexture::Load(const std::string& filename)
{
	return Load(std::u8string(filename.begin(), filename.end()));
}

// 画像ファイルの中身(PNG等)をRGBAに展開して、テクスチャとシェーダーリソースビューを作る
bool CTexture::LoadFromFemory(const unsigned char* data, int len)
{
	unsigned char* pixels = stbi_load_from_memory(data, len, &m_width, &m_height, &m_bpp, STBI_rgb_alpha);
	if (!pixels) {
		return false;
	}

	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = m_width;
	desc.Height = m_height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

	D3D11_SUBRESOURCE_DATA subResource{};
	subResource.pSysMem = pixels;
	subResource.SysMemPitch = m_width * 4;  // RGBAで1画素4バイト

	ComPtr<ID3D11Texture2D> texture;
	HRESULT hr = Renderer::GetDevice()->CreateTexture2D(&desc, &subResource, texture.GetAddressOf());
	if (SUCCEEDED(hr)) {
		hr = Renderer::GetDevice()->CreateShaderResourceView(texture.Get(), nullptr, m_srv.GetAddressOf());
	}
	stbi_image_free(pixels);
	return SUCCEEDED(hr);
}

// テクスチャをGPUにセット
void CTexture::SetGPU()
{
	ID3D11DeviceContext* devicecontext = Renderer::GetDeviceContext();
	devicecontext->PSSetShaderResources(0, 1, m_srv.GetAddressOf());
}

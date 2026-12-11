#include    "CommonTypes.h"
#include	"utility.h"
#include	<filesystem>
#include	<string>
#include	<Windows.h>
#include	<assimp/scene.h>

namespace utility {
	Matrix4x4 aiMtxToDxMtx(aiMatrix4x4 asimpmtx) 
	{
		Matrix4x4 dxmtx;

		dxmtx._11 = asimpmtx.a1; dxmtx._12 = asimpmtx.b1; dxmtx._13 = asimpmtx.c1; dxmtx._14 = asimpmtx.d1;
		dxmtx._21 = asimpmtx.a2; dxmtx._22 = asimpmtx.b2; dxmtx._23 = asimpmtx.c2; dxmtx._24 = asimpmtx.d2;
		dxmtx._31 = asimpmtx.a3; dxmtx._32 = asimpmtx.b3; dxmtx._33 = asimpmtx.c3; dxmtx._34 = asimpmtx.d3;
		dxmtx._41 = asimpmtx.a4; dxmtx._42 = asimpmtx.b4; dxmtx._43 = asimpmtx.c4; dxmtx._44 = asimpmtx.d4;
		return dxmtx;
	}

	// Windows: UTF-16(wstring) -> UTF-8(string)
	std::string WideToUtf8(const std::wstring& ws)
	{
		if (ws.empty()) return {};
		const int sizeNeeded = ::WideCharToMultiByte(
			CP_UTF8, 0,
			ws.data(), (int)ws.size(),
			nullptr, 0,
			nullptr, nullptr);

		std::string result(sizeNeeded, '\0');
		::WideCharToMultiByte(
			CP_UTF8, 0,
			ws.data(), (int)ws.size(),
			result.data(), sizeNeeded,
			nullptr, nullptr);
		return result;
	}

	std::string PathToUtf8String(const std::filesystem::path& p)
	{
		// Windows ではいったん UTF-16(wstring)で受け取ってから直すのが一番確実(日本語のフォルダ名でも化けない)
		return WideToUtf8(p.wstring());
	}
}

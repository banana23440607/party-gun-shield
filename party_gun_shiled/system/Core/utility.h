#pragma once
#include    "CommonTypes.h"
#include	<string>
#include	<filesystem>
#include	<assimp/scene.h>
#include	<directxmath.h>

// あちこちで使う小さな道具(assimp の行列の変換・文字コードの変換)
namespace utility
{
	namespace fs = std::filesystem;

	// assimp(モデルを読むライブラリ)の行列を、DirectX の行列に直す(行と列の並びが逆なので入れ替える)
	Matrix4x4 aiMtxToDxMtx(aiMatrix4x4 asimpmtx);

	std::string WideToUtf8(const std::wstring& ws);         // UTF-16 → UTF-8
	std::string PathToUtf8String(const fs::path& p);        // ファイルのパスを UTF-8 の文字列にする(日本語のフォルダ名でも化けない)
}
#include	<vector>
#include	<string>
#include	<filesystem>	// 変換済みのシェーダー(.cso)を探す
#include	"dx11helper.h"

#pragma comment(lib,"d3dcompiler.lib")

//--------------------------------------------------------------------------------------
// ファイル名を取得する(例: "C:\\aaa\\bbb.txt" なら "bbb.txt")
//--------------------------------------------------------------------------------------
std::string ExtractFileName(std::string fullpath, char split)
{
	unsigned int path_i = static_cast<unsigned int>(fullpath.find_last_of(split) + 1);	// ファイル名の先頭の位置(区切りの次)
	unsigned int ext_i = static_cast<unsigned int>(fullpath.find_last_of("."));		// 拡張子の「.」の位置
	std::string pathname = fullpath.substr(0, path_i + 1);	// フォルダの部分(使っていない)
	std::string extname = fullpath.substr(ext_i, fullpath.size() - ext_i); // 拡張子(「.」から後ろ)
	std::string filename = fullpath.substr(path_i, ext_i - path_i);	// 拡張子を除いたファイル名

	return filename + extname;
}

//--------------------------------------------------------------------------------------
// ファイルの拡張子を取得する(「.」は含まない)
//--------------------------------------------------------------------------------------
std::string GetFileExt(const char* filename) {
	std::string extname;

	std::string fullpathstr(filename);
	size_t ext_i = fullpathstr.find_last_of(".");
	extname = fullpathstr.substr(ext_i+1, fullpathstr.size() - ext_i);
	return extname;
}

//--------------------------------------------------------------------------------------
// コンパイル済みシェーダーファイルを読み込む
//--------------------------------------------------------------------------------------
bool readShader(const char* csoName, std::vector<unsigned char>& byteArray)
{
	FILE* fp;
	int ret = fopen_s(&fp, csoName, "rb");
	if (ret != 0) {
		return false;
	}
	fseek(fp, 0, SEEK_END);
	int size = ftell(fp);
	byteArray.resize(size);
	fseek(fp, 0, SEEK_SET);

	fread(byteArray.data(), byteArray.size(), 1, fp);
	fclose(fp);

	return true;
}

//--------------------------------------------------------------------------------------
// シェーダーをファイル拡張子に合わせてコンパイル
// (拡張子が cso ならそのまま読む。それ以外は CompileShaderFromFile で変換する。
//  cso の中身は関数の中の static な入れ物に置くので、次に cso を読むまでの間だけ使える)
//--------------------------------------------------------------------------------------
HRESULT CompileShader(const char* szFileName, LPCSTR szEntryPoint, LPCSTR szShaderModel, void** ShaderObject, size_t& ShaderObjectSize, ID3DBlob** ppBlobOut) {

	HRESULT hr;
	static std::vector<unsigned char> byteArray;
	*ppBlobOut = nullptr;

	std::string extname = GetFileExt(szFileName);
	if (extname == "cso") {
		bool sts = readShader(szFileName, byteArray);
		if (!sts) {
			FILE* fp;
			fopen_s(&fp, "debug.txt", "a");
			fprintf(fp, "file open error \n");
			fclose(fp);
			return E_FAIL;
		}
		*ShaderObject = byteArray.data();
		ShaderObjectSize = byteArray.size();
	}
	else {
		hr = CompileShaderFromFile(szFileName, szEntryPoint, szShaderModel, ppBlobOut);
		if (FAILED(hr)) {
			if (*ppBlobOut)(*ppBlobOut)->Release();
			return E_FAIL;
		}
		*ShaderObject = (*ppBlobOut)->GetBufferPointer();
		ShaderObjectSize = (*ppBlobOut)->GetBufferSize();
	}

	return S_OK;
}

//--------------------------------------------------------------------------------------
// hlsl のシェーダーを変換する(新しい .cso があれば、それを読む)
//--------------------------------------------------------------------------------------
HRESULT CompileShaderFromFile(const char* szFileName, LPCSTR szEntryPoint, LPCSTR szShaderModel, ID3DBlob** ppBlobOut)
{

	HRESULT hr = S_OK;

	WCHAR	filename[512];
	size_t 	wLen = 0;
	int err = 0;

	// char -> wcharに変換
	// (シェーダーのパスはASCIIだけなので、ロケールは切り替えない。setlocale(japanese)にすると、CRTのコードページが932に固定され、
	//  コンソールのUTF-8の出力(SetConsoleOutputCP)が効かなくなって、その後の日本語のprintfが文字化けする)
	err = mbstowcs_s(&wLen, filename, 512, szFileName, _TRUNCATE);

	// ビルドの時に変換しておいた .cso があれば、それを読む(起動を速くするため)。
	// 起動のたびに hlsl を変換すると、キャラ用で約1.3秒・地形用で約0.4秒かかり、起動の時間の半分以上を占める。
	// .cso は Visual Studio のビルドで hlsl から作り、出力先の shader に置く(vcxproj の FxCompile)。
	// 同じフォルダの hlsl のどれか(部品の toonCommon.hlsl なども)が .cso より新しい時は、古い .cso を使わずに今変換する
	{
		namespace fs = std::filesystem;
		std::error_code ec;
		const fs::path source(filename);                                  // 元の hlsl
		const fs::path compiled = fs::path(source).replace_extension(L".cso");  // 変換済みのファイル
		if (fs::exists(compiled, ec))
		{
			const auto compiledTime = fs::last_write_time(compiled, ec);  // 変換した時刻
			bool fresh = !ec;  // .cso が、どの hlsl よりも新しいか
			for (const auto& entry : fs::directory_iterator(source.parent_path().empty() ? fs::path(L".") : source.parent_path(), ec))
			{
				if (entry.path().extension() == L".hlsl" && fs::last_write_time(entry.path(), ec) > compiledTime) { fresh = false; break; }
			}
			if (fresh && SUCCEEDED(D3DReadFileToBlob(compiled.c_str(), ppBlobOut)))
			{
				return S_OK;
			}
		}
	}

	DWORD dwShaderFlags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined( DEBUG ) || defined( _DEBUG )
	// デバッグのビルドでは、シェーダーにデバッグ用の情報を入れる(シェーダーを調べやすくなる。
	// 最適化はそのままなので、Releaseと同じように動く)
	dwShaderFlags |= D3DCOMPILE_DEBUG;
#endif

	ID3DBlob* pErrorBlob = nullptr;
	hr = D3DCompileFromFile(
		filename,							// 読むファイルの名前
		nullptr,							// マクロ(使わない)
		D3D_COMPILE_STANDARD_FILE_INCLUDE,	// #include の読み方(決まった読み方)
		szEntryPoint,						// 入口の関数の名前
		szShaderModel,						// シェーダーモデル(vs_5_0 など)
		dwShaderFlags,						// コンパイルの設定
		0,									// エフェクト用の設定(使わない)
		ppBlobOut,							// できたシェーダーの入れ物
		&pErrorBlob);						// エラーの文の入れ物 
	if (FAILED(hr))
	{
		if (pErrorBlob != nullptr){
			MessageBox(NULL,
				(wchar_t*)pErrorBlob->GetBufferPointer(), L"Error", MB_OK);
		}
		if (pErrorBlob) pErrorBlob->Release();
		return hr;
	}
	if (pErrorBlob) pErrorBlob->Release();

	return S_OK;
}

//--------------------------------------------------------------------------------------
// 頂点シェーダーオブジェクトを生成する
//--------------------------------------------------------------------------------------
bool CreateVertexShader(
	ID3D11Device* device,
	const char* szFileName,
	LPCSTR szEntryPoint,
	LPCSTR szShaderModel,
	D3D11_INPUT_ELEMENT_DESC* layout,
	unsigned int numElements,
	ID3D11VertexShader** ppVertexShader,
	ID3D11InputLayout**  ppVertexLayout) {

	HRESULT hr;

	ID3DBlob* pBlob = nullptr;

	void* ShaderObject;
	size_t	ShaderObjectSize;

	// ファイルの拡張子に合わせてコンパイル
	hr = CompileShader(szFileName, szEntryPoint, szShaderModel, &ShaderObject, ShaderObjectSize, &pBlob);
	if (FAILED(hr))
	{
		if (pBlob)pBlob->Release();
		return false;
	}

	// 頂点シェーダーを生成
	hr = device->CreateVertexShader(ShaderObject, ShaderObjectSize, nullptr, ppVertexShader);
	if (FAILED(hr))
	{
		if (pBlob)pBlob->Release();
		return false;
	}

	// 頂点データ定義生成
	hr = device->CreateInputLayout(
		layout,
		numElements,
		ShaderObject,
		ShaderObjectSize,
		ppVertexLayout);
	if (FAILED(hr)) {
		MessageBox(nullptr, L"CreateInputLayout error", L"error", MB_OK);
		pBlob->Release();
		return false;
	}

	return true;
}

//--------------------------------------------------------------------------------------
// ピクセルシェーダーオブジェクトを生成する
//--------------------------------------------------------------------------------------
bool CreatePixelShader(ID3D11Device* device,
	const char* szFileName,
	LPCSTR szEntryPoint,
	LPCSTR szShaderModel,
	ID3D11PixelShader** ppPixelShader) {

	HRESULT hr;

	ID3DBlob* pBlob = nullptr;

	void* ShaderObject;
	size_t	ShaderObjectSize;

	// ファイルの拡張子に合わせてコンパイル
	hr = CompileShader(szFileName, szEntryPoint, szShaderModel, &ShaderObject, ShaderObjectSize, &pBlob);
	if (FAILED(hr))
	{
		return false;
	}

	// ピクセルシェーダーを生成
	hr = device->CreatePixelShader(ShaderObject, ShaderObjectSize, nullptr, ppPixelShader);
	if (FAILED(hr))
	{
		if (pBlob)pBlob->Release();
		return false;
	}

	return true;
}

//--------------------------------------------------------------------------------------
// ジオメトリシェーダーオブジェクトを生成する
//--------------------------------------------------------------------------------------
bool CreateGeometryShader(ID3D11Device* device,
	const char* szFileName,
	LPCSTR szEntryPoint,
	LPCSTR szShaderModel,
	ID3D11GeometryShader** ppGeometryShader) {

	HRESULT hr;

	ID3DBlob* pBlob = nullptr;

	void* ShaderObject;
	size_t	ShaderObjectSize;

	// ファイルの拡張子に合わせてコンパイル
	hr = CompileShader(szFileName, szEntryPoint, szShaderModel, &ShaderObject, ShaderObjectSize, &pBlob);
	if (FAILED(hr))
	{
		return false;
	}

	// ジオメトリシェーダーを生成
	hr = device->CreateGeometryShader(ShaderObject, ShaderObjectSize, nullptr, ppGeometryShader);
	if (FAILED(hr))
	{
		if (pBlob)pBlob->Release();
		return false;
	}

	return true;
}

/*----------------------------
コンスタントバッファを作成
------------------------------*/
bool CreateConstantBuffer(
	ID3D11Device* device,					// デバイスオブジェクト
	unsigned int bytesize,					// コンスタントバッファサイズ
	ID3D11Buffer** pConstantBuffer			// コンスタントバッファ
	){

	// コンスタントバッファ生成
	D3D11_BUFFER_DESC bd;

	ZeroMemory(&bd, sizeof(bd));
	bd.Usage = D3D11_USAGE_DEFAULT;								// バッファ使用方法
	bd.ByteWidth = bytesize;									// バッファの大きさ
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;					// コンスタントバッファ
	bd.CPUAccessFlags = 0;										// CPUアクセス不要

	HRESULT hr = device->CreateBuffer(&bd, nullptr, pConstantBuffer);
	if (FAILED(hr)){
		MessageBox(nullptr, L"CreateBuffer(constant buffer) error", L"Error", MB_OK);
		return false;
	}

	return true;
}

/*----------------------------
コンスタントバッファを作成(MAPで書き換え可能)
------------------------------*/
bool CreateConstantBufferWrite(
	ID3D11Device* device,					// デバイスオブジェクト
	unsigned int bytesize,					// コンスタントバッファサイズ
	ID3D11Buffer** pConstantBuffer			// コンスタントバッファ
) {

	// コンスタントバッファ生成
	D3D11_BUFFER_DESC bd;

	ZeroMemory(&bd, sizeof(bd));
	bd.Usage = D3D11_USAGE_DYNAMIC;							// バッファ使用方法
	bd.ByteWidth = bytesize;									// バッファの大きさ
	bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;					// コンスタントバッファ
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;					// CPUアクセス可能

	HRESULT hr = device->CreateBuffer(&bd, nullptr, pConstantBuffer);
	if (FAILED(hr)) {
		MessageBox(nullptr, L"CreateBuffer(constant buffer) error", L"Error", MB_OK);
		return false;
	}

	return true;
}

/*------------------------
インデックスバッファを作成
--------------------------*/
bool CreateIndexBuffer(
	ID3D11Device* device,						// デバイスオブジェクト
	unsigned int indexnum,						// インデックス数
	void* indexdata,							// インデックスデータ格納メモリ先頭アドレス
	ID3D11Buffer** pIndexBuffer){				// インデックスバッファ

	// インデックスバッファ生成
	D3D11_BUFFER_DESC bd;
	D3D11_SUBRESOURCE_DATA InitData;

	ZeroMemory(&bd, sizeof(bd));
	bd.Usage = D3D11_USAGE_DEFAULT;								// バッファ使用方法
	bd.ByteWidth = sizeof(unsigned int) * indexnum;				// バッファの大きさ
	bd.BindFlags = D3D11_BIND_INDEX_BUFFER;						// インデックスバッファ
	bd.CPUAccessFlags = 0;										// CPUアクセス不要

	ZeroMemory(&InitData, sizeof(InitData));
	InitData.pSysMem = indexdata;

	HRESULT hr = device->CreateBuffer(&bd, &InitData, pIndexBuffer);
	if (FAILED(hr)){
		MessageBox(nullptr, L"CreateBuffer(index buffer) error", L"Error", MB_OK);
		return false;
	}

	return true;
}

/*------------------------
頂点バッファを作成
--------------------------*/
bool CreateVertexBuffer(
	ID3D11Device* device,
	unsigned int stride,				// １頂点当たりバイト数
	unsigned int vertexnum,				// 頂点数
	void* vertexdata,					// 頂点データ格納メモリ先頭アドレス
	ID3D11Buffer** pVertexBuffer		// 頂点バッファ
	){

	HRESULT hr;

	// 頂点バッファ生成
	D3D11_BUFFER_DESC bd;
	ZeroMemory(&bd, sizeof(bd));
	bd.Usage = D3D11_USAGE_DEFAULT;				// バッファ使用方法
	bd.ByteWidth = stride * vertexnum;			// バッファの大きさ
	bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;	// 頂点バッファ
	bd.CPUAccessFlags = 0;						// CPUアクセス不要

	D3D11_SUBRESOURCE_DATA InitData;
	ZeroMemory(&InitData, sizeof(InitData));
	InitData.pSysMem = vertexdata;				// バッファの初期値

	hr = device->CreateBuffer(&bd, &InitData, pVertexBuffer);		// バッファ生成
	if (FAILED(hr)){
		MessageBox(nullptr, L"CreateBuffer(vertex buffer) error", L"Error", MB_OK);
		return false;
	}

	return true;
}

/*------------------------
頂点バッファを作成(ＣＰＵ書き込み可能)
--------------------------*/
bool CreateVertexBufferWrite(
	ID3D11Device* device,
	unsigned int stride,				// １頂点当たりバイト数
	unsigned int vertexnum,				// 頂点数
	void* vertexdata,					// 頂点データ格納メモリ先頭アドレス
	ID3D11Buffer** pVertexBuffer		// 頂点バッファ
) {

	HRESULT hr;

	// 頂点バッファ生成
	D3D11_BUFFER_DESC bd;
	ZeroMemory(&bd, sizeof(bd));
	bd.Usage = D3D11_USAGE_DYNAMIC;							// バッファ使用方法
	bd.ByteWidth = stride * vertexnum;						// バッファの大きさ
	bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;				// 頂点バッファ
	bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;				// CPUアクセス可能

	D3D11_SUBRESOURCE_DATA InitData;
	ZeroMemory(&InitData, sizeof(InitData));
	InitData.pSysMem = vertexdata;							// バッファの初期値

	hr = device->CreateBuffer(&bd, &InitData, pVertexBuffer);		// バッファ生成
	if (FAILED(hr)) {
		MessageBox(nullptr, L"CreateBuffer(vertex buffer) error", L"Error", MB_OK);
		return false;
	}

	return true;
}

/*------------------------
頂点バッファ(UAV)を作成
--------------------------*/
bool CreateVertexBufferUAV(
	ID3D11Device* device,
	unsigned int stride,				// １頂点当たりバイト数
	unsigned int vertexnum,				// 頂点数
	void* vertexdata,					// 頂点データ格納メモリ先頭アドレス
	ID3D11Buffer** pVertexBuffer		// 頂点バッファ
	){

	HRESULT hr;

	D3D11_BUFFER_DESC bd;
	ZeroMemory(&bd, sizeof(bd));
	bd.ByteWidth = stride * vertexnum;						// バッファの大きさ
	bd.Usage = D3D11_USAGE_DEFAULT;
	bd.BindFlags =
		D3D11_BIND_VERTEX_BUFFER |
		D3D11_BIND_SHADER_RESOURCE |
		D3D11_BIND_UNORDERED_ACCESS;
	bd.CPUAccessFlags = 0;
	bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;

	D3D11_SUBRESOURCE_DATA InitData;
	ZeroMemory(&InitData, sizeof(InitData));
	InitData.pSysMem = vertexdata;							// バッファの初期値

	hr = device->CreateBuffer(&bd, &InitData, pVertexBuffer);		// バッファ生成
	if (FAILED(hr)){
		MessageBox(nullptr, L"LCreateBuffer(vertex buffer) error", L"Error", MB_OK);
		return false;
	}

	return true;
}

/*------------------------
 Structuredバッファを作成
--------------------------*/
bool CreateStructuredBuffer(
	ID3D11Device* device,
	unsigned int stride,				// ストライドバイト数
	unsigned int num,					// 個数
	void* data,							// データ格納メモリ先頭アドレス
	ID3D11Buffer** pStructuredBuffer	// RWStructuredBuffer
	){

	HRESULT hr;

	// Structuredバッファ生成
	D3D11_BUFFER_DESC bd;
	ZeroMemory(&bd, sizeof(bd));

	bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;		// UAバッファ
	bd.ByteWidth = stride * num;													// バッファの大きさ
	bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;							// RWStructuredBuffer
	bd.StructureByteStride = stride;												// 構造化バッファサイズ
	bd.CPUAccessFlags = 0;															// CPUアクセス不要

	if (data != nullptr){
		D3D11_SUBRESOURCE_DATA InitData;
		ZeroMemory(&InitData, sizeof(InitData));

		InitData.pSysMem = data;							// バッファの初期値

		hr = device->CreateBuffer(&bd, &InitData, pStructuredBuffer);		// バッファ生成
	}
	else{
		hr = device->CreateBuffer(&bd, nullptr, pStructuredBuffer);		// バッファ生成
	}
	if (FAILED(hr)){
		MessageBox(nullptr, L"CreateBuffer(StructuredBuffer) error", L"Error", MB_OK);
		return false;
	}

	return true;
}

/*---------------------------------
STAGINGバッファを作成しコピーする
----------------------------------*/
ID3D11Buffer* CreateAndCopyToBuffer(
	ID3D11Device* device,
	ID3D11DeviceContext* devicecontext,
	ID3D11Buffer* pBuffer	// RWStructuredBuffer
	){

	HRESULT hr;
	ID3D11Buffer* CloneBuffer = nullptr;

	// Structuredバッファ生成
	D3D11_BUFFER_DESC bd;
	ZeroMemory(&bd, sizeof(bd));

	pBuffer->GetDesc(&bd);

	bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	bd.Usage = D3D11_USAGE_STAGING;
	bd.BindFlags = 0;
	bd.MiscFlags = 0;

	hr = device->CreateBuffer(&bd, nullptr, &CloneBuffer);
	if (SUCCEEDED(hr)){
		devicecontext->CopyResource(CloneBuffer, pBuffer);
	}

	return CloneBuffer;
}
/*------------------------
ShaderResourceViewを作成
--------------------------*/
bool CreateShaderResourceView(
	ID3D11Device* device,
	ID3D11Buffer* pBuffer,	// Buffer
	ID3D11ShaderResourceView** ppSRV){

	D3D11_BUFFER_DESC bd;
	ZeroMemory(&bd, sizeof(bd));
	pBuffer->GetDesc(&bd);

	D3D11_SHADER_RESOURCE_VIEW_DESC  srvDesc;
	ZeroMemory(&srvDesc, sizeof(srvDesc));
	srvDesc.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
	srvDesc.BufferEx.FirstElement = 0;

	if (bd.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS){
		srvDesc.Format = DXGI_FORMAT_R32_TYPELESS;
		srvDesc.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
		srvDesc.BufferEx.NumElements = bd.ByteWidth / 4;
	}
	else if (bd.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED){
		srvDesc.Format = DXGI_FORMAT_UNKNOWN;
		srvDesc.BufferEx.NumElements = bd.ByteWidth / bd.StructureByteStride;
	}
	else{
		return false;
	}

	HRESULT hr;
	hr = device->CreateShaderResourceView(pBuffer, &srvDesc, ppSRV);
	if (FAILED(hr)){
		MessageBox(nullptr, L"CreateShaderResourceView error", L"Error", MB_OK);
		return false;
	}

	return true;
}

/*------------------------
UnOrderedAccessViewを作成
--------------------------*/
bool CreateUnOrderAccessView(
	ID3D11Device* device,
	ID3D11Buffer* pBuffer,	// Buffer
	ID3D11UnorderedAccessView** ppUAV){

	D3D11_BUFFER_DESC bd;
	ZeroMemory(&bd, sizeof(bd));
	pBuffer->GetDesc(&bd);

	D3D11_UNORDERED_ACCESS_VIEW_DESC  uavDesc;
	ZeroMemory(&uavDesc, sizeof(uavDesc));
	uavDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	uavDesc.Buffer.FirstElement = 0;

	if (bd.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS){
		uavDesc.Format = DXGI_FORMAT_R32_TYPELESS;
		uavDesc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
		uavDesc.Buffer.NumElements = bd.ByteWidth / 4;
	}
	else if (bd.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED){
		uavDesc.Format = DXGI_FORMAT_UNKNOWN;
		uavDesc.Buffer.NumElements = bd.ByteWidth / bd.StructureByteStride;
	}
	else{
		return false;
	}

	HRESULT hr;
	hr = device->CreateUnorderedAccessView(pBuffer, &uavDesc, ppUAV);
	if (FAILED(hr)){
		MessageBox(nullptr, L"CreateUnorderedAccessView error", L"Error", MB_OK);
		return false;
	}

	return true;
}
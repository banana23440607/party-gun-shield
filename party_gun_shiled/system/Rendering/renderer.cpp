/**
 * @file Renderer.cpp
 * @brief DirectX を用いたレンダリング処理を実装する Renderer クラスの定義（実装部）。
 *
 * このファイルでは、Direct3D デバイス、スワップチェーン、レンダーターゲット、定数バッファなどの
 * 初期化と解放、描画の開始・終了処理、各種レンダリング状態(深度、ブレンド、行列など)の設定をする。
 */

#include <stdexcept>
#include "renderer.h"
#include "../../Application.h"
#include "dx11helper.h"   // 仕上げのシェーダーを読み込む
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <dxgi1_6.h>      // いちばん速い GPU を選ぶ(IDXGIFactory6)

#pragma comment(lib, "dxgi.lib")  // CreateDXGIFactory1

//------------------------------------------------------------------------------
// スタティックメンバ変数の初期化
//------------------------------------------------------------------------------

D3D_FEATURE_LEVEL       Renderer::m_FeatureLevel = D3D_FEATURE_LEVEL_11_0;

ComPtr<ID3D11Device> Renderer::m_Device;
ComPtr<ID3D11DeviceContext> Renderer::m_DeviceContext;
ComPtr<IDXGISwapChain> Renderer::m_SwapChain;
ComPtr<ID3D11RenderTargetView> Renderer::m_RenderTargetView;
ComPtr<ID3D11DepthStencilView> Renderer::m_DepthStencilView;

ComPtr<ID3D11Buffer> Renderer::m_WorldBuffer;
ComPtr<ID3D11Buffer> Renderer::m_ViewBuffer;
ComPtr<ID3D11Buffer> Renderer::m_ProjectionBuffer;
ComPtr<ID3D11Buffer> Renderer::m_MaterialBuffer;
ComPtr<ID3D11Buffer> Renderer::m_LightBuffer;
ComPtr<ID3D11Buffer> Renderer::m_StyleBuffer;


ComPtr<ID3D11DepthStencilState> Renderer::m_DepthStateEnable;
ComPtr<ID3D11DepthStencilState> Renderer::m_DepthStateDisable;
ComPtr<ID3D11DepthStencilState> Renderer::m_DepthStateReadOnly;

ComPtr<ID3D11RasterizerState> Renderer::m_CullStates[3];
ComPtr<ID3D11RasterizerState> Renderer::m_OutlineRasterState;

ComPtr<ID3D11BlendState> Renderer::m_BlendState[MAX_BLENDSTATE];

LIGHT Renderer::m_Light;
STYLE Renderer::m_Style;

UINT Renderer::m_SampleCount = 0;
ComPtr<ID3D11Texture2D> Renderer::m_SceneColorTex;
ComPtr<ID3D11RenderTargetView> Renderer::m_SceneRTV;
ComPtr<ID3D11Texture2D> Renderer::m_SceneDepthTex;
ComPtr<ID3D11ShaderResourceView> Renderer::m_SceneDepthSRV;
ComPtr<ID3D11Texture2D> Renderer::m_ResolvedTex;
ComPtr<ID3D11ShaderResourceView> Renderer::m_ResolvedSRV;
ComPtr<ID3D11VertexShader> Renderer::m_PostVS;
ComPtr<ID3D11PixelShader> Renderer::m_PostPS;
ComPtr<ID3D11Buffer> Renderer::m_PostBuffer;
POSTFX Renderer::m_PostFx;
ComPtr<ID3D11Texture2D> Renderer::m_ShadowTex;
ComPtr<ID3D11DepthStencilView> Renderer::m_ShadowDSV;
ComPtr<ID3D11ShaderResourceView> Renderer::m_ShadowSRV;
ComPtr<ID3D11SamplerState> Renderer::m_ShadowSampler;
ComPtr<ID3D11RasterizerState> Renderer::m_ShadowRaster;
ComPtr<ID3D11Buffer> Renderer::m_ShadowBuffer;
SHADOWSETTINGS Renderer::m_Shadow;
bool Renderer::m_ShadowsWanted = true;

//------------------------------------------------------------------------------
// Renderer クラスの各関数の実装
//------------------------------------------------------------------------------

/**
 * @brief 起動時に1回、描くための物を全部作る
 *
 * Direct3D デバイスとスワップチェーンの作成、レンダーターゲットビュー、デプスステンシルビュー、
 * ビューポート、ラスタライザ、ブレンドステート、深度ステンシルステート、サンプラーステート、
 * 定数バッファの生成、初期ライトおよびマテリアルの設定などをする。
 * (部品の関数は、この下に呼ぶ順で並ぶ)
 */
void Renderer::Init()
{
    CreateDeviceAndSwapChain();  // デバイス・スワップチェーン・画面のレンダーターゲット

    // 場面は画面へ直接描かず、MSAA(ふちをなめらかにする)の別の画像に描く。画面へは仕上げ(PostProcess)で写す
    CreateSceneTargets(Application::GetWidth(), Application::GetHeight());
    m_DeviceContext->OMSetRenderTargets(1, m_SceneRTV.GetAddressOf(), m_DepthStencilView.Get());
    SetFullViewport(Application::GetWidth(), Application::GetHeight());

    CreateRasterAndBlendStates();  // 裏面を描かない設定・半透明などの混ぜ方
    CreateDepthStates();           // 深度を使う・使わない・比べるだけ
    CreateDefaultSampler();        // テクスチャの読み方
    CreateConstantBuffers();       // シェーダーへ値を渡す入れ物(行列・マテリアル・ライト・見た目)
    InitLightAndMaterial();        // 最初のライトとマテリアル
    SetStyle(DefaultStyle());      // 見た目の既定(おもちゃ箱・ジオラマ風)

    // 仕上げ(輪郭線)のシェーダーと、本物の影のシャドウマップ
    CreatePostAndShadow();
}

namespace
{
    /**
     * @brief いちばん速い GPU を選ぶ。選べない時は nullptr(既定の GPU を使う)
     *
     * 内蔵 GPU と外付け GPU の2つを持つノート PC では、既定のままだと弱い内蔵 GPU が選ばれる事がある。
     * IDXGIFactory6 は「速い順」に GPU を並べてくれるので、その1番目を使う。
     * IDXGIFactory6 が無い古い Windows(Windows 10 の 1803 より前)では nullptr を返す。
     */
    ComPtr<IDXGIAdapter1> PickHighPerformanceAdapter()
    {
        ComPtr<IDXGIFactory1> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) return nullptr;

        ComPtr<IDXGIFactory6> factory6;
        if (FAILED(factory.As(&factory6))) return nullptr;

        for (UINT i = 0; ; ++i)
        {
            ComPtr<IDXGIAdapter1> adapter;
            if (FAILED(factory6->EnumAdapterByGpuPreference(
                i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(adapter.GetAddressOf()))))
            {
                return nullptr;  // 並べ終わった(DXGI_ERROR_NOT_FOUND)か、並べられなかった
            }
            DXGI_ADAPTER_DESC1 desc{};
            adapter->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;  // CPU で描く物(Basic Render Driver)は使わない
            return adapter;
        }
    }

    /**
     * @brief 使っている GPU の名前と専用メモリの量を1行出す
     * @param picked 自分で選んだ GPU か(false なら既定の GPU)
     */
    void PrintAdapter(ID3D11Device* device, bool picked)
    {
        ComPtr<IDXGIDevice> dxgiDevice;
        ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC desc{};
        if (FAILED(device->QueryInterface(IID_PPV_ARGS(dxgiDevice.GetAddressOf()))) ||
            FAILED(dxgiDevice->GetAdapter(adapter.GetAddressOf())) ||
            FAILED(adapter->GetDesc(&desc)))
        {
            return;
        }
        // コンソールは UTF-8 なので、GPU の名前も UTF-8 にして出す(名前は最大128文字。UTF-8 では1文字最大3バイト)
        char name[_countof(desc.Description) * 3 + 1] = {};
        if (WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr) == 0) {
            strcpy_s(name, "(名前を読めなかった)");
        }
        printf("[Renderer] GPU: %s(専用メモリ %llu MB・%s)\n", name,
            static_cast<unsigned long long>(desc.DedicatedVideoMemory / (1024 * 1024)),
            picked ? "速い GPU を選んだ" : "既定の GPU");
    }
}

/**
 * @brief デバイス・スワップチェーンを作り、画面(スワップチェーンのバッファ)のレンダーターゲットビューを作る
 *
 * GPU はいちばん速い物を自分で選ぶ(PickHighPerformanceAdapter)。選べなかった時や、
 * 選んだ GPU でデバイスを作れなかった時は、前と同じく既定の GPU で作る。
 */
void Renderer::CreateDeviceAndSwapChain()
{
    HRESULT hr = S_OK;

    DXGI_SWAP_CHAIN_DESC swapChainDesc{};
    swapChainDesc.BufferCount = 1;
    swapChainDesc.BufferDesc.Width = Application::GetWidth();
    swapChainDesc.BufferDesc.Height = Application::GetHeight();
    swapChainDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDesc.BufferDesc.RefreshRate.Numerator = 60;
    swapChainDesc.BufferDesc.RefreshRate.Denominator = 1;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.OutputWindow = Application::GetWindow();
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.SampleDesc.Quality = 0;
    swapChainDesc.Windowed = TRUE;

    // GPU(アダプタ)を渡す時は D3D_DRIVER_TYPE_UNKNOWN にする決まり。渡さない時は前と同じ HARDWARE
    auto create = [&](IDXGIAdapter* adapter) {
        return D3D11CreateDeviceAndSwapChain(
            adapter, adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
            nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr, 0, D3D11_SDK_VERSION, &swapChainDesc,
            m_SwapChain.ReleaseAndGetAddressOf(),
            m_Device.ReleaseAndGetAddressOf(),
            &m_FeatureLevel,
            m_DeviceContext.ReleaseAndGetAddressOf());
    };

    ComPtr<IDXGIAdapter1> adapter = PickHighPerformanceAdapter();
    bool picked = false;
    if (adapter) {
        hr = create(adapter.Get());
        picked = SUCCEEDED(hr);
    }
    if (!picked) {
        hr = create(nullptr);  // 選べなかった・作れなかった時は既定の GPU
    }
    if (FAILED(hr) || !m_Device || !m_SwapChain) {
        throw std::runtime_error("Failed to create the D3D11 device and swap chain.");
    }
    PrintAdapter(m_Device.Get(), picked);

    ComPtr<ID3D11Texture2D> renderTarget;
    hr = m_SwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(renderTarget.GetAddressOf()));
    if (SUCCEEDED(hr) && renderTarget) {
        m_Device->CreateRenderTargetView(renderTarget.Get(), nullptr, m_RenderTargetView.GetAddressOf());
    }
    else {
        throw std::runtime_error("Failed to retrieve render target buffer.");
    }
}

/**
 * @brief 画面全体を描く範囲(ビューポート)にする(Init と Resize で使う)
 */
void Renderer::SetFullViewport(uint32_t width, uint32_t height)
{
    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<FLOAT>(width);
    viewport.Height = static_cast<FLOAT>(height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    viewport.TopLeftX = 0;
    viewport.TopLeftY = 0;
    m_DeviceContext->RSSetViewports(1, &viewport);
}

/**
 * @brief ラスタライザ(裏面を描かない)と、ブレンドステート(混ぜない・半透明・加算・減算)を作る
 */
void Renderer::CreateRasterAndBlendStates()
{
    // --- ラスタライザステート設定 ---
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = D3D11_FILL_SOLID;
    rasterizerDesc.CullMode = D3D11_CULL_BACK;
    rasterizerDesc.DepthClipEnable = TRUE;

    ComPtr<ID3D11RasterizerState> rs;
    m_Device->CreateRasterizerState(&rasterizerDesc, rs.GetAddressOf());
    m_DeviceContext->RSSetState(rs.Get());

    // --- ブレンドステートの生成 ---
    D3D11_BLEND_DESC BlendDesc{};
    BlendDesc.AlphaToCoverageEnable = FALSE;
    BlendDesc.IndependentBlendEnable = TRUE;
    BlendDesc.RenderTarget[0].BlendEnable = FALSE;
    BlendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    BlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    BlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    BlendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    BlendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    BlendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    BlendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

    m_Device->CreateBlendState(&BlendDesc, m_BlendState[0].GetAddressOf());
    BlendDesc.RenderTarget[0].BlendEnable = TRUE;
    m_Device->CreateBlendState(&BlendDesc, m_BlendState[1].GetAddressOf());

    BlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    m_Device->CreateBlendState(&BlendDesc, m_BlendState[2].GetAddressOf());

    BlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_REV_SUBTRACT;
    m_Device->CreateBlendState(&BlendDesc, m_BlendState[3].GetAddressOf());

    SetBlendState(BS_ALPHABLEND);
}

/**
 * @brief 深度ステンシルステート(深度を使う・使わない・比べるが書かない)を作る
 */
void Renderer::CreateDepthStates()
{
    D3D11_DEPTH_STENCIL_DESC depthStencilDesc{};
    depthStencilDesc.DepthEnable = TRUE;
    depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depthStencilDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    depthStencilDesc.StencilEnable = FALSE;

    m_Device->CreateDepthStencilState(&depthStencilDesc, m_DepthStateEnable.GetAddressOf());

    depthStencilDesc.DepthEnable = FALSE;
    depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    m_Device->CreateDepthStencilState(&depthStencilDesc, m_DepthStateDisable.GetAddressOf());

    // 深度は比べるが書かない(地面に重ねる薄い影などに使う)
    depthStencilDesc.DepthEnable = TRUE;
    depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    m_Device->CreateDepthStencilState(&depthStencilDesc, m_DepthStateReadOnly.GetAddressOf());

    m_DeviceContext->OMSetDepthStencilState(m_DepthStateEnable.Get(), 0);
}

/**
 * @brief テクスチャの読み方(異方性フィルタ・くり返し)を作って、0番に置く
 */
void Renderer::CreateDefaultSampler()
{
    D3D11_SAMPLER_DESC samplerDesc{};
    samplerDesc.Filter = D3D11_FILTER_ANISOTROPIC;
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.MaxAnisotropy = 4;
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;

    ComPtr<ID3D11SamplerState> samplerState;
    m_Device->CreateSamplerState(&samplerDesc, samplerState.GetAddressOf());
    m_DeviceContext->PSSetSamplers(0, 1, samplerState.GetAddressOf());
}

/**
 * @brief 定数バッファ(行列3つ・マテリアル・ライト・見た目)を作る。行列は頂点シェーダーの0〜2番に置く
 */
void Renderer::CreateConstantBuffers()
{
    D3D11_BUFFER_DESC bufferDesc{};
    bufferDesc.ByteWidth = sizeof(Matrix4x4);
    bufferDesc.Usage = D3D11_USAGE_DEFAULT;
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bufferDesc.CPUAccessFlags = 0;
    bufferDesc.MiscFlags = 0;
    bufferDesc.StructureByteStride = sizeof(float);

    m_Device->CreateBuffer(&bufferDesc, nullptr, m_WorldBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(0, 1, m_WorldBuffer.GetAddressOf());

    m_Device->CreateBuffer(&bufferDesc, nullptr, m_ViewBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(1, 1, m_ViewBuffer.GetAddressOf());

    m_Device->CreateBuffer(&bufferDesc, nullptr, m_ProjectionBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(2, 1, m_ProjectionBuffer.GetAddressOf());

    bufferDesc.ByteWidth = sizeof(MATERIAL);
    m_Device->CreateBuffer(&bufferDesc, nullptr, m_MaterialBuffer.GetAddressOf());

    bufferDesc.ByteWidth = sizeof(LIGHT);
    m_Device->CreateBuffer(&bufferDesc, nullptr, m_LightBuffer.GetAddressOf());

    // 見た目の設定(STYLE, b7)。霧はカメラ位置を送るシーンだけが距離を設定する
    bufferDesc.ByteWidth = sizeof(STYLE);
    m_Device->CreateBuffer(&bufferDesc, nullptr, m_StyleBuffer.GetAddressOf());
}

/**
 * @brief 最初のライトとマテリアルを入れ、マテリアル(3番)・ライト(4番)を頂点・ピクセルシェーダーに置く
 */
void Renderer::InitLightAndMaterial()
{
    // --- ライト初期化 ---
    LIGHT light{};
    light.Enable = true;
    light.Direction = Vector4(0.5f, -1.0f, 0.8f, 0.0f);
    light.Direction.Normalize();
    light.Ambient = Color(0.5f, 0.5f, 0.5f, 1.0f);  // ライトと逆向きの姿勢でも暗く沈みすぎないように底上げ(アニメーションでポーズが変わるキャラモデル向け)
    light.Diffuse = Color(1.5f, 1.5f, 1.5f, 1.0f);
    SetLight(light);

    // --- マテリアル初期化 ---
    MATERIAL material{};
    material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    material.Ambient = Color(1.0f, 1.0f, 1.0f, 1.0f);
    SetMaterial(material);

    m_DeviceContext->VSSetConstantBuffers(3, 1, m_MaterialBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(3, 1, m_MaterialBuffer.GetAddressOf());

    m_DeviceContext->VSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
}

/**
 * @brief 見た目の既定は「おもちゃ箱・ジオラマ風」(F1「見た目」の「A案」と同じ値。保存した調整値があればそちらが使われる)
 */
STYLE Renderer::DefaultStyle()
{
    STYLE style{};
    style.SkyTop = Color(0.45f, 0.72f, 1.00f, 1.0f);
    style.SkyHorizon = Color(0.93f, 0.95f, 1.00f, 1.0f);
    style.HemiSky = Color(0.62f, 0.66f, 0.85f, 1.0f);
    style.HemiGround = Color(0.46f, 0.40f, 0.52f, 1.0f);
    style.FogStart = 40.0f;  // マップの端(外周壁)が少し霞むくらい。モデルビューア等の近い距離では掛からない
    style.FogEnd = 140.0f;
    style.FogMax = 0.45f;
    style.ToonSteps = 3.0f;
    style.ToonSoftness = 0.12f;
    style.ToonShadowFloor = 0.5f;
    style.RimStrength = 0.35f;
    style.PatternMode = 6.0f;  // ポップ柄(物の種類ごとに違う柄)
    style.PatternScale = 2.0f;
    style.PatternStrength = 0.7f;
    style.DrawMode = 0.0f;
    style.ShadowTint = Color(0.80f, 0.76f, 1.0f, 1.0f);       // 影を青紫寄りに
    style.GunSideTint = Color(1.0f, 0.75f, 0.55f, 0.35f);     // マップの銃の陣営の側はオレンジ寄り
    style.ShieldSideTint = Color(0.60f, 0.80f, 1.0f, 0.35f);  // 盾の陣営の側は水色寄り
    style.Pastel = 0.08f;
    style.WallAO = 0.35f;
    style.Clouds = 0.6f;
    style.SideTintRange = 18.0f;
    style.GunSideSign = 1.0f;
    return style;
}

/**
 * @brief ウィンドウサイズ変更時に、スワップチェーン・場面の画像と深度・ビューポートを作り直す。
 * @param width 新しい幅
 * @param height 新しい高さ
 */
void Renderer::Resize(uint32_t width, uint32_t height)
{
    // Renderer::Init()より前に呼ばれた場合(ウィンドウ生成直後など)や、最小化時(0,0)は何もしない
    if (!m_SwapChain || width == 0 || height == 0)
    {
        return;
    }

    // 既存のレンダーターゲット・深度バッファへの参照を外してから作り直す
    m_DeviceContext->OMSetRenderTargets(0, nullptr, nullptr);
    m_RenderTargetView.Reset();
    m_DepthStencilView.Reset();
    m_SceneRTV.Reset();


    HRESULT hr = m_SwapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr))
    {
        // リサイズ失敗はウィンドウ操作のタイミング次第で起こり得るため、アプリ全体を落とさず
        // 今回のリサイズだけ諦めて次のフレームに委ねる(呼び出し元でcatchしていないと未処理例外で強制終了してしまう)
        printf("[Renderer] スワップチェーンのリサイズに失敗しました (hr=0x%08X)\n", hr);
        return;
    }

    // レンダーターゲットビューを新しいバッファから再生成
    ComPtr<ID3D11Texture2D> renderTarget;
    hr = m_SwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(renderTarget.GetAddressOf()));
    if (SUCCEEDED(hr) && renderTarget)
    {
        m_Device->CreateRenderTargetView(renderTarget.Get(), nullptr, m_RenderTargetView.GetAddressOf());
    }

    // 場面を描く画像(MSAA)と深度を、新しいサイズで作り直す
    CreateSceneTargets(width, height);
    m_DeviceContext->OMSetRenderTargets(1, m_SceneRTV.GetAddressOf(), m_DepthStencilView.Get());

    SetFullViewport(width, height);  // ビューポートも新しいサイズに合わせる
}

/**
 * @brief 使っていたリソースを全部手放す(終了時)
 *
 * @details
 * ComPtr::Reset()で1つずつ手放す。デバイスは最後に手放す。
 */
void Renderer::Dispose()
{
    for (auto& bs : m_BlendState) {
        bs.Reset();
    }
    m_DepthStateEnable.Reset();
    m_DepthStateDisable.Reset();
    m_DepthStateReadOnly.Reset();
    for (auto& cs : m_CullStates) cs.Reset();
    m_OutlineRasterState.Reset();
    m_WorldBuffer.Reset();
    m_ViewBuffer.Reset();
    m_ProjectionBuffer.Reset();
    m_LightBuffer.Reset();
    m_StyleBuffer.Reset();
    m_MaterialBuffer.Reset();
    m_SceneRTV.Reset();
    m_SceneColorTex.Reset();
    m_SceneDepthSRV.Reset();
    m_SceneDepthTex.Reset();
    m_DepthStencilView.Reset();
    m_ResolvedSRV.Reset();
    m_ResolvedTex.Reset();
    m_PostVS.Reset();
    m_PostPS.Reset();
    m_PostBuffer.Reset();
    m_ShadowSRV.Reset();
    m_ShadowDSV.Reset();
    m_ShadowTex.Reset();
    m_ShadowSampler.Reset();
    m_ShadowRaster.Reset();
    m_ShadowBuffer.Reset();
    m_RenderTargetView.Reset();
    m_SwapChain.Reset();
    m_DeviceContext.Reset();
    m_Device.Reset();
}

/**
 * @brief 1フレームの描画を始める
 *
 * @details
 * - 場面を描く画像(MSAA)を青でクリアする
 * - 深度もクリアする
 * - 影を切っておく(シャドウマップを描いた場面だけ、EndShadowPassで付く)
 *
 * 毎フレームの最初に呼ぶ。
 */
void Renderer::Begin()
{
    float clearColor[4] = { 0.10f, 0.18f, 0.55f, 1.0f };

    // 場面はMSAAの別の画像に描く(仕上げのPostProcessで画面へ写す)
    m_DeviceContext->OMSetRenderTargets(1, m_SceneRTV.GetAddressOf(), m_DepthStencilView.Get());
    m_DeviceContext->ClearRenderTargetView(m_SceneRTV.Get(), clearColor);
    m_DeviceContext->ClearDepthStencilView(m_DepthStencilView.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    // 本物の影は、その場面がシャドウマップを描いた時(BeginShadowPass〜EndShadowPass)だけ付ける。毎フレームまず切っておく
    ID3D11ShaderResourceView* noShadow = nullptr;
    m_DeviceContext->PSSetShaderResources(1, 1, &noShadow);
    m_Shadow.Enable = 0.0f;
    UploadShadow();
}

/**
 * @brief 描画を終えて、画面に出す
 *
 * @details
 * Presentで裏の画面と表の画面を入れ替える(画面の更新に合わせて待つ)。
 */
void Renderer::End()
{
    m_SwapChain->Present(1, 0);
}

/**
 * @brief 深度は比べるが書かない設定にする(地面に重ねる薄い物用。輪郭線の計算に混ざらないように)
 */
void Renderer::SetDepthReadOnly()
{
    m_DeviceContext->OMSetDepthStencilState(m_DepthStateReadOnly.Get(), 0);
}

/**
 * @brief 深度テスト(Zバッファ)を使うか切り替える
 * @param Enable trueなら使う(奥の物は手前の物に隠れる)、falseなら使わない(描いた順に上へ重なる)
 */
void Renderer::SetDepthEnable(bool Enable)
{
    m_DeviceContext->OMSetDepthStencilState(
        Enable ? m_DepthStateEnable.Get() : m_DepthStateDisable.Get(), 0);
}

/**
 * @brief ワールド行列をシェーダー(b0)へ送る(転置して送る)
 * @param WorldMatrix ワールド行列へのポインタ
 */
void Renderer::SetWorldMatrix(Matrix4x4* WorldMatrix)
{
    Matrix4x4 mat = WorldMatrix->Transpose();
    m_DeviceContext->UpdateSubresource(m_WorldBuffer.Get(), 0, nullptr, &mat, 0, 0);
}

/**
 * @brief ビュー行列をシェーダー(b1)へ送る(転置して送る)
 * @param ViewMatrix ビュー行列へのポインタ
 */
void Renderer::SetViewMatrix(Matrix4x4* ViewMatrix)
{
    Matrix4x4 mat = ViewMatrix->Transpose();
    m_DeviceContext->UpdateSubresource(m_ViewBuffer.Get(), 0, nullptr, &mat, 0, 0);
}

/**
 * @brief プロジェクション行列をシェーダー(b2)へ送る(転置して送る)
 * @param ProjectionMatrix 射影行列へのポインタ
 */
void Renderer::SetProjectionMatrix(Matrix4x4* ProjectionMatrix)
{
    Matrix4x4 mat = ProjectionMatrix->Transpose();
    m_DeviceContext->UpdateSubresource(m_ProjectionBuffer.Get(), 0, nullptr, &mat, 0, 0);
}

/**
 * @brief マテリアル(表面の色や光り方)を、Rendererのマテリアルの定数バッファへ写す(起動時に既定のマテリアルを入れるのに使う)
 * @param Material マテリアル情報
 */
void Renderer::SetMaterial(MATERIAL Material)
{
    m_DeviceContext->UpdateSubresource(m_MaterialBuffer.Get(), 0, nullptr, &Material, 0, 0);
}

/**
 * @brief ライトをシェーダー(b4)へ送り、m_Lightにも覚える
 * @param Light ライト情報
 */
void Renderer::SetLight(LIGHT Light)
{
    m_DeviceContext->UpdateSubresource(m_LightBuffer.Get(), 0, nullptr, &Light, 0, 0);
    m_DeviceContext->VSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
    m_Light = Light;
}

/**
 * @brief 最後に送ったライトを返す
 */
LIGHT Renderer::GetLight()
{
    return m_Light;
}

void Renderer::SetStyle(const STYLE& style)
{
    m_Style = style;
    m_DeviceContext->UpdateSubresource(m_StyleBuffer.Get(), 0, nullptr, &m_Style, 0, 0);
    m_DeviceContext->VSSetConstantBuffers(7, 1, m_StyleBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(7, 1, m_StyleBuffer.GetAddressOf());
}

void Renderer::SetDither(float amount)
{
    if (m_Style.Dither.x == amount) return;  // 同じなら送り直さない
    STYLE style = m_Style;
    style.Dither.x = amount;
    SetStyle(style);
}

void Renderer::SetDrawMode(float drawMode)
{
    if (m_Style.DrawMode == drawMode) return;  // 同じなら送り直さない
    STYLE style = m_Style;
    style.DrawMode = drawMode;
    SetStyle(style);
}

/**
 * @brief 混ぜ方(ブレンドステート)を切り替える。範囲の外の番号は無視する
 * @param nBlendState 使用するブレンドステートの種類
 */
void Renderer::SetBlendState(int nBlendState)
{
    if (nBlendState >= 0 && nBlendState < MAX_BLENDSTATE) {
        float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        m_DeviceContext->OMSetBlendState(m_BlendState[nBlendState].Get(), blendFactor, 0xffffffff);
    }
}

/**
 * @brief 描かない面(カリング)を切り替える。設定は初めて使う時に作って取っておく
 * @param mode D3D11_CULL_NONE(両面を描く)・FRONT(表を描かない)・BACK(裏を描かない。いつもの設定)
 */
void Renderer::SetCullMode(D3D11_CULL_MODE mode)
{
    const int idx = static_cast<int>(mode) - 1;  // NONE=1, FRONT=2, BACK=3 → 0..2
    if (idx < 0 || idx > 2)
        return;

    if (!m_CullStates[idx])
    {
        D3D11_RASTERIZER_DESC desc{};
        desc.FillMode = D3D11_FILL_SOLID;
        desc.CullMode = mode;
        desc.FrontCounterClockwise = FALSE;
        desc.DepthClipEnable = TRUE;
        if (FAILED(m_Device->CreateRasterizerState(&desc, m_CullStates[idx].GetAddressOf())))
            return;
    }
    m_DeviceContext->RSSetState(m_CullStates[idx].Get());
}

void Renderer::SetCullFrontOutline()
{
    if (!m_OutlineRasterState)
    {
        D3D11_RASTERIZER_DESC desc{};
        desc.FillMode = D3D11_FILL_SOLID;
        desc.CullMode = D3D11_CULL_FRONT;      // シルエットの外周だけ残す
        desc.FrontCounterClockwise = FALSE;
        desc.DepthClipEnable = TRUE;
        desc.DepthBias = 16000;                // 奥へ逃がす。モデルと重なる部分はモデルに負けて隠れ、外周だけ残る
        desc.SlopeScaledDepthBias = 6.0f;
        desc.DepthBiasClamp = 0.0f;
        if (FAILED(m_Device->CreateRasterizerState(&desc, m_OutlineRasterState.GetAddressOf())))
            return;
    }
    m_DeviceContext->RSSetState(m_OutlineRasterState.Get());
}


/**
 * @brief ラスタライザステートのフィルモード(塗りつぶし/ワイヤーフレーム)を切り替える(呼ぶたびに設定を作り直す。裏面は描かない)
 * @param FillMode D3D11_FILL_SOLID または D3D11_FILL_WIREFRAME
 */
void Renderer::SetFillMode(D3D11_FILL_MODE FillMode)
{
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = FillMode;
    rasterizerDesc.CullMode = D3D11_CULL_BACK;
    rasterizerDesc.DepthClipEnable = TRUE;
    rasterizerDesc.MultisampleEnable = FALSE;

    ComPtr<ID3D11RasterizerState> rs;
    m_Device->CreateRasterizerState(&rasterizerDesc, rs.GetAddressOf());
    m_DeviceContext->RSSetState(rs.Get());
}

//------------------------------------------------------------------------------
// 場面の描き方: MSAA・仕上げ(画面全体の輪郭線)・本物の影(シャドウマップ)
//------------------------------------------------------------------------------

void Renderer::CreateSceneTargets(UINT width, UINT height)
{
    m_SceneRTV.Reset();
    m_SceneColorTex.Reset();
    m_SceneDepthSRV.Reset();
    m_DepthStencilView.Reset();
    m_SceneDepthTex.Reset();
    m_ResolvedSRV.Reset();
    m_ResolvedTex.Reset();

    // MSAAのサンプル数を決める(初回だけ)。色と深度の両方で4サンプルが使えれば4、使えなければMSAA無し
    if (m_SampleCount == 0)
    {
        UINT colorQuality = 0;  // 色の画像で4サンプルが使えるか
        UINT depthQuality = 0;  // 深度で4サンプルが使えるか
        m_Device->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, 4, &colorQuality);
        m_Device->CheckMultisampleQualityLevels(DXGI_FORMAT_D32_FLOAT, 4, &depthQuality);
        m_SampleCount = (colorQuality > 0 && depthQuality > 0) ? 4 : 1;
        printf("[Renderer] MSAA: %u サンプル\n", m_SampleCount);
    }
    const bool msaa = (m_SampleCount > 1);

    // 場面を描く画像(MSAA)
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = m_SampleCount;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    m_Device->CreateTexture2D(&desc, nullptr, m_SceneColorTex.GetAddressOf());
    m_Device->CreateRenderTargetView(m_SceneColorTex.Get(), nullptr, m_SceneRTV.GetAddressOf());

    // MSAAを1枚にまとめた画像(仕上げで読む)
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    m_Device->CreateTexture2D(&desc, nullptr, m_ResolvedTex.GetAddressOf());
    m_Device->CreateShaderResourceView(m_ResolvedTex.Get(), nullptr, m_ResolvedSRV.GetAddressOf());

    // 深度(MSAA)。描く時は深度として、仕上げでは画像として読むので、型を決めずに作り、見方(ビュー)ごとに型を付ける
    desc.Format = DXGI_FORMAT_R32_TYPELESS;
    desc.SampleDesc.Count = m_SampleCount;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | (msaa ? D3D11_BIND_SHADER_RESOURCE : 0);
    m_Device->CreateTexture2D(&desc, nullptr, m_SceneDepthTex.GetAddressOf());

    D3D11_DEPTH_STENCIL_VIEW_DESC dsv{};
    dsv.Format = DXGI_FORMAT_D32_FLOAT;
    dsv.ViewDimension = msaa ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
    m_Device->CreateDepthStencilView(m_SceneDepthTex.Get(), &dsv, m_DepthStencilView.GetAddressOf());

    if (msaa)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
        m_Device->CreateShaderResourceView(m_SceneDepthTex.Get(), &srv, m_SceneDepthSRV.GetAddressOf());
    }

    m_PostFx.Width = static_cast<float>(width);
    m_PostFx.Height = static_cast<float>(height);
}

void Renderer::CreatePostAndShadow()
{
    // --- 仕上げのシェーダー(画面全体を覆う三角形を描き、輪郭線を足しながら画面へ写す) ---
    {
        ComPtr<ID3DBlob> blob;
        if (SUCCEEDED(CompileShaderFromFile("shader/postVS.hlsl", "main", "vs_5_0", blob.GetAddressOf())))
        {
            m_Device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, m_PostVS.GetAddressOf());
        }
        CreatePixelShader(m_Device.Get(), "shader/postPS.hlsl", "main", "ps_5_0", m_PostPS.GetAddressOf());
        if (!m_PostVS || !m_PostPS)
        {
            printf("[Renderer] 仕上げのシェーダーを作れませんでした。輪郭線なしで画面へ写します\n");
        }

        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(POSTFX);
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        m_Device->CreateBuffer(&bd, nullptr, m_PostBuffer.GetAddressOf());
    }

    // --- 本物の影: 太陽から見た深度を描く画像(シャドウマップ) ---
    {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = kShadowMapSize;
        desc.Height = kShadowMapSize;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        m_Device->CreateTexture2D(&desc, nullptr, m_ShadowTex.GetAddressOf());

        D3D11_DEPTH_STENCIL_VIEW_DESC dsv{};
        dsv.Format = DXGI_FORMAT_D32_FLOAT;
        dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        m_Device->CreateDepthStencilView(m_ShadowTex.Get(), &dsv, m_ShadowDSV.GetAddressOf());

        D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels = 1;
        m_Device->CreateShaderResourceView(m_ShadowTex.Get(), &srv, m_ShadowSRV.GetAddressOf());

        // 深度を比べて読むサンプラー(周りとなめらかに混ぜる。範囲の外は日なた扱い)
        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
        sd.BorderColor[0] = sd.BorderColor[1] = sd.BorderColor[2] = sd.BorderColor[3] = 1.0f;
        sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        m_Device->CreateSamplerState(&sd, m_ShadowSampler.GetAddressOf());

        // シャドウマップを描く時は、面の傾きに合わせて深度を少し奥へずらす(自分自身の影でまだらになるのを防ぐ)。両面とも描く
        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = TRUE;
        rd.SlopeScaledDepthBias = 1.5f;
        m_Device->CreateRasterizerState(&rd, m_ShadowRaster.GetAddressOf());

        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = sizeof(SHADOWSETTINGS);
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        m_Device->CreateBuffer(&bd, nullptr, m_ShadowBuffer.GetAddressOf());
        m_Shadow.Texel = 1.0f / static_cast<float>(kShadowMapSize);
        m_Shadow.Bias = 0.0004f;
        UploadShadow();
    }
}

void Renderer::UploadShadow()
{
    if (!m_ShadowBuffer) return;
    SHADOWSETTINGS s = m_Shadow;
    s.LightViewProj = m_Shadow.LightViewProj.Transpose();  // 他の行列と同じく、転置して送る
    m_DeviceContext->UpdateSubresource(m_ShadowBuffer.Get(), 0, nullptr, &s, 0, 0);
    m_DeviceContext->PSSetConstantBuffers(8, 1, m_ShadowBuffer.GetAddressOf());
}

void Renderer::SetCameraDepthInfo(float nearPlane, float farPlane, float fovYRadians)
{
    m_PostFx.Near = nearPlane;
    m_PostFx.Far = farPlane;
    // 1ピクセルぶんの視野の角度(縦の視野の広さを、画面の高さのピクセル数で割った大きさ)
    m_PostFx.PixelAngle = 2.0f * std::tan(fovYRadians * 0.5f) / std::max(1.0f, m_PostFx.Height);
}

void Renderer::BeginShadowPass(const Matrix4x4& lightView, const Matrix4x4& lightProj)
{
    // シャドウマップを画像として読んでいたら外す(深度として描く物と、同時に読む物にはできない)
    ID3D11ShaderResourceView* none = nullptr;
    m_DeviceContext->PSSetShaderResources(1, 1, &none);

    m_DeviceContext->OMSetRenderTargets(0, nullptr, m_ShadowDSV.Get());
    m_DeviceContext->ClearDepthStencilView(m_ShadowDSV.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<FLOAT>(kShadowMapSize);
    vp.Height = static_cast<FLOAT>(kShadowMapSize);
    vp.MaxDepth = 1.0f;
    m_DeviceContext->RSSetViewports(1, &vp);
    m_DeviceContext->RSSetState(m_ShadowRaster.Get());
    m_DeviceContext->OMSetDepthStencilState(m_DepthStateEnable.Get(), 0);

    Matrix4x4 view = lightView;
    Matrix4x4 proj = lightProj;
    SetViewMatrix(&view);
    SetProjectionMatrix(&proj);
    m_Shadow.LightViewProj = lightView * lightProj;
}

void Renderer::EndShadowPass()
{
    // 場面の画像へ戻し、描いたシャドウマップを、場面を描くシェーダーから読めるようにする
    m_DeviceContext->OMSetRenderTargets(1, m_SceneRTV.GetAddressOf(), m_DepthStencilView.Get());
    D3D11_VIEWPORT vp{};
    vp.Width = m_PostFx.Width;
    vp.Height = m_PostFx.Height;
    vp.MaxDepth = 1.0f;
    m_DeviceContext->RSSetViewports(1, &vp);
    SetCullMode(D3D11_CULL_BACK);

    m_Shadow.Enable = m_ShadowsWanted ? 1.0f : 0.0f;
    UploadShadow();
    m_DeviceContext->PSSetShaderResources(1, 1, m_ShadowSRV.GetAddressOf());
    m_DeviceContext->PSSetSamplers(1, 1, m_ShadowSampler.GetAddressOf());
}

void Renderer::PostProcess()
{
    // 1) MSAAの画像を、1枚の画像にまとめる(ふちのなめらかさはここで決まる)
    if (m_SampleCount > 1)
    {
        m_DeviceContext->ResolveSubresource(m_ResolvedTex.Get(), 0, m_SceneColorTex.Get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
    }
    else
    {
        m_DeviceContext->CopyResource(m_ResolvedTex.Get(), m_SceneColorTex.Get());
    }

    // 2) 画面(スワップチェーンの裏バッファ)へ、輪郭線を足しながら写す。この後のImGuiも画面に直接描く
    m_DeviceContext->OMSetRenderTargets(1, m_RenderTargetView.GetAddressOf(), nullptr);
    if (!m_PostVS || !m_PostPS)
    {
        // 仕上げのシェーダーが無い時は、そのまま写す(同じ大きさ・同じ形式なので丸ごと写せる)
        ComPtr<ID3D11Resource> backBuffer;
        m_RenderTargetView->GetResource(backBuffer.GetAddressOf());
        m_DeviceContext->CopyResource(backBuffer.Get(), m_ResolvedTex.Get());
        return;
    }

    POSTFX fx = m_PostFx;
    if (!m_SceneDepthSRV) fx.OutlineEnable = 0.0f;  // MSAAが使えず深度を読めない時は輪郭線なし
    m_DeviceContext->UpdateSubresource(m_PostBuffer.Get(), 0, nullptr, &fx, 0, 0);
    m_DeviceContext->PSSetConstantBuffers(9, 1, m_PostBuffer.GetAddressOf());

    ID3D11ShaderResourceView* srvs[2] = { m_ResolvedSRV.Get(), m_SceneDepthSRV.Get() };
    m_DeviceContext->PSSetShaderResources(0, 2, srvs);
    m_DeviceContext->IASetInputLayout(nullptr);
    m_DeviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_DeviceContext->VSSetShader(m_PostVS.Get(), nullptr, 0);
    m_DeviceContext->GSSetShader(nullptr, nullptr, 0);
    m_DeviceContext->PSSetShader(m_PostPS.Get(), nullptr, 0);
    SetBlendState(BS_NONE);
    m_DeviceContext->OMSetDepthStencilState(m_DepthStateDisable.Get(), 0);
    SetCullMode(D3D11_CULL_NONE);
    m_DeviceContext->Draw(3, 0);

    // 後片付け: 読んでいた画像を外し(次のフレームで深度として描くため)、いつもの設定へ戻す
    ID3D11ShaderResourceView* none[2] = { nullptr, nullptr };
    m_DeviceContext->PSSetShaderResources(0, 2, none);
    m_DeviceContext->OMSetDepthStencilState(m_DepthStateEnable.Get(), 0);
    SetBlendState(BS_ALPHABLEND);
    SetCullMode(D3D11_CULL_BACK);
}

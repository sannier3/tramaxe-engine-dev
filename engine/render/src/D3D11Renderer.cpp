// Direct3D 11 renderer.
//
// Frame:  build instance lists (CPU, frustum-culled per view, one upload)
//         -> shadow map (depth only, light frustum)
//         -> main view into an HDR target (grid, instanced boxes/spheres, sphere impostors)
//         -> optional inset view into its own HDR target, composited into the main one
//         -> tone mapping into the sRGB back buffer -> Direct2D HUD -> Present (flip model).
#include <tramaxe/render/Renderer.hpp>
#include "Shaders.hpp"

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_5.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <DirectXMath.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace tramaxe {
namespace {

constexpr UINT insetWidth = 512;
constexpr UINT insetHeight = 420;
constexpr UINT shadowMapSize = 2048;
constexpr DXGI_FORMAT hdrFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DXGI_FORMAT depthFormat = DXGI_FORMAT_D32_FLOAT;

void check(HRESULT hr, const char* context) {
    if(SUCCEEDED(hr)) return;
    std::ostringstream stream;
    stream << context << " failed: HRESULT 0x" << std::hex << static_cast<unsigned>(hr);
    throw std::runtime_error(stream.str());
}

struct Vertex { XMFLOAT3 position; XMFLOAT3 normal; };

// Per-instance data, 64 bytes. Matches the INST_* inputs of the shaders.
struct Instance {
    XMFLOAT4 rotation;          // unit quaternion
    XMFLOAT3 position; float emission;
    XMFLOAT3 scale; float reserved0;
    XMFLOAT3 color; float reserved1; // linear albedo
};
static_assert(sizeof(Instance) == 64);

struct alignas(16) FrameConstants {
    XMFLOAT4X4 viewProj;
    XMFLOAT4X4 lightViewProj;
    XMFLOAT4 cameraTime;
    XMFLOAT4 sunDirection;
    XMFLOAT4 sunColor;
    XMFLOAT4 skyAmbient;
    XMFLOAT4 groundAmbient;
    XMFLOAT4 gridFocus;
};
static_assert(sizeof(FrameConstants) % 16 == 0);

struct Mesh {
    ComPtr<ID3D11Buffer> vb;
    ComPtr<ID3D11Buffer> ib;
    UINT indexCount = 0;
};

// Ranges inside the per-frame instance buffer for one view.
struct Batch {
    UINT boxStart = 0, boxCount = 0;
    UINT sphereMeshStart = 0, sphereMeshCount = 0; // contiguous with impostors (shadow pass)
    UINT impostorStart = 0, impostorCount = 0;
    UINT culled = 0;
};

struct Frustum {
    std::array<XMFLOAT4, 6> planes{};
    // Gribb-Hartmann extraction for row-vector matrices (clip = v * M), D3D depth 0..1.
    explicit Frustum(const XMFLOAT4X4& m) {
        const auto col = [&](int c) {
            return XMFLOAT4(m.m[0][c], m.m[1][c], m.m[2][c], m.m[3][c]);
        };
        const XMFLOAT4 c0 = col(0), c1 = col(1), c2 = col(2), c3 = col(3);
        const auto add = [](XMFLOAT4 a, XMFLOAT4 b, float s) {
            return XMFLOAT4(a.x + b.x * s, a.y + b.y * s, a.z + b.z * s, a.w + b.w * s);
        };
        planes = {add(c3, c0, 1), add(c3, c0, -1), add(c3, c1, 1), add(c3, c1, -1), c2, add(c3, c2, -1)};
        for(auto& p : planes) {
            const float length = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            if(length > 0.0f) { p.x /= length; p.y /= length; p.z /= length; p.w /= length; }
        }
    }
    [[nodiscard]] bool visible(Vec3 center, float radius) const {
        for(const auto& p : planes)
            if(p.x * center.x + p.y * center.y + p.z * center.z + p.w < -radius) return false;
        return true;
    }
};

float srgbToLinearExact(float c) {
    c = std::clamp(c, 0.0f, 1.0f);
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

// sRGB -> linear through a 1025-entry table with linear interpolation (max error < 1e-4):
// avoids three pow() per object per frame.
const std::array<float, 1025> srgbTable = [] {
    std::array<float, 1025> table{};
    for(std::size_t i = 0; i < table.size(); ++i) table[i] = srgbToLinearExact(float(i) / 1024.0f);
    return table;
}();

float srgbToLinear(float c) {
    const float x = std::clamp(c, 0.0f, 1.0f) * 1024.0f;
    const auto i = std::min(std::size_t(x), std::size_t(1023));
    const float f = x - float(i);
    return srgbTable[i] + (srgbTable[i + 1] - srgbTable[i]) * f;
}

Instance makeInstance(const EntityDef& e) {
    const Quat q = e.transform.rotation.unit();
    Instance instance{};
    instance.rotation = {q.x, q.y, q.z, q.w};
    instance.position = {e.transform.position.x, e.transform.position.y, e.transform.position.z};
    instance.emission = e.material.emission;
    instance.scale = {e.transform.scale.x, e.transform.scale.y, e.transform.scale.z};
    instance.color = {srgbToLinear(e.material.color.x), srgbToLinear(e.material.color.y),
                      srgbToLinear(e.material.color.z)};
    return instance;
}

float boundingRadius(const EntityDef& e) {
    const Vec3 s = e.transform.scale;
    if(e.primitive == Primitive::Sphere) return 0.5f * std::max({std::abs(s.x), std::abs(s.y), std::abs(s.z)});
    return 0.5f * std::sqrt(s.x * s.x + s.y * s.y + s.z * s.z);
}

bool uniformScale(Vec3 s) {
    const float tolerance = 1e-4f * std::max({std::abs(s.x), std::abs(s.y), std::abs(s.z), 1e-6f});
    return std::abs(s.x - s.y) <= tolerance && std::abs(s.x - s.z) <= tolerance;
}

XMVECTOR load(Vec3 v) { return XMVectorSet(v.x, v.y, v.z, 0); }

enum class Kind : std::uint8_t { Box, UniformSphere, Sphere };

// One entity converted once per frame, then referenced by every view that sees it.
struct Prepared {
    Instance instance;
    Vec3 center;
    float radius;
    Kind kind;
    std::uint8_t mask;
};

} // namespace

struct Renderer::Impl {
    HWND window = nullptr;
    UINT width = 0;
    UINT height = 0;
    std::wstring adapter = L"Unknown GPU";
    bool tearingSupported = false;
    UINT swapChainFlags = 0;
    RenderStats stats{};

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> swapChain;
    ComPtr<ID3D11RenderTargetView> backBuffer; // sRGB view of the swap chain buffer

    // Main HDR target + depth
    ComPtr<ID3D11Texture2D> hdrTexture;
    ComPtr<ID3D11RenderTargetView> hdrTarget;
    ComPtr<ID3D11ShaderResourceView> hdrResource;
    ComPtr<ID3D11DepthStencilView> mainDepth;
    // Inset HDR target + depth
    ComPtr<ID3D11RenderTargetView> insetTarget;
    ComPtr<ID3D11ShaderResourceView> insetResource;
    ComPtr<ID3D11DepthStencilView> insetDepth;
    // Shadow map
    ComPtr<ID3D11DepthStencilView> shadowDepth;
    ComPtr<ID3D11ShaderResourceView> shadowResource;

    ComPtr<ID3D11VertexShader> vsObject, vsShadow, vsImpostor, vsGrid, vsFullscreen;
    ComPtr<ID3D11PixelShader> psObject, psImpostor, psGrid, psComposite, psTonemap;
    ComPtr<ID3D11InputLayout> meshLayout, impostorLayout, gridLayout;
    ComPtr<ID3D11RasterizerState> solidRaster, shadowRaster;
    ComPtr<ID3D11DepthStencilState> depthTest, depthOff;
    ComPtr<ID3D11SamplerState> shadowSampler, linearSampler;
    ComPtr<ID3D11Buffer> frameBuffer;
    ComPtr<ID3D11Buffer> instanceBuffer;
    UINT instanceCapacity = 0;
    Mesh gridMesh, boxMesh, sphereMesh;

    ComPtr<ID2D1Factory> d2dFactory;
    ComPtr<IDWriteFactory> writeFactory;
    ComPtr<IDWriteTextFormat> textFormat;
    ComPtr<ID2D1RenderTarget> overlay;
    ComPtr<ID2D1SolidColorBrush> textBrush, panelBrush;

    // CPU staging, reused every frame
    std::vector<Prepared> prepared;            // every entity, converted once
    std::vector<std::uint32_t> uploadOrder;    // indices into `prepared`, in instance-buffer order
    std::vector<std::uint32_t> scratchBoxes, scratchSphereMeshes, scratchImpostors;

    // ------------------------------------------------------------------ initialization
    void initialize(HWND hwnd) {
        if(!hwnd) throw std::invalid_argument("Renderer::initialize requires a valid HWND");
        if(device) throw std::runtime_error("Renderer::initialize called twice");
        window = hwnd;
        RECT client{};
        GetClientRect(window, &client);
        width = UINT(std::max(1L, client.right - client.left));
        height = UINT(std::max(1L, client.bottom - client.top));

        createDevice();
        createSwapChain();
        createText();
        createSizeDependentTargets();
        createInsetTargets();
        createShadowMap();
        createShaders();
        createStates();
        createGeometry();

        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(FrameConstants);
        cb.Usage = D3D11_USAGE_DYNAMIC;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        check(device->CreateBuffer(&cb, nullptr, frameBuffer.GetAddressOf()), "CreateBuffer frame constants");
    }

    void createDevice() {
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(TRAMAXE_D3D_DEBUG)
        flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
            UINT(std::size(levels)), D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf());
        if(hr == E_INVALIDARG) // Windows 7-era runtimes do not know feature level 11_1
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels + 1, 1,
                D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf());
#if defined(TRAMAXE_D3D_DEBUG)
        if(FAILED(hr)) { // debug layer not installed ("Graphics Tools" optional feature)
            flags &= ~D3D11_CREATE_DEVICE_DEBUG;
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels + 1, 1,
                D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf());
        }
#endif
        check(hr, "D3D11CreateDevice");
    }

    void createSwapChain() {
        ComPtr<IDXGIDevice> dxgiDevice;
        check(device.As(&dxgiDevice), "IDXGIDevice");
        ComPtr<IDXGIAdapter> dxgiAdapter;
        check(dxgiDevice->GetAdapter(dxgiAdapter.GetAddressOf()), "GetAdapter");
        DXGI_ADAPTER_DESC desc{};
        if(SUCCEEDED(dxgiAdapter->GetDesc(&desc))) adapter = desc.Description;
        ComPtr<IDXGIFactory2> factory;
        check(dxgiAdapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf())), "IDXGIFactory2");

        ComPtr<IDXGIFactory5> factory5;
        if(SUCCEEDED(factory.As(&factory5))) {
            BOOL allow = FALSE;
            if(SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow))))
                tearingSupported = allow == TRUE;
        }
        swapChainFlags = tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;

        DXGI_SWAP_CHAIN_DESC1 sc{};
        sc.Width = width;
        sc.Height = height;
        sc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; // flip model: sRGB is applied by the render target view
        sc.SampleDesc.Count = 1;
        sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.BufferCount = 2;
        sc.Scaling = DXGI_SCALING_STRETCH;
        sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        sc.Flags = swapChainFlags;
        check(factory->CreateSwapChainForHwnd(device.Get(), window, &sc, nullptr, nullptr,
            swapChain.GetAddressOf()), "CreateSwapChainForHwnd");
        // Exclusive fullscreen is not supported; keep Alt+Enter from switching to it.
        factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    }

    void createText() {
        check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory.GetAddressOf()), "D2D1CreateFactory");
        check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(writeFactory.GetAddressOf())), "DWriteCreateFactory");
        check(writeFactory->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 17.0f, L"fr-FR",
            textFormat.GetAddressOf()), "CreateTextFormat");
        textFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }

    void createColorTarget(UINT w, UINT h, ComPtr<ID3D11RenderTargetView>& rtv,
                           ComPtr<ID3D11ShaderResourceView>& srv, ComPtr<ID3D11Texture2D>* keep = nullptr) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w; desc.Height = h; desc.MipLevels = 1; desc.ArraySize = 1;
        desc.Format = hdrFormat;
        desc.SampleDesc.Count = 1;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> texture;
        check(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()), "Create HDR texture");
        check(device->CreateRenderTargetView(texture.Get(), nullptr, rtv.GetAddressOf()), "HDR RTV");
        check(device->CreateShaderResourceView(texture.Get(), nullptr, srv.GetAddressOf()), "HDR SRV");
        if(keep) *keep = texture;
    }

    void createDepth(UINT w, UINT h, ComPtr<ID3D11DepthStencilView>& dsv) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w; desc.Height = h; desc.MipLevels = 1; desc.ArraySize = 1;
        desc.Format = depthFormat;
        desc.SampleDesc.Count = 1;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        ComPtr<ID3D11Texture2D> texture;
        check(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()), "Create depth texture");
        check(device->CreateDepthStencilView(texture.Get(), nullptr, dsv.GetAddressOf()), "Create DSV");
    }

    void createSizeDependentTargets() {
        ComPtr<ID3D11Texture2D> buffer;
        check(swapChain->GetBuffer(0, IID_PPV_ARGS(buffer.GetAddressOf())), "GetBuffer");
        D3D11_RENDER_TARGET_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        view.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        check(device->CreateRenderTargetView(buffer.Get(), &view, backBuffer.GetAddressOf()), "Back buffer RTV");
        createColorTarget(width, height, hdrTarget, hdrResource, &hdrTexture);
        createDepth(width, height, mainDepth);
        createOverlay();
    }

    void releaseSizeDependentTargets() {
        overlay.Reset(); textBrush.Reset(); panelBrush.Reset();
        backBuffer.Reset();
        hdrTarget.Reset(); hdrResource.Reset(); hdrTexture.Reset();
        mainDepth.Reset();
    }

    void createOverlay() {
        overlay.Reset(); textBrush.Reset(); panelBrush.Reset();
        ComPtr<IDXGISurface> surface;
        check(swapChain->GetBuffer(0, IID_PPV_ARGS(surface.GetAddressOf())), "GetBuffer DXGI surface");
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_PREMULTIPLIED));
        check(d2dFactory->CreateDxgiSurfaceRenderTarget(surface.Get(), &props, overlay.GetAddressOf()),
            "CreateDxgiSurfaceRenderTarget");
        check(overlay->CreateSolidColorBrush(D2D1::ColorF(0.82f, 0.96f, 1.0f, 1.0f),
            textBrush.GetAddressOf()), "Create text brush");
        check(overlay->CreateSolidColorBrush(D2D1::ColorF(0.006f, 0.024f, 0.064f, 0.82f),
            panelBrush.GetAddressOf()), "Create panel brush");
    }

    void createInsetTargets() {
        createColorTarget(insetWidth, insetHeight, insetTarget, insetResource);
        createDepth(insetWidth, insetHeight, insetDepth);
    }

    void createShadowMap() {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = desc.Height = shadowMapSize;
        desc.MipLevels = 1; desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R32_TYPELESS;
        desc.SampleDesc.Count = 1;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> texture;
        check(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()), "Shadow map texture");
        D3D11_DEPTH_STENCIL_VIEW_DESC dsv{};
        dsv.Format = DXGI_FORMAT_D32_FLOAT;
        dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        check(device->CreateDepthStencilView(texture.Get(), &dsv, shadowDepth.GetAddressOf()), "Shadow DSV");
        D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_FLOAT;
        srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels = 1;
        check(device->CreateShaderResourceView(texture.Get(), &srv, shadowResource.GetAddressOf()), "Shadow SRV");
    }

    ComPtr<ID3DBlob> compile(const char* entry, const char* profile) {
        ComPtr<ID3DBlob> code, errors;
        const HRESULT hr = D3DCompile(detail::shaderSource, std::strlen(detail::shaderSource),
            "TramaxeShaders", nullptr, nullptr, entry, profile,
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
            code.GetAddressOf(), errors.GetAddressOf());
        if(FAILED(hr)) {
            const std::string message = errors ? std::string(static_cast<const char*>(errors->GetBufferPointer()),
                errors->GetBufferSize()) : "Unknown HLSL error";
            throw std::runtime_error(std::string("Shader ") + entry + ": " + message);
        }
        return code;
    }

    void createShaders() {
        const auto vertex = [&](const char* entry, ComPtr<ID3D11VertexShader>& out) {
            auto blob = compile(entry, "vs_5_0");
            check(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
                out.GetAddressOf()), entry);
            return blob;
        };
        const auto pixel = [&](const char* entry, ComPtr<ID3D11PixelShader>& out) {
            auto blob = compile(entry, "ps_5_0");
            check(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
                out.GetAddressOf()), entry);
        };
        const auto objectBlob = vertex("VSObject", vsObject);
        vertex("VSShadow", vsShadow);
        const auto impostorBlob = vertex("VSImpostor", vsImpostor);
        const auto gridBlob = vertex("VSGrid", vsGrid);
        vertex("VSFullscreen", vsFullscreen);
        pixel("PSObject", psObject);
        pixel("PSImpostor", psImpostor);
        pixel("PSGrid", psGrid);
        pixel("PSComposite", psComposite);
        pixel("PSTonemap", psTonemap);

        const auto perInstance = [](const char* name, UINT slot, UINT offset) {
            return D3D11_INPUT_ELEMENT_DESC{name, 0, DXGI_FORMAT_R32G32B32A32_FLOAT, slot, offset,
                                            D3D11_INPUT_PER_INSTANCE_DATA, 1};
        };
        const D3D11_INPUT_ELEMENT_DESC meshElements[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, position), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, normal), D3D11_INPUT_PER_VERTEX_DATA, 0},
            perInstance("INST_ROT", 1, 0), perInstance("INST_POS", 1, 16),
            perInstance("INST_SCALE", 1, 32), perInstance("INST_COLOR", 1, 48),
        };
        check(device->CreateInputLayout(meshElements, UINT(std::size(meshElements)), objectBlob->GetBufferPointer(),
            objectBlob->GetBufferSize(), meshLayout.GetAddressOf()), "Mesh input layout");
        const D3D11_INPUT_ELEMENT_DESC impostorElements[] = {
            perInstance("INST_ROT", 0, 0), perInstance("INST_POS", 0, 16),
            perInstance("INST_SCALE", 0, 32), perInstance("INST_COLOR", 0, 48),
        };
        check(device->CreateInputLayout(impostorElements, UINT(std::size(impostorElements)),
            impostorBlob->GetBufferPointer(), impostorBlob->GetBufferSize(), impostorLayout.GetAddressOf()),
            "Impostor input layout");
        check(device->CreateInputLayout(meshElements, 2, gridBlob->GetBufferPointer(), gridBlob->GetBufferSize(),
            gridLayout.GetAddressOf()), "Grid input layout");
    }

    void createStates() {
        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = TRUE;
        check(device->CreateRasterizerState(&rs, solidRaster.GetAddressOf()), "Solid rasterizer");
        rs.DepthBias = 600;
        rs.SlopeScaledDepthBias = 2.0f;
        rs.DepthBiasClamp = 0.0f;
        rs.DepthClipEnable = FALSE; // casters behind the light frustum's near plane still cast
        check(device->CreateRasterizerState(&rs, shadowRaster.GetAddressOf()), "Shadow rasterizer");

        D3D11_DEPTH_STENCIL_DESC ds{};
        ds.DepthEnable = TRUE;
        ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        ds.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        check(device->CreateDepthStencilState(&ds, depthTest.GetAddressOf()), "Depth test state");
        ds.DepthEnable = FALSE;
        ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        check(device->CreateDepthStencilState(&ds, depthOff.GetAddressOf()), "Depth off state");

        D3D11_SAMPLER_DESC ss{};
        ss.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        ss.AddressU = ss.AddressV = ss.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
        ss.BorderColor[0] = ss.BorderColor[1] = ss.BorderColor[2] = ss.BorderColor[3] = 1.0f;
        ss.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        ss.MaxLOD = D3D11_FLOAT32_MAX;
        check(device->CreateSamplerState(&ss, shadowSampler.GetAddressOf()), "Shadow sampler");
        ss = {};
        ss.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        ss.AddressU = ss.AddressV = ss.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        ss.MaxLOD = D3D11_FLOAT32_MAX;
        check(device->CreateSamplerState(&ss, linearSampler.GetAddressOf()), "Linear sampler");
    }

    void makeMesh(const std::vector<Vertex>& vertices, const std::vector<std::uint32_t>& indices, Mesh& out) {
        if(vertices.empty() || indices.empty()) throw std::invalid_argument("Mesh must not be empty");
        D3D11_BUFFER_DESC vb{};
        vb.ByteWidth = UINT(vertices.size() * sizeof(Vertex));
        vb.Usage = D3D11_USAGE_IMMUTABLE;
        vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vi{};
        vi.pSysMem = vertices.data();
        check(device->CreateBuffer(&vb, &vi, out.vb.GetAddressOf()), "Mesh vertex buffer");
        D3D11_BUFFER_DESC ib{};
        ib.ByteWidth = UINT(indices.size() * sizeof(std::uint32_t));
        ib.Usage = D3D11_USAGE_IMMUTABLE;
        ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA ii{};
        ii.pSysMem = indices.data();
        check(device->CreateBuffer(&ib, &ii, out.ib.GetAddressOf()), "Mesh index buffer");
        out.indexCount = UINT(indices.size());
    }

    void createGeometry() {
        constexpr float ext = 1350.0f;
        const std::vector<Vertex> ground = {
            {{-ext, 0, -ext}, {0, 1, 0}}, {{-ext, 0, ext}, {0, 1, 0}},
            {{ext, 0, -ext}, {0, 1, 0}}, {{ext, 0, ext}, {0, 1, 0}}};
        makeMesh(ground, {0, 1, 2, 2, 1, 3}, gridMesh);

        std::vector<Vertex> cube;
        std::vector<std::uint32_t> cubeIndices;
        const auto face = [&](XMFLOAT3 normal, std::array<XMFLOAT3, 4> positions) {
            const auto base = std::uint32_t(cube.size());
            for(const auto& pos : positions) cube.push_back({pos, normal});
            cubeIndices.insert(cubeIndices.end(), {base, base + 1, base + 2, base + 2, base + 1, base + 3});
        };
        face({0, 0, 1}, {{{-.5f, -.5f, .5f}, {-.5f, .5f, .5f}, {.5f, -.5f, .5f}, {.5f, .5f, .5f}}});
        face({0, 0, -1}, {{{.5f, -.5f, -.5f}, {.5f, .5f, -.5f}, {-.5f, -.5f, -.5f}, {-.5f, .5f, -.5f}}});
        face({1, 0, 0}, {{{.5f, -.5f, .5f}, {.5f, .5f, .5f}, {.5f, -.5f, -.5f}, {.5f, .5f, -.5f}}});
        face({-1, 0, 0}, {{{-.5f, -.5f, -.5f}, {-.5f, .5f, -.5f}, {-.5f, -.5f, .5f}, {-.5f, .5f, .5f}}});
        face({0, 1, 0}, {{{-.5f, .5f, .5f}, {-.5f, .5f, -.5f}, {.5f, .5f, .5f}, {.5f, .5f, -.5f}}});
        face({0, -1, 0}, {{{-.5f, -.5f, -.5f}, {-.5f, -.5f, .5f}, {.5f, -.5f, -.5f}, {.5f, -.5f, .5f}}});
        makeMesh(cube, cubeIndices, boxMesh);

        constexpr int slices = 24, stacks = 12;
        std::vector<Vertex> ball;
        std::vector<std::uint32_t> ballIndices;
        for(int y = 0; y <= stacks; ++y) {
            const float phi = pi * float(y) / float(stacks);
            for(int x = 0; x <= slices; ++x) {
                const float theta = 2 * pi * float(x) / float(slices);
                const XMFLOAT3 n{std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta)};
                ball.push_back({{n.x * 0.5f, n.y * 0.5f, n.z * 0.5f}, n});
            }
        }
        for(int y = 0; y < stacks; ++y)
            for(int x = 0; x < slices; ++x) {
                const std::uint32_t a = std::uint32_t(y * (slices + 1) + x), b = a + 1, c = a + slices + 1, d = c + 1;
                ballIndices.insert(ballIndices.end(), {a, c, b, b, c, d});
            }
        makeMesh(ball, ballIndices, sphereMesh);
    }

    // ------------------------------------------------------------------ per frame
    void resize(int newWidth, int newHeight) {
        if(!device || newWidth <= 0 || newHeight <= 0) return;
        if(width == UINT(newWidth) && height == UINT(newHeight)) return;
        context->OMSetRenderTargets(0, nullptr, nullptr);
        releaseSizeDependentTargets();
        context->Flush();
        width = UINT(newWidth);
        height = UINT(newHeight);
        check(swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, swapChainFlags), "ResizeBuffers");
        createSizeDependentTargets();
    }

    void prepare(const Scene& scene) {
        prepared.clear();
        prepared.reserve(scene.size());
        for(const auto& entity : scene.entities()) {
            const EntityDef& e = entity.definition;
            Prepared p;
            p.instance = makeInstance(e);
            p.center = e.transform.position;
            p.radius = boundingRadius(e);
            p.kind = e.primitive == Primitive::Box ? Kind::Box
                   : uniformScale(e.transform.scale) ? Kind::UniformSphere : Kind::Sphere;
            p.mask = static_cast<std::uint8_t>(e.visibility);
            prepared.push_back(p);
        }
    }

    // Appends the visible entities of one view to the upload order and returns their ranges.
    Batch buildBatch(const Frustum& frustum, int viewBit, bool allowImpostors) {
        scratchBoxes.clear();
        scratchSphereMeshes.clear();
        scratchImpostors.clear();
        Batch batch{};
        for(std::uint32_t i = 0; i < std::uint32_t(prepared.size()); ++i) {
            const Prepared& p = prepared[i];
            if((p.mask & viewBit) == 0) continue;
            if(!frustum.visible(p.center, p.radius)) { ++batch.culled; continue; }
            if(p.kind == Kind::Box) scratchBoxes.push_back(i);
            else if(allowImpostors && p.kind == Kind::UniformSphere) scratchImpostors.push_back(i);
            else scratchSphereMeshes.push_back(i);
        }
        const auto append = [&](const std::vector<std::uint32_t>& source, UINT& start, UINT& count) {
            start = UINT(uploadOrder.size());
            count = UINT(source.size());
            uploadOrder.insert(uploadOrder.end(), source.begin(), source.end());
        };
        append(scratchBoxes, batch.boxStart, batch.boxCount);
        append(scratchSphereMeshes, batch.sphereMeshStart, batch.sphereMeshCount);
        append(scratchImpostors, batch.impostorStart, batch.impostorCount);
        return batch;
    }

    // Writes the instances straight into the mapped GPU buffer (no intermediate copy).
    void uploadInstances() {
        if(uploadOrder.empty()) return;
        if(uploadOrder.size() > instanceCapacity) {
            instanceCapacity = std::max<UINT>(UINT(uploadOrder.size() + uploadOrder.size() / 2), 1024);
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = UINT(instanceCapacity * sizeof(Instance));
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            instanceBuffer.Reset();
            check(device->CreateBuffer(&desc, nullptr, instanceBuffer.GetAddressOf()), "Instance buffer");
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context->Map(instanceBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "Map instances");
        auto* destination = static_cast<Instance*>(mapped.pData);
        for(std::size_t k = 0; k < uploadOrder.size(); ++k) destination[k] = prepared[uploadOrder[k]].instance;
        context->Unmap(instanceBuffer.Get(), 0);
    }

    void setFrameConstants(const FrameConstants& data) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context->Map(frameBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "Map frame constants");
        std::memcpy(mapped.pData, &data, sizeof(data));
        context->Unmap(frameBuffer.Get(), 0);
    }

    static XMMATRIX cameraViewProj(const Camera& camera, float aspect) {
        Vec3 forward = camera.target - camera.eye;
        if(dot(forward, forward) < 1e-10f) forward = {0, 0, 1};
        const Vec3 up = std::abs(normalized(forward).y) > 0.999f ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
        const XMMATRIX view = XMMatrixLookToLH(load(camera.eye), load(forward), load(up));
        const XMMATRIX projection = XMMatrixPerspectiveFovLH(camera.fovYRadians, aspect,
            camera.nearPlane, camera.farPlane);
        return view * projection;
    }

    // Orthographic light frustum around the camera, snapped to shadow texels so that
    // shadows do not shimmer when the camera moves.
    static XMMATRIX lightViewProj(const Camera& camera, const RenderOptions& options, float& texelMeters) {
        const float radius = std::max(options.shadows.distance, 1.0f) * 0.5f;
        const Vec3 lightDir = normalized(options.lighting.sunDirection, {0, -1, 0});
        const Vec3 forward = normalized(camera.target - camera.eye, {0, 0, 1});
        const Vec3 center = camera.eye + forward * radius;
        const Vec3 up = std::abs(lightDir.y) > 0.99f ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
        const XMMATRIX view = XMMatrixLookToLH(XMVectorZero(), load(lightDir), load(up));
        XMFLOAT3 c;
        XMStoreFloat3(&c, XMVector3TransformCoord(load(center), view));
        texelMeters = 2.0f * radius / float(shadowMapSize);
        c.x = std::floor(c.x / texelMeters) * texelMeters;
        c.y = std::floor(c.y / texelMeters) * texelMeters;
        const float depthRange = radius + 150.0f;
        const XMMATRIX projection = XMMatrixOrthographicOffCenterLH(c.x - radius, c.x + radius,
            c.y - radius, c.y + radius, c.z - depthRange, c.z + depthRange);
        return view * projection;
    }

    FrameConstants frameConstants(const XMMATRIX& viewProj, const XMMATRIX& light, float texelMeters,
                                  const Camera& camera, const RenderOptions& options) const {
        const Lighting& l = options.lighting;
        const Vec3 sunDir = normalized(l.sunDirection, {0, -1, 0});
        FrameConstants f{};
        XMStoreFloat4x4(&f.viewProj, viewProj);
        XMStoreFloat4x4(&f.lightViewProj, light);
        f.cameraTime = {camera.eye.x, camera.eye.y, camera.eye.z, options.timeSeconds};
        f.sunDirection = {sunDir.x, sunDir.y, sunDir.z, l.sunIntensity};
        f.sunColor = {l.sunColor.x, l.sunColor.y, l.sunColor.z, options.shadows.enabled ? 1.0f : 0.0f};
        f.skyAmbient = {l.skyAmbient.x, l.skyAmbient.y, l.skyAmbient.z, l.exposure};
        f.groundAmbient = {l.groundAmbient.x, l.groundAmbient.y, l.groundAmbient.z, texelMeters};
        f.gridFocus = {options.gridFocus.x, options.gridFocus.y, options.gridFocus.z, 0};
        return f;
    }

    void drawIndexed(const Mesh& mesh, UINT instanceStart, UINT instanceCount) {
        if(instanceCount == 0) return;
        ID3D11Buffer* buffers[] = {mesh.vb.Get(), instanceBuffer.Get()};
        const UINT strides[] = {sizeof(Vertex), sizeof(Instance)};
        const UINT offsets[] = {0, 0};
        context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
        context->IASetIndexBuffer(mesh.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
        context->DrawIndexedInstanced(mesh.indexCount, instanceCount, 0, 0, instanceStart);
        ++stats.drawCalls;
        stats.triangles += std::uint64_t(mesh.indexCount / 3) * instanceCount;
    }

    void setViewport(float w, float h, float x = 0, float y = 0) {
        D3D11_VIEWPORT vp{};
        vp.TopLeftX = x; vp.TopLeftY = y;
        vp.Width = w; vp.Height = h;
        vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
        context->RSSetViewports(1, &vp);
    }

    void unbindResources() {
        ID3D11ShaderResourceView* none[2] = {nullptr, nullptr};
        context->PSSetShaderResources(0, 2, none);
    }

    void shadowPass(const Batch& batch) {
        context->OMSetRenderTargets(0, nullptr, shadowDepth.Get());
        context->ClearDepthStencilView(shadowDepth.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        setViewport(float(shadowMapSize), float(shadowMapSize));
        context->RSSetState(shadowRaster.Get());
        context->OMSetDepthStencilState(depthTest.Get(), 0);
        context->IASetInputLayout(meshLayout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vsShadow.Get(), nullptr, 0);
        context->PSSetShader(nullptr, nullptr, 0);
        drawIndexed(boxMesh, batch.boxStart, batch.boxCount);
        drawIndexed(sphereMesh, batch.sphereMeshStart, batch.sphereMeshCount); // impostors not used here
    }

    void scenePass(ID3D11RenderTargetView* target, ID3D11DepthStencilView* depth, UINT w, UINT h,
                   const Batch& batch, bool drawGrid) {
        const float clear[] = {0.0004f, 0.0012f, 0.0030f, 1.0f};
        context->OMSetRenderTargets(1, &target, depth);
        context->ClearRenderTargetView(target, clear);
        context->ClearDepthStencilView(depth, D3D11_CLEAR_DEPTH, 1.0f, 0);
        setViewport(float(w), float(h));
        context->RSSetState(solidRaster.Get());
        context->OMSetDepthStencilState(depthTest.Get(), 0);
        ID3D11ShaderResourceView* shadow = shadowResource.Get();
        context->PSSetShaderResources(0, 1, &shadow);
        ID3D11SamplerState* samplers[] = {shadowSampler.Get(), linearSampler.Get()};
        context->PSSetSamplers(0, 2, samplers);

        // Opaque objects first, the large grid last: it is then mostly rejected by depth.
        context->IASetInputLayout(meshLayout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vsObject.Get(), nullptr, 0);
        context->PSSetShader(psObject.Get(), nullptr, 0);
        drawIndexed(boxMesh, batch.boxStart, batch.boxCount);
        drawIndexed(sphereMesh, batch.sphereMeshStart, batch.sphereMeshCount);

        if(batch.impostorCount > 0) {
            ID3D11Buffer* buffer = instanceBuffer.Get();
            const UINT stride = sizeof(Instance), offset = 0;
            context->IASetVertexBuffers(0, 1, &buffer, &stride, &offset);
            context->IASetInputLayout(impostorLayout.Get());
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            context->VSSetShader(vsImpostor.Get(), nullptr, 0);
            context->PSSetShader(psImpostor.Get(), nullptr, 0);
            context->DrawInstanced(4, batch.impostorCount, 0, batch.impostorStart);
            ++stats.drawCalls;
            stats.triangles += std::uint64_t(2) * batch.impostorCount;
        }

        if(drawGrid) {
            ID3D11Buffer* buffer = gridMesh.vb.Get();
            const UINT stride = sizeof(Vertex), offset = 0;
            context->IASetVertexBuffers(0, 1, &buffer, &stride, &offset);
            context->IASetIndexBuffer(gridMesh.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
            context->IASetInputLayout(gridLayout.Get());
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(vsGrid.Get(), nullptr, 0);
            context->PSSetShader(psGrid.Get(), nullptr, 0);
            context->DrawIndexed(gridMesh.indexCount, 0, 0);
            ++stats.drawCalls;
            stats.triangles += 2;
        }
        unbindResources();
    }

    void fullscreen(ID3D11PixelShader* shader, ID3D11ShaderResourceView* source) {
        context->OMSetDepthStencilState(depthOff.Get(), 0);
        context->RSSetState(solidRaster.Get());
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vsFullscreen.Get(), nullptr, 0);
        context->PSSetShader(shader, nullptr, 0);
        context->PSSetShaderResources(1, 1, &source);
        ID3D11SamplerState* sampler = linearSampler.Get();
        context->PSSetSamplers(1, 1, &sampler);
        context->Draw(3, 0);
        ++stats.drawCalls;
        unbindResources();
    }

    void compositeInset() {
        const float margin = 20.0f;
        const float maxW = std::max(80.0f, float(width) - margin * 2.0f);
        const float maxH = std::max(80.0f, float(height) - margin * 2.0f);
        float panelWidth = std::clamp(float(width) * 0.255f, 180.0f, 375.0f);
        panelWidth = std::min(panelWidth, maxW);
        panelWidth = std::min(panelWidth, maxH * float(insetWidth) / float(insetHeight));
        const float panelHeight = panelWidth * float(insetHeight) / float(insetWidth);
        ID3D11RenderTargetView* target = hdrTarget.Get();
        context->OMSetRenderTargets(1, &target, nullptr);
        setViewport(panelWidth, panelHeight, float(width) - margin - panelWidth, margin);
        fullscreen(psComposite.Get(), insetResource.Get());
    }

    void drawHud(const std::vector<std::wstring>& lines) {
        if(lines.empty() || !overlay) return;
        context->OMSetRenderTargets(0, nullptr, nullptr); // release the back buffer for Direct2D
        overlay->BeginDraw();
        const float panelHeight = 20.0f + float(lines.size()) * 24.0f;
        overlay->FillRectangle(D2D1::RectF(14, 14, 610, panelHeight + 14.0f), panelBrush.Get());
        float y = 20.0f;
        for(const auto& line : lines) {
            overlay->DrawText(line.c_str(), UINT32(line.length()), textFormat.Get(),
                D2D1::RectF(25, y, 605, y + 24), textBrush.Get());
            y += 24.0f;
        }
        const HRESULT result = overlay->EndDraw();
        if(result == D2DERR_RECREATE_TARGET) { createOverlay(); return; }
        check(result, "Overlay EndDraw");
    }

    void present(bool vsync) {
        const UINT flags = (!vsync && tearingSupported) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
        const HRESULT hr = swapChain->Present(vsync ? 1u : 0u, flags);
        if(hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            std::ostringstream stream;
            stream << "GPU device lost (driver reset or GPU removed), reason 0x" << std::hex
                   << static_cast<unsigned>(device->GetDeviceRemovedReason());
            throw std::runtime_error(stream.str());
        }
        check(hr, "Present");
    }

    void render(const Scene& scene, const Camera& mainCamera, const RenderOptions& options,
                const Camera* insetCamera) {
        if(!device) throw std::runtime_error("Renderer is not initialized");
        stats = {};
        using Clock = std::chrono::steady_clock;
        const auto msSince = [](Clock::time_point start) {
            return std::chrono::duration<float, std::milli>(Clock::now() - start).count();
        };
        const auto prepareStart = Clock::now();
        const bool impostors = options.spheres == SphereTechnique::Impostor;

        float texelMeters = 0.0f;
        const XMMATRIX light = lightViewProj(mainCamera, options, texelMeters);
        const XMMATRIX mainViewProj = cameraViewProj(mainCamera, float(width) / float(height));
        XMFLOAT4X4 lightMatrix, mainMatrix;
        XMStoreFloat4x4(&lightMatrix, light);
        XMStoreFloat4x4(&mainMatrix, mainViewProj);

        prepare(scene);
        uploadOrder.clear();
        Batch shadowBatch{};
        if(options.shadows.enabled)
            shadowBatch = buildBatch(Frustum(lightMatrix), int(ViewMask::Main), false);
        const Batch mainBatch = buildBatch(Frustum(mainMatrix), int(ViewMask::Main), impostors);
        Batch insetBatch{};
        XMMATRIX insetViewProj = XMMatrixIdentity();
        if(insetCamera) {
            insetViewProj = cameraViewProj(*insetCamera, float(insetWidth) / float(insetHeight));
            XMFLOAT4X4 insetMatrix;
            XMStoreFloat4x4(&insetMatrix, insetViewProj);
            insetBatch = buildBatch(Frustum(insetMatrix), int(ViewMask::Inset), impostors);
        }
        uploadInstances();
        stats.cpuPrepareMs = msSince(prepareStart);
        const auto submitStart = Clock::now();

        unbindResources();
        ID3D11Buffer* constants = frameBuffer.Get();
        context->VSSetConstantBuffers(0, 1, &constants);
        context->PSSetConstantBuffers(0, 1, &constants);

        const FrameConstants mainFrame = frameConstants(mainViewProj, light, texelMeters, mainCamera, options);
        if(options.shadows.enabled) {
            setFrameConstants(mainFrame);
            shadowPass(shadowBatch);
        } else {
            context->ClearDepthStencilView(shadowDepth.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        }
        if(insetCamera) {
            setFrameConstants(frameConstants(insetViewProj, light, texelMeters, *insetCamera, options));
            scenePass(insetTarget.Get(), insetDepth.Get(), insetWidth, insetHeight, insetBatch, options.drawGrid);
        }
        setFrameConstants(mainFrame);
        scenePass(hdrTarget.Get(), mainDepth.Get(), width, height, mainBatch, options.drawGrid);
        if(insetCamera) compositeInset();

        ID3D11RenderTargetView* target = backBuffer.Get();
        context->OMSetRenderTargets(1, &target, nullptr);
        setViewport(float(width), float(height));
        fullscreen(psTonemap.Get(), hdrResource.Get());

        if(options.showHud) drawHud(options.hudLines);
        stats.cpuSubmitMs = msSince(submitStart);
        const auto presentStart = Clock::now();
        present(options.vsync);
        stats.cpuPresentMs = msSince(presentStart);

        stats.instances = mainBatch.boxCount + mainBatch.sphereMeshCount + mainBatch.impostorCount;
        stats.impostors = mainBatch.impostorCount;
        stats.culled = mainBatch.culled;
        stats.shadowCasters = shadowBatch.boxCount + shadowBatch.sphereMeshCount;
    }
};

Renderer::Renderer() : impl_(std::make_unique<Impl>()) {}
Renderer::~Renderer() = default;
void Renderer::initialize(void* hwnd) { impl_->initialize(static_cast<HWND>(hwnd)); }
void Renderer::resize(int w, int h) { impl_->resize(w, h); }
void Renderer::render(const Scene& scene, const Camera& camera, const RenderOptions& options, const Camera* inset) {
    impl_->render(scene, camera, options, inset);
}
const RenderStats& Renderer::stats() const { return impl_->stats; }
std::wstring Renderer::adapterName() const { return impl_->adapter; }
int Renderer::width() const { return int(impl_->width); }
int Renderer::height() const { return int(impl_->height); }

} // namespace tramaxe

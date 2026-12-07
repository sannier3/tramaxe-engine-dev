#include <tramaxe/render/Renderer.hpp>
#include "Shaders.hpp"

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <DirectXMath.h>

#include <algorithm>
#include <array>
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
constexpr UINT insetWidth=512;
constexpr UINT insetHeight=420;
void check(HRESULT hr,const char* context) {
    if(SUCCEEDED(hr))return;
    std::ostringstream stream;
    stream<<context<<" failed: HRESULT 0x"<<std::hex<<static_cast<unsigned>(hr);
    throw std::runtime_error(stream.str());
}
struct Vertex { XMFLOAT3 position; XMFLOAT3 normal; };
struct alignas(16) Constants {
    XMFLOAT4X4 viewProj;
    XMFLOAT4X4 model;
    XMFLOAT4X4 normalModel;
    XMFLOAT4 materialColor;
    XMFLOAT4 cameraTime;
    XMFLOAT4 gridFocus;
};
static_assert(sizeof(Constants)%16==0);
struct Mesh {
    ComPtr<ID3D11Buffer> vb;
    ComPtr<ID3D11Buffer> ib;
    UINT indexCount=0;
};
XMVECTOR load(Vec3 value){return XMVectorSet(value.x,value.y,value.z,0);}
XMMATRIX modelMatrix(const Transform& t) {
    const Quat q=t.rotation.unit();
    const XMVECTOR rotation=XMVectorSet(q.x,q.y,q.z,q.w);
    return XMMatrixScaling(t.scale.x,t.scale.y,t.scale.z)
          *XMMatrixRotationQuaternion(rotation)
          *XMMatrixTranslation(t.position.x,t.position.y,t.position.z);
}
}

struct Renderer::Impl {
    HWND window=nullptr;
    UINT width=0;
    UINT height=0;
    std::wstring adapter=L"Unknown GPU";
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swapChain;
    ComPtr<ID3D11RenderTargetView> mainColor;
    ComPtr<ID3D11Texture2D> mainDepthTexture;
    ComPtr<ID3D11DepthStencilView> mainDepth;
    ComPtr<ID3D11Texture2D> insetTexture;
    ComPtr<ID3D11RenderTargetView> insetColor;
    ComPtr<ID3D11ShaderResourceView> insetResource;
    ComPtr<ID3D11Texture2D> insetDepthTexture;
    ComPtr<ID3D11DepthStencilView> insetDepth;
    ComPtr<ID3D11SamplerState> insetSampler;
    ComPtr<ID3D11VertexShader> vertexShader;
    ComPtr<ID3D11PixelShader> gridShader, objectShader, insetShader;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11RasterizerState> rasterizer;
    ComPtr<ID3D11Buffer> uniformBuffer;
    Mesh gridMesh,boxMesh,sphereMesh,quadMesh;
    ComPtr<ID2D1Factory> d2dFactory;
    ComPtr<IDWriteFactory> writeFactory;
    ComPtr<IDWriteTextFormat> textFormat;
    ComPtr<ID2D1RenderTarget> overlay;
    ComPtr<ID2D1SolidColorBrush> textBrush,panelBrush;

    void initialize(HWND hwnd) {
        if(!hwnd)throw std::invalid_argument("Renderer::initialize requires a valid HWND");
        if(device)throw std::runtime_error("Renderer::initialize called twice");
        window=hwnd;
        RECT client{};GetClientRect(window,&client);
        width=UINT(std::max(1L,client.right-client.left));
        height=UINT(std::max(1L,client.bottom-client.top));
        DXGI_SWAP_CHAIN_DESC sc{};
        sc.BufferDesc.Width=width;
        sc.BufferDesc.Height=height;
        sc.BufferDesc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        sc.SampleDesc.Count=1;
        sc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.BufferCount=2;
        sc.OutputWindow=window;
        sc.Windowed=TRUE;
        sc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
        const D3D_FEATURE_LEVEL desired[]={D3D_FEATURE_LEVEL_11_0};
        D3D_FEATURE_LEVEL actual{};
        check(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,desired,1,D3D11_SDK_VERSION,&sc,
            swapChain.GetAddressOf(),device.GetAddressOf(),&actual,context.GetAddressOf()),
            "D3D11CreateDeviceAndSwapChain");
        ComPtr<IDXGIDevice> dxgi;
        check(device.As(&dxgi),"IDXGIDevice");
        ComPtr<IDXGIAdapter> dxgiAdapter;
        check(dxgi->GetAdapter(dxgiAdapter.GetAddressOf()),"GetAdapter");
        DXGI_ADAPTER_DESC desc{};
        if(SUCCEEDED(dxgiAdapter->GetDesc(&desc))) adapter=desc.Description;

        check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
            d2dFactory.GetAddressOf()),"D2D1CreateFactory");
        check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(writeFactory.GetAddressOf())),"DWriteCreateFactory");
        check(writeFactory->CreateTextFormat(L"Consolas",nullptr,DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,17.0f,L"fr-FR",
            textFormat.GetAddressOf()),"CreateTextFormat");
        textFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        createBackBuffer();
        createInset();
        createShaders();
        createGeometry();
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth=sizeof(Constants);
        cb.Usage=D3D11_USAGE_DYNAMIC;
        cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        cb.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        check(device->CreateBuffer(&cb,nullptr,uniformBuffer.GetAddressOf()),"CreateBuffer constants");
        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode=D3D11_FILL_SOLID;
        rs.CullMode=D3D11_CULL_NONE;
        rs.DepthClipEnable=TRUE;
        check(device->CreateRasterizerState(&rs,rasterizer.GetAddressOf()),"CreateRasterizerState");
    }

    void createBackBuffer() {
        ComPtr<ID3D11Texture2D> back;
        check(swapChain->GetBuffer(0,IID_PPV_ARGS(back.GetAddressOf())),"GetBuffer color");
        check(device->CreateRenderTargetView(back.Get(),nullptr,mainColor.GetAddressOf()),"CreateRTV color");
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=width;desc.Height=height;desc.MipLevels=1;desc.ArraySize=1;
        desc.Format=DXGI_FORMAT_D24_UNORM_S8_UINT;
        desc.SampleDesc.Count=1;
        desc.BindFlags=D3D11_BIND_DEPTH_STENCIL;
        check(device->CreateTexture2D(&desc,nullptr,mainDepthTexture.GetAddressOf()),"Create depth texture");
        check(device->CreateDepthStencilView(mainDepthTexture.Get(),nullptr,mainDepth.GetAddressOf()),"Create DSV");
        createOverlay();
    }
    void createOverlay() {
        overlay.Reset();textBrush.Reset();panelBrush.Reset();
        ComPtr<IDXGISurface> surface;
        check(swapChain->GetBuffer(0,IID_PPV_ARGS(surface.GetAddressOf())),"GetBuffer DXGI surface");
        auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN,D2D1_ALPHA_MODE_PREMULTIPLIED));
        check(d2dFactory->CreateDxgiSurfaceRenderTarget(surface.Get(),&props,overlay.GetAddressOf()),
            "CreateDxgiSurfaceRenderTarget");
        check(overlay->CreateSolidColorBrush(D2D1::ColorF(0.82f,0.96f,1.0f,1.0f),
            textBrush.GetAddressOf()),"Create text brush");
        check(overlay->CreateSolidColorBrush(D2D1::ColorF(0.006f,0.024f,0.064f,0.82f),
            panelBrush.GetAddressOf()),"Create panel brush");
    }
    void createInset() {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=insetWidth;desc.Height=insetHeight;desc.MipLevels=1;desc.ArraySize=1;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count=1;
        desc.BindFlags=D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        check(device->CreateTexture2D(&desc,nullptr,insetTexture.GetAddressOf()),"Create inset color");
        check(device->CreateRenderTargetView(insetTexture.Get(),nullptr,insetColor.GetAddressOf()),"Inset RTV");
        check(device->CreateShaderResourceView(insetTexture.Get(),nullptr,insetResource.GetAddressOf()),"Inset SRV");
        desc.Format=DXGI_FORMAT_D24_UNORM_S8_UINT;
        desc.BindFlags=D3D11_BIND_DEPTH_STENCIL;
        check(device->CreateTexture2D(&desc,nullptr,insetDepthTexture.GetAddressOf()),"Inset depth texture");
        check(device->CreateDepthStencilView(insetDepthTexture.Get(),nullptr,insetDepth.GetAddressOf()),"Inset depth view");
        D3D11_SAMPLER_DESC ss{};
        ss.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        ss.AddressU=ss.AddressV=ss.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        ss.MaxLOD=D3D11_FLOAT32_MAX;
        check(device->CreateSamplerState(&ss,insetSampler.GetAddressOf()),"Inset sampler");
    }
    ComPtr<ID3DBlob> compile(const char* entry,const char* profile) {
        ComPtr<ID3DBlob> code,errors;
        HRESULT hr=D3DCompile(detail::shaderSource,std::strlen(detail::shaderSource),
            "TramaxeShaders",nullptr,nullptr,entry,profile,
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,0,
            code.GetAddressOf(),errors.GetAddressOf());
        if(FAILED(hr)) {
            const std::string message=errors?std::string(static_cast<const char*>(errors->GetBufferPointer()),
                errors->GetBufferSize()):"Unknown HLSL error";
            throw std::runtime_error(std::string("Shader ")+entry+": "+message);
        }
        return code;
    }
    void createShaders() {
        const auto vs=compile("VSMain","vs_5_0");
        const auto grid=compile("PSGrid","ps_5_0");
        const auto object=compile("PSObject","ps_5_0");
        const auto inset=compile("PSInset","ps_5_0");
        check(device->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,
            vertexShader.GetAddressOf()),"Vertex shader");
        check(device->CreatePixelShader(grid->GetBufferPointer(),grid->GetBufferSize(),nullptr,
            gridShader.GetAddressOf()),"Grid pixel shader");
        check(device->CreatePixelShader(object->GetBufferPointer(),object->GetBufferSize(),nullptr,
            objectShader.GetAddressOf()),"Object pixel shader");
        check(device->CreatePixelShader(inset->GetBufferPointer(),inset->GetBufferSize(),nullptr,
            insetShader.GetAddressOf()),"Inset pixel shader");
        D3D11_INPUT_ELEMENT_DESC attributes[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,position),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,offsetof(Vertex,normal),D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        check(device->CreateInputLayout(attributes,UINT(std::size(attributes)),vs->GetBufferPointer(),
            vs->GetBufferSize(),layout.GetAddressOf()),"Input layout");
    }
    void makeMesh(const std::vector<Vertex>& vertices,const std::vector<std::uint32_t>& indices,Mesh& out) {
        if(vertices.empty() || indices.empty())throw std::invalid_argument("Mesh must not be empty");
        D3D11_BUFFER_DESC vb{};
        vb.ByteWidth=UINT(vertices.size()*sizeof(Vertex));
        vb.Usage=D3D11_USAGE_IMMUTABLE;
        vb.BindFlags=D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vi{};vi.pSysMem=vertices.data();
        check(device->CreateBuffer(&vb,&vi,out.vb.GetAddressOf()),"Mesh vertex buffer");
        D3D11_BUFFER_DESC ib{};
        ib.ByteWidth=UINT(indices.size()*sizeof(std::uint32_t));
        ib.Usage=D3D11_USAGE_IMMUTABLE;
        ib.BindFlags=D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA ii{};ii.pSysMem=indices.data();
        check(device->CreateBuffer(&ib,&ii,out.ib.GetAddressOf()),"Mesh index buffer");
        out.indexCount=UINT(indices.size());
    }
    void createGeometry() {
        constexpr float ext=1350.0f;
        const std::vector<Vertex> ground={
            {{-ext,0,-ext},{0,1,0}},{{-ext,0,ext},{0,1,0}},
            {{ext,0,-ext},{0,1,0}},{{ext,0,ext},{0,1,0}}
        };
        const std::vector<std::uint32_t> quadIndices={0,1,2,2,1,3};
        makeMesh(ground,quadIndices,gridMesh);
        std::vector<Vertex> cube;
        std::vector<std::uint32_t> cubeIndices;
        auto face=[&](XMFLOAT3 normal,std::array<XMFLOAT3,4> positions) {
            const auto base=std::uint32_t(cube.size());
            for(const auto& pos:positions)cube.push_back({pos,normal});
            cubeIndices.insert(cubeIndices.end(),{base,base+1,base+2,base+2,base+1,base+3});
        };
        face({0,0,1}, {{{-.5f,-.5f,.5f},{-.5f,.5f,.5f},{.5f,-.5f,.5f},{.5f,.5f,.5f}}});
        face({0,0,-1},{{{.5f,-.5f,-.5f},{.5f,.5f,-.5f},{-.5f,-.5f,-.5f},{-.5f,.5f,-.5f}}});
        face({1,0,0}, {{{.5f,-.5f,.5f},{.5f,.5f,.5f},{.5f,-.5f,-.5f},{.5f,.5f,-.5f}}});
        face({-1,0,0},{{{-.5f,-.5f,-.5f},{-.5f,.5f,-.5f},{-.5f,-.5f,.5f},{-.5f,.5f,.5f}}});
        face({0,1,0}, {{{-.5f,.5f,.5f},{-.5f,.5f,-.5f},{.5f,.5f,.5f},{.5f,.5f,-.5f}}});
        face({0,-1,0},{{{-.5f,-.5f,-.5f},{-.5f,-.5f,.5f},{.5f,-.5f,-.5f},{.5f,-.5f,.5f}}});
        makeMesh(cube,cubeIndices,boxMesh);
        constexpr int slices=24,stacks=12;
        std::vector<Vertex> ball;
        std::vector<std::uint32_t> ballIndices;
        for(int y=0;y<=stacks;++y){
            const float phi=pi*float(y)/float(stacks);
            for(int x=0;x<=slices;++x) {
                const float theta=2*pi*float(x)/float(slices);
                const XMFLOAT3 normal{std::sin(phi)*std::cos(theta),std::cos(phi),std::sin(phi)*std::sin(theta)};
                ball.push_back({{normal.x*0.5f,normal.y*0.5f,normal.z*0.5f},normal});
            }
        }
        for(int y=0;y<stacks;++y)for(int x=0;x<slices;++x){
            const std::uint32_t a=std::uint32_t(y*(slices+1)+x),b=a+1,c=a+slices+1,d=c+1;
            ballIndices.insert(ballIndices.end(),{a,c,b,b,c,d});
        }
        makeMesh(ball,ballIndices,sphereMesh);
        const std::vector<Vertex> clipQuad={
            {{-1,+1,0},{0,0,-1}},{{-1,-1,0},{0,0,-1}},
            {{+1,+1,0},{0,0,-1}},{{+1,-1,0},{0,0,-1}}
        };
        makeMesh(clipQuad,quadIndices,quadMesh);
    }
    void resize(int newWidth,int newHeight) {
        if(!device || newWidth<=0 || newHeight<=0)return;
        if(width==UINT(newWidth) && height==UINT(newHeight))return;
        context->OMSetRenderTargets(0,nullptr,nullptr);
        overlay.Reset();textBrush.Reset();panelBrush.Reset();
        mainColor.Reset();mainDepth.Reset();mainDepthTexture.Reset();
        width=UINT(newWidth);height=UINT(newHeight);
        check(swapChain->ResizeBuffers(0,width,height,DXGI_FORMAT_UNKNOWN,0),"ResizeBuffers");
        createBackBuffer();
    }
    void constantsToGpu(const Constants& data) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context->Map(uniformBuffer.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped),"Map constants");
        std::memcpy(mapped.pData,&data,sizeof(data));
        context->Unmap(uniformBuffer.Get(),0);
    }
    void drawMesh(const Mesh& mesh) {
        ID3D11Buffer* vb=mesh.vb.Get();
        const UINT stride=sizeof(Vertex),offset=0;
        context->IASetVertexBuffers(0,1,&vb,&stride,&offset);
        context->IASetIndexBuffer(mesh.ib.Get(),DXGI_FORMAT_R32_UINT,0);
        context->DrawIndexed(mesh.indexCount,0,0);
    }
    void scenePass(ID3D11RenderTargetView* target,ID3D11DepthStencilView* depth,
                   UINT targetWidth,UINT targetHeight,const Scene& scene,
                   const Camera& camera,const RenderOptions& options,int viewBit) {
        const float clear[]={0.005f,0.013f,0.038f,1.0f};
        context->OMSetRenderTargets(1,&target,depth);
        context->ClearRenderTargetView(target,clear);
        context->ClearDepthStencilView(depth,D3D11_CLEAR_DEPTH,1.0f,0);
        D3D11_VIEWPORT vp{};
        vp.Width=float(targetWidth);vp.Height=float(targetHeight);
        vp.MinDepth=0.0f;vp.MaxDepth=1.0f;
        context->RSSetViewports(1,&vp);
        context->RSSetState(rasterizer.Get());
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertexShader.Get(),nullptr,0);
        context->VSSetConstantBuffers(0,1,uniformBuffer.GetAddressOf());
        context->PSSetConstantBuffers(0,1,uniformBuffer.GetAddressOf());

        const XMVECTOR eye=load(camera.eye),targetPosition=load(camera.target);
        const XMMATRIX view=XMMatrixLookAtLH(eye,targetPosition,XMVectorSet(0,1,0,0));
        const XMMATRIX projection=XMMatrixPerspectiveFovLH(camera.fovYRadians,
            float(targetWidth)/float(targetHeight),camera.nearPlane,camera.farPlane);
        Constants cb{};
        XMStoreFloat4x4(&cb.viewProj,view*projection);
        XMStoreFloat4x4(&cb.model,XMMatrixIdentity());
        XMStoreFloat4x4(&cb.normalModel,XMMatrixIdentity());
        cb.materialColor={1,1,1,0};
        cb.cameraTime={camera.eye.x,camera.eye.y,camera.eye.z,options.timeSeconds};
        cb.gridFocus={options.gridFocus.x,options.gridFocus.y,options.gridFocus.z,0};
        if(options.drawGrid) {
            context->PSSetShader(gridShader.Get(),nullptr,0);
            constantsToGpu(cb);
            drawMesh(gridMesh);
        }
        context->PSSetShader(objectShader.Get(),nullptr,0);
        for(const auto& entity:scene.entities()) {
            const EntityDef& e=entity.definition;
            if((static_cast<int>(e.visibility)&viewBit)==0)continue;
            const XMMATRIX model=modelMatrix(e.transform);
            const XMMATRIX normal=XMMatrixTranspose(XMMatrixInverse(nullptr,model));
            XMStoreFloat4x4(&cb.model,model);
            XMStoreFloat4x4(&cb.normalModel,normal);
            cb.materialColor={e.material.color.x,e.material.color.y,e.material.color.z,e.material.emission};
            constantsToGpu(cb);
            drawMesh(e.primitive==Primitive::Sphere?sphereMesh:boxMesh);
        }
    }
    void compositeInset() {
        const float margin=20.0f;
        const float maxW=std::max(80.0f,float(width)-margin*2.0f);
        const float maxH=std::max(80.0f,float(height)-margin*2.0f);
        float panelWidth=std::clamp(float(width)*0.255f,180.0f,375.0f);
        panelWidth=std::min(panelWidth,maxW);
        panelWidth=std::min(panelWidth,maxH*float(insetWidth)/float(insetHeight));
        const float panelHeight=panelWidth*float(insetHeight)/float(insetWidth);
        ID3D11RenderTargetView* target=mainColor.Get();
        context->OMSetRenderTargets(1,&target,nullptr);
        D3D11_VIEWPORT viewport{};
        viewport.TopLeftX=float(width)-margin-panelWidth;
        viewport.TopLeftY=margin;
        viewport.Width=panelWidth;
        viewport.Height=panelHeight;
        viewport.MinDepth=0;viewport.MaxDepth=1;
        context->RSSetViewports(1,&viewport);
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertexShader.Get(),nullptr,0);
        context->PSSetShader(insetShader.Get(),nullptr,0);
        context->VSSetConstantBuffers(0,1,uniformBuffer.GetAddressOf());
        Constants cb{};
        XMStoreFloat4x4(&cb.model,XMMatrixIdentity());
        XMStoreFloat4x4(&cb.normalModel,XMMatrixIdentity());
        XMStoreFloat4x4(&cb.viewProj,XMMatrixIdentity());
        constantsToGpu(cb);
        ID3D11ShaderResourceView* resource=insetResource.Get();
        context->PSSetShaderResources(0,1,&resource);
        ID3D11SamplerState* sampler=insetSampler.Get();
        context->PSSetSamplers(0,1,&sampler);
        drawMesh(quadMesh);
        ID3D11ShaderResourceView* none=nullptr;
        context->PSSetShaderResources(0,1,&none);
    }
    void drawHud(const std::vector<std::wstring>& lines) {
        if(lines.empty() || !overlay) return;
        // Release the back buffer from the D3D output-merger before Direct2D uses it.
        context->OMSetRenderTargets(0,nullptr,nullptr);
        overlay->BeginDraw();
        const float panelHeight=20.0f+float(lines.size())*24.0f;
        overlay->FillRectangle(D2D1::RectF(14,14,610,panelHeight+14.0f),panelBrush.Get());
        float y=20.0f;
        for(const auto& line:lines) {
            overlay->DrawText(line.c_str(),UINT32(line.length()),textFormat.Get(),
                D2D1::RectF(25,y,605,y+24),textBrush.Get());
            y+=24.0f;
        }
        const HRESULT result=overlay->EndDraw();
        if(result==D2DERR_RECREATE_TARGET){createOverlay();return;}
        check(result,"Overlay EndDraw");
    }
    void render(const Scene& scene,const Camera& mainCamera,
                const RenderOptions& options,const Camera* insetCamera) {
        if(!device)throw std::runtime_error("Renderer is not initialized");
        scenePass(mainColor.Get(),mainDepth.Get(),width,height,scene,mainCamera,options,1);
        if(insetCamera) {
            scenePass(insetColor.Get(),insetDepth.Get(),insetWidth,insetHeight,scene,*insetCamera,options,2);
            compositeInset();
        }
        if(options.showHud)drawHud(options.hudLines);
        check(swapChain->Present(options.vsync?1u:0u,0),"Present");
    }
};

Renderer::Renderer():impl_(std::make_unique<Impl>()){}
Renderer::~Renderer()=default;
void Renderer::initialize(void* hwnd){impl_->initialize(static_cast<HWND>(hwnd));}
void Renderer::resize(int w,int h){impl_->resize(w,h);}
void Renderer::render(const Scene& scene,const Camera& camera,
                      const RenderOptions& options,const Camera* inset){impl_->render(scene,camera,options,inset);}
std::wstring Renderer::adapterName() const{return impl_->adapter;}
int Renderer::width() const{return int(impl_->width);}
int Renderer::height() const{return int(impl_->height);}
} // namespace tramaxe

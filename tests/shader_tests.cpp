#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include "Shaders.hpp"

int main() {
    for(const char* entry:{"VSMain","PSGrid","PSObject","PSInset"}) {
        Microsoft::WRL::ComPtr<ID3DBlob> blob,error;
        const char* profile=(std::strcmp(entry,"VSMain")==0)?"vs_5_0":"ps_5_0";
        const HRESULT hr=D3DCompile(tramaxe::detail::shaderSource,
            std::strlen(tramaxe::detail::shaderSource),"TramaxeShaders",nullptr,nullptr,
            entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,blob.GetAddressOf(),error.GetAddressOf());
        if(FAILED(hr)) {
            std::cerr<<"Shader "<<entry<<": ";
            if(error)std::cerr.write(static_cast<const char*>(error->GetBufferPointer()),
                                    static_cast<std::streamsize>(error->GetBufferSize()));
            else std::cerr<<"D3DCompile failed";
            return 1;
        }
    }
    std::cout<<"Tramaxe Engine HLSL tests OK\n";
}

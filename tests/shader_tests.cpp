// Compiles every HLSL entry point of the renderer with strict flags.
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <iostream>
#include "Shaders.hpp"

int main() {
    int failures = 0;
    for(const auto& entry : tramaxe::detail::shaderEntries) {
        Microsoft::WRL::ComPtr<ID3DBlob> blob, error;
        const HRESULT hr = D3DCompile(tramaxe::detail::shaderSource,
            std::strlen(tramaxe::detail::shaderSource), "TramaxeShaders", nullptr, nullptr,
            entry.name, entry.profile, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_WARNINGS_ARE_ERRORS,
            0, blob.GetAddressOf(), error.GetAddressOf());
        if(FAILED(hr)) {
            std::cerr << "Shader " << entry.name << ": ";
            if(error) std::cerr.write(static_cast<const char*>(error->GetBufferPointer()),
                                      static_cast<std::streamsize>(error->GetBufferSize()));
            else std::cerr << "D3DCompile failed";
            std::cerr << '\n';
            ++failures;
        }
    }
    if(failures) return 1;
    std::cout << "Tramaxe HLSL tests OK\n";
}

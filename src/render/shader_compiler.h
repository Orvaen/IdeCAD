#pragma once

#include <d3dcompiler.h>

#include <cstring>

#include "core/com_ptr.h"

// Compiles one function of an HLSL source at startup, with the Direct3D
// compiler that ships with Windows. target is "vs_4_0" (vertex shader) or
// "ps_4_0" (pixel shader).
inline bool CompileShader(const char* source, const char* entryPoint, const char* target,
                          ComPtr<ID3DBlob>& code) {
    ComPtr<ID3DBlob> errors;
    return SUCCEEDED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr,
                                entryPoint, target, 0, 0, code.Put(), errors.Put()));
}

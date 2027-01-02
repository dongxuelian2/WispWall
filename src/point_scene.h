#pragma once
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <memory>
#include <new>

namespace point_scene {
using Microsoft::WRL::ComPtr;

// WWP1: 64-byte little-endian header, two float4s per instance, UTF-8 HLSL.
// The shader supplies both VS and PS. No DLLs, bytecode or include handler.
struct Header {
    char magic[4];
    DWORD count, shaderBytes, flags;
    double period, start, rate, frequency0, frequency1;
    float units, radius;
};
static_assert(sizeof(Header)==64);
inline constexpr DWORD MaxBytes=8*1024*1024, Stride=32, Square=1;

inline bool Is(const wchar_t* path) {
    const auto ext = path ? std::wcsrchr(path,L'.') : nullptr;
    return ext && CompareStringOrdinal(ext,-1,L".wwp",-1,TRUE)==CSTR_EQUAL;
}

inline bool Read(HANDLE file, void* data, DWORD bytes) {
    DWORD n=0;
    return ReadFile(file,data,bytes,&n,nullptr) && n==bytes;
}

// Identifying a library item reads just the header. Recheck on the same handle
// used to load the payload when the renderer actually starts.
inline bool Validate(HANDLE file, LONGLONG bytes, Header* out=nullptr) {
    Header h{};
    if (bytes<=LONGLONG(sizeof(h)) || bytes>MaxBytes || GetFileType(file)!=FILE_TYPE_DISK ||
        !SetFilePointerEx(file,{},nullptr,FILE_BEGIN) || !Read(file,&h,sizeof(h)) ||
        std::memcmp(h.magic,"WWP1",4) || (h.flags & ~Square) ||
        !h.count || h.count>MaxBytes/Stride || !h.shaderBytes || h.shaderBytes>256*1024 ||
        bytes!=LONGLONG(sizeof(h))+h.count*Stride+h.shaderBytes) return false;
    // Positive comparisons reject both NaNs and infinities.
    if (!(h.period>=.001 && h.period<=31536000 && h.start>=0 && h.start<h.period &&
          fabs(h.rate)<=1e6 && fabs(h.frequency0)<=1e6 && fabs(h.frequency1)<=1e6 &&
          h.units>=1e-6f && h.units<=1e9f && h.radius>=0 && h.radius<=1)) return false;
    if (out) *out=h;
    return true;
}

class Cloud {
    Header info{};
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> seeds, constants;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11BlendState> blend;
    struct Frame {
        float pixelX, pixelY, unitX, unitY;
        float cos0, sin0, cos1, sin1;
        float radius, time, pad[2];
    } frame{};
    static_assert(sizeof(Frame) == 48);

public:
    bool Active() const { return seeds.Get() != nullptr; }
    double StartPhase() const { return info.start; }

    HRESULT Open(ID3D11Device* device, pD3DCompile compile, const wchar_t* path) {
        if (!device || !compile || !Is(path)) return E_INVALIDARG;
        HANDLE file = CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                                  FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (file == INVALID_HANDLE_VALUE) return HRESULT_FROM_WIN32(GetLastError());
        LARGE_INTEGER size{};
        const bool valid = GetFileSizeEx(file,&size) && Validate(file,size.QuadPart,&info);
        if (!valid) { CloseHandle(file); return E_INVALIDARG; }

        const DWORD bytes = info.count * Stride;
        std::unique_ptr<float[]> data(new(std::nothrow) float[bytes / sizeof(float)]);
        std::unique_ptr<char[]> shader(new(std::nothrow) char[info.shaderBytes]);
        if (!data || !shader) { CloseHandle(file); return E_OUTOFMEMORY; }
        const bool read = Read(file,data.get(),bytes) && Read(file,shader.get(),info.shaderBytes);
        CloseHandle(file);
        if (!read) return HRESULT_FROM_WIN32(ERROR_READ_FAULT);
        for (DWORD i = 0; i < bytes/sizeof(float); ++i)
            if (!std::isfinite(data[i])) return E_INVALIDARG;
        if (std::memchr(shader.get(),0,info.shaderBytes) ||
            !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,shader.get(),int(info.shaderBytes),nullptr,0))
            return E_INVALIDARG;
#define POINT_TRY(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) return hr_; } while (false)
        auto build = [&](const char* entry, const char* profile, ID3DBlob** code) {
            ComPtr<ID3DBlob> log;
            HRESULT hr = compile(shader.get(),info.shaderBytes,nullptr,nullptr,nullptr,entry,profile,
                                 D3DCOMPILE_OPTIMIZATION_LEVEL3,0,code,&log);
            if (log) OutputDebugStringA(static_cast<const char*>(log->GetBufferPointer()));
            return hr;
        };
        ComPtr<ID3DBlob> v, p;
        POINT_TRY(build("VS","vs_4_0",&v));
        POINT_TRY(build("PS","ps_4_0",&p));
        POINT_TRY(device->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs));
        POINT_TRY(device->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps));
        const D3D11_INPUT_ELEMENT_DESC elements[] = {
            {"A",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0, 0,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"B",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,16,D3D11_INPUT_PER_INSTANCE_DATA,1}
        };
        POINT_TRY(device->CreateInputLayout(elements,2,v->GetBufferPointer(),v->GetBufferSize(),&layout));

        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = bytes;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA initial{data.get(),0,0};
        POINT_TRY(device->CreateBuffer(&desc,&initial,&seeds));
        desc.ByteWidth = sizeof(Frame);
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        POINT_TRY(device->CreateBuffer(&desc,nullptr,&constants));

        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = rs.ScissorEnable = TRUE;
        POINT_TRY(device->CreateRasterizerState(&rs,&raster));
        D3D11_BLEND_DESC bs{};
        auto& rt = bs.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
        rt.SrcBlendAlpha = D3D11_BLEND_ONE;
        rt.DestBlend = rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        POINT_TRY(device->CreateBlendState(&bs,&blend));
#undef POINT_TRY
        return S_OK;
    }

    // Each scene owns its D3D context. Only the back buffer and the time
    // constants need refreshing between successive presentations.
    void Bind(ID3D11DeviceContext* ctx, UINT w, UINT h) {
        const UINT side = w < h ? w : h;
        frame.pixelX = 2.f/w;
        frame.pixelY = 2.f/h;
        frame.unitX = frame.pixelX * side / info.units;
        frame.unitY = frame.pixelY * side / info.units;
        frame.radius = side * info.radius;
        const D3D11_RECT clip = info.flags & Square
            ? D3D11_RECT{LONG((w-side)/2),LONG((h-side)/2),LONG((w+side)/2),LONG((h+side)/2)}
            : D3D11_RECT{0,0,LONG(w),LONG(h)};
        ctx->OMSetBlendState(blend.Get(),nullptr,~0u);
        ctx->RSSetState(raster.Get());
        ctx->RSSetScissorRects(1,&clip);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ctx->IASetInputLayout(layout.Get());
        const UINT stride = Stride, offset = 0;
        ctx->IASetVertexBuffers(0,1,seeds.GetAddressOf(),&stride,&offset);
        ctx->VSSetShader(vs.Get(),nullptr,0);
        ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->VSSetConstantBuffers(0,1,constants.GetAddressOf());
        ctx->PSSetConstantBuffers(0,1,constants.GetAddressOf());
    }

    void Draw(ID3D11DeviceContext* ctx, ID3D11RenderTargetView* target, double seconds) {
        // Reduce the clock in double precision before passing phases to HLSL.
        const double t = fmod(seconds,info.period) * info.rate;
        frame.time = float(t);
        frame.cos0 = float(cos(t*info.frequency0));
        frame.sin0 = float(sin(t*info.frequency0));
        frame.cos1 = float(cos(t*info.frequency1));
        frame.sin1 = float(sin(t*info.frequency1));
        ctx->UpdateSubresource(constants.Get(),0,nullptr,&frame,0,0);
        const float black[] = {0,0,0,1};
        ctx->OMSetRenderTargets(1,&target,nullptr);
        ctx->ClearRenderTargetView(target,black);
        ctx->DrawInstanced(4,info.count,0,0);
    }
};
} // namespace point_scene

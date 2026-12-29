#pragma once
#include <wincodec.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <new>

namespace particles {
using Microsoft::WRL::ComPtr;

// Instance 0 paints the illustration; each other instance is a tiny procedural
// sprite. A single instanced draw, with no CPU particle state to update.
constexpr UINT Count = 3072;
constexpr char shader[] = R"(
cbuffer Scene : register(b0) {
    float2 resolution; float time; float audio; float2 mouse;
};
Texture2D poster : register(t0);
SamplerState linearClamp : register(s0);
struct Sprite {
    float4 position : SV_Position;
    float2 local : TEXCOORD0;
    nointerpolation float4 tint : COLOR;
    nointerpolation float kind : TEXCOORD1;
};

float hash(uint i) {
    i ^= i >> 16;
    i *= 0x7feb352d;
    i ^= i >> 15;
    i *= 0x846ca68b;
    i ^= i >> 16;
    return float(i & 0xFFFFFF) / 16777216.0;
}

Sprite VS(uint i : SV_VertexID, uint id : SV_InstanceID) {
    Sprite s = (Sprite)0;
    if (id == 0) {
        s.position = float4(i == 2 ? 3 : -1, i == 1 ? 3 : -1, 0, 1);
        return s;
    }

    float depth = hash(4*id);
    float phase = hash(4*id + 1);
    float2 seed = float2(hash(4*id + 2), hash(4*id + 3));
    float t = time * (.045 + .084*depth);
    float aspect = resolution.x / resolution.y;
    float2 pointer = (mouse - .5*resolution) / resolution.y;
    float2 p = frac(seed + float2(t*.27,-t*.16)) - .5;
    p *= float2(aspect+.42,1.28);
    p.x += .085*sin(5*p.y + phase*6 + t*4);
    p.y += .054*cos(4*p.x + t*3 - phase*5);
    p -= pointer * (.05*depth);
    float2 delta = p - pointer;
    float weight = exp2(-61*dot(delta,delta));
    p += weight * (1.05*delta + .62*float2(-delta.y,delta.x));

    float twinkle = .5 + .5 * sin(phase*48 + time*(.8 + depth*1.3));
    bool flare = depth > .936;
    s.kind = flare ? 2 : 1;
    float radius = flare ? .007 + .016*twinkle : .0014 + .0027*depth;
    radius *= 1 + .59*weight + .29*audio;
    // Attenuate particles over the face and the front of the coat.
    float mask = smoothstep(.05,.28,length((p - float2(.057,-.17))*float2(1,.84)));
    mask *= .36 + .64*smoothstep(.09,.32,abs(p.x));
    float3 ink = lerp(float3(.23,.56,.94), float3(.65,.31,.88), seed.y);
    if (phase > .62) ink = lerp(float3(1,.35,.67),float3(1,.72,.12),seed.x);
    s.tint = float4(ink,mask * (.17 + .46*twinkle + .22*weight + .23*flare));

    float2 corner = i==0 ? float2(-1.732,-1) : i==1 ? float2(0,2) : float2(1.732,-1);
    s.position = float4((p*float2(1,-1) + radius*corner)*float2(2/aspect,2),0,1);
    s.local = corner;
    return s;
}

float4 PS(Sprite s) : SV_Target {
    if (s.kind == 0) {
        float2 q = (s.position.xy - .5*resolution) / resolution.y;
        float2 uv = q * float2(884./1280.,1) + .5;
        float3 color = poster.SampleLevel(linearClamp, uv, 0).rgb;
        color = lerp(color,1,smoothstep(.43,.50,abs(uv.x-.5)));
        float glow = smoothstep(.36,.96,length(q));
        float3 tint = lerp(float3(.88,.95,1),float3(1,.88,.97),saturate(.5 + q.x));
        return float4(color * lerp(1,tint,glow),1);
    }
    float2 a = abs(s.local);
    float r2 = dot(a,a);
    float alpha = saturate(1 - r2);
    if (s.kind == 2) {
        float rays = saturate(1 - 10*a.x*a.y - max(a.x,a.y));
        alpha = .17*alpha*alpha + smoothstep(.02,.56,rays);
    }
    return float4(s.tint.rgb,saturate(s.tint.a*alpha));
}
)";

#define STAR_TRY(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) return hr_; } while (false)

inline HRESULT Texture(ID3D11Device* device, ID3D11ShaderResourceView** view) {
    wchar_t path[32768];
    constexpr wchar_t asset[] = L"examples\\starlight.png";
    DWORD n = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!n || n == ARRAYSIZE(path)) return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
    while (n && path[n-1] != L'\\') --n;
    if (!n || n + ARRAYSIZE(asset) > ARRAYSIZE(path)) return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
    CopyMemory(path + n, asset, sizeof(asset));

    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> image;
    ComPtr<IWICFormatConverter> pixels;
    STAR_TRY(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory)));
    STAR_TRY(factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnDemand, &decoder));
    STAR_TRY(decoder->GetFrame(0, &image));
    UINT width, height;
    STAR_TRY(image->GetSize(&width, &height));
    if (width != 1280 || height != 884) return WINCODEC_ERR_BADIMAGE;
    STAR_TRY(factory->CreateFormatConverter(&pixels));
    STAR_TRY(pixels->Initialize(image.Get(), GUID_WICPixelFormat32bppBGRA,
                                WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    const UINT bytes = width * height * 4;
    BYTE* raw = new(std::nothrow) BYTE[bytes];
    if (!raw) return E_OUTOFMEMORY;
    HRESULT hr = pixels->CopyPixels(nullptr, width*4, bytes, raw);
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(hr)) {
        D3D11_SUBRESOURCE_DATA data{raw, width*4, 0};
        hr = device->CreateTexture2D(&desc, &data, &texture);
    }
    delete[] raw;
    STAR_TRY(hr);
    return device->CreateShaderResourceView(texture.Get(), nullptr, view);
}

inline HRESULT Bind(ID3D11Device* device, ID3D11DeviceContext* context) {
    ComPtr<ID3D11ShaderResourceView> view;
    STAR_TRY(Texture(device, &view));
    D3D11_SAMPLER_DESC state{};
    state.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    state.AddressU = state.AddressV = state.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    state.ComparisonFunc = D3D11_COMPARISON_NEVER;
    ComPtr<ID3D11SamplerState> sampler;
    STAR_TRY(device->CreateSamplerState(&state, &sampler));
    D3D11_BLEND_DESC desc{};
    auto& target = desc.RenderTarget[0];
    target.BlendEnable = TRUE;
    target.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    target.SrcBlendAlpha = D3D11_BLEND_ONE;
    target.DestBlend = target.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    target.BlendOp = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ComPtr<ID3D11BlendState> blend;
    STAR_TRY(device->CreateBlendState(&desc, &blend));
    context->OMSetBlendState(blend.Get(), nullptr, ~0u);
    context->PSSetShaderResources(0, 1, view.GetAddressOf());
    context->PSSetSamplers(0, 1, sampler.GetAddressOf());
    return S_OK;
}
#undef STAR_TRY
} // namespace particles

#include "renderer.h"
#include "frame_timer.h"
#include "particles.h"

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <new>

namespace {
using Microsoft::WRL::ComPtr;
#define TRY(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) return hr_; } while (false)

// One triangle, no vertex buffers, intermediate targets or CPU pixel copies.
constexpr char triangle[] = R"(
float4 main(uint i : SV_VertexID) : SV_Position {
    return float4(i == 2 ? 3 : -1, i == 1 ? 3 : -1, 0, 1);
})";

constexpr char aurora[] = R"(
cbuffer Scene : register(b0) {
    float2 resolution; float time; float audio; float2 mouse;
};

float ridge(float x) {
    return .058 * sin(6*x) + .022 * sin(19*x + 2) + .009 * sin(51*x) + .004 * sin(137*x);
}

float4 main(float4 position : SV_Position) : SV_Target {
    float2 p = (position.xy - .5 * resolution) / resolution.y;
    float2 tilt = mouse / resolution - .5;
    float2 sky = p + tilt * .018;
    float t = time * .17;
    float3 color = lerp(float3(.024,.043,.14), float3(.28,.34,.58),
                        smoothstep(-.46,.36,sky.y));
    float2 cell = sky * 52;
    float seed = frac(sin(dot(floor(cell),float2(41.37,123.17))) * 27391);
    float2 center = .15 + .7*frac(seed*float2(17.11,42.19));
    float star = saturate(1 - length(frac(cell) - center) * 10);
    color += star * step(.82, seed) * (.46 + .25 * sin(seed * 47 + t * 4));

    float x = sky.x + tilt.x * .03;
    float wave = sin(x * 5 + .5 * sin(x * 9 - t) + t);
    float edge = -.13 + .13 * wave + .045 * sin(12*x - t);
    float d = edge - sky.y - tilt.y * .04;
    float veil = smoothstep(-.026,.018,d) * exp2(-8 * abs(d));
    float rays = .79 + .12 * sin(34*x + 3*wave - t) + .09 * sin(105*x - t);
    float3 silk = lerp(float3(.11,.84,.69), float3(.60,.29,.92), .5 + .5 * sin(x*6 - t));
    color += silk * rays * veil * (.64 + .36 * audio);

    float moon = length(sky - float2(.23,-.21));
    color += float3(.36,.61,.75) * exp2(-18*moon);
    color = lerp(float3(.92,1,.98),color,smoothstep(.045,.048,moon));
    float2 farPeak = p + .065 * tilt;
    float2 nearPeak = p + .13 * tilt;
    color = lerp(color, float3(.104,.154,.30), smoothstep(.183,.186,farPeak.y - ridge(farPeak.x)));
    color = lerp(color, float3(.048,.075,.166), smoothstep(.258,.261,nearPeak.y - ridge(1.4*nearPeak.x + 3)));
    color *= 1 - .38 * smoothstep(.30,.51,p.y);
    return float4(color,1);
})";

constexpr char turbulence[] = R"(
cbuffer Scene : register(b0) {
    float2 resolution; float time; float audio; float2 mouse;
};

// Two counter-rotating eddies pull a shear layer into spiral filaments.
// Warp coordinates analytically instead of integrating a simulation grid.
float2 eddy(float2 p, float2 center, float spin) {
    float2 q = p - center;
    float s, c;
    sincos(spin / (1 + 36 * dot(q,q)), s, c);
    return center + float2(c*q.x - s*q.y, s*q.x + c*q.y);
}

float4 main(float4 position : SV_Position) : SV_Target {
    float2 p = (position.xy - .5 * resolution) / resolution.y;
    float2 tilt = mouse / resolution - .5;
    float t = .32 * time;
    float2 q = p + tilt * .078;
    q.y += .080 * sin(3*q.x - .76*t);
    q = eddy(q, float2(.30 + .12*sin(t), -.01 + .11*cos(.72*t)), 6.0 + 1.3*sin(.83*t));
    q = eddy(q, float2(-.31 + .09*cos(.81*t), .03 + .10*sin(.93*t)), -5.6 - 1.1*cos(.88*t));
    q = eddy(q, float2(.018*sin(t), -.18 + .04*cos(t)), 2.5 + .6*sin(1.6*t));

    q.x -= .17 * t;
    q.y += .043*sin(7*q.x + .91*t + 2*q.y) + .018*sin(14*q.x - .87*t - 5*q.y);
    float u = q.y + .005*sin(37*q.x + 11*q.y - t);
    float h = 13*u + .58*sin(12*u + 2.3*q.x + t);
    float2 phase = float2(12, 29)*h + float2(1.7,-2.1)*t;
    float2 bands = (.5 + .5*cos(phase)) * saturate(1 - .28*fwidth(phase));
    float thread = .50*bands.x*bands.x + .20*bands.y;
    float mist = .5 + .5*sin(2.4*h + .58*cos(6*h + t));
    float energy = exp2(-12 * abs(u)) * (.23 + .44*mist + thread);
    float3 deep = float3(.012,.031,.077) + float3(.026,.103,.16)*exp2(-5*abs(u));
    float3 ink = lerp(float3(.09,.81,.89), float3(.19,.31,.84), smoothstep(-.16,.16,u));
    ink = lerp(ink,float3(1.0,.53,.21), smoothstep(.20,.64,sin(6*u - 2*q.x - .34*t)));
    float3 color = deep + (ink + float3(.35,.37,.36)*thread) * energy * (1.33 + .62*audio);
    return float4(color,1);
})";

struct Library {
    HMODULE handle;
    ~Library() { if (handle) FreeLibrary(handle); }
};

HRESULT Compile(pD3DCompile compiler, const char* text, SIZE_T length, const char* target,
                ID3DBlob** result, const char* entry = "main") {
    ComPtr<ID3DBlob> diagnostics;
    // No include handler: shader source cannot pull in other files.
    HRESULT hr = compiler(text, length, nullptr, nullptr, nullptr, entry, target,
                          D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, result, &diagnostics);
    if (diagnostics) OutputDebugStringA(static_cast<const char*>(diagnostics->GetBufferPointer()));
    return hr;
}

HRESULT PixelShader(pD3DCompile compiler, const wchar_t* path, ID3DBlob** result) {
    if (lstrcmpiW(path, L":aurora") == 0)
        return Compile(compiler, aurora, sizeof(aurora)-1, "ps_4_0", result);
    if (lstrcmpiW(path, L":turbulence") == 0)
        return Compile(compiler, turbulence, sizeof(turbulence)-1, "ps_4_0", result);

    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return HRESULT_FROM_WIN32(GetLastError());
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(file, &length) || length.QuadPart <= 0 || length.QuadPart > 256 * 1024) {
        CloseHandle(file);
        return E_INVALIDARG;
    }
    const DWORD size = length.LowPart;
    BYTE* bytes = new(std::nothrow) BYTE[size];
    DWORD count = 0;
    bool ok = bytes && ReadFile(file, bytes, size, &count, nullptr) && count == size;
    CloseHandle(file);
    if (!bytes) return E_OUTOFMEMORY;
    DWORD bom = ok && size >= 3 && bytes[0] == 0xef && bytes[1] == 0xbb && bytes[2] == 0xbf ? 3 : 0;
    HRESULT hr = ok ? Compile(compiler, reinterpret_cast<char*>(bytes + bom), size - bom,
                              "ps_4_0", result) : HRESULT_FROM_WIN32(ERROR_READ_FAULT);
    delete[] bytes;
    return hr;
}

// Read the shared render endpoint once per frame, discard samples immediately,
// and retain only the decaying peak. No listener thread or extra timer.
class Loopback {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    unsigned channels = 0;
    bool floating = false;
    float peak = 0;

public:
    HRESULT Start(unsigned fps) {
        ComPtr<IMMDeviceEnumerator> devices;
        ComPtr<IMMDevice> endpoint;
        TRY(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                             IID_PPV_ARGS(&devices)));
        TRY(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &endpoint));
        TRY(endpoint->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
                               reinterpret_cast<void**>(client.GetAddressOf())));
        WAVEFORMATEX* format = nullptr;
        TRY(client->GetMixFormat(&format));
        DWORD tag = format->wFormatTag;
        if (tag == WAVE_FORMAT_EXTENSIBLE && format->cbSize >= 22)
            tag = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(format)->SubFormat.Data1;
        floating = tag == WAVE_FORMAT_IEEE_FLOAT && format->wBitsPerSample == 32;
        channels = format->nChannels;
        HRESULT hr = E_NOTIMPL;
        if (floating || (tag == WAVE_FORMAT_PCM && format->wBitsPerSample == 16))
            hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                    20000000 / fps, 0, format, nullptr);
        CoTaskMemFree(format);
        TRY(hr);
        TRY(client->GetService(IID_PPV_ARGS(&capture)));
        return client->Start();
    }

    void Stop() {
        if (client) client->Stop();
        capture.Reset();
        client.Reset();
        peak = 0;
    }

    float Level() {
        if (!capture) return 0;
        peak *= .86f;
        for (;;) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags;
            HRESULT hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
            if (FAILED(hr)) { Stop(); break; }
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                for (unsigned i = 0; i < frames * channels; ++i) {
                    float v = floating ? reinterpret_cast<float*>(data)[i]
                                       : reinterpret_cast<short*>(data)[i] / 32768.f;
                    if (v < 0) v = -v;
                    if (v > peak) peak = v;
                }
            }
            if (FAILED(capture->ReleaseBuffer(frames))) { Stop(); break; }
        }
        return peak > 1.f ? 1.f : peak;
    }
};

struct Constants {
    float width, height, seconds, audio;
    float mouseX, mouseY, padding[2];
};
static_assert(sizeof(Constants) == 32);

class Scene final : public Renderer {
    FrameTimer timer;
    HWND window = nullptr;
    Options options;
    Statistics stats;
    bool playing = false;
    bool starlight = false;
    double frequency = 0, last = 0, next = 0;
    float cursorX = .5f, cursorY = .5f;
    UINT width = 0, height = 0;
    Library d3d{};
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> chain;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11RenderTargetView> target;
    Loopback audio;

    double Now() const {
        LARGE_INTEGER counter;
        QueryPerformanceCounter(&counter);
        return counter.QuadPart / frequency;
    }

    HRESULT Size() {
        RECT r{};
        if (!GetClientRect(window, &r)) return HRESULT_FROM_WIN32(GetLastError());
        UINT w = r.right * options.scale / 100;
        UINT h = r.bottom * options.scale / 100;
        if (!w || !h || (w == width && h == height)) return S_OK;
        context->OMSetRenderTargets(0, nullptr, nullptr);
        target.Reset();
        TRY(chain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0));
        ComPtr<ID3D11Texture2D> buffer;
        TRY(chain->GetBuffer(0, IID_PPV_ARGS(&buffer)));
        TRY(device->CreateRenderTargetView(buffer.Get(), nullptr, &target));
        width = w;
        height = h;
        D3D11_VIEWPORT viewport = {0, 0, float(w), float(h), 0, 1};
        context->RSSetViewports(1, &viewport);
        return S_OK;
    }

    HRESULT Draw() {
        const double now = Now();
        stats.seconds += now - last;
        last = now;
        if (target) {
            const Constants data{float(width), float(height), float(stats.seconds), audio.Level(),
                                 cursorX * width, cursorY * height, {}};
            context->UpdateSubresource(constants.Get(), 0, nullptr, &data, 0, 0);
            context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
            if (starlight) context->DrawInstanced(3, particles::Count + 1, 0, 0);
            else context->Draw(3, 0);
            HRESULT hr = chain->Present(0, 0);
            TRY(hr);
            if (hr == S_OK) ++stats.frames;
            else ++stats.dropped;
        }

        // Schedule against the absolute deadline. Skip missed intervals instead
        // of catching up, and leave Windows' global timer resolution unchanged.
        const double after = Now();
        next += 1. / options.fps;
        if (next <= after) {
            ULONGLONG skipped = ULONGLONG((after - next) * options.fps) + 1;
            stats.dropped += skipped;
            next += double(skipped) / options.fps;
        }
        return timer.Arm(window, next-after);
    }

    void Check(HRESULT hr) {
        if (FAILED(hr)) {
            SetPlaying(false);
            PostMessageW(window, WM_RENDER_ERROR, WPARAM(hr), 0);
        }
    }

public:
    ~Scene() override { SetPlaying(false); }

    HRESULT Open(HWND hwnd, const wchar_t* path, const Options& config) override {
        if (!hwnd || !path || !config.fps || config.fps > 60 ||
            config.scale < 25 || config.scale > 100) return E_INVALIDARG;
        window = hwnd;
        options = config;
        LARGE_INTEGER hz;
        QueryPerformanceFrequency(&hz);
        frequency = double(hz.QuadPart);
        Library compiler{LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)};
        if (!compiler.handle) return HRESULT_FROM_WIN32(GetLastError());
        auto compile = reinterpret_cast<pD3DCompile>(GetProcAddress(compiler.handle, "D3DCompile"));
        if (!compile) return E_NOINTERFACE;
        ComPtr<ID3DBlob> vs, ps;
        starlight = lstrcmpiW(path, L":starlight") == 0;
        if (starlight) {
            constexpr SIZE_T length = sizeof(particles::shader)-1;
            TRY(Compile(compile, particles::shader, length, "vs_4_0", &vs, "VS"));
            TRY(Compile(compile, particles::shader, length, "ps_4_0", &ps, "PS"));
        } else {
            TRY(Compile(compile, triangle, sizeof(triangle)-1, "vs_4_0", &vs));
            TRY(PixelShader(compile, path, &ps));
        }

        d3d.handle = LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!d3d.handle) return HRESULT_FROM_WIN32(GetLastError());
        auto create = reinterpret_cast<PFN_D3D11_CREATE_DEVICE_AND_SWAP_CHAIN>(
            GetProcAddress(d3d.handle, "D3D11CreateDeviceAndSwapChain"));
        if (!create) return E_NOINTERFACE;
        // A single blit-model backbuffer works on Explorer's layered windows.
        // DXGI stretches it to the client area at presentation.
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width = desc.BufferDesc.Height = 1;
        desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 1;
        desc.OutputWindow = hwnd;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        TRY(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_SINGLETHREADED,
                   nullptr, 0, D3D11_SDK_VERSION, &desc, &chain, &device, nullptr, &context));
        TRY(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertex));
        TRY(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &pixel));
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(Constants);
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        TRY(device->CreateBuffer(&cb, nullptr, &constants));
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.Get(), nullptr, 0);
        context->PSSetShader(pixel.Get(), nullptr, 0);
        context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
        if (starlight) {
            context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
            TRY(particles::Bind(device.Get(), context.Get()));
        }
        return Size();
    }

    HRESULT SetPlaying(bool enable) override {
        if (enable == playing) return S_OK;
        playing = enable;
        if (!enable) {
            timer.Stop();
            audio.Stop();
            return S_OK;
        }
        if (options.audio && FAILED(audio.Start(options.fps))) audio.Stop();
        next = last = Now();
        HRESULT hr = Draw();
        if (FAILED(hr)) SetPlaying(false);
        return hr;
    }
    void Resize() override { if (chain) Check(Size()); }
    void Message(UINT id, WPARAM w, LPARAM) override {
        if (id == WM_TIMER && w == 1 && playing) Check(Draw());
    }
    void Mouse(UINT id, WPARAM, POINT p) override {
        // The host samples only unobstructed desktop input, at options.inputHz.
        if (!playing || id != WM_MOUSEMOVE) return;
        RECT r;
        if (GetClientRect(window, &r) && PtInRect(&r, p)) {
            cursorX = float(p.x) / r.right;
            cursorY = float(p.y) / r.bottom;
        }
    }
    Statistics Stats() override { return stats; }
};
} // namespace

Renderer* CreateScene() { return new(std::nothrow) Scene; }

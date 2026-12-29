#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cmath>

namespace fluid {
using Microsoft::WRL::ComPtr;

// All fields live on the GPU. Velocity is measured in grid cells/second.
// The dye texture and final shading always use the selected output dimensions.
constexpr char shaders[] = R"(
cbuffer Simulation : register(b0) {
    float2 cell; float dt; float strength;
    float2 start; float2 finish;
    float2 pixel; float hue; float audio;
};
Texture2D<float2> flow : register(t0);
Texture2D<float2> deriv : register(t1);
Texture2D<float> pressure : register(t2);
Texture2D<float3> dye : register(t3);
SamplerState linearClamp : register(s0);

float2 segment(float2 uv) {
    float2 p=(uv-start)/cell;
    float2 d=(finish-start)/cell;
    return p-d*saturate(dot(p,d)/max(dot(d,d),.0001));
}
float2 cap(float2 v,float limit) {
    return v*min(1,limit*rsqrt(max(.00001,dot(v,v))));
}
float2 sampleFlow(float2 uv) {return flow.SampleLevel(linearClamp,uv,0);}
float2 backtrace(float2 uv) {
    float2 mid=uv-.5*dt*cell*sampleFlow(uv);
    return uv-dt*cell*sampleFlow(mid);
}
float2 advect(float4 pos:SV_Position):SV_Target {
    float2 uv=pos.xy*cell;
    float2 v=sampleFlow(backtrace(uv))*exp2(-.71*dt);
    if (strength>0) {
        float2 p=segment(uv);
        float2 d=(finish-start)/cell;
        float2 push=cap(d/max(dt,.004),190);
        float r=dot(p,p);
        // A cursor stroke carries momentum along the whole swept segment.
        // Off-axis shear rolls up into two opposing vortices after projection.
        v+=strength*exp2(-r/42)*(push*.55+float2(-p.y,p.x)*4.1);
    }
    return cap(v,245);
}

float2 differences(float4 pos:SV_Position):SV_Target {
    float2 uv=pos.xy*cell;
    float2 a=sampleFlow(uv-cell.x*float2(1,0)), b=sampleFlow(uv+cell.x*float2(1,0));
    float2 c=sampleFlow(uv-cell.y*float2(0,1)), d=sampleFlow(uv+cell.y*float2(0,1));
    if (pos.x<1) a.x=-b.x;
    if (pos.y<1) c.y=-d.y;
    if (uv.x+cell.x>=1) b.x=-a.x;
    if (uv.y+cell.y>=1) d.y=-c.y;
    return .5*float2(b.x-a.x+d.y-c.y, b.y-a.y-d.x+c.x);
}

float4 neighbors(float2 uv) {
    float2 x=float2(cell.x,0), y=float2(0,cell.y);
    return float4(pressure.SampleLevel(linearClamp,uv-x,0),pressure.SampleLevel(linearClamp,uv+x,0),
                  pressure.SampleLevel(linearClamp,uv-y,0),pressure.SampleLevel(linearClamp,uv+y,0));
}
float jacobi(float4 pos:SV_Position):SV_Target {
    float2 uv=pos.xy*cell;
    float4 p=neighbors(uv);
    return .25*(p.x+p.y+p.z+p.w-deriv.Load(int3(pos.xy,0)).x);
}
float curl(float2 uv) {return abs(deriv.SampleLevel(linearClamp,uv,0).y);}
float2 project(float4 pos:SV_Position):SV_Target {
    float2 uv=pos.xy*cell;
    float4 p=neighbors(uv);
    float2 v=sampleFlow(uv)-.5*float2(p.y-p.x,p.w-p.z);
    float2 x=float2(cell.x,0),y=float2(0,cell.y);
    float2 n=float2(curl(uv+x)-curl(uv-x),curl(uv+y)-curl(uv-y));
    n*=rsqrt(.0001+dot(n,n));
    float omega=deriv.Load(int3(pos.xy,0)).y;
    v+=dt*10.5*omega*float2(n.y,-n.x);
    if(pos.x<1 || uv.x+cell.x>=1) v.x=0;
    if(pos.y<1 || uv.y+cell.y>=1) v.y=0;
    return cap(v,245);
}
float3 transport(float4 pos:SV_Position):SV_Target {
    float2 uv=pos.xy*pixel;
    float3 pigment=dye.SampleLevel(linearClamp,backtrace(uv),0)*exp2(-1.12*dt);
    if (strength>0) {
        float2 p=segment(uv);
        float r=dot(p,p);
        float2 d=(finish-start)/cell;
        float across=dot(float2(d.y,-d.x),p)*rsqrt(dot(d,d)+.001);
        float ribbon=.5+.5*cos(2.9*across+.25*r);
        float3 sea=lerp(float3(.015,.14,1.15),float3(.0,1.35,1.02),.5+.5*sin(hue));
        float3 warm=lerp(float3(1.33,.18,.28),float3(1.7,.76,.11),.5+.5*cos(hue*.81));
        float3 ink=lerp(sea,warm,smoothstep(-1.9,2.3,across+2.3*sin(hue*.58)));
        pigment+=strength*(ink*(.27+.51*ribbon)*exp2(-r/30)+float3(.55,.76,1)*exp2(-r/2.4));
    }
    return min(pigment,5.0);
}
float4 display(float4 pos:SV_Position):SV_Target {
    float2 uv=pos.xy*pixel;
    float2 v=sampleFlow(uv);
    float2 p=uv-.5;
    p.x*=pixel.y/pixel.x;
    p+=v*(.00069*strength);
    float h=p.y+.029*sin(4*p.x)+.009*sin(10*p.x);
    float3 deep=lerp(float3(.016,.035,.085),float3(.018,.10,.16),saturate(.46+p.y));
    float light=exp2(-6.5*abs(h));
    float silk=.5+.5*cos(168*h+2.8*sin(13*h+p.x));
    float3 glow=lerp(float3(.10,.42,.68),float3(.07,.70,.73),.5+.5*sin(5*p.x));
    deep+=glow*(light*(.123+.064*silk*silk)+.1*exp2(-abs(h)*510));
    float3 ink=dye.SampleLevel(linearClamp,uv,0)*strength;
    float slope=length(ddx(ink))+length(ddy(ink));
    float3 color=deep+1-exp2(-ink*(1.62+audio*.9));
    color+=float3(.42,.59,.72)*min(.76,slope)*.53;
    color*=1-.26*smoothstep(.3,1.12,length(p));
    return float4(color,1);
})";

struct Target {
    ComPtr<ID3D11ShaderResourceView> read;
    ComPtr<ID3D11RenderTargetView> write;
    HRESULT Allocate(ID3D11Device* device, UINT w, UINT h, DXGI_FORMAT format) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width=w; d.Height=h;
        d.Format=format;
        d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> image;
        HRESULT hr=device->CreateTexture2D(&d,nullptr,&image);
        if (SUCCEEDED(hr)) hr=device->CreateShaderResourceView(image.Get(),nullptr,&read);
        if (SUCCEEDED(hr)) hr=device->CreateRenderTargetView(image.Get(),nullptr,&write);
        return hr;
    }
};

#define FLUID_CHECK(expr) do { HRESULT hr_ = (expr); if (FAILED(hr_)) return hr_; } while (0)
class Solver {
    enum Stage { Advect, Derivatives, Relax, Project, Dye, Display, Count };
    ComPtr<ID3D11PixelShader> programs[Count];
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Buffer> constants;
    struct Parameters {
        float cellX, cellY, dt, strength;
        float startX, startY, endX, endY;
        float pixelX, pixelY, hue, audio;
    } data{};
    Target velocity[2], divergence, pressure[2], dye[2];
    UINT gridW=0, gridH=0, width=0, height=0;
    int ink=0;
    bool pending=false, tracking=false;
    double rest=10;
    static constexpr double lifetime=9;
    void Pass(ID3D11DeviceContext* ctx,Stage stage,ID3D11RenderTargetView* out,
              ID3D11ShaderResourceView* v=nullptr,ID3D11ShaderResourceView* d=nullptr,
              ID3D11ShaderResourceView* p=nullptr,ID3D11ShaderResourceView* color=nullptr) {
        ID3D11ShaderResourceView* inputs[]{v,d,p,color};
        // Unbind the preceding output before using it as an input.
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->PSSetShaderResources(0,4,inputs);
        ctx->OMSetRenderTargets(1,&out,nullptr);
        ctx->PSSetShader(programs[stage].Get(),nullptr,0);
        ctx->Draw(3,0);
    }
    void Reset(ID3D11DeviceContext* ctx) {
        ID3D11ShaderResourceView* empty[4]{};
        ctx->PSSetShaderResources(0,4,empty);
        for (auto& field : velocity) field={};
        for (auto& field : dye) field={};
        for (auto& field : pressure) field={};
        divergence={};
        ink=0;
    }
    HRESULT CreateFields(ID3D11Device* device,ID3D11DeviceContext* ctx) {
        for (auto& field : velocity) FLUID_CHECK(field.Allocate(device,gridW,gridH,DXGI_FORMAT_R16G16_FLOAT));
        FLUID_CHECK(divergence.Allocate(device,gridW,gridH,DXGI_FORMAT_R16G16_FLOAT));
        for (auto& field : pressure) FLUID_CHECK(field.Allocate(device,gridW,gridH,DXGI_FORMAT_R16_FLOAT));
        for (auto& field : dye) FLUID_CHECK(field.Allocate(device,width,height,DXGI_FORMAT_R11G11B10_FLOAT));
        const FLOAT zero[4]{};
        ctx->ClearRenderTargetView(velocity[0].write.Get(),zero);
        ctx->ClearRenderTargetView(pressure[0].write.Get(),zero);
        ctx->ClearRenderTargetView(dye[0].write.Get(),zero);
        return S_OK;
    }
public:
    HRESULT Open(ID3D11Device* device, pD3DCompile compile) {
        constexpr const char* entry[]{"advect","differences","jacobi","project","transport","display"};
        for (int i=0; i<Count; ++i) {
            ComPtr<ID3DBlob> code, errors;
            HRESULT hr=compile(shaders,sizeof(shaders)-1,nullptr,nullptr,nullptr,entry[i],"ps_4_0",
                               D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
            if (errors) OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
            FLUID_CHECK(hr);
            FLUID_CHECK(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&programs[i]));
        }
        D3D11_SAMPLER_DESC desc{};
        desc.Filter=D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        desc.AddressU=desc.AddressV=desc.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        desc.ComparisonFunc=D3D11_COMPARISON_NEVER;
        FLUID_CHECK(device->CreateSamplerState(&desc,&sampler));
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth=sizeof(Parameters);
        cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        return device->CreateBuffer(&cb,nullptr,&constants);
    }
    void Size(ID3D11DeviceContext* ctx,UINT w,UINT h) {
        Reset(ctx);
        width=w; height=h;
        UINT large=w>h ? w : h;
        UINT small=w<h ? w : h;
        // The velocity solve has its own fixed spatial scale independent of
        // desktop DPI. Dye is transported at the full displayed resolution.
        float scale=fminf(1.f,fminf(252.f/small,768.f/large));
        gridW=UINT(fmaxf(1,w*scale+.5f)); gridH=UINT(fmaxf(1,h*scale+.5f));
        data.cellX=1.f/gridW; data.cellY=1.f/gridH;
        data.pixelX=1.f/width; data.pixelY=1.f/height;
        pending=tracking=false;
        rest=lifetime;
    }
    void Leave() { tracking=false; }
    void Move(float x,float y,bool press) {
        if (tracking && x==data.endX && y==data.endY && !press) return;
        if (!tracking || rest>.22) {
            data.startX=x; data.startY=y;
        }
        tracking=pending=true;
        data.endX=x; data.endY=y;
        data.strength=press ? 1.85f : 1.f;
        rest=0;
    }
    bool Awake() const {return rest<lifetime;}
    HRESULT Draw(ID3D11Device* device,ID3D11DeviceContext* ctx,ID3D11RenderTargetView* out,
                 double elapsed,float audio) {
        if (!pending) rest+=elapsed;
        const bool live=Awake();
        const D3D11_VIEWPORT full{0,0,(float)width,(float)height,0,1};
        ctx->PSSetSamplers(0,1,sampler.GetAddressOf());
        ctx->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        data.dt=(float)fmax(.004,fmin(.045,elapsed));
        data.audio=audio;
        data.hue+=data.dt*2.3f;
        if (!pending) data.strength=0;
        if (live) {
            if (!velocity[0].read) FLUID_CHECK(CreateFields(device,ctx));
            const D3D11_VIEWPORT grid{0,0,(float)gridW,(float)gridH,0,1};
            ctx->UpdateSubresource(constants.Get(),0,nullptr,&data,0,0);
            ctx->RSSetViewports(1,&grid);
            Pass(ctx,Advect,velocity[1].write.Get(),velocity[0].read.Get());
            Pass(ctx,Derivatives,divergence.write.Get(),velocity[1].read.Get());
            // Warm start the pressure Poisson solve from the preceding step.
            for (unsigned i=0;i<10;++i)
                Pass(ctx,Relax,pressure[1-(i&1)].write.Get(),nullptr,divergence.read.Get(),pressure[i&1].read.Get());
            Pass(ctx,Project,velocity[0].write.Get(),velocity[1].read.Get(),divergence.read.Get(),pressure[0].read.Get());
            ctx->RSSetViewports(1,&full);
            Pass(ctx,Dye,dye[1-ink].write.Get(),velocity[0].read.Get(),nullptr,nullptr,dye[ink].read.Get());
            ink=1-ink;
        } else {
            if (velocity[0].read) Reset(ctx);
            ctx->RSSetViewports(1,&full);
        }
        data.strength=(float)fmin(1,fmax(0,lifetime-rest));
        ctx->UpdateSubresource(constants.Get(),0,nullptr,&data,0,0);
        Pass(ctx,Display,out,velocity[0].read.Get(),nullptr,nullptr,dye[ink].read.Get());
        pending=false;
        data.startX=data.endX; data.startY=data.endY;
        return S_OK;
    }
};
#undef FLUID_CHECK
} // namespace fluid

#include "renderer.h"
#include "pendulum.h"
#include "frame_timer.h"
#include <d2d1_1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <new>
#include <cwchar>

#ifdef WISPWALL_REST_PIXELS
void InspectPendulumFrame(ID2D1RenderTarget* target);
#endif

namespace {
using namespace D2D1;
using namespace physics;
using Microsoft::WRL::ComPtr;
using Point = D2D1_POINT_2F;
constexpr UINT cyan = 0x5aebff, pink = 0xff5aff, ice = 0xddf9ff;
// Match the canvas HSV mapping in CSS pixels/second. Hue itself advances
// with simulation time, so changing the display rate won't recolor the trail.
UINT Spectrum(float hue, float speed) {
    float h = fmodf(hue + speed*.03f,360.f)/60.f;
    float value = float(clamp(.55 + speed*.0018,.55,.98));
    float chroma = value * float(clamp(.55 + speed*.002,.55,.95));
    auto channel = [=](float offset) {
        float k = fmodf(h+offset,6.f);
        float intensity = float(clamp(2 - fabsf(k-3),0,1));
        return UINT(255*(value-chroma*intensity)+.5f);
    };
    return (channel(0)<<16) | (channel(4)<<8) | channel(2);
}
#define TRY(call) do { HRESULT hr_ = (call); if (FAILED(hr_)) return hr_; } while (0)

struct Module {
    HMODULE handle = nullptr;
    ~Module() { if (handle) FreeLibrary(handle); }
    FARPROC get(const wchar_t* dll, const char* function) {
        handle = LoadLibraryExW(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return handle ? GetProcAddress(handle, function) : nullptr;
    }
};

class Pendulum final : public Renderer {
    HWND window{};
    FrameTimer timer;
    Module d2d, dwrite;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1HwndRenderTarget> display;
    ComPtr<ID2D1BitmapRenderTarget> canvas;
    ComPtr<ID2D1DeviceContext> blend;
    ComPtr<ID2D1Bitmap> accumulated;
    ID2D1RenderTarget* rt = nullptr;
    bool clear = true;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1Bitmap> sky, orbs[2];
    ComPtr<IDWriteFactory> text;
    ComPtr<IDWriteTextFormat> font;
    ComPtr<IDWriteTextLayout> timeText, dateText, fpsText, dragText, keys[10], values[10];
    bool readout = false;
    float panelWidth = 720;
    unsigned refresh = 60;
    State state = initial();
    Options config;
    Statistics stats;
    float width = 0, height = 0, length = 0, unit = 1, clockX = 0, clockY = 0;
    Point pivot{}, down{}, hudOrigin{}, ripple{}, mouse{-10000,-10000};
    Point displayedA{}, displayedB{};
    float hue = 0, radius = 12, dpi = 1;
    UINT rippleColor = pink;
    int drag = 0;
    double last = 0, next = 0, remainder = 0, hz = 1, lastMove = 0;
    double vx = 0, vy = 0, flash = -2, measured = 0, bucket = 0;
    unsigned samples = 0;
    bool playing = false, expanded = false, moved = false, frozen = false;
    bool settled = false, sleeping = false;
    SYSTEMTIME clock{};
    unsigned shownFps = 0;
    double lastReading = -1;

    double Now() const {
        LARGE_INTEGER n;
        QueryPerformanceCounter(&n);
        return n.QuadPart / hz;
    }
    unsigned Rate() const { return config.fps == 250 ? refresh : config.fps; }
    bool Holding() const { return drag == 1 || drag == 2; }
    bool Paused() const { return frozen || Holding() || settled; }
    void Wake() {
        // Coalesce input while a redraw is pending. In particular, repeated
        // mouse reports must not keep postponing the same one-shot timer.
        if (!playing || !sleeping) return;
        sleeping = false;
        const double now = Now();
        next = fmax(last + 1./Rate(), now + .001);
        HRESULT hr = timer.Arm(window, next-now);
        if (FAILED(hr)) PostMessageW(window, WM_RENDER_ERROR, hr, 0);
    }
    bool AtRest(double gravity) const {
        // Total mechanical energy above the downward equilibrium, in units
        // of m*g*L. Even if all of it becomes potential energy, the tip
        // can move at most L*sqrt(3*energy) from its resting position.
        // Testing speed alone would stop the pendulum at a turning point.
        const auto [a,b,u,v] = state;
        const double energy = 2*(1-cos(a)) + (1-cos(b))
            + (2*u*u + v*v + 2*u*v*cos(a-b))/(2*gravity);
        return 3*length*length*energy < .25*.25;
    }
    Point Joint(Point start, double angle) const {
        return {start.x + length * (float)sin(angle), start.y + length * (float)cos(angle)};
    }
    HRESULT Materials() {
        // The backdrop is static and low-frequency. Interpolate a tiny
        // opaque texture rather than shading multiple full-screen layers.
        constexpr UINT w = 128, h = 80;
        DWORD pixels[w*h];
        for (UINT y=0; y<h; ++y) for (UINT x=0; x<w; ++x) {
            const float u = x/float(w-1), v = y/float(h-1);
            auto glow = [=](float cx,float cy,float sx,float sy) {
                const float dx=(u-cx)*sx, dy=(v-cy)*sy;
                return expf(-(dx*dx+dy*dy));
            };
            float c = glow(.15f,.20f,4,2.6f), m = glow(.8f,.30f,4,2.6f);
            float b = glow(.53f,.54f,2.1f,1.7f);
            UINT red = UINT(5+6*c+12*m+4*b), green = UINT(7+14*c+5*m+7*b);
            UINT blue = UINT(20+15*c+15*m+12*b);
            pixels[x+y*w] = 0xff000000u | (red<<16) | (green<<8) | blue;
        }
        auto props = BitmapProperties(PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE));
        TRY(rt->CreateBitmap(SizeU(w,h),pixels,4*w,props,&sky));
        for (unsigned i=0; i<2; ++i) {
            const UINT color = i ? pink : cyan;
            const D2D1_GRADIENT_STOP halo[] = {
                {0,ColorF(color,.95f)}, {.095f,ColorF(color,.95f)},
                {.412f,ColorF(color,.15f)}, {1,ColorF(0,0.f)}
            };
            const D2D1_GRADIENT_STOP core[] = {
                {0,ColorF(0xffffff,.95f)}, {.19f,ColorF(0xffffff,.95f)},
                {.47f,ColorF(color,.95f)}, {1,ColorF(color,.15f)}
            };
            // Cache the two glow sprites, including specular highlights. At
            // least 2x supersampling for the live bob and the fading echoes.
            ComPtr<ID2D1BitmapRenderTarget> sprite;
            float extent = ceilf(2.55f*radius*2);
            float r = extent/2.55f;
            Point p{extent,extent};
            TRY(rt->CreateCompatibleRenderTarget(SizeF(2*extent,2*extent),&sprite));
            ComPtr<ID2D1GradientStopCollection> rim, inner;
            ComPtr<ID2D1RadialGradientBrush> glow, body;
            ComPtr<ID2D1SolidColorBrush> gloss;
            TRY(sprite->CreateGradientStopCollection(halo,ARRAYSIZE(halo),&rim));
            TRY(sprite->CreateGradientStopCollection(core,ARRAYSIZE(core),&inner));
            TRY(sprite->CreateRadialGradientBrush(RadialGradientBrushProperties(
                p,{},2.1f*r,2.1f*r),rim.Get(),&glow));
            TRY(sprite->CreateRadialGradientBrush(RadialGradientBrushProperties(
                p,{-.25f*r,-.35f*r},1.05f*r,1.05f*r),inner.Get(),&body));
            TRY(sprite->CreateSolidColorBrush(ColorF(color,.22f),&gloss));
            sprite->BeginDraw();
            sprite->Clear(ColorF(0,0.f));
            sprite->FillRectangle(RectF(0,0,2*extent,2*extent),glow.Get());
            sprite->FillEllipse(Ellipse(p,r,r),body.Get());
            sprite->DrawEllipse(Ellipse(p,r,r),gloss.Get(),1.6f*unit);
            gloss->SetColor(ColorF(0xffffff,.50f));
            sprite->FillEllipse(Ellipse({p.x-r*.34f,p.y-r*.44f},.32f*r,.32f*r),gloss.Get());
            TRY(sprite->EndDraw());
            TRY(sprite->GetBitmap(&orbs[i]));
        }
        return S_OK;
    }
    HRESULT Size() {
        RECT rect{};
        if (!GetClientRect(window, &rect) || IsRectEmpty(&rect)) return E_FAIL;
        width = (float)rect.right;
        height = (float)rect.bottom;
        float base = width < height ? width : height;
        dpi = GetDpiForWindow(window)/96.f;
        unit = float(clamp(dpi,.5,base/460));
        radius = float(clamp(base * .012, 8*dpi, 16*dpi));
        length = base * .26f;
        pivot = {width * .5f, height * .22f};
        // Keep both HUD columns readable even on narrow portrait screens.
        unit = float(clamp(unit,.1,width/464));
        panelWidth = float(clamp(width/unit-24,440,720));
        clockX = (width-panelWidth*unit)*.5f;
        clockY = 14*unit;
        MONITORINFOEXW monitor{};
        monitor.cbSize = sizeof(monitor);
        DEVMODEW mode{};
        mode.dmSize = sizeof(mode);
        if (GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor) &&
            EnumDisplaySettingsW(monitor.szDevice,ENUM_CURRENT_SETTINGS,&mode) &&
            mode.dmDisplayFrequency > 1) refresh = mode.dmDisplayFrequency;
        readout = false;
        clear = true;
        const auto size = SizeU(UINT(fmaxf(1,width*config.scale/100)), UINT(fmaxf(1,height*config.scale/100)));
        canvas.Reset();
        accumulated.Reset();
        blend.Reset();
        if (!display) {
            TRY(factory->CreateHwndRenderTarget(RenderTargetProperties(),
                HwndRenderTargetProperties(window, size, D2D1_PRESENT_OPTIONS_IMMEDIATELY), &display));
            TRY(display->CreateSolidColorBrush(ColorF(ice), &brush));
        } else {
            TRY(display->Resize(size));
        }
        display->SetDpi(96,96);
        display->SetTransform(Matrix3x2F::Scale(size.width/width, size.height/height));
        // Retain one full-resolution GPU surface. Only the latest segment is
        // drawn each frame. The HUD stays separate so text never leaves trails.
        // At 7% fade, 8-bit feedback can stall several code values above
        // the background and leave a permanent imprint of a bright stroke.
        auto format = PixelFormat(DXGI_FORMAT_R16G16B16A16_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED);
        if (FAILED(display->CreateCompatibleRenderTarget(nullptr,nullptr,&format,
                D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE,&canvas)))
            TRY(display->CreateCompatibleRenderTarget(&canvas));
        TRY(canvas.As(&blend));
        TRY(canvas->GetBitmap(&accumulated));
        canvas->SetDpi(96,96);
        canvas->SetTransform(Matrix3x2F::Scale(size.width/width, size.height/height));
        rt = display.Get();
        return Materials();
    }
    ID2D1Brush* Ink(UINT rgb, float alpha = 1) {
        brush->SetColor(ColorF(rgb, alpha));
        return brush.Get();
    }
    void Line(Point a, Point b, UINT color, float opacity, float weight) {
        rt->DrawLine(a, b, Ink(color, opacity), weight*unit);
    }
    void Grid(bool still) {
        rt->DrawBitmap(sky.Get(),RectF(0,0,width,height),clear || still ? 1.f : .07f);
        constexpr UINT grid = 0x78dcff;
        float spacing = unit*46, reach = unit*140;
        float left = fmodf(.25f*pivot.x,spacing), top = fmodf(.25f*pivot.y,spacing);
        auto strength = [=](float distance) {
            float d = distance / reach;
            const float alpha = .06f + (fabsf(d) < 1.76f ? .94f*.22f*expf(-d*d) : 0.f);
            // A single clean frame needs the steady-state grid contrast of
            // repeated source-over strokes with a 7% background fade.
            return still ? alpha/(.07f + .93f*alpha) : alpha;
        };
        for (float x = left; x < width; x += spacing) {
            float at = x;
            Line({at,0},{at,height},grid,strength(x-mouse.x),1);
        }
        for (float y = top; y < height; y += spacing) {
            float at = y;
            Line({0,at},{width,at},grid,strength(y-mouse.y),1);
        }
    }
    void Crosshair() {
        if (mouse.x < 0 || mouse.y < 0 || mouse.x >= width || mouse.y >= height) return;
        const float spacing = unit*46;
        float left = fmodf(.25f*pivot.x,spacing), top = fmodf(.25f*pivot.y,spacing);
        Point p{left + roundf((mouse.x-left)/spacing)*spacing,
                top + roundf((mouse.y-top)/spacing)*spacing};
        for (int i=0; i<2; ++i) {
            float weight = i ? 1.f : 6.f, a = i ? .94f : .49f;
            Line({p.x-14*unit,p.y},{p.x+14*unit,p.y},cyan,a,weight);
            Line({p.x,p.y-14*unit},{p.x,p.y+14*unit},cyan,a,weight);
            rt->DrawEllipse(Ellipse(p,10*unit,10*unit), Ink(pink,.75f*a),weight*unit);
        }
    }
    void Orb(Point p, unsigned i, float alpha) {
        const float size = 2.55f*radius;
        rt->DrawBitmap(orbs[i].Get(),RectF(p.x-size,p.y-size,p.x+size,p.y+size),alpha);
    }
    void Rod(Point a, Point b, UINT rgb) {
        Line(a,b,rgb,.05f,8);
        Line(a,b,rgb,rgb == cyan ? .20f : .18f,3.8f);
        Line(a,b,rgb,.65f,1.4f);
    }

    void Layout(ComPtr<IDWriteTextLayout>& layout, const wchar_t* label) {
        text->CreateTextLayout(label,(UINT)wcslen(label),font.Get(),550,60,&layout);
    }
    void Label(IDWriteTextLayout* layout, float x, float y, float size, UINT color) {
        if (!layout) return;
        const float scale = unit * size / 18;
        D2D1_MATRIX_3X2_F transform;
        rt->GetTransform(&transform);
        rt->SetTransform(Matrix3x2F::Scale(scale,scale) *
                         Matrix3x2F::Translation(clockX+x*unit,clockY+y*unit) * transform);
        rt->DrawTextLayout({},layout,Ink(color),D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
        rt->SetTransform(transform);
    }
    void Hud() {
        SYSTEMTIME t;
        GetLocalTime(&t);
        wchar_t line[80];
        if (!clock.wYear || t.wSecond != clock.wSecond || t.wMinute != clock.wMinute) {
            clock = t;
            swprintf(line,80,L"%02u:%02u:%02u",t.wHour,t.wMinute,t.wSecond);
            Layout(timeText,line);
            swprintf(line,80,L"%04u-%02u-%02u",t.wYear,t.wMonth,t.wDay);
            Layout(dateText,line);
        }
        const auto card = RoundedRect(RectF(clockX,clockY,clockX+230*unit,clockY+45*unit),14*unit,14*unit);
        const bool hover = mouse.x >= clockX && mouse.x <= clockX+230*unit &&
                           mouse.y >= clockY && mouse.y <= clockY+45*unit;
        rt->DrawRoundedRectangle(card,Ink(cyan,.035f),16*unit);
        rt->DrawRoundedRectangle(card,Ink(cyan,.055f),6*unit);
        rt->FillRoundedRectangle(card,Ink(0x0a1327,.82f));
        rt->DrawRoundedRectangle(card,Ink(cyan,hover ? .65f : .31f),unit);
        Label(timeText.Get(),15,10,22,hover ? 0xffffff : ice);
        Label(dateText.Get(),131,18,14,0xa8cddf);
        if (!expanded) return;
        if (!readout || stats.seconds-lastReading >= .24 || shownFps != config.fps) {
            lastReading = stats.seconds;
            auto size = rt->GetPixelSize();
            const bool paused = Paused();
            swprintf(line,80,L"%.1f",measured); Layout(values[0],line);
            swprintf(line,80,L"%.2f",measured ? 1000/measured : 0); Layout(values[1],line);
            Layout(values[2],paused ? L"0.0000 s" : L"0.0056 s");
            Layout(values[3],L"0.0056 s");
            swprintf(line,80,L"%u × %u",size.width,size.height); Layout(values[4],line);
            swprintf(line,80,L"%.2f",dpi); Layout(values[5],line);
            Layout(values[6],L"0.070"); Layout(values[7],paused ? L"YES" : L"NO");
            Layout(values[8],L"1750"); Layout(values[9],L"0.012");
            shownFps = config.fps;
            if (shownFps == 250) Layout(fpsText,L"FPS Limit  MAX");
            else {
                swprintf(line,80,L"FPS Limit  %u",config.fps);
                Layout(fpsText,line);
            }
            readout = true;
        }
        auto panel = RoundedRect(RectF(clockX,clockY+55*unit,clockX+panelWidth*unit,
                                     clockY+304*unit),16*unit,16*unit);
        rt->FillRoundedRectangle(panel,Ink(0x0a1327,.92f));
        rt->DrawRoundedRectangle(panel,Ink(cyan,.27f),unit);
        Label(fpsText.Get(),16,68,14,ice);
        Line({clockX+150*unit,clockY+77*unit},{clockX+(panelWidth-22)*unit,clockY+77*unit},cyan,.25f,4);
        const float x = clockX + (150 + clamp((config.fps-30.)/220,0,1)*(panelWidth-172))*unit;
        rt->FillEllipse(Ellipse({x,clockY+77*unit},7*unit,7*unit),Ink(cyan));
        for (int i=0;i<10;++i) {
            const float cell = panelWidth/2-20;
            const float x0 = 14 + (i%2)*(cell+12), y = 100 + (i/2)*39;
            rt->FillRoundedRectangle(RoundedRect(RectF(clockX+x0*unit,clockY+y*unit,
                clockX+(x0+cell)*unit,clockY+(y+32)*unit),10*unit,10*unit),Ink(0x030916,.67f));
            Label(keys[i].Get(),x0+10,y+8,13,0xa8cddf);
            Label(values[i].Get(),x0+cell-95,y+8,13,ice);
        }
    }

    HRESULT DrawCanvas(double elapsed, bool still) {
        rt = canvas.Get();
        rt->BeginDraw();
        Grid(still);
        blend->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_ADD);
        // Display the fraction of the next step without integrating it twice.
        // Even a panel refreshing above 180 Hz gets distinct bob positions.
        double fraction = Holding() ? 0 : remainder;
        Point a = Joint(pivot,state.a+fraction*state.u), b = Joint(a,state.b+fraction*state.v);
        if (!clear && !Paused()) {
            float speed = hypotf(b.x-displayedB.x,b.y-displayedB.y)/float(dpi*fmax(.0001,elapsed));
            hue = fmodf(hue+54.f*float(elapsed),360.f);
            const UINT color = Spectrum(hue,speed);
            Line(displayedB,b,color,.063f,10);
            Line(displayedB,b,color,.18f,4.5f);
            Line(displayedB,b,color,.95f,1.8f);
        }
        clear = false;
        displayedA = a;
        displayedB = b;
        Rod(pivot,a,cyan);
        Rod(a,b,pink);
        rt->FillEllipse(Ellipse(pivot,radius*1.2f,radius*1.2f),Ink(0x78dcff,still ? .72f : .08f));
        rt->FillEllipse(Ellipse(pivot,radius*.6f,radius*.6f),Ink(0xc8f0ff,still ? .80f : .22f));
        Orb(a,0,1);
        Orb(b,1,1);
        float age = (float)(stats.seconds - flash);
        if (!still && age < .75f) {
            const float r = (6 + age*312)*unit, alpha = .85f*expf(-5*age);
            rt->DrawEllipse(Ellipse(ripple,r,r),Ink(rippleColor,alpha*.3f),8*unit);
            rt->DrawEllipse(Ellipse(ripple,r,r),Ink(rippleColor,alpha),2*unit);
        }
        if (Holding() && !still) {
            Point start = drag == 1 ? a : b;
            float speed = float(hypot(vx,vy));
            float len = float(clamp(speed*.05,12*unit,140*unit));
            float angle = float(atan2(vy,vx));
            Point end{start.x+len*cosf(angle),start.y+len*sinf(angle)};
            UINT color = drag==1 ? cyan : pink;
            Line(start,end,color,.18f,8);
            Line(start,end,color,.88f,2.2f);
            for (int side=-1; side<=1; side+=2) {
                float a = angle+side*.65f;
                Line(end,{end.x-10*unit*cosf(a),end.y-10*unit*sinf(a)},color,.86f,2.2f);
            }
        }
        blend->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
        return rt->EndDraw();
    }

    HRESULT Frame() {
        const double now = Now(), elapsed = now-last;
        const unsigned fps = Rate();
        last = now;
        stats.seconds += elapsed;
        if (!Paused()) {
            remainder += clamp(elapsed, 0, 1.0/fps + .075);
            const double gravity = 1750.0 * GetDpiForWindow(window) / (96 * length);
            while (remainder >= dt) {
                step(state, gravity);
                remainder -= dt;
            }
            if (AtRest(gravity)) {
                state = {};
                remainder = 0;
                settled = true;
                readout = false;
            }
        }
        // Active drags keep the normal feedback. After the throw velocity
        // expires, replace all old strokes once and reuse the clean bitmap
        // for clock ticks. Only input or a resize invalidates that frame.
        const bool still = Holding() ? mouse.x < 0 || now-lastMove >= .1 : (frozen || settled);
        HRESULT hr = still && sleeping && !clear ? S_OK : DrawCanvas(elapsed,still);
        rt = display.Get();
        if (SUCCEEDED(hr)) {
            rt->BeginDraw();
            rt->DrawBitmap(accumulated.Get(),RectF(0,0,width,height));
            Crosshair();
#ifdef WISPWALL_REST_PIXELS
            InspectPendulumFrame(rt);
#endif
            if (Holding()) {
                Point start = drag == 1 ? displayedA : displayedB;
                Label(dragText.Get(),(start.x-clockX)/unit+14,(start.y-clockY)/unit-28,12,ice);
            }
            Hud();
            hr = rt->EndDraw();
        }
        if (hr == D2DERR_RECREATE_TARGET) {
            brush.Reset(); display.Reset();
            TRY(Size());
        } else {
            TRY(hr);
            ++stats.frames;
            ++samples;
        }
        if (stats.seconds - bucket >= 1) {
            measured = samples / (stats.seconds - bucket);
            samples = 0;
            bucket = stats.seconds;
        }
        const double end = Now();
        sleeping = still && !clear;
        if (sleeping) {
            next = end;
            SYSTEMTIME t;
            GetLocalTime(&t);
            return timer.Arm(window,(1001 - t.wMilliseconds)/1000.);
        }
        next += 1.0/fps;
        if (next <= end) {
            const auto skipped = 1 + (ULONGLONG)((end-next)*fps);
            next += skipped/(double)fps;
            stats.dropped += skipped;
        }
        return timer.Arm(window,next-end);
    }

public:
    HRESULT Open(HWND w, const wchar_t*, const Options& options) override {
        window = w;
        config = options;
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        hz = (double)frequency.QuadPart;
        using FactoryFn = HRESULT(WINAPI*)(D2D1_FACTORY_TYPE, REFIID, const D2D1_FACTORY_OPTIONS*, void**);
        auto make = reinterpret_cast<FactoryFn>(d2d.get(L"d2d1.dll","D2D1CreateFactory"));
        auto write = reinterpret_cast<decltype(&DWriteCreateFactory)>(dwrite.get(L"dwrite.dll","DWriteCreateFactory"));
        if (!make || !write) return E_NOINTERFACE;
        TRY(make(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr,
                 reinterpret_cast<void**>(factory.GetAddressOf())));
        TRY(write(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                  reinterpret_cast<IUnknown**>(text.GetAddressOf())));
        TRY(text->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,18,L"en-US",&font));
        constexpr const wchar_t* labels[] = {L"FPS",L"Frame ms",L"dt (phys)",L"dt avg",
            L"Canvas",L"DPR",L"trailAlpha",L"paused",L"g",L"damping"};
        for (int i=0;i<10;++i) Layout(keys[i],labels[i]);
        Layout(dragText,L"drag → release to throw");
        return Size();
    }
    HRESULT SetPlaying(bool play) override {
        if (playing == play) return S_OK;
        playing = play;
        if (!play) { drag = 0; sleeping = false; timer.Stop(); return S_OK; }
        last = next = Now();
        return Frame();
    }
    void Resize() override {
        if (rt && FAILED(Size())) PostMessageW(window,WM_RENDER_ERROR,E_FAIL,0);
        else Wake();
    }
    void Message(UINT msg, WPARAM id, LPARAM) override {
        if (msg == WM_TIMER && id == 1 && playing) {
            HRESULT hr = Frame();
            if (FAILED(hr)) PostMessageW(window, WM_RENDER_ERROR, hr, 0);
        }
    }
    void Mouse(UINT msg, WPARAM, POINT pos) override {
        Point p{(float)pos.x,(float)pos.y};
        // On a captured release outside the desktop the host passes the
        // last valid point to finish the throw. It is not a pointer re-entry.
        const bool outside = p.x < 0 || p.y < 0 || p.x >= width || p.y >= height;
        const bool hidden = msg == WM_MOUSELEAVE || outside ||
                            (msg == WM_LBUTTONUP && mouse.x < 0);
        const Point hover = hidden ? Point{-10000,-10000} : p;
        const bool changed = hover.x != mouse.x || hover.y != mouse.y;
        if (msg == WM_MOUSELEAVE && !changed) return;
        if (msg == WM_MOUSEMOVE && !changed && (!Holding() || (p.x == down.x && p.y == down.y))) return;
        mouse = hover;
        // Hover alone invalidates the grid even when physics is asleep.
        Wake();
        if (msg == WM_MOUSELEAVE || (msg == WM_MOUSEMOVE && !drag)) return;
        const bool wasPaused = Paused();
        Point a = Joint(pivot,state.a), b = Joint(a,state.b);
        const double now = Now();
        if (msg == WM_LBUTTONDOWN) {
            down = p;
            hudOrigin = {clockX,clockY};
            moved = false;
            lastMove = now;
            vx = vy = 0;
            float x = (p.x-clockX)/unit, y = (p.y-clockY)/unit;
            if (x >= 0 && x < 230 && y >= 0 && y < 45) drag = 3;
            else if (expanded && x>=0 && x<panelWidth && y>=55 && y<304)
                drag = y<=95 && x>=140 ? 4 : 6;
            else if (hypot(p.x-displayedB.x,p.y-displayedB.y) <= 1.6f*radius) drag = 2;
            else if (hypot(p.x-displayedA.x,p.y-displayedA.y) <= 1.6f*radius) drag = 1;
            else drag = 5;
            if (Holding()) settled = false;
        }
        if (!drag) return;
        const float dx = p.x-down.x, dy = p.y-down.y;
        if (hypot(dx,dy) > 4*unit) moved = true;
        if (msg == WM_LBUTTONUP) {
            if (drag == 3 && !moved) expanded = !expanded;
            if (drag == 5 && !moved) frozen = !frozen;
            if (drag == 1 || drag == 2) {
                if (now-lastMove > .1) vx = vy = 0;
                const double theta = drag == 1 ? state.a : state.b;
                const double kick = clamp((cos(theta)*vx - sin(theta)*vy)/length, -34, 34);
                if (drag == 1) state.u = kick;
                else state.v = kick;
                frozen = false;
                ripple = drag == 1 ? a : b;
                rippleColor = drag == 1 ? cyan : pink;
                flash = stats.seconds;
            }
            drag = 0;
        } else if (drag == 3) {
            clockX = (float)clamp(hudOrigin.x+dx, 0, width-panelWidth*unit);
            clockY = (float)clamp(hudOrigin.y+dy, 0, height-304*unit);
        } else if (drag == 4) {
            config.fps = 30+5*(unsigned)clamp(.5+((p.x-clockX)/unit-150)*44/(panelWidth-172),0,44);
            if (config.fps == 245) config.fps = 240;
        } else if ((drag == 1 || drag == 2) && msg == WM_MOUSEMOVE) {
            double x = p.x-pivot.x, y = p.y-pivot.y;
            double angle = atan2(x,y);
            if (drag == 1) {
                state.a = angle;
                Point joint = Joint(pivot,state.a);
                state.b = atan2(p.x-joint.x,p.y-joint.y);
            }
            else {
                double half = acos(clamp(hypot(x,y)/(2*length),0,1));
                if (sin(state.b-state.a) < 0) half = -half;
                state.a = angle-half;
                state.b = angle+half;
            }
            state.u = state.v = 0;
            double seconds = clamp(now-lastMove, .004, .2);
            vx = dx/seconds;
            vy = dy/seconds;
            down = p;
            lastMove = now;
        }
        if (Paused() != wasPaused) readout = false;
        if (wasPaused && !Paused()) last = now;
    }
    Statistics Stats() override { return stats; }
    ~Pendulum() override { SetPlaying(false); }
};
} // namespace
Renderer* CreatePendulum() { return new(std::nothrow) Pendulum; }

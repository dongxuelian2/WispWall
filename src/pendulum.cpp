#include "renderer.h"
#include "pendulum.h"
#include "frame_timer.h"
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <new>
#include <cwchar>

namespace {
using namespace D2D1;
using namespace physics;
using Microsoft::WRL::ComPtr;
using Point = D2D1_POINT_2F;
constexpr UINT cyan = 0x51e3ff, pink = 0xff63dc, ice = 0xddf9ff;
constexpr int history = 180;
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
    ComPtr<ID2D1HwndRenderTarget> rt;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<IDWriteFactory> text;
    ComPtr<IDWriteTextFormat> font;
    State state = initial();
    Options config;
    Statistics stats;
    float width = 0, height = 0, length = 0, unit = 1, clockX = 0, clockY = 0;
    Point pivot{}, trail[history]{}, down{}, hudOrigin{}, ripple{};
    int cursor = 0, filled = 0, drag = 0;
    double last = 0, next = 0, remainder = 0, hz = 1, lastMove = 0;
    double vx = 0, vy = 0, flash = -2, measured = 0, bucket = 0;
    unsigned samples = 0;
    bool playing = false, expanded = false, moved = false, frozen = false;
    SYSTEMTIME clock{};
    wchar_t stamp[64]{};

    double Now() const {
        LARGE_INTEGER n;
        QueryPerformanceCounter(&n);
        return n.QuadPart / hz;
    }
    Point Joint(Point start, double angle) const {
        return {start.x + length * (float)sin(angle), start.y + length * (float)cos(angle)};
    }
    void Record() {
        trail[cursor] = Joint(Joint(pivot, state.a), state.b);
        cursor = (cursor + 1) % history;
        if (filled < history) ++filled;
    }
    HRESULT Size() {
        RECT rect{};
        if (!GetClientRect(window, &rect) || IsRectEmpty(&rect)) return E_FAIL;
        width = (float)rect.right;
        height = (float)rect.bottom;
        float base = width < height ? width : height;
        unit = base / 1000;
        length = base * .26f;
        pivot = {width * .5f, height * .22f};
        clockX = width*.5f - 124*unit;
        clockY = 28*unit;
        filled = 0;
        const auto size = SizeU(UINT(width*config.scale/100), UINT(height*config.scale/100));
        if (!rt) {
            TRY(factory->CreateHwndRenderTarget(RenderTargetProperties(),
                HwndRenderTargetProperties(window, size, D2D1_PRESENT_OPTIONS_IMMEDIATELY), &rt));
            TRY(rt->CreateSolidColorBrush(ColorF(ice), &brush));
        } else {
            TRY(rt->Resize(size));
        }
        rt->SetDpi(96,96);
        rt->SetTransform(Matrix3x2F::Scale(size.width/width, size.height/height));
        return S_OK;
    }
    ID2D1Brush* Ink(UINT rgb, float alpha = 1) {
        brush->SetColor(ColorF(rgb, alpha));
        return brush.Get();
    }
    void Line(Point a, Point b, UINT color, float opacity, float weight) {
        rt->DrawLine(a, b, Ink(color, opacity), weight*unit);
    }
    void Orb(Point p, UINT rgb) {
        for (int i = 6; i >= 1; --i) {
            const float radius = (10 + 4*i)*unit;
            rt->FillEllipse(Ellipse(p, radius, radius), Ink(rgb, .17f/i));
        }
        rt->FillEllipse(Ellipse(p, 11*unit, 11*unit), Ink(rgb));
        p.x -= 2*unit; p.y -= 3*unit;
        rt->FillEllipse(Ellipse(p, 6*unit, 6*unit), Ink(0xffffff, .86f));
    }
    void Rod(Point a, Point b, UINT rgb) {
        Line(a,b,rgb,.07f,12);
        Line(a,b,rgb,.24f,4);
        Line(a,b,rgb,.96f,1.4f);
    }
    void Label(const wchar_t* value, float x, float y, float size, UINT color) {
        const float scale = unit * size / 18;
        D2D1_MATRIX_3X2_F transform;
        rt->GetTransform(&transform);
        rt->SetTransform(Matrix3x2F::Scale(scale,scale) * Matrix3x2F::Translation(x,y) * transform);
        rt->DrawText(value, (UINT)wcslen(value), font.Get(), RectF(0,0,500,64), Ink(color));
        rt->SetTransform(transform);
    }
    void Hud() {
        SYSTEMTIME t;
        GetLocalTime(&t);
        if (!clock.wYear || t.wSecond != clock.wSecond || t.wMinute != clock.wMinute) {
            clock = t;
            swprintf(stamp, 64, L"%02u:%02u:%02u    %04u-%02u-%02u", t.wHour,t.wMinute,t.wSecond,
                     t.wYear,t.wMonth,t.wDay);
        }
        const auto card = RoundedRect(RectF(clockX, clockY, clockX + 248*unit,
                    clockY + (expanded ? 108 : 42)*unit), 9*unit, 9*unit);
        rt->FillRoundedRectangle(card, Ink(0x0c1b30, .94f));
        rt->DrawRoundedRectangle(card, Ink(cyan, .33f), unit);
        Label(stamp, clockX + 16*unit, clockY + 10*unit, 18, ice);
        if (!expanded) return;
        wchar_t info[80];
        swprintf(info, 80, L"%.1f fps   RK4 180 Hz   %u%%", measured, config.scale);
        Label(info, clockX+16*unit, clockY+44*unit, 14, cyan);
        swprintf(info, 80, L"%2u fps", config.fps);
        Label(info, clockX+16*unit, clockY+75*unit, 14, ice);
        Line({clockX+86*unit,clockY+84*unit},{clockX+230*unit,clockY+84*unit},cyan,.35f,3);
        const float x = clockX + (86 + (config.fps-1)*144.f/59)*unit;
        rt->FillEllipse(Ellipse({x,clockY+84*unit},6*unit,6*unit), Ink(cyan));
    }

    HRESULT Frame() {
        const double now = Now(), elapsed = now-last;
        last = now;
        stats.seconds += elapsed;
        if (!frozen && drag != 1 && drag != 2) {
            remainder += clamp(elapsed, 0, 1.0/config.fps + .075);
            const double gravity = 1750.0 * GetDpiForWindow(window) / (96 * length);
            while (remainder >= dt) {
                step(state, gravity);
                Record();
                remainder -= dt;
            }
        }
        rt->BeginDraw();
        rt->Clear(ColorF(0x050817));
        float grid = unit*50;
        for (float x = fmodf(pivot.x,grid); x < width; x += grid)
            Line({x,0},{x,height},cyan,.045f,1);
        for (float y = fmodf(pivot.y,grid); y < height; y += grid)
            Line({0,y},{width,y},cyan,.045f,1);
        for (int i = 1; i <= 2; ++i)
            rt->DrawEllipse(Ellipse(pivot,length*i,length*i), Ink(cyan,.085f),unit);
        for (int i = filled-1; i > 0; --i) {
            int k = (cursor + history-1-i) % history;
            float f = 1.f - i/float(history);
            float alpha = f*f*f;
            Point a = trail[k], b = trail[(k+1)%history];
            Line(a,b,pink,alpha*.14f,8);
            Line(a,b,pink,alpha,2.4f);
        }
        Point a = Joint(pivot,state.a), b = Joint(a,state.b);
        Rod(pivot,a,cyan);
        Rod(a,b,pink);
        rt->DrawEllipse(Ellipse(pivot,11*unit,11*unit),Ink(cyan,.5f),unit);
        rt->FillEllipse(Ellipse(pivot,4*unit,4*unit),Ink(ice));
        Orb(a,cyan);
        Orb(b,pink);
        float age = (float)(stats.seconds - flash);
        if (age < .5f) {
            const float r = (16 + age*172)*unit;
            rt->DrawEllipse(Ellipse(ripple,r,r),Ink(ice,.7f-age*1.4f),1.6f*unit);
        }
        if (drag == 1 || drag == 2) {
            Point start = drag == 1 ? a : b;
            Point end{start.x+(float)clamp(vx*.05,-120*unit,120*unit),
                      start.y+(float)clamp(vy*.05,-120*unit,120*unit)};
            Line(start,end,ice,.7f,2);
        }
        Hud();
        HRESULT hr = rt->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) {
            brush.Reset(); rt.Reset();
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
        if (frozen && !drag) {
            // A frozen experiment still shows the wall clock. Only redraw
            // when its seconds change, or immediately on direct interaction.
            next = end;
            SYSTEMTIME t;
            GetLocalTime(&t);
            return timer.Arm(window,(1001 - t.wMilliseconds)/1000.);
        }
        next += 1.0/config.fps;
        if (next <= end) {
            const auto skipped = 1 + (ULONGLONG)((end-next)*config.fps);
            next += skipped/(double)config.fps;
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
        return Size();
    }
    HRESULT SetPlaying(bool play) override {
        if (playing == play) return S_OK;
        playing = play;
        if (!play) { drag = 0; timer.Stop(); return S_OK; }
        last = next = Now();
        return Frame();
    }
    void Resize() override {
        if (rt && FAILED(Size())) PostMessageW(window,WM_RENDER_ERROR,E_FAIL,0);
    }
    void Message(UINT msg, WPARAM id, LPARAM) override {
        if (msg == WM_TIMER && id == 1 && playing) {
            HRESULT hr = Frame();
            if (FAILED(hr)) PostMessageW(window, WM_RENDER_ERROR, hr, 0);
        }
    }
    void Mouse(UINT msg, WPARAM, POINT pos) override {
        Point p{(float)pos.x,(float)pos.y};
        Point a = Joint(pivot,state.a), b = Joint(a,state.b);
        const double now = Now();
        if (msg == WM_LBUTTONDOWN) {
            down = p;
            hudOrigin = {clockX,clockY};
            moved = false;
            lastMove = now;
            vx = vy = 0;
            float x = (p.x-clockX)/unit, y = (p.y-clockY)/unit;
            if (x >= 0 && x < 248 && y >= 0 && y < (expanded ? 108 : 42))
                drag = y > 66 ? 4 : 3;
            else if (hypot(p.x-b.x,p.y-b.y) <= 23*unit) drag = 2;
            else if (hypot(p.x-a.x,p.y-a.y) <= 23*unit) drag = 1;
            else drag = 5;
        }
        if (!drag) return;
        const bool wasFrozen = frozen;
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
                flash = stats.seconds;
            }
            drag = 0;
        } else if (drag == 3) {
            clockX = (float)clamp(hudOrigin.x+dx, 0, width-248*unit);
            clockY = (float)clamp(hudOrigin.y+dy, 0, height-108*unit);
        } else if (drag == 4) {
            config.fps = (unsigned)clamp(1.5 + ((p.x-clockX)/unit-86)*59/144, 1, 60);
        } else if ((drag == 1 || drag == 2) && msg == WM_MOUSEMOVE) {
            double x = p.x-pivot.x, y = p.y-pivot.y;
            double angle = atan2(x,y);
            if (drag == 1) state.a = angle;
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
            filled = 0;
        }
        if (wasFrozen || frozen) {
            next = last = now;
            timer.Arm(window,.001);
        }
    }
    Statistics Stats() override { return stats; }
    ~Pendulum() override { SetPlaying(false); }
};
} // namespace
Renderer* CreatePendulum() { return new(std::nothrow) Pendulum; }

#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../src/elements.cpp"
#include <cassert>
#include <cstdio>

// Use the production message path with a controlled clock. Never modify the
// user's system animation preferences just to check reduced-motion behavior.
double ticks=100;
bool motion=true;
void TestReversal() {
    Card c;
    c.Aim({1,0},100,true);
    Pose p=c.At(185);
    assert(p.lift>.3f && p.lift<.7f);
    c.Aim({1,1},185,true);
    assert(c.At(185).lift==p.lift && c.At(185).zoom==0);
    p=c.At(365);
    assert(p.lift>.5f && p.zoom>.3f && p.zoom<.7f);
    c.Aim({},365,true);
    assert(c.At(365).lift==p.lift && c.At(365).zoom==p.zoom);
    assert(!c.At(700).lift && !c.At(700).zoom);
}

void Test(int w,int h, int chosen) {
    HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC",L"",WS_POPUP,
                                0,0,w,h,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(hwnd && !IsWindowVisible(hwnd));
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth=w;
    bitmap.bmiHeader.biHeight=-h;
    bitmap.bmiHeader.biPlanes=1;
    bitmap.bmiHeader.biBitCount=32;
    BYTE* bits=nullptr;
    HBITMAP pixels=CreateDIBSection(dc,&bitmap,DIB_RGB_COLORS,reinterpret_cast<void**>(&bits),nullptr,0);
    HGDIOBJ old=SelectObject(dc,pixels);
    assert(pixels);
    Renderer* player=new Elements([]{return ticks;},[]{return motion;});
    assert(player && SUCCEEDED(player->Open(hwnd,L":elements",{})));
    player->Paint(dc);
    assert(!player->Stats().frames);
    assert(SUCCEEDED(player->SetPlaying(true)));
    player->Paint(dc);
    assert(player->Stats().frames==1);
    Layout layout{};
    layout.Reset(hwnd);
    auto Center = [](RECT r){ return POINT{(r.left+r.right)/2,(r.top+r.bottom)/2}; };
    auto At = [&](int z){ return Center(layout.Tile(z)); };
    auto Click = [&](POINT p){
        player->Mouse(WM_LBUTTONDOWN,MK_LBUTTON,p);
        player->Mouse(WM_LBUTTONUP,0,p);
    };
    auto PaintRect = [&](RECT r){
        int state = SaveDC(dc);
        IntersectClipRect(dc,r.left,r.top,r.right,r.bottom);
        player->Paint(dc);
        RestoreDC(dc,state);
    };
    auto Edge = [&](int z){
        RECT r=layout.Tile(z);
        int x=z==chosen+1 ? r.right-layout.Px(.042f)-1 : r.left+layout.Px(.042f);
        return GetPixel(dc,x,(r.top+r.bottom)/2);
    };
    COLORREF baseline[119]{};
    for (int z=1; z<=118; ++z) {
        assert(layout.Hit(At(z))==z);
        baseline[z]=Edge(z);
        assert(baseline[z]!=CLR_INVALID && baseline[z]!=bg);
    }
    assert(!layout.Hit(Center(layout.Panel())));
    assert(!layout.Hit(Center(layout.Tile(3,6))));
    assert(!layout.Hit(Center(layout.Tile(3,7))));

    auto Advance = [&](int ms){
        ticks+=ms;
        player->Message(WM_TIMER,animationTimer,0);
    };
    auto CheckIdle = [&](){
        MSG pending{};
        while (PeekMessageW(&pending,hwnd,WM_TIMER,WM_TIMER,PM_REMOVE)) {}
        // A stale tick must not re-arm either the one-shot or fallback timer.
        Advance(1);
        Sleep(45);
        assert(!PeekMessageW(&pending,hwnd,WM_TIMER,WM_TIMER,PM_REMOVE));
        assert(!KillTimer(hwnd,animationTimer));
    };
    // A real WM_TIMER arrives during expansion and is disarmed at rest.
    auto p=At(chosen);
    player->Mouse(WM_MOUSEMOVE,0,p);
    Sleep(55);
    MSG msg{};
    assert(PeekMessageW(&msg,hwnd,WM_TIMER,WM_TIMER,PM_REMOVE));
    const auto timer=msg.wParam;
    assert(timer==animationTimer);
    ticks+=200;
    player->Message(msg.message,timer,msg.lParam);
    CheckIdle();
    PaintRect(layout.Tile(chosen));
    assert(Edge(chosen)!=baseline[chosen]);
    auto adjacent=chosen+1;
    player->Mouse(WM_MOUSEMOVE,0,At(adjacent));
    Advance(65);
    player->Paint(dc);
    assert(Edge(chosen)!=baseline[chosen] && Edge(adjacent)!=baseline[adjacent]);
    player->Mouse(WM_MOUSEMOVE,0,p); // reverse while the neighbor is still lifting
    Advance(200);
    player->Paint(dc);
    assert(Edge(chosen)!=baseline[chosen] && Edge(adjacent)==baseline[adjacent]);
    assert(!KillTimer(hwnd,timer));

    Click(p);
    player->Mouse(WM_MOUSEMOVE,0,At(2));
    Advance(90);
    player->Paint(dc);
    auto half=Edge(1);
    Advance(320);
    player->Paint(dc);
    assert(half!=baseline[1] && half!=Edge(1));
    assert(Edge(1)!=baseline[1]); // the rest of the table is dimmed
    Advance(2050);
    CheckIdle(); // orbit must stop even if pinned
    assert(SUCCEEDED(player->SetPlaying(false)));
    assert(!KillTimer(hwnd,timer));
    assert(SUCCEEDED(player->SetPlaying(true)));
    player->Paint(dc);
    assert(Edge(1)!=baseline[1]); // pin survives a pause
    Click(p);
    Advance(110);
    player->Paint(dc);
    assert(Edge(1)!=baseline[1]);
    Advance(250);
    player->Paint(dc);
    assert(Edge(1)==baseline[1]);
    for (int i=1; i<=118; ++i) {
        player->Mouse(WM_MOUSEMOVE,0,At(i));
        Advance(28);
        PaintRect(layout.Tile(i));
        assert(Edge(i)!=CLR_INVALID);
    }
    player->Mouse(WM_MOUSELEAVE,0,p);
    Advance(230);
    CheckIdle();

    for (int i=0; i<families; ++i) {
        auto point=Center(layout.FamilyLabel(i));
        assert(layout.Hit(point)==-1-legend[i]);
        player->Mouse(WM_MOUSEMOVE,0,point);
        Advance(230);
        player->Paint(dc);
        for (int z=1; z<=118; ++z)
            assert((Edge(z)==baseline[z])==(elements[z-1].family==legend[i]));
        Click(point);
        player->Mouse(WM_MOUSELEAVE,0,point);
        Advance(230);
        PaintRect(layout.Tile(1));
        assert((Edge(1)==baseline[1])==(legend[i]==OtherNonmetal));
        Click(point);
        Advance(230);
        PaintRect(layout.Tile(1));
        assert(Edge(1)==baseline[1]);
    }
    CheckIdle();
    player->Mouse(WM_MOUSEMOVE,0,p);
    Advance(35);
    motion=false;
    Advance(10);
    CheckIdle();
    Click(p);
    player->Paint(dc);
    assert(Edge(1)!=baseline[1] && !KillTimer(hwnd,timer));
    Click(p);
    player->Paint(dc);
    assert(Edge(1)==baseline[1] && !KillTimer(hwnd,timer));
    CheckIdle();
    motion=true;

    POINT start=Center(layout.Panel()), end{0,0};
    DWORD count=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    player->Mouse(WM_LBUTTONDOWN,MK_LBUTTON,start);
    player->Mouse(WM_MOUSEMOVE,MK_LBUTTON,end);
    player->Paint(dc);
    layout.ox=layout.work.left;
    layout.oy=layout.work.top;
    for(int i=1;i<=118;++i) assert(Edge(i)==baseline[i]);
    end={start.x+20,start.y+20};
    player->Mouse(WM_MOUSEMOVE,MK_LBUTTON,end);
    player->Paint(dc);
    assert(GetPixel(dc,layout.ox+layout.Px(.042f),layout.oy+layout.step/2)==bg);
    player->Mouse(WM_LBUTTONUP,0,end);
    assert(count==GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS));
    assert(!KillTimer(hwnd,timer));

    for(int i=0;i<40;++i) player->Resize();
    assert(count==GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS));
    printf("%dx%d: 118 elements, 10 filters, hover reversal, pin fade, drag, reduced motion, idle and resizes passed (%lu GDI objects).\n",w,h,count);
    auto n=player->Stats().frames;
    assert(SUCCEEDED(player->SetPlaying(false)));
    player->Mouse(WM_MOUSEMOVE,0,p);
    player->Paint(dc);
    assert(player->Stats().frames==n);
    assert(SUCCEEDED(player->SetPlaying(true)));
    player->Paint(dc);
    assert(player->Stats().frames==n+1);
    delete player;
    SelectObject(dc,old);
    DeleteObject(pixels);
    DeleteDC(dc);
    DestroyWindow(hwnd);
}
int main() {
    TestReversal();
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Test(1920,1080,26);
    Test(1280,720,116);
    CoUninitialize();
}

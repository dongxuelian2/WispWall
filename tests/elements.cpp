#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../src/elements.cpp"
#include <cassert>
#include <cstdio>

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
    Renderer* player=CreateElements();
    assert(player && SUCCEEDED(player->Open(hwnd,L":elements",{})));
    player->Paint(dc);
    assert(!player->Stats().frames);
    assert(SUCCEEDED(player->SetPlaying(true)));
    player->Paint(dc);
    assert(player->Stats().frames==1);
    auto At = [&](int z){
       auto &e=elements[z-1];
       float p=std::fmin(w/20.75f,(h-h/20)/11.32f);
       int ox=(w-int(18*p+.5))/2+int(.62*p+.5);
       int oy=(h-h/20-int(11.20*p+.5))/2+int(1.75*p+.5);
       return POINT{LONG(ox+(e.col-.5)*p),LONG(oy+(e.row-.5+(e.row>7?.357:0))*p)};
    };
    auto p=At(chosen);
    player->Mouse(WM_MOUSEMOVE,0,p);
    player->Paint(dc);
    auto color=GetPixel(dc,p.x+int(w*.013),p.y+int(w*.013));
    printf("%d x %d, element %d @%ld,%ld = 0x%lx wanted 0x%lx\n",w,h,chosen,p.x,p.y,color,palette[elements[chosen-1].family].ink);
    assert(color==palette[elements[chosen-1].family].ink);
    player->Mouse(WM_LBUTTONDOWN,MK_LBUTTON,p);
    player->Mouse(WM_LBUTTONUP,0,p);
    player->Mouse(WM_MOUSEMOVE,0,At(2));
    player->Paint(dc);
    assert(GetPixel(dc,p.x+int(w*.013),p.y+int(w*.013))==color);
    player->Mouse(WM_LBUTTONDOWN,MK_LBUTTON,p);
    player->Mouse(WM_LBUTTONUP,0,p);
    for(int i=1; i<=118; ++i) {
        auto pt = At(i);
        player->Mouse(WM_MOUSEMOVE,0,pt);
        player->Paint(dc);
        auto got = GetPixel(dc,pt.x+int(w*.018),pt.y+int(w*.017));
        assert(got==palette[elements[i-1].family].ink);
    }
    DWORD count=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    for(int i=0;i<40;++i) player->Resize();
    assert(count==GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS));
    printf("118 hover targets and 40 resizes passed, %lu GDI objects.\n",count);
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
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Test(1920,1080,26);
    Test(1280,720,116);
    CoUninitialize();
}

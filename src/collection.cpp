#include "collection.h"
#include "collection_fetch.h"
#include "ui.h"
#include <roapi.h>
#include <shellapi.h>
#include <strsafe.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <new>
#include <utility>

namespace {
using namespace collection;
using Microsoft::WRL::ComPtr;
constexpr int slots=3, refresh=4001, repo=4002, previous=4003, next=4004, first=4010;
constexpr COLORREF paper=RGB(245,246,250), ink=RGB(28,34,51), muted=RGB(83,94,116),
                   accent=RGB(72,69,201), line=RGB(222,226,236), white=RGB(255,255,255);
constexpr auto failed=L"无法启动合集任务，请稍后重试。";

HBITMAP Decode(const Cover& image) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> rgb;
    UINT w,h;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
       FAILED(factory->CreateStream(&stream)) ||
       FAILED(stream->InitializeFromMemory(image.bytes.get(),image.size)) ||
       FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder)) ||
       FAILED(decoder->GetFrame(0,&frame)) || FAILED(frame->GetSize(&w,&h)) ||
       !w || !h || w>4096 || h>4096 || w*h>4096*2160) return nullptr;
    ComPtr<IWICBitmapScaler> scaler;
    IWICBitmapSource* src=frame.Get();
    if(std::max(w,h)>960) {
        int side=std::max(w,h);
        w=std::max(1,MulDiv(w,960,side));
        h=std::max(1,MulDiv(h,960,side));
        if(FAILED(factory->CreateBitmapScaler(&scaler)) ||
           FAILED(scaler->Initialize(src,w,h,WICBitmapInterpolationModeFant))) return nullptr;
        src=scaler.Get();
    }
    if(FAILED(factory->CreateFormatConverter(&rgb)) ||
       FAILED(rgb->Initialize(src,GUID_WICPixelFormat32bppBGR,WICBitmapDitherTypeNone,nullptr,0,
                              WICBitmapPaletteTypeCustom))) return nullptr;
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),LONG(w),-LONG(h),1,32,BI_RGB,0,0,0,0,0};
    void* pixels=nullptr;
    HBITMAP bmp=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(bmp && FAILED(rgb->CopyPixels(nullptr,4*w,4*w*h,static_cast<BYTE*>(pixels)))) {
        DeleteObject(bmp);
        return nullptr;
    }
    return bmp;
}

// UI and thread pool own one reference each. Workers never touch a window or
// panel. Abandoning a request cannot deliver results to a newly opened page.
enum class Task { List, Preview, Download };
struct Job {
    volatile LONG refs=1, done=0, cancel=0, received=0;
    Task task;
    std::unique_ptr<Catalog> catalog;
    Item item;
    Cover cover;
    HBITMAP bmp=nullptr;
    bool installed=false;
    wchar_t path[1024]{};
    const wchar_t* error=nullptr;

    ~Job() { if(bmp) DeleteObject(bmp); }
    void Release() { if(!InterlockedDecrement(&refs)) delete this; }
    static DWORD WINAPI Run(void* arg) {
        auto j=static_cast<Job*>(arg);
        if(FAILED(RoInitialize(RO_INIT_MULTITHREADED))) j->error=failed;
        else {
            if(j->task==Task::List) {
                j->catalog.reset(new(std::nothrow) Catalog);
                j->error=j->catalog ? FetchCatalog(*j->catalog,&j->cancel) : failed;
            } else if(j->task==Task::Preview) {
                j->error=FetchCover(j->item,j->cover,&j->cancel);
                if(!j->error) j->bmp=Decode(j->cover);
                j->installed=Installed(j->item,j->path,&j->cancel);
            } else j->error=Download(j->item,j->path,j->cover.bytes?&j->cover:nullptr,&j->cancel,&j->received);
            RoUninitialize();
        }
        InterlockedExchange(&j->done,1);
        j->Release();
        return 0;
    }
};

void Drop(Job*& j) {
    if(j) {
        InterlockedExchange(&j->cancel,1);
        std::exchange(j,nullptr)->Release();
    }
}
bool Done(Job* j) { return j && InterlockedCompareExchange(&j->done,0,0); }

struct Tile {
    Job* pending=nullptr;
    HBITMAP bmp=nullptr;
    Cover cover;
    bool installed=false;
    RECT rect{};
    void Clear() {
        Drop(pending);
        if(bmp) DeleteObject(std::exchange(bmp,nullptr));
        cover={};
        installed=false;
    }
};

void Round(HDC dc,RECT r,int radius,COLORREF color,COLORREF edge) {
    auto brush=SelectObject(dc,GetStockObject(DC_BRUSH));
    auto pen=SelectObject(dc,GetStockObject(DC_PEN));
    SetDCBrushColor(dc,color);
    SetDCPenColor(dc,edge);
    RoundRect(dc,r.left,r.top,r.right,r.bottom,radius,radius);
    SelectObject(dc,pen);
    SelectObject(dc,brush);
}

struct Panel;
Panel* panel=nullptr;
struct Panel {
    HWND window=nullptr;
    int dpi=0, page=0, index=-1, percent=0;
    int w=0,h=0,x=0,top=0,bottom=0,coverHeight=0;
    HFONT normal=nullptr,title=nullptr,heading=nullptr;
    bool visible=false,apply=false;
    Job *list=nullptr,*download=nullptr;
    std::unique_ptr<Catalog> catalog;
    Tile tiles[slots];
    const wchar_t* message=nullptr;
    bool warning=false;
    ~Panel() {
        Unload();
        Drop(download);
        Fonts(0);
    }
    int S(int v) const { return MulDiv(v,dpi,96); }
    int Count() const { return catalog ? catalog->count : 0; }
    int Start() const { return page*slots; }
    int Shown() const { return std::clamp(Count()-Start(),0,slots); }
    void Fonts(int value) {
        if(dpi==value) return;
        dpi=value;
        auto reset=[&](HFONT& f,int size,int weight) {
            if(f) DeleteObject(f);
            f=dpi ? CreateFontW(-S(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI") : nullptr;
        };
        reset(normal,14,400);
        reset(title,17,600);
        reset(heading,22,600);
    }
    void Note(const wchar_t* text,bool error=false) {
        message=text;
        warning=error;
    }
    void Unload() {
        Drop(list);
        for(auto& t:tiles) t.Clear();
        if(window && !download) KillTimer(window,1);
    }
    void Begin(Job*& slot,Task task,int item=-1,Cover* thumb=nullptr) {
        Job* job=new(std::nothrow) Job;
        if(job) {
            job->task=task;
            if(item>=0) job->item=catalog->items[item];
            if(thumb) job->cover=std::move(*thumb);
            job->refs=2;
            if(SetTimer(window,1,80,nullptr) && QueueUserWorkItem(Job::Run,job,WT_EXECUTEDEFAULT)) {
                slot=job;
                return;
            }
            delete job;
        }
        Note(failed,true);
    }
    void LoadPage(int number) {
        Unload();
        page=number;
        for(int i=0;i<Shown();++i) Begin(tiles[i].pending,Task::Preview,Start()+i);
        Layout();
    }
    void Refresh() {
        if(download || list) return;
        Note(nullptr);
        Begin(list,Task::List);
        Layout();
    }
    void Press(int id) {
        if(id==repo) {
            ShellExecuteW(window,L"open",L"https://github.com/dongxuelian2/WispWall-Collection",
                          nullptr,nullptr,SW_SHOWNORMAL);
        } else if(download) {
            if(id==first+index-Start()) {
                InterlockedExchange(&download->cancel,1);
                Layout();
            }
        } else if(id==refresh) Refresh();
        else if(!list) {
            if(id==next && Start()+slots<Count()) LoadPage(page+1);
            if(id==previous && page) LoadPage(page-1);
            int i=id-first;
            if(i<0 || i>=Shown()) return;
            auto& tile=tiles[i];
            if(tile.pending) return;
            Note(nullptr);
            index=Start()+i;
            apply=tile.installed;
            percent=0;
            Begin(download,Task::Download,index,&tile.cover);
            Layout();
        }
    }
    void Poll() {
        bool update=false;
        if(Done(list)) {
            if(list->error) Note(list->error,true);
            else {
                catalog=std::move(list->catalog);
                Note(nullptr);
                LoadPage(0);
            }
            Drop(list);
            update=true;
        }
        bool busy=list!=nullptr;
        for(auto& t:tiles) {
            if(Done(t.pending)) {
                t.bmp=std::exchange(t.pending->bmp,nullptr);
                t.cover=std::move(t.pending->cover);
                t.installed=t.installed || t.pending->installed;
                Drop(t.pending);
                update=true;
            }
            busy|=t.pending!=nullptr;
        }
        if(Done(download)) {
            Job* j=std::exchange(download,nullptr);
            // A cancellation can arrive after MoveFile but before this tick.
            if(!j->error) tiles[index-Start()].installed=true;
            if(j->cancel) Note(j->error?L"已取消下载。":L"已取消操作，文件已保存到本机。");
            else if(j->error) Note(j->error,true);
            else {
                HWND owner=window;
                bool ok=ImportCollection(j->path,apply);
                // Applying can run a nested message loop (e.g. driver errors).
                if(panel!=this || panel->window!=owner) { j->Release(); return; }
                if(!ok) Note(apply?L"文件已保存，应用失败。请在本地壁纸中重试。":L"文件已保存，未能加入本地库。",true);
                else Note(apply?L"已应用壁纸。":L"已下载到本地壁纸。点击「应用壁纸」即可使用。");
            }
            j->Release();
            update=true;
        } else if(download) {
            int p=int(100LL*InterlockedCompareExchange(&download->received,0,0)/download->item.size);
            if(p!=percent) {
                percent=p;
                RECT area{0,bottom,w,h};
                InvalidateRect(window,&area,FALSE);
            }
        }
        if(!busy && !download) KillTimer(window,1);
        if(update && visible) Layout();
    }

    void Control(int id,const wchar_t* text,int left,int y,int width,int height,bool show,bool enabled) {
        HWND child=GetDlgItem(window,id);
        if(!child) child=CreateWindowW(L"BUTTON",text,WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
            0,0,0,0,window,HMENU(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        if(!show) { ShowWindow(child,SW_HIDE); return; }
        wchar_t old[64]{};
        GetWindowTextW(child,old,ARRAYSIZE(old));
        if(lstrcmpW(old,text)) SetWindowTextW(child,text);
        SetWindowPos(child,nullptr,left,y,width,height,SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
        EnableWindow(child,enabled);
        InvalidateRect(child,nullptr,FALSE);
    }
    void Layout() {
        if(!visible) return;
        Fonts(GetDpiForWindow(window));
        RECT client{};
        GetClientRect(window,&client);
        w=client.right; h=client.bottom;
        x=std::max(S(20),(w-S(1420))/2);
        int gap=S(16),width=(w-2*x-2*gap)/slots;
        top=S(h<S(490)?62:78);
        coverHeight=std::max(S(64),std::min((width-2)*9/16,h-top-S(210)));
        bottom=top+coverHeight+S(150);
        int y=(top-S(34))/2;
        bool idle=!download && !list;
        Control(repo,L"GitHub  ↗",w-x-S(190),y,S(98),S(34),true,true);
        Control(refresh,list?L"刷新中…":L"刷新",w-x-S(82),y,S(82),S(34),true,idle);
        for(int i=0;i<slots;++i) {
            auto& tile=tiles[i];
            int l=x+i*(width+gap);
            tile.rect={l,top,l+width,bottom};
            bool active=download && index==Start()+i;
            const wchar_t* label=active ? (download->cancel?L"取消中…":apply?L"取消应用":L"取消下载") :
                                 tile.pending?L"正在检查…":tile.installed?L"应用壁纸":L"下载到本地";
            Control(first+i,label,l+S(16),bottom-S(53),width-S(32),S(37),
                    i<Shown(),(idle && !tile.pending) || (active && !download->cancel));
        }
        Control(previous,L"上一页",w-x-S(212),bottom+S(14),S(72),S(32),Count()>slots,idle && page);
        Control(next,L"下一页",w-x-S(72),bottom+S(14),S(72),S(32),Count()>slots,idle && Start()+slots<Count());
        InvalidateRect(window,nullptr,FALSE);
    }
    void Label(HDC dc,const wchar_t* text,RECT r,HFONT f,COLORREF color,UINT flags=DT_LEFT|DT_SINGLELINE|DT_VCENTER) {
        auto old=SelectObject(dc,f);
        SetTextColor(dc,color);
        SetBkMode(dc,TRANSPARENT);
        DrawTextW(dc,text,-1,&r,flags|DT_NOPREFIX|DT_END_ELLIPSIS);
        SelectObject(dc,old);
    }
    void Button(const DRAWITEMSTRUCT& d) {
        int i=int(d.CtlID)-first;
        bool action=i>=0 && i<slots;
        bool disabled=(d.itemState & ODS_DISABLED)!=0;
        bool primary=action && !disabled && !download && !tiles[i].installed;
        bool pressed=(d.itemState & ODS_SELECTED)!=0;
        COLORREF color=disabled?RGB(235,237,244):primary?(pressed?RGB(53,50,168):accent):
                       pressed?RGB(218,219,249):action?RGB(237,236,255):white;
        SetDCBrushColor(d.hDC,action?white:paper);
        FillRect(d.hDC,&d.rcItem,HBRUSH(GetStockObject(DC_BRUSH)));
        Round(d.hDC,d.rcItem,S(14),color,action?color:line);
        wchar_t text[64]{};
        GetWindowTextW(d.hwndItem,text,ARRAYSIZE(text));
        Label(d.hDC,text,d.rcItem,normal,primary?white:disabled?muted:action?accent:ink,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        if((d.itemState&(ODS_FOCUS|ODS_NOFOCUSRECT))==ODS_FOCUS) {
            RECT f=d.rcItem;
            InflateRect(&f,-S(4),-S(4));
            DrawFocusRect(d.hDC,&f);
        }
    }
    void Card(HDC dc,int i) {
        auto& tile=tiles[i];
        auto& item=catalog->items[Start()+i];
        auto r=tile.rect;
        int l=r.left+S(16),right=r.right-S(16),y=top+coverHeight;
        Round(dc,r,S(24),white,line);
        int state=SaveDC(dc);
        auto region=CreateRoundRectRgn(r.left+1,top+1,r.right,bottom,S(24),S(24));
        POINT origin{};
        GetViewportOrgEx(dc,&origin);
        OffsetRgn(region,origin.x,origin.y);
        ExtSelectClipRgn(dc,region,RGN_AND);
        DeleteObject(region);
        RECT cover{r.left+1,top+1,r.right-1,y};
        if(tile.bmp) {
            BITMAP bm{};
            GetObjectW(tile.bmp,sizeof(bm),&bm);
            auto src=CreateCompatibleDC(dc);
            auto old=SelectObject(src,tile.bmp);
            FillRect(dc,&cover,HBRUSH(GetStockObject(BLACK_BRUSH)));
            int width=cover.right-cover.left,height=cover.bottom-cover.top;
            int dw=std::min(width,MulDiv(height,bm.bmWidth,bm.bmHeight));
            int dh=std::min(height,MulDiv(width,bm.bmHeight,bm.bmWidth));
            SetStretchBltMode(dc,HALFTONE);
            SetBrushOrgEx(dc,0,0,nullptr);
            StretchBlt(dc,cover.left+(width-dw)/2,cover.top+(height-dh)/2,dw,dh,src,0,0,bm.bmWidth,bm.bmHeight,SRCCOPY);
            SelectObject(src,old);
            DeleteDC(src);
        } else {
            SetDCBrushColor(dc,RGB(232,235,243));
            FillRect(dc,&cover,HBRUSH(GetStockObject(DC_BRUSH)));
            Label(dc,tile.pending?L"正在加载封面…":L"封面暂不可用",cover,normal,muted,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        }
        RestoreDC(dc,state);
        wchar_t size[32];
        if(item.size>=1048576) StringCchPrintfW(size,32,L"%lu.%lu MB",item.size>>20,((item.size&1048575)*10)>>20);
        else StringCchPrintfW(size,32,L"%lu KB",(item.size+1023)/1024);
        Label(dc,item.title,{l,y+S(7),right-S(78),y+S(40)},title,ink);
        Label(dc,size,{right-S(85),y+S(8),right,y+S(40)},normal,muted,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
        Label(dc,item.description,{l,y+S(42),right,y+S(86)},normal,muted,DT_WORDBREAK|DT_EDITCONTROL);
    }
    void Paint(HDC dc) {
        RECT bounds{0,0,w,h};
        SetDCBrushColor(dc,paper);
        FillRect(dc,&bounds,HBRUSH(GetStockObject(DC_BRUSH)));
        Label(dc,L"壁纸合集",{x,0,x+S(104),top},heading,ink);
        Label(dc,L"WispWall-Collection",{x+S(108),S(3),w-x-S(200),top},normal,muted);
        if(!Count()) {
            Label(dc,list?L"正在从 GitHub 获取壁纸…":message?message:L"合集暂无壁纸。",
                  {x,top,w-x,h-S(50)},normal,warning?RGB(172,54,53):muted,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
            return;
        }
        for(int i=0;i<Shown();++i) if(RectVisible(dc,&tiles[i].rect)) Card(dc,i);
        wchar_t buf[160]{};
        if(Count()>slots) {
            StringCchPrintfW(buf,160,L"%d / %d",page+1,(Count()+slots-1)/slots);
            Label(dc,buf,{w-x-S(140),bottom,w-x-S(72),bottom+S(60)},normal,ink,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
        }
        const wchar_t* status=message;
        if(download) {
            if(download->cancel) status=L"正在取消下载…";
            else if(apply) status=L"正在校验本地文件…";
            else {
                StringCchPrintfW(buf,160,L"正在下载 %ls    %d%%",download->item.title,percent);
                status=buf;
            }
        } else if(list) status=L"正在更新合集…";
        if(!status) status=L"下载后可在「本地壁纸」中离线使用。";
        Label(dc,status,{x,bottom,w-x-(Count()>slots?S(220):0),bottom+S(60)},normal,
              warning?RGB(172,54,53):muted);
    }
};

LRESULT CALLBACK Proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(!panel) return DefWindowProcW(hwnd,msg,wp,lp);
    switch(msg) {
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: panel->Layout(); return 0;
    case WM_DRAWITEM: panel->Button(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
    case WM_COMMAND:
        if(HIWORD(wp)==BN_CLICKED) panel->Press(LOWORD(wp));
        return 0;
    case WM_TIMER: panel->Poll(); return 0;
    case WM_PRINTCLIENT: panel->Paint(HDC(wp)); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto target=BeginPaint(hwnd,&ps);
        auto dc=CreateCompatibleDC(target);
        auto r=ps.rcPaint;
        int width=r.right-r.left,height=r.bottom-r.top;
        auto buffer=CreateCompatibleBitmap(target,width,height);
        if(dc && buffer) {
            auto old=SelectObject(dc,buffer);
            SetViewportOrgEx(dc,-r.left,-r.top,nullptr);
            panel->Paint(dc);
            BitBlt(target,r.left,r.top,width,height,dc,r.left,r.top,SRCCOPY);
            SelectObject(dc,old);
        } else panel->Paint(target);
        if(buffer) DeleteObject(buffer);
        if(dc) DeleteDC(dc);
        EndPaint(hwnd,&ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
}

void LayoutCollection(RECT bounds) {
    if(panel) SetWindowPos(panel->window,HWND_TOP,bounds.left,bounds.top,
                          bounds.right-bounds.left,bounds.bottom-bounds.top,SWP_NOACTIVATE);
}
void ShowCollection(HWND owner,RECT bounds) {
    if(!panel) {
        WNDCLASSW cls{};
        cls.hInstance=GetModuleHandleW(nullptr);
        cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        cls.lpszClassName=L"WispWall.Collection";
        cls.lpfnWndProc=Proc;
        if(!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
        panel=new(std::nothrow) Panel;
        if(!panel) return;
        panel->window=CreateWindowExW(WS_EX_CONTROLPARENT,cls.lpszClassName,L"壁纸合集",
            WS_CHILD|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,0,0,0,0,owner,nullptr,cls.hInstance,nullptr);
        if(!panel->window) { CloseCollection(); return; }
    }
    LayoutCollection(bounds);
    panel->visible=true;
    if(panel->catalog) panel->LoadPage(panel->page);
    else panel->Refresh();
    ShowWindow(panel->window,SW_SHOWNOACTIVATE);
}
void HideCollection() {
    if(!panel) return;
    panel->visible=false;
    ShowWindow(panel->window,SW_HIDE);
    panel->Unload();
}
void CloseCollection() {
    if(!panel) return;
    auto closing=std::exchange(panel,nullptr);
    HWND window=closing->window;
    delete closing;
    if(window) DestroyWindow(window);
}
bool CollectionDownloading() { return panel && panel->download; }

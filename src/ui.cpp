#include "ui.h"
#include "resource.h"
#include "library.h"
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <strsafe.h>
#include <windowsx.h>
#include <cwchar>
#include <new>

namespace {
constexpr int pageSize=9, totalWidth=1008,totalHeight=656;
constexpr COLORREF paper=RGB(245,246,250), white=RGB(255,255,255), ink=RGB(28,34,51),
    muted=RGB(83,94,116), accent=RGB(72,69,201), faint=RGB(218,223,233),
    inactive=RGB(153,159,174), active=RGB(9,125,92);
constexpr UINT syncMessage=WM_APP+303;
struct Builtin {const wchar_t *key,*name,*hint;};
constexpr Builtin builtins[]={
    {L":pendulum",L"双摆",L"拖动摆球后松手。单击空白处暂停或继续，点时钟展开数据。"},
    {L":turbulence",L"湍流",L"划过桌面空白处搅动彩墨。停手后涡流会慢慢散开。"},
    {L":elements",L"元素周期表",L"移动鼠标查看元素详情，单击元素锁定选择。"},
    {L":starlight",L"星屑",L"移动鼠标，拨开 3,072 颗飘落的星屑。"},
    {L":aurora",L"极光",L"轻移鼠标，远近山峰与月亮随视角移动。"},
    {L":matrix",L"数字雨",L"掠过代码瀑布，点亮鼠标周围的字符。"},
    {L":sunset",L"霓虹落日",L"移动鼠标改变视角，穿过远山和霓虹网格。"}
};
const Builtin* Built(const Source& s) {
    for (auto& p : builtins) if (!lstrcmpiW(s.path,p.key)) return &p;
    return nullptr;
}
const wchar_t* Type(const Source& s) {
    if(s.path[0]==L':') return L"内置";
    switch(s.kind) {
    case Kind::Video:return L"视频";
    case Kind::Image:return L"图片";
    case Kind::Animation:return L"动图";
    case Kind::Web:return L"网页";
    default:return L"着色器";
    }
}
void Title(const Source& s,wchar_t (&name)[260]) {
    if(auto b=Built(s)) StringCchCopyW(name,260,b->name);
    else {
        StringCchCopyW(name,260,PathFindFileNameW(s.path));
        PathRemoveExtensionW(name);
    }
}
HWND dialog;
Library* lib;
bool loading,readOnly;
const wchar_t* catalogFile;
int order[Library::limit],filtered,selected,page,hot=-1,drag=-1,target=-1;
wchar_t current[1024],notice[128];
int dpi=96;
enum Font {Normal,Caption,Bold,Heading,Main,FontCount};
HFONT fonts[FontCount];
struct Thumbnail {
    HBITMAP image=nullptr;
    int index=-1;
    ULONG width=0,height=0,rate=0;
    ULONGLONG duration=0;
    void Reset() {
        if(image) DeleteObject(image);
        *this={};
    }
};
Thumbnail thumbs[pageSize];
int Scale(int x) {return MulDiv(x,dpi,96);}
RECT Box(int x,int y,int w,int h) {return {Scale(x),Scale(y),Scale(x+w),Scale(y+h)};}
HWND Item(int id){return GetDlgItem(dialog,id);}
LRESULT Send(int id,UINT msg,WPARAM a=0,LPARAM b=0){return SendDlgItemMessageW(dialog,id,msg,a,b);}
int At(int cell) {
    int i=page*pageSize+cell;
    return cell<0 || cell>=pageSize || i>=filtered ? -1 : order[i];
}
int Pos(int index) {
    for(int i=0;i<filtered;++i) if(order[i]==index) return i;
    return -1;
}
void Fill(HDC dc,RECT r,COLORREF c) {
    SetDCBrushColor(dc,c);
    FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}
void Round(HDC dc,RECT r,COLORREF c,int radius=9) {
    auto prev=SelectObject(dc,GetStockObject(DC_BRUSH));
    auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
    SetDCBrushColor(dc,c);
    RoundRect(dc,r.left,r.top,r.right+1,r.bottom+1,Scale(radius*2),Scale(radius*2));
    SelectObject(dc,pen);SelectObject(dc,prev);
}
void Text(HDC dc,const wchar_t* s,RECT r,Font font=Normal,COLORREF c=ink,
          UINT flags=DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS) {
    auto old=SelectObject(dc,fonts[font]);
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);
    DrawTextW(dc,s,-1,&r,flags|DT_NOPREFIX);
    SelectObject(dc,old);
}
// Only cache the current page. Browsing never starts a web or video player.
void VideoInfo(const wchar_t* file,Thumbnail& t) {
    constexpr GUID video={0x64440491,0x4c8b,0x11d1,{0x8b,0x70,8,0,0x36,0xb1,0x1a,3}};
    constexpr GUID media={0x64440490,0x4c8b,0x11d1,{0x8b,0x70,8,0,0x36,0xb1,0x1a,3}};
    IShellItem2* item=nullptr;
    if(SUCCEEDED(SHCreateItemFromParsingName(file,nullptr,IID_PPV_ARGS(&item)))) {
        item->GetUInt32({video,3},&t.width);
        item->GetUInt32({video,4},&t.height);
        item->GetUInt32({video,6},&t.rate);
        item->GetUInt64({media,3},&t.duration);
        item->Release();
    }
}
HBITMAP LoadCover(const Source& s,Thumbnail& t) {
    wchar_t path[1100]{};
    if(auto b=Built(s)) {
        wchar_t exe[1024];
        if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe)) || !PathRemoveFileSpecW(exe)) return nullptr;
        StringCchPrintfW(path,ARRAYSIZE(path),L"%ls\\examples\\covers\\%ls.jpg",exe,b->key+1);
    } else {
        if(s.kind!=Kind::Image && s.kind!=Kind::Animation && s.kind!=Kind::Video) return nullptr;
        Source check;
        if(ResolveSource(s.path,check) || check.kind!=s.kind) return nullptr;
        if(s.kind==Kind::Video) {
            VideoInfo(s.path,t);
            StringCchPrintfW(path,ARRAYSIZE(path),L"%ls.jpg",s.path);
        }
        if(!*path || ResolveSource(path,check)) StringCchCopyW(path,ARRAYSIZE(path),s.path);
    }
    IShellItemImageFactory* factory=nullptr;
    HBITMAP cover=nullptr;
    if(SUCCEEDED(SHCreateItemFromParsingName(path,nullptr,IID_PPV_ARGS(&factory)))) {
        factory->GetImage({480,270},SIIGBF_THUMBNAILONLY,&cover);
        factory->Release();
    }
    return cover;
}
void Picture(HDC dc,RECT r,int cell) {
    const int index=At(cell);
    if(index<0) return;
    auto& s=lib->items[index];
    auto& t=thumbs[cell];
    if(t.index!=index) {
        t.Reset(); t.index=index; t.image=LoadCover(s,t);
    }
    int save=SaveDC(dc);
    RECT region=r;
    LPtoDP(dc,reinterpret_cast<POINT*>(&region),2);
    HRGN clip=CreateRoundRectRgn(region.left,region.top,region.right+1,region.bottom+1,Scale(14),Scale(14));
    ExtSelectClipRgn(dc,clip,RGN_AND);
    DeleteObject(clip);
    BITMAP b{};
    if(t.image && GetObjectW(t.image,sizeof(b),&b)) {
        HDC mem=CreateCompatibleDC(dc);
        auto old=SelectObject(mem,t.image);
        SetStretchBltMode(dc,HALFTONE);
        SetBrushOrgEx(dc,0,0,nullptr);
        int w=b.bmWidth,h=b.bmHeight;
        if(w*9>h*16) w=h*16/9; else h=w*9/16;
        StretchBlt(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,mem,
                   (b.bmWidth-w)/2,(b.bmHeight-h)/2,w,h,SRCCOPY);
        SelectObject(mem,old);
        DeleteDC(mem);
    } else {
        Fill(dc,r,RGB(36,43,78));
        const auto ext=PathFindExtensionW(s.path);
        Text(dc,*ext ? ext+1 : Type(s),r,Heading,RGB(204,212,255),DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    RestoreDC(dc,save);
}
void ClearCovers(){for(auto& t:thumbs) t.Reset();}
bool CanMove() { return !lib->sort && GetWindowTextLengthW(Item(IDC_SEARCH))==0; }
void Notify(const wchar_t* s=L"") {
    StringCchCopyW(notice,ARRAYSIZE(notice),s);
    InvalidateRect(dialog,nullptr,FALSE);
}
void Save() {
    if(readOnly || !lib->Save(catalogFile)) Notify(L"库保存失败，本次变动暂时只在窗口内有效。");
}
void Paint(HDC dc) {
    Fill(dc,Box(0,0,totalWidth,totalHeight),paper);
    Fill(dc,Box(666,0,342,totalHeight),white);
    Fill(dc,Box(665,0,1,totalHeight),faint);
    Text(dc,L"壁纸库",Box(24,12,103,44),Main);
    wchar_t count[40]{};
    StringCchPrintfW(count,40,L"%d 款",filtered);
    Text(dc,count,Box(119,15,71,42),Normal,muted);
    Text(dc,L"显示器",Box(690,16,68,35),Bold);
    wchar_t pages[40];
    StringCchPrintfW(pages,40,L"%d / %d",page+1,filtered ? (filtered+8)/9:1);
    Text(dc,pages,Box(517,567,57,41),Caption,muted,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    if(!filtered) Text(dc,lib->count ? L"没有匹配的壁纸" : L"把文件拖进窗口，添加第一张壁纸",
             Box(22,170,622,94),Heading,muted,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    Fill(dc,Box(24,613,617,1),faint);
    Text(dc,*notice ? notice : L"双击应用  ·  拖动排序  ·  Delete 移出库，保留原文件",Box(25,616,615,36),Caption,*notice ? accent : muted);
    if(selected>=0) {
        auto& s=lib->items[selected];
        Picture(dc,Box(689,65,296,167),Pos(selected)%pageSize);
        wchar_t title[260];
        Title(s,title);
        Text(dc,title,Box(690,241,294,36),Heading);
        auto b=Built(s);
        const wchar_t* hint=b ? b->hint :
            s.kind==Kind::Video ? L"按源视频帧率静音循环播放。画面等比填充，遮挡后自动暂停。" :
            s.kind==Kind::Web ? L"网页自主管理动画帧率。请仅应用来自可信来源的网页。" :
            s.kind==Kind::Animation ? L"按原始帧延时循环。暂停时保留播放位置。" :
            s.kind==Kind::Image ? L"应用后更改 Windows 静态背景，无需后台渲染。" :
            L"使用显卡实时渲染。请仅加载可信着色器。";
        Text(dc,hint,Box(690,282,294,51),Normal,muted,DT_WORDBREAK|DT_END_ELLIPSIS);
    } else {
        Round(dc,Box(689,65,296,167),paper);
        Text(dc,L"选择要应用的壁纸",Box(689,65,296,167),Normal,muted,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    Fill(dc,Box(690,337,294,1),faint);
    if(selected>=0 && lib->items[selected].kind==Kind::Video) {
        auto& t=thumbs[Pos(selected)%pageSize];
        Text(dc,L"视频信息",Box(690,346,150,32),Bold);
        wchar_t res[32]=L"原始尺寸",fps[32]=L"原始帧率",length[32]=L"循环";
        if(t.width && t.height) StringCchPrintfW(res,32,L"%lu×%lu",t.width,t.height);
        if(t.rate) StringCchPrintfW(fps,32,L"%g FPS",t.rate*.001);
        if(t.duration) StringCchPrintfW(length,32,L"%.1f 秒",t.duration/10000000.);
        Text(dc,L"分辨率",Box(690,385,110,22),Caption,muted);
        Text(dc,L"帧率",Box(812,385,95,22),Caption,muted);
        Text(dc,L"时长",Box(917,385,67,22),Caption,muted);
        Text(dc,res,Box(690,410,117,29),Bold);
        Text(dc,fps,Box(812,410,100,29),Bold);
        Text(dc,length,Box(917,410,67,29),Bold);
        Text(dc,L"使用系统媒体引擎解码",Box(691,451,290,26),Caption,muted);
    } else {
        Text(dc,L"播放设置",Box(690,346,150,32),Bold);
        Text(dc,L"帧率 (FPS)",Box(690,385,95,22),Caption,muted);
        Text(dc,L"渲染 (%)",Box(793,385,95,22),Caption,muted);
        Text(dc,L"鼠标 (Hz)",Box(895,385,95,22),Caption,muted);
    }
    Fill(dc,Box(690,561,294,1),faint);
    wchar_t status[300]=L"当前未应用动态壁纸";
    if(*current) {
        Source s{};
        StringCchCopyW(s.path,ARRAYSIZE(s.path),current);
        wchar_t title[260];
        Title(s,title);
        StringCchPrintfW(status,300,L"已应用  ·  %ls",title);
    }
    Text(dc,status,Box(691,564,292,34),Caption,*current ? active : muted);
}
void Button(const DRAWITEMSTRUCT& item,HDC dc) {
    const int id=int(item.CtlID);
    auto r=item.rcItem;
    bool pressed=item.itemState&ODS_SELECTED,enabled=!(item.itemState&ODS_DISABLED);
    bool hover=id==hot;
    Fill(dc,r,(id==IDOK || id==IDC_DEFAULTS || id==IDCANCEL) ? white : paper);
    if(id>=IDC_CARD && id<IDC_CARD+pageSize) {
        int cell=id-IDC_CARD,n=At(cell);
        if(n<0) return;
        auto& s=lib->items[n];
        bool on=!lstrcmpiW(s.path,current);
        bool chosen=selected==n;
        Round(dc,r,id==target ? active : chosen ? accent : hover ? RGB(153,158,232) : faint,12);
        int border=Scale(chosen || id==target ? 2:1);
        InflateRect(&r,-border,-border);
        Round(dc,r,chosen ? RGB(237,238,255) : white,10);
        Picture(dc,Box(6,6,186,105),cell);
        wchar_t name[260]; Title(s,name);
        Text(dc,name,Box(12,112,130,37),Bold,chosen ? accent : ink);
        Text(dc,on ? L"已应用" : Type(s),Box(140,112,46,37),Caption,on ? active : muted,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
    } else {
        wchar_t name[48];
        GetWindowTextW(item.hwndItem,name,ARRAYSIZE(name));
        bool primary=id==IDOK || id==IDC_BROWSE;
        COLORREF bg=primary ? pressed ? RGB(47,43,157) : hover ? RGB(86,85,222) : accent :
                    pressed ? faint : hover ? RGB(230,232,252) : white;
        if(!enabled) bg=RGB(234,237,243);
        Round(dc,r,primary ? bg : faint,7);
        InflateRect(&r,-1,-1);
        Round(dc,r,bg,7);
        COLORREF fg=!enabled ? inactive : primary ? white : id==IDC_REMOVE ? RGB(175,57,65) : ink;
        Text(dc,name,r,id==IDOK ? Bold:Normal,fg,DT_VCENTER|DT_SINGLELINE|DT_CENTER);
    }
    if((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT)) {
        InflateRect(&r,-3,-3);
        DrawFocusRect(dc,&r);
    }
}
void BufferedButton(const DRAWITEMSTRUCT& item) {
    HDC dc=CreateCompatibleDC(item.hDC);
    auto bmp=CreateCompatibleBitmap(item.hDC,item.rcItem.right,item.rcItem.bottom);
    auto old=SelectObject(dc,bmp);
    Button(item,dc);
    BitBlt(item.hDC,0,0,item.rcItem.right,item.rcItem.bottom,dc,0,0,SRCCOPY);
    SelectObject(dc,old); DeleteObject(bmp);DeleteDC(dc);
}
unsigned MonitorChoice() {
    LRESULT choice=Send(IDC_MONITOR,CB_GETCURSEL);
    return choice==CB_ERR ? 1u:unsigned(choice);
}
BOOL CALLBACK AddDisplay(HMONITOR monitor,HDC,LPRECT,LPARAM counter) {
    MONITORINFO mi{};
    mi.cbSize=sizeof(mi);
    if(!GetMonitorInfoW(monitor,&mi)) return TRUE;
    const bool primary=(mi.dwFlags&MONITORINFOF_PRIMARY)!=0;
    const RECT& r=mi.rcMonitor;
    wchar_t name[64];
    unsigned id=primary ? 1 : (*reinterpret_cast<unsigned*>(counter))++;
    StringCchPrintfW(name,64,L"%u   %ls    %ld × %ld",id,primary?L"主屏幕":L"副屏幕",r.right-r.left,r.bottom-r.top);
    Send(IDC_MONITOR,CB_INSERTSTRING,primary?1:WPARAM(-1),LPARAM(name));
    return TRUE;
}
void ListDisplays() {
    Send(IDC_MONITOR,CB_RESETCONTENT);
    Send(IDC_MONITOR,CB_ADDSTRING,0,LPARAM(L"所有显示器"));
    unsigned next=2;
    EnumDisplayMonitors(nullptr,nullptr,AddDisplay,LPARAM(&next));
    Send(IDC_MONITOR,CB_SETCURSEL,Send(IDC_MONITOR,CB_GETCOUNT)>1 ? 1:0);
}
void SetOptions(const Options& o,bool global) {
    Send(IDC_FPS_SPIN,UDM_SETPOS32,0,o.fps);
    Send(IDC_SCALE_SPIN,UDM_SETPOS32,0,o.scale);
    Send(IDC_INPUT_SPIN,UDM_SETPOS32,0,o.inputHz);
    CheckDlgButton(dialog,IDC_AUDIO,o.audio?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(dialog,IDC_GLOBAL,global?BST_CHECKED:BST_UNCHECKED);
}
void Enable(int id,bool on){EnableWindow(Item(id),on);}
void Select(int index) {
    int p=Pos(index);
    if(p<0) p=filtered?0:-1;
    page=p<0 ? 0:p/pageSize;
    selected=p<0 ? -1:order[p];
    Kind kind=selected<0?Kind::None:lib->items[selected].kind;
    bool scene=kind==Kind::Scene || kind==Kind::Pendulum;
    bool input=scene || kind==Kind::Web || kind==Kind::Elements;
    int show=kind==Kind::Video?SW_HIDE:SW_SHOWNOACTIVATE;
    ShowWindow(Item(IDC_DEFAULTS),show);
    ShowWindow(Item(IDC_AUDIO),show);
    for(int i=0;i<3;++i) {
        ShowWindow(Item(IDC_FPS+i),show);
        ShowWindow(Item(IDC_FPS_SPIN+i),show);
        Enable(IDC_FPS+i,i==2?input:scene);
        Enable(IDC_FPS_SPIN+i,i==2?input:scene);
    }
    Enable(IDC_AUDIO,kind==Kind::Scene);
    Enable(IDOK,selected>=0);
    Enable(IDC_REMOVE,selected>=0);
    Enable(IDC_UP,CanMove() && selected>0);
    Enable(IDC_DOWN,CanMove() && selected>=0 && selected+1<lib->count);
    Enable(IDC_UNDO,lib->CanUndo());
    Enable(IDC_PREV,page>0);
    Enable(IDC_NEXT,(page+1)*pageSize<filtered);
    for(int c=0;c<pageSize;++c) {
        int n=At(c);
        HWND w=Item(IDC_CARD+c);
        if(n>=0) {
            wchar_t title[260];Title(lib->items[n],title);
            SetWindowTextW(w,title);
            ShowWindow(w,SW_SHOWNOACTIVATE);
            InvalidateRect(w,nullptr,FALSE);
        } else {
            ShowWindow(w,SW_HIDE);
            thumbs[c].Reset();
        }
    }
    Notify(CanMove() ? L"" : L"切回自定义顺序并清空搜索，即可拖动排序。");
}
int __cdecl Compare(const void* x,const void* y) {
    auto& a=lib->items[*static_cast<const int*>(x)];
    auto& b=lib->items[*static_cast<const int*>(y)];
    if(lib->sort==2) {
        int diff=lstrcmpW(Type(a),Type(b));
        if(diff) return diff;
    }
    wchar_t left[260],right[260];
    Title(a,left);Title(b,right);
    int diff=lstrcmpiW(left,right);
    return diff ? diff:lstrcmpiW(a.path,b.path);
}
void Rebuild(int index) {
    wchar_t query[128]{};
    GetDlgItemTextW(dialog,IDC_SEARCH,query,128);
    filtered=0;
    for(int i=0;i<lib->count;++i) {
        auto& s=lib->items[i];
        wchar_t name[260];Title(s,name);
        if(!*query || StrStrIW(name,query)||StrStrIW(Type(s),query)||StrStrIW(PathFindFileNameW(s.path),query))
            order[filtered++]=i;
    }
    if(lib->sort) qsort(order,filtered,sizeof(int),Compare);
    Select(index);
}
void ClearSearch() {
    loading=true;
    SetDlgItemTextW(dialog,IDC_SEARCH,L"");
    loading=false;
}
void LoadDisplay() {
    Options options;
    Source s{};
    bool global=false;
    ReadOptions(MonitorChoice(),s,options,global);
    SetOptions(options,global);
    StringCchCopyW(current,ARRAYSIZE(current),s.path);
    int count=lib->count;
    int pos=*s.path?lib->Add(s):-1;
    ClearSearch();
    Rebuild(pos);
    if(count!=lib->count) Save();
}
void Apply() {
    if(selected<0) return;
    Options options;
    unsigned* values[]={&options.fps,&options.scale,&options.inputHz};
    for(int i=0;i<3;++i) {
        if(!IsWindowEnabled(Item(IDC_FPS+i))) continue;
        BOOL bad=FALSE;
        *values[i]=unsigned(Send(IDC_FPS_SPIN+i,UDM_GETPOS32,0,LPARAM(&bad)));
        if(bad) {
            Notify(L"请输入有效数值。帧率 1–240，渲染比例 25–100，鼠标 1–120。");
            SetFocus(Item(IDC_FPS+i));
            return;
        }
    }
    options.audio=IsWindowEnabled(Item(IDC_AUDIO)) && IsDlgButtonChecked(dialog,IDC_AUDIO)==BST_CHECKED;
    bool global=IsDlgButtonChecked(dialog,IDC_GLOBAL)==BST_CHECKED;
    Source s=lib->items[selected];
    if(!ApplySource(MonitorChoice(),s.path,options,global)) return;
    StringCchCopyW(current,ARRAYSIZE(current),s.path);
    Select(selected);
    Notify(L"已应用。双击其他壁纸即可切换，关闭窗口后继续播放。");
}
void Move(int from,int to) {
    if(!CanMove() || from<0 || from==to || !lib->Move(from,to)) return;
    ClearCovers();
    Rebuild(to);
    Save();
}
void Remove() {
    if(selected<0) return;
    int i=Pos(selected);
    auto removed=lib->items[selected];
    if(!lib->Remove(selected)) return;
    StopUsing(removed.path);
    if(!lstrcmpiW(current,removed.path)) current[0]=0;
    ClearCovers();
    Rebuild(-1);
    if(filtered) Select(order[i<filtered?i:filtered-1]);
    Notify(L"已移出壁纸库，原文件保留。可按 Ctrl+Z 撤销。");
    Save();
}
void Undo() {
    int i=lib->Undo();
    if(i<0) return;
    ClearSearch(); ClearCovers(); Rebuild(i);
    Notify(L"已恢复移除的壁纸。");
    Save();
}
void Page(int delta) {
    int first=(page+delta)*pageSize;
    if(first>=0 && first<filtered) Select(order[first]);
}
struct Import {
    int last=-1,failed=0,oldCount=lib->count;
    const wchar_t* error=nullptr;
    void Add(const wchar_t* path) {
        Source s{};
        const wchar_t* issue=ResolveSource(path,s);
        int n=issue?-1:lib->Add(s);
        if(n>=0) last=n;
        else {++failed;error=issue?issue:L"库已满，最多 512 张。";}
    }
    void Finish() {
        if(last<0) {
            MessageBoxW(dialog,error?error:L"无法添加该路径。",L"WispWall",MB_ICONWARNING);
            return;
        }
        ClearSearch();Rebuild(last);
        wchar_t line[96];
        if(!failed && oldCount==lib->count) Notify(L"这张壁纸已在库中，已为你选中。");
        else {
            StringCchPrintfW(line,96,L"新增 %d 张壁纸，跳过 %d 项。双击即可应用。",lib->count-oldCount,failed);
            Notify(line);
            Save();
        }
    }
};
void Browse() {
    auto files=new(std::nothrow) wchar_t[32768]{};
    if(!files) return;
    OPENFILENAMEW box{};
    box.lStructSize=sizeof(box);
    box.hwndOwner=dialog;
    box.lpstrTitle=L"添加本地壁纸或壁纸包清单";
    box.lpstrFilter=
        L"支持的壁纸文件\0*.jpg;*.jpeg;*.bmp;*.png;*.mp4;*.mov;*.m4v;*.mkv;*.avi;*.wmv;*.webm;"
        L"*.gif;*.webp;*.html;*.htm;*.hlsl;project.json;wispwall.json\0所有文件\0*.*\0";
    box.lpstrFile=files;
    box.nMaxFile=32768;
    box.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT|OFN_NODEREFERENCELINKS|
              OFN_ALLOWMULTISELECT|OFN_EXPLORER;
    if(GetOpenFileNameW(&box)) {
        Import imp;
        auto part=files+lstrlenW(files)+1;
        if(!*part) imp.Add(files);
        else while(*part) {
            wchar_t path[1024];
            if(SUCCEEDED(StringCchPrintfW(path,1024,L"%ls\\%ls",files,part))) imp.Add(path);
            else ++imp.failed;
            part+=lstrlenW(part)+1;
        }
        imp.Finish();
    }
    delete[] files;
}
void Drop(HDROP drop) {
    Import imp;
    UINT count=DragQueryFileW(drop,0xffffffff,nullptr,0);
    for(UINT i=0;i<count;++i) {
        wchar_t path[1024];
        UINT len=DragQueryFileW(drop,i,nullptr,0);
        if(len && len<1024 && DragQueryFileW(drop,i,path,1024)==len) imp.Add(path);
        else ++imp.failed;
    }
    DragFinish(drop); imp.Finish();
}
int CardAt(POINT p) {
    ScreenToClient(dialog,&p);
    auto hit=ChildWindowFromPointEx(dialog,p,CWP_SKIPINVISIBLE);
    int id=hit ? GetDlgCtrlID(hit) : -1;
    return id>=IDC_CARD && id<IDC_CARD+pageSize ? id:-1;
}
void Highlight(int& slot,int id) {
    if(id==slot) return;
    if(slot>=0) InvalidateRect(Item(slot),nullptr,FALSE);
    slot=id;
    if(slot>=0) InvalidateRect(Item(slot),nullptr,FALSE);
}
LRESULT CALLBACK ButtonProc(HWND w,UINT msg,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR) {
    if(msg==WM_MOUSEMOVE) {
        if(hot!=int(id)) {
            Highlight(hot,int(id));
            TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,w,0};
            TrackMouseEvent(&t);
        }
        if(drag==int(id) && (a&MK_LBUTTON)) {
            POINT p{GET_X_LPARAM(b),GET_Y_LPARAM(b)};
            ClientToScreen(w,&p);
            int other=CardAt(p);
            Highlight(target,other==int(id)?-1:other);
        }
    }
    if(msg==WM_MOUSELEAVE && hot==int(id)) Highlight(hot,-1);
    if(msg==WM_SETCURSOR && LOWORD(b)==HTCLIENT) {
        SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;
    }
    if(msg==WM_LBUTTONDOWN && id>=IDC_CARD && CanMove()) drag=int(id);
    if(msg==WM_LBUTTONUP && drag==int(id)) {
        int from=At(drag-IDC_CARD),to=At(target-IDC_CARD);
        drag=-1;Highlight(target,-1);
        auto r=DefSubclassProc(w,msg,a,b);
        if(to>=0) Move(from,to);
        return r;
    }
    if(msg==WM_CAPTURECHANGED && drag==int(id)) {drag=-1;Highlight(target,-1);}
    return DefSubclassProc(w,msg,a,b);
}
void Layout(UINT requested,const RECT* suggested=nullptr) {
    MONITORINFO mi{sizeof(MONITORINFO),{},{},0};
    GetMonitorInfoW(MonitorFromWindow(dialog,MONITOR_DEFAULTTONEAREST),&mi);
    RECT area=mi.rcWork;
    dpi=int(requested);
    RECT window;
    do {
        window=Box(0,0,totalWidth,totalHeight);
        AdjustWindowRectExForDpi(&window,GetWindowLongW(dialog,GWL_STYLE),FALSE,
                                 GetWindowLongW(dialog,GWL_EXSTYLE),requested);
        if(window.right-window.left<=area.right-area.left &&
           window.bottom-window.top<=area.bottom-area.top) break;
    }while(--dpi>60);
    int width=window.right-window.left,height=window.bottom-window.top;
    int x=suggested ? suggested->left:area.left+(area.right-area.left-width)/2;
    int y=suggested ? suggested->top:area.top+(area.bottom-area.top-height)/2;
    SetWindowPos(dialog,nullptr,x,y,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
    int sizes[]={15,13,15,21,26};
    HFONT old[FontCount];
    for(int i=0;i<FontCount;++i) {
        old[i]=fonts[i];
        fonts[i]=CreateFontW(-Scale(sizes[i]),0,0,0,i>=Bold?FW_SEMIBOLD:FW_NORMAL,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    }
    auto control=[&](int id,const wchar_t* cls,const wchar_t* label,DWORD style,int l,int t,int w,int h,DWORD ex=0){
        HWND child=Item(id);
        if(!child) {
            child=CreateWindowExW(ex,cls,label,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,
                0,0,0,0,dialog,HMENU(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
            if(!lstrcmpW(cls,L"Button") && (style&BS_TYPEMASK)==BS_OWNERDRAW)
                SetWindowSubclass(child,ButtonProc,id,0);
        }
        SendMessageW(child,WM_SETFONT,WPARAM(fonts[Normal]),FALSE);
        SetWindowPos(child,nullptr,Scale(l),Scale(t),Scale(w),Scale(h),SWP_NOACTIVATE|SWP_NOZORDER);
    };
    auto button=[&](int id,const wchar_t* label,int x,int y,int w,int h) {
        control(id,L"Button",label,BS_OWNERDRAW|BS_NOTIFY,x,y,w,h);
    };
    control(IDC_SEARCH,L"Edit",L"",ES_AUTOHSCROLL,177,20,191,29,WS_EX_CLIENTEDGE);
    control(IDC_SORT,L"ComboBox",L"",CBS_DROPDOWNLIST|WS_VSCROLL,382,20,128,145);
    button(IDC_BROWSE,L"＋ 添加壁纸",523,16,119,37);
    for(int i=0;i<pageSize;++i) button(IDC_CARD+i,L"",24+(i%3)*210,73+(i/3)*164,198,150);
    button(IDC_UP,L"前移",24,572,64,31);
    button(IDC_DOWN,L"后移",95,572,64,31);
    button(IDC_REMOVE,L"移除",166,572,64,31);
    button(IDC_UNDO,L"撤销",237,572,64,31);
    button(IDC_RESTORE,L"恢复内置",310,572,94,31);
    button(IDC_PREV,L"上一页",449,572,68,31);
    button(IDC_NEXT,L"下一页",574,572,68,31);
    control(IDC_MONITOR,L"ComboBox",L"",CBS_DROPDOWNLIST|WS_VSCROLL,761,20,224,225);
    button(IDC_DEFAULTS,L"恢复默认",896,347,87,30);
    for(int i=0;i<3;++i) {
        int left=690+i*102;
        control(IDC_FPS+i,L"Edit",L"",ES_NUMBER|ES_AUTOHSCROLL,left,410,66,29,WS_EX_CLIENTEDGE);
        control(IDC_FPS_SPIN+i,UPDOWN_CLASSW,L"",UDS_SETBUDDYINT|UDS_ARROWKEYS,left+65,410,25,29);
        Send(IDC_FPS_SPIN+i,UDM_SETBUDDY,WPARAM(Item(IDC_FPS+i)));
        Send(IDC_FPS_SPIN+i,UDM_SETRANGE32,i==1 ? 25:1,i==0?240:i==1?100:120);
        Send(IDC_FPS+i,EM_SETLIMITTEXT,3);
    }
    control(IDC_AUDIO,L"Button",L"随系统声音律动",BS_AUTOCHECKBOX,691,451,290,26);
    control(IDC_GLOBAL,L"Button",L"任一屏被完全遮挡时暂停全部",BS_AUTOCHECKBOX,691,486,290,26);
    control(IDC_STARTUP,L"Button",L"开机自启动，恢复上次壁纸",BS_AUTOCHECKBOX,691,521,290,26);
    button(IDCANCEL,L"关闭窗口",690,599,106,40);
    button(IDOK,L"应用壁纸",808,599,176,40);
    for(auto font:old) if(font) DeleteObject(font);
    InvalidateRect(dialog,nullptr,FALSE);
}
INT_PTR CALLBACK SettingsProc(HWND w,UINT msg,WPARAM a,LPARAM b) {
    switch(msg) {
    case WM_INITDIALOG:
        dialog=w;
        selected=hot=drag=target=-1;
        loading=true;
        notice[0]=current[0]=0;
        SendMessageW(w,WM_SETICON,ICON_BIG,LPARAM(AppIcon()));
        SendMessageW(w,WM_SETICON,ICON_SMALL,LPARAM(AppIcon()));
        SetDialogDpiChangeBehavior(w,DDC_DISABLE_ALL,DDC_DISABLE_ALL);
        Layout(GetDpiForWindow(w));
        Send(IDC_SEARCH,EM_SETCUEBANNER,TRUE,LPARAM(L"搜索名称或类型"));
        Send(IDC_SEARCH,EM_SETLIMITTEXT,127);
        Send(IDC_SEARCH,EM_SETMARGINS,EC_LEFTMARGIN,Scale(7));
        Send(IDC_SORT,CB_ADDSTRING,0,LPARAM(L"自定义顺序"));
        Send(IDC_SORT,CB_ADDSTRING,0,LPARAM(L"按名称排序"));
        Send(IDC_SORT,CB_ADDSTRING,0,LPARAM(L"按类型排序"));
        Send(IDC_SORT,CB_SETCURSEL,lib->sort);
        CheckDlgButton(w,IDC_STARTUP,StartsAtLogin()?BST_CHECKED:BST_UNCHECKED);
        ListDisplays();
        LoadDisplay();
        if(readOnly) Notify(L"无法读取原壁纸库，已进入临时模式，未覆盖原数据。");
        SetFocus(Item(selected<0?IDC_BROWSE:IDC_CARD+Pos(selected)%pageSize));
        return FALSE;
    case WM_DROPFILES:Drop(HDROP(a));return TRUE;
    case WM_DPICHANGED:
        Layout(HIWORD(a),reinterpret_cast<RECT*>(b));return TRUE;
    case WM_DISPLAYCHANGE:
        ListDisplays();LoadDisplay();return TRUE;
    case syncMessage:
        CheckDlgButton(w,IDC_STARTUP,StartsAtLogin()?BST_CHECKED:BST_UNCHECKED);
        LoadDisplay();return TRUE;
    case WM_ERASEBKGND:return TRUE;
    case WM_PRINTCLIENT:
        Paint(HDC(a));return TRUE;
    case WM_PAINT:{
        PAINTSTRUCT ps;
        auto dc=BeginPaint(w,&ps);
        Paint(dc);
        EndPaint(w,&ps);
        return TRUE;
    }
    case WM_DRAWITEM:
        if(lib && reinterpret_cast<DRAWITEMSTRUCT*>(b)->CtlType==ODT_BUTTON) {
            BufferedButton(*reinterpret_cast<DRAWITEMSTRUCT*>(b));
            return TRUE;
        }
        break;
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORSTATIC:
        SetBkMode(HDC(a),TRANSPARENT);
        return INT_PTR(GetSysColorBrush(COLOR_WINDOW));
    case WM_MOUSEWHEEL:
        Page(GET_WHEEL_DELTA_WPARAM(a)>0?-1:1);
        return TRUE;
    case WM_COMMAND: {
        int id=LOWORD(a),event=HIWORD(a);
        if(id==IDC_SEARCH && event==EN_CHANGE && !loading) Rebuild(selected);
        else if(id==IDC_MONITOR && event==CBN_SELCHANGE) LoadDisplay();
        else if(id==IDC_SORT && event==CBN_SELCHANGE) {
            lib->sort=int(Send(IDC_SORT,CB_GETCURSEL));Rebuild(selected);Save();
        } else if(id>=IDC_CARD && id<IDC_CARD+pageSize && (event==BN_CLICKED || event==BN_DBLCLK)) {
            Select(At(id-IDC_CARD));if(event==BN_DBLCLK) Apply();
        } else if(event!=BN_CLICKED) return FALSE;
        else if(id==IDOK) Apply();
        else if(id==IDCANCEL) CloseSettings();
        else if(id==IDC_BROWSE) Browse();
        else if(id==IDC_PREV || id==IDC_NEXT) Page(id==IDC_PREV?-1:1);
        else if(id==IDC_UP || id==IDC_DOWN) Move(selected,selected+(id==IDC_UP?-1:1));
        else if(id==IDC_REMOVE) Remove();
        else if(id==IDC_UNDO) Undo();
        else if(id==IDC_RESTORE) {
            int n=lib->Restore();
            ClearSearch(); Rebuild(selected);
            Notify(n?L"已补回移除的内置壁纸。":L"所有内置壁纸均已在库中。");
            if(n) Save();
        } else if(id==IDC_DEFAULTS) SetOptions({},false);
        else if(id==IDC_STARTUP) {
            bool enable=IsDlgButtonChecked(w,id)==BST_CHECKED;
            if(StartAtLogin(enable)) Notify(enable?L"已开启登录后自动恢复动态壁纸。":L"已关闭开机自启动。");
            else {
                CheckDlgButton(w,id,StartsAtLogin()?BST_CHECKED:BST_UNCHECKED);
                Notify(L"没有更改启动设置。请检查程序路径和当前用户权限。");
            }
        } else return FALSE;
        return TRUE;
    }
    case WM_CLOSE:CloseSettings();return TRUE;
    case WM_NCDESTROY:
        for(auto& font:fonts) {if(font) DeleteObject(font);font=nullptr;}
        ClearCovers();delete lib;lib=nullptr;dialog=nullptr;SettingsClosed();break;
    }
    return FALSE;
}
bool OpenLibrary(HWND owner,const wchar_t* testPath=nullptr) {
    INITCOMMONCONTROLSEX c{sizeof(c),ICC_UPDOWN_CLASS|ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&c);
    lib=new(std::nothrow) Library;
    if(!lib) return false;
    catalogFile=testPath;
    readOnly=!lib->Load(catalogFile);
    if(readOnly) lib->Restore();
    if(CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),owner,SettingsProc,0))
        return true;
    delete lib;lib=nullptr;return false;
}
} // namespace

void ShowSettings(HWND owner) {
    if(!dialog && !OpenLibrary(owner)) {
        MessageBoxW(owner,L"无法打开壁纸库。",L"WispWall",MB_ICONERROR);
        SettingsClosed();return;
    }
    ShowWindow(dialog,IsIconic(dialog)?SW_RESTORE:SW_SHOW);
    SetForegroundWindow(dialog);
}
bool SettingsOpen(){return dialog!=nullptr;}
void SyncSettings(){if(dialog) PostMessageW(dialog,syncMessage,0,0);}
void CloseSettings(){if(dialog) DestroyWindow(dialog);}
bool FilterSettings(MSG* m) {
    if(!dialog) return false;
    if(m->message==WM_KEYDOWN && (m->hwnd==dialog || IsChild(dialog,m->hwnd))) {
        int id=GetDlgCtrlID(m->hwnd);
        const bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
        const auto k=m->wParam;
        if(ctrl && k=='F') {SetFocus(Item(IDC_SEARCH));Send(IDC_SEARCH,EM_SETSEL,0,-1);return true;}
        if(ctrl && k=='O') {Browse();return true;}
        if(k==VK_ESCAPE && GetWindowTextLengthW(Item(IDC_SEARCH))) {ClearSearch();Rebuild(selected);return true;}
        if(id!=IDC_SEARCH && (id<IDC_FPS || id>IDC_INPUT) && ctrl && k=='Z') {Undo();return true;}
        if(id>=IDC_CARD && id<IDC_CARD+pageSize) {
            int index=At(id-IDC_CARD);
            if(k==VK_DELETE) {Select(index);Remove();return true;}
            if(k==VK_RETURN) {Select(index);Apply();return true;}
            int delta=k==VK_LEFT?-1:k==VK_RIGHT?1:k==VK_DOWN?3:k==VK_UP?-3:0;
            if(delta) {
                int p=Pos(index)+delta;
                if(ctrl) Move(index,index+delta);
                else if(p>=0 && p<filtered) Select(order[p]);
                if(selected>=0) SetFocus(Item(IDC_CARD+Pos(selected)%pageSize));
                return true;
            }
        }
    }
    return IsDialogMessageW(dialog,m)!=FALSE;
}
HICON AppIcon() {
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDI_WISP),
                                         IMAGE_ICON,0,0,LR_DEFAULTSIZE|LR_SHARED));
}

#include "ui.h"
#include "resource.h"
#include "library.h"
#include "collection.h"
#include "update.h"
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <strsafe.h>
#include <windowsx.h>
#include <cwchar>
#include <initializer_list>
#include <new>
#include <algorithm>

namespace {
constexpr int defaultWidth=1008,defaultHeight=628,minWidth=750,minHeight=500;
int columns=3,slots=9,cardW=198,cardH=150,gridLeft=24,gridTop=73,
    strideX=210,strideY=164,split=665,gridBottom=558,totalWidth=defaultWidth,totalHeight=defaultHeight;
constexpr COLORREF paper=RGB(245,246,250), white=RGB(255,255,255), ink=RGB(28,34,51),
    muted=RGB(83,94,116), accent=RGB(72,69,201), faint=RGB(218,223,233),
    inactive=RGB(153,159,174), active=RGB(9,125,92);
constexpr UINT syncMessage=WM_APP+303;
struct Builtin {const wchar_t *key,*name,*hint;};
constexpr Builtin builtins[]={
    {L":pendulum",L"双摆",L"拖动摆球后松手。单击空白处暂停或继续，点时钟展开数据。"},
    {L":turbulence",L"湍流",L"划过桌面空白处搅动彩墨。停手后涡流会慢慢散开。"},
    {L":elements",L"元素周期表",L"悬停放大，单击查看轨道。点顶部分组高亮同类元素，拖动调整位置。"},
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
    if(IsPointScene(s)) return L"粒子";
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
        // Keep download IDs on disk for deduplication, out of the card title.
        auto n=wcslen(name);
        if(n>11 && !wcsncmp(name+n-11,L" · ",3) && wcsspn(name+n-8,L"0123456789abcdef")==8)
            name[n-11]=0;
    }
}
HWND dialog;
enum PageId { Local, Online, Collection, Preferences };
PageId tab=Local, backTab=Local;
constexpr int navIds[]={IDC_LOCAL,IDC_ONLINE,IDC_COLLECTION,IDC_PREFERENCES};
constexpr int tabCount=ARRAYSIZE(navIds);
int navLeft[tabCount]{},navWidth[tabCount]{};
int searchX,searchW,visibleSlots;
bool arranging,ready,openMaximized,rememberSize;
enum class Action { Ready, Applying, Applied, Failed, Cancelling };
Action action;
constexpr int localIds[]={IDC_SEARCH,IDC_SORT,IDC_REMOVE,IDC_UNDO,IDC_TUNE,IDOK};
constexpr int prefIds[]={IDC_STARTUP,IDC_GLOBAL,IDC_AUDIO,IDC_RESTORE,IDC_DEFAULTS,IDC_APPLY_OPTIONS,
                         IDC_DAILY,IDC_SHUFFLE,IDC_PREVIOUS,IDC_BATTERY,IDC_REMEMBER,IDC_RESET_SIZE,
                         IDC_AUTO_UPDATE,IDC_UPDATE,
                         IDC_FPS,IDC_SCALE,IDC_INPUT,IDC_FPS_SPIN,IDC_SCALE_SPIN,IDC_INPUT_SPIN};
constexpr UINT_PTR chromeTimer=64;
constexpr int headerHeight=65;
struct Transition {
    float value=0,from=0,to=0;
    ULONGLONG since=0;
    void Set(float end,bool animate) {
        from=value;
        to=end;
        since=animate && from!=end ? GetTickCount64() : 0;
        if(!since) value=end;
    }
    bool Step(ULONGLONG now) {
        if(!since) return false;
        float t=float(now-since)/175.f;
        if(t>=1) {since=0;value=to;}
        else {float k=1-t;value=to+(from-to)*k*k*k;}
        return true;
    }
} marker,scroll;
constexpr int switchIds[]={IDC_STARTUP,IDC_GLOBAL,IDC_AUDIO,IDC_DAILY,IDC_BATTERY,IDC_REMEMBER,IDC_AUTO_UPDATE};
constexpr int switchCount=ARRAYSIZE(switchIds);
Transition knobs[switchCount];
bool AnimateUI() {
    BOOL enabled=TRUE;
    return IsWindowVisible(dialog) && !IsIconic(dialog) &&
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0) && enabled;
}
bool viewingSpace=false,undoStartup=false;
Library* lib;
bool loading,readOnly;
const wchar_t* catalogFile;
int order[Library::limit],filtered,selected,scrollTop,hot=-1,barGrab=-1;
wchar_t current[1024],notice[128];
int dpi=96;
enum Font {Normal,Caption,Bold,Heading,Main,FontCount};
HFONT fonts[FontCount];
struct Thumbnail {
    HBITMAP image=nullptr;
    bool loaded=false;
    ULONG width=0,height=0,rate=0;
    ULONGLONG duration=0;
    void Reset() {
        if(image) DeleteObject(image);
        *this={};
    }
};
// Indexed by the library item, independent of sorting and recycled buttons.
// Only the viewport and the detail panel retain bitmap handles.
Thumbnail thumbs[Library::limit];
constexpr UINT_PTR edgeTimer=61;
void StopCardMotion();
struct Drag {
    int pressed=-1,from=-1,to=-1,initialScroll=0,edge=0;
    POINT anchor{},pointer{};
    HWND ghost=nullptr;
} drag;
int Scale(int x) {return MulDiv(x,dpi,96);}
RECT Box(int x,int y,int w,int h) {return {Scale(x),Scale(y),Scale(x+w),Scale(y+h)};}
HWND Item(int id){return GetDlgItem(dialog,id);}
RECT WebBounds(){RECT r{};GetClientRect(dialog,&r);r.top=Scale(headerHeight);return r;}
void LayoutPage() {
    if(tab==Collection) LayoutCollection(WebBounds());
    else if(tab==Online) {
        if(viewingSpace) LayoutSpace(WebBounds()); else LayoutOnline(WebBounds());
    }
}
bool Checked(int id){return IsDlgButtonChecked(dialog,id)==BST_CHECKED;}
void RefreshSwitches(bool animate=false) {
    for(int i=0;i<switchCount;++i) {
        auto& knob=knobs[i];
        float end=Checked(switchIds[i])?1.f:0.f;
        if(!animate || knob.to!=end) knob.Set(end,animate && AnimateUI());
        if(knob.since && !SetTimer(dialog,chromeTimer,15,nullptr)) knob.Set(end,false);
        InvalidateRect(Item(switchIds[i]),nullptr,FALSE);
    }
}
LRESULT Send(int id,UINT msg,WPARAM a=0,LPARAM b=0){return SendDlgItemMessageW(dialog,id,msg,a,b);}
int RowStep(){return Scale(strideY);}
int ViewHeight(){return Scale(gridBottom)-Scale(gridTop);}
int ContentHeight(){return filtered ? (filtered-1)/columns*RowStep()+Scale(cardH) : 0;}
int MaxScroll(){return std::max(0,ContentHeight()-ViewHeight());}
int First(){return scrollTop/RowStep()*columns;}
int CardTop(int cell){return Scale(gridTop)+(cell/columns)*RowStep()-scrollTop%RowStep();}
int Cropped(int cell){return std::max(0,Scale(gridTop)-CardTop(cell));}
int Reveal(int position) {
    if(position<0) return 0;
    int top=position/columns*RowStep();
    int bottom=top+Scale(cardH)-ViewHeight();
    return std::clamp(std::clamp(scrollTop,bottom,top),0,MaxScroll());
}
int At(int cell) {
    int i=First()+cell;
    return cell<0 || cell>=slots || i>=filtered ? -1 : order[i];
}
int Pos(int index) {
    for(int i=0;i<filtered;++i) if(order[i]==index) return i;
    return -1;
}
void FocusSelection() {
    if(!dialog || tab!=Local) return;
    int cell=Pos(selected)-First();
    bool inView=cell>=0 && cell<slots && (GetWindowLongW(Item(IDC_CARD+cell),GWL_STYLE)&WS_VISIBLE);
    SetFocus(Item(selected<0?IDC_BROWSE:inView?IDC_CARD+cell:IDC_LOCAL));
}
void TrimCovers() {
    bool needed[Library::limit]{};
    if(selected>=0) needed[selected]=true;
    int end=std::min(First()+slots,filtered);
    for(int i=First();i<end;++i) needed[order[i]]=true;
    for(int i=0;i<Library::limit;++i) if(!needed[i] && thumbs[i].loaded) thumbs[i].Reset();
}
RECT ScrollThumb() {
    int h=ViewHeight();
    int size=std::max(Scale(30),MulDiv(h,h,ContentHeight()));
    int y=Scale(gridTop)+MulDiv(scrollTop,h-size,MaxScroll());
    return {Scale(split-10),y,Scale(split-6),y+size};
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
// Browsing never starts a web or video player.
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
        if(s.kind!=Kind::Scene && s.kind!=Kind::Image && s.kind!=Kind::Animation && s.kind!=Kind::Video) return nullptr;
        Source check;
        if(ResolveSource(s.path,check) || check.kind!=s.kind) return nullptr;
        if(s.kind==Kind::Video || s.kind==Kind::Scene) {
            if(s.kind==Kind::Video) VideoInfo(s.path,t);
            StringCchPrintfW(path,ARRAYSIZE(path),L"%ls.jpg",s.path);
        }
        if(!*path || ResolveSource(path,check)) {
            if(s.kind==Kind::Scene) return nullptr;
            StringCchCopyW(path,ARRAYSIZE(path),s.path);
        }
    }
    IShellItemImageFactory* factory=nullptr;
    HBITMAP cover=nullptr;
    if(SUCCEEDED(SHCreateItemFromParsingName(path,nullptr,IID_PPV_ARGS(&factory)))) {
        factory->GetImage({480,270},SIIGBF_THUMBNAILONLY,&cover);
        factory->Release();
    }
    return cover;
}
void Picture(HDC dc,RECT r,int index) {
    if(index<0 || !RectVisible(dc,&r)) return;
    auto& s=lib->items[index];
    auto& t=thumbs[index];
    if(!t.loaded) {
        t.loaded=true;
        t.image=LoadCover(s,t);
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
bool Save() {
    if(!readOnly && lib->Save(catalogFile)) return true;
    Notify(L"库保存失败，本次变动暂时只在窗口内有效。");
    return false;
}
bool Scene(Kind kind){return kind==Kind::Scene || kind==Kind::Pendulum;}
bool Interactive(Kind kind){return Scene(kind) || kind==Kind::Elements || kind==Kind::Web;}
Kind SelectedKind(){return selected<0?Kind::None:lib->items[selected].kind;}
bool HasUpdate() {
    auto state=update::Get().state;
    return state==update::State::Available || state==update::State::InstallFailed;
}
// Logical coordinates shared by the owner-drawn panels and child controls.
struct SettingsLayout {
    int w=std::min((totalWidth-66)/2,520),left=(totalWidth-w*2-18)/2,right=left+w+18;
    int pad=w<400?15:21,inner=w-2*pad,x=left+pad,y=right+pad;
    int h=std::min(totalHeight-147,494),top=74+(totalHeight-147-h)/4;
    int bar=top+h+12,step=(h-108)/5,first=top+h-5*step;
    int col=(inner+12)/3,photo=top+int(h*.155),fields=top+int(h*.46),
        sound=top+int(h*.735),restore=top+h-std::min(41,h/10);
    int row(int i)const{return first+step*i+step/2;}
};
struct Detail {
    int pad=totalWidth-split<320?16:22, x=split+pad,w=totalWidth-x-pad;
    int bottom=totalHeight-61,top=totalHeight<560?73:80;
    int info=std::min(bottom-141,top+((w+4)*9+8)/16+148);
    int picH=std::min(((w+4)*9+8)/16,info-top-100),picW=std::min(w+4,(picH*16+8)/9);
    int title=top+picH+(info-top-picH<116?4:12);
    RECT cover()const{return Box(x+(w-picW)/2,top,picW,picH);}
};
unsigned MonitorChoice();
int downloaded;
void PaintSettings(HDC dc) {
    SettingsLayout p;
    for(int x:{p.left,p.right}) {
        RECT r=Box(x,p.top,p.w,p.h);
        Round(dc,r,faint,14);
        InflateRect(&r,-1,-1);
        Round(dc,r,white,13);
    }
    int x=p.x,y=p.y,w=p.inner;
    Text(dc,L"每日随机",Box(x,p.top+9,w-65,30),Heading);
    wchar_t scope[64];
    unsigned m=DailyEnabled()?DailyMonitor():MonitorChoice();
    wchar_t screen[32];
    if(m>1) StringCchPrintfW(screen,32,L"显示器 %u",m);
    else StringCchCopyW(screen,32,m?L"主屏幕":L"所有显示器");
    StringCchPrintfW(scope,64,L"已下载 %d 款 · %ls · 每天零点",downloaded,screen);
    Text(dc,scope,Box(x,p.top+39,w,22),Caption,muted);
    auto row=[&](int i,const wchar_t *name,const wchar_t *desc,COLORREF color=muted) {
        int mid=p.row(i),width=w-(i>=3?172:65);
        Fill(dc,Box(x,p.first+i*p.step,w,1),faint);
        Text(dc,name,Box(x,mid-(desc?21:11),width,22),Bold);
        if(desc) Text(dc,desc,Box(x,mid+1,width,20),Caption,color);
    };
    row(0,L"使用电池时暂停",L"接通电源后自动恢复");
    row(1,L"多屏同步暂停",L"任一屏幕被完全遮挡时暂停所有壁纸");
    row(2,L"开机自启动",undoStartup?nullptr:L"登录时恢复上次的动态壁纸");
    row(3,L"记住窗口大小",nullptr);
    using update::State;
    const auto& status=update::Get();
    wchar_t version[96]=L"v" WISP_VERSION;
    bool failed=status.state==State::Failed || status.state==State::InstallFailed;
    if(status.state==State::Available || status.state==State::Downloading)
        StringCchPrintfW(version,96,L"v" WISP_VERSION L" → v%ls",status.version);
    else if(status.state==State::Current) StringCchCatW(version,96,L" · 已是最新");
    else if(failed) StringCchCatW(version,96,status.state==State::Failed?L" · 检查失败":L" · 更新失败");
    row(4,L"自动检查更新",version,failed?RGB(174,54,51):HasUpdate()?active:muted);
    Text(dc,L"播放参数",Box(y,p.top+9,w-114,30),Heading);
    Fill(dc,Box(y,p.photo-6,w,1),faint);
    wchar_t name[260]=L"尚未选择壁纸";
    int ph=std::min(68,p.h/7),pw=ph*16/9;
    auto cover=Box(y,p.photo+5,pw,ph);
    if(selected>=0) {
        Title(lib->items[selected],name);
        Picture(dc,cover,selected);
    } else Round(dc,cover,paper);
    int label=y+pw+12;
    Text(dc,name,Box(label,p.photo+ph/2-19,w-pw-12,26),Bold);
    auto kind=SelectedKind();
    Text(dc,kind==Kind::Video?L"原始帧率和分辨率":selected>=0?Type(lib->items[selected]):L"",
        Box(label,p.photo+ph/2+7,w-pw-12,22),Caption,muted);
    const wchar_t* names[]={L"帧率 (FPS)",L"渲染比例 (%)",L"鼠标频率 (Hz)"};
    const wchar_t* ranges[]={L"1 – 240",L"25 – 100",L"1 – 120"};
    for(int i=0;i<3;++i) {
        Text(dc,names[i],Box(y+p.col*i,p.fields-26,p.col-6,24),Caption,muted);
        Text(dc,ranges[i],Box(y+p.col*i,p.fields+36,p.col-6,22),Caption,muted);
    }
    Fill(dc,Box(y,p.sound-32,w,1),faint);
    Text(dc,L"随系统声音律动",Box(y,p.sound-24,w-60,26),Bold,IsWindowEnabled(Item(IDC_AUDIO))?ink:muted);
    Text(dc,L"适用于支持音频响应的实时场景",Box(y,p.sound+3,w-60,22),Caption,muted);
    Fill(dc,Box(y,p.restore-28,w,1),faint);
    Text(dc,L"内置壁纸",Box(y,p.restore-14,w-118,28),Bold);
    if(*notice) Text(dc,notice,Box(p.left,p.bar,p.w,44),Caption,RGB(174,54,51),DT_WORDBREAK|DT_END_ELLIPSIS);
}
void Paint(HDC dc) {
    RECT client{};GetClientRect(dialog,&client);
    Fill(dc,client,paper);
    Fill(dc,Box(0,0,totalWidth+1,headerHeight-5),white);
    Fill(dc,Box(0,headerHeight-5,totalWidth,1),faint);
    int center=int(marker.value+.5f);
    Round(dc,Box(center-20,56,40,3),accent,2);
    if(tab==Local) {
        auto search=Box(searchX,12,searchW,36);
        Round(dc,search,GetFocus()==Item(IDC_SEARCH)?accent:faint,8);
        InflateRect(&search,-1,-1);
        Round(dc,search,white,7);
        auto lens=Box(searchX+13,22,12,12);
        Round(dc,lens,muted,6);
        InflateRect(&lens,-Scale(2),-Scale(2));
        Round(dc,lens,white,5);
        for(int n=0;n<6;++n) Fill(dc,Box(searchX+22+n,31+n,2,2),muted);
    }
    if(tab==Online || tab==Collection) {
        Text(dc,tab==Online?L"正在打开在线壁纸…":L"正在打开壁纸合集…",
             WebBounds(),Normal,muted,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        return;
    }
    if(tab==Preferences) {PaintSettings(dc);return;}
    Fill(dc,Box(split+1,61,totalWidth-split,totalHeight-60),white);
    Fill(dc,Box(split,61,1,totalHeight-60),faint);
    wchar_t count[40]{};
    StringCchPrintfW(count,40,L"共 %d 款",filtered);
    Text(dc,count,Box(24,gridBottom+8,82,41),Caption,muted);
    if(MaxScroll()) Round(dc,ScrollThumb(),drag.edge || barGrab>=0 ? accent : RGB(183,190,208),2);
    if(!filtered) Text(dc,lib->count ? L"没有匹配的壁纸" : L"把文件拖进窗口，添加第一张壁纸",
             Box(20,(gridTop+gridBottom)/2-47,split-40,94),Heading,muted,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    Detail d;
    int x=d.x,w=d.w,y=d.info;
    if(selected>=0) {
        auto& s=lib->items[selected];
        Picture(dc,d.cover(),selected);
        wchar_t title[260];
        Title(s,title);
        Text(dc,title,Box(x,d.title,w,35),Heading);
        auto b=Built(s);
        const wchar_t* hint=b ? b->hint :
            s.kind==Kind::Video ? L"按原始帧率静音循环播放。画面等比填充，完全遮挡后自动暂停。" :
            s.kind==Kind::Web ? L"网页自主管理动画帧率。请仅应用来自可信来源的网页。" :
            s.kind==Kind::Animation ? L"按原始帧延时循环。暂停时保留播放位置。" :
            s.kind==Kind::Image ? L"应用后更改 Windows 静态背景，无需后台渲染。" :
            IsPointScene(s) ? L"显卡实时绘制粒子。可调整帧率和渲染比例，完全遮挡后自动暂停。" :
            L"使用显卡实时渲染。请仅加载可信着色器。";
        Text(dc,hint,Box(x,d.title+37,w,y-d.title-44),Normal,muted,DT_WORDBREAK|DT_END_ELLIPSIS);
        auto& t=thumbs[selected];
        Fill(dc,Box(x,y-5,w,1),faint);
        Text(dc,s.kind==Kind::Video?L"视频信息":Interactive(s.kind)?L"播放参数":L"壁纸信息",
            Box(x,y,w-94,32),Bold);
        if(s.kind==Kind::Video) {
            wchar_t res[32]=L"原始尺寸",fps[32]=L"原始帧率",length[32]=L"循环";
            if(t.width && t.height) StringCchPrintfW(res,32,L"%lu × %lu",t.width,t.height);
            if(t.rate) StringCchPrintfW(fps,32,L"%.3g FPS",t.rate*.001);
            if(t.duration) StringCchPrintfW(length,32,L"%.1f 秒",t.duration/10000000.);
            int a=w*41/100,c=w*31/100;
            auto stat=[&](int left,int width,const wchar_t* caption,const wchar_t* value) {
                Text(dc,caption,Box(left,y+39,width,22),Caption,muted);
                Text(dc,value,Box(left,y+61,width,26),w<282?Caption:Bold);
            };
            stat(x,a,L"分辨率",res);
            stat(x+a,c,L"帧率",fps);
            stat(x+a+c,w-a-c,L"时长",length);
        } else if(Interactive(s.kind)) {
            auto stat=[&](int i,const wchar_t* caption,int id,const wchar_t* suffix) {
                int left=x+i*w/3;
                wchar_t num[16],value[40];
                GetDlgItemTextW(dialog,id,num,16);
                StringCchPrintfW(value,40,L"%ls%ls",num,suffix);
                Text(dc,caption,Box(left,y+39,w/3,22),Caption,muted);
                Text(dc,value,Box(left,y+61,w/3,26),Bold);
            };
            if(IsWindowEnabled(Item(IDC_FPS))) stat(0,L"帧率上限",IDC_FPS,L" FPS");
            if(IsWindowEnabled(Item(IDC_SCALE))) stat(1,L"渲染比例",IDC_SCALE,L"%");
            if(IsWindowEnabled(Item(IDC_INPUT)))
                stat(Scene(s.kind)?2:s.kind==Kind::Elements?1:0,L"鼠标频率",IDC_INPUT,L" Hz");
        } else {
            Text(dc,Type(s),Box(x,y+39,w,24),Caption,muted);
            Text(dc,PathFindFileNameW(s.path),Box(x,y+61,w,28),Normal);
        }
    } else {
        Round(dc,d.cover(),paper);
        Text(dc,L"选择要应用的壁纸",d.cover(),Normal,muted,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
    if(*notice) Text(dc,notice,Box(x,d.bottom-47,w,45),Caption,RGB(174,54,51),DT_WORDBREAK|DT_END_ELLIPSIS);
    else if(action==Action::Applied && SelectedKind()!=Kind::Image && (BatteryBlocked() || PlaybackPaused()))
        Text(dc,PlaybackPaused()?L"已暂停播放":L"使用电池，已暂停播放",Box(x,d.bottom-38,w,28),Caption,muted);
}
// Custom order is unfiltered. Preview the insertion without mutating the
// catalogue, its undo record, or the selected wallpaper until mouse-up.
int PreviewIndex(int cell) {
    if(!drag.ghost) return At(cell);
    int n=First()+cell;
    if(n>=filtered || n==drag.to) return -1;
    if(drag.to>=0) {
        if(drag.from<=n && n<drag.to) ++n;
        else if(drag.to<n && n<=drag.from) --n;
    }
    return n;
}
void CardFace(HDC dc,RECT r,int n,bool chosen,bool hover) {
    auto& s=lib->items[n];
    bool on=!lstrcmpiW(s.path,current);
    Round(dc,r,chosen ? accent : hover ? RGB(153,158,232) : faint,12);
    int border=Scale(chosen ? 2:1);
    InflateRect(&r,-border,-border);
    Round(dc,r,chosen ? RGB(237,238,255) : white,10);
    Picture(dc,Box(6,6,cardW-12,cardH-45),n);
    wchar_t name[260]; Title(s,name);
    Text(dc,name,Box(12,cardH-38,cardW-(on?72:60),37),Bold,chosen ? accent : ink);
    Text(dc,on ? L"已应用" : Type(s),Box(cardW-58,cardH-38,46,37),Caption,on ? active : muted,DT_RIGHT|DT_SINGLELINE|DT_VCENTER);
}
void Button(const DRAWITEMSTRUCT& item,HDC dc) {
    const int id=int(item.CtlID);
    auto r=item.rcItem;
    if(id>=IDC_CARD && id<IDC_CARD+slots) r.bottom=Scale(cardH);
    bool pressed=item.itemState&ODS_SELECTED,enabled=!(item.itemState&ODS_DISABLED);
    bool hover=id==hot;
    const bool nav=std::find(navIds,navIds+tabCount,id)!=navIds+tabCount;
    Fill(dc,r,(nav || id==IDOK || id==IDC_DEFAULTS || id==IDC_RESTORE || id==IDC_REVERT_START ||
               id==IDC_SHUFFLE || id==IDC_PREVIOUS || id==IDC_RESET_SIZE || id==IDC_UPDATE ||
               id==IDC_BROWSE || id==IDC_TUNE) ? white : paper);
    if(nav) {
        wchar_t title[24];
        GetWindowTextW(item.hwndItem,title,24);
        bool activeTab=navIds[tab]==id;
        if(hover || pressed) {
            RECT fill=r;
            InflateRect(&fill,-Scale(4),-Scale(4));
            Round(dc,fill,pressed?RGB(230,232,252):paper,8);
        }
        Text(dc,title,r,activeTab?Bold:Normal,activeTab?accent:hover?ink:muted,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        if(id==IDC_PREFERENCES && HasUpdate()) Round(dc,Box(navWidth[Preferences]/2+17,8,7,7),active,4);
        if((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT)) DrawFocusRect(dc,&r);
        return;
    }
    if(id>=IDC_CARD && id<IDC_CARD+slots) {
        int cell=id-IDC_CARD,n=At(cell);
        if(n<0) return;
        CardFace(dc,r,n,selected==n,hover);
        InflateRect(&r,-Scale(1),-Scale(1));
    } else {
        wchar_t name[48];
        GetWindowTextW(item.hwndItem,name,ARRAYSIZE(name));
        bool primary=id==IDOK || id==IDC_BROWSE || id==IDC_APPLY_OPTIONS || (id==IDC_UPDATE && HasUpdate());
        COLORREF bg=primary ? pressed ? RGB(47,43,157) : hover ? RGB(86,85,222) : accent :
                    pressed ? faint : hover ? RGB(230,232,252) : white;
        if(!enabled) bg=RGB(234,237,243);
        if(id==IDOK && action==Action::Applied) {
            bg=pressed?RGB(11,85,72):hover?RGB(12,109,84):active;
            if(hover || (item.itemState&ODS_FOCUS && !(item.itemState&ODS_NOFOCUSRECT)))
                StringCchCopyW(name,ARRAYSIZE(name),L"✓  已应用   ·   取消应用");
        }
        if(id==IDOK && action==Action::Failed) bg=RGB(175,57,65);
        Round(dc,r,primary ? bg : faint,7);
        InflateRect(&r,-1,-1);
        Round(dc,r,bg,7);
        COLORREF fg=!enabled ? inactive : primary ? white : id==IDC_REMOVE ? RGB(175,57,65) :
                    id==IDC_TUNE || id==IDC_REVERT_START ? accent : ink;
        Text(dc,name,r,id==IDOK ? Bold:Normal,fg,DT_VCENTER|DT_SINGLELINE|DT_CENTER);
    }
    if(!drag.ghost && (item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT)) {
        InflateRect(&r,-3,-3);
        DrawFocusRect(dc,&r);
    }
}
void BufferedButton(const DRAWITEMSTRUCT& item) {
    // The native hit rectangle is clipped to the viewport. Always compose
    // the full face, then copy just its visible strip to the button.
    int cell=int(item.CtlID)-IDC_CARD;
    bool card=cell>=0 && cell<slots;
    int height=card?Scale(cardH):item.rcItem.bottom;
    HDC dc=CreateCompatibleDC(item.hDC);
    auto bmp=CreateCompatibleBitmap(item.hDC,item.rcItem.right,height);
    auto old=SelectObject(dc,bmp);
    Button(item,dc);
    BitBlt(item.hDC,0,0,item.rcItem.right,item.rcItem.bottom,dc,0,card?Cropped(cell):0,SRCCOPY);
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
    RefreshSwitches();
}
void Enable(int id,bool on){EnableWindow(Item(id),on);}
void RequestUpdate() {
    using update::State;
    auto status=update::Get();
    if(status.state==State::Checking || status.state==State::Downloading) return;
    if(!HasUpdate()) {update::Check();return;}
    wchar_t message[160];
    StringCchPrintfW(message,160,L"现在更新到 WispWall v%ls 吗？\n\n下载并校验后，WispWall 将自动重启。",status.version);
    if(MessageBoxW(dialog,message,L"更新 WispWall",MB_OKCANCEL|MB_ICONINFORMATION|MB_DEFBUTTON2)==IDOK &&
       dialog && HasUpdate() && !wcscmp(status.version,update::Get().version)) update::Install();
}
void PlaceCards(bool rebind,bool covered=false) {
    if(rebind) TrimCovers();
    bool relabel[Library::limit]{};
    HDWP moves=BeginDeferWindowPos(slots);
    for(int c=0;c<slots;++c) {
        HWND w=Item(IDC_CARD+c);
        int index=At(c),top=CardTop(c),crop=Cropped(c);
        int h=std::min(Scale(cardH),Scale(gridBottom)-top)-crop;
        bool visible=(GetWindowLongW(w,GWL_STYLE)&WS_VISIBLE)!=0;
        UINT flags=SWP_NOACTIVATE|SWP_NOZORDER;
        if(covered) flags|=SWP_NOREDRAW|SWP_NOCOPYBITS;
        if(tab!=Local || index<0 || h<=0) {
            if(!visible) continue;
            flags|=SWP_HIDEWINDOW|SWP_NOMOVE|SWP_NOSIZE;
        } else {
            if(!visible) flags|=SWP_SHOWWINDOW;
            relabel[c]=rebind || !visible;
        }
        int x=Scale(gridLeft+(c%columns)*strideX),y=top+crop;
        if(moves) moves=DeferWindowPos(moves,w,nullptr,x,y,Scale(cardW),h,flags);
        if(!moves) SetWindowPos(w,nullptr,x,y,Scale(cardW),h,flags);
    }
    if(moves) EndDeferWindowPos(moves);
    // WM_SETTEXT can synchronously draw an owner-drawn button. Finish all
    // geometry changes first so its crop and its native bounds always agree.
    for(int c=0;c<slots;++c) {
        if(relabel[c]) {
            wchar_t title[260];Title(lib->items[At(c)],title);
            SetWindowTextW(Item(IDC_CARD+c),title);
        }
        if(!covered && (rebind || c<columns)) InvalidateRect(Item(IDC_CARD+c),nullptr,FALSE);
    }
}
void RefreshGrid() {
    StopCardMotion();
    PlaceCards(true);
    RECT panel=Box(0,headerHeight,split,totalHeight-headerHeight);
    InvalidateRect(dialog,&panel,FALSE);
}
void InvalidateThumb() {
    auto r=Box(split-12,gridTop,9,gridBottom-gridTop+1);
    InvalidateRect(dialog,&r,FALSE);
}
void SetAction(Action next) {
    action=next;
    const wchar_t* label=next==Action::Applied?L"✓  已应用":
        next==Action::Applying?L"正在应用…":next==Action::Cancelling?L"正在取消…":
        next==Action::Failed?L"应用失败 · 重试":L"应用壁纸";
    SetWindowTextW(Item(IDOK),label);
    SetWindowTextW(Item(IDC_APPLY_OPTIONS),next==Action::Applied?L"应用更改":
                   next==Action::Applying?label:next==Action::Failed?L"重试":L"应用壁纸");
    for(int id:{IDOK,IDC_APPLY_OPTIONS}) {
        InvalidateRect(Item(id),nullptr,FALSE);
        if(next==Action::Applying || next==Action::Cancelling) UpdateWindow(Item(id));
    }
}
unsigned ShuffleTarget(){return DailyEnabled()?DailyMonitor():MonitorChoice();}
void SyncRandom() {
    downloaded=0;
    bool other=false;
    unsigned target=ShuffleTarget();
    for(int i=0;i<lib->count;++i) {
        auto& s=lib->items[i];
        if(!IsDownloaded(s)) continue;
        ++downloaded;
        if(target!=MonitorChoice() || lstrcmpiW(s.path,current)) other=true;
    }
    Enable(IDC_DAILY,DailyEnabled() || downloaded>0);
    Enable(IDC_SHUFFLE,other || !downloaded);
    SetWindowTextW(Item(IDC_SHUFFLE),downloaded?L"换一张":L"浏览在线壁纸");
    Enable(IDC_PREVIOUS,CanUndoShuffle(target));
    CheckDlgButton(dialog,IDC_DAILY,DailyEnabled()?BST_CHECKED:BST_UNCHECKED);
}
void Select(int index) {
    int p=Pos(index);
    if(p<0) p=filtered?0:-1;
    scroll.since=0;
    scrollTop=Reveal(p);
    selected=p<0 ? -1:order[p];
    auto kind=SelectedKind();
    const bool passive=selected>=0 && IsPointScene(lib->items[selected]);
    const bool enabled[]={Scene(kind)||kind==Kind::Elements,Scene(kind),Interactive(kind)&&!passive};
    for(int i=0;i<3;++i) {
        Enable(IDC_FPS+i,enabled[i]);
        Enable(IDC_FPS_SPIN+i,enabled[i]);
    }
    Enable(IDC_AUDIO,kind==Kind::Scene && !passive);
    Enable(IDC_APPLY_OPTIONS,selected>=0 && Interactive(kind));
    ShowWindow(Item(IDC_TUNE),tab==Local && Interactive(kind)?SW_SHOWNA:SW_HIDE);
    SetAction(selected>=0 && !lstrcmpiW(current,lib->items[selected].path)?Action::Applied:Action::Ready);
    if(tab==Preferences) SyncRandom();
    Enable(IDOK,selected>=0);
    Enable(IDC_REMOVE,selected>=0);
    Enable(IDC_UNDO,lib->CanUndo());
    RefreshGrid();
    Notify();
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
void Rebuild(int index,int fallbackPosition=-1) {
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
    if(filtered && fallbackPosition>=0) index=order[std::min(fallbackPosition,filtered-1)];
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
bool Apply() {
    if(selected<0 || action==Action::Applying || action==Action::Cancelling) return false;
    Options options;
    unsigned* values[]={&options.fps,&options.scale,&options.inputHz};
    for(int i=0;i<3;++i) {
        if(!IsWindowEnabled(Item(IDC_FPS+i))) continue;
        BOOL bad=FALSE;
        *values[i]=unsigned(Send(IDC_FPS_SPIN+i,UDM_GETPOS32,0,LPARAM(&bad)));
        if(bad) {
            SwitchTab(Preferences);
            Notify(L"请输入有效数值。帧率 1–240，渲染比例 25–100，鼠标 1–120。");
            SetFocus(Item(IDC_FPS+i));
            return false;
        }
    }
    options.audio=IsWindowEnabled(Item(IDC_AUDIO)) && IsDlgButtonChecked(dialog,IDC_AUDIO)==BST_CHECKED;
    bool global=IsDlgButtonChecked(dialog,IDC_GLOBAL)==BST_CHECKED;
    Source s=lib->items[selected];
    SetAction(Action::Applying);
    if(!ApplySource(MonitorChoice(),s.path,options,global)) {
        if(dialog) {
            Source actual{};
            ReadOptions(MonitorChoice(),actual,options,global);
            StringCchCopyW(current,ARRAYSIZE(current),actual.path);
            RefreshGrid();
            SetAction(Action::Failed);
        }
        return false;
    }
    if(!dialog) return true;
    StringCchCopyW(current,ARRAYSIZE(current),s.path);
    Select(selected);
    return true;
}
void ToggleWallpaper() {
    if(selected<0 || action==Action::Applying || action==Action::Cancelling) return;
    if(action!=Action::Applied) { Apply(); return; }
    Source expected=lib->items[selected];
    SetAction(Action::Cancelling);
    bool ok=CancelSource(MonitorChoice(),expected);
    if(!dialog) return;
    Source actual{};
    Options o;
    bool global;
    ReadOptions(MonitorChoice(),actual,o,global);
    StringCchCopyW(current,ARRAYSIZE(current),actual.path);
    Select(selected);
    if(!ok) Notify(L"无法撤下壁纸，请检查当前桌面和原图是否可用。");
}
void Move(int from,int to) {
    if(!CanMove() || from<0 || from==to || !lib->Move(from,to)) return;
    const int step=to>from?1:-1;
    auto lifted=thumbs[from];
    for(int i=from;i!=to;i+=step) thumbs[i]=thumbs[i+step];
    thumbs[to]=lifted;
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
    Rebuild(-1,i);
    Save();
}
void Undo() {
    int i=lib->Undo();
    if(i<0) return;
    ClearSearch(); ClearCovers(); Rebuild(i);
    Save();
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
    bool Finish(bool apply=false) {
        if(last<0) {
            MessageBoxW(dialog,error?error:L"无法添加该路径。",L"WispWall",MB_ICONWARNING);
            return false;
        }
        if(!apply && tab!=Local) SwitchTab(Local);
        ClearSearch();Rebuild(last);
        if(failed) {
            wchar_t line[96];
            StringCchPrintfW(line,96,L"未能导入 %d 项。%ls",failed,error?error:L"");
            Notify(line);
        }
        bool ok=!apply || Apply();
        if(oldCount!=lib->count) Save();
        return ok;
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
        L"*.gif;*.webp;*.html;*.htm;*.hlsl;*.wwp;project.json;wispwall.json\0所有文件\0*.*\0";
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
void Highlight(int id) {
    if(id==hot) return;
    if(hot>=0) InvalidateRect(Item(hot),nullptr,FALSE);
    hot=id;
    if(hot>=0) InvalidateRect(Item(hot),nullptr,FALSE);
}
#include "drag_motion.h"

void ScrollTo(int offset) {
    if(scrollTop==offset) return;
    if(!motion.scrolling) {
        StopCardMotion();
        if(IsWindowVisible(dialog) && !IsIconic(dialog)) {
            auto r=CardMotion::Area();
            auto layer=CreateWindowExW(0,L"Static",nullptr,WS_CHILD|WS_DISABLED|WS_CLIPSIBLINGS,
                r.left,r.top,r.right-r.left,r.bottom-r.top,dialog,nullptr,GetModuleHandleW(nullptr),nullptr);
            if(layer && motion.InitScroll() && SetWindowSubclass(layer,MotionProc,1,0)) {
                motion.layer=layer;
                SetWindowPos(layer,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOREDRAW);
            } else {
                if(layer) DestroyWindow(layer);
                motion.Clear();
            }
        }
    }
    int previous=First(),cell=GetDlgCtrlID(GetFocus())-IDC_CARD;
    scrollTop=offset;
    PlaceCards(previous!=First(),motion.scrolling);
    InvalidateThumb();
    if(cell>=0 && cell<slots) {
        int next=previous+cell-First();
        if(next>=0 && next<slots && (GetWindowLongW(Item(IDC_CARD+next),GWL_STYLE)&WS_VISIBLE))
            SetFocus(Item(IDC_CARD+next));
        else SetFocus(Item(IDC_LOCAL));
    }
    if(motion.scrolling) {
        RedrawWindow(motion.layer,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
        if(!SetTimer(motion.layer,1,120,nullptr)) StopCardMotion();
    }
}

void FinishDrag(bool drop=false) {
    drag.pressed=-1;
    if(!drag.ghost) return;
    const int from=drag.from,to=drag.to;
    KillTimer(dialog,edgeTimer);
    const bool commit=drop && to>=0 && CanMove();
    motion.Land(commit?to:from,!commit);
    drag={};
    if(GetCapture()==dialog) ReleaseCapture();
    SetCursor(LoadCursorW(nullptr,IDC_ARROW));
    if(commit) {
        if(from==to) Select(to);
        else Move(from,to);
        FocusSelection();
    } else RefreshGrid();
    motion.committing=false;
    motion.Repaint();
    if(!motion.ticking) StopCardMotion();
}
void PositionDrag(POINT p,int delta=0) {
    const int previous=scrollTop,first=First();
    const bool moved=drag.to==-2 || drag.pointer.x!=p.x || drag.pointer.y!=p.y;
    if(!moved && !delta) return;
    scrollTop=std::clamp(scrollTop+delta,0,MaxScroll());
    if(first!=First()) TrimCovers();
    drag.pointer=p;
    int to=-1,edge=0;
    RECT grid=Box(0,headerHeight,split,gridBottom-headerHeight);
    if(PtInRect(&grid,p)) {
        int prior=(drag.to==-2?drag.from:drag.to)-First();
        int col=CardMotion::Cell(p.x,gridLeft,strideX,cardW,columns,prior<0?-1:prior%columns);
        int y=p.y-CardTop(0)+(RowStep()-Scale(cardH))/2;
        int row=std::max(0,y/RowStep());
        if(prior>=0 && y>=prior/columns*RowStep()-Scale(8) &&
           y<(prior/columns+1)*RowStep()+Scale(8)) row=prior/columns;
        row=std::clamp(row,Cropped(0)>=Scale(cardH)?1:0,(Scale(gridBottom)-1-CardTop(0))/RowStep());
        to=First()+row*columns+col;
        if(to>=filtered) to=filtered-1;
        if(p.y<grid.top+Scale(28) && scrollTop>0) edge=-1;
        if(p.y>=grid.bottom-Scale(28) && scrollTop<MaxScroll()) edge=1;
    }
    if(drag.edge!=edge) {
        InvalidateThumb();
        KillTimer(dialog,edgeTimer);
        drag.edge=edge;
        if(edge) SetTimer(dialog,edgeTimer,260,nullptr);
    }
    SetCursor(LoadCursorW(nullptr,to<0?IDC_NO:IDC_SIZEALL));
    bool scrolled=drag.to==-2 || previous!=scrollTop;
    if(scrolled) InvalidateThumb();
    if(drag.to!=to) {
        if(!scrolled) {
            if(drag.to>=0) motion.TrackSlot(drag.to-First());
            if(to>=0) motion.TrackSlot(to-First());
        }
        drag.to=to;
    } else if(!scrolled) {motion.Repaint(true);return;}
    motion.Arrange(CardMotion::Now());
    motion.Repaint(!scrolled);
}
void Wheel(int delta) {
    if(!delta || !MaxScroll() || barGrab>=0 || drag.pressed>=0) return;
    UINT lines=3;
    SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
    if(!lines) return;
    int distance=lines==WHEEL_PAGESCROLL ? ViewHeight() :
        std::min(ViewHeight(),int(std::min(lines,100u))*Scale(36));
    int step=MulDiv(-delta,distance,WHEEL_DELTA);
    if(drag.ghost) { PositionDrag(drag.pointer,step);return; }
    // Accumulate wheel notches against the pending target. High-resolution
    // trackpad deltas already carry their own timing and should not lag.
    bool smooth=abs(delta)>=WHEEL_DELTA && AnimateUI();
    int start=smooth && scroll.since ? int(scroll.to) : scrollTop;
    int target=std::clamp(start+step,0,MaxScroll());
    scroll.value=float(scrollTop);
    scroll.Set(float(target),smooth);
    if(scroll.since && !SetTimer(dialog,chromeTimer,15,nullptr)) scroll.since=0;
    if(!scroll.since) ScrollTo(target);
}
void DragThumb(int y) {
    if(MaxScroll()==0) return;
    RECT thumb=ScrollThumb();
    if(y-barGrab==thumb.top) return;
    int travel=ViewHeight()-(thumb.bottom-thumb.top);
    int offset=std::clamp(y-barGrab-Scale(gridTop),0,travel);
    ScrollTo(MulDiv(offset,MaxScroll(),travel));
}
void BeginDrag(HWND card,POINT p) {
    drag.from=At(drag.pressed-IDC_CARD);
    drag.pressed=-1;
    if(drag.from<0 || !CanMove() || filtered<2) return;
    drag.initialScroll=scrollTop;
    drag.anchor.y+=Cropped(drag.from-First());
    MapWindowPoints(card,dialog,&p,1);
    // Keep capture while the source card scrolls out of view.
    SetCapture(dialog);
    if(GetCapture()!=dialog) return;
    StopCardMotion();
    RECT area=CardMotion::Area();
    HWND layer=CreateWindowExW(0,L"Static",nullptr,WS_CHILD|WS_DISABLED,
        area.left,area.top,area.right-area.left,area.bottom-area.top,dialog,HMENU(IDC_DRAG),GetModuleHandleW(nullptr),nullptr);
    if(!layer || !motion.Init() || !SetWindowSubclass(layer,MotionProc,1,0)) {
        if(layer) DestroyWindow(layer);
        motion.Clear();
        ReleaseCapture();
        return;
    }
    drag.ghost=motion.layer=layer;
    Highlight(-1);
    // Absorb the dead zone during lift-off without adding lag to subsequent moves.
    int slot=drag.from-First();
    int dx=p.x-drag.anchor.x-Scale(gridLeft+(slot%columns)*strideX);
    int dy=p.y-drag.anchor.y-CardTop(slot);
    if(abs(dx)<=Scale(16) && abs(dy)<=Scale(16)) motion.pickup={dx,dy};
    drag.to=-2; // force the initial repaint even when dragged outside the grid
    PositionDrag(p);
    motion.raisedAt=CardMotion::Now();
    if(motion.until<motion.raisedAt+135) motion.until=motion.raisedAt+135;
    SetWindowPos(layer,HWND_TOP,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW);
    motion.Repaint();
}
int DragThreshold(int metric) {
    int system=GetSystemMetricsForDpi(metric,dpi);
    return system>Scale(8) ? system : Scale(8);
}
LRESULT CALLBACK ButtonProc(HWND w,UINT msg,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR) {
    if(msg==WM_ERASEBKGND && id>=IDC_CARD) return TRUE;
    if(msg==WM_MOUSEMOVE && !drag.ghost) {
        if(hot!=int(id)) {
            Highlight(int(id));
            TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,w,0};
            TrackMouseEvent(&t);
        }
        if(drag.pressed==int(id) && (a&MK_LBUTTON)) {
            POINT p{GET_X_LPARAM(b),GET_Y_LPARAM(b)};
            if(abs(p.x-drag.anchor.x)>=DragThreshold(SM_CXDRAG) ||
               abs(p.y-drag.anchor.y)>=DragThreshold(SM_CYDRAG)) {
                BeginDrag(w,p);
                if(drag.ghost) return 0;
            }
        }
    }
    if(msg==WM_MOUSELEAVE && hot==int(id)) Highlight(-1);
    if(msg==WM_SETCURSOR && LOWORD(b)==HTCLIENT) {
        SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;
    }
    if(msg==WM_LBUTTONDOWN && id>=IDC_CARD && id<UINT_PTR(IDC_CARD+slots)) {
        scroll.since=0;
        StopCardMotion();
        if(CanMove()) {
            drag.pressed=int(id);
            drag.anchor={GET_X_LPARAM(b),GET_Y_LPARAM(b)};
        }
    }
    if((msg==WM_LBUTTONUP || msg==WM_CAPTURECHANGED || msg==WM_CANCELMODE) &&
       drag.pressed==int(id)) drag.pressed=-1;
    return DefSubclassProc(w,msg,a,b);
}
// Keep the native checkbox's keyboard, screen reader and hit-test behavior.
// Only the actual switch is clickable, never the descriptive label beside it.
LRESULT CALLBACK SwitchProc(HWND w,UINT msg,WPARAM a,LPARAM b,UINT_PTR index,DWORD_PTR) {
    if(msg==WM_ERASEBKGND) return TRUE;
    if(msg==WM_PAINT || msg==WM_PRINTCLIENT) {
        PAINTSTRUCT ps{};
        auto target=msg==WM_PAINT?BeginPaint(w,&ps):HDC(a);
        RECT r{};
        GetClientRect(w,&r);
        auto dc=CreateCompatibleDC(target);
        auto image=CreateCompatibleBitmap(target,r.right,r.bottom);
        auto old=SelectObject(dc,image);
        Fill(dc,r,white);
        bool enabled=IsWindowEnabled(w);
        float x=knobs[index].value;
        auto mix=[x](int a,int b){return int(a+(b-a)*x);};
        int left=(r.right-Scale(44))/2,top=(r.bottom-Scale(24))/2;
        RECT track={left,top,left+Scale(44),top+Scale(24)};
        Round(dc,track,enabled?RGB(mix(182,72),mix(190,69),mix(207,201)):faint,12);
        left+=Scale(3)+int(x*Scale(20)+.5f);top+=Scale(3);
        RECT dot={left,top,left+Scale(18),top+Scale(18)};
        Round(dc,dot,white,9);
        if(GetFocus()==w && !(SendMessageW(w,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)) DrawFocusRect(dc,&r);
        BitBlt(target,0,0,r.right,r.bottom,dc,0,0,SRCCOPY);
        SelectObject(dc,old); DeleteObject(image); DeleteDC(dc);
        if(msg==WM_PAINT) EndPaint(w,&ps);
        return 0;
    }
    if(msg==WM_SETCURSOR) {SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;}
    return DefSubclassProc(w,msg,a,b);
}
void TabControls() {
    for(int id:localIds) {
        bool visible=tab==Local && (id!=IDC_TUNE || Interactive(SelectedKind()));
        ShowWindow(Item(id),visible?SW_SHOWNA:SW_HIDE);
    }
    for(int id:prefIds) ShowWindow(Item(id),tab==Preferences?SW_SHOWNA:SW_HIDE);
    ShowWindow(Item(IDC_BACK),tab==Preferences?SW_SHOWNA:SW_HIDE);
    ShowWindow(Item(IDC_REVERT_START),tab==Preferences && undoStartup?SW_SHOWNA:SW_HIDE);
    for(int id:navIds) InvalidateRect(Item(id),nullptr,FALSE);
}
// Keep the system dropdown and keyboard semantics. The closed field shares
// the toolbar geometry, colors and focus treatment with the search control.
LRESULT CALLBACK ChoiceProc(HWND w,UINT msg,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR) {
    if(msg==WM_ERASEBKGND) return TRUE;
    if(msg==WM_PAINT || msg==WM_PRINTCLIENT) {
        PAINTSTRUCT ps{};
        HDC dc=msg==WM_PAINT?BeginPaint(w,&ps):HDC(a);
        RECT r{};GetClientRect(w,&r);
        bool focus=GetFocus()==w || SendMessageW(w,CB_GETDROPPEDSTATE,0,0);
        Fill(dc,r,white);
        Round(dc,r,focus?accent:faint,7);
        InflateRect(&r,-1,-1);
        Round(dc,r,white,6);
        wchar_t text[128]{};
        GetWindowTextW(w,text,128);
        if(GetDlgCtrlID(w)==IDC_MONITOR && r.right<Scale(180)) {
            auto label=wcsstr(text,L"    ");
            if(label) *label=0;
        }
        auto arrow=r;
        arrow.left=r.right-Scale(28);
        Text(dc,L"⌄",arrow,Normal,muted,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
        r.left+=Scale(9);r.right=arrow.left;
        Text(dc,text,r,Caption,ink);
        if(msg==WM_PAINT) EndPaint(w,&ps);
        return 0;
    }
    if(msg==WM_SETCURSOR && LOWORD(b)==HTCLIENT) {
        SetCursor(LoadCursorW(nullptr,IDC_HAND));
        return TRUE;
    }
    auto result=DefSubclassProc(w,msg,a,b);
    if(msg==WM_SETFOCUS || msg==WM_KILLFOCUS || msg==CB_SETCURSEL || msg==CB_SHOWDROPDOWN)
        InvalidateRect(w,nullptr,FALSE);
    return result;
}
void StepChrome() {
    auto now=GetTickCount64();
    bool active=false;
    if(scroll.Step(now)) {
        ScrollTo(int(scroll.value+.5f));
        active=scroll.since!=0;
    }
    if(marker.Step(now)) {
        RECT r=Box(0,54,navLeft[Preferences]+navWidth[Preferences],6);
        InvalidateRect(dialog,&r,FALSE);
        active|=marker.since!=0;
    }
    for(int i=0;i<switchCount;++i) if(knobs[i].Step(now)) {
        InvalidateRect(Item(switchIds[i]),nullptr,FALSE);
        active|=knobs[i].since!=0;
    }
    if(!active) KillTimer(dialog,chromeTimer);
}
struct WindowSize {
    DWORD width=defaultWidth,height=defaultHeight,maximized=0,remember=1;
    bool Valid()const {
        return width>=minWidth && width<=32768 && height>=minHeight && height<=32768 &&
               maximized<=1 && remember<=1;
    }
} normalBounds;
constexpr auto viewKey=L"Software\\WispWall";
void ReadSize() {
    normalBounds={};
    WindowSize saved;
    DWORD n=sizeof(saved);
    if(!catalogFile && RegGetValueW(HKEY_CURRENT_USER,viewKey,L"WindowSize1",RRF_RT_REG_BINARY,
             nullptr,&saved,&n)==ERROR_SUCCESS && n==sizeof(saved) && saved.Valid())
        normalBounds=saved;
    rememberSize=normalBounds.remember!=0;
    if(!rememberSize) normalBounds={};
    openMaximized=normalBounds.maximized!=0;
}
bool StoreSize() {
    if(catalogFile) return true;
    WindowSize save=rememberSize?normalBounds:WindowSize{};
    save.remember=rememberSize;
    return RegSetKeyValueW(HKEY_CURRENT_USER,viewKey,L"WindowSize1",REG_BINARY,&save,sizeof(save))==ERROR_SUCCESS;
}
SIZE OuterSize(int width,int height,UINT density) {
    RECT r=Box(0,0,width,height);
    AdjustWindowRectExForDpi(&r,GetWindowLongW(dialog,GWL_STYLE),FALSE,GetWindowLongW(dialog,GWL_EXSTYLE),density);
    return {r.right-r.left,r.bottom-r.top};
}
void MeasureGrid() {
    int first=First(),step=RowStep(),p=Pos(selected);
    bool keepSelected=p>=first && p<first+slots &&
        CardTop(p-first)>=Scale(gridTop) && CardTop(p-first)+Scale(cardH)<=Scale(gridBottom);
    split=totalWidth-std::clamp((totalWidth*34+50)/100,270,500);
    gridBottom=totalHeight-70;
    const int usable=split-47,space=gridBottom-gridTop;
    // At a fixed height, widening the window should not remove a whole
    // row because each cover grew one pixel taller.
    int fitRows=std::clamp((space+14)/163,2,8);
    int maxHeight=(space+14)/fitRows-14;
    int maxWidth=(maxHeight-45)*16/9+12;
    columns=std::clamp((usable+12+95)/210,2,8);
    cardW=std::min({(usable+12)/columns-12,maxWidth,320});
    cardH=((cardW-12)*9+8)/16+45;
    strideX=cardW+12;
    strideY=cardH+14;
    gridLeft=(split-columns*strideX+12)/2;
    // Reserve one extra row for partially visible cards on both edges.
    slots=std::min(Library::limit,columns*((ViewHeight()+RowStep()-1)/RowStep()+1));
    scroll.since=0;
    scrollTop=std::min(MaxScroll(),first/columns*RowStep()+MulDiv(scrollTop%step,RowStep(),step));
    if(keepSelected) scrollTop=Reveal(p);
}
void Arrange(bool rebuild=false) {
    if(arranging || IsIconic(dialog)) return;
    RECT bounds{};GetClientRect(dialog,&bounds);
    if(!bounds.right || !bounds.bottom) return;
    arranging=true;
    const int focus=GetDlgCtrlID(GetFocus());
    if(ready) { FinishDrag(); StopCardMotion(); }
    totalWidth=std::max(minWidth,MulDiv(bounds.right,96,dpi));
    totalHeight=std::max(minHeight,MulDiv(bounds.bottom,96,dpi));
    normalBounds.maximized=IsZoomed(dialog)!=FALSE;
    if(!normalBounds.maximized) {normalBounds.width=totalWidth; normalBounds.height=totalHeight;}
    MeasureGrid();
    HFONT old[FontCount]{};
    if(rebuild) {
        int sizes[]={15,13,15,21,26};
        for(int i=0;i<FontCount;++i) {
            old[i]=fonts[i];
            fonts[i]=CreateFontW(-Scale(sizes[i]),0,0,0,i>=Bold?FW_SEMIBOLD:FW_NORMAL,FALSE,FALSE,FALSE,
                DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        }
    }
    HDWP moves=BeginDeferWindowPos(36);
    auto control=[&](int id,const wchar_t* cls,const wchar_t* label,DWORD style,int l,int t,int w,int h,DWORD ex=0){
        HWND child=Item(id);
        bool create=!child;
        if(create) {
            child=CreateWindowExW(ex,cls,label,WS_CHILD|WS_TABSTOP|WS_CLIPSIBLINGS|style,
                0,0,0,0,dialog,HMENU(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
            if(!lstrcmpW(cls,L"Button") && (style&BS_TYPEMASK)==BS_OWNERDRAW)
                SetWindowSubclass(child,ButtonProc,id,0);
            if(!lstrcmpW(cls,L"ComboBox")) SetWindowSubclass(child,ChoiceProc,id,0);
        }
        if(rebuild || create) SendMessageW(child,WM_SETFONT,WPARAM(fonts[Normal]),FALSE);
        if(id>=IDC_CARD) return; // Placed and clipped together in PlaceCards().
        constexpr auto flags=SWP_NOACTIVATE|SWP_NOZORDER;
        if(moves) moves=DeferWindowPos(moves,child,nullptr,Scale(l),Scale(t),Scale(w),Scale(h),flags);
        if(!moves) SetWindowPos(child,nullptr,Scale(l),Scale(t),Scale(w),Scale(h),flags);
    };
    auto button=[&](int id,const wchar_t* label,int x,int y,int w,int h) {
        control(id,L"Button",label,BS_OWNERDRAW|BS_NOTIFY,x,y,w,h);
    };
    bool narrow=totalWidth<870,compact=totalWidth<980;
    int addW=compact?86:112,addX=totalWidth-20-addW;
    int monitorW=compact?154:202,monitorX=addX-12-monitorW;
    int sortW=compact?112:132,sortX=monitorX-(compact?10:20)-sortW;
    navLeft[Local]=narrow?8:16;
    navWidth[Local]=navWidth[Online]=navWidth[Collection]=narrow?54:totalWidth<1060?82:96;
    navWidth[Preferences]=narrow?58:64;
    for(int i=1;i<tabCount;++i) navLeft[i]=navLeft[i-1]+navWidth[i-1];
    marker.Set(float(navLeft[tab]+navWidth[tab]/2),false);
    searchX=navLeft[Preferences]+navWidth[Preferences]+(narrow?8:17);
    int lastSearchW=searchW;
    searchW=std::min(430,sortX-searchX-13);
    searchX=sortX-searchW-13;
    const wchar_t* tabs[]={narrow?L"本地":L"本地壁纸",narrow?L"在线":L"在线壁纸",
                           narrow?L"合集":L"壁纸合集",L"设置"};
    static_assert(ARRAYSIZE(tabs)==tabCount);
    for(int i=0;i<tabCount;++i) {
        button(navIds[i],tabs[i],navLeft[i],6,navWidth[i],46);
        if(rebuild || GetWindowTextLengthW(Item(navIds[i]))!=int(wcslen(tabs[i])))
            SetWindowTextW(Item(navIds[i]),tabs[i]);
    }
    control(IDC_SEARCH,L"Edit",L"",ES_AUTOHSCROLL,searchX+34,20,searchW-42,22);
    control(IDC_SORT,L"ComboBox",L"",CBS_DROPDOWNLIST|WS_VSCROLL,sortX,12,sortW,170);
    control(IDC_MONITOR,L"ComboBox",L"",CBS_DROPDOWNLIST|WS_VSCROLL,monitorX,12,monitorW,225);
    if(rebuild || (searchW<164)!=(lastSearchW<164))
        Send(IDC_SEARCH,EM_SETCUEBANNER,TRUE,LPARAM(searchW<164?L"搜索壁纸":L"搜索名称或类型"));
    if(rebuild) for(int id:{IDC_SORT,IDC_MONITOR}) {
        Send(id,CB_SETDROPPEDWIDTH,Scale(id==IDC_MONITOR?240:150));
    }
    const wchar_t* add=compact?L"＋ 添加":L"＋ 添加壁纸";
    button(IDC_BROWSE,add,addX,12,addW,36);
    if(GetWindowTextLengthW(Item(IDC_BROWSE))!=int(wcslen(add))) SetWindowTextW(Item(IDC_BROWSE),add);
    for(int i=0;i<slots;++i) button(IDC_CARD+i,L"",0,0,0,0);
    for(int i=slots;i<visibleSlots;++i) {
        ShowWindow(Item(IDC_CARD+i),SW_HIDE);
    }
    visibleSlots=slots;
    int removeX=split-24-154;
    button(IDC_REMOVE,L"移出库",removeX,gridBottom+14,82,32);
    button(IDC_UNDO,L"撤销",removeX+90,gridBottom+14,64,32);
    Detail d;
    button(IDC_TUNE,L"调整参数",d.x+d.w-94,d.info,94,32);
    button(IDOK,L"应用壁纸",d.x,d.bottom,d.w,40);

    SettingsLayout p;
    int x=p.x,y=p.y,w=p.inner;
    button(IDC_RESTORE,L"恢复内置",y+w-104,p.restore-16,104,32);
    button(IDC_DEFAULTS,L"恢复默认",y+w-104,p.top+10,104,32);
    button(IDC_SHUFFLE,L"换一张",x,p.top+65,(w-10)/2,32);
    button(IDC_PREVIOUS,L"恢复上一张",x+(w-10)/2+10,p.top+65,(w-10)/2,32);
    button(IDC_RESET_SIZE,L"默认大小",x+w-164,p.row(3)-16,96,32);
    button(IDC_UPDATE,L"检查更新",x+w-164,p.row(4)-16,96,32);
    for(int i=0;i<3;++i) {
        int left=y+i*p.col;
        control(IDC_FPS+i,L"Edit",L"",ES_NUMBER|ES_AUTOHSCROLL,left,p.fields,p.col-38,34,WS_EX_CLIENTEDGE);
        control(IDC_FPS_SPIN+i,UPDOWN_CLASSW,L"",UDS_SETBUDDYINT|UDS_ARROWKEYS,left+p.col-39,p.fields,27,34);
        if(!ready) {
            Send(IDC_FPS_SPIN+i,UDM_SETBUDDY,WPARAM(Item(IDC_FPS+i)));
            Send(IDC_FPS_SPIN+i,UDM_SETRANGE32,i==1?25:1,i==0?240:i==1?100:120);
            Send(IDC_FPS+i,EM_SETLIMITTEXT,3);
        }
        if(rebuild) Send(IDC_FPS+i,EM_SETMARGINS,EC_LEFTMARGIN,Scale(6));
    }
    const wchar_t* checks[]={L"开机自启动",L"多屏同步暂停",L"随系统声音律动",L"每日随机",L"使用电池时暂停",L"记住窗口大小",L"自动检查更新"};
    int sy[]={p.row(2),p.row(1),p.sound,p.top+25,p.row(0),p.row(3),p.row(4)};
    static_assert(ARRAYSIZE(checks)==switchCount && ARRAYSIZE(sy)==switchCount);
    for(int i=0;i<switchCount;++i) {
        control(switchIds[i],L"Button",checks[i],BS_AUTOCHECKBOX,(i==2?y:x)+w-56,sy[i]-17,56,34);
        if(!ready) SetWindowSubclass(Item(switchIds[i]),SwitchProc,i,0);
    }
    button(IDC_REVERT_START,L"撤销",x+w-140,p.row(2)-17,72,34);
    button(IDC_BACK,L"返回",p.right+p.w-266,p.bar,88,40);
    button(IDC_APPLY_OPTIONS,L"应用壁纸",p.right+p.w-166,p.bar,166,40);
    if(moves) EndDeferWindowPos(moves);
    if(rebuild) for(int id:{IDC_SORT,IDC_MONITOR})
        Send(id,CB_SETITEMHEIGHT,WPARAM(-1),Scale(36)-6);
    if(!ready) {
        for(int id:navIds) ShowWindow(Item(id),SW_SHOWNA);
        ShowWindow(Item(IDC_MONITOR),SW_SHOWNA);
        ShowWindow(Item(IDC_BROWSE),SW_SHOWNA);
        TabControls();
    } else {
        RefreshGrid();
        if(tab==Local && focus>=IDC_CARD && focus<IDC_CARD+Library::limit) FocusSelection();
    }
    LayoutPage();
    for(auto font:old) if(font) DeleteObject(font);
    RedrawWindow(dialog,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    arranging=false;
}
void Layout(UINT requested,const RECT* suggested=nullptr) {
    arranging=true;
    StopCardMotion();
    MONITORINFO mi{sizeof(MONITORINFO),{},{},0};
    HMONITOR monitor=suggested?MonitorFromRect(suggested,MONITOR_DEFAULTTONEAREST):
                              MonitorFromWindow(dialog,MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(monitor,&mi);
    RECT area=mi.rcWork;
    LONG aw=area.right-area.left,ah=area.bottom-area.top;
    int previousStep=RowStep();
    dpi=int(requested);
    SIZE minimum;
    do {
        minimum=OuterSize(minWidth,minHeight,requested);
        if((minimum.cx<=aw && minimum.cy<=ah) || dpi<=60) break;
        --dpi;
    } while(true);
    scrollTop=MulDiv(scrollTop,RowStep(),previousStep);
    SIZE sz=OuterSize(normalBounds.width,normalBounds.height,requested);
    if(suggested) sz={suggested->right-suggested->left,suggested->bottom-suggested->top};
    LONG width=std::min(aw,std::max(minimum.cx,sz.cx)),height=std::min(ah,std::max(minimum.cy,sz.cy));
    LONG x=suggested?suggested->left:area.left+(aw-width)/2;
    LONG y=suggested?suggested->top:area.top+(ah-height)/2;
    if(!IsZoomed(dialog))
        SetWindowPos(dialog,nullptr,std::clamp(x,area.left,area.right-width),std::clamp(y,area.top,area.bottom-height),
                     width,height,SWP_NOZORDER|SWP_NOACTIVATE);
    arranging=false;
    Arrange(true);
}
INT_PTR CALLBACK SettingsProc(HWND w,UINT msg,WPARAM a,LPARAM b) {
    switch(msg) {
    case WM_INITDIALOG:
        dialog=w;
        ready=arranging=false;
        visibleSlots=filtered=scrollTop=downloaded=0;
        barGrab=-1;
        scroll={};
        ReadSize();
        tab=backTab=Local;
        viewingSpace=undoStartup=false;
        marker.Set(float(navLeft[0]+navWidth[0]/2),false);
        selected=hot=-1;
        drag={};
        loading=true;
        notice[0]=current[0]=0;
        SendMessageW(w,WM_SETICON,ICON_BIG,LPARAM(AppIcon()));
        SendMessageW(w,WM_SETICON,ICON_SMALL,LPARAM(AppIcon()));
        SetDialogDpiChangeBehavior(w,DDC_DISABLE_ALL,DDC_DISABLE_ALL);
        Layout(GetDpiForWindow(w));
        ready=true;
        CheckDlgButton(w,IDC_REMEMBER,rememberSize?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(w,IDC_BATTERY,PauseOnBattery()?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(w,IDC_DAILY,DailyEnabled()?BST_CHECKED:BST_UNCHECKED);
        Send(IDC_SEARCH,EM_SETLIMITTEXT,127);
        Send(IDC_SEARCH,EM_SETMARGINS,EC_LEFTMARGIN,Scale(2));
        Send(IDC_SORT,CB_ADDSTRING,0,LPARAM(L"自定义顺序"));
        Send(IDC_SORT,CB_ADDSTRING,0,LPARAM(L"按名称排序"));
        Send(IDC_SORT,CB_ADDSTRING,0,LPARAM(L"按类型排序"));
        Send(IDC_SORT,CB_SETCURSEL,lib->sort);
        CheckDlgButton(w,IDC_STARTUP,StartsAtLogin()?BST_CHECKED:BST_UNCHECKED);
        SyncUpdates();
        ListDisplays();
        LoadDisplay();
        if(readOnly) Notify(L"无法读取原壁纸库，已进入临时模式，未覆盖原数据。");
        FocusSelection();
        return FALSE;
    case WM_DROPFILES:FinishDrag();Drop(HDROP(a));return TRUE;
    case WM_GETMINMAXINFO:
        if(dialog==w && ready) {
            auto limits=reinterpret_cast<MINMAXINFO*>(b);
            auto size=OuterSize(minWidth,minHeight,GetDpiForWindow(w));
            limits->ptMinTrackSize={size.cx,size.cy};
            return TRUE;
        }
        break;
    case WM_DPICHANGED:
        if(!ready || arranging) break;
        FinishDrag();Layout(HIWORD(a),reinterpret_cast<RECT*>(b));return TRUE;
    case WM_DISPLAYCHANGE:
        FinishDrag();ListDisplays();LoadDisplay();return TRUE;
    case WM_SIZE:
        if(ready && a!=SIZE_MINIMIZED) Arrange();
        break;
    case WM_MOVE:
        if(ready && !arranging) LayoutPage();
        break;
    case syncMessage:
        FinishDrag();
        CheckDlgButton(w,IDC_STARTUP,StartsAtLogin()?BST_CHECKED:BST_UNCHECKED);
        LoadDisplay();return TRUE;
    case WM_ERASEBKGND:return TRUE;
    case WM_PRINTCLIENT:
        Paint(HDC(a));return TRUE;
    case WM_PAINT:{
        PAINTSTRUCT ps;
        auto dc=BeginPaint(w,&ps);
        RECT clip=ps.rcPaint;
        auto mem=CreateCompatibleDC(dc);
        int width=clip.right-clip.left,height=clip.bottom-clip.top;
        auto image=CreateCompatibleBitmap(dc,width,height);
        if(mem && image && width && height) {
            auto old=SelectObject(mem,image);
            SetViewportOrgEx(mem,-clip.left,-clip.top,nullptr);
            Paint(mem);
            BitBlt(dc,clip.left,clip.top,width,height,mem,clip.left,clip.top,SRCCOPY);
            SelectObject(mem,old);
        } else Paint(dc);
        if(image) DeleteObject(image);
        if(mem) DeleteDC(mem);
        EndPaint(w,&ps);
        return TRUE;
    }
    case WM_DRAWITEM:
        if(motion.scrolling && a>=IDC_CARD && a<UINT(IDC_CARD+slots)) return TRUE;
        if(lib && (a==IDC_DRAG || reinterpret_cast<DRAWITEMSTRUCT*>(b)->CtlType==ODT_BUTTON)) {
            BufferedButton(*reinterpret_cast<DRAWITEMSTRUCT*>(b));
            return TRUE;
        }
        break;
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORSTATIC:
        SetBkMode(HDC(a),TRANSPARENT);
        return INT_PTR(GetSysColorBrush(COLOR_WINDOW));
    case WM_ACTIVATE:
        if(LOWORD(a)==WA_INACTIVE) FinishDrag();
        break;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
    case WM_RBUTTONDOWN:
        if(barGrab>=0) {
            barGrab=-1;
            if(GetCapture()==dialog) ReleaseCapture();
            InvalidateThumb();
        }
        FinishDrag();
        break;
    case WM_DESTROY:
        if(ready) StoreSize();
        ready=false;
        FinishDrag();
        StopCardMotion();
        KillTimer(w,chromeTimer);
        CloseSpace();
        CloseOnline();
        CloseCollection();
        break;
    case WM_LBUTTONDOWN:
        if(tab==Local && !drag.ghost && MaxScroll()) {
            POINT p{GET_X_LPARAM(b),GET_Y_LPARAM(b)};
            RECT track=Box(split-17,gridTop,17,gridBottom-gridTop);
            if(!PtInRect(&track,p)) break;
            scroll.since=0;
            auto thumb=ScrollThumb();
            barGrab=p.y>=thumb.top && p.y<thumb.bottom?p.y-thumb.top:(thumb.bottom-thumb.top)/2;
            SetCapture(dialog);
            DragThumb(p.y);
            InvalidateThumb();
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
        if(barGrab>=0) {
            DragThumb(GET_Y_LPARAM(b));
            if(msg==WM_LBUTTONUP || !(a&MK_LBUTTON)) ReleaseCapture();
            return TRUE;
        }
        if(!drag.ghost) break;
        if(msg==WM_LBUTTONUP || (a&MK_LBUTTON))
            PositionDrag({GET_X_LPARAM(b),GET_Y_LPARAM(b)});
        if(msg==WM_LBUTTONUP || !(a&MK_LBUTTON)) FinishDrag(msg==WM_LBUTTONUP);
        return TRUE;
    case WM_TIMER:
        if(a==chromeTimer) {StepChrome();return TRUE;}
        if(a!=edgeTimer || !drag.ghost || !drag.edge) break;
        SetTimer(dialog,edgeTimer,16,nullptr);
        PositionDrag(drag.pointer,drag.edge*Scale(8));
        return TRUE;
    case WM_MOUSEWHEEL: {
        if(tab!=Local) break;
        Wheel(GET_WHEEL_DELTA_WPARAM(a));
        return TRUE;
    }
    case WM_COMMAND: {
        int id=LOWORD(a),event=HIWORD(a);
        if(drag.ghost && (event==BN_CLICKED || event==EN_CHANGE || event==CBN_SELCHANGE)) {
            FinishDrag();
            if(id==IDCANCEL) return TRUE;
        }
        if(id==IDC_SEARCH && (event==EN_SETFOCUS || event==EN_KILLFOCUS)) {
            auto search=Box(searchX-1,11,searchW+2,38);
            InvalidateRect(w,&search,FALSE);
        }
        else if(id==IDC_SEARCH && event==EN_CHANGE && !loading) Rebuild(selected);
        else if(id==IDC_MONITOR && event==CBN_SELCHANGE) LoadDisplay();
        else if(id==IDC_SORT && event==CBN_SELCHANGE) {
            lib->sort=int(Send(IDC_SORT,CB_GETCURSEL));Rebuild(selected);Save();
        } else if(tab==Local && id>=IDC_CARD && id<IDC_CARD+slots && (event==BN_CLICKED || event==BN_DBLCLK)) {
            Select(At(id-IDC_CARD));
            FocusSelection();
            if(event==BN_DBLCLK) Apply();
        } else if(event!=BN_CLICKED) return FALSE;
        else if(id==IDOK) {if(tab==Local) ToggleWallpaper();}
        else if(id==IDCANCEL || id==IDC_BACK) {
            if(tab==Preferences) SwitchTab(backTab);
            else if(viewingSpace) LeaveSpace();
            else if(tab==Online || tab==Collection) SwitchTab(Local);
            else SendMessageW(w,WM_CLOSE,0,0);
        }
        else if(id==IDC_BROWSE) Browse();
        else if(id==IDC_LOCAL) SwitchTab(Local);
        else if(id==IDC_ONLINE) { if(viewingSpace) LeaveSpace(); else SwitchTab(Online); }
        else if(id==IDC_COLLECTION) SwitchTab(Collection);
        else if(id==IDC_PREFERENCES || id==IDC_TUNE) SwitchTab(Preferences);
        else if(id==IDC_APPLY_OPTIONS && tab==Preferences) {
            if(Apply()) SwitchTab(Local);
        }
        else if(id==IDC_REMOVE) Remove();
        else if(id==IDC_UNDO) Undo();
        else if(tab!=Preferences) return FALSE;
        else if(id==IDC_DAILY) {
            bool ok=SetDaily(Checked(id),MonitorChoice());
            SyncRandom();
            RefreshSwitches(true);
            Notify(ok?L"":L"无法保存每日随机设置。");
        } else if(id==IDC_SHUFFLE || id==IDC_PREVIOUS) {
            if(id==IDC_SHUFFLE && !downloaded) { SwitchTab(Online); return TRUE; }
            unsigned target=ShuffleTarget();
            bool ok=id==IDC_SHUFFLE?ShuffleNow(target):UndoShuffle(target);
            if(ok && target!=MonitorChoice()) Send(IDC_MONITOR,CB_SETCURSEL,target);
            if(ok) LoadDisplay();
            else {
                SyncRandom();
                Notify(id==IDC_PREVIOUS?L"上一张壁纸已不可用。":L"没有其他可用的已下载壁纸。");
            }
        } else if(id==IDC_BATTERY) {
            bool ok=SetBatteryPause(Checked(id));
            CheckDlgButton(w,id,PauseOnBattery()?BST_CHECKED:BST_UNCHECKED);
            RefreshSwitches(true);
            Notify(ok?L"":L"无法保存电池设置。");
        } else if(id==IDC_REMEMBER) {
            rememberSize=Checked(id);
            if(!StoreSize()) {
                rememberSize=!rememberSize;
                CheckDlgButton(w,id,rememberSize?BST_CHECKED:BST_UNCHECKED);
                Notify(L"无法保存窗口设置。");
            } else Notify();
            RefreshSwitches(true);
        } else if(id==IDC_RESET_SIZE) {
            if(IsZoomed(w)) ShowWindow(w,SW_RESTORE);
            normalBounds={};
            Layout(GetDpiForWindow(w));
        } else if(id==IDC_AUTO_UPDATE) {
            bool ok=update::SetAutomatic(Checked(id));
            if(!ok) SyncUpdates();
            Notify(ok?L"":L"无法保存自动检查更新设置。");
        } else if(id==IDC_UPDATE) {
            RequestUpdate();
        } else if(id==IDC_RESTORE) {
            int n=lib->Restore();
            ClearSearch(); Rebuild(selected);
            if(n) Save();
        } else if(id==IDC_DEFAULTS) {
            SetOptions({},Checked(IDC_GLOBAL));
            Notify();
        } else if(id==IDC_GLOBAL) {
            SetGlobalPause(Checked(id));
            RefreshSwitches(true);
        } else if(id==IDC_AUDIO) {
            RefreshSwitches(true);
        } else if(id==IDC_STARTUP || (id==IDC_REVERT_START && undoStartup)) {
            bool enable=Checked(IDC_STARTUP) != (id==IDC_REVERT_START);
            if(StartAtLogin(enable)) {
                undoStartup=id==IDC_STARTUP;
                ShowWindow(Item(IDC_REVERT_START),undoStartup?SW_SHOWNA:SW_HIDE);
                if(!undoStartup) SetFocus(Item(IDC_STARTUP));
                Notify();
            }
            else {
                Notify(L"没有更改启动设置。请检查程序路径和当前用户权限。");
            }
            CheckDlgButton(w,IDC_STARTUP,StartsAtLogin()?BST_CHECKED:BST_UNCHECKED);
            RefreshSwitches(true);
        } else return FALSE;
        return TRUE;
    }
    case WM_CLOSE:
        if(!CollectionDownloading() ||
           MessageBoxW(w,L"壁纸合集仍在下载。关闭壁纸库会取消下载，确定关闭吗？",
                       L"WispWall",MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)==IDOK)
            CloseSettings();
        return TRUE;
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

void SyncUpdates() {
    if(!dialog || !ready) return;
    using update::State;
    const auto& status=update::Get();
    auto state=status.state;
    CheckDlgButton(dialog,IDC_AUTO_UPDATE,status.automatic?BST_CHECKED:BST_UNCHECKED);
    SetWindowTextW(Item(IDC_UPDATE),state==State::Checking?L"正在检查…":
        state==State::Downloading?L"正在下载…":state==State::Available?L"立即更新":
        state==State::InstallFailed?L"重试更新":state==State::Failed?L"重新检查":L"检查更新");
    Enable(IDC_UPDATE,state!=State::Checking && state!=State::Downloading);
    InvalidateRect(Item(IDC_PREFERENCES),nullptr,FALSE);
    if(tab==Preferences) {
        RefreshSwitches(true);
        SettingsLayout p;
        auto r=Box(p.x,p.first+4*p.step,p.inner,p.step);
        InvalidateRect(dialog,&r,FALSE);
    }
}
void SyncPlayback() {
    if(!dialog) return;
    RECT r=Box(split,totalHeight-115,totalWidth-split,60);
    InvalidateRect(dialog,&r,FALSE);
}
void SwitchTab(int index) {
    if(!dialog || index<0 || index>=tabCount || int(tab)==index) return;
    FinishDrag();
    scroll.since=0;
    if(barGrab>=0) ReleaseCapture();
    StopCardMotion();
    Highlight(-1);
    if(tab==Online) {
        if(viewingSpace) CloseSpace();
        viewingSpace=false;
        HideOnline();
    } else if(tab==Collection) HideCollection();
    if(index==Preferences) backTab=tab;
    tab=static_cast<PageId>(index);
    marker.Set(float(navLeft[index]+navWidth[index]/2),AnimateUI());
    if(marker.since && !SetTimer(dialog,chromeTimer,15,nullptr)) marker.Set(marker.to,false);
    TabControls();
    RefreshGrid();
    if(tab==Preferences) {
        CheckDlgButton(dialog,IDC_STARTUP,StartsAtLogin()?BST_CHECKED:BST_UNCHECKED);
        SyncRandom();
        RefreshSwitches();
        SetFocus(Item(IDC_PREFERENCES));
    } else if(tab==Local) {
        SyncPlayback();
        FocusSelection();
    } else if(tab==Collection) {
        SetFocus(Item(IDC_COLLECTION));
        ShowCollection(dialog,WebBounds());
    } else ShowOnline(dialog,WebBounds());
    Notify();
}
void ReturnToLibrary() { SwitchTab(Local); }
void OpenSpace() {
    if(!dialog || tab!=Online || viewingSpace) return;
    HideOnline();
    viewingSpace=true;
    ShowSpace(dialog,WebBounds());
}
void LeaveSpace(const wchar_t* query) {
    if(!dialog || tab!=Online || !viewingSpace) return;
    wchar_t title[128]{};
    if(query) StringCchCopyNW(title,128,query,127);
    viewingSpace=false;
    CloseSpace();
    ShowOnline(dialog,WebBounds());
    if(*title) SearchOnline(title);
}
bool ImportOnline(const wchar_t* file) {
    if(!dialog || !file || !*file) return false;
    FinishDrag();
    Import imp;
    imp.Add(file);
    return imp.Finish(true);
}
bool ImportCollection(const wchar_t* file,bool apply) {
    if(!dialog || !ready || !file || !*file) return false;
    FinishDrag();
    Import imp;
    imp.Add(file);
    if(imp.last<0) return false; // The collection page reports installation errors.
    // Reinstalling can restore a missing sidecar cover.
    thumbs[imp.last].Reset();
    if(apply || tab==Collection) {
        ClearSearch();
        Rebuild(imp.last);
    } else {
        // A download can finish after the user starts browsing elsewhere.
        const int top=scrollTop;
        Rebuild(selected);
        if(tab==Local) ScrollTo(top);
    }
    if(imp.oldCount!=lib->count && !Save()) return false;
    return !apply || Apply();
}
void ShowSettings(HWND owner) {
    if(!dialog && !OpenLibrary(owner)) {
        MessageBoxW(owner,L"无法打开壁纸库。",L"WispWall",MB_ICONERROR);
        SettingsClosed();return;
    }
    ShowWindow(dialog,IsIconic(dialog)?SW_RESTORE:openMaximized?SW_SHOWMAXIMIZED:SW_SHOW);
    openMaximized=false;
    SetForegroundWindow(dialog);
}
bool SettingsOpen(){return dialog!=nullptr;}
void SyncSettings(){
    if(dialog && action!=Action::Applying && action!=Action::Cancelling)
        PostMessageW(dialog,syncMessage,0,0);
}
void CloseSettings(){if(dialog) DestroyWindow(dialog);}
bool FilterSettings(MSG* m) {
    if(!dialog) return false;
    // With focus-based wheel routing, an edit or a closed combo can still
    // own the message even though the pointer has returned to the grid.
    if(m->message==WM_MOUSEWHEEL && tab==Local && IsChild(dialog,m->hwnd)) {
        int id=GetDlgCtrlID(m->hwnd);
        if(id==IDC_SEARCH || ((id==IDC_SORT || id==IDC_MONITOR) && !Send(id,CB_GETDROPPEDSTATE))) {
            POINT p{GET_X_LPARAM(m->lParam),GET_Y_LPARAM(m->lParam)};
            ScreenToClient(dialog,&p);
            RECT grid=Box(0,headerHeight,split,gridBottom-headerHeight);
            if(PtInRect(&grid,p)) { Wheel(GET_WHEEL_DELTA_WPARAM(m->wParam));return true; }
        }
    }
    if(m->message==WM_KEYDOWN && (m->hwnd==dialog || IsChild(dialog,m->hwnd))) {
        int id=GetDlgCtrlID(m->hwnd);
        const bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
        const auto k=m->wParam;
        if(drag.ghost) {
            if(k==VK_ESCAPE) FinishDrag();
            return true;
        }
        if(ctrl && k>='1' && k<'1'+tabCount) {SwitchTab(int(k-'1'));return true;}
        if(ctrl && k==VK_TAB) {
            int step=(GetKeyState(VK_SHIFT)&0x8000)?tabCount-1:1;
            SwitchTab((int(tab)+step)%tabCount);
            return true;
        }
        if(ctrl && k=='F' && tab==Local) {SetFocus(Item(IDC_SEARCH));Send(IDC_SEARCH,EM_SETSEL,0,-1);return true;}
        if(ctrl && k=='O') {Browse();return true;}
        if(tab==Collection && k==VK_RETURN && IsChild(dialog,m->hwnd) &&
           GetParent(m->hwnd)!=dialog && (GetWindowLongW(m->hwnd,GWL_STYLE)&BS_TYPEMASK)==BS_OWNERDRAW) {
            SendMessageW(m->hwnd,BM_CLICK,0,0);
            return true;
        }
        if(tab!=Local) return IsDialogMessageW(dialog,m)!=FALSE;
        if(k==VK_ESCAPE && GetWindowTextLengthW(Item(IDC_SEARCH))) {ClearSearch();Rebuild(selected);return true;}
        if(id!=IDC_SEARCH && (id<IDC_FPS || id>IDC_INPUT) && ctrl && k=='Z') {Undo();return true;}
        if(id>=IDC_CARD && id<IDC_CARD+slots) {
            int index=At(id-IDC_CARD);
            if(index<0) return true;
            if(k==VK_DELETE) {Select(index);Remove();FocusSelection();return true;}
            if(k==VK_RETURN) {Select(index);Apply();FocusSelection();return true;}
            if(k==VK_HOME || k==VK_END || k==VK_PRIOR || k==VK_NEXT) {
                int jump=columns*std::max(1,ViewHeight()/RowStep());
                int p=k==VK_HOME?0:k==VK_END?filtered-1:std::clamp(Pos(index)+(k==VK_NEXT?jump:-jump),0,filtered-1);
                Select(order[p]);FocusSelection();return true;
            }
            int delta=k==VK_LEFT?-1:k==VK_RIGHT?1:k==VK_DOWN?columns:k==VK_UP?-columns:0;
            if(delta) {
                int p=Pos(index)+delta;
                if(ctrl) Move(index,index+delta);
                else if(p>=0 && p<filtered) Select(order[p]);
                if(selected>=0) FocusSelection();
                return true;
            }
        }
    }
    if(tab==Online && OnlineWindow() && IsChild(OnlineWindow(),m->hwnd)) return false;
    return IsDialogMessageW(dialog,m)!=FALSE;
}
HICON AppIcon() {
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDI_WISP),
                                         IMAGE_ICON,0,0,LR_DEFAULTSIZE|LR_SHARED));
}

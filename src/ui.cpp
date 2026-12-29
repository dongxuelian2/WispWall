#include "ui.h"
#include "resource.h"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <cmath>
#include <cwchar>
#include <new>
#include <initializer_list>

namespace {
HWND dialog;
HFONT heading;
int selected = -1;
constexpr const wchar_t* presets[] = {L":pendulum", L":turbulence", L":starlight", L":aurora"};
constexpr const wchar_t* hints[] = {
    L"拖动摆球改变轨迹，点击时钟调节帧率",
    L"划过平静水面，拨动墨流，松手后涡流逐渐消散",
    L"移动鼠标，拨开漂浮的星屑",
    L"移动鼠标，体验山景视差"
};

// Four compact illustrations, generated once while the picker is open.
// Avoid opening the renderers, graphics devices or audio for previews.
constexpr int tw = 160, th = 84;
DWORD* previews[ARRAYSIZE(presets)]{};

DWORD Mix(DWORD a, DWORD b, float f) {
    if (f <= 0) return a;
    if (f >= 1) return b;
    DWORD c = 0;
    for (int i = 0; i <= 16; i += 8)
        c |= DWORD(((a >> i) & 255) * (1-f) + ((b >> i) & 255)*f) << i;
    return c;
}

DWORD Illustration(int n, float x, float y) {
    if (n == 0) {
        float dx = x + .08f, dy = y + .31f;
        float r = std::sqrt(dx*dx + dy*dy);
        DWORD c = Mix(0x060b1c, 0x163247, .55f - r*.55f);
        if (std::abs(r-.39f) < .006f || std::abs(r-.78f) < .006f) c = 0x1a354c;
        if (dx > 0 && dx < .29f && std::abs(dy-.91f*dx) < .013f) c = 0x51e3ff;
        if (dx > -.02f && dx < .29f && std::abs(dy+.78f*dx-.49f) < .013f) c = 0xff63dc;
        if (r < .027f) c = 0xf4fdfa;
        if (dx < -.02f && dx > -.65f && std::abs(dy-.63f+1.08f*(dx+.36f)*(dx+.36f)) < .013f)
            c = Mix(c,0xff63dc, 1.3f + 1.9f*dx);
        float a = std::hypot(dx-.29f,dy-.264f), b = std::hypot(dx+.02f,dy-.506f);
        c = Mix(c,0x51e3ff, .25f-a*2.1f);
        c = Mix(c,0xff63dc, .25f-b*2.1f);
        if (a < .053f || b < .053f) c = a < .053f ? 0x51e3ff : 0xff63dc;
        return a < .025f || b < .025f ? 0xffffff : c;
    }
    if (n == 1) {
        for (float side : {1.f, -1.f}) {
            float px = x-.31f*side, py = y+.06f*side;
            float w = 5.8f*side / (1 + 36*(px*px + py*py));
            x = .31f*side + px*std::cos(w) - py*std::sin(w);
            y = -.06f*side + px*std::sin(w) + py*std::cos(w);
        }
        float u = y + .045f*std::sin(7*x);
        DWORD ink = Mix(0xffb278,0x34d9ff,.5f + x*2);
        return Mix(0x061027,ink,(.91f + .21f*std::cos(105*u))*std::exp(-6*std::abs(u)));
    }
    if (n == 2) {
        DWORD c = Mix(0xd6edff,0xffddf4, .5f + x*.55f);
        const struct { float x, y, radius; DWORD color; } stars[] = {
            {-.13f,.02f,.41f,0x9563e7},{.32f,-.19f,.21f,0xff8ea7},
            {-.58f,-.21f,.12f,0x719dea},{.49f,.16f,.19f,0xfab451},
            {-.46f,.28f,.12f,0xffffff},{.7f,-.11f,.13f,0xffffff}
        };
        for (auto s : stars) {
            float a = std::abs(x-s.x), b = std::abs(y-s.y);
            float d = (a+b+10*a*b/s.radius)/s.radius;
            if (d < 1) return d < .25f ? 0xffffff : s.color;
        }
        return c;
    }
    float d = -.15f + .13f*std::sin(5*x + .46f*std::sin(9*x)) - y;
    DWORD c = Mix(0x05142f,0x4a5683,.5f+y);
    float glow = std::exp(-7*std::abs(d))*std::fmin(1.f,8*d+.8f);
    c = Mix(c,Mix(0x27dcb4,0xa570f2,.5f+.5f*std::sin(6*x)),glow);
    if (std::hypot(x-.32f,y+.23f) < .063f) c = 0xf4fcff;
    if (y > .17f + .059f*std::sin(7*x) + .036f*std::sin(18*x)) c = 0x202d53;
    if (y > .27f + .064f*std::sin(8*x-1) + .028f*std::sin(23*x)) c = 0x101936;
    return c;
}

void DrawPicker(const DRAWITEMSTRUCT& item) {
    const int n = int(item.CtlID) - IDC_PENDULUM;
    HDC dc = item.hDC;
    RECT r = item.rcItem;
    bool active = n == selected;
    FillRect(dc, &r, GetSysColorBrush(active ? COLOR_HIGHLIGHT : COLOR_3DLIGHT));
    const int inset = MulDiv(active ? 2 : 1, GetDpiForWindow(item.hwndItem), 96);
    InflateRect(&r,-inset,-inset);
    FillRect(dc, &r, GetSysColorBrush(COLOR_WINDOW));
    RECT caption = r;
    caption.top = r.bottom - (item.rcItem.bottom * 29 / 100);
    if (!previews[n]) {
        previews[n] = new(std::nothrow) DWORD[tw*th];
        if (previews[n])
            for (int y = 0; y < th; ++y)
                for (int x = 0; x < tw; ++x)
                    previews[n][y*tw+x] = Illustration(n, (x-tw*.5f)/th, y/float(th)-.5f);
    }
    if (previews[n]) {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = tw;
        info.bmiHeader.biHeight = -th;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc,0,0,nullptr);
        StretchDIBits(dc,r.left,r.top,r.right-r.left,caption.top-r.top,
                      0,0,tw,th,previews[n],&info,DIB_RGB_COLORS,SRCCOPY);
    }
    wchar_t label[32];
    GetWindowTextW(item.hwndItem,label,ARRAYSIZE(label));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(active ? COLOR_HIGHLIGHT : COLOR_WINDOWTEXT));
    if (active) {
        int y = (caption.top + caption.bottom) / 2;
        int x = caption.left + (caption.right-caption.left) / 9;
        int u = MulDiv(2,GetDpiForWindow(item.hwndItem),96);
        HPEN check = CreatePen(PS_SOLID,inset,GetSysColor(COLOR_HIGHLIGHT));
        HGDIOBJ old = SelectObject(dc,check);
        MoveToEx(dc,x,y,nullptr);
        LineTo(dc,x+u,y+u);
        LineTo(dc,x+3*u,y-u);
        SelectObject(dc,old);
        DeleteObject(check);
    }
    if (item.itemState & ODS_SELECTED) OffsetRect(&caption, 0, 1);
    DrawTextW(dc,label,-1,&caption,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    if ((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT))
        DrawFocusRect(dc, &caption);
}

void SetHeadingFont() {
    HFONT old = heading;
    LOGFONTW font{};
    GetObjectW(reinterpret_cast<HFONT>(SendMessageW(dialog,WM_GETFONT,0,0)),sizeof(font),&font);
    font.lfWeight = FW_SEMIBOLD;
    font.lfHeight = -MulDiv(13,GetDpiForWindow(dialog),72);
    heading = CreateFontIndirectW(&font);
    if (heading) {
        SendDlgItemMessageW(dialog,IDC_HEADING,WM_SETFONT,WPARAM(heading),TRUE);
        SendDlgItemMessageW(dialog,IDC_PERFORMANCE,WM_SETFONT,WPARAM(heading),TRUE);
        if (old) DeleteObject(old);
    } else heading = old;
}

unsigned MonitorChoice() {
    LRESULT choice = SendDlgItemMessageW(dialog, IDC_MONITOR, CB_GETCURSEL, 0, 0);
    return choice == CB_ERR ? 1u : unsigned(choice);
}

BOOL CALLBACK AddDisplay(HMONITOR monitor, HDC, LPRECT, LPARAM counter) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(monitor,&mi)) return TRUE;
    const bool primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    const RECT& r = mi.rcMonitor;
    wchar_t name[64];
    unsigned id = primary ? 1 : (*reinterpret_cast<unsigned*>(counter))++;
    std::swprintf(name,ARRAYSIZE(name),L"%u   %ls    %ld × %ld",id,primary ? L"主屏幕" : L"副屏幕",
                  r.right-r.left,r.bottom-r.top);
    SendDlgItemMessageW(dialog,IDC_MONITOR,CB_INSERTSTRING,primary ? 1 : WPARAM(-1),LPARAM(name));
    return TRUE;
}

void ListDisplays() {
    HWND list = GetDlgItem(dialog,IDC_MONITOR);
    SendMessageW(list,CB_RESETCONTENT,0,0);
    SendMessageW(list,CB_ADDSTRING,0,LPARAM(L"所有显示器"));
    unsigned next = 2;
    EnumDisplayMonitors(nullptr,nullptr,AddDisplay,LPARAM(&next));
    const int count = int(SendMessageW(list,CB_GETCOUNT,0,0));
    SendMessageW(list,CB_SETCURSEL,count > 1 ? 1 : 0,0);
}

bool clearing;

void Select(int index) {
    selected = index;
    if (index >= 0) {
        clearing = true;
        SetDlgItemTextW(dialog,IDC_PATH,L"");
        clearing = false;
    }
    wchar_t path[1024];
    GetDlgItemTextW(dialog,IDC_PATH,path,ARRAYSIZE(path));
    PathUnquoteSpacesW(path);
    const wchar_t* ext = PathFindExtensionW(path);
    const bool package = !*ext || !lstrcmpiW(ext,L".json");
    const bool scene = index >= 0 || package || !lstrcmpiW(ext,L".hlsl");
    const bool web = !lstrcmpiW(ext,L".html") || !lstrcmpiW(ext,L".htm");
    EnableWindow(GetDlgItem(dialog,IDOK), index >= 0 || *path);
    EnableWindow(GetDlgItem(dialog,IDC_AUDIO), scene && index != 0);
    EnableWindow(GetDlgItem(dialog,IDC_FPS), scene);
    EnableWindow(GetDlgItem(dialog,IDC_FPS_SPIN), scene);
    EnableWindow(GetDlgItem(dialog,IDC_SCALE), scene);
    EnableWindow(GetDlgItem(dialog,IDC_SCALE_SPIN), scene);
    EnableWindow(GetDlgItem(dialog,IDC_INPUT), scene || web);
    EnableWindow(GetDlgItem(dialog,IDC_INPUT_SPIN), scene || web);
    const wchar_t* hint = index >= 0 ? hints[index] : !*path ? L"请选择场景或本地文件" :
        (web || !lstrcmpiW(ext,L".hlsl") || package) ? L"请仅打开来自可信来源的网页和场景" :
        L"图片、视频和动图使用原始内容参数";
    SetDlgItemTextW(dialog,IDC_HINT,hint);
    for (int id = IDC_PENDULUM; id <= IDC_AURORA; ++id)
        InvalidateRect(GetDlgItem(dialog,id),nullptr,FALSE);
}

void SetOptions(const Options& o, bool global) {
    SendDlgItemMessageW(dialog,IDC_FPS_SPIN,UDM_SETPOS32,0,o.fps);
    SendDlgItemMessageW(dialog,IDC_SCALE_SPIN,UDM_SETPOS32,0,o.scale);
    SendDlgItemMessageW(dialog,IDC_INPUT_SPIN,UDM_SETPOS32,0,o.inputHz);
    CheckDlgButton(dialog,IDC_AUDIO,o.audio ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dialog,IDC_GLOBAL,global ? BST_CHECKED : BST_UNCHECKED);
}

void LoadDisplay() {
    Source source;
    Options options;
    bool global = false;
    ReadOptions(MonitorChoice(),source,options,global);
    SetOptions(options,global);
    for (int n = 0; n < int(ARRAYSIZE(presets)); ++n) {
        if (!lstrcmpiW(source.path,presets[n])) {
            Select(n);
            return;
        }
    }
    if (!source.path[0]) Select(0);
    else SetDlgItemTextW(dialog,IDC_PATH,source.path);
}

bool ReadNumber(int spin, unsigned& value, const wchar_t* message) {
    if (!IsWindowEnabled(GetDlgItem(dialog,spin))) return true;
    BOOL bad = FALSE;
    value = unsigned(SendDlgItemMessageW(dialog,spin,UDM_GETPOS32,0,LPARAM(&bad)));
    if (!bad) return true;
    MessageBoxW(dialog,message,L"WispWall",MB_ICONWARNING);
    SetFocus(reinterpret_cast<HWND>(SendDlgItemMessageW(dialog,spin,UDM_GETBUDDY,0,0)));
    return false;
}

void Apply() {
    Options options;
    if (!ReadNumber(IDC_FPS_SPIN,options.fps,L"场景帧率应在 1 至 240 帧/秒之间。") ||
        !ReadNumber(IDC_SCALE_SPIN,options.scale,L"渲染比例应在 25% 至 100% 之间。") ||
        !ReadNumber(IDC_INPUT_SPIN,options.inputHz,L"鼠标采样率应在 1 至 120 Hz 之间。")) return;
    options.audio = IsWindowEnabled(GetDlgItem(dialog,IDC_AUDIO)) &&
                    IsDlgButtonChecked(dialog,IDC_AUDIO) == BST_CHECKED;
    const bool global = IsDlgButtonChecked(dialog,IDC_GLOBAL) == BST_CHECKED;
    wchar_t path[1024];
    GetDlgItemTextW(dialog,IDC_PATH,path,ARRAYSIZE(path));
    PathUnquoteSpacesW(path);
    if (ApplySource(MonitorChoice(),selected >= 0 ? presets[selected] : path,options,global))
        CloseSettings();
}

void Browse() {
    wchar_t path[1024]{};
    OPENFILENAMEW box{};
    box.lStructSize = sizeof(box);
    box.hwndOwner = dialog;
    box.lpstrTitle = L"选择本地壁纸或壁纸包清单";
    box.lpstrFilter =
        L"支持的壁纸文件\0*.jpg;*.jpeg;*.bmp;*.png;*.mp4;*.mov;*.m4v;*.mkv;*.avi;*.wmv;*.webm;"
        L"*.gif;*.webp;*.html;*.htm;*.hlsl;project.json;wispwall.json\0"
        L"所有文件\0*.*\0";
    box.lpstrFile = path;
    box.nMaxFile = ARRAYSIZE(path);
    box.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT | OFN_NODEREFERENCELINKS;
    if (GetOpenFileNameW(&box)) SetDlgItemTextW(dialog,IDC_PATH,path);
}

void Drop(HDROP drop) {
    wchar_t path[1024];
    const UINT n = DragQueryFileW(drop,0,nullptr,0);
    const bool ok = DragQueryFileW(drop,0xffffffff,nullptr,0) == 1 && n && n < ARRAYSIZE(path) &&
                    DragQueryFileW(drop,0,path,ARRAYSIZE(path)) == n;
    DragFinish(drop);
    if (ok) SetDlgItemTextW(dialog,IDC_PATH,path);
    else MessageBoxW(dialog,L"请拖入一个路径长度不超过 1023 个字符的壁纸文件或文件夹。",
                     L"WispWall",MB_ICONWARNING);
}

INT_PTR CALLBACK SettingsProc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    switch (msg) {
    case WM_INITDIALOG:
        dialog = w;
        SendMessageW(w,WM_SETICON,ICON_BIG,LPARAM(AppIcon()));
        SendMessageW(w,WM_SETICON,ICON_SMALL,LPARAM(LoadImageW(GetModuleHandleW(nullptr),
            MAKEINTRESOURCEW(IDI_WISP),IMAGE_ICON,16,16,LR_SHARED)));
        SetHeadingFont();
        SendDlgItemMessageW(w,IDC_PATH,EM_SETLIMITTEXT,1023,0);
        SendDlgItemMessageW(w,IDC_PATH,EM_SETCUEBANNER,TRUE,LPARAM(L"拖入壁纸文件或文件夹，或粘贴本地路径"));
        SendDlgItemMessageW(w,IDC_FPS_SPIN,UDM_SETRANGE32,1,240);
        SendDlgItemMessageW(w,IDC_SCALE_SPIN,UDM_SETRANGE32,25,100);
        SendDlgItemMessageW(w,IDC_INPUT_SPIN,UDM_SETRANGE32,1,120);
        for (int id = IDC_FPS; id <= IDC_INPUT; ++id)
            SendDlgItemMessageW(w,id,EM_SETLIMITTEXT,3,0);
        ListDisplays();
        LoadDisplay();
        return TRUE;
    case WM_DPICHANGED:
        // Let the PMv2 dialog manager resize controls and update its base font first.
        PostMessageW(w,WM_APP+1,0,0);
        break;
    case WM_APP+1:
        SetHeadingFont();
        return TRUE;
    case WM_DISPLAYCHANGE:
        ListDisplays();
        LoadDisplay();
        return TRUE;
    case WM_DRAWITEM:
        if (a >= IDC_PENDULUM && a <= IDC_AURORA) {
            DrawPicker(*reinterpret_cast<const DRAWITEMSTRUCT*>(b));
            return TRUE;
        }
        break;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORDLG:
        SetBkMode(reinterpret_cast<HDC>(a),TRANSPARENT);
        if (GetDlgCtrlID(reinterpret_cast<HWND>(b)) == IDC_HINT)
            SetTextColor(reinterpret_cast<HDC>(a), GetSysColor(COLOR_GRAYTEXT));
        return INT_PTR(GetSysColorBrush(COLOR_WINDOW));
    case WM_DROPFILES:
        Drop(reinterpret_cast<HDROP>(a));
        return TRUE;
    case WM_COMMAND: {
        const int id = LOWORD(a);
        if (id == IDC_MONITOR && HIWORD(a) == CBN_SELCHANGE) LoadDisplay();
        else if (id == IDC_PATH && HIWORD(a) == EN_CHANGE && !clearing) Select(-1);
        else if (HIWORD(a) != BN_CLICKED) return FALSE;
        else if (id >= IDC_PENDULUM && id <= IDC_AURORA) Select(id-IDC_PENDULUM);
        else if (id == IDC_BROWSE) Browse();
        else if (id == IDC_DEFAULTS) SetOptions({},false);
        else if (id == IDOK) Apply();
        else if (id == IDCANCEL) CloseSettings();
        else return FALSE;
        return TRUE;
    }
    case WM_CLOSE:
        CloseSettings();
        return TRUE;
    case WM_NCDESTROY:
        if (heading) DeleteObject(heading);
        heading = nullptr;
        for (auto& pixels : previews) {
            delete[] pixels;
            pixels = nullptr;
        }
        dialog = nullptr;
        SettingsClosed();
        break;
    }
    return FALSE;
}
} // namespace

void ShowSettings(HWND owner) {
    if (!dialog) {
        INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_UPDOWN_CLASS};
        InitCommonControlsEx(&controls);
        if (!CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SETTINGS),
                                owner,SettingsProc,0)) {
            MessageBoxW(owner,L"无法打开壁纸设置。",L"WispWall",MB_ICONERROR);
            SettingsClosed();
            return;
        }
    }
    ShowWindow(dialog, IsIconic(dialog) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(dialog);
}

bool FilterSettings(MSG* message) {
    return dialog && IsDialogMessageW(dialog,message);
}

void CloseSettings() {
    if (dialog) DestroyWindow(dialog);
}

HICON AppIcon() {
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDI_WISP),
                                         IMAGE_ICON,0,0,LR_DEFAULTSIZE | LR_SHARED));
}

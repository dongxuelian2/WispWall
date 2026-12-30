#include "renderer.h"
#include "frame_timer.h"
#include <cwchar>
#include <new>
#include <cmath>

namespace {
// Chinese nomenclature: Chinese Chemical Society, chemsoc.org.cn/library/a2611.html
// English names and abridged standard atomic weights: CIAAW 2024,
// ciaaw.org/abridged-atomic-weights.htm. A missing value is not a mass number.
// Colors are a teaching convention. Groups 3–12 use one transition-region
// color, and Po is grouped with the metalloids as in PubChem's element table.
enum Family : BYTE {
    Alkali, Alkaline, Transition, OtherMetal, Metalloid,
    OtherNonmetal, Halogen, Noble, Lanthanoid, Actinoid
};

struct Element {
    wchar_t symbol[3], han[3], english[14], weight[7];
    BYTE row, col; // Rows 8 and 9 are the two detached series.
    Family family;
};
constexpr Element elements[] = {
    {L"H", L"氢", L"Hydrogen", L"1.0080", 1, 1, OtherNonmetal},
    {L"He", L"氦", L"Helium", L"4.0026", 1, 18, Noble},
    {L"Li", L"锂", L"Lithium", L"6.94", 2, 1, Alkali},
    {L"Be", L"铍", L"Beryllium", L"9.0122", 2, 2, Alkaline},
    {L"B", L"硼", L"Boron", L"10.81", 2, 13, Metalloid},
    {L"C", L"碳", L"Carbon", L"12.011", 2, 14, OtherNonmetal},
    {L"N", L"氮", L"Nitrogen", L"14.007", 2, 15, OtherNonmetal},
    {L"O", L"氧", L"Oxygen", L"15.999", 2, 16, OtherNonmetal},
    {L"F", L"氟", L"Fluorine", L"18.998", 2, 17, Halogen},
    {L"Ne", L"氖", L"Neon", L"20.180", 2, 18, Noble}, // 10
    {L"Na", L"钠", L"Sodium", L"22.990", 3, 1, Alkali},
    {L"Mg", L"镁", L"Magnesium", L"24.305", 3, 2, Alkaline},
    {L"Al", L"铝", L"Aluminium", L"26.982", 3, 13, OtherMetal},
    {L"Si", L"硅", L"Silicon", L"28.085", 3, 14, Metalloid},
    {L"P", L"磷", L"Phosphorus", L"30.974", 3, 15, OtherNonmetal},
    {L"S", L"硫", L"Sulfur", L"32.06", 3, 16, OtherNonmetal},
    {L"Cl", L"氯", L"Chlorine", L"35.45", 3, 17, Halogen},
    {L"Ar", L"氩", L"Argon", L"39.95", 3, 18, Noble},
    {L"K", L"钾", L"Potassium", L"39.098", 4, 1, Alkali},
    {L"Ca", L"钙", L"Calcium", L"40.078", 4, 2, Alkaline}, // 20
    {L"Sc", L"钪", L"Scandium", L"44.956", 4, 3, Transition},
    {L"Ti", L"钛", L"Titanium", L"47.867", 4, 4, Transition},
    {L"V", L"钒", L"Vanadium", L"50.942", 4, 5, Transition},
    {L"Cr", L"铬", L"Chromium", L"51.996", 4, 6, Transition},
    {L"Mn", L"锰", L"Manganese", L"54.938", 4, 7, Transition},
    {L"Fe", L"铁", L"Iron", L"55.845", 4, 8, Transition},
    {L"Co", L"钴", L"Cobalt", L"58.933", 4, 9, Transition},
    {L"Ni", L"镍", L"Nickel", L"58.693", 4, 10, Transition},
    {L"Cu", L"铜", L"Copper", L"63.546", 4, 11, Transition},
    {L"Zn", L"锌", L"Zinc", L"65.38", 4, 12, Transition}, // 30
    {L"Ga", L"镓", L"Gallium", L"69.723", 4, 13, OtherMetal},
    {L"Ge", L"锗", L"Germanium", L"72.630", 4, 14, Metalloid},
    {L"As", L"砷", L"Arsenic", L"74.922", 4, 15, Metalloid},
    {L"Se", L"硒", L"Selenium", L"78.971", 4, 16, OtherNonmetal},
    {L"Br", L"溴", L"Bromine", L"79.904", 4, 17, Halogen},
    {L"Kr", L"氪", L"Krypton", L"83.798", 4, 18, Noble},
    {L"Rb", L"铷", L"Rubidium", L"85.468", 5, 1, Alkali},
    {L"Sr", L"锶", L"Strontium", L"87.62", 5, 2, Alkaline},
    {L"Y", L"钇", L"Yttrium", L"88.906", 5, 3, Transition},
    {L"Zr", L"锆", L"Zirconium", L"91.222", 5, 4, Transition}, // 40
    {L"Nb", L"铌", L"Niobium", L"92.906", 5, 5, Transition},
    {L"Mo", L"钼", L"Molybdenum", L"95.95", 5, 6, Transition},
    {L"Tc", L"锝", L"Technetium", L"", 5, 7, Transition},
    {L"Ru", L"钌", L"Ruthenium", L"101.07", 5, 8, Transition},
    {L"Rh", L"铑", L"Rhodium", L"102.91", 5, 9, Transition},
    {L"Pd", L"钯", L"Palladium", L"106.42", 5, 10, Transition},
    {L"Ag", L"银", L"Silver", L"107.87", 5, 11, Transition},
    {L"Cd", L"镉", L"Cadmium", L"112.41", 5, 12, Transition},
    {L"In", L"铟", L"Indium", L"114.82", 5, 13, OtherMetal},
    {L"Sn", L"锡", L"Tin", L"118.71", 5, 14, OtherMetal}, // 50
    {L"Sb", L"锑", L"Antimony", L"121.76", 5, 15, Metalloid},
    {L"Te", L"碲", L"Tellurium", L"127.60", 5, 16, Metalloid},
    {L"I", L"碘", L"Iodine", L"126.90", 5, 17, Halogen},
    {L"Xe", L"氙", L"Xenon", L"131.29", 5, 18, Noble},
    {L"Cs", L"铯", L"Caesium", L"132.91", 6, 1, Alkali},
    {L"Ba", L"钡", L"Barium", L"137.33", 6, 2, Alkaline},
    {L"La", L"镧", L"Lanthanum", L"138.91", 8, 4, Lanthanoid},
    {L"Ce", L"铈", L"Cerium", L"140.12", 8, 5, Lanthanoid},
    {L"Pr", L"镨", L"Praseodymium", L"140.91", 8, 6, Lanthanoid},
    {L"Nd", L"钕", L"Neodymium", L"144.24", 8, 7, Lanthanoid}, // 60
    {L"Pm", L"钷", L"Promethium", L"", 8, 8, Lanthanoid},
    {L"Sm", L"钐", L"Samarium", L"150.36", 8, 9, Lanthanoid},
    {L"Eu", L"铕", L"Europium", L"151.96", 8, 10, Lanthanoid},
    {L"Gd", L"钆", L"Gadolinium", L"157.25", 8, 11, Lanthanoid},
    {L"Tb", L"铽", L"Terbium", L"158.93", 8, 12, Lanthanoid},
    {L"Dy", L"镝", L"Dysprosium", L"162.50", 8, 13, Lanthanoid},
    {L"Ho", L"钬", L"Holmium", L"164.93", 8, 14, Lanthanoid},
    {L"Er", L"铒", L"Erbium", L"167.26", 8, 15, Lanthanoid},
    {L"Tm", L"铥", L"Thulium", L"168.93", 8, 16, Lanthanoid},
    {L"Yb", L"镱", L"Ytterbium", L"173.05", 8, 17, Lanthanoid}, // 70
    {L"Lu", L"镥", L"Lutetium", L"174.97", 8, 18, Lanthanoid},
    {L"Hf", L"铪", L"Hafnium", L"178.49", 6, 4, Transition},
    {L"Ta", L"钽", L"Tantalum", L"180.95", 6, 5, Transition},
    {L"W", L"钨", L"Tungsten", L"183.84", 6, 6, Transition},
    {L"Re", L"铼", L"Rhenium", L"186.21", 6, 7, Transition},
    {L"Os", L"锇", L"Osmium", L"190.23", 6, 8, Transition},
    {L"Ir", L"铱", L"Iridium", L"192.22", 6, 9, Transition},
    {L"Pt", L"铂", L"Platinum", L"195.08", 6, 10, Transition},
    {L"Au", L"金", L"Gold", L"196.97", 6, 11, Transition},
    {L"Hg", L"汞", L"Mercury", L"200.59", 6, 12, Transition}, // 80
    {L"Tl", L"铊", L"Thallium", L"204.38", 6, 13, OtherMetal},
    {L"Pb", L"铅", L"Lead", L"207.2", 6, 14, OtherMetal},
    {L"Bi", L"铋", L"Bismuth", L"208.98", 6, 15, OtherMetal},
    {L"Po", L"钋", L"Polonium", L"", 6, 16, Metalloid},
    {L"At", L"砹", L"Astatine", L"", 6, 17, Halogen},
    {L"Rn", L"氡", L"Radon", L"", 6, 18, Noble},
    {L"Fr", L"钫", L"Francium", L"", 7, 1, Alkali},
    {L"Ra", L"镭", L"Radium", L"", 7, 2, Alkaline},
    {L"Ac", L"锕", L"Actinium", L"", 9, 4, Actinoid},
    {L"Th", L"钍", L"Thorium", L"232.04", 9, 5, Actinoid}, // 90
    {L"Pa", L"镤", L"Protactinium", L"231.04", 9, 6, Actinoid},
    {L"U", L"铀", L"Uranium", L"238.03", 9, 7, Actinoid},
    {L"Np", L"镎", L"Neptunium", L"", 9, 8, Actinoid},
    {L"Pu", L"钚", L"Plutonium", L"", 9, 9, Actinoid},
    {L"Am", L"镅", L"Americium", L"", 9, 10, Actinoid},
    {L"Cm", L"锔", L"Curium", L"", 9, 11, Actinoid},
    {L"Bk", L"锫", L"Berkelium", L"", 9, 12, Actinoid},
    {L"Cf", L"锎", L"Californium", L"", 9, 13, Actinoid},
    {L"Es", L"锿", L"Einsteinium", L"", 9, 14, Actinoid},
    {L"Fm", L"镄", L"Fermium", L"", 9, 15, Actinoid}, // 100
    {L"Md", L"钔", L"Mendelevium", L"", 9, 16, Actinoid},
    {L"No", L"锘", L"Nobelium", L"", 9, 17, Actinoid},
    {L"Lr", L"铹", L"Lawrencium", L"", 9, 18, Actinoid},
    {L"Rf", L"𬬻", L"Rutherfordium", L"", 7, 4, Transition},
    {L"Db", L"𬭊", L"Dubnium", L"", 7, 5, Transition},
    {L"Sg", L"𬭳", L"Seaborgium", L"", 7, 6, Transition},
    {L"Bh", L"𬭛", L"Bohrium", L"", 7, 7, Transition},
    {L"Hs", L"𬭶", L"Hassium", L"", 7, 8, Transition},
    {L"Mt", L"鿏", L"Meitnerium", L"", 7, 9, Transition},
    {L"Ds", L"𫟼", L"Darmstadtium", L"", 7, 10, Transition}, // 110
    {L"Rg", L"𬬭", L"Roentgenium", L"", 7, 11, Transition},
    {L"Cn", L"鿔", L"Copernicium", L"", 7, 12, Transition},
    {L"Nh", L"鿭", L"Nihonium", L"", 7, 13, OtherMetal},
    {L"Fl", L"𫓧", L"Flerovium", L"", 7, 14, OtherMetal},
    {L"Mc", L"镆", L"Moscovium", L"", 7, 15, OtherMetal},
    {L"Lv", L"𫟷", L"Livermorium", L"", 7, 16, OtherMetal},
    {L"Ts", L"鿬", L"Tennessine", L"", 7, 17, Halogen},
    {L"Og", L"鿫", L"Oganesson", L"", 7, 18, Noble},
};

// Reverse lookup for hit testing. An empty slot is never an element.
constexpr struct Grid {
    BYTE at[9][18]{};
    bool valid = true;
    constexpr Grid() {
        BYTE z = 0;
        for (auto& e : elements) {
            auto& slot = at[e.row-1][e.col-1];
            if (slot) valid = false;
            slot = ++z;
        }
    }
} grid;
static_assert(ARRAYSIZE(elements)==118 && grid.valid);

constexpr struct { const wchar_t* name; COLORREF ink; } palette[] = {
    {L"碱金属", RGB(255,197,81)},      {L"碱土金属", RGB(218,240,79)},
    {L"过渡区金属", RGB(255,117,92)},  {L"其他金属", RGB(74,220,255)},
    {L"类金属", RGB(67,246,196)},      {L"其他非金属", RGB(113,239,112)},
    {L"卤族", RGB(161,250,226)},       {L"稀有气体", RGB(109,153,255)},
    {L"镧系", RGB(255,104,174)},       {L"锕系", RGB(195,131,255)}
};
constexpr int families = ARRAYSIZE(palette);
constexpr int legend[] = {Alkali,Alkaline,Lanthanoid,Actinoid,Transition,
                          OtherMetal,Metalloid,OtherNonmetal,Halogen,Noble};
constexpr COLORREF bg = RGB(11,14,20), white = RGB(230,243,255);

COLORREF Mix(COLORREF ink, int amount) {
    return RGB(11+(GetRValue(ink)-11)*amount/100,14+(GetGValue(ink)-14)*amount/100,
               20+(GetBValue(ink)-20)*amount/100);
}

// GDI's GetGlyphIndicesW treats a surrogate pair as two code units. Inspect
// the format-12 cmap for the nine supplementary-plane names instead.
bool SupplementaryGlyph(HDC dc, const wchar_t* s) {
    DWORD cp = 0x10000 + ((s[0]-0xd800)<<10) + s[1]-0xdc00;
    constexpr DWORD cmap = 0x70616d63;
    auto u16 = [dc](DWORD at) {
        BYTE bytes[2];
        if (GetFontData(dc,cmap,at,bytes,2) != 2) return 0u;
        return unsigned(bytes[0])*256 + bytes[1];
    };
    auto u32 = [&](DWORD at) { return (u16(at)<<16) | u16(at+2); };
    unsigned count = u16(2);
    for (unsigned i=0; i<count; ++i) {
        DWORD offset = u32(8+i*8);
        if (u16(offset) != 12) continue;
        unsigned lo=0, hi=u32(offset+12);
        while (lo<hi) {
            unsigned mid = lo+(hi-lo)/2;
            DWORD record = offset+16+12*mid;
            if (cp < u32(record)) hi = mid;
            else if (cp > u32(record+4)) lo = mid+1;
            else return true;
        }
    }
    return false;
}

// One byte of intensity per pixel, shaded with the element family's palette
// during the blit. Filtering the table never requires re-rasterizing its text.
struct Tint {
    BITMAPINFOHEADER header{};
    RGBQUAD table[256]{};
    void Set(COLORREF ink, int strength) {
        for (int i=0; i<256; ++i) {
            auto c = Mix(ink, i*strength/255);
            table[i] = {GetBValue(c),GetGValue(c),GetRValue(c),0};
        }
    }
    void Draw(HDC dc, RECT r, BYTE* data, int side) {
        header.biSize = sizeof(header);
        header.biPlanes = 1;
        header.biBitCount = 8;
        header.biWidth = side;
        header.biHeight = -side;
        StretchDIBits(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,0,0,side,side,
                      data,reinterpret_cast<BITMAPINFO*>(this),DIB_RGB_COLORS,SRCCOPY);
    }
};

// Work only on a single square. Two separable box filters give bright lettering
// and soft halos without allocating or processing a screen-sized blur texture.
struct Glow {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP image = nullptr;
    DWORD* pixels = nullptr;
    BYTE* scratch = nullptr;
    int n;
    explicit Glow(int side) : n(side) {
        BITMAPINFO b{};
        b.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        b.bmiHeader.biWidth = n;
        b.bmiHeader.biHeight = -n;
        b.bmiHeader.biPlanes = 1;
        b.bmiHeader.biBitCount = 32;
        if (!dc) return;
        image = CreateDIBSection(dc,&b,DIB_RGB_COLORS,reinterpret_cast<void**>(&pixels),nullptr,0);
        if (!image || !SelectObject(dc,image)) return;
        SetBkMode(dc,TRANSPARENT);
        scratch = new(std::nothrow) BYTE[n*n];
    }
    ~Glow() {
        if (dc) DeleteDC(dc);
        if (image) DeleteObject(image);
        delete[] scratch;
    }
    void Blur(const BYTE* source, BYTE* dest, int radius) const {
        int div = 2*radius+1;
        for (int y=0; y<n; ++y) {
            int sum = 0;
            const BYTE* row = source+y*n;
            for (int x=-radius; x<n; ++x) {
                if (x+radius<n) sum += row[x+radius];
                if (x>radius) sum -= row[x-radius-1];
                if (x>=0) dest[x*n+y] = BYTE(sum/div); // transpose for next pass
            }
        }
    }
    void Bake(BYTE* out) const {
        GdiFlush();
        for (int i=0; i<n*n; ++i) out[i] = BYTE(pixels[i]);
        int radius = (n+16)/32;
        for (int pass=0; pass<2; ++pass) {
            Blur(out,scratch,radius);
            Blur(scratch,out,radius);
        }
        for (int i=0; i<n*n; ++i) {
            int value = BYTE(pixels[i]) + out[i]*3/5;
            out[i] = BYTE(value<255 ? value : 255);
        }
    }
};

struct Layout {
    RECT work{};
    int ox = 0, oy = 0, step = 0;
    int Px(float v) const { return int(v*step+(v>=0 ? .5f : -.5f)); }
    RECT Box(float x, float y, float w, float h) const {
        return {ox+Px(x),oy+Px(y),ox+Px(x+w),oy+Px(y+h)};
    }
    void Reset(HWND window) {
        if (!GetClientRect(window,&work) || IsRectEmpty(&work)) return;
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&mi) &&
            work.right == mi.rcMonitor.right-mi.rcMonitor.left &&
            work.bottom == mi.rcMonitor.bottom-mi.rcMonitor.top) {
            work = mi.rcWork;
            OffsetRect(&work,-mi.rcMonitor.left,-mi.rcMonitor.top);
        } else work.bottom -= work.bottom/20;
        int w = work.right-work.left, h = work.bottom-work.top;
        step = int(std::fmin(w/19.5f,h/10.15f));
        ox = work.left+(w-Px(18))/2+Px(.38f);
        oy = work.top+(h-Px(9.55f))/2;
    }
    RECT Tile(int col, int row) const {
        return Box(col-1.f,row-1.f+(row>7 ? .55f : 0.f),1,1);
    }
    RECT Tile(int z) const { return Tile(elements[z-1].col,elements[z-1].row); }
    RECT FamilyLabel(int index) const { return Box(1.25f+1.55f*index,.21f,1.55f,.58f); }
    RECT Panel() const { return Box(2.05f,1,9.90f,1.99f); }
    // Positive = atomic number, negative = family index encoded as -1 .. -10.
    int Hit(POINT p) const {
        if (step<=0) return 0;
        for (int i=0; i<families; ++i) {
            RECT r = FamilyLabel(i);
            if (PtInRect(&r,p)) return -1-legend[i];
        }
        float x = float(p.x-ox)/step, y = float(p.y-oy)/step;
        if (y>=7) y -= .55f;
        if (x<0 || x>=18 || y<0 || y>=9) return 0;
        int z = grid.at[int(y)][int(x)];
        if (!z) return 0;
        RECT r = Tile(z);
        InflateRect(&r,-Px(.035f),-Px(.035f));
        return PtInRect(&r,p) ? z : 0;
    }
};

// Each card has its own clock. Redirecting a transition samples its current
// pose, not its previous destination, so reversing halfway never jumps.
struct Pose {
    float lift = 0, zoom = 0;
};
struct Card {
    int z = 0;
    BYTE *hover = nullptr, *model = nullptr;
    Pose from{}, to{};
    double start = 0, orbit = 0, duration = 0;
    static float Ease(double t) {
        if (t>=1) return 1;
        if (t<=0) return 0;
        return float(t*t*(3-2*t));
    }
    Pose At(double now) const {
        if (!duration) return to;
        float a = Ease((now-start)/duration);
        return {from.lift+(to.lift-from.lift)*a,from.zoom+(to.zoom-from.zoom)*a};
    }
    void Aim(Pose target, double now, bool animate) {
        from = At(now);
        to = target;
        start = now;
        bool large = to.zoom!=from.zoom;
        if (to.zoom && !from.zoom) orbit = now;
        if (!to.zoom && !from.zoom) orbit = 0;
        double distance = std::fmax(std::fabs(to.zoom-from.zoom),std::fabs(to.lift-from.lift));
        duration = animate ? (large ? (to.zoom ? 370 : 295) : (to.lift ? 176 : 145))*std::sqrt(distance) : 0;
    }
    void Clear() {
        delete[] hover;
        delete[] model;
        *this = {};
    }
};
constexpr UINT_PTR animationTimer = 1; // FrameTimer posts WM_TIMER with this ID.
bool MotionEnabled() {
    BOOL enabled = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
    return enabled!=FALSE;
}

class Elements final : public Renderer, private Layout {
    enum Typeface { Number, Han, RareHan, Symbol, Weight, Label, Title, Latin, Big,
                    Name, RareName, Value, FontCount };
    HFONT font[FontCount]{};
    HWND window = nullptr;
    BYTE *tiles = nullptr;
    HDC dragDC = nullptr;
    HBITMAP dragImage = nullptr;
    Tint full[families], shades[families];
    int size = 0, hoverSize = 0, zoomSize = 0, iconSize = 0;
    bool playing = false, pressed = false, dragging = false, animating = false;
    bool pinned = false;
    int selection = 0, filter = -1, preview = -1, down = 0;
    POINT origin{}, anchor{};
    Statistics stats;
    ULONGLONG started = 0;
    FrameTimer timer;
    double interval = 1./60;
    Card cards[3]{}; // current card plus up to two receding neighbors
    int light[families]{}, source[families]{}, target[families]{};
    bool fading = false;
    double fadeStart = 0;

    static double Counter() {
        LARGE_INTEGER count{}, frequency{};
        QueryPerformanceCounter(&count);
        QueryPerformanceFrequency(&frequency);
        return 1000.*count.QuadPart/frequency.QuadPart;
    }
    double (*const Now)();
    bool (*const allowMotion)();
    void ClearFonts() {
        for (auto& f : font) {
            if (f) DeleteObject(f);
            f = nullptr;
        }
    }
    void Fonts(int side, float zoom = 0) {
        auto make = [&](int index, int height, const wchar_t* face, int weight = FW_NORMAL) {
            if (font[index]) DeleteObject(font[index]);
            font[index] = CreateFontW(-height,0,0,0,weight,FALSE,FALSE,FALSE,
                DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,
                DEFAULT_PITCH,face);
        };
        float scale = side*(1.f-.295f*zoom);
        make(Number,int(scale*.157f+.5f),L"Segoe UI",FW_SEMIBOLD);
        make(Han,int(scale*.184f+.5f),L"Microsoft YaHei UI");
        make(RareHan,int(scale*.192f+.5f),L"SimSun-ExtB");
        make(Symbol,int(scale*.38f+.5f),L"Segoe UI",FW_SEMIBOLD);
        make(Weight,int(scale*.148f+.5f),L"Segoe UI",FW_SEMIBOLD);
        if (font[Label]) return;
        make(Label,Px(.19f),L"Microsoft YaHei UI",FW_SEMIBOLD);
        make(Title,Px(.42f),L"Microsoft YaHei UI",FW_BOLD);
        make(Latin,Px(.167f),L"Segoe UI",FW_SEMIBOLD);
        make(Big,Px(.72f),L"Segoe UI",FW_SEMIBOLD);
        make(Name,Px(.40f),L"Microsoft YaHei UI",FW_SEMIBOLD);
        make(RareName,Px(.44f),L"SimSun-ExtB");
        make(Value,Px(.256f),L"Segoe UI",FW_SEMIBOLD);
    }
    void Text(HDC dc, int face, COLORREF ink, RECT rect, const wchar_t* text,
              UINT align = DT_CENTER) const {
        SelectObject(dc,font[face]);
        SetTextColor(dc,ink);
        DrawTextW(dc,text,-1,&rect,align|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
    }
    void Chinese(HDC dc, int z, bool large, COLORREF ink, RECT rect) const {
        const auto name = elements[z-1].han;
        int face = large ? Name : Han;
        if (z >= 104) {
            // Keep full UTF-16 names. On older installations without the
            // required glyphs use recognizable components, never tofu.
            constexpr const wchar_t* parts[] = {L"钅卢",L"钅杜",L"钅喜",L"钅波",L"钅黑",L"钅麦",
                L"钅达",L"钅仑",L"钅哥",L"钅尔",L"钅夫",L"镆",L"钅立",L"石田",L"气奥"};
            SelectObject(dc,font[face]);
            WORD glyph = 0;
            bool supported = name[1] ? SupplementaryGlyph(dc,name) :
                GetGlyphIndicesW(dc,name,1,&glyph,GGI_MARK_NONEXISTING_GLYPHS)!=GDI_ERROR &&
                glyph && glyph!=0xffff;
            if (!supported && name[1]) {
                face = large ? RareName : RareHan;
                SelectObject(dc,font[face]);
                supported = SupplementaryGlyph(dc,name);
            }
            if (!supported) {
                Text(dc,large ? Label : Han,ink,rect,parts[z-104],DT_RIGHT);
                return;
            }
        }
        Text(dc,face,ink,rect,name,DT_RIGHT);
    }
    static COLORREF Gray(int i) { return RGB(i,i,i); }
    static void Fill(HDC dc, RECT r, COLORREF color) {
        SetDCBrushColor(dc,color);
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    // A stylized orbital emblem, not a representation of electron populations.
    static POINT Orbit(RECT r, int ring, float angle) {
        float u = std::cos(angle), v = std::sin(angle) * .68f;
        float a = 1.04719755f * ring + .25f;
        float radius = (r.right-r.left)*.396f;
        return {(r.left+r.right)/2 + LONG(radius*(u*std::cos(a)-v*std::sin(a))),
                (r.top+r.bottom)/2 + LONG(radius*(v*std::cos(a)+u*std::sin(a)))};
    }
    static void Orbits(Glow& g, RECT r, float strength=1) {
        // Evaluate the distance to each ellipse once at native resolution.
        // This keeps even a 1px orbit smooth, including in the enlarged tile.
        GdiFlush();
        float radius = (r.right-r.left)*.396f;
        if (radius<=0) return;
        float width = .65f+radius*.004f;
        for (int i=0; i<3; ++i) {
            float a = 1.04719755f*i+.25f, c = std::cos(a), s = std::sin(a);
            for (int y=r.top; y<r.bottom; ++y) {
                for (int x=r.left; x<r.right; ++x) {
                    float dx=x+.5f-g.n/2, dy=y+.5f-g.n/2;
                    float u=dx*c+dy*s, v=(dy*c-dx*s)/.68f;
                    float d=std::fabs(u*u+v*v-radius*radius)/(2*radius);
                    if (d>width+1) continue;
                    DWORD& pixel=g.pixels[y*g.n+x];
                    DWORD shade=Gray(int(std::fmin(1.f,width+1-d)*144.f*strength));
                    if (pixel<shade) pixel=shade;
                }
            }
        }
    }
    static void Particles(HDC dc, RECT r, COLORREF color, float angle, float strength=1) {
        for (int i=0; i<3; ++i) {
            POINT p = Orbit(r,i,angle+(i==1 ? 3.14159265f : 0));
            for (int k=5; k>0; --k) {
                int radius = (r.right-r.left)*(k+2)/180+1;
                auto c = k==1 ? white : Mix(color,160/k);
                if (strength<1) c=Mix(c,int(strength*100));
                SetDCBrushColor(dc,c);
                SetDCPenColor(dc,c);
                Ellipse(dc,p.x-radius,p.y-radius,p.x+radius+1,p.y+radius+1);
            }
        }
    }

    static RECT Model(RECT r) {
        int pad = (r.right-r.left)*13/100;
        InflateRect(&r,-pad,-pad);
        return r;
    }
    void Bake(Glow& g, BYTE* dst, int z, int n, float zoom) const {
        const auto& e = elements[z-1];
        auto area = [n](float x, float y, float w, float h) {
            return RECT{LONG(n*x+.5f),LONG(n*y+.5f),LONG(n*(x+w)+.5f),LONG(n*(y+h)+.5f)};
        };
        RECT all{0,0,g.n,g.n};
        Fill(g.dc,all,0);
        int edge = int(n*.042f+.5f);
        RECT r{edge,edge,n-edge,n-edge};
        Fill(g.dc,r,Gray(5));
        SetDCBrushColor(g.dc,Gray(205));
        int thickness = int((.017f*n+.58f)*(1-zoom)+(n/180.f+1)*zoom);
        do {
            FrameRect(g.dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            InflateRect(&r,-1,-1);
        } while (--thickness>0);
        wchar_t number[8];
        std::swprintf(number,ARRAYSIZE(number),L"%d",z);
        if (zoom) Orbits(g,Model(all),zoom);
        Text(g.dc,Number,Gray(213),area(.092f,.068f,.41f,.207f),number,DT_LEFT);
        Chinese(g.dc,z,false,Gray(226),area(.498f,.068f,.41f,.207f));
        Text(g.dc,Symbol,Gray(220),area(.055f,.202f+zoom*.012f,.89f,.55f),e.symbol);
        Text(g.dc,Weight,Gray(214),area(.07f,.713f+zoom*.04f,.86f,.208f),*e.weight ? e.weight : L"—");
        g.Bake(dst);
    }

    BYTE* Icon() const { return tiles+size_t(size)*size*ARRAYSIZE(elements); }
    void MakeTiles() {
        delete[] tiles;
        size = (step+3)&~3; // 8-bit DIB pitch must be a multiple of four.
        iconSize = (Px(1.76f)+3)&~3;
        hoverSize = (Px(1.46f)+3)&~3;
        zoomSize = (Px(3.85f)+3)&~3;
        tiles = new(std::nothrow) BYTE[size_t(size)*size*ARRAYSIZE(elements)+iconSize*iconSize];
        Glow g(size);
        Glow icon(iconSize);
        if (!tiles || !g.scratch || !icon.scratch) {
            delete[] tiles;
            tiles = nullptr;
            return;
        }
        RECT all{0,0,iconSize,iconSize};
        Fill(icon.dc,all,0);
        Orbits(icon,all);
        icon.Bake(Icon());
        Fonts(step);
        for (int i=0; i<118; ++i) Bake(g,tiles+i*size*size,i+1,step,false);
    }
    BYTE* MakeMask(int z, int side, float zoom) {
        Glow g((side+3)&~3);
        if (!g.scratch) return nullptr;
        auto data = new(std::nothrow) BYTE[g.n*g.n];
        if (!data) return nullptr;
        Fonts(side,zoom);
        Bake(g,data,z,side,zoom);
        return data;
    }
    void Legend(HDC dc) const {
        int active = preview>=0 ? preview : filter;
        for (int i=0; i<families; ++i) {
            RECT r = FamilyLabel(i);
            if (!RectVisible(dc,&r)) continue;
            int f = legend[i];
            auto color = palette[f].ink;
            bool on = f==active;
            if (on && !pinned) {
                Fill(dc,r,Mix(color,12));
                RECT line{r.left,r.bottom-2,r.right,r.bottom};
                Fill(dc,line,color);
            }
            Text(dc,Label,Mix(color,light[f]),r,palette[f].name);
        }
    }
    void Sides(HDC dc) const {
        for (int i=0; i<2; ++i) {
            int f = Lanthanoid+i;
            auto color = palette[f].ink;
            int level = light[f];
            RECT tag = Tile(3,6+i);
            int gap = Px(.043f);
            InflateRect(&tag,-gap,-gap);
            SetDCBrushColor(dc,Mix(color,level*44/100));
            FrameRect(dc,&tag,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            Text(dc,Label,Mix(color,level*85/100),Box(2,5.19f+i,1,.32f),i ? L"锕系" : L"镧系");
            Text(dc,Latin,Mix(color,level*85/100),Box(2,5.49f+i,1,.32f),i ? L"89–103" : L"57–71");
            SetDCPenColor(dc,Mix(color,level*45/100));
            MoveToEx(dc,ox+Px(2.58f-.16f*i),oy+Px(7),nullptr);
            LineTo(dc,ox+Px(2.58f-.16f*i),oy+Px(8.05f+i));
            LineTo(dc,ox+Px(2.96f),oy+Px(8.05f+i));
        }
    }

    void Header(HDC dc) {
        RECT panel = Panel();
        if (!RectVisible(dc,&panel)) return;
        int active = preview>=0 ? preview : filter;
        if (!selection) {
            int family = active>=0 ? active : Noble;
            auto color = palette[family].ink;
            RECT atom = Box(4.39f,1.12f,1.76f,1.76f);
            atom.right = atom.left+iconSize;
            atom.bottom = atom.top+iconSize;
            full[family].Draw(dc,atom,Icon(),iconSize);
            Particles(dc,atom,color,1.35f);
            Text(dc,Title,white,Box(6.37f,1.53f,4.5f,.58f),
                 active>=0 ? palette[active].name : L"元素周期表",DT_LEFT);
            Text(dc,Latin,color,Box(6.4f,2.13f,4.5f,.32f),L"P E R I O D I C   T A B L E",DT_LEFT);
            return;
        }
        const auto& e = elements[selection-1];
        auto color = palette[e.family].ink;
        Text(dc,Big,color,Box(2.45f,1.32f,1.95f,1.21f),e.symbol);
        Chinese(dc,selection,true,white,Box(4.29f,1.4f,.55f,.63f));
        Text(dc,Label,color,Box(5.02f,1.56f,1.56f,.39f),palette[e.family].name,DT_LEFT);
        Text(dc,Value,white,Box(4.44f,2.04f,2.23f,.36f),e.english,DT_LEFT);
        wchar_t number[8], period[8], group[8];
        std::swprintf(number,ARRAYSIZE(number),L"%d",selection);
        std::swprintf(period,ARRAYSIZE(period),L"%d",e.row>7 ? e.row-2 : e.row);
        std::swprintf(group,ARRAYSIZE(group),L"%d",e.col);
        auto field = [&](float x, float w, const wchar_t* caption, const wchar_t* value) {
            Text(dc,Label,Mix(color,86),Box(x,1.52f,w,.32f),caption);
            Text(dc,Value,white,Box(x,1.93f,w,.44f),value);
        };
        field(6.87f,1.15f,L"原子序数",number);
        field(8.13f,1.46f,L"标准原子量",*e.weight ? e.weight : L"—");
        field(9.79f,.87f,L"周期",period);
        field(10.75f,.79f,L"族",e.row>7 ? L"—" : group);
    }
    RECT Bounds(int z, Pose pose) const {
        RECT r = Tile(z);
        // Interpolate both endpoints, including the correction that keeps
        // upper-row popups clear of the bilingual information panel.
        auto position = [&](int side, bool large) {
            int x = (r.left+r.right-side)/2, y = (r.top+r.bottom-side)/2;
            if (x+side>work.right) x=work.right-side;
            if (x<work.left) x=work.left;
            if (y+side>work.bottom) y=work.bottom-side;
            if (y<work.top) y=work.top;
            if (large && y<oy+Px(3)) y=oy+Px(3);
            return POINT{x,y};
        };
        POINT h=position(hoverSize,false), p=position(zoomSize,true);
        auto blend=[&](int originValue, int small, int large) {
            float v = originValue+(small-originValue)*pose.lift;
            return int(v+(large-v)*pose.zoom+.5f);
        };
        int x=blend(r.left,h.x,p.x), y=blend(r.top,h.y,p.y);
        int side=blend(step,hoverSize,zoomSize);
        return {x,y,x+side,y+side};
    }
    void DrawCard(HDC dc, Card& card, double now) {
        Pose pose=card.At(now);
        if (!pose.lift || !card.hover) return;
        RECT r=Bounds(card.z,pose);
        if (!RectVisible(dc,&r)) return;
        int f=elements[card.z-1].family;
        auto& ink=full[f];
        SetStretchBltMode(dc,HALFTONE);
        SetBrushOrgEx(dc,0,0,nullptr);
        if (!card.model || !pose.zoom) {
            ink.Draw(dc,r,card.hover,hoverSize);
            return;
        }
        // Rasterize a single set of glyphs while making room for the orbits.
        // Cross-fading two distinct font sizes would show double lettering.
        float phase=Card::Ease(pose.zoom*4);
        int n=r.right-r.left;
        BYTE* intermediate=phase<1 ? MakeMask(card.z,n,phase) : nullptr;
        if (intermediate) {
            ink.Draw(dc,r,intermediate,n);
            delete[] intermediate;
        } else ink.Draw(dc,r,card.model,zoomSize);
        float t=card.orbit ? float(std::fmin((now-card.orbit)/2400.,1.)) : 1;
        Particles(dc,Model(r),palette[f].ink,6.2831853f*t*(2-t),phase);
    }
    void Draw(HDC dc, RGBQUAD* pixels=nullptr) {
        SelectObject(dc,GetStockObject(DC_BRUSH));
        SelectObject(dc,GetStockObject(DC_PEN));
        SetBkMode(dc,TRANSPARENT);
        RECT clip{};
        GetClipBox(dc,&clip);
        // Map the existing byte masks directly into the dirty rectangle.
        // This avoids 118 separate driver conversions during a color fade.
        int stride=clip.right-clip.left;
        if (!pixels || !tiles) Fill(dc,clip,bg);
        else for (int i=0; i<stride*(clip.bottom-clip.top); ++i)
            pixels[i]={GetBValue(bg),GetGValue(bg),GetRValue(bg),0};
        if (!tiles) return;
        for (int i=0; i<118; ++i) {
            RECT r=Tile(i+1), visible{};
            if (!IntersectRect(&visible,&r,&clip)) continue;
            int f = elements[i].family;
            BYTE* mask=tiles+i*size*size;
            if (!pixels) {
                shades[f].Draw(dc,r,mask,step);
                continue;
            }
            const RGBQUAD* table=shades[f].table;
            int w=visible.right-visible.left;
            for (int y=visible.top; y<visible.bottom; ++y) {
                auto row=mask+(y-r.top)*size+(visible.left-r.left);
                auto dest=pixels+(y-clip.top)*stride+(visible.left-clip.left);
                for (int x=0; x<w; ++x) dest[x]=table[row[x]];
            }
        }
        Legend(dc);
        RECT tags=Box(2,5,1,4.55f);
        if (RectVisible(dc,&tags)) Sides(dc);
        Header(dc);
        double now=Now();
        for (auto& card : cards) if (card.z && card.z!=selection) DrawCard(dc,card,now);
        for (auto& card : cards) if (card.z && card.z==selection) DrawCard(dc,card,now);
    }

    void Stop() {
        if (animating) timer.Stop();
        animating=false;
    }
    void Schedule() {
        animating=true;
        if (FAILED(timer.Arm(window,interval))) {
            Settle();
            InvalidateRect(window,nullptr,FALSE);
        }
    }
    void ApplyLight(float progress) {
        for (int i=0; i<families; ++i) {
            int v=int(source[i]+(target[i]-source[i])*progress+.5f);
            if (v==light[i]) continue;
            shades[i].Set(palette[i].ink,v);
            light[i]=v;
        }
        if (progress>=1) fading=false;
    }
    void Settle() {
        Stop();
        if (fading) ApplyLight(1);
        for (auto& c : cards) {
            if (c.z && c.z==selection) c.duration=c.orbit=0;
            else c.Clear();
        }
    }
    void InvalidateCard(const Card& c) {
        RECT start=Bounds(c.z,c.from), end=Bounds(c.z,c.to);
        RECT r{};
        UnionRect(&r,&start,&end);
        InflateRect(&r,1,1);
        InvalidateRect(window,&r,FALSE);
    }
    Card& Activate(int z) {
        for (auto& c : cards) if (c.z==z) return c;
        Card* use=&cards[0];
        for (auto& c : cards) {
            if (!c.z) { use=&c; break; }
            if (c.start<use->start) use=&c;
        }
        if (use->z) {
            InvalidateCard(*use);
            use->Clear();
        }
        use->z=z;
        use->hover=MakeMask(z,hoverSize,false);
        return *use;
    }
    void EndDrag() {
        if (dragDC) DeleteDC(dragDC);
        if (dragImage) DeleteObject(dragImage);
        dragDC = nullptr;
        dragImage = nullptr;
        dragging = pressed = false;
    }
    // Moving the whole table is the only continuous full-screen update.
    // Keep one movable surface just for the duration of the gesture.
    bool MoveTable(HDC dc, RECT clip) {
        int w = Px(18), h = Px(9.55f);
        if (!dragDC) {
            dragDC = CreateCompatibleDC(dc);
            if (!dragDC) return false;
            dragImage = CreateCompatibleBitmap(dc,w,h);
            if (!dragImage || !SelectObject(dragDC,dragImage)) {
                EndDrag();
                return false;
            }
            SetViewportOrgEx(dragDC,-ox,-oy,nullptr);
            Draw(dragDC);
            SetViewportOrgEx(dragDC,0,0,nullptr);
        }
        int state = SaveDC(dc);
        BitBlt(dc,ox,oy,w,h,dragDC,0,0,SRCCOPY);
        ExcludeClipRect(dc,ox,oy,ox+w,oy+h);
        Fill(dc,clip,bg);
        RestoreDC(dc,state);
        return true;
    }
    void Change(int hit, bool click) {
        int next = hit>0 ? hit : 0;
        int label = hit<0 ? -1-hit : -1;
        bool lock = click && next!=0;
        if (!click && selection==next && label==preview && !pinned && !dragging) return;
        bool redraw = pinned || lock || preview!=label || click || dragging;
        bool animate = !dragging && allowMotion();
        if (!animate && animating) redraw=true;
        Card* incoming = next ? &Activate(next) : nullptr;
        if (lock && !incoming->model) incoming->model=MakeMask(next,zoomSize,true);
        double now=Now();
        for (auto& c : cards) {
            if (!c.z || &c==incoming || !c.to.lift) continue;
            c.Aim({},now,animate);
            InvalidateCard(c);
            if (!c.duration) c.Clear();
        }
        if (incoming) {
            incoming->Aim({1,lock ? 1.f : 0.f},now,animate);
            InvalidateCard(*incoming);
        }
        pinned = lock;
        selection = next;
        preview = label;
        if (click) {
            if (label>=0 && filter==label) label=preview=-1;
            if (!next) filter=label;
        }
        if (redraw) {
            int active=preview>=0 ? preview : filter;
            fading=false;
            for (int i=0; i<families; ++i) {
                source[i]=light[i];
                target[i]=pinned || (active>=0 && active!=i) ? 22 : 100;
                fading|=source[i]!=target[i];
            }
            fadeStart=now;
        }
        bool busy=fading;
        for (auto& c : cards) busy|=c.duration>0 || c.orbit>0;
        if (!animate || !busy) Settle();
        else if (!animating) Schedule();
        RECT panel = Panel();
        InvalidateRect(window,redraw ? nullptr : &panel,FALSE);
    }
public:
    explicit Elements(double (*clock)()=Counter, bool (*preference)()=MotionEnabled)
        : Now(clock), allowMotion(preference) {}
    ~Elements() override {
        Stop();
        EndDrag();
        ClearFonts();
        delete[] tiles;
        for (auto& c : cards) c.Clear();
    }
    HRESULT Open(HWND host, const wchar_t*, const Options& options) override {
        window = host;
        interval = 1./(options.fps>0 ? options.fps : 60);
        for (int i=0; i<families; ++i) {
            full[i].Set(palette[i].ink,100);
            shades[i]=full[i];
            light[i]=source[i]=target[i]=100;
        }
        Resize();
        if (step<=0) return E_INVALIDARG;
        return tiles ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT SetPlaying(bool enable) override {
        if (enable == playing) return S_OK;
        playing = enable;
        if (enable) {
            started = GetTickCount64();
            InvalidateRect(window,nullptr,FALSE);
        } else {
            stats.seconds += (GetTickCount64()-started)/1000.;
            EndDrag();
            preview=-1;
            if (!pinned) selection=0;
            for (int i=0; i<families; ++i)
                target[i]=pinned || (filter>=0 && filter!=i) ? 22 : 100;
            ApplyLight(1);
            Settle();
        }
        return S_OK;
    }
    void Resize() override {
        RECT old = work;
        int previous = step, x = ox, y = oy;
        Reset(window);
        if (step<=0) return;
        EndDrag();
        if (previous==step && tiles && EqualRect(&work,&old)) {
            ox=x;
            oy=y;
            return;
        }
        Settle();
        if (previous!=step || !tiles) {
            ClearFonts();
            for (auto& c : cards) c.Clear();
            MakeTiles();
            if (selection && tiles) {
                auto& c=Activate(selection);
                if (pinned) c.model=MakeMask(selection,zoomSize,true);
                c.to={1,pinned ? 1.f : 0.f};
            }
        }
        if (playing) InvalidateRect(window,nullptr,FALSE);
    }
    void Paint(HDC dc) override {
        if (!playing || !dc) return;
        RECT clip{};
        if (GetClipBox(dc,&clip) <= NULLREGION) return;
        if (dragging && MoveTable(dc,clip)) {
            ++stats.frames;
            return;
        }
        int w = clip.right-clip.left, h = clip.bottom-clip.top;
        // Buffer only the invalid rectangle. Timer ticks touch a single cell.
        HDC frame = CreateCompatibleDC(dc);
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w;
        info.bmiHeader.biHeight=-h;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        RGBQUAD* pixels=nullptr;
        HBITMAP bitmap=frame ? CreateDIBSection(frame,&info,DIB_RGB_COLORS,
                                                reinterpret_cast<void**>(&pixels),nullptr,0) : nullptr;
        if (bitmap && SelectObject(frame,bitmap)) {
            SetViewportOrgEx(frame,-clip.left,-clip.top,nullptr);
            Draw(frame,pixels);
            BitBlt(dc,clip.left,clip.top,w,h,frame,clip.left,clip.top,SRCCOPY);
        } else {
            int saved = SaveDC(dc);
            Draw(dc);
            RestoreDC(dc,saved);
        }
        if (frame) DeleteDC(frame);
        if (bitmap) DeleteObject(bitmap);
        ++stats.frames;
    }
    void Message(UINT msg, WPARAM id, LPARAM) override {
        if (msg!=WM_TIMER || id!=animationTimer || !animating) return;
        if (!allowMotion()) {
            Settle();
            InvalidateRect(window,nullptr,FALSE);
            return;
        }
        double now=Now();
        if (fading) {
            ApplyLight(Card::Ease((now-fadeStart)/200));
            InvalidateRect(window,nullptr,FALSE);
        }
        bool busy=fading;
        for (auto& c : cards) {
            if (!c.z) continue;
            if (c.duration) {
                InvalidateCard(c);
                if (now-c.start>=c.duration) {
                    c.duration=0;
                    if (!c.to.lift) c.Clear();
                    else if (!c.to.zoom) {
                        c.orbit=0;
                        delete[] c.model;
                        c.model=nullptr;
                    }
                }
            } else if (c.orbit) {
                RECT r=Bounds(c.z,c.to);
                InvalidateRect(window,&r,FALSE);
            }
            if (c.orbit && now-c.orbit>=2400) c.orbit=0;
            busy|=c.duration>0 || c.orbit>0;
        }
        if (busy) Schedule();
        else Stop();
    }
    void Mouse(UINT msg, WPARAM, POINT p) override {
        if (!playing || step<=0) return;
        if (msg == WM_MOUSELEAVE) {
            EndDrag();
            if (!pinned) Change(0,false);
            return;
        }
        int hit=Hit(p);
        // Crossing the narrow dark gutter should not flash the title or
        // restart both animations before the neighboring cell is reached.
        if (!hit && msg==WM_MOUSEMOVE && selection && !pinned) {
            RECT keep=Tile(selection);
            InflateRect(&keep,Px(.04f),Px(.04f));
            if (PtInRect(&keep,p)) hit=selection;
        }
        if (msg==WM_LBUTTONDOWN) {
            anchor=p;
            origin={ox,oy};
            pressed=true;
            down=hit;
        } else if (msg==WM_MOUSEMOVE && !pressed && !pinned) {
            Change(hit,false);
        } else if (pressed && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP)) {
            int dx=p.x-anchor.x, dy=p.y-anchor.y;
            RECT panel = Panel();
            if (!dragging && !pinned && (down>0 || PtInRect(&panel,anchor)) &&
                (std::abs(dx)>5 || std::abs(dy)>5)) {
                dragging=true;
                Change(0,false);
            }
            if (dragging) {
                auto limit=[](int v,int a,int b){return v<a ? a : v>b ? b : v;};
                int x=limit(origin.x+dx,work.left,work.right-Px(18));
                int y=limit(origin.y+dy,work.top,work.bottom-Px(9.55f));
                if (x!=ox || y!=oy) {
                    ox=x;
                    oy=y;
                    InvalidateRect(window,nullptr,FALSE);
                }
            }
            if (msg==WM_LBUTTONUP) {
                if (!dragging) {
                    if (pinned) Change(0,false);
                    else if (down==hit) Change(hit,true);
                }
                EndDrag();
            }
        }
    }
    Statistics Stats() override {
        Statistics current = stats;
        if (playing) current.seconds += (GetTickCount64()-started)/1000.;
        return current;
    }
};
} // namespace

Renderer* CreateElements() { return new(std::nothrow) Elements; }

#include "renderer.h"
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
    {L"碱金属", RGB(255,140,125)},     {L"碱土金属", RGB(255,194,105)},
    {L"过渡区金属", RGB(112,186,255)}, {L"其他金属", RGB(169,161,250)},
    {L"类金属", RGB(88,216,218)},     {L"其他非金属", RGB(98,231,177)},
    {L"卤族", RGB(205,230,119)},       {L"稀有气体", RGB(244,155,228)},
    {L"镧系", RGB(230,162,124)},       {L"锕系", RGB(198,150,255)}
};
constexpr COLORREF bg = RGB(10,16,26), soft = RGB(141,161,187), white = RGB(233,241,250);

COLORREF Mix(COLORREF ink, int amount) {
    return RGB(10+(GetRValue(ink)-10)*amount/100,16+(GetGValue(ink)-16)*amount/100,
               26+(GetBValue(ink)-26)*amount/100);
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

class Elements final : public Renderer {
    enum Typeface { Number, Han, RareHan, Symbol, Label, Title, Latin, Big, Name, RareName, Value, FontCount };
    HFONT font[FontCount]{};
    HWND window = nullptr;
    int ox = 0, oy = 0;
    float step = 0;
    bool playing = false, pinned = false;
    int selection = 6, down = 0;
    Statistics stats;
    ULONGLONG started = 0;

    int Px(float n) const { return int(n*step + (n>=0 ? .5f : -.5f)); }
    RECT Box(float x, float y, float width, float height) const {
        return {ox+Px(x),oy+Px(y),ox+Px(x+width),oy+Px(y+height)};
    }
    RECT Tile(int col, int row) const {
        return Box(col-1+.033f,row-1+(row>7 ? .39f : .033f),.934f,.934f);
    }
    RECT Tile(int z) const { return Tile(elements[z-1].col,elements[z-1].row); }
    RECT Panel() const { return Box(2.47f,.23f,9.06f,2.54f); }
    int Hit(POINT p) const {
        float x = (p.x-ox)/step, y = (p.y-oy)/step;
        if (y >= 7) y -= .357f;
        if (x < 0 || x >= 18 || y < 0 || y >= 9) return 0;
        int z = grid.at[int(y)][int(x)];
        if (!z) return 0;
        RECT r = Tile(z);
        return PtInRect(&r,p) ? z : 0;
    }
    void Change(int z, bool lock) {
        if (z == selection && pinned == lock) return;
        RECT old = Tile(selection), current = Tile(z), info = Panel();
        selection = z;
        pinned = lock;
        InvalidateRect(window,&old,FALSE);
        InvalidateRect(window,&current,FALSE);
        InvalidateRect(window,&info,FALSE);
    }
    void ClearFonts() {
        for (auto& f : font) {
            if (f) DeleteObject(f);
            f = nullptr;
        }
    }
    void Fonts() {
        ClearFonts();
        auto make = [&](int index, float size, const wchar_t* face, int weight = FW_NORMAL) {
            font[index] = CreateFontW(-Px(size),0,0,0,weight,FALSE,FALSE,FALSE,
                DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
                DEFAULT_PITCH,face);
        };
        make(Number,.174f,L"Segoe UI",FW_SEMIBOLD);
        make(Han,.215f,L"Microsoft YaHei UI");
        make(RareHan,.225f,L"SimSun-ExtB");
        make(Symbol,.405f,L"Segoe UI",FW_SEMIBOLD);
        make(Label,.185f,L"Microsoft YaHei UI");
        make(Title,.405f,L"Microsoft YaHei UI",FW_BOLD);
        make(Latin,.155f,L"Segoe UI",FW_SEMIBOLD);
        make(Big,1.08f,L"Segoe UI",FW_SEMIBOLD);
        make(Name,.425f,L"Microsoft YaHei UI",FW_SEMIBOLD);
        make(RareName,.445f,L"SimSun-ExtB");
        make(Value,.31f,L"Segoe UI",FW_SEMIBOLD);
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
                Text(dc,large ? Han : Label,ink,rect,parts[z-104],DT_RIGHT);
                return;
            }
        }
        Text(dc,face,ink,rect,name,DT_RIGHT);
    }
    static void Shape(HDC dc, RECT r, COLORREF fill, COLORREF line, int corner) {
        SetDCBrushColor(dc,fill);
        SetDCPenColor(dc,line);
        RoundRect(dc,r.left,r.top,r.right,r.bottom,corner,corner);
    }
    void Dot(HDC dc, float x, float y, float radius, COLORREF color) const {
        RECT r = Box(x-radius,y-radius,2*radius,2*radius);
        SetDCBrushColor(dc,color);
        SetDCPenColor(dc,color);
        Ellipse(dc,r.left,r.top,r.right,r.bottom);
    }

    void Header(HDC dc) const {
        COLORREF mint = palette[OtherNonmetal].ink;
        // Three crossing orbits at the upper left.
        constexpr float pi = 3.14159265f;
        SetDCPenColor(dc,mint);
        for (int i=0; i<3; ++i) {
            float a = i*pi/3;
            for (int k=0; k<=64; ++k) {
                float u = .39f*std::cos(k*pi/32), v = .133f*std::sin(k*pi/32);
                int x = ox + Px(.43f+u*std::cos(a)-v*std::sin(a));
                int y = oy + Px(-1.075f+u*std::sin(a)+v*std::cos(a));
                if (!k) MoveToEx(dc,x,y,nullptr);
                else LineTo(dc,x,y);
            }
        }
        Dot(dc,.43f,-1.075f,.053f,mint);
        Text(dc,Title,white,Box(1.04f,-1.5f,3.5f,.56f),L"元素周期表",DT_LEFT);
        Text(dc,Latin,soft,Box(1.07f,-.975f,3.5f,.28f),L"P E R I O D I C   T A B L E",DT_LEFT);
        for (int i=0; i<10; ++i) {
            float x = 5.87f + (i%5)*2.55f;
            float y = i < 5 ? -1.25f : -.89f;
            Dot(dc,x,y,.056f,palette[i].ink);
            Text(dc,Label,white,Box(x+.165f,y-.15f,1.65f,.30f),palette[i].name,DT_LEFT);
        }
        SetDCPenColor(dc,RGB(40,56,75));
        MoveToEx(dc,ox,oy+Px(-.55f),nullptr);
        LineTo(dc,ox+Px(18),oy+Px(-.55f));
        wchar_t number[8];
        for (int i=1; i<=18; ++i) {
            std::swprintf(number,ARRAYSIZE(number),L"%d",i);
            Text(dc,Number,soft,Box(i-1.f,-.43f,1,.32f),number);
        }
    }

    void Sides(HDC dc) const {
        for (int row=1; row<=7; ++row) {
            wchar_t n[]{wchar_t(L'0'+row),0};
            Text(dc,Number,soft,Box(-.46f,row-1.f,.33f,1),n);
        }
        for (int i=0; i<2; ++i) {
            auto color = palette[Lanthanoid+i].ink;
            RECT tag = Tile(3,6+i);
            Shape(dc,tag,Mix(color,6),Mix(color,29),Px(.15f));
            Text(dc,Number,color,Box(2,5.12f+i,1,.34f),i ? L"89–103" : L"57–71");
            Text(dc,Label,color,Box(2,5.48f+i,1,.36f),i ? L"锕系" : L"镧系");
            Text(dc,Han,color,Box(.04f,7.52f+i,2.65f,.32f),i ? L"锕系元素" : L"镧系元素",DT_RIGHT);
            Text(dc,Latin,soft,Box(.04f,7.85f+i,2.65f,.32f),i ? L"ACTINOIDS" : L"LANTHANOIDS",DT_RIGHT);
        }
    }

    void Card(HDC dc, int z) const {
        auto& e = elements[z-1];
        RECT r = Tile(z);
        if (!RectVisible(dc,&r)) return;
        float x = e.col-1.f, y = e.row-1.f+(e.row>7 ? .357f : 0.f);
        auto color = palette[e.family].ink;
        const bool focus = z == selection;
        Shape(dc,r,focus ? color : Mix(color,12),focus ? color : Mix(color,29),Px(.14f));
        wchar_t number[8];
        std::swprintf(number,ARRAYSIZE(number),L"%d",z);
        Text(dc,Number,focus ? bg : Mix(color,82),Box(x+.125f,y+.076f,.395f,.29f),number,DT_LEFT);
        Chinese(dc,z,false,focus ? bg : white,Box(x+.465f,y+.08f,.413f,.29f));
        Text(dc,Symbol,focus ? bg : color,Box(x+.04f,y+.298f,.92f,.593f),e.symbol);
    }

    void Details(HDC dc) const {
        RECT panel = Panel();
        if (!RectVisible(dc,&panel)) return;
        auto& e = elements[selection-1];
        auto color = palette[e.family].ink;
        Shape(dc,panel,Mix(color,5),Mix(color,24),Px(.2f));
        Text(dc,Big,color,Box(2.59f,.34f,2.14f,1.58f),e.symbol);
        Chinese(dc,selection,true,white,Box(4.82f,.58f,.56f,.63f));
        Text(dc,Label,color,Box(5.53f,.74f,1.8f,.42f),palette[e.family].name,DT_LEFT);
        Text(dc,Han,white,Box(4.9f,1.30f,2.47f,.45f),e.english,DT_LEFT);
        Text(dc,Label,soft,Box(2.93f,2.025f,4.58f,.36f),
             pinned ? L"已固定 · 再次单击解除" : L"悬停查看 · 单击固定",DT_LEFT);
        SetDCPenColor(dc,Mix(color,22));
        MoveToEx(dc,ox+Px(7.43f),oy+Px(.64f),nullptr);
        LineTo(dc,ox+Px(7.43f),oy+Px(2.36f));
        wchar_t number[8], period[8], group[8];
        std::swprintf(number,ARRAYSIZE(number),L"%d",selection);
        std::swprintf(period,ARRAYSIZE(period),L"%d",e.row>7 ? e.row-2 : e.row);
        std::swprintf(group,ARRAYSIZE(group),L"%d",e.col);
        auto field = [&](float x, float y, const wchar_t* caption, const wchar_t* value) {
            Text(dc,Label,soft,Box(x,y,1.76f,.32f),caption,DT_LEFT);
            Text(dc,Value,white,Box(x,y+.32f,1.76f,.44f),value,DT_LEFT);
        };
        field(7.90f,.62f,L"原子序数",number);
        field(9.54f,.62f,L"标准原子量",*e.weight ? e.weight : L"—");
        field(7.90f,1.62f,L"周期",period);
        field(9.54f,1.62f,L"族",e.row>7 ? L"—" : group);
    }

public:
    ~Elements() override { ClearFonts(); }
    HRESULT Open(HWND host, const wchar_t*, const Options&) override {
        window = host;
        Resize();
        return step > 0 ? S_OK : E_INVALIDARG;
    }
    HRESULT SetPlaying(bool enable) override {
        if (enable == playing) return S_OK;
        playing = enable;
        if (enable) {
            started = GetTickCount64();
            InvalidateRect(window,nullptr,FALSE);
        } else {
            stats.seconds += (GetTickCount64()-started)/1000.;
            down = 0;
        }
        return S_OK;
    }
    void Resize() override {
        RECT work{};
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
        step = std::fmin(w/20.75f,h/11.32f);
        ox = work.left+(w-Px(18))/2+Px(.62f);
        oy = work.top+(h-Px(11.20f))/2+Px(1.75f);
        Fonts();
        if (playing) InvalidateRect(window,nullptr,FALSE);
    }
    void Paint(HDC dc) override {
        if (!playing || !dc) return;
        RECT clip{};
        if (GetClipBox(dc,&clip) <= NULLREGION) return;
        int state = SaveDC(dc);
        SelectObject(dc,GetStockObject(DC_BRUSH));
        SelectObject(dc,GetStockObject(DC_PEN));
        SetDCBrushColor(dc,bg);
        FillRect(dc,&clip,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetBkMode(dc,TRANSPARENT);
        if (clip.top < oy) Header(dc);
        RECT rowNumbers=Box(-.5f,0,.5f,7), lowerLabels=Box(0,5,3,4.4f);
        if (RectVisible(dc,&rowNumbers) || RectVisible(dc,&lowerLabels)) Sides(dc);
        for (int z=1; z<=118; ++z) Card(dc,z);
        Details(dc);
        RestoreDC(dc,state);
        ++stats.frames;
    }
    void Mouse(UINT msg, WPARAM, POINT p) override {
        if (!playing) return;
        if (msg == WM_MOUSELEAVE) { down=0; return; }
        if (pinned && msg == WM_MOUSEMOVE) return;
        int z = Hit(p);
        if (msg == WM_LBUTTONDOWN) down = z;
        if (msg == WM_LBUTTONUP) {
            if (z && down == z) Change(z,!(pinned && z == selection));
            down = 0;
        }
        if (!pinned && z && !down && msg == WM_MOUSEMOVE) Change(z,false);
    }
    Statistics Stats() override {
        Statistics current = stats;
        if (playing) current.seconds += (GetTickCount64()-started)/1000.;
        return current;
    }
};
} // namespace

Renderer* CreateElements() { return new(std::nothrow) Elements; }

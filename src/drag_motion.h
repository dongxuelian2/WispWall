// Included inside ui.cpp's private namespace. A single short-lived child draws
// the moving cards. Native buttons keep their tab order and final hit boxes.
struct CardMotion {
    struct Slide {
        int source=-1,goal=0;
        double start=0,origin=0;
        HBITMAP face=nullptr;
        bool visible=false;
        double Position(double now) const {
            double t=(now-start)/156;
            if(t>=1 || goal==origin) return goal;
            // Continuous displacement on reversal, with a soft stop.
            return origin+(goal-origin)*(t*(.6+t*(1.8-1.4*t)));
        }
    };
    struct Pose {double x,y,lift;};
    HWND layer=nullptr;
    HDC buffer=nullptr,scratch=nullptr;
    HBITMAP frame=nullptr,card=nullptr,shadow=nullptr,raised=nullptr;
    Slide* slides=nullptr;
    int capacity=0;
    bool scrolling=false;
    int cachedFirst=-1,cachedHot=-1,cachedFocus=-1;
    bool enabled=false,ticking=false,committing=false,landing=false;
    double raisedAt=0,until=0,landAt=0,landTime=0,paintAt=0;
    Pose release{},target{};
    RECT lastLift{},shifting{};
    POINT pickup{};

    static double Now() {
        LARGE_INTEGER time,rate;
        QueryPerformanceCounter(&time);
        QueryPerformanceFrequency(&rate);
        return double(time.QuadPart)*1000.0/double(rate.QuadPart);
    }
    static int Pixel(double n) {return int(n+(n<0?-.5:.5));}
    static int Left() {return gridLeft>4 ? gridLeft-4 : 0;}
    static int Right() {return gridLeft+(columns-1)*strideX+cardW;}
    static int X(int column) {return Scale(gridLeft+column*strideX)-Scale(Left());}
    static int Y(int row) {return CardTop(0)+row*RowStep()-Scale(gridTop);}
    static RECT Area() {
        int right=Right()+3;
        if(right>split) right=split;
        return Box(Left(),gridTop,right-Left(),gridBottom-gridTop);
    }
    // Midpoints follow the same pixel rounding as the native buttons. Keep
    // the current slot inside an 8 DIP margin to avoid jitter in the gaps.
    static int Cell(int p,int origin,int stride,int extent,int count,int prior) {
        auto boundary=[&](int i) {
            return (Scale(origin+i*stride)+Scale(origin+(i+1)*stride)+Scale(extent)+1)/2;
        };
        if(prior>=0 && (prior==0 || p>boundary(prior-1)-Scale(8)) &&
           (prior==count-1 || p<boundary(prior)+Scale(8))) return prior;
        int cell=0;
        while(cell+1<count && p>=boundary(cell)) ++cell;
        return cell;
    }
    void Clear() {
        if(buffer) DeleteDC(buffer);
        if(scratch) DeleteDC(scratch);
        if(frame) DeleteObject(frame);
        if(card) DeleteObject(card);
        if(raised) DeleteObject(raised);
        if(shadow) DeleteObject(shadow);
        for(int i=0;i<capacity;++i) if(slides[i].face) DeleteObject(slides[i].face);
        delete[] slides;
        *this={};
    }
    // A premultiplied radial falloff around the rounded card, generated once
    // per lift. GDI scales the same small mask with the floating thumbnail.
    HBITMAP Shadow() const {
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),cardW+24,-(cardH+24),1,32,BI_RGB,0,0,0,0,0};
        void* bits=nullptr;
        auto bitmap=CreateDIBSection(buffer,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!bitmap) return nullptr;
        DWORD* out=static_cast<DWORD*>(bits);
        for(int y=0;y<cardH+24;++y) for(int x=0;x<cardW+24;++x) {
            int dx=x<24 ? 24-x : x>cardW ? x-cardW:0;
            int dy=y<24 ? 24-y : y>cardH ? y-cardH:0;
            int d=576-dx*dx-dy*dy;
            DWORD a=d>0 ? DWORD(78*d*d/(576*576)) : 0;
            *out++=(a<<24)|((a/7)<<16)|((a/7)<<8)|(a/3);
        }
        return bitmap;
    }
    HBITMAP Snapshot(int n,bool chosen) {
        auto image=CreateCompatibleBitmap(buffer,Scale(cardW),Scale(cardH));
        if(!image) return nullptr;
        auto old=SelectObject(scratch,image);
        RECT r=Box(0,0,cardW,cardH);
        Fill(scratch,r,paper);
        CardFace(scratch,r,n,chosen,false);
        SelectObject(scratch,old);
        return image;
    }
    // During wheel movement keep a strip of whole rows, including the parts
    // clipped at both edges. A change in scroll offset is then a single blit.
    static int StripHeight() {return ((ViewHeight()+RowStep()-1)/RowStep()+1)*RowStep();}
    bool InitScroll() {
        RECT area=Area();
        HDC dc=GetDC(dialog);
        if(!dc) return false;
        buffer=CreateCompatibleDC(dc);
        frame=CreateCompatibleBitmap(dc,area.right-area.left,StripHeight());
        ReleaseDC(dialog,dc);
        scrolling=buffer && frame && SelectObject(buffer,frame);
        return scrolling;
    }
    void DrawScroll(HDC output) {
        RECT area=Area();
        int w=area.right-area.left,h=StripHeight(),first=First();
        int delta=cachedFirst<0?h:(first-cachedFirst)/columns*RowStep();
        // Keep the overlapping rows on a boundary crossing. No resampling
        // of a scaled cover and no new bitmap allocation for each tick.
        if(delta && abs(delta)<h)
            BitBlt(buffer,0,std::max(0,-delta),w,h-abs(delta),buffer,0,std::max(0,delta),SRCCOPY);
        int keptTop=std::clamp(-delta,0,h),keptBottom=std::clamp(h-delta,0,h);
        if(delta>0) Fill(buffer,{0,keptBottom,w,h},paper);
        if(delta<0) Fill(buffer,{0,0,w,keptTop},paper);
        auto position=[first](int id) {
            int cell=id-IDC_CARD;
            return cell>=0 && cell<slots ? first+cell : -1;
        };
        int hover=position(hot),focus=position(GetDlgCtrlID(GetFocus()));
        if(focus>=0 && (SendMessageW(dialog,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)) focus=-1;
        for(int cell=0;cell<slots && first+cell<filtered;++cell) {
            int pos=first+cell,y=cell/columns*RowStep();
            if(y>=keptTop && y<keptBottom && (pos==cachedHot)==(pos==hover) &&
               (pos==cachedFocus)==(pos==focus)) continue;
            DRAWITEMSTRUCT item{};
            item.CtlID=IDC_CARD+cell;
            item.itemState=pos==focus ? ODS_FOCUS : 0;
            item.rcItem=Box(0,0,cardW,cardH);
            int saved=SaveDC(buffer);
            SetViewportOrgEx(buffer,X(cell%columns),y,nullptr);
            IntersectClipRect(buffer,0,0,item.rcItem.right,item.rcItem.bottom);
            Button(item,buffer);
            RestoreDC(buffer,saved);
        }
        cachedFirst=first;cachedHot=hover;cachedFocus=focus;
        BitBlt(output,0,0,w,ViewHeight(),buffer,0,scrollTop%RowStep(),SRCCOPY);
    }
    bool Init() {
        // Allow a neighbouring item to slide into the viewport.
        int count=std::min(filtered,slots)+1;
        slides=new(std::nothrow) Slide[count];
        if(!slides) return false;
        capacity=count;
        RECT area=Area();
        HDC dc=GetDC(dialog);
        if(!dc) return false;
        buffer=CreateCompatibleDC(dc);
        scratch=CreateCompatibleDC(dc);
        frame=CreateCompatibleBitmap(dc,area.right-area.left,area.bottom-area.top);
        ReleaseDC(dialog,dc);
        if(!buffer || !scratch || !frame || !SelectObject(buffer,frame)) return false;
        enabled=AnimateUI();
        card=Snapshot(drag.from,true);
        if(!card) return false;
        // Reuse the lifted face while following the pointer, without resampling the thumbnail.
        int w=Pixel(Scale(cardW)*.905),h=Pixel(Scale(cardH)*.905);
        raised=CreateCompatibleBitmap(buffer,w,h);
        if(raised) {
            auto old=SelectObject(scratch,card);
            auto dst=SelectObject(buffer,raised);
            SetStretchBltMode(buffer,HALFTONE);
            SetBrushOrgEx(buffer,0,0,nullptr);
            StretchBlt(buffer,0,0,w,h,scratch,0,0,Scale(cardW),Scale(cardH),SRCCOPY);
            SelectObject(buffer,dst);
            SelectObject(scratch,old);
        }
        shadow=Shadow();
        return true;
    }
    void TrackSlot(int slot) {
        if(slot<0 || slot>=slots) return;
        int x=X(slot%columns),y=Y(slot/columns);
        RECT r{x,y,x+Scale(cardW),y+Scale(cardH)};
        InflateRect(&r,Scale(strideX-cardW),Scale(strideY-cardH));
        UnionRect(&shifting,&shifting,&r);
    }
    void Arrange(double now) {
        // Absolute positions let a slide keep moving as its row scrolls.
        int first=First();
        for(int i=0;i<capacity;++i) slides[i].visible=false;
        for(int c=0;c<slots;++c) {
            int n=PreviewIndex(c);
            if(n<0 || n==drag.from) continue;
            Slide& s=slides[n%capacity];
            if(s.source!=n) {
                if(s.face) DeleteObject(s.face);
                s={};
                s.source=n;
                s.goal=n;
                s.origin=s.goal;
                s.face=Snapshot(n,false);
            }
            s.visible=true;
            if(s.goal==first+c) continue;
            TrackSlot(s.goal-first);
            TrackSlot(c);
            s.origin=enabled ? s.Position(now) : first+c;
            s.start=now;
            s.goal=first+c;
            until=now+156;
        }
        for(int i=0;i<capacity;++i) if(!slides[i].visible && slides[i].face) {
            DeleteObject(slides[i].face);
            slides[i]={};
        }
    }
    Pose Floating(double now) const {
        if(landing) {
            double t=(now-landAt)/landTime;
            if(t>=1) return target;
            // A very small overshoot softens the last few pixels on return.
            double k=t*(.55+t*(2.07-1.62*t));
            return {release.x+(target.x-release.x)*k,release.y+(target.y-release.y)*k,
                    release.lift*(1-t)*(1-t)};
        }
        double t=(now-raisedAt)/135;
        double lift=(!enabled || t>=1) ? 1 : 1-(1-t)*(1-t)*(1-t);
        double ratio=1-.095*lift;
        double x=drag.pointer.x-Scale(Left())-drag.anchor.x*ratio-pickup.x*(1-lift);
        double y=drag.pointer.y-Scale(gridTop)-drag.anchor.y*ratio-pickup.y*(1-lift)-Scale(7)*lift;
        RECT area=Area();
        double right=area.right-area.left-Scale(cardW)*ratio;
        double bottom=area.bottom-area.top-Scale(cardH)*ratio;
        return {x<0?0:x>right?right:x,y<0?0:y>bottom?bottom:y,lift};
    }
    void Land(int destination,bool cancel) {
        double now=Now();
        release=Floating(now);
        scrollTop=cancel ? drag.initialScroll : Reveal(destination);
        drag.to=destination;
        if(enabled) Arrange(now);
        int slot=destination-First();
        target={double(X(slot%columns)),double(Y(slot/columns)),0};
        landAt=now;
        landTime=cancel?215:168;
        landing=committing=true;
        until=now+landTime;
    }
    void Draw(HDC output,RECT dirty,double now) {
        int state=SaveDC(buffer);
        IntersectClipRect(buffer,dirty.left,dirty.top,dirty.right,dirty.bottom);
        Fill(buffer,dirty,paper);
        int width=Scale(cardW),height=Scale(cardH);
        if(!landing && drag.to>=0) {
            int slot=drag.to-First();
            int x=X(slot%columns),y=Y(slot/columns);
            RECT gap{x,y,x+width,y+height};
            Round(buffer,gap,RGB(162,166,235),12);
            InflateRect(&gap,-Scale(2),-Scale(2));
            Round(buffer,gap,RGB(230,232,255),10);
            wchar_t number[24];
            StringCchPrintfW(number,24,L"第 %d 位",drag.to+1);
            Text(buffer,number,gap,Bold,accent,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        }
        for(int index=0;index<capacity;++index) {
            auto& s=slides[index];
            if(!s.face || !s.visible) continue;
            double pos=s.Position(now)-First();
            // At a row break, exit on one side and enter on the other. No
            // diagonal flight across unrelated thumbnails.
            int row=pos<0 ? -1 : int(pos)/columns;
            double col=pos-columns*row;
            int i=int(col);
            int x=columns==1 ? X(0) : Pixel(X(i)+(col-i)*(X(i+1)-X(i)));
            int y=columns==1 ? Pixel(Y(row)+col*(Y(row+1)-Y(row))) : Y(row);
            bool wrap=columns>1 && col>columns-1;
            if(!wrap && (x>=dirty.right || x+width<=dirty.left ||
                         y>=dirty.bottom || y+height<=dirty.top)) continue;
            auto old=SelectObject(scratch,s.face);
            BitBlt(buffer,x,y,width,height,scratch,0,0,SRCCOPY);
            if(wrap) BitBlt(buffer,x-X(columns)+X(0),Y(row+1),width,height,scratch,0,0,SRCCOPY);
            SelectObject(scratch,old);
        }
        Pose f=Floating(now);
        int x=Pixel(f.x),y=Pixel(f.y);
        lastLift={x-Scale(12),y-Scale(12),x+width+Scale(12),y+height+Scale(18)};
        int w=Pixel(width*(1-.095*f.lift)),h=Pixel(height*(1-.095*f.lift));
        if(shadow && f.lift>0) {
            int pad=Scale(11);
            auto old=SelectObject(scratch,shadow);
            GdiAlphaBlend(buffer,x-pad,y-pad+Scale(5),w+2*pad,h+2*pad,scratch,0,0,cardW+24,cardH+24,
                          {AC_SRC_OVER,0,BYTE(255*f.lift),AC_SRC_ALPHA});
            SelectObject(scratch,old);
        }
        HRGN mask=CreateRoundRectRgn(x,y,x+w+1,y+h+1,Scale(22),Scale(22));
        ExtSelectClipRgn(buffer,mask,RGN_AND);
        DeleteObject(mask);
        bool full=f.lift==1 && raised;
        auto old=SelectObject(scratch,full?raised:card);
        if(full) BitBlt(buffer,x,y,w,h,scratch,0,0,SRCCOPY);
        else StretchBlt(buffer,x,y,w,h,scratch,0,0,width,height,SRCCOPY);
        SelectObject(scratch,old);
        RestoreDC(buffer,state);
        BitBlt(output,dirty.left,dirty.top,dirty.right-dirty.left,dirty.bottom-dirty.top,
               buffer,dirty.left,dirty.top,SRCCOPY);
    }
    // A 4K library can have dozens of stationary cards. Only repaint the
    // displaced strip and the previous and current floating-card bounds.
    void Damage() {
        if(IsRectEmpty(&lastLift)) {InvalidateRect(layer,nullptr,FALSE);return;}
        paintAt=Now();
        Pose p=Floating(paintAt);
        RECT next=lastLift;
        OffsetRect(&next,Pixel(p.x)-Scale(12)-lastLift.left,Pixel(p.y)-Scale(12)-lastLift.top);
        InvalidateRect(layer,&lastLift,FALSE);
        InvalidateRect(layer,&next,FALSE);
        if(!IsRectEmpty(&shifting)) InvalidateRect(layer,&shifting,FALSE);
    }
    void Repaint(bool pointerOnly=false) {
        if(!layer) return;
        if(enabled && !ticking && Now()<until)
            ticking=SetTimer(layer,1,USER_TIMER_MINIMUM,nullptr)!=0;
        if(pointerOnly) Damage();
        else {paintAt=0;InvalidateRect(layer,nullptr,FALSE);}
        if(!ticking) shifting={};
    }
} motion;

void StopCardMotion() {
    if(motion.layer && !drag.ghost && !motion.committing) DestroyWindow(motion.layer);
}
LRESULT CALLBACK MotionProc(HWND w,UINT msg,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR) {
    switch(msg) {
    case WM_NCHITTEST:return HTTRANSPARENT;
    case WM_ERASEBKGND:return TRUE;
    case WM_PRINTCLIENT: {
        if(motion.scrolling) {motion.DrawScroll(HDC(a));return 0;}
        RECT area;
        GetClientRect(w,&area);
        motion.Draw(HDC(a),area,CardMotion::Now());
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(w,&ps);
        // Use the same instant as Damage() to keep fast returns inside the clip.
        if(motion.scrolling) motion.DrawScroll(dc);
        else motion.Draw(dc,ps.rcPaint,motion.paintAt?motion.paintAt:CardMotion::Now());
        motion.paintAt=0;
        EndPaint(w,&ps);
        return 0;
    }
    case WM_TIMER:
        if(a!=1) break;
        if(motion.scrolling) {
            StopCardMotion();
            auto area=CardMotion::Area();
            RedrawWindow(dialog,&area,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE|RDW_UPDATENOW);
            return 0;
        }
        if(CardMotion::Now()>=motion.until) {
            KillTimer(w,1);
            motion.ticking=false;
            if(motion.landing) {StopCardMotion();return 0;}
        }
        motion.Damage();
        if(!motion.ticking) motion.shifting={};
        return 0;
    case WM_NCDESTROY:
        KillTimer(w,1);
        motion.Clear();
        break;
    }
    return DefSubclassProc(w,msg,a,b);
}

#pragma once
namespace ui {
using namespace Gdiplus;
constexpr int more=-2, add=-3, prev=-4, next=-5, close=-6, none=-1;
constexpr int pageSize=12;
struct Panel {
    HWND window=nullptr;
    Box* box=nullptr;
    int page=0, hover=none;
    int source=none, target=none;
    int pages() const {return std::max(1,(int(box->files.size())+pageSize-1)/pageSize);}
} panel;

struct Metrics {
    bool open;
    int w,h;
    float scale;
    Metrics(const Box& b,bool expanded,UINT dpi):open(expanded),
        w(open?354:218), h(open?362:66*b.rows+42),scale(dpi/96.f*(open?1.f:b.scale/100.f)) {}
    int width()const{return int(w*scale+0.5f);}
    int height()const{return int(h*scale+0.5f);}
    RectF cell(int i) const {
        if(open) return RectF(13+(i%4)*82,53+(i/4)*88,82,86);
        return RectF(13+(i%3)*66,13+(i/3)*66,60,60);
    }
    int hit(const Box& b,POINT pt) const {
        float x=pt.x/scale,y=pt.y/scale;
        if(open) {
            if(RectF(306,8,40,40).Contains(x,y)) return close;
            if(RectF(266,8,40,40).Contains(x,y)) return add;
            if(RectF(12,317,52,39).Contains(x,y) && panel.page>0) return prev;
            if(RectF(290,317,52,39).Contains(x,y) && panel.page+1<panel.pages()) return next;
            for(int i=0;i<pageSize;++i) if (cell(i).Contains(x,y)){
                int idx=panel.page*pageSize+i;
                return idx<int(b.files.size())?idx:idx==int(b.files.size())?add:none;
            }
        } else {
            if(y>=h-25) return more;
            for(int i=0;i<=b.slots();++i) if(cell(i).Contains(x,y)){
                if(i==b.slots()) return more;
                return i<int(b.files.size())?i:add;
            }
        }
        return none;
    }
};

struct Surface {
    int w,h;
    HDC dc;
    HBITMAP dib;
    HGDIOBJ old;
    void* bits=nullptr;
    Surface(int width,int height):w(width),h(height) {
        BITMAPINFO bi{};
        bi.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        dc=CreateCompatibleDC(nullptr);
        dib=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
        old=SelectObject(dc,dib);
    }
    ~Surface() { SelectObject(dc,old); DeleteObject(dib); DeleteDC(dc); }
    void present(HWND hWnd) {
        POINT zero{};
        SIZE size{w,h};
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        UpdateLayeredWindow(hWnd,nullptr,nullptr,&size,dc,&zero,0,&blend,ULW_ALPHA);
    }
};
struct Palette {DWORD top,bottom;};
constexpr Palette colors[]={{0x75BAFF,0x3665BE},{0x5BCDBD,0x1B6878},{0xB899F7,0x6C4BA2},{0x60718A,0x24344B}};
Color color(DWORD rgb,int a=255){return Color((DWORD(a)<<24)|rgb);}
void round(Graphics& g,RectF r,float radius,Brush& fill,Pen* border=nullptr) {
    GraphicsPath p;
    float d=2*radius,x=r.X,y=r.Y,xx=r.GetRight()-d,yy=r.GetBottom()-d;
    p.AddArc(x,y,d,d,180,90);p.AddArc(xx,y,d,d,270,90);
    p.AddArc(xx,yy,d,d,0,90);p.AddArc(x,yy,d,d,90,90);p.CloseFigure();
    g.FillPath(&fill,&p);
    if(border) g.DrawPath(border,&p);
}
void tile(Graphics& g,RectF r,float radius,Color c){
    SolidBrush fill(c);round(g,r,radius,fill);
}
void text(Graphics& g,const wstring& s,RectF r,float height,Color c,bool bold=false,bool left=false){
    Font f(L"Microsoft YaHei UI",height,bold?FontStyleBold:FontStyleRegular,UnitPixel);
    StringFormat fmt;
    fmt.SetAlignment(left?StringAlignmentNear:StringAlignmentCenter);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetTrimming(StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    SolidBrush ink(c);
    g.DrawString(s.c_str(),int(s.size()),&f,r,&fmt,&ink);
}
void plus(Graphics& g,float x,float y,float size,Color c){
    Pen p(c,2.f);
    p.SetStartCap(LineCapRound);p.SetEndCap(LineCapRound);
    g.DrawLine(&p,x-size,y,x+size,y);
    g.DrawLine(&p,x,y-size,x,y+size);
}
void arrow(Graphics& g,float x,float y,float dx,float dy,Color c) {
    Pen p(c,2.f);
    p.SetLineJoin(LineJoinRound);p.SetStartCap(LineCapRound);p.SetEndCap(LineCapRound);
    PointF points[]={{x-dx-dy,y-dy+dx},{x,y},{x-dx+dy,y-dy-dx}};
    g.DrawLines(&p,points,3);
}
void icon(Graphics& g,const wstring& path,float x,float y,float size) {
    auto* i=icons::get(path,size<32);
    if(!i || i->bits.empty()) {
        tile(g,{x+size*.07f,y+size*.07f,size*.86f,size*.86f},size*.23f,color(0xFFFFFF,130));
        if(i) text(g,label(path).substr(0,1),{x,y,size,size},size*.5f,color(0x294D82),true);
        return;
    }
    if(i->backing){
        tile(g,{x,y,size,size},size*.23f,color(i->backing>0?0xF9FCFF:0x263B59,246));
        x+=size*.085f;y+=size*.085f;size*=.83f;
    }
    Bitmap bmp(i->w,i->h,i->w*4,PixelFormat32bppPARGB,i->bits.data());
    g.DrawImage(&bmp,RectF(x,y,size,size));
}
void collapsed(Graphics& g,const Box& b,const Metrics& m) {
    Palette c=colors[b.theme];
    RectF card{5,5,208,float(m.h-32)};
    RectF shadow=card;shadow.Y+=2;
    tile(g,shadow,26,color(0x122857,52));
    LinearGradientBrush fill(card,color(c.top,169),color(c.bottom,175),73.f);
    LinearGradientBrush edge(card,color(0xFFFFFF,199),color(0xDBF3FF,70),74.f);
    Pen stroke(&edge,1.1f);
    round(g,card,26,fill,&stroke);
    auto inner=card;
    inner.Inflate(-1.5f,-1.5f);
    SolidBrush clear(color(0xFFFFFF,0));
    Pen rim(color(0xC7EBFF,36),1.6f);
    round(g,inner,24.5f,clear,&rim);
    SolidBrush shine(color(0xFFFFFF,38));
    for(int i=0;i<=b.slots();++i) {
        auto r=m.cell(i);
        bool last=i==b.slots();
        if((last && b.hover==more) || (!last && b.hover==i)) round(g,r,15,shine);
        if (last) {
            for(int k=0;k<4;++k) {
                float x=r.X+3+(k%2)*28,y=r.Y+3+(k/2)*28;
                if(i+k<int(b.files.size())) icon(g,b.files[i+k],x,y,26);
                else tile(g,{x+2,y+2,22,22},7,color(0xF5FBFF,105));
            }
        } else if(i<int(b.files.size())) {
            icon(g,b.files[i],r.X+1,r.Y+1,58);
        } else if (i==int(b.files.size())) {
            auto t=r;t.Inflate(-5.f,-5.f);
            SolidBrush light(color(0xFFFFFF,b.hover==add?65:24));
            Pen line(color(0xFFFFFF,160),1.25f);
            line.SetDashStyle(DashStyleDash);
            round(g,t,14,light,&line);
            plus(g,r.X+30,r.Y+30,9,color(0xFFFFFF,234));
        } else if(i==1 && b.files.empty()) {
            text(g,L"拖入文件",r,13,color(0xFFFFFF),true);
        }
    }
    RectF title{3,float(m.h-26),212,24};
    tile(g,title,10,color(0x000000,1));
    for(int y=0;y<3;++y) for(int x=-1;x<=1;++x) {
        RectF t=title;t.Offset(float(x),float(y));
        text(g,b.name,t,14,color(0x0B1E3B,54),true);
    }
    text(g,b.name,title,14,color(0xFFFFFF),true);
}
void expanded(Graphics& g,const Box& b,const Metrics& m){
    RectF card{4,4,346,352};
    tile(g,{4,7,346,352},24,color(0x0C1429,65));
    LinearGradientBrush bg(card,color(0xF9FCFF,252),color(0xE5EEFF,247),75.f);
    Pen border(color(0xFFFFFF,232),1.25f);
    round(g,card,24,bg,&border);
    auto ink=color(0x183355),muted=color(0x536B8B),accent=color(colors[b.theme].bottom);
    text(g,b.name,{23,9,190,38},17,ink,true,true);
    text(g,to_wstring(b.files.size())+L" 项",{205,10,62,38},12,muted);
    if(panel.hover==close || panel.hover==add)
        tile(g,{panel.hover==close?309.f:269.f,12,32,32},12,color(0xCCDCF8));
    plus(g,285,28,7,ink);
    arrow(g,323,31,0,5,ink);
    for(int i=0;i<pageSize;i++){
        auto r=m.cell(i);
        int idx=panel.page*pageSize+i;
        const bool empty=idx==int(b.files.size());
        if(idx>int(b.files.size()))break;
        if(panel.source>=0 && panel.target==idx){
            tile(g,r,14,color(0xC5DEFF));
            tile(g,{r.X+(panel.source<idx?79.f:0.f),r.Y+6,3,72},1.5f,accent);
        }else if(panel.source==idx)tile(g,r,14,color(0xDDE8F9));
        else if(panel.hover==(empty?add:idx)) tile(g,r,14,color(0xFFFFFF,222));
        if(empty){
            tile(g,{r.X+17,r.Y+7,48,48},14,color(0xD9E7FC));
            plus(g,r.X+41,r.Y+31,9,accent);
        } else icon(g,b.files[idx],r.X+14,r.Y+4,54);
        text(g,empty?L"添加":label(b.files[idx]),{r.X+2,r.Y+57,78,24},12,empty?accent:ink);
    }
    if(b.files.empty()){
        text(g,L"拖入个人桌面快捷方式即可收纳",{15,142,324,33},15,ink,true);
        text(g,L"文件与文件夹也可拖入，右键可还原",{15,176,324,29},13,muted);
    }
    if(panel.source>=0){
        text(g,panel.target>=0?L"松开移至第 "+to_wstring(panel.target+1)+L" 项  ·  滚轮翻页":L"拖到目标格  ·  Esc 取消",{15,316,324,36},13,accent);
    }else if(panel.pages()>1){
        if(panel.page>0) arrow(g,33,334,-5,0,panel.hover==prev?accent:ink);
        if(panel.page+1<panel.pages()) arrow(g,321,334,5,0,panel.hover==next?accent:ink);
        text(g,to_wstring(panel.page+1)+L"  /  "+to_wstring(panel.pages()),{75,316,204,36},13,muted);
    }else text(g,L"拖动排序  ·  右键管理",{58,316,238,36},12,muted);
}
void render(Box& b,bool open,Surface& s,const Metrics& m){
    Bitmap bmp(s.w,s.h,s.w*4,PixelFormat32bppPARGB,(BYTE*)s.bits);
    Graphics g(&bmp);
    g.Clear(Color(0,0,0,0));
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.ScaleTransform(m.scale,m.scale);
    if(open) expanded(g,b,m);else collapsed(g,b,m);
}
void draw(Box& b,bool open=false){
    HWND h=open?panel.window:b.window;
    if(!h) return;
    Metrics m(b,open,GetDpiForWindow(h));
    Surface s(m.width(),m.height());
    if(!s.bits)return;
    render(b,open,s,m);
    s.present(h);
}
}

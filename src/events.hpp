#pragma once
ULONG_PTR gdiplusToken=0;
HWND tip=nullptr;
TOOLINFOW tool{sizeof(tool)};
wstring hint;
void hideHint(){
    if(tip && !hint.empty()){
        SendMessageW(tip,TTM_TRACKACTIVATE,FALSE,LPARAM(&tool));
        hint.clear();
    }
}
void showHint(const wstring& text){
    if(!tip || text.empty())return;
    hint=text;
    tool.lpszText=hint.data();
    POINT p{};
    GetCursorPos(&p);
    SendMessageW(tip,TTM_UPDATETIPTEXTW,0,LPARAM(&tool));
    SendMessageW(tip,TTM_TRACKPOSITION,0,MAKELPARAM(p.x+12,p.y+20));
    SendMessageW(tip,TTM_TRACKACTIVATE,TRUE,LPARAM(&tool));
}
void installTray(){
    tray.cbSize=sizeof(tray);
    tray.hWnd=controller;
    tray.uID=1;
    tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
    tray.uCallbackMessage=trayMsg;
    tray.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));
    wcscpy_s(tray.szTip,L"胶囊桌面 · 单击显示，右键管理");
    Shell_NotifyIconW(NIM_ADD,&tray);
}
void CALLBACK foreground(HWINEVENTHOOK,DWORD,HWND h,LONG,LONG,DWORD,DWORD) {
    if(!h || modal || h==controller || h==panel.window)return;
    wchar_t cls[80]{};
    GetClassNameW(h,cls,80);
    if(!wcscmp(cls,L"Progman") || !wcscmp(cls,L"WorkerW")) {
        if(panel.window && GetForegroundWindow()!=panel.window)dismiss();
        reveal(true);
    }
    else if(raised && wcscmp(cls,L"Shell_TrayWnd") && wcscmp(cls,L"#32768")) reveal(false);
}
struct Drag {
    HWND h=nullptr;
    POINT start{},origin{};
    int hit=ui::none;
    bool moving=false;
} drag;
int dropIndex(Box& b,HWND h,POINT p){
    Metrics m(b,true,GetDpiForWindow(h));
    float x=p.x/m.scale,y=p.y/m.scale;
    if(x<13 || x>=341 || y<53 || y>=317 || b.files.empty())return ui::none;
    return std::min(int(b.files.size())-1,panel.page*ui::pageSize+int((y-53)/88)*4+int((x-13)/82));
}
bool reorder(Box& b,int from,int to){
    auto& v=b.files;
    if(from<0 || to<0 || from>=int(v.size()) || to>=int(v.size()) || from==to)return true;
    auto before=v;
    if(from<to)std::rotate(v.begin()+from,v.begin()+from+1,v.begin()+to+1);
    else std::rotate(v.begin()+to,v.begin()+from,v.begin()+from+1);
    if(save())return true;
    v.swap(before);return false;
}
void iconsReady(LPARAM lp) {
    vector<wstring> updated;
    do {
        wstring path;
        if(icons::receive(lp,path))updated.push_back(std::move(path));
        MSG msg{};
        if(!PeekMessageW(&msg,controller,icons::done,icons::done,PM_REMOVE)) break;
        lp=msg.lParam;
    }while(true);
    auto affected=[&](const Box& b,int start,int n){
        for(int i=start;i<int(b.files.size()) && i<start+n;++i)
            if(std::find(updated.begin(),updated.end(),b.files[i])!=updated.end())return true;
        return false;
    };
    for(auto& b:boxes) if(affected(*b,0,b->slots()+4))draw(*b);
    if(panel.box && affected(*panel.box,panel.page*ui::pageSize,ui::pageSize))draw(*panel.box,true);
}
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_NCCREATE)SetWindowLongPtrW(h,GWLP_USERDATA,LONG_PTR(((CREATESTRUCTW*)lp)->lpCreateParams));
    auto* b=reinterpret_cast<Box*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(!b) {
        if(taskbarCreated && msg==taskbarCreated){installTray();reveal(false);return 0;}
        switch(msg){
            case icons::done:iconsReady(lp);return 0;
            case intakeMsg:
                if(!reports.empty()){
                    auto report=std::move(reports.front());reports.pop_front();
                    notices(report);
                }
                return 0;
            case trayMsg:
                if(lp==WM_LBUTTONUP)reveal(true);
                if(lp==WM_RBUTTONUP){POINT p;GetCursorPos(&p);menu(nullptr,-1,p);}
                return 0;
            case revealMsg:reveal(true);return 0;
            case dismissMsg:
                if(!modal && panel.window==HWND(wp) && GetForegroundWindow()!=panel.window)dismiss();
                return 0;
            case WM_DISPLAYCHANGE:case WM_SETTINGCHANGE:
                for(auto& box:boxes)if(box->window)place(*box);
                return 0;
            case WM_CLOSE:PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(h,msg,wp,lp);
    }
    bool open=panel.window==h;
    auto hit=[&](){return Metrics(*b,open,GetDpiForWindow(h)).hit(*b,{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});};
    int& hover=open?panel.hover:b->hover;
    switch(msg) {
        case WM_CLOSE:if(open && !modal)dismiss();return 0;
        case WM_DESTROY:
            if(drag.h==h)drag={};
            hideHint();RevokeDragDrop(h);return 0;
        case WM_ACTIVATE:
            if(open && LOWORD(wp)==WA_INACTIVE && !modal)PostMessageW(controller,dismissMsg,WPARAM(h),0);
            return 0;
        case WM_DPICHANGED:
            if(h==b->window && !drag.moving){
                auto* rect=reinterpret_cast<RECT*>(lp);b->x=rect->left;b->y=rect->top;
                place(*b);
            }else if(open)draw(*b,true);
            return 0;
        case WM_KEYDOWN:
            if(open){
                if(modal)return 0;
                if(wp==VK_ESCAPE && drag.h==h){ReleaseCapture();return 0;}
                if(wp==VK_ESCAPE)dismiss();
                else if(wp==VK_LEFT || wp==VK_PRIOR)turn(-1);
                else if(wp==VK_RIGHT || wp==VK_NEXT)turn(1);
                else if(wp==VK_RETURN && hover>=0 && !drag.h)activate(*b,hover);
            }
            return 0;
        case WM_MOUSEWHEEL:
            hideHint();
            if(open){
                turn(GET_WHEEL_DELTA_WPARAM(wp)>0?-1:1);
                if(panel.source>=0){
                    POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                    ScreenToClient(h,&pt);panel.target=dropIndex(*b,h,pt);draw(*b,true);
                }
            }
            return 0;
        case WM_MOUSEHOVER:
            if(!modal && !drag.h){
                if(hover>=0 && hover<int(b->files.size()))showHint(b->files[hover]);
                if(hover==ui::more)showHint(L"展开 · "+to_wstring(b->files.size())+L" 项");
                if(hover==ui::add)showHint(L"添加文件或快捷方式");
            }
            return 0;
        case WM_LBUTTONDOWN:{
            if(modal)return 0;
            hideHint();
            POINT pt{};GetCursorPos(&pt);
            if(open)pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            drag={h,pt,{b->x,b->y},hit(),false};
            SetCapture(h);
            return 0;
        }
        case WM_CAPTURECHANGED:
            if(drag.h==h){
                drag={};
                if(!open)place(*b);
                else {panel.source=panel.target=ui::none;draw(*b,true);}
            }
            return 0;
        case WM_LBUTTONUP:
            if(drag.h==h){
                auto d=drag;drag={};ReleaseCapture();
                if(d.moving && open){
                    int dest=dropIndex(*b,h,{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
                    panel.source=panel.target=hover=ui::none;
                    if(!reorder(*b,d.hit,dest))message(L"无法保存排序，已恢复原顺序。",MB_ICONWARNING);
                    draw(*b);draw(*b,true);
                }
                else if(d.moving){place(*b);persist();}
                else if(d.hit==hit())activate(*b,d.hit);
            }
            return 0;
        case WM_MOUSEMOVE:{
            if(open && drag.h==h && drag.hit>=0 && (wp&MK_LBUTTON)){
                POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                if(!drag.moving && (abs(pt.x-drag.start.x)>=GetSystemMetrics(SM_CXDRAG) ||
                    abs(pt.y-drag.start.y)>=GetSystemMetrics(SM_CYDRAG))){
                    drag.moving=true;panel.source=drag.hit;hover=ui::none;
                }
                if(drag.moving){
                    int dest=dropIndex(*b,h,pt);
                    if(dest!=panel.target){panel.target=dest;draw(*b,true);}
                    SetCursor(LoadCursorW(nullptr,dest>=0?IDC_SIZEALL:IDC_NO));
                }
                return 0;
            }
            if(!open && drag.h==h && (wp&MK_LBUTTON)){
                POINT pt{};GetCursorPos(&pt);
                int dx=pt.x-drag.start.x,dy=pt.y-drag.start.y;
                if(!drag.moving && (abs(dx)>=GetSystemMetrics(SM_CXDRAG) || abs(dy)>=GetSystemMetrics(SM_CYDRAG))){
                    dismiss();drag.moving=true;raised=true;
                }
                if(drag.moving){
                    b->x=drag.origin.x+dx;b->y=drag.origin.y+dy;
                    SetWindowPos(h,HWND_TOP,b->x,b->y,0,0,SWP_NOACTIVATE|SWP_NOSIZE);
                }
                return 0;
            }
            int id=hit();
            if(id!=hover){
                hideHint();
                TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE|TME_HOVER,h,480};TrackMouseEvent(&track);
                hover=id;draw(*b,open);
            }
            if(id!=ui::none)SetCursor(LoadCursorW(nullptr,IDC_HAND));
            return 0;
        }
        case WM_MOUSELEAVE:
            hideHint();
            if(hover!=ui::none){hover=ui::none;draw(*b,open);}
            return 0;
        case WM_RBUTTONUP:{
            if(drag.h==h){ReleaseCapture();return 0;}
            hideHint();
            POINT p{};GetCursorPos(&p);
            menu(b,hit(),p);
            return 0;
        }
    }
    return DefWindowProcW(h,msg,wp,lp);
}
bool init(HINSTANCE inst){
    instance=inst;
    if(FAILED(OleInitialize(nullptr)))return false;
    Gdiplus::GdiplusStartupInput input;
    if(Gdiplus::GdiplusStartup(&gdiplusToken,&input,nullptr)!=Gdiplus::Ok)return false;
    WNDCLASSW wc{};
    wc.lpfnWndProc=proc;wc.hInstance=inst;wc.lpszClassName=windowClass;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=LoadIconW(inst,MAKEINTRESOURCEW(1));
    if(!RegisterClassW(&wc))return false;
    controller=CreateWindowExW(WS_EX_TOOLWINDOW,windowClass,title,WS_POPUP,0,0,0,0,nullptr,nullptr,inst,nullptr);
    if(!controller)return false;
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_WIN95_CLASSES};
    InitCommonControlsEx(&ic);
    tip=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,TOOLTIPS_CLASSW,nullptr,
        WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,
        controller,nullptr,inst,nullptr);
    if(tip){
        tool.hwnd=controller;tool.uId=1;tool.uFlags=TTF_TRACK;
        tool.lpszText=const_cast<LPWSTR>(L"");
        SendMessageW(tip,TTM_ADDTOOLW,0,LPARAM(&tool));
        SendMessageW(tip,TTM_SETMAXTIPWIDTH,0,480);
    }
    icons::start(controller);
    return true;
}
void shutdownApp(){
    dismiss();
    for(auto& b:boxes)if(b->window)DestroyWindow(b->window);
    icons::stop();
    DestroyWindow(controller);
    Gdiplus::GdiplusShutdown(gdiplusToken);
    OleUninitialize();
}

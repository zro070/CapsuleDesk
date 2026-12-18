#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include <deque>
#include <map>
#include <cmath>
#include <cstdio>
#include <gdiplus.h>
#include "model.hpp"
#include "storage.hpp"
#include "shortcuts.hpp"
#include "icons.hpp"
#include "paint.hpp"

using ui::panel;
using ui::draw;
using ui::Metrics;
constexpr wchar_t windowClass[]=L"CapsuleDesk.Widget.1", title[]=L"胶囊桌面";
constexpr UINT trayMsg=WM_APP+1, revealMsg=WM_APP+2, dismissMsg=WM_APP+3;
HINSTANCE instance;
HWND controller;
UINT taskbarCreated;
NOTIFYICONDATAW tray{};
int modal=0;
struct Modal { Modal(){++modal;} ~Modal(){--modal;} };
int message(const wstring& s,UINT flags=MB_OK|MB_ICONINFORMATION) {
    Modal guard;
    return MessageBoxW(nullptr,s.c_str(),title,flags|MB_SETFOREGROUND);
}
void persist() {
    if (!save()) message(L"无法保存布局，请检查目录权限和磁盘空间。\n"+config,MB_ICONERROR);
}
RECT workArea(int x,int y){
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint({x,y},MONITOR_DEFAULTTONEAREST),&mi);
    return mi.rcWork;
}
void fit(int& x,int& y,int w,int h){
    auto area=workArea(x+w/2,y+h/2);
    x=std::clamp(x,int(area.left),int(std::max(area.left,area.right-w)));
    y=std::clamp(y,int(area.top),int(std::max(area.top,area.bottom-h)));
}
void place(Box& b){
    Metrics m(b,false,GetDpiForWindow(b.window));
    fit(b.x,b.y,m.width(),m.height());
    SetWindowPos(b.window,nullptr,b.x,b.y,m.width(),m.height(),SWP_NOACTIVATE|SWP_NOZORDER);
    draw(b);
}
void refresh(){
    for(auto& b:boxes) draw(*b);
    if(panel.box) {
        panel.page=std::min(panel.page,panel.pages()-1);
        draw(*panel.box,true);
    }
}
#include "intake.hpp"

class DropTarget final: public IDropTarget {
    LONG refs=1;
    Box& box;
    FORMATETC fmt{CF_HDROP,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL};
    bool allowed=false;
public:
    explicit DropTarget(Box& b):box(b){}
    ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&refs);}
    ULONG STDMETHODCALLTYPE Release() override{LONG r=InterlockedDecrement(&refs);if(!r)delete this;return r;}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** out) override {
        if(!out) return E_POINTER;
        if(iid==IID_IUnknown || iid==IID_IDropTarget) {*out=this;AddRef();return S_OK;}
        *out=nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* obj,DWORD,POINTL,DWORD* effect) override {
        allowed=!modal && obj->QueryGetData(&fmt)==S_OK;
        return DragOver(0,{},effect);
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD,POINTL,DWORD* e) override {
        *e=allowed?(*e&DROPEFFECT_LINK?DROPEFFECT_LINK:*e&DROPEFFECT_COPY):DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override{allowed=false;return S_OK;}
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* obj,DWORD,POINTL,DWORD* effect) override {
        if(modal){*effect=DROPEFFECT_NONE;return S_OK;}
        DragOver(0,{},effect);
        STGMEDIUM data{};
        if(*effect && SUCCEEDED(obj->GetData(&fmt,&data))) {
            HDROP drop=HDROP(data.hGlobal);
            UINT n=DragQueryFileW(drop,0xffffffff,nullptr,0);
            vector<wstring> files;
            for(UINT i=0;i<n;++i) {
                wstring path(DragQueryFileW(drop,i,nullptr,0)+1,0);
                path.resize(DragQueryFileW(drop,i,path.data(),UINT(path.size())));
                if(!path.empty())files.push_back(std::move(path));
            }
            ReleaseStgMedium(&data);
            if(!import(box,files))*effect=DROPEFFECT_NONE;
        } else *effect=DROPEFFECT_NONE;
        return S_OK;
    }
};
HWND makeWindow(Box& b,bool open){
    DWORD ex=WS_EX_TOOLWINDOW|WS_EX_LAYERED|(open?0:WS_EX_NOACTIVATE);
    HWND h=CreateWindowExW(ex,windowClass,b.name.c_str(),WS_POPUP,b.x,b.y,1,1,nullptr,nullptr,instance,&b);
    if(h){
        auto drop=new DropTarget(b);
        HRESULT hr=RegisterDragDrop(h,drop);
        drop->Release();
        if(FAILED(hr)) message(L"拖入功能不可用，可用右键菜单添加。",MB_ICONWARNING);
    }
    return h;
}
void dismiss(){
    if(panel.window){
        auto h=panel.window;
        panel={};
        DestroyWindow(h);
    }
}
void expand(Box& b){
    if(panel.box==&b){dismiss();return;}
    dismiss();
    panel.window=makeWindow(b,true);
    if(!panel.window)return;
    panel.box=&b;
    Metrics m(b,true,GetDpiForWindow(panel.window));
    RECT r{};GetWindowRect(b.window,&r);
    int x=(r.left+r.right-m.width())/2,y=r.bottom;
    auto area=workArea(b.x,b.y);
    if(y+m.height()>area.bottom) y=r.top-m.height();
    fit(x,y,m.width(),m.height());
    SetWindowPos(panel.window,HWND_TOP,x,y,m.width(),m.height(),SWP_NOACTIVATE);
    draw(b,true);
#ifndef CAPSULE_TEST
    ShowWindow(panel.window,SW_SHOW);
    SetForegroundWindow(panel.window);
    SetFocus(panel.window);
#endif
}
void turn(int delta) {
    if(!panel.box)return;
    int p=std::clamp(panel.page+delta,0,panel.pages()-1);
    if(p!=panel.page){panel.page=p;panel.hover=panel.target=ui::none;draw(*panel.box,true);}
}
// Place a normal, non-activating window immediately above the desktop icons.
// Explorer may host SHELLDLL_DefView in Progman or in a separate WorkerW.
HWND desktopOrder(HWND widget){
    HWND desktopHost=GetShellWindow();
    if(!FindWindowExW(desktopHost,nullptr,L"SHELLDLL_DefView",nullptr)){
        HWND worker=nullptr;
        while((worker=FindWindowExW(nullptr,worker,L"WorkerW",nullptr))){
            if(FindWindowExW(worker,nullptr,L"SHELLDLL_DefView",nullptr)){
                desktopHost=worker;break;
            }
        }
    }
    if(!desktopHost)return HWND_BOTTOM;
    HWND previous=GetWindow(desktopHost,GW_HWNDPREV);
    if(previous==widget)previous=GetWindow(previous,GW_HWNDPREV);
    if(!previous || (GetWindowLongPtrW(previous,GWL_EXSTYLE)&WS_EX_TOPMOST))return HWND_TOP;
    return previous;
}
void showBox(Box& b) {
    b.window=makeWindow(b,false);
    if(!b.window){message(L"无法创建收纳盒。",MB_ICONERROR);return;}
    place(b);
    SetWindowPos(b.window,desktopOrder(b.window),0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOOWNERZORDER);
}
INT_PTR CALLBACK nameProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    auto* b=reinterpret_cast<Box*>(GetWindowLongPtrW(h,DWLP_USER));
    if(msg==WM_INITDIALOG){
        SetWindowLongPtrW(h,DWLP_USER,lp);
        b=reinterpret_cast<Box*>(lp);
        SendDlgItemMessageW(h,102,EM_SETLIMITTEXT,30,0);
        SetDlgItemTextW(h,102,b->name.c_str());
        SendDlgItemMessageW(h,102,EM_SETSEL,0,-1);
        return TRUE;
    }
    if(msg==WM_COMMAND){
        if(LOWORD(wp)==IDOK){
            wchar_t text[32]{};
            GetDlgItemTextW(h,102,text,32);
            StrTrimW(text,L" \t");
            if(!*text || wcspbrk(text,L"\t\r\n"))return TRUE;
            b->name=text;
            EndDialog(h,IDOK);
            return TRUE;
        }
        if(LOWORD(wp)==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}
    }
    return FALSE;
}
bool renameBox(Box& b){
    Modal guard;
    return DialogBoxParamW(instance,MAKEINTRESOURCEW(101),nullptr,nameProc,LPARAM(&b))==IDOK;
}
void newBox(bool first){
    auto ptr=std::make_unique<Box>();
    auto& b=*ptr;
    if(!first) {
        b.name=L"收纳盒 "+to_wstring(boxes.size()+1);
        if(!renameBox(b))return;
    }
    RECT area=workArea(0,0);
    int unit=MulDiv(100,GetDpiForSystem(),96);
    int dx=unit*225/100,dy=unit*114/100;
    b.x=area.right-dx-unit/4;b.y=area.top+unit/4;
    for(int x=b.x;x>=area.left;x-=dx) {
        bool found=false;
        for(int y=area.top+unit/4;y+dy<=area.bottom;y+=dy){
            RECT r{LONG(x),LONG(y),LONG(x+dx-5),LONG(y+dy-5)};
            bool available=true;
            for(auto& other:boxes){
                RECT old{},overlap{};
                GetWindowRect(other->window,&old);
                if(IntersectRect(&overlap,&old,&r)){available=false;break;}
            }
            if(available){b.x=x;b.y=y;found=true;break;}
        }
        if(found)break;
    }
    boxes.push_back(std::move(ptr));
    showBox(b);
    persist();
}
void pick(Box& b,bool folder=false){
    Modal guard;
    IFileOpenDialog* dlg=nullptr;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg))))return;
    DWORD opts=0;dlg->GetOptions(&opts);
    dlg->SetOptions(opts|FOS_ALLOWMULTISELECT|FOS_FORCEFILESYSTEM|FOS_NODEREFERENCELINKS|(folder?DWORD(FOS_PICKFOLDERS):0u));
    dlg->SetTitle(settings.moveDesktop?L"收纳项目 · 个人桌面同盘移入，其他位置复制":L"收纳项目 · 保留个人桌面原件");
    vector<wstring> paths;
    IShellItemArray* arr=nullptr;
    if(SUCCEEDED(dlg->Show(nullptr)) && SUCCEEDED(dlg->GetResults(&arr))){
        DWORD n=0;arr->GetCount(&n);
        for(DWORD i=0;i<n;++i){
            IShellItem* item=nullptr;
            if(SUCCEEDED(arr->GetItemAt(i,&item))){
                PWSTR name=nullptr;
                if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&name))){
                    paths.emplace_back(name);CoTaskMemFree(name);
                }
                item->Release();
            }
        }
        arr->Release();
    }
    dlg->Release();
    import(b,paths);
}
bool launch(const wstring& path){
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask=SEE_MASK_FLAG_NO_UI|SEE_MASK_NOASYNC;
    info.lpFile=path.c_str();
    info.nShow=SW_SHOWNORMAL;
    return ShellExecuteExW(&info);
}
void activate(Box& b,int hit) {
    if(hit==ui::more) expand(b);
    else if(hit==ui::prev || hit==ui::next) turn(hit==ui::prev?-1:1);
    else if(hit==ui::close) dismiss();
    else if(hit==ui::add){dismiss();pick(b);}
    else if(hit>=0 && hit<int(b.files.size())){
        wstring path=b.files[hit];
        dismiss();
        if(!launch(path)){
            wstring reason=links::shortcut(path)?
                L"快捷方式或目标无法打开。请检查对应程序是否还在。若旧版原件已删除，请从回收站还原或重新创建，再拖入盒中。":
                L"无法打开，请检查路径和默认应用。";
            message(reason+L"\n"+path,MB_ICONWARNING);
        }
    }
}
#include "menu.hpp"
#include "events.hpp"

#ifndef CAPSULE_TEST
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,PWSTR,int) {
    HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\CapsuleDesk.1");
    if(mutex && GetLastError()==ERROR_ALREADY_EXISTS){
        HWND h=FindWindowW(windowClass,title);
        if(h && GetPropW(h,L"CapsuleDesk.1.2"))PostMessageW(h,revealMsg,0,0);
        else message(L"另一个版本正在运行或正在启动。\n请先右键任务栏通知区域的胶囊图标，选择「退出胶囊桌面」，再启动 1.2 版。");
        CloseHandle(mutex);return 0;
    }
    if(!init(inst))return 1;
    SetPropW(controller,L"CapsuleDesk.1.2",HANDLE(1));
    desktop=known(FOLDERID_Desktop);
    links::shared=known(FOLDERID_PublicDesktop);
    wstring dir=known(FOLDERID_LocalAppData);
    if(dir.empty())return 1;
    dir+=L"\\CapsuleDesk";
    if(!CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS){
        message(L"无法创建配置目录。\n"+dir,MB_ICONERROR);return 1;
    }
    config=dir+L"\\layout.txt";
    if(!load()){message(L"读取布局失败。为保护原配置，程序已停止。\n"+config,MB_ICONERROR);return 1;}
    if(boxes.empty()) newBox(true);
    else {
        for(auto& b:boxes)showBox(*b);
    }
    installTray();
    if(hasLegacyItems())notifyUser(L"旧版项目仍引用原路径。右键托盘图标，选择「收纳旧版项目」以保存独立内容。");
    auto hook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,foreground,0,0,WINEVENT_OUTOFCONTEXT);
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    if(hook)UnhookWinEvent(hook);
    Shell_NotifyIconW(NIM_DELETE,&tray);
    shutdownApp();
    if(mutex)CloseHandle(mutex);
    return 0;
}
#else
#include "../tests/smoke.hpp"
#endif

#include <cassert>
#include <psapi.h>
#include <cstdlib>
wstring scratch;
void writeTest(const wstring& file) {
    HANDLE h=CreateFileW(file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    assert(h!=INVALID_HANDLE_VALUE);
    CloseHandle(h);
}
void pump(DWORD ms) {
    ULONGLONG stop=GetTickCount64()+ms;
    while(GetTickCount64()<stop){
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){
            TranslateMessage(&m);DispatchMessageW(&m);
            if(GetTickCount64()>=stop) return;
        }
        auto now=GetTickCount64();
        if(now<stop)MsgWaitForMultipleObjectsEx(0,nullptr,DWORD(stop-now),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
}
double cpu(){
    FILETIME start,end,k,u;
    GetProcessTimes(GetCurrentProcess(),&start,&end,&k,&u);
    return (k.dwLowDateTime+u.dwLowDateTime)/10000.;
}
void stats(const char* name){
    PROCESS_MEMORY_COUNTERS_EX c{};
    assert(GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&c,sizeof(c)));
    printf("%s: working set %.2f MiB, private commit %.2f MiB, GDI %lu, cache %zu\n",name,
        c.WorkingSetSize/1048576.,c.PrivateUsage/1048576.,GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS),icons::cache.size());
}
void snapshot(Box& b,bool open,const wchar_t* name){
    Metrics m(b,open,192);
    ui::Surface s(m.width(),m.height());
    ui::render(b,open,s,m);
    Gdiplus::Bitmap bmp(s.w,s.h,s.w*4,PixelFormat32bppPARGB,(BYTE*)s.bits);
    CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    assert(bmp.Save(name,&png,nullptr)==Gdiplus::Ok);
}
void fakeDrop(Box& b,const wstring& file){
    PIDLIST_ABSOLUTE pidl=ILCreateFromPathW(file.c_str());
    assert(pidl);
    IShellFolder* folder=nullptr;
    PCUITEMID_CHILD child=nullptr;
    assert(SUCCEEDED(SHBindToParent(pidl,IID_PPV_ARGS(&folder),&child)));
    IDataObject* data=nullptr;
    assert(SUCCEEDED(folder->GetUIObjectOf(nullptr,1,&child,IID_IDataObject,nullptr,(void**)&data)));
    auto* target=new DropTarget(b);
    DWORD effect=DROPEFFECT_LINK|DROPEFFECT_MOVE|DROPEFFECT_COPY;
    target->DragEnter(data,0,{},&effect);
    target->Drop(data,0,{},&effect);
    assert(effect==DROPEFFECT_LINK);
    target->Release();data->Release();folder->Release();ILFree(pidl);
}
void click(HWND window,int x,int y){
    UINT dpi=GetDpiForWindow(window);
    LPARAM pt=MAKELPARAM(MulDiv(x,dpi,96),MulDiv(y,dpi,96));
    SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,pt);
    SendMessageW(window,WM_LBUTTONUP,0,pt);
}
#include "transactions.hpp"
#include "managed.hpp"
int main(int argc,char** argv){
    setbuf(stdout,nullptr);
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr,path,MAX_PATH);
    if(same(base(path),L"LaunchProbe.exe")){
        assert(argc==2 && !strcmp(argv[1],"--probe"));
        wchar_t cwd[MAX_PATH]{};
        GetCurrentDirectoryW(MAX_PATH,cwd);
        assert(same(cwd,parentDir(path)));
        writeTest(parentDir(path)+L"\\success");return 0;
    }
    assert(init(GetModuleHandleW(nullptr)));
    scratch=parentDir(path)+L"\\test-"+to_wstring(GetTickCount64());
    assert(CreateDirectoryW(scratch.c_str(),nullptr));
    desktop=scratch;
    config=scratch+L"\\settings\\layout.txt";
    assert(CreateDirectoryW(parentDir(config).c_str(),nullptr));
    auto p=scratch+L"\\测试 文件.txt";
    writeTest(p);
    boxes.emplace_back(std::make_unique<Box>());
    fakeDrop(*boxes.front(),p);
    assert(boxes.front()->files.size()==1 && storage::managed(boxes.front()->files.front()));
    assert(!PathFileExistsW(p.c_str()) && links::removeEntries(*boxes.front(),{boxes.front()->files.front()},true));
    assert(PathFileExistsW(p.c_str()));
    boxes.front()->add(p);
    assert(!boxes.front()->add(p));
    boxes.front()->name=L"资料 1";
    assert(save() && load());
    assert(boxes.front()->name==L"资料 1" && boxes.front()->files.front()==p);
    puts("PASS: OLE drop, Unicode persistence, duplicate rejection, desktop restore");
    fileTests();
    boxes.front()->files.clear();
    snapshot(*boxes.front(),false,L"build\\empty.png");
    auto exe=scratch+L"\\LaunchProbe.exe";
    assert(CopyFileW(path,exe.c_str(),TRUE));
    IShellLinkW* link=nullptr;
    assert(SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))));
    link->SetPath(exe.c_str());
    assert(SUCCEEDED(link->SetArguments(L"--probe")));
    assert(SUCCEEDED(link->SetWorkingDirectory(scratch.c_str())));
    IPersistFile* pf=nullptr;
    assert(SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&pf))));
    auto lnk=scratch+L"\\程序.lnk";
    assert(SUCCEEDED(pf->Save(lnk.c_str(),TRUE)));
    pf->Release();link->Release();
    fakeDrop(*boxes.front(),lnk);
    assert(reports.empty());
    assert(!PathFileExistsW(lnk.c_str()));
    auto managed=boxes.front()->files.at(0);
    assert(links::owned(managed)==links::Kind::personal && PathFileExistsW(managed.c_str()));
    assert(load() && boxes.front()->files.at(0)==managed);
    auto& b=*boxes.front();
    assert(Metrics(b,false,168).hit(b,{72,76})==0);
    assert(Metrics(b,false,168).hit(b,{304,76})==ui::more);
    b.window=makeWindow(b,false);assert(b.window);
    place(b);
    assert(desktopOrder(b.window)!=b.window);
    click(b.window,43,43);
    for(int i=0;i<60 && !PathFileExistsW((scratch+L"\\success").c_str());++i)pump(50);
    assert(PathFileExistsW((scratch+L"\\success").c_str()));
    icons::clear();
    puts("PASS: drag .lnk -> desktop source removed -> reload -> click launched target");
    transactionTests(b,managed);
    b.name=L"常用工具";b.files.clear();
    for(auto file:{L"notepad",L"calc",L"cmd",L"control",L"mstsc",L"taskmgr",L"magnify",L"cleanmgr",L"mmc",L"perfmon",L"charmap",L"msinfo32",L"winver"}){
        b.add(wstring(L"C:\\Windows\\System32\\")+file+L".exe");
    }
    place(b);
    RECT rect{};GetWindowRect(b.window,&rect);
    assert(rect.right-rect.left==Metrics(b,false,GetDpiForWindow(b.window)).width());
    pump(1500);
    assert(icons::cache.size()==6);
    stats("1 strip, 13 entries");
    snapshot(b,false,L"build\\strip.png");
    click(b.window,175,43);
    assert(panel.box==&b);
    SendMessageW(panel.window,WM_KEYDOWN,VK_ESCAPE,0);
    assert(!panel.window);
    b.rows=3;
    assert(Metrics(b,false,96).hit(b,{174,184})==ui::more);
    place(b);
    click(b.window,175,175);
    assert(panel.box==&b);
    pump(1200);
    assert(panel.pages()==2 && icons::cache.size()==12);
    for(auto& i:icons::cache)assert(i.second && !i.second->bits.empty());
    snapshot(b,false,L"build\\grid.png");
    snapshot(b,true,L"build\\open.png");
    sortingTests(b);
    SendMessageW(panel.window,WM_MOUSEWHEEL,MAKEWPARAM(0,-120),0);
    assert(panel.page==1 && Metrics(b,true,96).hit(b,{45,98})==12);
    turn(1);assert(panel.page==1);
    click(panel.window,325,28);
    assert(!panel.window);
    puts("PASS: 175% DPI hit tests, lazy loading, dialog, pagination and images");
    vector<wstring> created;
    for(int i=0;i<10;++i){
        if(i)boxes.emplace_back(std::make_unique<Box>());
        auto& group=*boxes.back();
        group.rows=i%2?1:3;
        while(group.files.size()<100){
            auto file=scratch+L"\\"+to_wstring(i)+L"-"+to_wstring(group.files.size())+L".txt";
            writeTest(file);group.add(file);created.push_back(file);
        }
        if(!group.window)group.window=makeWindow(group,false);
        place(group);
    }
    assert(save());
    pump(2400);
    stats("10 boxes, 1000 entries");
    assert(icons::cache.size()==91);
    for(auto& i:icons::cache)assert(i.second);
    double start=cpu();
    pump(5000);
    printf("idle CPU time over 5 s: %.2f ms (blocking wait)\n",cpu()-start);
    stats("after idle");
    shutdownApp();
    assert(load() && boxes.size()==10 && boxes.back()->files.size()==100);
    puts("PASS: persisted 1000 entries");
    for(const auto& file:created)DeleteFileW(file.c_str());
    for(const auto& file:{config,p,exe,lnk,scratch+L"\\success"})DeleteFileW(file.c_str());
    RemoveDirectoryW(archiveDir().c_str());
    RemoveDirectoryW(links::folder(links::Kind::personal).c_str());
    RemoveDirectoryW(links::folder(links::Kind::common).c_str());
    RemoveDirectoryW(links::folder(links::Kind::external).c_str());
    RemoveDirectoryW(links::root().c_str());
    RemoveDirectoryW(storage::root().c_str());
    RemoveDirectoryW(parentDir(config).c_str());
    RemoveDirectoryW(scratch.c_str());
    return 0;
}

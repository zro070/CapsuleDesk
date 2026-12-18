#pragma once
namespace icons {
struct Icon {
    int requested=0;
    HBITMAP bmp=nullptr;
    int w=0,h=0;
    int backing=0;
    vector<BYTE> bits;
    unsigned long long used=0;
    ~Icon(){ if(bmp) DeleteObject(bmp); }
};
struct Job {
    wstring path;
    unsigned generation;
    int size;
    std::unique_ptr<Icon> result;
};

std::map<wstring,std::unique_ptr<Icon>> cache;
std::deque<Job> queue;
SRWLOCK lock=SRWLOCK_INIT;
HANDLE ready=nullptr, thread=nullptr;
HWND target=nullptr;
unsigned generation=0;
unsigned long long sequence=0;
constexpr UINT done=WM_APP+11;
// Keep room for every visible cell. Evicting icons while their neighbours
// are loading would make subsequent repaints request the same icons again.
size_t capacity(){
    size_t n=24;
    for(auto& b:boxes)n+=std::min(b->files.size(),size_t(b->slots()+4));
    return std::max(n,size_t(40));
}

// Round opaque square icons once. Leave transparent Windows silhouettes intact.
void soften(Icon& icon){
    if(icon.bits.empty() || icon.w!=icon.h || icon.w<8)return;
    int solid=0;
    long long brightness=0;
    for(size_t j=0;j<icon.bits.size();j+=4){
        if(icon.bits[j+3]<100)continue;
        ++solid;
        brightness+=icon.bits[j]*1+icon.bits[j+1]*6+icon.bits[j+2]*3;
    }
    if(solid*100<icon.w*icon.h*46)icon.backing=brightness>solid*1720LL?-1:1;
    int n=icon.w;
    if(icon.bits[3]<245 || icon.bits[n*4-1]<245 || icon.bits.back()<245)return;
    float radius=n*.22f;
    for(int y=0;y<radius;y++)for(int x=0;x<radius;x++){
        float a=radius-x-.5f,b=radius-y-.5f;
        float coverage=std::clamp(radius+.5f-std::sqrt(a*a+b*b),0.f,1.f);
        for(int yy:{y,n-1-y})for(int xx:{x,n-1-x})for(int k=0;k<4;++k)
            icon.bits[(yy*n+xx)*4+k]=BYTE(icon.bits[(yy*n+xx)*4+k]*coverage);
    }
}
bool visible(const Icon& i){
    int n=0;
    for(size_t j=3;j<i.bits.size();j+=4)if(i.bits[j]>24)++n;
    return n>std::max(2,i.w*i.h/200);
}
// Drawing against both black and white recovers coverage even for legacy
// icons whose AND mask is valid but whose BGRA alpha bytes are zero.
bool raster(Icon& out,HICON icon,int size){
    if(!icon)return false;
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader={sizeof(BITMAPINFOHEADER),size,-size,1,32,BI_RGB};
    void* pixels=nullptr;
    auto dib=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!dib || !pixels){if(dib)DeleteObject(dib);DeleteDC(dc);return false;}
    auto old=SelectObject(dc,dib);
    auto bytes=static_cast<BYTE*>(pixels);
    int count=size*size*4;
    memset(bytes,0,count);
    bool ok=DrawIconEx(dc,0,0,icon,size,size,0,nullptr,DI_NORMAL);
    GdiFlush();
    vector<BYTE> raw(bytes,bytes+count);
    memset(bytes,255,count);
    ok=ok && DrawIconEx(dc,0,0,icon,size,size,0,nullptr,DI_NORMAL);
    GdiFlush();
    for(int i=0;i<count;i+=4){
        int delta=std::max({0,bytes[i]-raw[i],bytes[i+1]-raw[i+1],bytes[i+2]-raw[i+2]});
        raw[i+3]=BYTE(255-delta);
        for(int j=0;j<3;++j)raw[i+j]=std::min(raw[i+j],raw[i+3]);
    }
    SelectObject(dc,old);DeleteObject(dib);DeleteDC(dc);
    if(!ok)return false;
    out.w=out.h=size;out.bits.swap(raw);
    if(visible(out))return true;
    out.bits.clear();return false;
}
bool resourceIcon(Icon& out,const wchar_t* file,int index,int size){
    wchar_t full[32768]{};
    DWORD n=ExpandEnvironmentStringsW(file,full,32768);
    if(!n || n>32768 || !*full)return false;
    PathUnquoteSpacesW(full);
    if(PathIsRelativeW(full) || PathIsUNCW(full))return false;
    HICON icon=nullptr;
    SHDefExtractIconW(full,index,0,&icon,nullptr,MAKELONG(size,0));
    bool ok=raster(out,icon,size);
    if(icon)DestroyIcon(icon);
    return ok;
}
bool linkIcon(Icon& out,const wstring& path,int size){
    IShellLinkW* link=nullptr;
    if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))))return false;
    IPersistFile* pf=nullptr;
    bool ok=false;
    if(SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&pf)))){
        if(SUCCEEDED(pf->Load(path.c_str(),STGM_READ))){
            wchar_t file[4096]{};
            int index=0;
            if(SUCCEEDED(link->GetIconLocation(file,4096,&index)) && *file)
                ok=resourceIcon(out,file,index,size);
            if(!ok && SUCCEEDED(link->GetPath(file,4096,nullptr,SLGP_RAWPATH)) &&
                !_wcsicmp(PathFindExtensionW(file),L".exe"))ok=resourceIcon(out,file,0,size);
        }
        pf->Release();
    }
    link->Release();
    return ok;
}
std::unique_ptr<Icon> extract(const wstring& path,int size) {
    auto icon=std::make_unique<Icon>();
    icon->requested=size;
    if(!_wcsicmp(PathFindExtensionW(path.c_str()),L".lnk") && linkIcon(*icon,path,size)){
        soften(*icon);return icon;
    }
    IShellItemImageFactory* factory=nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&factory)))) {
        factory->GetImage({size,size},SIIGBF_ICONONLY,&icon->bmp);
        factory->Release();
    }
    BITMAP bm{};
    if(icon->bmp)GetObjectW(icon->bmp,sizeof(bm),&bm);
    if (bm.bmWidth>0 && bm.bmHeight>0 && bm.bmWidth<=512 && bm.bmHeight<=512) {
        icon->w=bm.bmWidth;
        icon->h=bm.bmHeight;
        BITMAPINFO bi{};
        bi.bmiHeader={sizeof(BITMAPINFOHEADER),icon->w,-icon->h,1,32,BI_RGB};
        icon->bits.resize(icon->w*icon->h*4);
        HDC dc=GetDC(nullptr);
        if (!GetDIBits(dc,icon->bmp,0,icon->h,icon->bits.data(),&bi,DIB_RGB_COLORS))
            icon->bits.clear();
        ReleaseDC(nullptr,dc);
    }
    if(icon->bmp)DeleteObject(icon->bmp);
    icon->bmp=nullptr;
    if(!visible(*icon)){
        icon->bits.clear();
        SHFILEINFOW info{};
        if(SHGetFileInfoW(path.c_str(),0,&info,sizeof(info),SHGFI_ICON|SHGFI_LARGEICON) && info.hIcon){
            raster(*icon,info.hIcon,size);
            DestroyIcon(info.hIcon);
        }
    }
    soften(*icon);
    return icon;
}
DWORD WINAPI worker(void*) {
    HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    for (;;) {
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            if (msg.message==WM_QUIT) {if(SUCCEEDED(init)) CoUninitialize(); return 0;}
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        AcquireSRWLockExclusive(&lock);
        bool idle=queue.empty();
        Job job{};
        if (!idle) {job=std::move(queue.front()); queue.pop_front();}
        ReleaseSRWLockExclusive(&lock);
        if (idle) {MsgWaitForMultipleObjects(1,&ready,FALSE,INFINITE,QS_ALLINPUT);continue;}
        job.result=extract(job.path,job.size);
        if(job.result->bits.empty() && links::shortcut(job.path)){
            Sleep(100);
            job.result=extract(job.path,job.size);
        }
        auto* result=new Job(std::move(job));
        if (!PostMessageW(target,done,0,LPARAM(result))) delete result;
    }
}
void start(HWND h) {
    target=h;
    ready=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if (ready) thread=CreateThread(nullptr,0,worker,nullptr,0,nullptr);
}
void stop(){
    if(thread) {
        PostThreadMessageW(GetThreadId(thread),WM_QUIT,0,0);
        SetEvent(ready);
        if (WaitForSingleObject(thread,800)!=WAIT_OBJECT_0) ExitProcess(0);
        CloseHandle(thread);
    }
    if(ready) CloseHandle(ready);
    MSG msg{};
    while(PeekMessageW(&msg,target,done,done,PM_REMOVE)) delete reinterpret_cast<Job*>(msg.lParam);
    cache.clear();
}
void clear(){
    ++generation;
    cache.clear();
    AcquireSRWLockExclusive(&lock);
    queue.clear();
    ReleaseSRWLockExclusive(&lock);
}
void retryMissing(){
    for(auto it=cache.begin();it!=cache.end();){
        if(it->second && it->second->bits.empty())it=cache.erase(it);
        else ++it;
    }
}
Icon* get(const wstring& path,bool mini){
    auto [it,inserted]=cache.try_emplace(path);
    const int size=mini?48:96;
    if (inserted || (it->second && it->second->requested<size)) {
        it->second.reset();
        if (!thread) it->second=extract(path,size);
        else {
            AcquireSRWLockExclusive(&lock);
            queue.push_back({path,generation,size});
            ReleaseSRWLockExclusive(&lock);
            SetEvent(ready);
        }
    }
    if (it->second) it->second->used=++sequence;
    return it->second.get();
}
bool receive(LPARAM lp,wstring& path) {
    std::unique_ptr<Job> job(reinterpret_cast<Job*>(lp));
    if(job->generation!=generation) return false;
    path=job->path;
    job->result->used=++sequence;
    cache[path]=std::move(job->result);
    size_t limit=capacity();
    if (cache.size()>limit) {
        vector<decltype(cache.begin())> loaded;
        for(auto i=cache.begin();i!=cache.end();++i)if(i->second)loaded.push_back(i);
        if (loaded.size()>limit){
            std::sort(loaded.begin(),loaded.end(),[](auto a,auto b){return a->second->used<b->second->used;});
            for(size_t i=0;i<loaded.size()-limit;++i)cache.erase(loaded[i]);
        }
    }
    return true;
}
}

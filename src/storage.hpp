#pragma once
namespace storage {
wstring root(){return parentDir(config)+L"\\Files";}
wstring recovery(){return parentDir(config)+L"\\Recovery";}
bool managed(const wstring& path){return same(parentDir(parentDir(path)),root());}
bool below(const wstring& p,const wstring& dir){
    if(dir.empty())return false;
    return same(p,dir) || (p.size()>dir.size() && p[dir.size()]==L'\\' &&
        CompareStringOrdinal(p.c_str(),int(dir.size()),dir.c_str(),int(dir.size()),TRUE)==CSTR_EQUAL);
}
wstring resolvedDir(const wstring& dir){
    HANDLE h=CreateFileW(dir.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(h==INVALID_HANDLE_VALUE)return {};
    wchar_t buffer[32768];
    DWORD n=GetFinalPathNameByHandleW(h,buffer,32768,FILE_NAME_NORMALIZED);
    CloseHandle(h);
    return n && n<32768?wstring(buffer,n):wstring{};
}
bool compatible(const wstring& from,const wstring& to){
    auto a=resolvedDir(from),b=resolvedDir(to);
    return !a.empty() && !b.empty() && !below(b,a);
}
wstring fresh(const wstring& dir){
    GUID g{};
    wchar_t name[40]{};
    if(FAILED(CoCreateGuid(&g)) || !StringFromGUID2(g,name,40))return {};
    auto p=dir+L"\\"+name;
    if(!CreateDirectoryW(p.c_str(),nullptr))return {};
    return p;
}
bool isFolder(DWORD a){return a!=INVALID_FILE_ATTRIBUTES && (a&FILE_ATTRIBUTE_DIRECTORY);}
bool regularDir(const wstring& p){
    auto a=GetFileAttributesW(p.c_str());
    return isFolder(a) && !(a&FILE_ATTRIBUTE_REPARSE_POINT);
}
struct CopyTree {
    wstring from,to;
    HANDLE thread=nullptr;
    volatile LONG cancel=0;
    bool success=false;
    vector<wstring> files,dirs;
    static DWORD CALLBACK progress(LARGE_INTEGER,LARGE_INTEGER,LARGE_INTEGER,LARGE_INTEGER,
        DWORD,DWORD,HANDLE,HANDLE,LPVOID state){
        return static_cast<CopyTree*>(state)->cancel?PROGRESS_CANCEL:PROGRESS_CONTINUE;
    }
    bool copy(const wstring& src,const wstring& dst,unsigned depth=0){
        auto a=GetFileAttributesW(src.c_str());
        if(cancel || depth>256 || a==INVALID_FILE_ATTRIBUTES || (a&FILE_ATTRIBUTE_REPARSE_POINT))return false;
        if(!isFolder(a)){
            if(!CopyFileExW(src.c_str(),dst.c_str(),progress,this,nullptr,COPY_FILE_FAIL_IF_EXISTS))return false;
            files.push_back(dst);
            return true;
        }
        if(!CreateDirectoryW(dst.c_str(),nullptr))return false;
        dirs.push_back(dst);
        WIN32_FIND_DATAW data{};
        auto search=FindFirstFileW((src+L"\\*").c_str(),&data);
        if(search==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND;
        bool ok=true;
        do{
            wstring name=data.cFileName;
            if(name==L"." || name==L"..")continue;
            if(!copy(src+L"\\"+name,dst+L"\\"+name,depth+1)){ok=false;break;}
        }while(FindNextFileW(search,&data));
        if(ok)ok=GetLastError()==ERROR_NO_MORE_FILES;
        FindClose(search);
        return ok;
    }
    static DWORD WINAPI run(void* p){
        auto& op=*static_cast<CopyTree*>(p);
        op.success=op.copy(op.from,op.to);
        if(!op.success){
            // Only paths created inside this new, unpublished staging folder.
            for(auto& f:op.files)DeleteFileW(f.c_str());
            for(auto it=op.dirs.rbegin();it!=op.dirs.rend();++it)RemoveDirectoryW(it->c_str());
        }
        return 0;
    }
    static INT_PTR CALLBACK waitProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        if(msg==WM_INITDIALOG){
            SetWindowLongPtrW(h,DWLP_USER,lp);
            SetTimer(h,1,100,nullptr);return TRUE;
        }
        auto op=reinterpret_cast<CopyTree*>(GetWindowLongPtrW(h,DWLP_USER));
        if(!op)return FALSE;
        if(msg==WM_TIMER && WaitForSingleObject(op->thread,0)==WAIT_OBJECT_0){
            KillTimer(h,1);EndDialog(h,IDOK);return TRUE;
        }
        if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(wp)==IDCANCEL)){
            InterlockedExchange(&op->cancel,1);EnableWindow(GetDlgItem(h,IDCANCEL),FALSE);
            return TRUE;
        }
        return FALSE;
    }
    bool execute(){
        thread=CreateThread(nullptr,0,run,this,0,nullptr);
        if(!thread)return false;
        if(WaitForSingleObject(thread,250)==WAIT_TIMEOUT){
#ifndef CAPSULE_TEST
            DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(103),nullptr,waitProc,LPARAM(this));
#endif
            WaitForSingleObject(thread,INFINITE);
        }
        CloseHandle(thread);
        return success;
    }
};
struct Change {
    wstring from,to;
    bool moved=false;
};
bool incoming(Change& c,bool move){
    const auto dir=root();
    auto flags=GetFileAttributesW(c.from.c_str());
    if(flags==INVALID_FILE_ATTRIBUTES || (flags&FILE_ATTRIBUTE_REPARSE_POINT) ||
        base(c.from).empty() || PathIsRootW(c.from.c_str()) ||
        below(c.from,parentDir(config)) || same(c.from,desktop) ||
        !regularDir(parentDir(config)))return false;
    if(!CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)return false;
    if(!regularDir(dir) || (isFolder(flags) && !compatible(c.from,dir)))return false;
    auto slot=fresh(dir);
    if(slot.empty())return false;
    c.to=slot+L"\\"+base(c.from);
    // An atomic, same-volume rename is the only way we remove an input.
    // Never use MOVEFILE_COPY_ALLOWED on arbitrary user folders.
    if(move && !(flags&(FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_READONLY)) &&
        regularDir(parentDir(c.from)) && MoveFileExW(c.from.c_str(),c.to.c_str(),MOVEFILE_WRITE_THROUGH)){
        c.moved=true;
        return true;
    }
    CopyTree op{c.from,c.to};
    if(op.execute())return true;
    RemoveDirectoryW(slot.c_str());return false;
}
wstring destination(const wstring& p,const wstring& dir,bool folder,int number){
    wstring name=base(p);
    size_t dot=name.rfind(L'.');
    if(folder || dot==0 || dot==wstring::npos)dot=name.size();
    if(number>1)name.insert(dot,L" ("+to_wstring(number)+L")");
    return dir+(dir.back()==L'\\'?L"":L"\\")+name;
}
// Never merge directories or replace existing content. On another volume,
// copy into an isolated folder first and keep the private source for recovery.
bool outgoing(Change& c,const wstring& dir,bool keep){
    DWORD flags=GetFileAttributesW(c.from.c_str());
    if(dir.empty() || flags==INVALID_FILE_ATTRIBUTES || (flags&FILE_ATTRIBUTE_REPARSE_POINT) ||
        !isFolder(GetFileAttributesW(dir.c_str())) || !compatible(parentDir(config),dir) ||
        (isFolder(flags) && !compatible(c.from,dir)))return false;
    wstring slot,staged;
    bool done=false;
    for(int i=1;i<=10000;++i){
        c.to=destination(c.from,dir,isFolder(flags),i);
        if(GetFileAttributesW(c.to.c_str())!=INVALID_FILE_ATTRIBUTES)continue;
        if(!keep && staged.empty()){
            if(MoveFileExW(c.from.c_str(),c.to.c_str(),MOVEFILE_WRITE_THROUGH)){
                c.moved=true;return true;
            }
            auto err=GetLastError();
            if(err==ERROR_ALREADY_EXISTS || err==ERROR_FILE_EXISTS)continue;
            if(err!=ERROR_NOT_SAME_DEVICE)break;
        }
        if(staged.empty()){
            slot=fresh(dir);
            if(slot.empty())break;
            staged=slot+L"\\"+base(c.from);
            CopyTree op{c.from,staged};
            if(!op.execute())break;
        }
        if(MoveFileExW(staged.c_str(),c.to.c_str(),MOVEFILE_WRITE_THROUGH)){done=true;break;}
        if(GetLastError()!=ERROR_ALREADY_EXISTS && GetLastError()!=ERROR_FILE_EXISTS)break;
    }
    if(!slot.empty())RemoveDirectoryW(slot.c_str());
    return done;
}
bool undo(const vector<Change>& changes){
    bool ok=true;
    for(auto i=changes.rbegin();i!=changes.rend();++i){
        if(i->moved && !MoveFileExW(i->to.c_str(),i->from.c_str(),MOVEFILE_WRITE_THROUGH))ok=false;
        if(managed(i->to))RemoveDirectoryW(parentDir(i->to).c_str());
    }
    return ok;
}
// A copy across volumes is never followed by recursive source deletion.
// Retire the private instance only after the layout has been committed.
void retire(const wstring& path){
    auto dir=recovery();
    if(!CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)return;
    if(!regularDir(dir))return;
    auto slot=fresh(dir);
    if(slot.empty())return;
    if(!MoveFileExW(path.c_str(),(slot+L"\\"+base(path)).c_str(),MOVEFILE_WRITE_THROUGH))
        RemoveDirectoryW(slot.c_str());
}
}

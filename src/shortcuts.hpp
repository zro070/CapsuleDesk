#pragma once
// Layout entries point at the actual stored file. No shortcut targets are
// reconstructed: command-line arguments, working directory and icon stay intact.
namespace links {
wstring shared;
enum class Kind { personal, common, external, unmanaged };
wstring root(){return parentDir(config)+L"\\Shortcuts";}
wstring folder(Kind k){
    return root()+(k==Kind::personal?L"\\Desktop":k==Kind::common?L"\\Public":L"\\Other");
}
bool shortcut(const wstring& path){
    auto ext=PathFindExtensionW(path.c_str());
    return !_wcsicmp(ext,L".lnk") || !_wcsicmp(ext,L".url");
}
bool missing(const wstring& p){
    if(GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES)return false;
    auto err=GetLastError();
    return err==ERROR_PATH_NOT_FOUND || err==ERROR_FILE_NOT_FOUND;
}
Kind owned(const wstring& p){
    if(shortcut(p))for(auto kind:{Kind::personal,Kind::common,Kind::external})
        if(same(parentDir(p),folder(kind)))return kind;
    return Kind::unmanaged;
}
Kind origin(const wstring& p){
    auto dir=parentDir(p);
    if(!shared.empty() && same(dir,shared))return Kind::common;
    if(!desktop.empty() && (same(dir,desktop) || same(dir,archiveDir())))return Kind::personal;
    return Kind::external;
}
bool directory(const wstring& dir,bool create=false){
    if(create && !CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)return false;
    DWORD a=GetFileAttributesW(dir.c_str());
    return a!=INVALID_FILE_ATTRIBUTES && (a&FILE_ATTRIBUTE_DIRECTORY) && !(a&FILE_ATTRIBUTE_REPARSE_POINT);
}
struct File {
    HANDLE h;
    explicit File(const wstring& path,DWORD access=GENERIC_READ):
        h(CreateFileW(path.c_str(),access,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr)){}
    ~File(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
    File(const File&)=delete;
    File& operator=(const File&)=delete;
    bool info(BY_HANDLE_FILE_INFORMATION& i){
        return h!=INVALID_HANDLE_VALUE && GetFileInformationByHandle(h,&i) &&
            !(i.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) &&
            !i.nFileSizeHigh && i.nFileSizeLow && i.nFileSizeLow<=16*1024*1024;
    }
};
bool equalData(File& a,File& b){
    BY_HANDLE_FILE_INFORMATION ia{},ib{};
    if(!a.info(ia) || !b.info(ib) || ia.nFileSizeLow!=ib.nFileSizeLow)return false;
    BYTE left[8192],right[8192];
    for(DWORD remain=ia.nFileSizeLow;remain;){
        DWORD size=std::min<DWORD>(sizeof(left),remain),n=0,m=0;
        if(!ReadFile(a.h,left,size,&n,nullptr) || !ReadFile(b.h,right,size,&m,nullptr)
            || n!=size || m!=size || memcmp(left,right,n))return false;
        remain-=size;
    }
    return true;
}
bool identical(const wstring& a,const wstring& b){
    File left(a),right(b);
    return equalData(left,right);
}
bool plain(const wstring& path){
    auto a=GetFileAttributesW(path.c_str());
    return a!=INVALID_FILE_ATTRIBUTES && !(a&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|
        FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_READONLY)) && shortcut(path);
}
struct Copy {
    wstring from,to;
    bool created=false;
    BY_HANDLE_FILE_INFORMATION id{};
};
// CopyFile preserves the complete shell shortcut and alternate streams. A
// collision never authorizes overwriting a desktop or previously stored item.
bool stage(Copy& c,const wstring& dir,bool reuse){
    File original(c.from);
    if(!original.info(c.id))return false;
    const auto name=base(c.from);
    auto dot=name.rfind(L'.');
    if(dot==wstring::npos || !shortcut(name))return false;
    for(int i=1;i<=1000;++i){
        const wstring suffix=i==1?L"":L" ("+to_wstring(i)+L")";
        wstring dst=dir+L"\\"+name.substr(0,dot)+suffix+name.substr(dot);
        if(same(c.from,dst))return false;
        if(CopyFileW(c.from.c_str(),dst.c_str(),TRUE)){
            c.to=dst;c.created=true;
            if(c.id.dwFileAttributes&FILE_ATTRIBUTE_READONLY){
                DWORD flags=GetFileAttributesW(dst.c_str());
                if(flags==INVALID_FILE_ATTRIBUTES ||
                   !SetFileAttributesW(dst.c_str(),flags&~FILE_ATTRIBUTE_READONLY))return false;
            }
            File copy(dst,GENERIC_READ|GENERIC_WRITE);
            if(copy.h==INVALID_HANDLE_VALUE)return false;
            return FlushFileBuffers(copy.h) && equalData(original,copy);
        }
        DWORD err=GetLastError();
        if(err!=ERROR_FILE_EXISTS && err!=ERROR_ALREADY_EXISTS)return false;
        if(reuse && identical(c.from,dst)){
            c.to=dst;
            return true;
        }
    }
    return false;
}
// Delete by the verified handle, never by looking up the source path again.
// A replacement, concurrent writer or missing destination leaves the source intact.
bool finish(const Copy& c){
    if(!plain(c.from) || !shortcut(c.to))return false;
    File old(c.from,GENERIC_READ|DELETE),copy(c.to);
    BY_HANDLE_FILE_INFORMATION now{};
    if(!old.info(now) || now.dwVolumeSerialNumber!=c.id.dwVolumeSerialNumber ||
       now.nFileIndexHigh!=c.id.nFileIndexHigh || now.nFileIndexLow!=c.id.nFileIndexLow ||
       CompareFileTime(&now.ftLastWriteTime,&c.id.ftLastWriteTime)!=0 || !equalData(old,copy))return false;
    FILE_DISPOSITION_INFO disposition{TRUE};
    return SetFileInformationByHandle(old.h,FileDispositionInfo,&disposition,sizeof(disposition));
}
using Snapshot=vector<vector<wstring>>;
Snapshot snapshot(){
    Snapshot old;
    for(auto& b:boxes)old.push_back(b->files);
    return old;
}
void rollback(Snapshot& old){
    for(size_t i=0;i<old.size();++i)boxes[i]->files.swap(old[i]);
}
bool contains(const Box& b,const wstring& p){
    for(auto& path:b.files)if(same(path,p))return true;
    return false;
}
bool referenced(const wstring& p){
    for(auto& b:boxes)if(contains(*b,p))return true;
    return false;
}
void replace(const wstring& from,const wstring& to){
    for(auto& b:boxes){
        bool found=false;
        auto& paths=b->files;
        for(auto it=paths.begin();it!=paths.end();){
            if(same(*it,from)||same(*it,to)){
                if(found){it=paths.erase(it);continue;}
                found=true;*it=to;
            }
            ++it;
        }
    }
}
struct Report {
    bool saved=true;
    bool rollbackFailed=false;
    int accepted=0;
    vector<wstring> failed,retained,common;
};
void undoStaging(const vector<Copy>& staged){
    for(auto& c:staged)if(c.created && !referenced(c.to) && identical(c.from,c.to))
        DeleteFileW(c.to.c_str());
}
// A null destination upgrades existing entries in place. All copies and all
// cross-box references commit together before any personal source is removed.
Report collect(Box* dest,const vector<wstring>& input,bool movePersonal=true){
    Report r;
    auto old=snapshot();
    vector<Copy> staged;
    vector<storage::Change> imports;
    vector<wstring> paths=input;
    for(auto& p:paths){
        if(p.empty() || p.find_first_of(L"\r\n\t")!=wstring::npos || PathIsRelativeW(p.c_str())){
            r.failed.push_back(p);continue;
        }
        auto attrs=GetFileAttributesW(p.c_str());
        if(attrs==INVALID_FILE_ATTRIBUTES){r.failed.push_back(p);continue;}
        if(storage::managed(p) || owned(p)!=Kind::unmanaged){
            if(dest)dest->add(p);
            ++r.accepted;continue;
        }
        if(!shortcut(p) || (attrs&FILE_ATTRIBUTE_DIRECTORY)){
            if(std::any_of(imports.begin(),imports.end(),[&](auto& c){return same(c.from,p);}))continue;
            storage::Change change{p};
            bool move=movePersonal && origin(p)==Kind::personal;
            if(!storage::incoming(change,move)){
                r.failed.push_back(p);continue;
            }
            if(move && !change.moved)r.retained.push_back(p);
            replace(p,change.to);
            if(dest)dest->add(change.to);
            imports.push_back(std::move(change));
            ++r.accepted;continue;
        }
        if(std::any_of(staged.begin(),staged.end(),[&](const Copy& c){return same(c.from,p);}))continue;
        auto kind=origin(p);
        Copy c{p};
        if(!directory(root(),true) || !directory(folder(kind),true) ||
           !stage(c,folder(kind),kind==Kind::common || (kind==Kind::personal && movePersonal))){
            if(c.created && !referenced(c.to))DeleteFileW(c.to.c_str());
            r.failed.push_back(p);continue;
        }
        replace(p,c.to);
        if(dest)dest->add(c.to);
        ++r.accepted;
        staged.push_back(std::move(c));
    }
    if(!r.accepted)return r;
    if(!save()){
        r.saved=false;r.accepted=0;
        rollback(old);undoStaging(staged);
        r.rollbackFailed=!storage::undo(imports);return r;
    }
    for(auto& c:imports)if(c.moved)SHChangeNotify(SHCNE_UPDATEITEM,SHCNF_PATHW,parentDir(c.from).c_str(),nullptr);
    for(auto& c:staged){
        auto k=origin(c.from);
        if(k==Kind::personal && movePersonal){
            if(!directory(parentDir(c.from)) || !finish(c))r.retained.push_back(c.from);
            else SHChangeNotify(SHCNE_DELETE,SHCNF_PATHW,c.from.c_str(),nullptr);
        }else if(k==Kind::common)r.common.push_back(c.to);
    }
    return r;
}
vector<wstring> legacy(Box* only=nullptr){
    vector<wstring> paths;
    for(auto& b:boxes)if(!only || only==b.get())for(auto& p:b->files)
        if(!storage::managed(p) && owned(p)==Kind::unmanaged && !missing(p) &&
            std::none_of(paths.begin(),paths.end(),[&](auto& x){return same(x,p);}))
            paths.push_back(p);
    return paths;
}
wstring publicOriginal(const wstring& item){
    if(owned(item)!=Kind::common || shared.empty())return {};
    wstring path=shared+L"\\"+base(item);
    if(!plain(path) || !identical(item,path))return {};
    return path;
}
bool needsRestore(const wstring& p){
    if(storage::managed(p))return !missing(p);
    auto kind=owned(p);
    if(kind!=Kind::personal && kind!=Kind::common)return false;
    if(missing(p))return false;
    return kind==Kind::personal || publicOriginal(p).empty();
}
// Removing a shared entry preserves the remaining references. Explicit exports
// make a separate copy if another box still uses the same material.
bool removeEntries(Box& b,const vector<wstring>& selected,bool forceDesktop=false,bool allBoxes=false,
                   const wstring& destination={}){
    auto old=snapshot();
    vector<storage::Change> restored;
    const auto items=selected;
    for(auto& p:items){
        if(!allBoxes && !contains(b,p))continue;
        if(allBoxes && !referenced(p))continue;
        for(auto& box:boxes)if(allBoxes || box.get()==&b){
            auto& entries=box->files;
            entries.erase(std::remove_if(entries.begin(),entries.end(),[&](auto& s){return same(p,s);}),entries.end());
        }
        const bool managed=storage::managed(p) || owned(p)!=Kind::unmanaged;
        if(!managed || missing(p) || (!forceDesktop && (referenced(p) || !needsRestore(p))))continue;
        storage::Change c{p};
        if(!storage::outgoing(c,destination.empty()?desktop:destination,referenced(p))){
            rollback(old);storage::undo(restored);
            return false;
        }
        restored.push_back(std::move(c));
    }
    if(!save()){rollback(old);storage::undo(restored);return false;}
    for(auto& c:restored){
        SHChangeNotify(SHCNE_CREATE,SHCNF_PATHW,c.to.c_str(),nullptr);
        if(!c.moved && !referenced(c.from))storage::retire(c.from);
        if(storage::managed(c.from))RemoveDirectoryW(parentDir(c.from).c_str());
    }
    return true;
}
bool transfer(Box& from,Box& to,const wstring& path){
    if(&from==&to || !contains(from,path))return false;
    auto old=snapshot();
    to.add(path);
    auto it=std::find_if(from.files.begin(),from.files.end(),[&](auto& s){return same(s,path);});
    from.files.erase(it);
    if(save())return true;
    rollback(old);return false;
}
}

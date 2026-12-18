#pragma once
using std::wstring;
using std::vector;
using std::to_wstring;

struct Box {
    wstring name = L"我的收纳";
    int x=0, y=0, rows=1, theme=0, scale=100;
    vector<wstring> files;
    HWND window=nullptr;
    int hover=-1;
    int slots() const { return rows*3-1; }
    bool add(const wstring& p) {
        if (p.empty() || p.find_first_of(L"\t\r\n")!=wstring::npos || PathIsRelativeW(p.c_str())) return false;
        for (const auto& old:files) if (!_wcsicmp(old.c_str(),p.c_str())) return false;
        files.push_back(p);
        return true;
    }
};
using Boxes=vector<std::unique_ptr<Box>>;
Boxes boxes;
wstring config, desktop;
struct Settings {
    bool moveDesktop=true, publicCleanup=false, warn=false;
} settings;

wstring known(REFKNOWNFOLDERID id) {
    PWSTR path=nullptr;
    if (FAILED(SHGetKnownFolderPath(id,0,nullptr,&path))) return {};
    wstring result(path);
    CoTaskMemFree(path);
    return result;
}
wstring base(const wstring& p) {
    return p.substr(p.find_last_of(L"\\/")+1);
}
wstring label(const wstring& p) {
    wstring s=base(p);
    if (s.empty()) return p;
    const auto ext=PathFindExtensionW(s.c_str());
    if (!_wcsicmp(ext,L".lnk") || !_wcsicmp(ext,L".url")) s.resize(ext-s.c_str());
    return s;
}
wstring parentDir(const wstring& p) { return p.substr(0,p.find_last_of(L"\\/")); }
bool same(const wstring& a,const wstring& b) {return !_wcsicmp(a.c_str(),b.c_str());}
wstring archiveDir() { return desktop+L"\\胶囊归档"; }

bool save() {
    wstring data=L"\uFEFFCapsuleDesk 2\n";
    data+=L"S\t"+to_wstring(settings.moveDesktop)+to_wstring(settings.publicCleanup)+to_wstring(settings.warn)+L"\n";
    for (const auto& b:boxes) {
        data+=L"B "+to_wstring(b->x)+L" "+to_wstring(b->y)+L" "+to_wstring(b->rows)+L" "+
            to_wstring(b->theme)+L" "+to_wstring(b->scale)+L"\t"+b->name+L"\n";
        for (const auto& p:b->files) data+=L"F\t"+p+L"\n";
    }
    if(data.size()>32*1024*1024)return false;
    const wstring tmp=config+L".tmp";
    HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    DWORD bytes=DWORD(data.size()*sizeof(wchar_t)),written=0;
    bool ok=WriteFile(h,data.data(),bytes,&written,nullptr) && written==bytes && FlushFileBuffers(h);
    CloseHandle(h);
    return ok && MoveFileExW(tmp.c_str(),config.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
bool load() {
    HANDLE h=CreateFileW(config.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if (h==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND;
    LARGE_INTEGER size{};
    bool valid=GetFileSizeEx(h,&size) && size.QuadPart>0 && size.QuadPart<=64*1024*1024 && size.QuadPart%2==0;
    wstring data(valid?size.LowPart/2:0,0);
    DWORD count=0;
    if (valid) valid=ReadFile(h,data.data(),size.LowPart,&count,nullptr) && count==size.LowPart;
    CloseHandle(h);
    if (!valid || data.back()!=L'\n' || data.find(L'\0')!=wstring::npos) return false;
    Boxes result;
    Settings next;
    bool v2=false;
    for (size_t pos=0,end;pos<data.size();pos=end+1) {
        end=data.find(L'\n',pos);
        wstring line=data.substr(pos,end-pos);
        if (!line.empty() && line.back()==L'\r') line.pop_back();
        if (!pos) {
            v2=line==L"\uFEFFCapsuleDesk 2";
            if(!v2 && line!=L"\uFEFFCapsuleDesk 1")return false;
            continue;
        }
        if(v2 && line.compare(0,2,L"S\t")==0){
            if(line.size()!=5 || line.find_first_not_of(L"01",2)!=wstring::npos)return false;
            next={line[2]==L'1',line[3]==L'1',line[4]==L'1'};
            continue;
        }
        auto sep=line.find(L'\t');
        if (sep==wstring::npos || sep+1>=line.size()) return false;
        if (line.compare(0,2,L"B ")==0) {
            auto b=std::make_unique<Box>();
            if (swscanf(line.c_str(),L"B %d %d %d %d %d",&b->x,&b->y,&b->rows,&b->theme,&b->scale)!=5 ||
                (b->rows!=1 && b->rows!=3) || b->theme<0 || b->theme>3 || b->scale<75 || b->scale>150 ||
                b->x < -100000 || b->x>100000 || b->y < -100000 || b->y>100000) return false;
            b->name=line.substr(sep+1);
            result.push_back(std::move(b));
        } else if (line.compare(0,2,L"F\t")==0 && !result.empty()) {
            // Insert once in order. No quadratic duplicate scan at startup.
            wstring p=line.substr(2);
            if (PathIsRelativeW(p.c_str())) return false;
            result.back()->files.push_back(std::move(p));
        } else return false;
    }
    if (result.empty()) return false;
    boxes.swap(result);
    settings=next;
    return true;
}

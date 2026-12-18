#pragma once
wstring namesOf(const vector<wstring>& paths){
    wstring list;
    for(size_t i=0;i<paths.size() && i<8;++i)list+=L"\n"+base(paths[i]);
    if(paths.size()>8)list+=L"\n……共 "+to_wstring(paths.size())+L" 项";
    return list;
}
// Public Desktop is shared by all accounts. Never pass a private action or
// a drag/drop MOVE effect to Explorer for these items. Windows handles UAC.
void notifyUser(const wstring& text){
    if(!tray.hWnd)return;
    auto n=tray;
    n.uFlags=NIF_INFO;
    n.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND;
    wcscpy_s(n.szInfoTitle,L"胶囊桌面");
    wcsncpy_s(n.szInfo,text.c_str(),_TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY,&n);
}
void cleanPublic(const vector<wstring>& entries,bool automatic=false){
    vector<wstring> verified;
    for(auto& p:entries)if(links::referenced(p) && !links::publicOriginal(p).empty())verified.push_back(p);
    if(verified.empty()){
        if(automatic)return;
        message(L"没有可清理的公共桌面原件。原件可能已移动、内容有变化或受保护。");
        return;
    }
    wstring prompt=L"这些快捷方式已独立保存在你的胶囊盒中。"+namesOf(verified)+
        L"\n\n要将公共桌面的这些原件移至回收站吗？\n\n这会让本机所有账户的桌面都失去这些图标，可能需要管理员权限。胶囊盒只能还原到你的个人桌面。\n\n选择「否」保留公共图标，不影响启动。";
    if(!automatic && message(prompt,MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES)return;
    Modal guard;
    IFileOperation* op=nullptr;
    HRESULT hr=CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&op));
    if(SUCCEEDED(hr)){
        hr=op->SetOperationFlags(FOF_ALLOWUNDO|FOFX_RECYCLEONDELETE|FOFX_SHOWELEVATIONPROMPT|FOF_NOCONFIRMATION);
        for(auto& p:verified){
            if(FAILED(hr))break;
            auto source=links::publicOriginal(p);
            if(source.empty()){hr=E_FAIL;break;}
            IShellItem* item=nullptr;
            hr=SHCreateItemFromParsingName(source.c_str(),nullptr,IID_PPV_ARGS(&item));
            if(SUCCEEDED(hr)){hr=op->DeleteItem(item,nullptr);item->Release();}
        }
        if(SUCCEEDED(hr))hr=op->PerformOperations();
        BOOL aborted=FALSE;
        if(SUCCEEDED(hr) && SUCCEEDED(op->GetAnyOperationsAborted(&aborted)) && aborted)hr=E_ABORT;
        op->Release();
    }
    for(auto& p:verified)if(!links::publicOriginal(p).empty())hr=E_FAIL;
    if(FAILED(hr))notifyUser(L"未能清理全部公共图标，胶囊中的副本可继续使用。");
}
void notices(const links::Report& r,bool offerPublic=true){
    if(!r.saved){
        message(r.rollbackFailed?L"保存失败，部分项目未能退回。请打开胶囊数据目录中的 Files 检查文件。":
            L"未能保存布局。已撤销本次收纳，请检查磁盘空间与写入权限。",MB_ICONERROR);
        return;
    }
    if(!r.failed.empty())message(L"以下项目未能完整收纳。请保留原件，检查权限、磁盘空间、文件占用及目录链接。"+namesOf(r.failed),MB_ICONWARNING);
    if(!r.retained.empty())notifyUser(L"部分项目已复制，原件因跨盘、占用或保护而保留。"+namesOf(r.retained));
    if(offerPublic && settings.publicCleanup && !r.common.empty())cleanPublic(r.common,true);
}
constexpr UINT intakeMsg=WM_APP+12;
std::deque<links::Report> reports;
bool import(Box& b,const vector<wstring>& paths){
    if(paths.empty())return false;
    Modal guard;
    if(settings.warn && message(L"收纳以下项目？"+namesOf(paths)+
        (settings.moveDesktop?L"\n个人桌面同盘项目会被移走，其他位置复制。":L"\n保留个人桌面的原件。")+
        (settings.publicCleanup?L"\n自动清理公共桌面快捷方式已开启。":L""),
        MB_OKCANCEL|MB_ICONQUESTION)!=IDOK)return false;
    auto report=links::collect(&b,paths,settings.moveDesktop);
    bool accepted=report.accepted>0;
    if(accepted){icons::retryMissing();refresh();}
    if(!report.saved || !report.failed.empty() || !report.retained.empty() ||
       (settings.publicCleanup && !report.common.empty())){
        reports.push_back(std::move(report));
        PostMessageW(controller,intakeMsg,0,0);
    }
    return accepted;
}
bool hasLegacyItems(){
    for(auto& b:boxes)for(auto& p:b->files)
        if(!storage::managed(p) && links::owned(p)==links::Kind::unmanaged)return true;
    return false;
}
void migrate(Box* box=nullptr){
    auto pending=links::legacy(box);
    if(pending.empty()){
        message(L"没有可收纳的旧版项目。已删除的原件请先从回收站恢复。");return;
    }
    int answer=message(L"为旧版项目保存独立内容？"+namesOf(pending)+
        L"\n\n「是」移入个人桌面和旧归档中的同盘项目，其他项目复制。\n「否」全部复制，保留原件。\n「取消」不做更改。公共桌面原件会保留。",
        MB_YESNOCANCEL|MB_DEFBUTTON2|MB_ICONQUESTION);
    if(answer!=IDYES && answer!=IDNO)return;
    auto report=links::collect(nullptr,pending,answer==IDYES);
    icons::clear();refresh();notices(report,false);
}
void removeFromBox(Box& b,const vector<wstring>& selected,bool restore=false,bool allBoxes=false,
        const wstring& dest={}){
    if(!links::removeEntries(b,selected,restore,allBoxes,dest))
        message(L"移出或保存失败，请检查目标目录、文件占用与磁盘空间。如有冲突，请检查目标目录和胶囊数据目录。",MB_ICONWARNING);
    icons::clear();refresh();
}
wstring pickDestination(){
    IFileOpenDialog* picker=nullptr;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker))))return {};
    DWORD flags=0;
    picker->GetOptions(&flags);
    picker->SetOptions(flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);
    picker->SetTitle(L"移出到文件夹 · 同名项目会自动编号");
    picker->SetOkButtonLabel(L"移出到这里");
    IShellItem* item=nullptr;
    wstring result;
    if(SUCCEEDED(picker->Show(nullptr)) && SUCCEEDED(picker->GetResult(&item))){
        PWSTR p=nullptr;
        if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&p))){result=p;CoTaskMemFree(p);}
        item->Release();
    }
    picker->Release();
    return result;
}
void restoreBoxes(Box* only=nullptr,bool choose=false){
    vector<wstring> selected;
    for(auto& b:boxes)if(!only || only==b.get())for(auto& p:b->files){
        bool owned=storage::managed(p) || links::owned(p)!=links::Kind::unmanaged;
        if(owned && !links::missing(p) && std::none_of(selected.begin(),selected.end(),
            [&](auto& other){return same(other,p);}))selected.push_back(p);
    }
    if(selected.empty()){message(L"没有可移出的项目。旧版引用需要先收纳。");return;}
    wstring dir=choose?pickDestination():desktop;
    if(dir.empty())return;
    wstring where=only?L"本盒":L"所有收纳盒";
    if(message(L"将 "+to_wstring(selected.size())+L" 个项目移出到\n"+dir+L"\n并从"+where+
        L"移除？同名项目会自动编号。"+namesOf(selected),MB_OKCANCEL|MB_ICONQUESTION)==IDOK)
        removeFromBox(only?*only:*boxes.front(),selected,true,!only,dir);
}
void toggleSetting(int id){
    auto before=settings;
    if(id==60)settings.warn=!settings.warn;
    if(id==61)settings.moveDesktop=!settings.moveDesktop;
    if(id==62){
        if(!settings.publicCleanup && message(
            L"开启后，新收纳的公共桌面快捷方式会在保存成功后移入回收站，所有账户的桌面都会移除这些图标。不会再逐次询问。Windows 可能仍要求管理员授权。\n\n确定开启？",
            MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;
        settings.publicCleanup=!settings.publicCleanup;
    }
    if(!save()){settings=before;message(L"设置未保存，已恢复原值。",MB_ICONERROR);}
}

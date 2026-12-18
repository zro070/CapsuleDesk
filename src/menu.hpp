#pragma once
bool raised=false;
void reveal(bool above){
    raised=above;
    for(auto& b:boxes) {
        if(IsIconic(b->window)) ShowWindow(b->window,SW_SHOWNOACTIVATE);
        SetWindowPos(b->window,above?HWND_TOP:desktopOrder(b->window),0,0,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOMOVE|SWP_SHOWWINDOW|SWP_NOOWNERZORDER);
    }
}
void menu(Box* b,int item,POINT at){
    if(modal)return;
    Modal guard;
    bool specific=b && item>=0 && item<int(b->files.size());
    HMENU root=CreatePopupMenu();
    auto action=[&](UINT id,const wchar_t* label,UINT flags=0){AppendMenuW(root,MF_STRING|flags,id,label);};
    auto line=[&](){AppendMenuW(root,MF_SEPARATOR,0,nullptr);};
    if(specific){
        auto caption=label(b->files[item]);
        if(caption.size()>40)caption=caption.substr(0,38)+L"…";
        action(0,caption.c_str(),MF_GRAYED);
        action(1,L"打开");
        action(2,L"打开所在位置");
        if(item>0)action(3,L"置于首位");
        if(item>1)action(4,L"前移一格");
        if(item+1<int(b->files.size()))action(5,L"后移一格");
        if(boxes.size()>1){
            HMENU dest=CreatePopupMenu();
            for(size_t i=0;i<boxes.size();++i) if(boxes[i].get()!=b)
                AppendMenuW(dest,MF_STRING,1000+i,boxes[i]->name.c_str());
            AppendMenuW(root,MF_POPUP,UINT_PTR(dest),L"移到其他收纳盒");
        }
        if((storage::managed(b->files[item]) || links::owned(b->files[item])!=links::Kind::unmanaged) && !links::missing(b->files[item])){
            action(9,L"移出到…");
            action(7,L"移回个人桌面");
        }else action(6,L"移除旧引用或失效项目");
        if(links::owned(b->files[item])==links::Kind::common)action(8,L"清理公共桌面原件…");
        line();
    }
    if(b){
        action(10,L"添加文件或快捷方式…");action(11,L"添加文件夹…");
        action(12,L"重命名…");
        HMENU style=CreatePopupMenu();
        auto choice=[&](UINT id,const wchar_t* name,bool active){
            AppendMenuW(style,MF_STRING|(active?MF_CHECKED:0),id,name);
        };
        choice(13,L"横条  ·  2 个直达",b->rows==1);
        choice(14,L"九宫格  ·  8 个直达",b->rows==3);
        AppendMenuW(style,MF_SEPARATOR,0,nullptr);
        const wchar_t* themes[]={L"晴空蓝",L"薄荷绿",L"雾紫",L"石墨灰"};
        for(int i=0;i<4;++i)choice(20+i,themes[i],b->theme==i);
        AppendMenuW(style,MF_SEPARATOR,0,nullptr);
        for(int i=0;i<4;++i) choice(30+i,(to_wstring(75+i*25)+L"%").c_str(),b->scale==75+25*i);
        AppendMenuW(root,MF_POPUP,UINT_PTR(style),L"布局、颜色和大小");
        HMENU archive=CreatePopupMenu();
        AppendMenuW(archive,MF_STRING,44,L"全部移出到…");
        AppendMenuW(archive,MF_STRING,43,L"全部移回桌面…");
        AppendMenuW(archive,MF_STRING,42,L"收纳本盒旧版项目…");
        AppendMenuW(root,MF_POPUP,UINT_PTR(archive),L"批量整理");
        action(15,boxes.size()>1?L"删除此收纳盒…":L"清空收纳盒…");
        line();
    }else {
        action(50,L"显示所有收纳盒");
        action(57,L"所有盒的内容移出到…");
        action(55,L"所有盒的内容移回桌面…");
        action(58,L"收纳旧版项目…");
        action(56,L"打开胶囊数据目录");
        for(size_t i=0;i<boxes.size();++i)action(1000+UINT(i),boxes[i]->name.c_str());
        line();
    }
    HMENU opts=CreatePopupMenu();
    auto flag=[&](int id,const wchar_t* text,bool enabled){AppendMenuW(opts,MF_STRING|(enabled?MF_CHECKED:0),id,text);};
    flag(60,L"每次移入前确认",settings.warn);
    flag(61,L"移走个人桌面原件",settings.moveDesktop);
    flag(62,L"自动清理公共桌面快捷方式",settings.publicCleanup);
    AppendMenuW(root,MF_POPUP,UINT_PTR(opts),L"全局移入设置");
    action(51,L"新建收纳盒…");
    action(52,L"刷新图标");
    action(53,L"使用说明");
    action(54,L"退出胶囊桌面");
    SetForegroundWindow(controller);
    int id=TrackPopupMenu(root,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,at.x,at.y,0,controller,nullptr);
    PostMessageW(controller,WM_NULL,0,0);
    DestroyMenu(root);
    if(!id)return;
    dismiss();
    if(id>=1000 && id-1000<int(boxes.size())){
        auto& target=*boxes[id-1000];
        if(!b)expand(target);
        else if(specific){
            if(!links::transfer(*b,target,b->files[item]))message(L"移动失败，原项目已保留。",MB_ICONERROR);
            refresh();
        }
        return;
    }
    switch(id){
        case 50:reveal(true);return;
        case 51:newBox(false);return;
        case 52:icons::clear();refresh();return;
        case 53:message(L"胶囊桌面 1.2\n\n文件、文件夹和快捷方式独立收纳。默认移走个人桌面的同盘文件，其他位置复制，公共桌面自动清理默认关闭。所有盒共用「全局移入设置」。\n\n末格展开，拖动排序，滚轮跨页，Esc 取消。右键项目选择「移出到…」或「移回个人桌面」。\n\n旧版项目请用托盘菜单的「收纳旧版项目」。停用前可以批量移出。");return;
        case 54:PostQuitMessage(0);return;
        case 55:restoreBoxes();return;
        case 57:restoreBoxes(nullptr,true);return;
        case 58:migrate();return;
        case 60:case 61:case 62:toggleSetting(id);return;
        case 56:launch(parentDir(config));return;
    }
    if(!b)return;
    auto& files=b->files;
    switch(id){
        case 1:activate(*b,item);return;
        case 2:{
            auto pidl=ILCreateFromPathW(files[item].c_str());
            if(pidl) {SHOpenFolderAndSelectItems(pidl,0,nullptr,0);ILFree(pidl);}
            else message(L"找不到文件。\n"+files[item]);
            return;
        }
        case 3:std::rotate(files.begin(),files.begin()+item,files.begin()+item+1);break;
        case 4:std::swap(files[item],files[item-1]);break;
        case 5:std::swap(files[item],files[item+1]);break;
        case 6:case 7:removeFromBox(*b,{files[item]},id==7);return;
        case 9:{
            auto dir=pickDestination();
            if(!dir.empty())removeFromBox(*b,{files[item]},true,false,dir);
            return;
        }
        case 8:cleanPublic({files[item]});return;
        case 10:case 11:pick(*b,id==11);return;
        case 12:if(renameBox(*b))SetWindowTextW(b->window,b->name.c_str());break;
        case 13:case 14:b->rows=id==13?1:3;break;
        case 15:
            if(message(L"清空此盒？仅本盒使用的文件、文件夹和个人快捷方式将移回桌面。同名项目会自动编号。旧版引用和仍在其他盒中的项目保持原位。",MB_OKCANCEL|MB_DEFBUTTON2|MB_ICONWARNING)!=IDOK)return;
            removeFromBox(*b,files);
            if(!files.empty() || boxes.size()==1)return;
            DestroyWindow(b->window);
            boxes.erase(std::find_if(boxes.begin(),boxes.end(),[&](auto& x){return x.get()==b;}));
            persist();return;
        case 44:restoreBoxes(b,true);return;
        case 42:migrate(b);return;
        case 43:restoreBoxes(b);return;
        default:
            if(id>=20 && id<=23)b->theme=id-20;
            if(id>=30 && id<=33)b->scale=75+(id-30)*25;
    }
    place(*b);persist();
}

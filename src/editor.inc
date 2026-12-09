
    int choose(int id,const std::vector<wstring>& names,int current=-1) {
        HMENU menu=CreatePopupMenu();
        if (!menu) return -1;
        for(size_t i=0;i<names.size();++i)
            AppendMenuW(menu,MF_STRING|(int(i)==current?MF_CHECKED:0),i+1,names[i].c_str());
        RECT rect{};
        GetWindowRect(widget(id),&rect);
        int answer=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,rect.left,rect.bottom,0,hwnd,nullptr);
        DestroyMenu(menu);
        return answer-1;
    }
    bool pickColor(unsigned& value) {
        static COLORREF custom[16]{};
        CHOOSECOLORW dialog{sizeof(dialog)};
        dialog.hwndOwner=hwnd; dialog.rgbResult=rgb(value); dialog.lpCustColors=custom;
        dialog.Flags=CC_FULLOPEN|CC_RGBINIT;
        if (!ChooseColorW(&dialog)) return false;
        value=hex(dialog.rgbResult);
        return true;
    }
    void edited(int id) {
        if(building) return;
        auto value=readText(widget(id));
        value.erase(std::remove(value.begin(),value.end(),L'\r'),value.end());
        if(id==groupId+5 || id==itemId+5) {
            (id==groupId+5?category().label:command().label)=value;
            SetWindowTextW(widget(id-5),value.c_str());
        } else if(id==targetId) command().target=value;
        else if(id==hintId) command().hint=value;
        else if(id>=numberId && id<numberId+int(std::size(ranges))) {
            auto& r=ranges[id-numberId];
            int v=value.empty()?0:_wtoi(value.c_str());
            draft.*r.field=v;
        } else return;
        changed();
    }
    bool save() {
        auto message=invalidProfile(draft);
        if(!message.empty()) {error(message);return false;}
        if(auto e=app.settings.apply(draft)) {app.error(L"Could not save the profile.",e);return false;}
        if(app.launcher) SendMessageW(app.launcher,resetLauncher,0,0);
        dirty=false; notice=L"Changes applied"; InvalidateRect(hwnd,nullptr,FALSE);return true;
    }
    template<class T> bool row(int id,int base,std::vector<T>& rows,int& index,const T& added,int minimum,int maximum) {
        switch(id-base) {
        case 0: {
            std::vector<wstring> names;
            for(auto& r:rows) names.push_back(r.label);
            int result=choose(id,names,index);
            if(result>=0) index=result;
            return false;
        }
        case 1: if(int(rows.size())>=maximum) {error(L"This ring is full.");return false;}
                rows.push_back(added);index=int(rows.size())-1;return true;
        case 2: if(int(rows.size())<=minimum) {error(L"Keep at least "+std::to_wstring(minimum)+L" on this ring.");return false;}
                rows.erase(rows.begin()+index);index=std::min(index,int(rows.size())-1);return true;
        case 3: case 4: {
            int dest=index+(id-base==3?-1:1);
            if(dest<0 || dest>=int(rows.size())) return false;
            std::swap(rows[index],rows[dest]);index=dest;return true;
        }
        case 6: {
            int result=choose(id,{std::begin(iconNames),std::end(iconNames)});
            if(result<0) return false;
            rows[index].symbol=symbols[result];return true;
        }
        case 7: return pickColor(rows[index].accent);
        }
        return false;
    }
    bool imageFile() {
        auto path=browse(hwnd,L"Images\0*.png;*.jpeg;*.jpg;*.ico;*.webp;*.bmp\0All files\0*.*\0");
        if(path.empty()) return false;
        auto& p=draft.themes[draft.theme];
        if(!iconFromFile(path.c_str(),p.image)) {error(L"Windows could not decode that image.");return false;}
        p.mark=2;return true;
    }
    bool pickApp(bool adding) {
        if(adding && category().count()>=8) {error(L"This ring has eight commands. Replace an app or remove a command first.");return false;}
        auto result=chooseInstalledApp(hwnd,adding);
        if(!result) return false;
        if(adding) {
            category().items.push_back(std::move(*result));
            item=category().count()-1;
        } else {
            result->symbol=command().symbol;result->accent=command().accent;
            command()=std::move(*result);
        }
        return true;
    }
    bool configureMode(bool adding) {
        if(adding && category().count()>=8) {error(L"This ring already has eight commands.");return false;}
        Entry next=adding?Entry{L"New mode",L"",L"",Kind::Sequence}:command();
        if(!editMode(hwnd,next)) return false;
        if(adding) {category().items.push_back(std::move(next));item=category().count()-1;}
        else command()=std::move(next);
        return true;
    }
    bool pickTarget() {
        auto& e=command();
        if(e.kind==Kind::Installed) return pickApp(false);
        if(e.kind==Kind::Sequence) return configureMode(false);
        if(e.kind==Kind::Builtin) {
            std::vector<wstring> names;
            for(auto& b:builtins) names.push_back(b.title);
            int result=choose(browseId,names);
            if(result<0) return false;
            e.target=builtins[result].id;
            return true;
        }
        if(e.kind==Kind::Folder) {
            IFileOpenDialog* dialog{};
            if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))) return false;
            DWORD options{};dialog->GetOptions(&options);
            dialog->SetOptions(options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM);
            IShellItem* selection{};PWSTR path{};
            if(SUCCEEDED(dialog->Show(hwnd)) && SUCCEEDED(dialog->GetResult(&selection)) &&
               SUCCEEDED(selection->GetDisplayName(SIGDN_FILESYSPATH,&path))) e.target=path;
            bool picked=path!=nullptr;
            CoTaskMemFree(path);release(selection);release(dialog);return picked;
        }
        auto path=browse(hwnd,L"Apps and files\0*.*\0");
        if(path.empty()) return false;
        e.target=path;return true;
    }
    void resetSection() {
        const auto& defaults=radial::standard;
        auto resetNumbers=[&](int first,int end) {
            for(int i=first;i<end;++i) draft.*ranges[i].field=defaults.*ranges[i].field;
        };
        auto resetFlags=[&](int first,int end) {
            for(int i=first;i<end;++i) draft.*flags[i].field=defaults.*flags[i].field;
        };
        switch(tab) {
        case 0:
            draft.menu=defaults.menu;
            group=item=0;
            break;
        case 1:
            draft.themes=defaults.themes;
            break;
        case 2:
            resetNumbers(0,timingStart);
            resetFlags(layoutFlagsStart,preferencesFlagsStart);
            break;
        case 3:
            resetNumbers(timingStart,int(std::size(ranges)));
            resetFlags(0,layoutFlagsStart);
            break;
        case 4:
            resetFlags(preferencesFlagsStart,int(std::size(flags)));
            break;
        }
        changed();
        preview.reset();
        notice=std::wstring(tabs[tab])+L" defaults restored. Click Apply to save.";
        build(resetTabBase+tab);
    }
    void clicked(int id) {
        if(building) return;
        if(id==resetTabBase+tab) {resetSection();return;}
        bool modify=false;
        if(id==toggleId) {
            app.setEnabled(!app.launcher);
            SetWindowTextW(widget(closeId),app.launcher?L"Close settings":L"Exit app");
            RedrawWindow(hwnd,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);return;
        }
        if(id==closeId) {PostMessageW(hwnd,WM_CLOSE,0,0);return;}
        if(id==saveId) {save();return;}
        if(id==undoId) {draft=app.settings.profile;dirty=false;notice=L"Reverted";preview.reset();}
        if(id>=nav && id<nav+5) tab=id-nav;
        if(id>=groupId && id<=groupId+7) {
            modify=row(id,groupId,draft.menu,group,Category{L"New category",symbols[0],{{L"Browser",L"browser"}}},2,7);
            item=0;
        }
        if(id>=itemId && id<=itemId+7)
            modify=row(id,itemId,category().items,item,Entry{L"New command",L"browser"},1,8);
        if(id==addAppId || id==replaceAppId) {
            if(!pickApp(id==addAppId)) return;
            modify=true;
        }
        if(id==newModeId || id==editModeId) {
            if(!configureMode(id==newModeId)) return;
            modify=true;
        }
        if(id==kindId) {
            int result=choose(id,{std::begin(kinds),std::end(kinds)},int(command().kind));
            if(result==int(Kind::Installed)) modify=pickApp(false);
            else if(result==int(Kind::Sequence)) modify=configureMode(false);
            else if(result>=0 && result!=int(command().kind)) {
                command().kind=Kind(result);
                static const wchar_t* defaults[]{L"browser",L"",L"",L"https://",L"Win+V",L"notepad\nclock"};
                command().target=defaults[result];modify=true;
            }
        }
        if(id==browseId) modify=pickTarget();
        if(id==themeId || id==themeId+1) {draft.theme=id-themeId;modify=true;}
        auto& p=draft.themes[draft.theme];
        if(id==markId) {
            int choice=choose(id,{std::begin(marks),std::end(marks)},p.mark);
            if(choice==2 && p.image.empty()) modify=imageFile();
            else if(choice>=0) {p.mark=choice;modify=true;}
        }
        if(id==imageId) modify=imageFile();
        if(id==resetThemeId) {p=preset(draft.theme);modify=true;}
        if(id>=colorId && id<colorId+8) modify=pickColor(p.*swatches[id-colorId].field);
        if(id>=flagId && id<flagId+8) {
            bool& value=draft.*flags[id-flagId].field;
            value=!value;modify=true;
        }
        if(id==resetId) {draft=Profile{};modify=true;}
        if(id==exportId || id==importId) {
            auto path=browse(hwnd,L"Laptop Custom profile\0*.json\0",id==exportId);
            if(path.empty()) return;
            if(id==exportId) {
                auto issue=invalidProfile(draft);
                if(!issue.empty()) {error(issue);return;}
                if(auto e=writeProfile(path,draft,app.settings.enabled)) app.error(L"Export failed.",e);
                else notice=L"Profile exported";
            } else {
                Profile imported;bool enabled{};
                if(auto e=readProfile(path,imported,enabled)) {app.error(L"Import failed.",e);return;}
                imported.startup=draft.startup;draft=std::move(imported);modify=true;
            }
        }
        if(modify) {changed();preview.reset();}
        build(id);
    }
    Hit previewHit(LPARAM point) {
        auto anchor=previewAnchor();float f=previewScale();
        return hit({(GET_X_LPARAM(point)-anchor.x)/f,(GET_Y_LPARAM(point)-anchor.y)/f},true,group,draft);
    }
    void select(Hit from,Hit to) {
        if(from.zone!=to.zone) return;
        if(to.zone==Zone::center) tab=1;
        else if(to.zone==Zone::category || to.zone==Zone::command) {
            if(from.index!=to.index) {
                auto move=[&](auto& rows) {
                    auto value=std::move(rows[from.index]);
                    rows.erase(rows.begin()+from.index);
                    rows.insert(rows.begin()+to.index,std::move(value));
                };
                if(to.zone==Zone::category) move(draft.menu);else move(category().items);
                changed();
            }
            if(to.zone==Zone::category) {group=to.index;item=0;} else item=to.index;
            tab=0;
        } else return;
        build();
    }

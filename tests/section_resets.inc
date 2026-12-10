void testSectionResets(const wchar_t* exe,Settings& config) {
    using radial::Profile;
    Profile custom;
    custom.menu[0].label=L"My apps";
    custom.menu.back().items.pop_back();
    custom.theme=1;
    for(auto& theme:custom.themes) {theme.mark=3;theme.accent=0x778899;}
    for(auto r:ranges) custom.*r.field=(custom.*r.field==r.high)?r.high-1:custom.*r.field+1;
    for(auto f:flags) custom.*f.field=!(custom.*f.field);
    custom.clickOpen=true; // A profile must have an opening gesture.
    const auto expectedFile=config.directory+L"\\reset-expected.json";
    auto contents=[](const std::wstring& path){
        std::ifstream file(fs::path(path),std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>());
    };
    const Profile defaults;
    for(int tab=0;tab<5;++tab) {
        check(!writeProfile(config.file,custom,false),"Cannot seed section reset profile");
        const auto saved=contents(config.file);
        Process app(exe);
        HWND editor=app.editor();
        auto expected=custom;
        if(tab==2) {
            // An unsaved menu edit must survive resetting a different page.
            send(GetDlgItem(editor,225),WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Pending menu name"));
            expected.menu[0].label=L"Pending menu name";
        }
        if(tab) click(editor,200+tab);
        until([&]{return GetDlgItem(editor,370+tab)!=nullptr;},"Missing section reset button");
        click(editor,370+tab);
        if(!tab) {
            auto hasName=[&](const wchar_t* expectedName){
                wchar_t name[64]{};
                auto field=GetDlgItem(editor,225);
                return field && SendMessageW(field,WM_GETTEXT,64,reinterpret_cast<LPARAM>(name)) && !wcscmp(name,expectedName);
            };
            until([&]{return hasName(L"Apps");},"Menu reset did not update preview controls");
            check(contents(config.file)==saved,"Reset was saved before Apply");
            PostMessageW(editor,WM_COMMAND,MAKEWPARAM(211,BN_CLICKED),0);
            until([&]{return hasName(L"My apps");},"Revert did not undo menu reset");
            PostMessageW(editor,WM_COMMAND,MAKEWPARAM(370,BN_CLICKED),0);
            until([&]{return hasName(L"Apps");},"Second menu reset did not work");
            expected.menu=defaults.menu;
        } else if(tab==1) {
            expected.themes=defaults.themes;
        } else if(tab==2) {
            expected.size=defaults.size;expected.center=defaults.center;expected.font=defaults.font;
            expected.icons=defaults.icons;expected.x=defaults.x;expected.y=defaults.y;
            expected.spacing=defaults.spacing;expected.opacity=defaults.opacity;
            expected.glow=defaults.glow;expected.border=defaults.border;
            expected.hints=defaults.hints;expected.upright=defaults.upright;
        } else if(tab==3) {
            expected.hover=defaults.hover;expected.opening=defaults.opening;expected.submenu=defaults.submenu;
            expected.closing=defaults.closing;expected.leave=defaults.leave;expected.precision=defaults.precision;
            expected.hoverOpen=defaults.hoverOpen;expected.clickOpen=defaults.clickOpen;
            expected.animate=defaults.animate;expected.battery=defaults.battery;
        } else {
            expected.preview=defaults.preview;expected.startup=defaults.startup;
        }
        check(contents(config.file)==saved,"A tab reset changed the saved profile before Apply");
        check(!writeProfile(expectedFile,expected,false),"Cannot write reset expectation");
        auto expectedBytes=contents(expectedFile);
        PostMessageW(editor,WM_COMMAND,MAKEWPARAM(210,BN_CLICKED),0);
        until([&]{return contents(config.file)==expectedBytes;},"Section reset did not save the expected fields");
        send(editor,WM_CLOSE);app.exited();
    }
    fs::remove(expectedFile);
    std::puts("PASS All five tab resets, active theme, preservation of unrelated pending edits, Revert and Apply");
}

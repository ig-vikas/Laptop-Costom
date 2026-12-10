void testModeEditor(HWND editor, Settings& config) {
    RECT client{};GetClientRect(editor,&client);
    const float scale=client.right/990.f;
    const LPARAM modesWedge=MAKELPARAM(int(667*scale),int(492*scale));
    send(editor,WM_LBUTTONDOWN,MK_LBUTTON,modesWedge);
    send(editor,WM_LBUTTONUP,0,modesWedge);
    auto dialog=[&](HWND owner,int field) {
        HWND found{};
        until([&]{
            HWND candidate{};
            while((candidate=FindWindowExW(nullptr,candidate,L"#32770",nullptr))) {
                if(GetWindow(candidate,GW_OWNER)==owner && GetDlgItem(candidate,field)) {found=candidate;return true;}
            }
            return false;
        },"Missing mode editor dialog");
        return found;
    };
    auto chooseType=[&](HWND step,int index) {
        send(GetDlgItem(step,491),CB_SETCURSEL,index);
        send(step,WM_COMMAND,MAKEWPARAM(491,CBN_SELCHANGE),reinterpret_cast<LPARAM>(GetDlgItem(step,491)));
    };
    click(editor,246);
    auto mode=dialog(editor,481);
    send(GetDlgItem(mode,481),WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"Test routine"));
    // Modal child pickers are opened by their owner. Post the click so the
    // driver can interact with the nested dialog without waiting for it to close.
    auto press=[](HWND w,int id){PostMessageW(w,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(GetDlgItem(w,id)));};
    press(mode,483);
    auto step=dialog(mode,493);
    chooseType(step,1);
    send(GetDlgItem(step,493),WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"https://example.com/"));
    click(step,IDOK);
    until([&]{return send(GetDlgItem(mode,482),LB_GETCOUNT)==1;},"Website step missing");
    press(mode,483);
    step=dialog(mode,493);
    press(step,495);
    auto picker=dialog(step,472);
    until([&]{return IsWindowEnabled(GetDlgItem(picker,IDOK))!=FALSE;},"No installed apps for mode");
    click(picker,IDOK);
    until([&]{return IsWindowEnabled(step)!=FALSE;},"App picker did not close");
    click(step,IDOK);
    until([&]{return send(GetDlgItem(mode,482),LB_GETCOUNT)==2;},"Installed app step missing");
    click(mode,486);
    click(mode,IDOK);
    until([&]{wchar_t value[64]{};auto name=GetDlgItem(editor,235);
        return name && SendMessageW(name,WM_GETTEXT,64,reinterpret_cast<LPARAM>(value)) &&
            !lstrcmpW(value,L"Test routine") && GetDlgItem(editor,210);},"Mode missing from editor");
    press(editor,210);
    until([&]{return !config.load() && config.profile.menu.back().count()==6;},"New mode did not save");
    auto saved=config.profile.menu.back().items.back();
    auto steps=sequenceSteps(saved);
    check(saved.label==L"Test routine" && steps.size()==2 && steps[0].kind==radial::Kind::Installed &&
          steps[1].kind==radial::Kind::Website && validateAction(saved).empty(),"Mode changed during save");
    click(editor,247);
    mode=dialog(editor,481);
    click(mode,485);
    check(send(GetDlgItem(mode,482),LB_GETCOUNT)==1,"Could not remove a step");
    click(mode,IDCANCEL);
    until([&]{return !IsWindow(mode) && IsWindowEnabled(editor);},"Mode editor did not close");
    check(!config.load() && config.profile.menu.back().items.back().target==saved.target,"Cancel changed saved mode");
    std::puts("PASS Create, reorder, save and reopen a mode containing an installed app and website; cancel a removal");
}

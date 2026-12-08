    std::unique_ptr<device::Controller> devices;
    device::Values demo=device::example();
    device::Control dragging=device::Control::none;
    float dragAngle=0;
    int dragValue=-1,lastSent=-1;
    ULONGLONG lastWrite=0;
    void cancelDrag() {
        dragging=device::Control::none;
        dragValue=lastSent=-1;
    }
    bool hasControls() const {
        if(!expanded() || frame.category<0) return false;
        const auto& entries=profile.menu[frame.category].items;
        return std::any_of(entries.begin(),entries.end(),[](auto& e){return device::control(e)!=device::Control::none;});
    }
    void readDevices() {
        if(!hasControls()) return;
        if(profile.preview) frame.devices=demo;
        else if(devices) frame.devices=devices->snapshot();
        if(dragging!=device::Control::none && dragValue>=0)
            frame.devices.value[device::index(dragging)]=dragValue;
    }
    void enterControls() {
        KillTimer(window,deviceRefresh);
        if(!hasControls()) {devices.reset();return;}
        if(!profile.preview) {
            if(!devices) devices=std::make_unique<device::Controller>(window);
            devices->refresh();
            SetTimer(window,deviceRefresh,2500,nullptr);
        }
        readDevices();
    }
    Point pointer(LPARAM coords) const {
        const auto origin=menu.origin;
        return {(GET_X_LPARAM(coords)-origin.x)/scale,(GET_Y_LPARAM(coords)-origin.y)/scale};
    }
    void writeControl(device::Control key,int value) {
        if(profile.preview) {
            demo.value[device::index(key)]=value;
            if(key==device::Control::volume) demo.muted=false;
        } else if(devices && desktopActive()) devices->set(key,value);
    }
    void drag(LPARAM coords,bool final) {
        if(dragging==device::Control::none || !expanded()) return;
        if(!desktopActive()) {collapse();place();return;}
        int value=device::percent(device::local(pointer(coords),dragAngle).x);
        dragValue=value;
        auto now=GetTickCount64();
        if(value!=lastSent && (final || lastWrite==0 || now-lastWrite>=75)) {
            writeControl(dragging,value);lastSent=value;lastWrite=now;
        }
        frame.devices.value[device::index(dragging)]=value;
        if(dragging==device::Control::volume && value>0) frame.devices.muted=false;
        if(final) cancelDrag();
        render();
    }
    bool beginDrag(Hit hit,LPARAM coords) {
        if(!expanded() || hit.zone!=Zone::command || frame.category<0 || !desktopActive()) return false;
        auto key=device::control(profile.menu[frame.category].items[hit.index]);
        if(!device::slider(key) || frame.devices.value[device::index(key)]<0) return false;
        dragAngle=start(frame.category,profile)+(hit.index+.5f)*pitch(frame.category,profile);
        if(!device::onTrack(device::local(pointer(coords),dragAngle))) return false;
        KillTimer(window,change);KillTimer(window,depart);
        pending=-1;dragging=key;lastWrite=0;lastSent=-1;
        frame.item=hit.index;
        SetCapture(window);
        drag(coords,false);
        return true;
    }
    bool deviceClick(const Entry& entry) {
        auto key=device::control(entry);
        if(key==device::Control::none) return false;
        if(!desktopActive()) return true;
        int v=frame.devices.value[device::index(key)];
        // An unavailable control offers the existing Windows Settings action.
        if(v==device::unavailable || v==device::blocked) return false;
        if(v>=0 && !device::slider(key)) {
            writeControl(key,v?0:1);
            readDevices();
            render();
        }
        return true;
    }

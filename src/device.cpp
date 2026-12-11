#include "device.h"
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wbemidl.h>
#include <comdef.h>
#include <wrl/client.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <mutex>
#include <thread>
namespace lc::device {
using Microsoft::WRL::ComPtr;
using namespace winrt::Windows::Devices::Radios;
using Permission=winrt::Windows::Foundation::IAsyncOperation<RadioAccessStatus>;
namespace {
int audio(int requested,bool* muted) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioEndpointVolume> endpoint;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&enumerator))) ||
       FAILED(enumerator->GetDefaultAudioEndpoint(eRender,eMultimedia,&device)) ||
       FAILED(device->Activate(__uuidof(IAudioEndpointVolume),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(endpoint.GetAddressOf()))))
        return unavailable;
    BOOL silent{};
    if(FAILED(endpoint->GetMute(&silent))) return unavailable;
    if(requested>=0) {
        if(FAILED(endpoint->SetMasterVolumeLevelScalar(requested/100.f,nullptr))) return unavailable;
        if(requested>0 && silent && FAILED(endpoint->SetMute(FALSE,nullptr))) return unavailable;
        endpoint->GetMute(&silent);
    }
    float v{};
    if(FAILED(endpoint->GetMasterVolumeLevelScalar(&v))) return unavailable;
    if(muted) *muted=silent!=FALSE;
    return int(std::lround(std::clamp(v,0.f,1.f)*100));
}
ComPtr<IWbemClassObject> activeMonitor(IWbemServices* service,const wchar_t* query,const std::wstring& match={}) {
    ComPtr<IEnumWbemClassObject> rows;
    if(FAILED(service->ExecQuery(_bstr_t(L"WQL"),_bstr_t(query),WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,nullptr,&rows))) return {};
    for(;;) {
        ComPtr<IWbemClassObject> row;ULONG count{};
        if(rows->Next(1800,1,row.GetAddressOf(),&count)!=WBEM_S_NO_ERROR || !count) return {};
        _variant_t name;
        if(match.empty() || (SUCCEEDED(row->Get(L"InstanceName",0,&name,nullptr,nullptr)) &&
            name.vt==VT_BSTR && match==name.bstrVal)) return row;
    }
}
constexpr auto brightnessQuery=L"SELECT * FROM WmiMonitorBrightness WHERE Active=TRUE";
int brightness(int requested) {
    ComPtr<IWbemLocator> locator;ComPtr<IWbemServices> svc;
    if(FAILED(CoCreateInstance(CLSID_WbemLocator,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&locator))) ||
       FAILED(locator->ConnectServer(_bstr_t(L"ROOT\\WMI"),nullptr,nullptr,nullptr,WBEM_FLAG_CONNECT_USE_MAX_WAIT,nullptr,nullptr,&svc))) return unavailable;
    if(FAILED(CoSetProxyBlanket(svc.Get(),RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,nullptr,RPC_C_AUTHN_LEVEL_CALL,
                               RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE))) return unavailable;
    auto current=activeMonitor(svc.Get(),brightnessQuery);
    if(!current) return unavailable;
    _variant_t name;
    if(FAILED(current->Get(L"InstanceName",0,&name,nullptr,nullptr)) || name.vt!=VT_BSTR) return unavailable;
    if(requested>=0) {
        _variant_t levels;
        if(SUCCEEDED(current->Get(L"Level",0,&levels,nullptr,nullptr)) && levels.vt==(VT_ARRAY|VT_UI1)) {
            LONG low{},high{};
            if(SUCCEEDED(SafeArrayGetLBound(levels.parray,1,&low)) && SUCCEEDED(SafeArrayGetUBound(levels.parray,1,&high))) {
                int nearest=requested,delta=101;
                for(LONG i=low;i<=high;++i){BYTE n{};if(SUCCEEDED(SafeArrayGetElement(levels.parray,&i,&n)) && std::abs(requested-int(n))<delta){
                    nearest=n;delta=std::abs(requested-int(n));
                }}
                requested=nearest;
            }
        }
        auto methods=activeMonitor(svc.Get(),L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active=TRUE",name.bstrVal);
        _variant_t path;
        ComPtr<IWbemClassObject> cls,signature,args,result;
        if(!methods || FAILED(methods->Get(L"__PATH",0,&path,nullptr,nullptr)) || path.vt!=VT_BSTR ||
           FAILED(svc->GetObject(_bstr_t(L"WmiMonitorBrightnessMethods"),0,nullptr,&cls,nullptr)) ||
           FAILED(cls->GetMethod(L"WmiSetBrightness",0,&signature,nullptr)) || FAILED(signature->SpawnInstance(0,&args))) return unavailable;
        _variant_t timeout(0L),value(static_cast<BYTE>(requested));
        if(FAILED(args->Put(L"Timeout",0,&timeout,0)) || FAILED(args->Put(L"Brightness",0,&value,0)) ||
           FAILED(svc->ExecMethod(path.bstrVal,_bstr_t(L"WmiSetBrightness"),0,nullptr,args.Get(),&result,nullptr))) return unavailable;
        // Providers expose different ReturnValue types, including Boolean and
        // uint32. Verify the actual active panel instead of interpreting one
        // driver's success value as another driver's error code.
        for(int attempt=0;attempt<6;++attempt) {
            if(attempt) Sleep(35);
            current=activeMonitor(svc.Get(),brightnessQuery,name.bstrVal);
            _variant_t observed;
            if(current && SUCCEEDED(current->Get(L"CurrentBrightness",0,&observed,nullptr,nullptr)) &&
               static_cast<long>(observed)==requested) return requested;
        }
        return unavailable;
    }
    _variant_t value;
    if(!current || FAILED(current->Get(L"CurrentBrightness",0,&value,nullptr,nullptr))) return unavailable;
    return std::clamp(int(static_cast<long>(value)),0,100);
}
int radioValue(RadioState state) {
    return state==RadioState::On?1:state==RadioState::Off?0:unavailable;
}
int switchRadio(Control key,int desired,const Permission& permission) {
    if(!permission || permission.get()!=RadioAccessStatus::Allowed) return blocked;
    const auto kind=key==Control::wifi?RadioKind::WiFi:RadioKind::Bluetooth;
    for(auto radio:Radio::GetRadiosAsync().get()) if(radio.Kind()==kind && radioValue(radio.State())>=0) {
        if(radioValue(radio.State())==desired) return desired;
        auto result=radio.SetStateAsync(desired?RadioState::On:RadioState::Off).get();
        if(result!=RadioAccessStatus::Allowed) return blocked;
        for(int i=0;i<15 && radioValue(radio.State())!=desired;++i) Sleep(80);
        return radioValue(radio.State());
    }
    return unavailable;
}
}
int level(Control key,int requested,bool* muted) {
    if(!slider(key) || requested>100 || requested< -1) return unavailable;
    try {return key==Control::volume?audio(requested,muted):brightness(requested);}
    catch(...) {return unavailable;}
}
std::array<int,2> radios() {
    std::array<int,2> values{unavailable,unavailable};
    try {for(auto radio:Radio::GetRadiosAsync().get()) {
        auto kind=radio.Kind();
        int i=kind==RadioKind::Bluetooth?0:kind==RadioKind::WiFi?1:-1;
        if(i>=0 && values[i]<0) values[i]=radioValue(radio.State());
    }} catch(...) {}
    return values;
}

struct Controller::State:std::enable_shared_from_this<State> {
    HWND owner;
    std::mutex mutex;
    Values actual;
    std::array<int,4> wanted{-1,-1,-1,-1};
    std::array<unsigned,4> version{};
    std::array<bool,4> failed{};
    Permission permission{nullptr};
    bool read=false,running=false;
    explicit State(HWND window):owner(window){}
    // Guarded by mutex. At most one worker runs. Repeated slider samples replace
    // queued values, and a previous read cannot overwrite a newer drag position.
    void schedule() {
        if(running) return;
        running=true;
        try {std::thread([self=shared_from_this()]{self->work();}).detach();}
        catch(...) {running=false;actual.value.fill(unavailable);wanted.fill(-1);read=false;PostMessageW(owner,updated,0,0);}
    }
    void work() {
        const HRESULT init=RoInitialize(RO_INIT_MULTITHREADED);
        for(;;) {
            std::array<int,4> jobs;std::array<unsigned,4> revisions;
            Permission access{nullptr};bool refresh;
            {
                std::lock_guard lock(mutex);
                jobs=wanted;wanted.fill(-1);revisions=version;access=permission;refresh=read;read=false;
                if(!refresh && std::all_of(jobs.begin(),jobs.end(),[](int v){return v<0;})) {running=false;break;}
            }
            Values next;std::array<int,2> states{unavailable,unavailable};
            if(refresh && SUCCEEDED(init)) states=radios();
            for(int i=0;i<4;++i) {
                if(!refresh && jobs[i]<0) continue;
                auto key=static_cast<Control>(i);
                int value=unavailable;
                if(SUCCEEDED(init)) try {
                    value=slider(key)?level(key,jobs[i],&next.muted):
                        jobs[i]>=0?switchRadio(key,jobs[i],access):states[i-2];
                } catch(...) {value=jobs[i]>=0?blocked:unavailable;}
                std::lock_guard lock(mutex);
                if(version[i]!=revisions[i]) continue;
                if(jobs[i]>=0 && value<0) failed[i]=true;
                const int display=failed[i]?blocked:value;
                const bool changed=actual.value[i]!=display || (key==Control::volume && actual.muted!=next.muted);
                actual.value[i]=display;
                if(key==Control::volume) actual.muted=next.muted;
                if(owner && changed) PostMessageW(owner,updated,0,0);
            }
        }
        if(SUCCEEDED(init)) RoUninitialize();
    }
};
Controller::Controller(HWND owner):state(std::make_shared<State>(owner)){}
Controller::~Controller(){std::lock_guard lock(state->mutex);state->owner=nullptr;state->read=false;}
void Controller::refresh(){std::lock_guard lock(state->mutex);if(!state->running){state->read=true;state->schedule();}}
Values Controller::snapshot() const {std::lock_guard lock(state->mutex);return state->actual;}
void Controller::set(Control key,int value) {
    const int i=index(key);
    if(i<0 || i>=4 || value<0 || value>(slider(key)?100:1)) return;
    // Ignore a second press while Windows is processing the first transition.
    if(!slider(key)) {
        std::lock_guard lock(state->mutex);
        if(state->actual.value[i]<0) return;
    }
    Permission access{nullptr};
    if(!slider(key)) {
        {std::lock_guard lock(state->mutex);access=state->permission;}
        if(!access) try {access=Radio::RequestAccessAsync();} catch(...) {}
    }
    std::lock_guard lock(state->mutex);
    if(!slider(key)) state->permission=access;
    state->wanted[i]=value;++state->version[i];
    state->actual.value[i]=slider(key)?value:pending;
    state->schedule();
}
}

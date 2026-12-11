#include "device.h"
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <cstdio>
#include <roapi.h>
using namespace lc::device;
using Microsoft::WRL::ComPtr;

// Explicit opt-in only. Restores the exact endpoint scalar after exercising
// the production slider code. A muted endpoint is left alone.
bool testVolume() {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> endpoint;
    ComPtr<IAudioEndpointVolume> audio;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&enumerator))) ||
        FAILED(enumerator->GetDefaultAudioEndpoint(eRender,eMultimedia,&endpoint)) ||
        FAILED(endpoint->Activate(__uuidof(IAudioEndpointVolume),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(audio.GetAddressOf())))) return false;
    float saved{};BOOL mute{};
    if(FAILED(audio->GetMasterVolumeLevelScalar(&saved)) || FAILED(audio->GetMute(&mute))) return false;
    if(mute){std::puts("Volume write skipped on muted endpoint");return true;}
    int before=int(std::lround(saved*100));
    int chosen=before==100?99:before+1;
    int after=level(Control::volume,chosen);
    int observed=level(Control::volume);
    if(observed!=chosen && observed!=before) {std::puts("Endpoint changed externally, skipping restore");return false;}
    bool restored=SUCCEEDED(audio->SetMasterVolumeLevelScalar(saved,nullptr)) && level(Control::volume)==before;
    std::printf("Volume requested=%d returned=%d observed=%d restored=%d\n",chosen,after,observed,restored);
    return after==chosen && observed==chosen && restored;
}
int wmain(int argc,wchar_t** argv) {
    bool exercise=argc==2 && !wcscmp(argv[1],L"--test-sliders");
    if(FAILED(RoInitialize(RO_INIT_MULTITHREADED))) return 1;
    int volume=level(Control::volume),light=level(Control::brightness);
    auto state=radios();
    std::printf("Hardware read: volume=%d brightness=%d Bluetooth=%d Wi-Fi=%d\n",volume,light,state[0],state[1]);
    bool ok=true;
    if(exercise) {
        ok=testVolume();
        if(light>=0) {
            int target=light==100?99:light+1;
            int after=level(Control::brightness,target);
            Sleep(180);
            int actual=level(Control::brightness);
            bool restored=false;
            if(actual==target || actual==light) {
                level(Control::brightness,light);Sleep(180);restored=level(Control::brightness)==light;
            }
            std::printf("Brightness requested=%d returned=%d observed=%d restored=%d\n",target,after,actual,restored);
            ok=ok && after>=0 && actual==target && restored;
        } else ok=false;
    }
    RoUninitialize();return ok?0:1;
}

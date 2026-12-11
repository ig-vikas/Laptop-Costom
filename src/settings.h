#pragma once
#include <windows.h>
#include "radial.h"

namespace lc {
struct Settings {
    std::wstring directory,file,instance;
    bool enabled=false;
    radial::Profile profile;
    Settings();
    DWORD load();
    DWORD save(bool next);
    DWORD apply(const radial::Profile& next);
};
DWORD readProfile(const std::wstring& path,radial::Profile& profile,bool& enabled);
DWORD writeProfile(const std::wstring& path,const radial::Profile& profile,bool enabled);
std::wstring invalidProfile(const radial::Profile& profile);
struct Range {
    const wchar_t* key;
    const wchar_t* title;
    int radial::Profile::*field;
    int low,high;
};
inline constexpr Range ranges[]{
    {L"size",L"Menu scale (%)",&radial::Profile::size,65,160},
    {L"center",L"Center size (px)",&radial::Profile::center,32,56},
    {L"font",L"Text size (%)",&radial::Profile::font,80,125},
    {L"icons",L"Icon size (%)",&radial::Profile::icons,75,130},
    {L"x",L"From left (px)",&radial::Profile::x,8,320},
    {L"y",L"From bottom (px)",&radial::Profile::y,8,320},
    {L"spacing",L"Wedge gap",&radial::Profile::spacing,0,10},
    {L"opacity",L"Menu opacity (%)",&radial::Profile::opacity,45,100},
    {L"glow",L"Glow (%)",&radial::Profile::glow,0,100},
    {L"border",L"Rim (0.1 px)",&radial::Profile::border,0,30},
    {L"hover",L"Hover delay (ms)",&radial::Profile::hover,10,1500},
    {L"opening",L"Open (ms)",&radial::Profile::opening,10,800},
    {L"submenu",L"Submenu (ms)",&radial::Profile::submenu,10,800},
    {L"closing",L"Close (ms)",&radial::Profile::closing,10,800},
    {L"leave",L"Leave delay (ms)",&radial::Profile::leave,50,3000},
    {L"precision",L"Switch delay (ms)",&radial::Profile::precision,10,600}
};
struct Flag {const wchar_t* key; const wchar_t* label; bool radial::Profile::*field;};
inline constexpr Flag flags[]{
    {L"hoverOpen",L"Open on hover",&radial::Profile::hoverOpen},
    {L"clickOpen",L"Open on click",&radial::Profile::clickOpen},
    {L"animate",L"Animations",&radial::Profile::animate},
    {L"battery",L"Skip on battery",&radial::Profile::battery},
    {L"hints",L"Shortcut hints",&radial::Profile::hints},
    {L"upright",L"Level lower labels",&radial::Profile::upright},
    {L"preview",L"Preview commands only",&radial::Profile::preview},
    {L"startup",L"Start at sign-in when enabled",&radial::Profile::startup}
};
struct Swatch {const wchar_t* key; const wchar_t* title; unsigned radial::Palette::*field;};
inline constexpr Swatch swatches[]{
    {L"background",L"Background",&radial::Palette::background},
    {L"panel",L"Surface",&radial::Palette::panel},
    {L"accent",L"Primary",&radial::Palette::accent},
    {L"active",L"Highlight",&radial::Palette::active},
    {L"light",L"Rim",&radial::Palette::light},
    {L"text",L"Text",&radial::Palette::text},
    {L"muted",L"Secondary",&radial::Palette::muted},
    {L"edge",L"Dividers",&radial::Palette::edge}
};
}

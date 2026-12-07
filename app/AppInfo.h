#pragma once

#include "Version.h"

// names, identifiers and links of the app (as the user sees them)
namespace AppInfo
{
    constexpr const char*       Name            = "Sonora Play";
    constexpr const wchar_t*    NameW           = L"Sonora Play";
    constexpr const char*       Version         = SONORA_VERSION;

    // Windows toast notifications: the Start menu shortcut "Sonora Play.lnk" (made by the installer,
    // or by WinToast for a portable copy) carries this AppUserModelID
    constexpr const wchar_t*    AppUserModelId  = L"SonoraPlay.SonoraPlay";

    // HKCU\Software\Microsoft\Windows\CurrentVersion\Run value (shared with the installer)
    constexpr const wchar_t*    AutostartValueName = L"SonoraPlay";

    // named mutexes the installer looks for (AppMutex) to detect a running instance
    constexpr const wchar_t*    AppMutexName        = L"SonoraPlay_AppMutex";
    constexpr const wchar_t*    AppMutexNameGlobal  = L"Global\\SonoraPlay_AppMutex";

    // who makes Sonora Play (the About page, the version resource and the installer say the same)
    constexpr const char*       Author          = "Nursultan";
    constexpr const char*       AuthorUrl       = "https://github.com/nrksu1tan";

    constexpr const char*       RepositoryUrl   = "https://github.com/nrksu1tan/SonoraPlay";
    constexpr const char*       ReleasesUrl     = "https://github.com/nrksu1tan/SonoraPlay/releases/latest";

    // the app Sonora Play continues (config migration, single instance detection)
    constexpr const char*       LegacyName      = "ShairportQt";
}

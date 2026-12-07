#ifndef SONORA_PLAY_VERSION_H
#define SONORA_PLAY_VERSION_H

//
// The version of Sonora Play, used by the app (About dialog, update check) and by the Windows
// version resource (ShairportQt.rc), so this file must stay plain #defines which the resource compiler understands.
//
// CMake passes the version of project(SonoraPlay VERSION x.y.z) as the compile definitions SONORA_VERSION ("x.y.z"),
// SONORA_VERSION_MAJOR, SONORA_VERSION_MINOR and SONORA_VERSION_PATCH; the values below are just the fallback.
//
// Release tags on GitHub are "v<MAJOR>.<MINOR>.<PATCH>" and have to match this version,
// otherwise the update check reports the release as a new version (or never does).
//
#ifndef SONORA_VERSION_MAJOR
#define SONORA_VERSION_MAJOR        1
#endif
#ifndef SONORA_VERSION_MINOR
#define SONORA_VERSION_MINOR        1
#endif
#ifndef SONORA_VERSION_PATCH
#define SONORA_VERSION_PATCH        0
#endif

// "x.y.z" (the fallback has to match the numbers above)
#ifndef SONORA_VERSION
#define SONORA_VERSION              "1.1.0"
#endif

// version resource: FILEVERSION / PRODUCTVERSION (the strings are SONORA_VERSION)
#define SONORA_VERSION_RC           SONORA_VERSION_MAJOR,SONORA_VERSION_MINOR,SONORA_VERSION_PATCH,0

#endif

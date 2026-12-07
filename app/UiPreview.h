#pragma once

#include <QString>

//
// --ui-preview=<dir>: renders the windows and dialogs (light and dark, English and Russian) with sample
// data to PNG files, writes the app icon (.ico, .png) and exits. No network, no audio.
//
int RunUiPreview(int argc, char** argv, const QString& directory);

// --export-icon=<dir>: writes SonoraPlay.ico and SonoraPlay.png (the app icon, drawn in code) and exits
int RunIconExport(int argc, char** argv, const QString& directory);

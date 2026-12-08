#pragma once

#include <QString>

#include <string>

//
// A crash leaves a report behind: a minidump (the stacks of the threads, for the PDB of the release) and a short
// description (version, exception, module and offset). The next start offers to report it.
// Covered: unhandled exceptions, std::terminate, abort() (e.g. qFatal), invalid CRT parameters, pure virtual calls.
//
namespace CrashHandler
{
    // folder: e.g. %LOCALAPPDATA%\SonoraPlay\crashes (created); call once, early in main()
    void Install(const std::wstring& folder, const char* version);

    // the description of a crash since the last start (empty: none); it's reported only once
    QString TakeLastCrash();

    // the folder of the reports (empty: not installed)
    QString Folder();

    // (tests) writes a report as a crash would, without crashing
    void WriteTestReport();
}

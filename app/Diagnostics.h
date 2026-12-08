#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <string>

//
// What a bug report needs, without asking the user for it:
// - the recent log: always written (info and above, about 1 MB at most), so a report has the last events even
//   without "Write a log file";
// - Sanitize: addresses, IDs, e-mail addresses and known names are taken out before anything leaves the PC.
//
namespace Diagnostics
{
    // %LOCALAPPDATA%\SonoraPlay (created if needed); empty if there's no such folder
    std::wstring DataFolder();

    // adds the recent log to the default logger (call once, right after creating it, before EnableLogToFile)
    // (configName: the -config= of this instance, each instance has its own file)
    void EnableRecentLog(const std::string& configName);

    // the last lines of the recent log, oldest first (empty: none)
    QStringList RecentLogLines(int maxLines);

    // a text and what it's replaced with, e.g. the sender's name -> "<sender>"
    struct Secret
    {
        QString text;
        QString replacement;
    };

    // IPv4 and IPv6 addresses (<ip1>, <ip2>, ... the same address keeps its number), MAC addresses, long hex and
    // decimal IDs, GUIDs and e-mail addresses are replaced, and the secrets (case-insensitive, 3 characters and more)
    QString Sanitize(const QString& text, const QList<Secret>& secrets);

    // the user's name and the computer's name as secrets
    QList<Secret> SystemSecrets();
}

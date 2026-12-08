#include "Diagnostics.h"

#include <QFile>
#include <QHash>
#include <QRegularExpression>

#include <spdlog/spdlog.h>
#include <spdlog/sinks/rotating_file_sink.h>

#include <Windows.h>
#include <ShlObj.h>

#include <algorithm>

namespace Diagnostics
{
    namespace
    {
        constexpr size_t RecentLogSize = 512 * 1024;    // per file, two files

        std::wstring g_recentLog;   // the path of the current file (set once at the start)

        std::string ToAnsi(const std::wstring& text)
        {
            // (spdlog opens its files with narrow names: the ANSI code page, as GetHomeDirectoryA does)
            const int size = ::WideCharToMultiByte(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
            std::string result(static_cast<size_t>((std::max)(size, 0)), '\0');

            if (size > 0)
            {
                ::WideCharToMultiByte(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
            }
            return result;
        }

        QStringList LinesOf(const QString& path)
        {
            QFile file(path);

            if (!file.open(QIODevice::ReadOnly))
            {
                return {};
            }
            QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));

            for (QString& line : lines)
            {
                if (line.endsWith(QLatin1Char('\r')))
                {
                    line.chop(1);
                }
            }
            lines.removeAll(QString{});
            return lines;
        }
    }

    std::wstring DataFolder()
    {
        PWSTR path = nullptr;

        if (FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &path)) || !path)
        {
            ::CoTaskMemFree(path);
            return {};
        }
        std::wstring folder = std::wstring(path) + L"\\SonoraPlay";
        ::CoTaskMemFree(path);
        ::CreateDirectoryW(folder.c_str(), nullptr);
        return folder;
    }

    void EnableRecentLog(const std::string& configName)
    {
        const auto logger = spdlog::default_logger();
        const std::wstring data = DataFolder();

        if (!logger || data.empty())
        {
            return;
        }
        const std::wstring folder = data + L"\\logs";
        ::CreateDirectoryW(folder.c_str(), nullptr);

        std::wstring name = L"recent";

        for (const char c : configName)
        {
            // (only letters and digits come with -config=)
            name += static_cast<wchar_t>(c);
        }
        g_recentLog = folder + L"\\" + name + L".log";

        try
        {
            // (info and above, also while the log level is "debug": the file stays small and its events are the important ones)
            auto sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(ToAnsi(g_recentLog), RecentLogSize, 1, false);
            sink->set_level(spdlog::level::info);
            logger->sinks().insert(logger->sinks().begin(), std::move(sink));

            // a crash or a killed process mustn't lose the end of it
            logger->flush_on(spdlog::level::warn);
            spdlog::flush_every(std::chrono::seconds(2));
        }
        catch (const std::exception& e)
        {
            g_recentLog.clear();
            spdlog::warn("the recent log isn't available: {}", e.what());
        }
    }

    QStringList RecentLogLines(int maxLines)
    {
        if (g_recentLog.empty() || maxLines <= 0)
        {
            return {};
        }
        if (const auto logger = spdlog::default_logger())
        {
            logger->flush();
        }
        // spdlog's rotation: "recent.log" -> "recent.1.log"
        const QString current = QString::fromStdWString(g_recentLog);
        QString previous = current;
        previous.insert(previous.size() - 4, QStringLiteral(".1"));

        QStringList lines = LinesOf(current);

        if (lines.size() < maxLines)
        {
            lines = LinesOf(previous) + lines;
        }
        if (lines.size() > maxLines)
        {
            lines = lines.mid(lines.size() - maxLines);
        }
        return lines;
    }

    QString Sanitize(const QString& text, const QList<Secret>& secrets)
    {
        QString result = text;

        // the names first (the longest first: "Living Room PC" before "Living Room")
        QList<Secret> names;

        for (const Secret& secret : secrets)
        {
            if (secret.text.trimmed().size() >= 3)
            {
                names.append({ secret.text.trimmed(), secret.replacement });
            }
        }
        std::sort(names.begin(), names.end(), [](const Secret& a, const Secret& b) { return a.text.size() > b.text.size(); });

        for (const Secret& name : names)
        {
            result.replace(name.text, name.replacement, Qt::CaseInsensitive);
        }

        // e-mail addresses
        static const QRegularExpression email(QStringLiteral(R"([\w.+-]+@[\w-]+(\.[\w-]+)+)"));
        result.replace(email, QStringLiteral("<email>"));

        // host names of the local network ("Annas-iPhone.local.", as a DACP service resolves to): they name the
        // device and often its owner, and differ from the name the sender shows ("Anna's iPhone")
        // (not the service types: "_dacp._tcp.local.")
        static const QRegularExpression localHost(QStringLiteral(R"((?<![\w.@-])[A-Za-z0-9][\w-]*\.local\b\.?)"),
            QRegularExpression::CaseInsensitiveOption);
        result.replace(localHost, QStringLiteral("<host>"));

        // GUIDs
        static const QRegularExpression guid(QStringLiteral(
            R"(\{?\b[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}\b\}?)"));
        result.replace(guid, QStringLiteral("<id>"));

        // IPv6 addresses ("::" in it, or 7 colons) and MAC addresses (6 pairs): not times like 04:59:24
        static const QRegularExpression colons(QStringLiteral(R"((?<![\w:])[0-9A-Fa-f]{0,4}(?::[0-9A-Fa-f]{0,4}){2,7}(?:%\w+)?(?![\w:]))"));
        QHash<QString, QString> addresses;
        int ip6 = 0;
        int ip4 = 0;
        {
            QString out;
            qsizetype last = 0;
            auto it = colons.globalMatch(result);

            while (it.hasNext())
            {
                const auto match = it.next();
                const QString token = match.captured(0);
                const qsizetype colonCount = token.count(QLatin1Char(':'));
                static const QRegularExpression mac(QStringLiteral(R"(^[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}$)"));
                QString replacement;

                if (mac.match(token).hasMatch())
                {
                    replacement = QStringLiteral("<id>");
                }
                else if (token.contains(QStringLiteral("::")) || colonCount == 7)
                {
                    const QString key = token.toLower();

                    if (!addresses.contains(key))
                    {
                        addresses.insert(key, QStringLiteral("<ip6-%1>").arg(++ip6));
                    }
                    replacement = addresses.value(key);
                }
                else
                {
                    continue;
                }
                out += result.mid(last, match.capturedStart(0) - last) + replacement;
                last = match.capturedEnd(0);
            }
            out += result.mid(last);
            result = out;
        }

        // IPv4 addresses (each octet up to 255; not the loopback and "any" addresses)
        {
            static const QRegularExpression ipv4(QStringLiteral(R"((?<![\w.])(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})(?!\w|\.\d))"));
            QString out;
            qsizetype last = 0;
            auto it = ipv4.globalMatch(result);

            while (it.hasNext())
            {
                const auto match = it.next();
                bool valid = true;

                for (int i = 1; i <= 4; ++i)
                {
                    valid = valid && match.captured(i).toInt() <= 255;
                }
                const QString token = match.captured(0);

                if (!valid || token == QStringLiteral("127.0.0.1") || token == QStringLiteral("0.0.0.0"))
                {
                    continue;
                }
                if (!addresses.contains(token))
                {
                    addresses.insert(token, QStringLiteral("<ip%1>").arg(++ip4));
                }
                out += result.mid(last, match.capturedStart(0) - last) + addresses.value(token);
                last = match.capturedEnd(0);
            }
            out += result.mid(last);
            result = out;
        }

        // long IDs: hex (DACP-ID, device IDs) and decimal (Active-Remote)
        // (also after an underscore, which is no word boundary: "iTunes_Ctrl_14C3A8B2E5F6D7A9")
        static const QRegularExpression hexId(QStringLiteral(
            R"((?<![0-9A-Za-z])(?=[0-9A-Fa-f]*[A-Fa-f])(?=[0-9A-Fa-f]*\d)[0-9A-Fa-f]{12,}(?![0-9A-Za-z]))"));
        result.replace(hexId, QStringLiteral("<id>"));
        static const QRegularExpression decimalId(QStringLiteral(R"((?<![0-9A-Za-z])\d{9,}(?![0-9A-Za-z]))"));
        result.replace(decimalId, QStringLiteral("<id>"));
        return result;
    }

    QList<Secret> SystemSecrets()
    {
        QList<Secret> secrets;
        wchar_t buffer[512]{};
        DWORD size = static_cast<DWORD>(std::size(buffer));

        if (::GetUserNameW(buffer, &size))
        {
            secrets.append({ QString::fromWCharArray(buffer), QStringLiteral("<user>") });
        }
        size = static_cast<DWORD>(std::size(buffer));

        if (::GetComputerNameExW(ComputerNamePhysicalDnsHostname, buffer, &size))
        {
            secrets.append({ QString::fromWCharArray(buffer), QStringLiteral("<pc>") });
        }
        size = static_cast<DWORD>(std::size(buffer));

        if (::GetComputerNameW(buffer, &size))
        {
            secrets.append({ QString::fromWCharArray(buffer), QStringLiteral("<pc>") });
        }
        // the user's folder (its name may differ from the user name)
        if (const DWORD length = ::GetEnvironmentVariableW(L"USERPROFILE", buffer, static_cast<DWORD>(std::size(buffer)));
            length > 0 && length < std::size(buffer))
        {
            const QString profile = QString::fromWCharArray(buffer);
            const QString folderName = profile.section(QLatin1Char('\\'), -1);

            if (!folderName.isEmpty())
            {
                secrets.append({ folderName, QStringLiteral("<user>") });
            }
        }
        return secrets;
    }
}

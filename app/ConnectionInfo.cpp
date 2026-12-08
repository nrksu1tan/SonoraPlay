#include "ConnectionInfo.h"

#include <QStringList>

namespace
{
    const QString Separator = QStringLiteral(" | ");
    const QString Dot = QStringLiteral(" · ");
}

namespace ConnectionInfo
{
    QString Short(const QString& info)
    {
        const QStringList parts = info.split(Separator, Qt::SkipEmptyParts);

        if (parts.isEmpty())
        {
            return {};
        }
        QString result = parts.front().trimmed();

        for (int i = 1; i < parts.size(); ++i)
        {
            if (parts[i].contains(QStringLiteral(" Hz")))
            {
                result += Separator + parts[i].trimmed();
                break;
            }
        }
        return result;
    }

    QString Protocol(const QString& info)
    {
        const QStringList parts = info.split(Separator, Qt::SkipEmptyParts);

        if (parts.isEmpty())
        {
            return {};
        }
        // "AirPlay 1 (RAOP)" -> "AirPlay 1"
        QString protocol = parts.front().trimmed();
        const qsizetype bracket = protocol.indexOf(QStringLiteral(" ("));

        if (bracket > 0)
        {
            protocol.truncate(bracket);
        }
        return protocol;
    }

    QString Format(const QString& info)
    {
        const QStringList parts = info.split(Separator, Qt::SkipEmptyParts);

        for (int i = 1; i < parts.size(); ++i)
        {
            if (!parts[i].contains(QStringLiteral(" Hz")))
            {
                continue;
            }
            // "ALAC 48000 Hz, 24-bit, 2 ch -> 48000 Hz 24-bit" / "... (announced)"
            QString format = parts[i].section(QStringLiteral(" -> "), 0, 0).trimmed();
            const qsizetype announced = format.indexOf(QStringLiteral(" ("));

            if (announced > 0)
            {
                format.truncate(announced);
            }
            const QStringList fields = format.split(QStringLiteral(", "), Qt::SkipEmptyParts);

            if (fields.isEmpty())
            {
                return {};
            }
            // "ALAC 48000 Hz" -> "ALAC 48 kHz"
            const QStringList codecAndRate = fields.front().split(QLatin1Char(' '), Qt::SkipEmptyParts);
            QString result = codecAndRate.value(0);
            bool ok = false;
            const int rate = codecAndRate.value(1).toInt(&ok);

            if (ok && rate > 0)
            {
                const QString kHz = rate % 1000 == 0 ? QString::number(rate / 1000) : QString::number(rate / 1000., 'f', 1);
                result += QStringLiteral(" ") + kHz + QStringLiteral(" kHz");
            }
            // the bit depth tells something for lossless audio only
            if (fields.size() > 1 && !codecAndRate.value(0).startsWith(QStringLiteral("AAC")))
            {
                result += Dot + fields[1].trimmed();
            }
            return result;
        }
        return {};
    }

    Scope SoundScope(const QString& info, const QString& senderDetails)
    {
        const QStringList parts = info.split(Separator, Qt::SkipEmptyParts);

        if (parts.isEmpty())
        {
            return Scope::Unknown;
        }
        const QString protocol = parts.front().trimmed();

        if (protocol.startsWith(QStringLiteral("AirPlay 2")))
        {
            // "buffered (TCP)" / "realtime (RTP/UDP)"
            const QString stream = parts.value(1).trimmed();

            if (stream.startsWith(QStringLiteral("buffered")))
            {
                return Scope::OneApp;
            }
            if (stream.startsWith(QStringLiteral("realtime")))
            {
                return Scope::AllSound;
            }
            return Scope::Unknown;
        }
        if (protocol.startsWith(QStringLiteral("AirPlay 1")))
        {
            // "AirPlay 1, iTunes/12.13 (Windows; ...)": the user agent follows the protocol
            const QString agent = senderDetails.section(QStringLiteral(", "), 1).trimmed();

            if (agent.startsWith(QStringLiteral("iTunes/")) || agent.startsWith(QStringLiteral("Music/")))
            {
                return Scope::OneApp;
            }
            return Scope::AllSound;
        }
        return Scope::Unknown;
    }

    QString Compact(const QString& info)
    {
        const QString protocol = Protocol(info);
        const QString format = Format(info);

        if (protocol.isEmpty() || format.isEmpty())
        {
            return protocol;
        }
        return protocol + Dot + format;
    }
}

#include <gtest/gtest.h>

#include "Diagnostics.h"

using Diagnostics::Sanitize;
using Diagnostics::Secret;

namespace
{
    QString Clean(const char* text, const QList<Secret>& secrets = {})
    {
        return Sanitize(QString::fromUtf8(text), secrets);
    }
}

TEST(Diagnostics, AddressesAreNumbered)
{
    // the same address: the same number (in every line), another one: the next number
    EXPECT_EQ(Clean("SETUP from 192.168.1.23 port 7000\nRECORD from 192.168.1.23\nDACP at 10.0.0.5."),
        QStringLiteral("SETUP from <ip1> port 7000\nRECORD from <ip1>\nDACP at <ip2>."));
}

TEST(Diagnostics, LoopbackAndVersionsStay)
{
    EXPECT_EQ(Clean("bound to 0.0.0.0 and 127.0.0.1"), QStringLiteral("bound to 0.0.0.0 and 127.0.0.1"));
    EXPECT_EQ(Clean("Sonora Play 1.2.0, Qt 6.8.1, AirPlay 870.14.1"), QStringLiteral("Sonora Play 1.2.0, Qt 6.8.1, AirPlay 870.14.1"));
    EXPECT_EQ(Clean("not an address: 300.1.2.3"), QStringLiteral("not an address: 300.1.2.3"));
}

TEST(Diagnostics, TimesStay)
{
    const char* line = "[2026-12-08 04:59:24.123] [info] latency 2205 ms, 44100 Hz, 12:30";
    EXPECT_EQ(Clean(line), QString::fromUtf8(line));
}

TEST(Diagnostics, Ipv6AndMacAreTakenOut)
{
    EXPECT_EQ(Clean("from fe80::1c2b:3aff:fe4d:5e6f%12 and fe80::1C2B:3AFF:FE4D:5E6F%12"),
        QStringLiteral("from <ip6-1> and <ip6-1>"));
    EXPECT_EQ(Clean("2001:0db8:85a3:0000:0000:8a2e:0370:7334"), QStringLiteral("<ip6-1>"));
    EXPECT_EQ(Clean("deviceid=AA:BB:CC:11:22:33"), QStringLiteral("deviceid=<id>"));
}

TEST(Diagnostics, IdsAreTakenOut)
{
    EXPECT_EQ(Clean("DACP-ID: 14C3A8B2E5F6D7A9"), QStringLiteral("DACP-ID: <id>"));
    EXPECT_EQ(Clean("Active-Remote: 1986535575"), QStringLiteral("Active-Remote: <id>"));
    EXPECT_EQ(Clean("adapter {4D36E972-E325-11CE-BFC1-08002BE10318}"), QStringLiteral("adapter <id>"));

    // (an underscore before the ID is no word boundary)
    EXPECT_EQ(Clean("registered: iTunes_Ctrl_14C3A8B2E5F6D7A9._dacp._tcp.local."), QStringLiteral("registered: iTunes_Ctrl_<id>._dacp._tcp.local."));

    // (short numbers and words stay)
    EXPECT_EQ(Clean("seq 12345678, rtptime 4021, deadbeef"), QStringLiteral("seq 12345678, rtptime 4021, deadbeef"));
}

TEST(Diagnostics, NamesAndEmailsAreTakenOut)
{
    const QList<Secret> secrets{
        { QStringLiteral("Living Room"), QStringLiteral("<receiver>") },
        { QStringLiteral("Living Room PC"), QStringLiteral("<pc>") },
        { QStringLiteral("Anna's iPhone"), QStringLiteral("<sender>") },
        { QStringLiteral("ab"), QStringLiteral("<short>") },    // (too short: words would go)
    };
    EXPECT_EQ(Clean("anna's iphone connected to Living Room on LIVING ROOM PC, mail anna.k+x@example.co.uk", secrets),
        QStringLiteral("<sender> connected to <receiver> on <pc>, mail <email>"));
    EXPECT_EQ(Clean("about the cable", secrets), QStringLiteral("about the cable"));
}

TEST(Diagnostics, LocalHostNamesAreTakenOut)
{
    // (the host name of the sender isn't the name it shows: "Anna's iPhone")
    EXPECT_EQ(Clean("resolved dacp service iTunes_Ctrl_14C3A8B2E5F6D7A9 to: Annas-iPhone.local., 3689 - Fullname: x._dacp._tcp.local."),
        QStringLiteral("resolved dacp service iTunes_Ctrl_<id> to: <host>, 3689 - Fullname: x._dacp._tcp.local."));
    EXPECT_EQ(Clean("about the local network, locale ru_RU"), QStringLiteral("about the local network, locale ru_RU"));
}

TEST(Diagnostics, SystemSecretsHaveTheUser)
{
    const QList<Secret> secrets = Diagnostics::SystemSecrets();
    const QString user = qEnvironmentVariable("USERNAME");

    if (user.size() >= 3)
    {
        const QString clean = Sanitize(QStringLiteral("C:\\Users\\%1\\AppData").arg(user), secrets);
        EXPECT_FALSE(clean.contains(user, Qt::CaseInsensitive)) << clean.toStdString();
    }
}

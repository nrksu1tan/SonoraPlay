#include <gtest/gtest.h>

#include "ConnectionInfo.h"

namespace
{
    const QString Dot = QStringLiteral(" · ");

    const QString AirPlay2Alac = QStringLiteral("AirPlay 2 | buffered (TCP) | ALAC 48000 Hz, 24-bit, 2 ch -> 48000 Hz 24-bit | encrypted");
    const QString AirPlay2Aac = QStringLiteral("AirPlay 2 | buffered (TCP) | AAC 44100 Hz, 16-bit, 2 ch -> 44100 Hz 16-bit");
    const QString AirPlay1 = QStringLiteral("AirPlay 1 (RAOP) | realtime (UDP) | ALAC 44100 Hz, 16-bit, 2 ch (announced) | AES");
}

TEST(ConnectionInfo, EmptyWithoutConnection)
{
    EXPECT_TRUE(ConnectionInfo::Short({}).isEmpty());
    EXPECT_TRUE(ConnectionInfo::Compact({}).isEmpty());
    EXPECT_TRUE(ConnectionInfo::Protocol({}).isEmpty());
    EXPECT_TRUE(ConnectionInfo::Format({}).isEmpty());
}

TEST(ConnectionInfo, ProtocolDropsTheDetailsInBrackets)
{
    EXPECT_EQ(ConnectionInfo::Protocol(AirPlay1), QStringLiteral("AirPlay 1"));
    EXPECT_EQ(ConnectionInfo::Protocol(AirPlay2Alac), QStringLiteral("AirPlay 2"));
}

TEST(ConnectionInfo, LosslessShowsTheBitDepth)
{
    EXPECT_EQ(ConnectionInfo::Format(AirPlay2Alac), QStringLiteral("ALAC 48 kHz") + Dot + QStringLiteral("24-bit"));
    EXPECT_EQ(ConnectionInfo::Compact(AirPlay2Alac), QStringLiteral("AirPlay 2") + Dot + QStringLiteral("ALAC 48 kHz") + Dot + QStringLiteral("24-bit"));
}

TEST(ConnectionInfo, AacHasNoBitDepth)
{
    EXPECT_EQ(ConnectionInfo::Format(AirPlay2Aac), QStringLiteral("AAC 44.1 kHz"));
}

TEST(ConnectionInfo, AnnouncedFormatOfAirPlay1)
{
    EXPECT_EQ(ConnectionInfo::Format(AirPlay1), QStringLiteral("ALAC 44.1 kHz") + Dot + QStringLiteral("16-bit"));
    EXPECT_EQ(ConnectionInfo::Compact(AirPlay1), QStringLiteral("AirPlay 1") + Dot + QStringLiteral("ALAC 44.1 kHz") + Dot + QStringLiteral("16-bit"));
}

TEST(ConnectionInfo, OddSampleRates)
{
    EXPECT_EQ(ConnectionInfo::Format(QStringLiteral("AirPlay 2 | x | ALAC 88200 Hz, 24-bit, 2 ch")), QStringLiteral("ALAC 88.2 kHz") + Dot + QStringLiteral("24-bit"));
    EXPECT_EQ(ConnectionInfo::Format(QStringLiteral("AirPlay 2 | x | ALAC 96000 Hz, 24-bit, 2 ch")), QStringLiteral("ALAC 96 kHz") + Dot + QStringLiteral("24-bit"));
    EXPECT_EQ(ConnectionInfo::Format(QStringLiteral("AirPlay 2 | x | ALAC 22050 Hz, 16-bit, 2 ch")), QStringLiteral("ALAC 22.1 kHz") + Dot + QStringLiteral("16-bit"));
}

TEST(ConnectionInfo, ProtocolOnlyWithoutFormat)
{
    const QString info = QStringLiteral("AirPlay 2 | buffered (TCP)");
    EXPECT_EQ(ConnectionInfo::Compact(info), QStringLiteral("AirPlay 2"));
    EXPECT_TRUE(ConnectionInfo::Format(info).isEmpty());
    EXPECT_EQ(ConnectionInfo::Short(info), QStringLiteral("AirPlay 2"));
}

TEST(ConnectionInfo, MalformedPartsDontCrash)
{
    for (const QString& info : { QStringLiteral(" | "), QStringLiteral("|||"), QStringLiteral("AirPlay 2 |  Hz"),
        QStringLiteral("AirPlay 2 | ALAC x Hz"), QStringLiteral("AirPlay 2 | , Hz,"), QStringLiteral(" Hz | Hz") })
    {
        EXPECT_NO_THROW(ConnectionInfo::Compact(info)) << info.toStdString();
        EXPECT_NO_THROW(ConnectionInfo::Short(info)) << info.toStdString();
    }
    EXPECT_EQ(ConnectionInfo::Format(QStringLiteral("AirPlay 2 | ALAC x Hz")), QStringLiteral("ALAC"));
}

TEST(ConnectionInfo, ShortKeepsTheFirstFormat)
{
    EXPECT_EQ(ConnectionInfo::Short(AirPlay2Aac), QStringLiteral("AirPlay 2 | AAC 44100 Hz, 16-bit, 2 ch -> 44100 Hz 16-bit"));
    EXPECT_EQ(ConnectionInfo::Short(AirPlay1), QStringLiteral("AirPlay 1 (RAOP) | ALAC 44100 Hz, 16-bit, 2 ch (announced)"));
}

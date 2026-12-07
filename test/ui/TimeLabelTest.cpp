#include <gtest/gtest.h>

#include "TimeLabel.h"
#include "UiTestSupport.h"

#include <QApplication>
#include <QMouseEvent>

using namespace uitest;

TEST(TimeLabel, Format)
{
    EXPECT_EQ(TimeLabel::FormatTimeInfo(0), QStringLiteral("0:00"));
    EXPECT_EQ(TimeLabel::FormatTimeInfo(5), QStringLiteral("0:05"));
    EXPECT_EQ(TimeLabel::FormatTimeInfo(59), QStringLiteral("0:59"));
    EXPECT_EQ(TimeLabel::FormatTimeInfo(60), QStringLiteral("1:00"));
    EXPECT_EQ(TimeLabel::FormatTimeInfo(151), QStringLiteral("2:31"));
    EXPECT_EQ(TimeLabel::FormatTimeInfo(3599), QStringLiteral("59:59"));
    EXPECT_EQ(TimeLabel::FormatTimeInfo(3600), QStringLiteral("1:00:00"));
    EXPECT_EQ(TimeLabel::FormatTimeInfo(3661), QStringLiteral("1:01:01"));
    EXPECT_EQ(TimeLabel::FormatTimeInfo(36000 + 59), QStringLiteral("10:00:59"));
}

TEST(TimeLabel, NegativeIsZero)
{
    EXPECT_EQ(TimeLabel::FormatTimeInfo(-1), QStringLiteral("0:00"));
    EXPECT_EQ(TimeLabel::FormatTimeInfo(-3700), QStringLiteral("0:00"));
}

TEST(TimeLabel, Prefix)
{
    EXPECT_EQ(TimeLabel::FormatTimeInfo(151, "\xE2\x88\x92"), QString::fromUtf8("\xE2\x88\x92" "2:31"));
}

TEST(TimeLabel, RemainingByDefault)
{
    auto config = MakeConfig();
    TimeLabel label(config, TimeLabel::undefinedTimeLabel);
    label.SetValue(94, 245);
    EXPECT_EQ(label.text(), QString::fromUtf8("\xE2\x88\x92" "2:31"));
}

TEST(TimeLabel, ClickShowsTheTotal)
{
    auto config = MakeConfig();
    TimeLabel label(config, TimeLabel::undefinedTimeLabel);
    label.SetValue(94, 245);

    QMouseEvent press(QEvent::MouseButtonPress, QPointF(2, 2), QPointF(2, 2), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&label, &press);
    EXPECT_EQ(label.text(), QStringLiteral("4:05"));
    EXPECT_FALSE(VariantValue::Key("RemainTimeMode").TryGet<bool>(config).value_or(true));

    // (kept for the next track)
    TimeLabel other(config, TimeLabel::undefinedTimeLabel);
    other.SetValue(10, 100);
    EXPECT_EQ(other.text(), QStringLiteral("1:40"));
}

TEST(TimeLabel, UnknownLength)
{
    auto config = MakeConfig();
    TimeLabel label(config, TimeLabel::undefinedTimeLabel);

    for (const auto& [current, total] : { std::pair{ 10, 0 }, std::pair{ 300, 200 }, std::pair{ -1, 200 } })
    {
        label.SetValue(current, total);
        EXPECT_EQ(label.text(), TimeLabel::undefinedTimeLabel) << current << "/" << total;
    }
}

TEST(TimeLabel, ClickWithoutLengthChangesNothing)
{
    auto config = MakeConfig();
    TimeLabel label(config, TimeLabel::undefinedTimeLabel);
    label.SetValue(10, 0);

    QMouseEvent press(QEvent::MouseButtonPress, QPointF(2, 2), QPointF(2, 2), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&label, &press);
    EXPECT_FALSE(VariantValue::Key("RemainTimeMode").Has(config));
}

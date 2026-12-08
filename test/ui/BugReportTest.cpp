#include <gtest/gtest.h>

#include "BugReportDlg.h"
#include "UiTestSupport.h"
#include "localization/StringIDs.h"
#include "ui/Controls.h"

#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QUrl>
#include <QUrlQuery>

using namespace uitest;
using Kind = BugReportDlg::Kind;

namespace
{
    QUrlQuery QueryOf(const QString& url)
    {
        return QUrlQuery(QUrl::fromEncoded(url.toLatin1()));
    }

    QString Value(const QUrlQuery& query, const char* key)
    {
        return query.queryItemValue(QString::fromLatin1(key), QUrl::FullyDecoded);
    }

    BugReportDlg::Input SampleInput()
    {
        BugReportDlg::Input input;
        input.systemDetails = QStringLiteral("Sonora Play 1.2.0 (installed)");
        input.log = { QStringLiteral("[info] RTSP SETUP from <ip1>"), QStringLiteral("[info] RECORD") };
        return input;
    }

    QStringList ManyLines(int count)
    {
        QStringList lines;

        for (int i = 0; i < count; ++i)
        {
            lines << QStringLiteral("[2026-12-08 10:00:00.000] [info] line %1 of the log, some words to make it longer").arg(i);
        }
        return lines;
    }
}

TEST(BugReport, IssueUrlFillsTheForm)
{
    const QString url = BugReportDlg::IssueUrl(Kind::NoSound, QStringLiteral("No sound after a pause\nSecond line"),
        QStringLiteral("iPhone15,2, iOS 18.1"), QStringLiteral("Sonora Play 1.2.0"), { QStringLiteral("a"), QStringLiteral("b") });
    EXPECT_TRUE(url.startsWith(QStringLiteral("https://github.com/nrksu1tan/SonoraPlay/issues/new?")));

    const QUrlQuery query = QueryOf(url);
    EXPECT_EQ(query.queryItemValue(QStringLiteral("template")), QStringLiteral("bug_report.yml"));
    EXPECT_EQ(Value(query, "title"), QStringLiteral("[No sound] No sound after a pause"));
    EXPECT_EQ(Value(query, "kind"), QStringLiteral("No sound"));
    EXPECT_EQ(Value(query, "what"), QStringLiteral("No sound after a pause\nSecond line"));
    EXPECT_EQ(Value(query, "device"), QStringLiteral("iPhone15,2, iOS 18.1"));
    EXPECT_EQ(Value(query, "system"), QStringLiteral("Sonora Play 1.2.0"));
    EXPECT_EQ(Value(query, "log"), QStringLiteral("a\nb"));
}

TEST(BugReport, EveryKindHasItsOwnKey)
{
    // (the options of the "kind" dropdown of .github/ISSUE_TEMPLATE/bug_report.yml)
    QStringList keys;

    for (int i = 0; i < static_cast<int>(Kind::Count); ++i)
    {
        const QString key = Value(QueryOf(BugReportDlg::IssueUrl(static_cast<Kind>(i), QStringLiteral("x"), {}, {}, {})), "kind");
        EXPECT_FALSE(key.isEmpty());
        EXPECT_FALSE(keys.contains(key)) << key.toStdString();
        keys << key;
    }
}

TEST(BugReport, SpecialCharactersSurvive)
{
    // ("+" would become a space, "&" and "#" would end the value)
    const QString what = QStringLiteral("AirPlay 1 + 2 & C++ #42 100% éж ?x=1");
    const QString url = BugReportDlg::IssueUrl(Kind::Other, what, {}, {}, {});
    EXPECT_EQ(Value(QueryOf(url), "what"), what);
    EXPECT_FALSE(url.contains(QLatin1Char('+')));
}

TEST(BugReport, EmptyPartsAreLeftOut)
{
    const QUrlQuery query = QueryOf(BugReportDlg::IssueUrl(Kind::Other, QStringLiteral("x"), QStringLiteral("  "), {}, {}));
    EXPECT_FALSE(query.hasQueryItem(QStringLiteral("device")));
    EXPECT_FALSE(query.hasQueryItem(QStringLiteral("system")));
    EXPECT_FALSE(query.hasQueryItem(QStringLiteral("log")));
}

TEST(BugReport, LongTextsAreCut)
{
    const QString url = BugReportDlg::IssueUrl(Kind::Other, QString(20000, QLatin1Char('a')), {}, QStringLiteral("details"), {});
    EXPECT_LE(url.size(), BugReportDlg::MaxUrlLength);
    EXPECT_LE(Value(QueryOf(url), "title").size(), 70 + 20);
}

TEST(BugReport, LongRussianTextsAreCutToTheEncodedLimit)
{
    // (a Cyrillic letter takes six characters of the URL: 1500 of them are more than the limit already)
    const QString what = QString(1500, QChar(0x0436));
    const QString url = BugReportDlg::IssueUrl(Kind::Other, what, {}, QStringLiteral("details"), { QStringLiteral("a line of the log") });
    EXPECT_LE(url.size(), BugReportDlg::MaxUrlLength);

    const QString sent = Value(QueryOf(url), "what");
    EXPECT_GT(sent.size(), 500);
    EXPECT_TRUE(sent.endsWith(QChar(0x2026)));
    EXPECT_TRUE(what.startsWith(sent.chopped(1)));
    EXPECT_EQ(Value(QueryOf(url), "system"), QStringLiteral("details"));
}

TEST(BugReport, TheLogKeepsItsNewestLinesWithinTheLimit)
{
    const QStringList log = ManyLines(300);
    const QString url = BugReportDlg::IssueUrl(Kind::Stutter, QStringLiteral("It stutters"), QStringLiteral("iPad"),
        QStringLiteral("Sonora Play 1.2.0"), log);
    EXPECT_LE(url.size(), BugReportDlg::MaxUrlLength);

    const QStringList sent = Value(QueryOf(url), "log").split(QLatin1Char('\n'));
    ASSERT_FALSE(sent.isEmpty());
    EXPECT_LT(sent.size(), log.size());

    // the newest lines, in their order, without a gap
    EXPECT_EQ(sent.last(), log.last());
    EXPECT_EQ(sent, log.mid(log.size() - sent.size()));
}

TEST(BugReport, AShortLogIsSentWhole)
{
    const QStringList log = ManyLines(5);
    EXPECT_EQ(Value(QueryOf(BugReportDlg::IssueUrl(Kind::Other, QStringLiteral("x"), {}, {}, log)), "log"),
        log.join(QLatin1Char('\n')));
}

TEST(BugReport, NeedsADescription)
{
    auto config = MakeConfig();
    BugReportDlg dlg([&config](int id) { return S(config, id); }, SampleInput(), nullptr);
    ShowOffscreen(&dlg);
    EXPECT_FALSE(dlg.OpenButton()->isEnabled());

    dlg.WhatField()->setPlainText(QStringLiteral("   "));
    EXPECT_FALSE(dlg.OpenButton()->isEnabled());

    dlg.WhatField()->setPlainText(QStringLiteral("The sound stutters"));
    EXPECT_TRUE(dlg.OpenButton()->isEnabled());
    dlg.reject();
}

TEST(BugReport, ReportAddsTheDetailsAndTheLogOnlyWhenWanted)
{
    auto config = MakeConfig();
    BugReportDlg dlg([&config](int id) { return S(config, id); }, SampleInput(), nullptr);
    dlg.SetKind(Kind::NoSound);
    dlg.WhatField()->setPlainText(QStringLiteral("No sound"));
    dlg.DeviceField()->setText(QStringLiteral("iPad"));

    QString report = dlg.Report();
    EXPECT_TRUE(report.contains(QStringLiteral("### Problem\n\nNo sound")));
    EXPECT_TRUE(report.contains(QStringLiteral("Sonora Play 1.2.0 (installed)")));
    EXPECT_TRUE(report.contains(QStringLiteral("iPad")));
    EXPECT_TRUE(report.contains(QStringLiteral("RTSP SETUP from <ip1>")));

    dlg.DetailsSwitch()->click();
    report = dlg.Report();
    EXPECT_FALSE(report.contains(QStringLiteral("Sonora Play 1.2.0 (installed)")));
    EXPECT_FALSE(report.contains(QStringLiteral("RTSP SETUP")));
    EXPECT_TRUE(report.contains(QStringLiteral("No sound")));
}

TEST(BugReport, TheSenderIsFilledIn)
{
    auto config = MakeConfig();
    BugReportDlg::Input input = SampleInput();
    input.device = QStringLiteral("iPhone16,1, iPhone OS 18.2, AirPlay 870.14.1");
    BugReportDlg dlg([&config](int id) { return S(config, id); }, input, nullptr);
    EXPECT_EQ(dlg.DeviceField()->text(), input.device);
    EXPECT_EQ(dlg.CurrentKind(), Kind::Other);
}

TEST(BugReport, EachKindHasItsAnswer)
{
    auto config = MakeConfig();
    BugReportDlg dlg([&config](int id) { return S(config, id); }, SampleInput(), nullptr);
    ShowOffscreen(&dlg);
    EXPECT_EQ(dlg.KindChoice()->Count(), static_cast<int>(Kind::Count));

    // something else: no answer
    EXPECT_FALSE(dlg.TipLabel()->isVisible());

    // video, YouTube on the iPhone: the AirPlay mode
    dlg.SetKind(Kind::Video);
    EXPECT_TRUE(dlg.TipLabel()->isVisible());
    EXPECT_EQ(dlg.TipLabel()->text(), S(config, StringID::TIP_VIDEO));
    ASSERT_TRUE(dlg.TipButton()->isVisible());
    int receiver = 0;
    QObject::connect(&dlg, &BugReportDlg::OpenReceiverSettingsRequested, [&receiver]() { ++receiver; });
    dlg.TipButton()->click();
    EXPECT_EQ(receiver, 1);

    dlg.SetKind(Kind::Stutter);
    EXPECT_EQ(dlg.TipLabel()->text(), S(config, StringID::TIP_STUTTER));
    EXPECT_TRUE(dlg.TipButton()->isVisible());

    // no sound, stutter: the sound settings
    dlg.SetKind(Kind::NoSound);
    EXPECT_EQ(dlg.TipLabel()->text(), S(config, StringID::TIP_NO_SOUND));
    int sound = 0;
    QObject::connect(&dlg, &BugReportDlg::OpenSoundSettingsRequested, [&sound]() { ++sound; });
    dlg.TipButton()->click();
    EXPECT_EQ(sound, 1);

    dlg.SetKind(Kind::Control);
    EXPECT_EQ(dlg.TipLabel()->text(), S(config, StringID::TIP_CONTROL));

    // not found, the network is fine: the general answer, nothing to fix
    dlg.SetKind(Kind::NotFound);
    EXPECT_EQ(dlg.TipLabel()->text(), S(config, StringID::TIP_NOT_FOUND));
    EXPECT_FALSE(dlg.TipButton()->isVisible());
    dlg.reject();
}

TEST(BugReport, NotFoundOffersTheNetworkFix)
{
    auto config = MakeConfig();
    BugReportDlg::Input input = SampleInput();
    input.networkProblem = S(config, StringID::NOTICE_PUBLIC_TEXT);
    input.canFixNetwork = true;
    BugReportDlg dlg([&config](int id) { return S(config, id); }, input, nullptr);
    ShowOffscreen(&dlg);

    dlg.SetKind(Kind::NotFound);
    EXPECT_EQ(dlg.TipLabel()->text(), input.networkProblem);
    ASSERT_TRUE(dlg.TipButton()->isVisible());
    EXPECT_EQ(dlg.TipButton()->text(), S(config, StringID::BUTTON_FIX));

    int fix = 0;
    QObject::connect(&dlg, &BugReportDlg::FixNetworkRequested, [&fix]() { ++fix; });
    dlg.TipButton()->click();
    EXPECT_EQ(fix, 1);
    dlg.reject();
}

TEST(BugReport, ACrashIsFilledIn)
{
    auto config = MakeConfig();
    BugReportDlg::Input input = SampleInput();
    input.crash = QStringLiteral("Sonora Play 1.2.0 crashed: exception 0xC0000005 in Qt6Core.dll+0x1234");
    BugReportDlg dlg([&config](int id) { return S(config, id); }, input, nullptr);

    EXPECT_EQ(dlg.CurrentKind(), Kind::Crash);
    EXPECT_TRUE(dlg.WhatField()->toPlainText().contains(input.crash));
    EXPECT_TRUE(dlg.OpenButton()->isEnabled());
    EXPECT_TRUE(dlg.Report().contains(QStringLiteral("Closes or freezes")));
}

TEST(BugReport, RussianTexts)
{
    auto config = MakeConfig();
    SetLanguage(config, "ru-ru");
    BugReportDlg dlg([&config](int id) { return S(config, id); }, SampleInput(), nullptr);
    EXPECT_TRUE(dlg.windowTitle().startsWith(S(config, StringID::REPORT_PROBLEM)));
    EXPECT_EQ(dlg.OpenButton()->text(), S(config, StringID::BUTTON_OPEN_GITHUB));

    // (the report itself stays English: it's read on GitHub)
    dlg.SetKind(Kind::NoSound);
    EXPECT_TRUE(dlg.Report().contains(QStringLiteral("No sound")));
}

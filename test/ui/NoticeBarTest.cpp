#include <gtest/gtest.h>

#include "UiTestSupport.h"
#include "ui/NoticeBar.h"

#include <QLabel>
#include <QPushButton>

using namespace uitest;
using Kind = ui::NoticeBar::Kind;

TEST(NoticeBar, ShowsWhatIsGiven)
{
    ui::NoticeBar bar;
    bar.SetCloseText(QStringLiteral("Close"));
    bar.SetNotice(Kind::Warning, QStringLiteral("iPhone may not find Sonora Play"), QStringLiteral("The network is public."),
        QStringLiteral("Make private"));
    bar.resize(560, bar.sizeHint().height());
    ShowOffscreen(&bar);

    EXPECT_EQ(bar.GetKind(), Kind::Warning);
    EXPECT_TRUE(bar.TitleLabel()->isVisible());
    EXPECT_EQ(bar.TextLabel()->text(), QStringLiteral("The network is public."));
    EXPECT_TRUE(bar.ActionButton()->isVisible());
    EXPECT_EQ(bar.ActionButton()->text(), QStringLiteral("Make private"));
    EXPECT_TRUE(bar.CloseButton()->isVisible());
    bar.hide();
}

TEST(NoticeBar, NoTitleNoButton)
{
    ui::NoticeBar bar;
    bar.SetNotice(Kind::Info, {}, QStringLiteral("Done."), {});
    ShowOffscreen(&bar);

    EXPECT_EQ(bar.GetKind(), Kind::Info);
    EXPECT_FALSE(bar.TitleLabel()->isVisible());
    EXPECT_FALSE(bar.ActionButton()->isVisible());
    EXPECT_TRUE(bar.TextLabel()->isVisible());
    bar.hide();
}

TEST(NoticeBar, Signals)
{
    ui::NoticeBar bar;
    bar.SetNotice(Kind::Error, QStringLiteral("Sonora Play closed unexpectedly"), QStringLiteral("Report it?"), QStringLiteral("Report"));
    ShowOffscreen(&bar);

    int action = 0;
    QObject::connect(&bar, &ui::NoticeBar::ActionClicked, [&action]() { ++action; });
    int closed = 0;
    QObject::connect(&bar, &ui::NoticeBar::Closed, [&closed]() { ++closed; });
    bar.ActionButton()->click();
    bar.CloseButton()->click();
    EXPECT_EQ(action, 1);
    EXPECT_EQ(closed, 1);
    bar.hide();
}

TEST(NoticeBar, LongTextWraps)
{
    ui::NoticeBar bar;
    bar.SetNotice(Kind::Warning, QStringLiteral("Title"), QString(400, QLatin1Char('w')).replace(QLatin1Char('w'), QStringLiteral("word ")),
        QStringLiteral("Fix"));
    bar.resize(480, bar.heightForWidth(480) > 0 ? bar.heightForWidth(480) : bar.sizeHint().height());
    ShowOffscreen(&bar);
    EXPECT_TRUE(bar.TextLabel()->wordWrap());
    EXPECT_LE(bar.TextLabel()->width(), 480);
    bar.hide();
}

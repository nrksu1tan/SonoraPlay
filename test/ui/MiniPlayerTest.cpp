#include <gtest/gtest.h>

#include "UiTestSupport.h"
#include "ui/Controls.h"
#include "ui/MiniPlayer.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QMouseEvent>
#include <QTimer>

#include <iostream>
#include <memory>

using namespace uitest;
using ui::MiniPlayer;
using ui::ScreenCorner;

namespace
{
    // the visible content in a work area (without the shadow around it)
    QRect ContentAt(const QPoint& topLeft)
    {
        // (see MiniPlayer.cpp: content 396 x 78, shadow margins 16, 10, 16, 22)
        return QRect(topLeft + QPoint(16, 10), QSize(396, 78));
    }
}

TEST(MiniPlayer, EveryCornerInsideTheWorkArea)
{
    for (const QRect& area : { QRect(0, 0, 1920, 1040), QRect(-1920, 0, 1920, 1080), QRect(1920, -200, 2560, 1400), QRect(0, 40, 1366, 728) })
    {
        for (const ScreenCorner corner : { ScreenCorner::TopLeft, ScreenCorner::TopRight, ScreenCorner::BottomLeft, ScreenCorner::BottomRight })
        {
            const QRect content = ContentAt(MiniPlayer::CornerPosition(area, corner));
            EXPECT_TRUE(area.contains(content)) << static_cast<int>(corner) << " in " << area.x() << "," << area.y();

            const bool left = corner == ScreenCorner::TopLeft || corner == ScreenCorner::BottomLeft;
            const bool top = corner == ScreenCorner::TopLeft || corner == ScreenCorner::TopRight;
            // a gap of 12 px to the edges
            EXPECT_EQ(left ? content.left() - area.left() : area.right() - content.right(), 12);
            EXPECT_EQ(top ? content.top() - area.top() : area.bottom() - content.bottom(), 12);
        }
    }
}

TEST(MiniPlayer, NearestCorner)
{
    const QRect area(0, 0, 1920, 1080);
    EXPECT_EQ(MiniPlayer::NearestCorner(area, QPoint(100, 100)), ScreenCorner::TopLeft);
    EXPECT_EQ(MiniPlayer::NearestCorner(area, QPoint(1800, 100)), ScreenCorner::TopRight);
    EXPECT_EQ(MiniPlayer::NearestCorner(area, QPoint(100, 1000)), ScreenCorner::BottomLeft);
    EXPECT_EQ(MiniPlayer::NearestCorner(area, QPoint(1800, 1000)), ScreenCorner::BottomRight);

    // a second screen on the left
    const QRect left(-1920, 0, 1920, 1080);
    EXPECT_EQ(MiniPlayer::NearestCorner(left, QPoint(-1800, 1000)), ScreenCorner::BottomLeft);
    EXPECT_EQ(MiniPlayer::NearestCorner(left, QPoint(-10, 10)), ScreenCorner::TopRight);
}

TEST(MiniPlayer, FloatsWithoutTakingTheFocus)
{
    MiniPlayer mini;
    const auto flags = mini.windowFlags();
    EXPECT_TRUE(flags & Qt::WindowStaysOnTopHint);
    EXPECT_TRUE(flags & Qt::FramelessWindowHint);
    EXPECT_EQ(mini.windowType(), Qt::Tool);
    EXPECT_TRUE(mini.testAttribute(Qt::WA_ShowWithoutActivating));
    EXPECT_EQ(mini.size(), mini.sizeHint());
}

TEST(MiniPlayer, NoRecordJustTheCover)
{
    MiniPlayer mini;
    ShowOffscreen(&mini);
    EXPECT_FALSE(mini.HasArtwork());

    mini.SetArtwork(SampleArt(300, 200));
    EXPECT_TRUE(mini.HasArtwork());
    mini.SetArtwork(QImage{});
    EXPECT_FALSE(mini.HasArtwork());
    mini.hide();
}

TEST(MiniPlayer, NothingTurnsWhilePlaying)
{
    MiniPlayer mini;
    mini.SetSession(true);
    mini.SetPlaying(true);
    ShowOffscreen(&mini);
    Settle();

    for (auto* timer : mini.findChildren<QTimer*>())
    {
        EXPECT_FALSE(timer->isActive()) << timer->interval();
    }
    mini.hide();
}

TEST(MiniPlayer, EmptySubtitleIsHidden)
{
    MiniPlayer mini;
    mini.SetTrack(QStringLiteral("Title"), QStringLiteral("Artist"));
    ShowOffscreen(&mini);

    const auto visible = [&mini](const QString& text)
    {
        for (auto* label : mini.findChildren<QLabel*>())
        {
            if (label->text() == text)
            {
                return label->isVisible();
            }
        }
        return false;
    };
    EXPECT_TRUE(visible(QStringLiteral("Artist")));
    mini.SetTrack(QStringLiteral("Title"), {});
    Settle();
    EXPECT_FALSE(visible(QStringLiteral("Artist")));
    mini.hide();
}

TEST(MiniPlayer, RemoteControl)
{
    MiniPlayer mini;
    EXPECT_FALSE(mini.PlayPauseButton()->isEnabled());
    mini.SetRemoteControlAvailable(true);
    EXPECT_TRUE(mini.PlayPauseButton()->isEnabled());
    EXPECT_TRUE(mini.PreviousButton()->isEnabled());
    EXPECT_TRUE(mini.NextButton()->isEnabled());
    // (back to the main window: always)
    mini.SetRemoteControlAvailable(false);
    EXPECT_TRUE(mini.OpenButton()->isEnabled());
}

TEST(MiniPlayer, OpenRequests)
{
    MiniPlayer mini;
    mini.SetTexts(QStringLiteral("Open Sonora Play"), QStringLiteral("Hide the mini player"));
    ShowOffscreen(&mini);
    int opened = 0;
    QObject::connect(&mini, &MiniPlayer::OpenRequested, [&opened]() { ++opened; });

    mini.OpenButton()->click();
    EXPECT_EQ(opened, 1);
    EXPECT_EQ(mini.OpenButton()->accessibleName(), QStringLiteral("Open Sonora Play"));

    const QPointF pos(200., 40.);
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, pos, mini.mapToGlobal(pos), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&mini, &doubleClick);
    EXPECT_EQ(opened, 2);
    mini.hide();
}

TEST(MiniPlayer, PlayPauseGlyph)
{
    MiniPlayer mini;
    mini.SetPlaying(true);
    EXPECT_EQ(mini.PlayPauseButton()->GetGlyph(), ui::Glyph::Pause);
    mini.SetPlaying(false);
    EXPECT_EQ(mini.PlayPauseButton()->GetGlyph(), ui::Glyph::Play);
}

TEST(MiniPlayer, OddProgressPaints)
{
    MiniPlayer mini;
    mini.SetSession(true);
    ShowOffscreen(&mini);

    for (const std::optional<qreal> progress : { std::optional<qreal>{}, std::optional<qreal>(0.), std::optional<qreal>(1.),
        std::optional<qreal>(-3.), std::optional<qreal>(42.) })
    {
        mini.SetProgress(progress);
        EXPECT_FALSE(mini.grab().isNull());
    }
    mini.hide();
}

TEST(MiniPlayer, CornerIsKept)
{
    MiniPlayer mini;
    mini.SetCorner(ScreenCorner::TopLeft);
    EXPECT_EQ(mini.Corner(), ScreenCorner::TopLeft);
    mini.SetCorner(ScreenCorner::BottomRight);
    EXPECT_EQ(mini.Corner(), ScreenCorner::BottomRight);
}

TEST(MiniPlayer, ShownQuickly)
{
    MiniPlayer mini;
    mini.SetArtwork(SampleArt(600, 600));
    mini.ensurePolished();
    (void)mini.winId();

    QElapsedTimer timer;
    timer.start();
    mini.setAttribute(Qt::WA_DontShowOnScreen);
    mini.show();
    Settle();
    const qint64 elapsed = timer.elapsed();
    std::cout << "[ mini player ] shown in " << elapsed << " ms" << std::endl;
    EXPECT_LT(elapsed, 100);
    mini.hide();
}

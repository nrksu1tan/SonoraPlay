#include <gtest/gtest.h>

#include "UiTestSupport.h"
#include "ui/UpdateBanner.h"

#include <QPushButton>

using namespace uitest;
using Mode = ui::UpdateBanner::Mode;

namespace
{
    void Texts(ui::UpdateBanner& banner, bool russian)
    {
        if (russian)
        {
            banner.SetButtonTexts(QStringLiteral("Обновить"), QStringLiteral("Напомнить позже"), QStringLiteral("Пропустить версию"),
                QStringLiteral("Установить сейчас"), QStringLiteral("Что нового"), QStringLiteral("Закрыть"));
        }
        else
        {
            banner.SetButtonTexts(QStringLiteral("Update"), QStringLiteral("Remind me later"), QStringLiteral("Skip this version"),
                QStringLiteral("Install now"), QStringLiteral("What's new"), QStringLiteral("Close"));
        }
    }
}

TEST(UpdateBanner, OfferHasThreeChoices)
{
    ui::UpdateBanner banner;
    Texts(banner, false);
    banner.SetMode(Mode::Offer, QStringLiteral("Update available"), QStringLiteral("Sonora Play 1.3.0 is out."));
    ShowOffscreen(&banner);

    EXPECT_TRUE(banner.UpdateButton()->isVisible());
    EXPECT_TRUE(banner.LaterButton()->isVisible());
    EXPECT_TRUE(banner.SkipButton()->isVisible());
    EXPECT_FALSE(banner.InstallNowButton()->isVisible());
    EXPECT_TRUE(banner.UpdateButton()->isDefault());
    banner.hide();
}

TEST(UpdateBanner, DownloadingShowsNoButtons)
{
    ui::UpdateBanner banner;
    Texts(banner, false);
    banner.SetMode(Mode::Downloading, QStringLiteral("Update available"), QStringLiteral("Downloading…"));
    banner.SetProgress(0.5);
    ShowOffscreen(&banner);

    for (QPushButton* button : { banner.UpdateButton(), banner.LaterButton(), banner.SkipButton(), banner.InstallNowButton() })
    {
        EXPECT_FALSE(button->isVisible()) << button->text().toStdString();
    }
    EXPECT_EQ(banner.GetMode(), Mode::Downloading);
    banner.hide();
}

TEST(UpdateBanner, WaitingOffersInstallNow)
{
    ui::UpdateBanner banner;
    Texts(banner, false);
    banner.SetMode(Mode::Waiting, QStringLiteral("Update available"), QStringLiteral("Installs when the music stops."));
    ShowOffscreen(&banner);
    EXPECT_TRUE(banner.InstallNowButton()->isVisible());
    EXPECT_FALSE(banner.UpdateButton()->isVisible());
    banner.hide();
}

TEST(UpdateBanner, ButtonsReport)
{
    ui::UpdateBanner banner;
    Texts(banner, false);
    banner.SetMode(Mode::Offer, QStringLiteral("t"), QStringLiteral("x"));
    int update = 0, later = 0, skip = 0, now = 0;
    QObject::connect(&banner, &ui::UpdateBanner::UpdateClicked, [&update]() { ++update; });
    QObject::connect(&banner, &ui::UpdateBanner::LaterClicked, [&later]() { ++later; });
    QObject::connect(&banner, &ui::UpdateBanner::SkipClicked, [&skip]() { ++skip; });
    QObject::connect(&banner, &ui::UpdateBanner::InstallNowClicked, [&now]() { ++now; });
    banner.UpdateButton()->click();
    banner.LaterButton()->click();
    banner.SkipButton()->click();
    banner.InstallNowButton()->click();
    EXPECT_EQ(update, 1);
    EXPECT_EQ(later, 1);
    EXPECT_EQ(skip, 1);
    EXPECT_EQ(now, 1);
}

TEST(UpdateBanner, RussianButtonsAreNotCut)
{
    ui::UpdateBanner banner;
    Texts(banner, true);
    banner.SetMode(Mode::Offer, QStringLiteral("Доступно обновление"),
        QStringLiteral("Вышла Sonora Play 1.3.0 (у вас 1.2.0). Она загрузится в фоне и установится, когда музыка не играет."));
    ShowOffscreen(&banner);

    for (QPushButton* button : { banner.UpdateButton(), banner.LaterButton(), banner.SkipButton() })
    {
        EXPECT_GE(button->width(), button->sizeHint().width()) << button->text().toStdString();
        EXPECT_TRUE(banner.rect().contains(button->geometry().translated(button->parentWidget()->pos()))) << button->text().toStdString();
    }
    banner.hide();
}

TEST(UpdateBanner, FloatsWithoutTakingTheFocus)
{
    ui::UpdateBanner banner;
    EXPECT_TRUE(banner.windowFlags() & Qt::WindowStaysOnTopHint);
    EXPECT_EQ(banner.windowType(), Qt::Tool);
    EXPECT_TRUE(banner.testAttribute(Qt::WA_ShowWithoutActivating));
}

TEST(UpdateBanner, BottomRightOfTheWorkArea)
{
    const QRect area(0, 0, 1920, 1040);
    const QSize size(500, 200);
    const QPoint position = ui::UpdateBanner::PositionIn(area, size, {});
    const QRect banner(position, size);
    EXPECT_TRUE(area.intersects(banner));
    EXPECT_GT(banner.center().x(), area.center().x());
    EXPECT_GT(banner.center().y(), area.center().y());
    EXPECT_LE(banner.right(), area.right() + 20);     // (the shadow may hang over)
}

TEST(UpdateBanner, AboveTheMiniPlayer)
{
    const QRect area(0, 0, 1920, 1040);
    const QSize size(500, 200);
    const QRect mini(1480, 920, 428, 110);
    const QRect alone(ui::UpdateBanner::PositionIn(area, size, {}), size);
    const QRect withMini(ui::UpdateBanner::PositionIn(area, size, mini), size);

    EXPECT_LT(withMini.top(), alone.top());
    // its content (without the shadow margins) stays clear of the mini player
    EXPECT_LE(withMini.bottom() - 22, mini.top());

    // a mini player elsewhere doesn't move it
    const QRect elsewhere(12, 12, 428, 110);
    EXPECT_EQ(ui::UpdateBanner::PositionIn(area, size, elsewhere), alone.topLeft());
}

TEST(UpdateBanner, StaysOnASmallScreen)
{
    const QRect area(0, 0, 800, 300);
    const QSize size(500, 260);
    const QRect mini(360, 180, 428, 110);
    const QPoint position = ui::UpdateBanner::PositionIn(area, size, mini);
    EXPECT_GE(position.y() + 10, area.top());
}

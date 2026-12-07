#include <gtest/gtest.h>

#include "TimeLabel.h"
#include "UiTestSupport.h"
#include "ui/Controls.h"
#include "ui/TurntableView.h"

#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

#include <memory>

using namespace uitest;
using Status = ui::TurntableView::Status;

namespace
{
    std::unique_ptr<ui::TurntableView> MakeView(const QString& sound = QStringLiteral("Sound and equalizer"),
        const QString& settings = QStringLiteral("Settings"), const QString& mini = QStringLiteral("Mini player"))
    {
        auto view = std::make_unique<ui::TurntableView>();
        view->SetAccessibleTexts(QStringLiteral("Position"), QStringLiteral("Volume"), QStringLiteral("Record"));
        view->SetButtonTexts(sound, settings, mini);
        view->SetIdleTexts(QStringLiteral("Waiting for connection"), QStringLiteral("On your iPhone, open Control Center, tap AirPlay and choose \"Living Room\"."));
        view->resize(view->sizeHint());
        return view;
    }

    void Playing(ui::TurntableView* view)
    {
        view->SetSession(true);
        view->SetStatus(Status::Playing, QStringLiteral("Playing from iPhone"));
        view->SetTrack(QStringLiteral("Midnight City Lights"), QStringLiteral("Aurora Lane"), QStringLiteral("Neon Horizons"));
        view->SetProgress(94, 245, QStringLiteral("1:34"));
        view->SetPlaying(true);
        view->SetRemoteControlAvailable(true);
        view->SetVolume(0.62);
    }

    ui::Slider* VolumeSlider(ui::TurntableView* view)
    {
        for (auto* slider : view->findChildren<ui::Slider*>())
        {
            if (slider->accessibleName() == QStringLiteral("Volume"))
            {
                return slider;
            }
        }
        return nullptr;
    }

    void Wait(int ms)
    {
        QElapsedTimer timer;
        timer.start();

        while (timer.elapsed() < ms)
        {
            Settle(1);
        }
    }
}

TEST(TurntableView, MinimumFitsIntoTheHint)
{
    auto view = MakeView();
    EXPECT_LE(view->minimumSizeHint().width(), view->sizeHint().width());
    EXPECT_LE(view->minimumSizeHint().height(), view->sizeHint().height());
}

TEST(TurntableView, ButtonsAreNeverCut)
{
    // the Russian texts are the longest
    for (const QSize& size : { QSize(0, 0), QSize(1024, 432), QSize(1400, 600) })
    {
        auto view = MakeView(QStringLiteral("Звук и эквалайзер"), QStringLiteral("Настройки"), QStringLiteral("Мини-плеер"));
        view->resize(size.isEmpty() ? view->minimumSizeHint() : size);
        ShowOffscreen(view.get());

        for (QPushButton* button : { view->SoundButton(), view->SettingsButton(), view->MiniPlayerButton() })
        {
            EXPECT_GE(button->width(), button->sizeHint().width()) << button->text().toStdString() << " at " << view->width();
        }
    }
}

TEST(TurntableView, LongerTextsWidenTheMinimum)
{
    auto shortTexts = MakeView(QStringLiteral("Sound"), QStringLiteral("Settings"), QStringLiteral("Mini"));
    auto longTexts = MakeView(QStringLiteral("A very long sound and equalizer button"), QStringLiteral("Settings and more settings"),
        QStringLiteral("The mini player button"));
    EXPECT_GT(longTexts->minimumSizeHint().width(), shortTexts->minimumSizeHint().width());
}

TEST(TurntableView, IdleShowsTheWrappedHint)
{
    auto view = MakeView();
    view->SetSession(false);
    ShowOffscreen(view.get());

    QLabel* hint = nullptr;

    for (auto* label : view->findChildren<QLabel*>())
    {
        if (label->text().startsWith(QStringLiteral("On your iPhone")))
        {
            hint = label;
        }
    }
    ASSERT_NE(hint, nullptr);
    EXPECT_TRUE(hint->isVisible());
    EXPECT_TRUE(hint->wordWrap());
}

TEST(TurntableView, SessionShowsTheTrack)
{
    auto view = MakeView();
    Playing(view.get());
    ShowOffscreen(view.get());
    EXPECT_TRUE(view->HasSession());

    bool title = false;

    for (auto* label : view->findChildren<QLabel*>())
    {
        if (label->text() == QStringLiteral("Midnight City Lights") && label->isVisible())
        {
            title = true;
        }
        EXPECT_FALSE(label->isVisible() && label->text().startsWith(QStringLiteral("On your iPhone")));
    }
    EXPECT_TRUE(title);
}

TEST(TurntableView, WithoutRemoteControlTheButtonsAreOff)
{
    auto view = MakeView();
    Playing(view.get());
    view->SetRemoteControlAvailable(false);
    EXPECT_FALSE(view->PlayPauseButton()->isEnabled());
    EXPECT_FALSE(view->PreviousButton()->isEnabled());
    EXPECT_FALSE(view->NextButton()->isEnabled());
    view->SetRemoteControlAvailable(true);
    EXPECT_TRUE(view->PlayPauseButton()->isEnabled());
}

TEST(TurntableView, VolumeIsShown)
{
    auto view = MakeView();
    Playing(view.get());
    ui::Slider* volume = VolumeSlider(view.get());
    ASSERT_NE(volume, nullptr);
    EXPECT_EQ(volume->value(), 62);

    view->SetVolume(std::nullopt);
    EXPECT_EQ(volume->value(), 0);
    view->SetVolume(1.7);
    EXPECT_EQ(volume->value(), 100);
}

TEST(TurntableView, VolumeChangeIsRequestedAndKept)
{
    auto view = MakeView();
    Playing(view.get());
    ShowOffscreen(view.get());
    ui::Slider* volume = VolumeSlider(view.get());
    ASSERT_NE(volume, nullptr);

    double requested = -1.;
    QObject::connect(view.get(), &ui::TurntableView::VolumeRequested, [&requested](qreal level) { requested = level; });

    volume->triggerAction(QAbstractSlider::SliderPageStepAdd);
    Wait(450);
    EXPECT_NEAR(requested, 0.72, 0.001);

    // the sender takes its time: an old level doesn't move the slider back meanwhile
    view->SetVolume(0.62);
    EXPECT_EQ(volume->value(), 72);
}

TEST(TurntableView, ProgramChangesAreNoRequests)
{
    auto view = MakeView();
    Playing(view.get());
    int requests = 0;
    QObject::connect(view.get(), &ui::TurntableView::VolumeRequested, [&requests]() { ++requests; });
    view->SetVolume(0.3);
    view->SetVolume(0.9);
    Wait(400);
    EXPECT_EQ(requests, 0);
}

TEST(TurntableView, OddProgressDoesntBreakIt)
{
    auto view = MakeView();
    Playing(view.get());
    ShowOffscreen(view.get());

    for (const auto& [current, total] : { std::pair{ 0, 0 }, std::pair{ 500, 100 }, std::pair{ -5, 100 }, std::pair{ 100, -1 },
        std::pair{ 1 << 30, 1 << 30 } })
    {
        view->SetProgress(current, total, QStringLiteral("0:00"));
        EXPECT_FALSE(view->grab().isNull());
    }
}

TEST(TurntableView, PaintsAtEverySize)
{
    auto view = MakeView();
    Playing(view.get());
    view->SetArtwork(SampleArt(640, 360));
    ShowOffscreen(view.get());

    for (const QSize& size : { QSize(880, 400), QSize(1024, 432), QSize(1600, 900), QSize(2600, 1200), QSize(300, 200) })
    {
        view->resize(size);
        Settle(1);
        const QPixmap pixmap = view->grab();
        EXPECT_FALSE(pixmap.isNull()) << size.width();
    }
}

TEST(TurntableView, ArtworkCanBeRemoved)
{
    auto view = MakeView();
    Playing(view.get());
    view->SetArtwork(SampleArt(300, 300));
    view->SetArtwork(QImage{});
    ShowOffscreen(view.get());
    EXPECT_FALSE(view->grab().isNull());
}

TEST(TurntableView, NoTimerRunsWhileNothingPlays)
{
    auto view = MakeView();
    view->SetSession(false);
    ShowOffscreen(view.get());
    Settle();

    for (auto* timer : view->findChildren<QTimer*>())
    {
        EXPECT_FALSE(timer->isActive()) << timer->interval();
    }
}

TEST(TurntableView, NoTimerRunsWhenHidden)
{
    auto view = MakeView();
    Playing(view.get());
    ShowOffscreen(view.get());
    view->hide();
    Settle();

    for (auto* timer : view->findChildren<QTimer*>())
    {
        EXPECT_FALSE(timer->isActive()) << timer->interval();
    }
}

TEST(TurntableView, SpinSettingStopsTheRecord)
{
    auto view = MakeView();
    Playing(view.get());
    view->SetSpinEnabled(false);
    ShowOffscreen(view.get());
    Settle();

    for (auto* timer : view->findChildren<QTimer*>())
    {
        EXPECT_FALSE(timer->isActive()) << timer->interval();
    }
}

TEST(TurntableView, CaptionHiddenWhenEmpty)
{
    auto view = MakeView();
    Playing(view.get());
    view->SetCaption(QStringLiteral("ALAC 44.1 kHz"), QStringLiteral("details"));
    ShowOffscreen(view.get());

    const auto visibleCaption = [&view]()
    {
        for (auto* label : view->findChildren<QLabel*>())
        {
            if (label->text() == QStringLiteral("ALAC 44.1 kHz"))
            {
                return label->isVisible();
            }
        }
        return false;
    };
    EXPECT_TRUE(visibleCaption());
    view->SetCaption({}, {});
    Settle();
    EXPECT_FALSE(visibleCaption());
}

TEST(TurntableView, RemainingTimeLabelIsAdopted)
{
    auto view = MakeView();
    auto config = MakeConfig();
    auto* remaining = new TimeLabel(config, TimeLabel::undefinedTimeLabel);
    view->SetRemainingLabel(remaining);
    EXPECT_EQ(remaining->window(), view.get());
}

TEST(TurntableView, ButtonsHaveIconsAndTexts)
{
    auto view = MakeView();

    for (QPushButton* button : { view->SoundButton(), view->SettingsButton(), view->MiniPlayerButton() })
    {
        EXPECT_FALSE(button->text().isEmpty());
        EXPECT_FALSE(button->icon().isNull());
        EXPECT_FALSE(button->autoDefault());
    }
}

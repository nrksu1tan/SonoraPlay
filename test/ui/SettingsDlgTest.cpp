#include <gtest/gtest.h>

#include "UiTestSupport.h"
#include "localization/StringIDs.h"
#include "ui/Controls.h"
#include "ui/Grouped.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QStackedWidget>

#include <functional>
#include <iostream>
#include <memory>

using namespace uitest;
using Page = SettingsDlg::Page;

namespace
{
    void ExpectSameValues(const SettingsValues& a, const SettingsValues& b)
    {
        EXPECT_EQ(a.apName, b.apName);
        EXPECT_EQ(a.password, b.password);
        EXPECT_EQ(a.hasPassword, b.hasPassword);
        EXPECT_EQ(a.airPlay2, b.airPlay2);
        EXPECT_EQ(a.forceNativeDnsSD, b.forceNativeDnsSD);
        EXPECT_EQ(a.audioDevice, b.audioDevice);
        EXPECT_EQ(a.latencyPreset, b.latencyPreset);
        EXPECT_EQ(a.startFillMs, b.startFillMs);
        EXPECT_EQ(a.exclusive, b.exclusive);
        EXPECT_EQ(a.noMediaControl, b.noMediaControl);
        EXPECT_EQ(a.sysMediaControl, b.sysMediaControl);
        EXPECT_EQ(a.trayIcon, b.trayIcon);
        EXPECT_EQ(a.trayTrackInfo, b.trayTrackInfo);
        EXPECT_EQ(a.theme, b.theme);
        EXPECT_EQ(a.keepSticky, b.keepSticky);
        EXPECT_EQ(a.spinRecord, b.spinRecord);
        EXPECT_EQ(a.showTrackInfo, b.showTrackInfo);
        EXPECT_EQ(a.showConnectionInfo, b.showConnectionInfo);
        EXPECT_EQ(a.miniPlayer, b.miniPlayer);
        EXPECT_EQ(a.miniPlayerCorner, b.miniPlayerCorner);
        EXPECT_EQ(a.miniPlayerMode, b.miniPlayerMode);
        EXPECT_EQ(a.autostart, b.autostart);
        EXPECT_EQ(a.startMinimized, b.startMinimized);
        EXPECT_EQ(a.languageIndex, b.languageIndex);
        EXPECT_EQ(a.checkForUpdates, b.checkForUpdates);
        EXPECT_EQ(a.logToFile, b.logToFile);
    }

    class SettingsDlgTest
        : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            config = MakeConfig();
            values = SampleValues(config);
        }

        std::unique_ptr<SettingsDlg> Create()
        {
            auto dlg = std::make_unique<SettingsDlg>(values, [this](int id) { return S(config, id); }, config, nullptr);
            QObject::connect(dlg.get(), &SettingsDlg::Changed, [this]() { ++changes; });
            ShowOffscreen(dlg.get());
            return dlg;
        }

        template<typename T>
        T* Control(SettingsDlg* dlg, int titleId)
        {
            ui::Row* row = FindRow(dlg, S(config, titleId));
            return row ? qobject_cast<T*>(row->Control()) : nullptr;
        }

        ui::Row* Row(SettingsDlg* dlg, int titleId)
        {
            return FindRow(dlg, S(config, titleId));
        }

        void Search(SettingsDlg* dlg, const QString& text)
        {
            dlg->SetSearchText(text);
            Settle();
        }

        int VisibleSearchResults(SettingsDlg* dlg)
        {
            int count = 0;

            for (auto* row : dlg->findChildren<ui::NavigationRow*>())
            {
                if (row->isVisibleTo(dlg) && !row->Subtitle().isEmpty() &&
                    row->text() != S(config, StringID::LABEL_EQUALIZER))
                {
                    ++count;
                }
            }
            return count;
        }

        QLineEdit* SearchField(SettingsDlg* dlg)
        {
            for (auto* edit : dlg->findChildren<QLineEdit*>())
            {
                if (edit->placeholderText() == S(config, StringID::SEARCH_PLACEHOLDER))
                {
                    return edit;
                }
            }
            return nullptr;
        }

        SharedPtr<IValueCollection> config;
        SettingsValues values;
        int changes{ 0 };
    };
}

TEST_F(SettingsDlgTest, OpeningChangesNothing)
{
    auto dlg = Create();
    Settle();
    EXPECT_EQ(changes, 0);
    ExpectSameValues(dlg->Values(), values);
}

TEST_F(SettingsDlgTest, EverySwitchChangesExactlyItsSetting)
{
    struct Case
    {
        int                                     titleId;
        std::function<bool(const SettingsValues&)> field;
    };
    const Case cases[] = {
        { StringID::LABEL_EXCLUSIVE_MODE, [](const SettingsValues& v) { return v.exclusive; } },
        { StringID::LABEL_MEDIA_CONTROLS, [](const SettingsValues& v) { return v.noMediaControl; } },
        { StringID::LABEL_SMTC, [](const SettingsValues& v) { return v.sysMediaControl; } },
        { StringID::LABEL_KEEP_STICKY, [](const SettingsValues& v) { return v.keepSticky; } },
        { StringID::LABEL_SPIN_RECORD, [](const SettingsValues& v) { return v.spinRecord; } },
        { StringID::LABEL_SHOW_TRACK_INFO, [](const SettingsValues& v) { return v.showTrackInfo; } },
        { StringID::LABEL_CONNECTION_DETAILS, [](const SettingsValues& v) { return v.showConnectionInfo; } },
        { StringID::LABEL_MINI_PLAYER, [](const SettingsValues& v) { return v.miniPlayer; } },
        { StringID::OPTION_AUTOSTART, [](const SettingsValues& v) { return v.autostart; } },
        { StringID::OPTION_MINIMIZED, [](const SettingsValues& v) { return v.startMinimized; } },
        { StringID::LABEL_CHECK_UPDATES, [](const SettingsValues& v) { return v.checkForUpdates; } },
        { StringID::LABEL_LOG_TO_FILE, [](const SettingsValues& v) { return v.logToFile; } },
        { StringID::LABEL_TRAY_ICON, [](const SettingsValues& v) { return v.trayIcon; } },
    };
    for (const Case& test : cases)
    {
        if (!test.field)
        {
            continue;
        }
        auto dlg = Create();
        changes = 0;
        auto* toggle = Control<ui::ToggleSwitch>(dlg.get(), test.titleId);
        ASSERT_NE(toggle, nullptr) << S(config, test.titleId).toStdString();

        const SettingsValues before = dlg->Values();
        toggle->click();
        Settle();

        EXPECT_EQ(changes, 1) << S(config, test.titleId).toStdString();
        const SettingsValues after = dlg->Values();
        EXPECT_NE(test.field(before), test.field(after)) << S(config, test.titleId).toStdString();

        // everything else is as it was
        toggle->click();
        Settle();
        ExpectSameValues(dlg->Values(), before);
    }
}

TEST_F(SettingsDlgTest, AirPlayMode)
{
    auto dlg = Create();
    ui::Row* row = Row(dlg.get(), StringID::LABEL_AIRPLAY_MODE);
    ASSERT_NE(row, nullptr);
    auto* mode = qobject_cast<ui::SegmentedControl*>(row->Control());
    ASSERT_NE(mode, nullptr);
    ASSERT_EQ(mode->Count(), 2);
    EXPECT_EQ(mode->ItemText(0), S(config, StringID::AIRPLAY_MODE_ALL));
    EXPECT_EQ(mode->CurrentIndex(), 1);
    EXPECT_EQ(row->Subtitle()->text(), S(config, StringID::SUBTITLE_AIRPLAY2));

    // all sound: AirPlay 1
    mode->SetCurrentIndex(0);
    emit mode->Activated(0);
    EXPECT_FALSE(dlg->Values().airPlay2);
    EXPECT_EQ(row->Subtitle()->text(), S(config, StringID::SUBTITLE_AIRPLAY_ALL));
    EXPECT_EQ(changes, 1);

    mode->SetCurrentIndex(1);
    emit mode->Activated(1);
    EXPECT_TRUE(dlg->Values().airPlay2);
    EXPECT_EQ(changes, 2);
}

TEST_F(SettingsDlgTest, AirPlayModeStartsWithAllSound)
{
    values.airPlay2 = false;
    auto dlg = Create();
    auto* mode = Control<ui::SegmentedControl>(dlg.get(), StringID::LABEL_AIRPLAY_MODE);
    ASSERT_NE(mode, nullptr);
    EXPECT_EQ(mode->CurrentIndex(), 0);
    EXPECT_FALSE(dlg->Values().airPlay2);
}

TEST_F(SettingsDlgTest, AirPlay2UnavailableWithoutFfmpeg)
{
    values.airPlay2Supported = false;
    auto dlg = Create();
    ui::Row* row = Row(dlg.get(), StringID::LABEL_AIRPLAY_MODE);
    ASSERT_NE(row, nullptr);
    EXPECT_FALSE(row->Control()->isEnabled());
    EXPECT_EQ(row->Subtitle()->text(), S(config, StringID::SUBTITLE_AIRPLAY2_UNAVAILABLE));
}

TEST_F(SettingsDlgTest, PasswordTurnsAirPlay2Off)
{
    values.hasPassword = true;
    values.password = QStringLiteral("secret");
    auto dlg = Create();
    ui::Row* row = Row(dlg.get(), StringID::LABEL_AIRPLAY_MODE);
    ASSERT_NE(row, nullptr);
    EXPECT_EQ(row->Subtitle()->text(), S(config, StringID::LABEL_AIRPLAY2_PASSWORD_NOTE));
}

TEST_F(SettingsDlgTest, EmptyNameKeepsTheOldOne)
{
    auto dlg = Create();
    auto* name = Control<QLineEdit>(dlg.get(), StringID::LABEL_AIRPORT_NAME);
    ASSERT_NE(name, nullptr);

    name->setText(QStringLiteral("   "));
    EXPECT_EQ(dlg->Values().apName, values.apName);

    name->setText(QStringLiteral("  Kitchen  "));
    EXPECT_EQ(dlg->Values().apName, QStringLiteral("Kitchen"));
}

TEST_F(SettingsDlgTest, NameIsLimited)
{
    auto dlg = Create();
    auto* name = Control<QLineEdit>(dlg.get(), StringID::LABEL_AIRPORT_NAME);
    ASSERT_NE(name, nullptr);
    name->setText(QString(200, QLatin1Char('n')));
    EXPECT_LE(dlg->Values().apName.size(), 63);
}

TEST_F(SettingsDlgTest, NameIsAppliedWhenTheFieldIsLeft)
{
    auto dlg = Create();
    auto* name = Control<QLineEdit>(dlg.get(), StringID::LABEL_AIRPORT_NAME);
    ASSERT_NE(name, nullptr);
    name->setText(QStringLiteral("Office"));
    EXPECT_EQ(changes, 0);
    emit name->editingFinished();
    EXPECT_EQ(changes, 1);
}

TEST_F(SettingsDlgTest, PasswordNeedsAText)
{
    auto dlg = Create();
    auto* require = Control<ui::ToggleSwitch>(dlg.get(), StringID::LABEL_REQUIRE_PASSWORD);
    ASSERT_NE(require, nullptr);
    ui::Row* passwordRow = Row(dlg.get(), StringID::LABEL_AIRPORT_PASSWORD);
    ASSERT_NE(passwordRow, nullptr);
    EXPECT_FALSE(passwordRow->isVisible());

    require->click();
    Settle();
    EXPECT_TRUE(passwordRow->isVisible());
    EXPECT_FALSE(dlg->Values().hasPassword);
    EXPECT_EQ(passwordRow->Subtitle()->text(), S(config, StringID::SUBTITLE_PASSWORD_EMPTY));

    auto* password = qobject_cast<QLineEdit*>(passwordRow->Control());
    ASSERT_NE(password, nullptr);
    password->setText(QStringLiteral("1234"));
    EXPECT_TRUE(dlg->Values().hasPassword);
    EXPECT_EQ(dlg->Values().password, QStringLiteral("1234"));
    EXPECT_EQ(password->echoMode(), QLineEdit::Password);

    require->click();
    Settle();
    EXPECT_FALSE(passwordRow->isVisible());
    EXPECT_FALSE(dlg->Values().hasPassword);
}

TEST_F(SettingsDlgTest, LatencyCustomShowsTheBuffer)
{
    auto dlg = Create();
    dlg->ShowPage(Page::Sound);
    auto* latency = Control<ui::SegmentedControl>(dlg.get(), StringID::LABEL_LATENCY_MODE);
    ASSERT_NE(latency, nullptr);
    ui::Row* bufferRow = Row(dlg.get(), StringID::LABEL_DATA_BUFFER);
    ASSERT_NE(bufferRow, nullptr);
    EXPECT_FALSE(bufferRow->isVisible());

    const int custom = latency->FindData(static_cast<int>(AppSettings::LatencyPreset::Custom));
    ASSERT_GE(custom, 0);
    latency->SetCurrentIndex(custom);
    emit latency->Activated(custom);
    Settle();
    EXPECT_TRUE(bufferRow->isVisible());
    EXPECT_EQ(dlg->Values().latencyPreset, AppSettings::LatencyPreset::Custom);
    EXPECT_EQ(changes, 1);
}

TEST_F(SettingsDlgTest, LatencyDetailsShowThePresetValues)
{
    auto dlg = Create();
    ui::Row* row = Row(dlg.get(), StringID::LABEL_LATENCY_MODE);
    ASSERT_NE(row, nullptr);
    const auto preset = AppSettings::GetPresetValues(AppSettings::LatencyPreset::Balanced);
    EXPECT_TRUE(row->Subtitle()->text().contains(QString::number(preset.startFillMs)));
    EXPECT_TRUE(row->Subtitle()->text().contains(QString::number(preset.deviceBufferMs)));
}

TEST_F(SettingsDlgTest, MiniPlayerOffDisablesItsOptions)
{
    auto dlg = Create();
    auto* mini = Control<ui::ToggleSwitch>(dlg.get(), StringID::LABEL_MINI_PLAYER);
    ASSERT_NE(mini, nullptr);
    ui::Row* corner = Row(dlg.get(), StringID::LABEL_MINI_CORNER);
    ui::Row* mode = Row(dlg.get(), StringID::LABEL_MINI_WHEN);
    ASSERT_NE(corner, nullptr);
    ASSERT_NE(mode, nullptr);
    EXPECT_TRUE(corner->isEnabled());

    mini->click();
    EXPECT_FALSE(corner->isEnabled());
    EXPECT_FALSE(mode->isEnabled());
}

TEST_F(SettingsDlgTest, CornerFromTheMiniPlayerIsSilent)
{
    auto dlg = Create();
    dlg->SetMiniPlayerCorner(0);
    EXPECT_EQ(changes, 0);
    EXPECT_EQ(dlg->Values().miniPlayerCorner, 0);

    dlg->SetMiniPlayerCorner(99);
    EXPECT_EQ(dlg->Values().miniPlayerCorner, 3);
    dlg->SetMiniPlayerCorner(-4);
    EXPECT_EQ(dlg->Values().miniPlayerCorner, 0);
}

TEST_F(SettingsDlgTest, ThemeChoice)
{
    auto dlg = Create();
    auto* theme = Control<ui::SegmentedControl>(dlg.get(), StringID::LABEL_THEME);
    ASSERT_NE(theme, nullptr);
    ASSERT_EQ(theme->Count(), 3);
    theme->SetCurrentIndex(2);
    emit theme->Activated(2);
    EXPECT_EQ(dlg->Values().theme, static_cast<int>(ui::SchemePreference::Dark));
    EXPECT_EQ(changes, 1);
}

TEST_F(SettingsDlgTest, TrayUnavailable)
{
    values.trayAvailable = false;
    values.trayIcon = true;
    auto dlg = Create();
    auto* tray = Control<ui::ToggleSwitch>(dlg.get(), StringID::LABEL_TRAY_ICON);
    ASSERT_NE(tray, nullptr);
    EXPECT_FALSE(tray->isEnabled());
    EXPECT_FALSE(tray->isChecked());
}

TEST_F(SettingsDlgTest, DeviceChoice)
{
    auto dlg = Create();
    auto* device = Control<ui::ComboBox>(dlg.get(), StringID::LABEL_SOUND_DEVICE);
    ASSERT_NE(device, nullptr);
    ASSERT_EQ(device->count(), 3);
    device->setCurrentIndex(2);
    emit device->activated(2);
    EXPECT_EQ(dlg->Values().audioDevice, QStringLiteral("dev2"));
    EXPECT_EQ(changes, 1);
}

TEST_F(SettingsDlgTest, DevicesListedLaterKeepTheSelection)
{
    values.devices.resize(1);
    auto dlg = Create();
    auto* device = Control<ui::ComboBox>(dlg.get(), StringID::LABEL_SOUND_DEVICE);
    ASSERT_NE(device, nullptr);
    EXPECT_EQ(device->count(), 1);

    dlg->SetDevices({ { QStringLiteral("default"), QStringLiteral("Default") }, { QStringLiteral("usb"), QStringLiteral("USB DAC") } },
        QStringLiteral("default"));
    EXPECT_EQ(device->count(), 2);
    EXPECT_EQ(dlg->Values().audioDevice, QStringLiteral("default"));
    EXPECT_EQ(changes, 0);

    device->setCurrentIndex(1);
    dlg->SetDevices({ { QStringLiteral("default"), QStringLiteral("Default") }, { QStringLiteral("usb"), QStringLiteral("USB DAC") },
        { QStringLiteral("hdmi"), QStringLiteral("HDMI") } }, QStringLiteral("default"));
    EXPECT_EQ(dlg->Values().audioDevice, QStringLiteral("usb"));
}

TEST_F(SettingsDlgTest, LanguageChoice)
{
    auto dlg = Create();
    auto* language = Control<ui::ComboBox>(dlg.get(), StringID::LABEL_LANGUAGE);
    ASSERT_NE(language, nullptr);
    EXPECT_EQ(language->count(), static_cast<int>(values.languages.size()));
    language->setCurrentIndex(2);
    emit language->activated(2);
    EXPECT_EQ(dlg->Values().languageIndex, 2);
}

TEST_F(SettingsDlgTest, EveryPageCanBeShown)
{
    auto dlg = Create();

    for (int page = 0; page < static_cast<int>(Page::Count); ++page)
    {
        dlg->ShowPage(static_cast<Page>(page));
        Settle(1);
        EXPECT_EQ(dlg->CurrentPage(), static_cast<Page>(page));
        ASSERT_NE(dlg->PageScrollArea(static_cast<Page>(page)), nullptr);
        EXPECT_TRUE(dlg->PageScrollArea(static_cast<Page>(page))->isVisible()) << page;
    }
    dlg->ShowPage(Page::Count);
    EXPECT_EQ(dlg->CurrentPage(), Page::About);
}

TEST_F(SettingsDlgTest, EverySettingExplainsItself)
{
    auto dlg = Create();

    for (const Page page : { Page::Receiver, Page::Sound, Page::Equalizer, Page::Control, Page::Window, Page::System })
    {
        dlg->ShowPage(page);
        Settle(1);
        QWidget* content = dlg->PageScrollArea(page)->widget();

        for (ui::Row* row : content->findChildren<ui::Row*>())
        {
            if (!row->Control() || qobject_cast<ui::NavigationRow*>(row))
            {
                continue;
            }
            ASSERT_NE(row->Help(), nullptr) << "no help: " << row->Title()->text().toStdString();
            EXPECT_GE(row->Help()->HelpText().length(), 50) << row->Title()->text().toStdString();
        }
    }
}

TEST_F(SettingsDlgTest, EveryHelpButtonIsNamed)
{
    auto dlg = Create();

    for (ui::HelpButton* help : dlg->findChildren<ui::HelpButton*>())
    {
        EXPECT_FALSE(help->accessibleName().isEmpty());
        EXPECT_FALSE(help->Topic().isEmpty());
        EXPECT_FALSE(help->Topic().contains(QLatin1Char('&')));
        EXPECT_TRUE(help->focusPolicy() & Qt::TabFocus);
    }
    EXPECT_GE(dlg->findChildren<ui::HelpButton*>().size(), 30);
}

TEST_F(SettingsDlgTest, SearchFindsSettings)
{
    auto dlg = Create();
    Search(dlg.get(), QStringLiteral("AirPlay"));
    EXPECT_GE(VisibleSearchResults(dlg.get()), 3);

    Search(dlg.get(), QStringLiteral("mini"));
    EXPECT_GE(VisibleSearchResults(dlg.get()), 3);
}

TEST_F(SettingsDlgTest, SearchLooksIntoTheExplanations)
{
    auto dlg = Create();
    // (only in the explanation of the exclusive mode)
    Search(dlg.get(), QStringLiteral("DAC"));
    EXPECT_GE(VisibleSearchResults(dlg.get()), 1);
}

TEST_F(SettingsDlgTest, SearchWithoutResults)
{
    auto dlg = Create();
    Search(dlg.get(), QStringLiteral("qqqxyz"));
    EXPECT_EQ(VisibleSearchResults(dlg.get()), 0);

    bool emptyShown = false;

    for (auto* label : dlg->findChildren<QLabel*>())
    {
        if (label->text() == S(config, StringID::SEARCH_NOTHING_FOUND) && label->isVisibleTo(dlg.get()))
        {
            emptyShown = true;
        }
    }
    EXPECT_TRUE(emptyShown);
}

TEST_F(SettingsDlgTest, ClearingTheSearchReturnsToThePage)
{
    auto dlg = Create();
    dlg->ShowPage(Page::Window);
    Search(dlg.get(), QStringLiteral("AirPlay"));
    EXPECT_FALSE(dlg->PageScrollArea(Page::Window)->isVisible());
    Search(dlg.get(), {});
    EXPECT_TRUE(dlg->PageScrollArea(Page::Window)->isVisible());
}

TEST_F(SettingsDlgTest, EscClearsTheSearchFirst)
{
    auto dlg = Create();
    QLineEdit* search = SearchField(dlg.get());
    ASSERT_NE(search, nullptr);
    search->setText(QStringLiteral("mini"));
    Settle();

    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(search, &escape);
    Settle();
    EXPECT_TRUE(search->text().isEmpty());
    EXPECT_TRUE(dlg->isVisible());
}

TEST_F(SettingsDlgTest, SearchResultLeadsToTheSetting)
{
    auto dlg = Create();
    Search(dlg.get(), S(config, StringID::LABEL_THEME));

    ui::NavigationRow* result = nullptr;

    for (auto* row : dlg->findChildren<ui::NavigationRow*>())
    {
        if (row->isVisibleTo(dlg.get()) && row->text() == S(config, StringID::LABEL_THEME))
        {
            result = row;
        }
    }
    ASSERT_NE(result, nullptr);
    result->click();
    Settle();
    EXPECT_EQ(dlg->CurrentPage(), Page::Window);
    EXPECT_TRUE(SearchField(dlg.get())->text().isEmpty());
}

TEST_F(SettingsDlgTest, DoneAppliesTheLastChange)
{
    auto dlg = Create();
    dlg->reject();
    EXPECT_EQ(changes, 1);
}

TEST_F(SettingsDlgTest, ReloadShowsNewValuesSilently)
{
    auto dlg = Create();
    SettingsValues other = values;
    other.apName = QStringLiteral("Bedroom");
    other.keepSticky = true;
    other.miniPlayerCorner = 1;
    other.theme = 2;
    other.latencyPreset = AppSettings::LatencyPreset::Stable;
    other.audioDevice = QStringLiteral("dev1");
    other.logToFile = true;

    dlg->Reload(other);
    Settle();
    EXPECT_EQ(changes, 0);
    ExpectSameValues(dlg->Values(), other);
}

TEST_F(SettingsDlgTest, ReloadAfterACustomBufferDoesntReport)
{
    values.latencyPreset = AppSettings::LatencyPreset::Custom;
    values.startFillMs = 300;
    auto dlg = Create();
    SettingsValues other = values;
    other.startFillMs = 900;
    dlg->Reload(other);

    // (the buffer reports its changes after a pause)
    QElapsedTimer timer;
    timer.start();

    while (timer.elapsed() < 600)
    {
        Settle(1);
    }
    EXPECT_EQ(changes, 0);
    EXPECT_EQ(dlg->Values().startFillMs, 900);
}

TEST_F(SettingsDlgTest, WindowCanBeMinimizedAndMaximized)
{
    auto dlg = Create();
    const auto flags = dlg->windowFlags();
    EXPECT_TRUE(flags & Qt::WindowMinimizeButtonHint);
    EXPECT_TRUE(flags & Qt::WindowMaximizeButtonHint);
    EXPECT_TRUE(flags & Qt::WindowCloseButtonHint);
    EXPECT_GE(dlg->minimumWidth(), 700);
}

TEST_F(SettingsDlgTest, RussianFitsTheSidebar)
{
    SetLanguage(config, "ru-ru");
    values = SampleValues(config);
    auto dlg = Create();
    int sections = 0;

    for (auto* button : dlg->findChildren<QAbstractButton*>())
    {
        // the sections on the left (plain buttons of their own)
        if (button->metaObject()->className() != QByteArray("QAbstractButton") || button->text().isEmpty())
        {
            continue;
        }
        ++sections;
        QFont font = ui::Theme::Font(ui::TextStyle::Body);
        font.setWeight(QFont::DemiBold);
        const int needed = QFontMetrics(font).horizontalAdvance(button->text()) + 50;
        EXPECT_LE(needed, button->width()) << button->text().toStdString();
    }
    EXPECT_EQ(sections, static_cast<int>(Page::Count));
    EXPECT_EQ(changes, 0);
}

TEST_F(SettingsDlgTest, CreatedQuickly)
{
    // the window is created in advance, but it must not stall the app for long when that happens
    QElapsedTimer timer;
    timer.start();
    auto dlg = std::make_unique<SettingsDlg>(values, [this](int id) { return S(config, id); }, config, nullptr);
    const qint64 created = timer.elapsed();
    ShowOffscreen(dlg.get());
    const qint64 shown = timer.elapsed();
    std::cout << "[ settings ] created in " << created << " ms, shown after " << shown << " ms" << std::endl;
    EXPECT_LT(created, 150);
}

TEST_F(SettingsDlgTest, ShownAgainQuickly)
{
    auto dlg = Create();
    dlg->hide();
    Settle();

    QElapsedTimer timer;
    timer.start();
    SettingsValues other = values;
    other.keepSticky = true;
    dlg->Reload(other);
    dlg->ShowPage(Page::Sound);
    dlg->show();
    Settle();
    const qint64 elapsed = timer.elapsed();
    std::cout << "[ settings ] reloaded and shown again in " << elapsed << " ms" << std::endl;
    EXPECT_LT(elapsed, 150);
}

namespace
{
    // records every window shown while it's installed
    class ShownWindows
        : public QObject
    {
    public:
        ShownWindows()
        {
            qApp->installEventFilter(this);
        }

        ~ShownWindows() override
        {
            qApp->removeEventFilter(this);
        }

        int count{ 0 };

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if ((event->type() == QEvent::Show || event->type() == QEvent::WinIdChange) && watched->isWidgetType() &&
                static_cast<QWidget*>(watched)->isWindow())
            {
                ++count;
            }
            return false;
        }
    };
}

TEST_F(SettingsDlgTest, CreatingItOpensNoOtherWindow)
{
    // (a label shown before it had a parent became a window of its own for a moment: slow, and it flickered)
    ShownWindows shown;
    {
        SettingsDlg dlg(values, [this](int id) { return S(config, id); }, config, nullptr);
    }
    EXPECT_EQ(shown.count, 0);
}

TEST_F(SettingsDlgTest, ShowingItOpensJustItself)
{
    auto dlg = std::make_unique<SettingsDlg>(values, [this](int id) { return S(config, id); }, config, nullptr);
    ShownWindows shown;
    ShowOffscreen(dlg.get());

    for (int page = 0; page < static_cast<int>(Page::Count); ++page)
    {
        dlg->ShowPage(static_cast<Page>(page));
        Settle(1);
    }
    EXPECT_LE(shown.count, 2);  // (Show, and the native window)
}

TEST_F(SettingsDlgTest, ExclusiveModeTellsWhereItDoesNotWork)
{
    const QString note = S(config, StringID::SUBTITLE_EXCLUSIVE_REFUSED).arg(QStringLiteral("Speakers (Virtual Audio)"));
    values.exclusive = true;
    values.exclusiveNote = note;
    auto dlg = Create();
    ui::Row* row = Row(dlg.get(), StringID::LABEL_EXCLUSIVE_MODE);
    ASSERT_NE(row, nullptr);
    auto* toggle = qobject_cast<ui::ToggleSwitch*>(row->Control());
    ASSERT_NE(toggle, nullptr);
    EXPECT_EQ(row->Subtitle()->text(), note);

    // off: the usual subtitle. On again: every device is tried again, so the note is gone
    toggle->click();
    EXPECT_FALSE(dlg->Values().exclusive);
    EXPECT_EQ(row->Subtitle()->text(), S(config, StringID::SUBTITLE_EXCLUSIVE));
    toggle->click();
    EXPECT_TRUE(dlg->Values().exclusive);
    EXPECT_EQ(row->Subtitle()->text(), S(config, StringID::SUBTITLE_EXCLUSIVE));
}

TEST_F(SettingsDlgTest, ExclusiveModeOffHasNoNote)
{
    values.exclusive = false;
    values.exclusiveNote = QStringLiteral("a note");
    auto dlg = Create();
    ui::Row* row = Row(dlg.get(), StringID::LABEL_EXCLUSIVE_MODE);
    ASSERT_NE(row, nullptr);
    EXPECT_EQ(row->Subtitle()->text(), S(config, StringID::SUBTITLE_EXCLUSIVE));
}

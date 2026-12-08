#include "UiPreview.h"
#include "AppInfo.h"
#include "AppSettings.h"
#include "BugReportDlg.h"
#include "SettingsDlg.h"
#include "TimeLabel.h"
#include "localization/LanguageManager.h"
#include "localization/StringIDs.h"
#include "ui/AppIcon.h"
#include "ui/Controls.h"
#include "ui/Graphics.h"
#include "ui/Grouped.h"
#include "ui/Icons.h"
#include "ui/MiniPlayer.h"
#include "ui/NoticeBar.h"
#include "ui/UpdateBanner.h"
#include "ui/Style.h"
#include "ui/Theme.h"
#include "ui/TurntableView.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFontInfo>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QPainterPath>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextStream>
#include <QVBoxLayout>

#include <cmath>
#include <functional>

using namespace std;

namespace
{
    // an abstract "album cover" of our own: a dusk over hills
    QImage SampleArtDusk(int size)
    {
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);

        QLinearGradient sky(0, 0, 0, size);
        sky.setColorAt(0., QColor(0x14, 0x1E, 0x4F));
        sky.setColorAt(0.55, QColor(0xB4, 0x3F, 0x6B));
        sky.setColorAt(0.8, QColor(0xFF, 0x8A, 0x5B));
        sky.setColorAt(1., QColor(0xFF, 0xC4, 0x7A));
        painter.fillRect(image.rect(), sky);

        // the sun
        QRadialGradient sun(QPointF(size * 0.62, size * 0.62), size * 0.2);
        sun.setColorAt(0., QColor(0xFF, 0xF1, 0xC9));
        sun.setColorAt(0.7, QColor(0xFF, 0xD0, 0x8A));
        sun.setColorAt(1., QColor(0xFF, 0xD0, 0x8A, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(sun);
        painter.drawEllipse(QPointF(size * 0.62, size * 0.62), size * 0.2, size * 0.2);

        // stars
        for (int i = 0; i < 40; ++i)
        {
            const qreal x = std::fmod(i * 97.13, 1.) * size;
            const qreal y = std::fmod(i * 0.6180339 * 7., 1.) * size * 0.45;
            painter.setBrush(QColor(255, 255, 255, 60 + (i * 37) % 120));
            painter.drawEllipse(QPointF(x, y), size * 0.0035, size * 0.0035);
        }

        // hills
        const auto hill = [&](qreal base, qreal amplitude, qreal phase, const QColor& color)
        {
            QPainterPath path;
            path.moveTo(0, size);

            for (int x = 0; x <= size; x += 4)
            {
                const qreal t = static_cast<qreal>(x) / size;
                path.lineTo(x, size * (base - amplitude * std::sin(t * 5.2 + phase) * std::cos(t * 2.1 + phase * 0.5)));
            }
            path.lineTo(size, size);
            path.closeSubpath();
            painter.fillPath(path, color);
        };
        hill(0.74, 0.06, 0.3, QColor(0x5A, 0x22, 0x5E));
        hill(0.82, 0.05, 1.7, QColor(0x33, 0x16, 0x45));
        hill(0.91, 0.04, 2.9, QColor(0x1A, 0x0E, 0x2B));
        return image;
    }

    // a bright one: mint and lemon shapes
    QImage SampleArtBright(int size)
    {
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(image.rect(), QColor(0xE9, 0xF7, 0xEF));

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0x7F, 0xD8, 0xBE));
        painter.drawEllipse(QPointF(size * 0.3, size * 0.35), size * 0.28, size * 0.28);
        painter.setBrush(QColor(0xFF, 0xE0, 0x66));
        painter.drawRect(QRectF(size * 0.45, size * 0.5, size * 0.42, size * 0.36));
        painter.setBrush(QColor(0x2E, 0x86, 0xAB));
        painter.drawEllipse(QPointF(size * 0.72, size * 0.28), size * 0.12, size * 0.12);
        return image;
    }

    // a shown widget rendered at twice its size (sharp on high-DPI screens)
    QPixmap Grab2x(QWidget* widget)
    {
        QPixmap pixmap(widget->size() * 2);
        pixmap.setDevicePixelRatio(2.);
        pixmap.fill(Qt::transparent);
        widget->render(&pixmap, QPoint(), QRegion(), QWidget::DrawWindowBackground | QWidget::DrawChildren);
        return pixmap;
    }

    // a screenshot for the README: rounded, a hairline and a soft shadow, on a transparent background
    QImage Framed(const QPixmap& content, bool dark)
    {
        const qreal dpr = content.devicePixelRatio();
        const QSizeF size = QSizeF(content.size()) / dpr;
        constexpr qreal margin = 28.;
        constexpr qreal radius = 10.;

        QImage canvas(((size + QSizeF(2 * margin, 2 * margin)) * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        canvas.setDevicePixelRatio(dpr);
        canvas.fill(Qt::transparent);

        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF rect(QPointF(margin, margin), size);
        ui::gfx::DrawShadow(painter, rect, radius, 22., QPointF(0., 8.), QColor(0, 0, 0, dark ? 150 : 60));

        QPainterPath clip;
        clip.addRoundedRect(rect, radius, radius);
        painter.save();
        painter.setClipPath(clip);
        painter.drawPixmap(rect.topLeft(), content);
        painter.restore();
        painter.setPen(QPen(dark ? QColor(255, 255, 255, 28) : QColor(0, 0, 0, 30), 1.));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
        return canvas;
    }

    struct Context
    {
        QDir                        directory;
        SharedPtr<IValueCollection> config;
        QString                     language;   // "en", "ru"
        QString                     scheme;     // "light", "dark"
        QStringList                 written;

        QString GetString(int id) const
        {
            return QString::fromStdString(GetLanguageManager(config)->GetString(id));
        }

        QString Name(const QString& what) const
        {
            return directory.filePath(what + QStringLiteral("-") + language + QStringLiteral("-") + scheme + QStringLiteral(".png"));
        }

        void Save(const QPixmap& pixmap, const QString& what)
        {
            const QString path = Name(what);
            pixmap.save(path);
            written.append(path);
        }

        void Save(const QImage& image, const QString& what)
        {
            const QString path = Name(what);
            image.save(path);
            written.append(path);
        }
    };

    void Settle()
    {
        for (int i = 0; i < 5; ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    // shows a top level widget off screen and grabs it
    QPixmap Grab(QWidget* widget)
    {
        widget->setAttribute(Qt::WA_DontShowOnScreen);
        widget->show();
        Settle();
        return widget->grab();
    }

    // a menu (with its translucent shadow margin) rendered into a pixmap
    QPixmap RenderMenu(QMenu* menu, qreal dpr)
    {
        menu->ensurePolished();
        menu->adjustSize();
        const QSize size = menu->sizeHint();
        menu->resize(size);

        QPixmap pixmap(size * dpr);
        pixmap.setDevicePixelRatio(dpr);
        pixmap.fill(Qt::transparent);
        menu->render(&pixmap, QPoint(), QRegion(), QWidget::DrawChildren);
        return pixmap;
    }

    QMenu* MoreMenu(const Context& context)
    {
        auto* menu = new QMenu;
        const auto add = [&](ui::Glyph glyph, int textId, const QList<QKeySequence>& shortcuts)
        {
            QAction* action = menu->addAction(ui::Icons::Icon(glyph), context.GetString(textId));
            action->setShortcuts(shortcuts);
        };
        add(ui::Glyph::Gear, StringID::BUTTON_SETTINGS, { QKeySequence(Qt::CTRL | Qt::Key_Comma) });
        add(ui::Glyph::Equalizer, StringID::BUTTON_SOUND_EQ, { QKeySequence(Qt::CTRL | Qt::Key_E) });
        add(ui::Glyph::MiniPlayer, StringID::BUTTON_MINI_PLAYER, { QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M) });
        menu->addSeparator();
        add(ui::Glyph::MinimizeToTray, StringID::MENU_MINIMIZE, { QKeySequence(Qt::CTRL | Qt::Key_M) });
        add(ui::Glyph::Update, StringID::MENU_CHECK_UPDATES, {});
        add(ui::Glyph::InfoCircle, StringID::MENU_ABOUT, { QKeySequence(Qt::Key_F1) });
        menu->addSeparator();
        QList<QKeySequence> quit{ QKeySequence(Qt::CTRL | Qt::Key_Q) };
        quit.append(QKeySequence::keyBindings(QKeySequence::StandardKey::Close));
        add(ui::Glyph::Power, StringID::MENU_QUIT, quit);
        return menu;
    }

    QMenu* TrayMenu(const Context& context)
    {
        auto* menu = new QMenu;
        menu->addAction(ui::Icons::Icon(ui::Glyph::Window), context.GetString(StringID::MENU_SHOW_APP_WINDOW));
        menu->addAction(ui::Icons::Icon(ui::Glyph::MiniPlayer), context.GetString(StringID::BUTTON_MINI_PLAYER));
        QAction* trackInfo = menu->addAction(context.GetString(StringID::MENU_SHOW_TRACK_INFO_IN_TRAY));
        trackInfo->setCheckable(true);
        trackInfo->setChecked(true);
        menu->addSeparator();
        menu->addAction(ui::Icons::Icon(ui::Glyph::Equalizer), context.GetString(StringID::BUTTON_SOUND_EQ));
        menu->addAction(ui::Icons::Icon(ui::Glyph::Gear), context.GetString(StringID::BUTTON_SETTINGS));
        menu->addSeparator();
        menu->addAction(ui::Icons::Icon(ui::Glyph::Power), context.GetString(StringID::MENU_QUIT));
        menu->setDefaultAction(menu->actions().at(0));
        return menu;
    }

    enum class MainState
    {
        Idle,
        Playing,
        PausedNoArt,
        PlayingBright,
    };

    // the main window's content in a state
    unique_ptr<ui::TurntableView> MainView(Context& context, MainState state)
    {
        auto view = make_unique<ui::TurntableView>();
        auto* remaining = new TimeLabel(context.config, TimeLabel::undefinedTimeLabel);
        view->SetRemainingLabel(remaining);
        view->SetAccessibleTexts(context.GetString(StringID::ACCESSIBLE_PROGRESS), context.GetString(StringID::ACCESSIBLE_VOLUME_LEVEL),
            context.GetString(StringID::ACCESSIBLE_RECORD));
        view->SetButtonTexts(context.GetString(StringID::BUTTON_SOUND_EQ), context.GetString(StringID::BUTTON_SETTINGS),
            context.GetString(StringID::BUTTON_MINI_PLAYER));

        const QString name = QStringLiteral("Living Room");
        view->SetIdleTexts(context.GetString(StringID::NOW_PLAYING_WAITING), context.GetString(StringID::NOW_PLAYING_HINT).arg(name));

        if (state == MainState::Idle)
        {
            view->SetStatus(ui::TurntableView::Status::Ready, context.GetString(StringID::STATUS_READY) + QStringLiteral(" \u00B7 ") + name);
            view->SetSession(false);
            view->SetTrack(QStringLiteral("AirPlay"), {}, {});
        }
        else
        {
            const QString client = QStringLiteral("iPhone 15 Pro");
            const bool playing = state != MainState::PausedNoArt;

            view->SetSession(true);
            view->SetStatus(playing ? ui::TurntableView::Status::Playing : ui::TurntableView::Status::Connected,
                playing ? context.GetString(StringID::STATUS_PLAYING_FROM).arg(client) :
                context.GetString(StringID::STATUS_PAUSED) + QStringLiteral(" \u00B7 ") + client);
            view->SetProtocol(QStringLiteral("AirPlay 2 \u00B7 ") + context.GetString(StringID::SCOPE_ONE_APP),
                context.GetString(StringID::TOOLTIP_SCOPE_ONE_APP));

            if (state == MainState::PlayingBright)
            {
                view->SetTrack(QStringLiteral("Paper Boats"), QStringLiteral("The Mint Lemons"), QStringLiteral("Summer Sketches"));
                view->SetArtwork(SampleArtBright(600));
            }
            else if (state == MainState::Playing)
            {
                view->SetTrack(QStringLiteral("Midnight City Lights (Extended Version)"), QStringLiteral("Aurora Lane"), QStringLiteral("Neon Horizons"));
                view->SetArtwork(SampleArtDusk(600));
            }
            else
            {
                view->SetTrack(QStringLiteral("Slow Morning"), QStringLiteral("Quiet Harbor"), QStringLiteral("Tides"));
            }
            remaining->SetValue(94, 245);
            view->SetProgress(94, 245, TimeLabel::FormatTimeInfo(94));
            view->SetPlaying(playing);
            view->SetRemoteControlAvailable(true);
            view->PlayPauseButton()->SetGlyph(playing ? ui::Glyph::Pause : ui::Glyph::Play, false);
            view->SetVolume(0.62);
            view->SetCaption(QStringLiteral("ALAC 44.1 kHz \u00B7 16-bit"), QStringLiteral("AirPlay 2 | buffered (TCP) | ..."));
        }
        view->resize(view->sizeHint());
        return view;
    }

    // the mini player in a state, on a piece of "desktop"
    QImage MiniView(Context& context, MainState state, bool desktop = true)
    {
        ui::MiniPlayer mini;
        mini.SetTexts(context.GetString(StringID::MINI_OPEN), context.GetString(StringID::MINI_HIDE));

        if (state == MainState::Idle)
        {
            mini.SetSession(false);
            mini.SetTrack(context.GetString(StringID::NOW_PLAYING_WAITING), QStringLiteral("Living Room"));
        }
        else
        {
            const bool playing = state != MainState::PausedNoArt;
            mini.SetSession(true);
            mini.SetRemoteControlAvailable(true);
            mini.SetPlaying(playing);
            mini.PlayPauseButton()->SetGlyph(playing ? ui::Glyph::Pause : ui::Glyph::Play, false);
            mini.SetProgress(94. / 245.);

            if (state == MainState::Playing)
            {
                mini.SetTrack(QStringLiteral("Midnight City Lights (Extended Version)"), QStringLiteral("Aurora Lane"));
                mini.SetArtwork(SampleArtDusk(300));
            }
            else
            {
                mini.SetTrack(QStringLiteral("Slow Morning"), context.GetString(StringID::STATUS_PAUSED) + QStringLiteral(" \u00B7 Quiet Harbor"));
            }
        }
        mini.resize(mini.sizeHint());
        const QPixmap shown = Grab(&mini);
        const QPixmap pixmap = desktop ? shown : Grab2x(&mini);

        QImage canvas((pixmap.size() / pixmap.devicePixelRatio() + QSize(40, 40)) * pixmap.devicePixelRatio(), QImage::Format_ARGB32_Premultiplied);
        canvas.setDevicePixelRatio(pixmap.devicePixelRatio());
        canvas.fill(Qt::transparent);
        QPainter painter(&canvas);

        if (desktop)
        {
            QLinearGradient gradient(0, 0, canvas.width(), canvas.height());
            gradient.setColorAt(0., ui::Theme::Instance().IsDark() ? QColor(0x1B, 0x26, 0x3B) : QColor(0xC9, 0xD8, 0xEA));
            gradient.setColorAt(1., ui::Theme::Instance().IsDark() ? QColor(0x3A, 0x22, 0x3F) : QColor(0xEC, 0xD6, 0xE0));
            painter.fillRect(QRectF(QPointF(), QSizeF(canvas.size()) / canvas.devicePixelRatio()), gradient);
        }
        painter.drawPixmap(QPointF(20, 20), pixmap);
        painter.end();
        return canvas;
    }

    // the banner of an update, on a piece of "desktop"
    QImage BannerView(Context& context, ui::UpdateBanner::Mode mode)
    {
        const auto S = [&context](int id) { return context.GetString(id); };
        ui::UpdateBanner banner;
        banner.SetButtonTexts(S(StringID::BUTTON_UPDATE), S(StringID::BUTTON_REMIND_LATER), S(StringID::BUTTON_SKIP_VERSION),
            S(StringID::BUTTON_INSTALL_NOW), S(StringID::UPDATE_RELEASE_NOTES), S(StringID::CLOSE));

        const QString title = S(StringID::UPDATE_AVAILABLE_TITLE);

        switch (mode)
        {
        case ui::UpdateBanner::Mode::Offer:
            banner.SetMode(mode, title, S(StringID::UPDATE_BANNER_TEXT).arg(QStringLiteral("1.3.0"), QString::fromUtf8(AppInfo::Version)));
            break;

        case ui::UpdateBanner::Mode::Downloading:
            banner.SetMode(mode, title, S(StringID::UPDATE_DOWNLOADING).arg(QStringLiteral("1.3.0")));
            banner.SetProgress(0.42);
            break;

        default:
            banner.SetMode(mode, title, S(StringID::UPDATE_WAITING).arg(QStringLiteral("1.3.0")));
            break;
        }
        const QPixmap pixmap = Grab(&banner);

        QImage canvas((pixmap.size() / pixmap.devicePixelRatio() + QSize(40, 40)) * pixmap.devicePixelRatio(), QImage::Format_ARGB32_Premultiplied);
        canvas.setDevicePixelRatio(pixmap.devicePixelRatio());
        QPainter painter(&canvas);
        QLinearGradient gradient(0, 0, canvas.width(), canvas.height());
        gradient.setColorAt(0., ui::Theme::Instance().IsDark() ? QColor(0x1B, 0x26, 0x3B) : QColor(0xC9, 0xD8, 0xEA));
        gradient.setColorAt(1., ui::Theme::Instance().IsDark() ? QColor(0x3A, 0x22, 0x3F) : QColor(0xEC, 0xD6, 0xE0));
        painter.fillRect(QRectF(QPointF(), QSizeF(canvas.size()) / canvas.devicePixelRatio()), gradient);
        painter.drawPixmap(QPointF(20, 20), pixmap);
        painter.end();
        return canvas;
    }

    SettingsValues SampleSettings(const Context& context)
    {
        SettingsValues values;
        values.apName = QStringLiteral("Living Room");
        values.password = QStringLiteral("secret");
        values.hasPassword = false;
        values.devices = {
            { QStringLiteral("default"), context.GetString(StringID::LABEL_DEFAULT_DEVICE) },
            { QStringLiteral("dev1"), QStringLiteral("Speakers (Realtek(R) Audio)") },
            { QStringLiteral("dev2"), QStringLiteral("Headphones (WH-1000XM5 Stereo)") },
        };
        values.audioDevice = QStringLiteral("default");
        values.latencyPreset = AppSettings::LatencyPreset::Balanced;
        values.startFillMs = 300;
        values.customDeviceBufferMs = 100;
        values.languages = { { context.GetString(StringID::LANGUAGE_AUTOMATIC), QString{} } };

        for (const auto& entry : AppSettings::GetLanguages())
        {
            values.languages.emplace_back(QString::fromUtf8(entry.nativeName), QString::fromUtf8(entry.code));
        }
        values.autostart = true;
        return values;
    }

    void RenderSet(Context& context, bool full)
    {
        const auto S = [&context](int id) { return context.GetString(id); };
        ui::ToggleSwitch::SetStateTexts(S(StringID::SWITCH_ON), S(StringID::SWITCH_OFF));
        ui::HelpButton::SetAccessibleTemplate(S(StringID::HELP_MORE));

        // main window: idle, playing (+ its menu)
        {
            auto view = MainView(context, MainState::Idle);
            context.Save(Grab(view.get()), QStringLiteral("main-idle"));
        }
        // ... with a notice above the turntable (as MainDlg puts it)
        if (full)
        {
            for (const bool crash : { false, true })
            {
                QWidget window;
                auto* layout = new QVBoxLayout(&window);
                layout->setContentsMargins(0, 0, 0, 0);
                layout->setSpacing(0);
                auto* frame = new QWidget(&window);
                auto* frameLayout = new QVBoxLayout(frame);
                frameLayout->setContentsMargins(16, 12, 16, 0);
                auto* notice = new ui::NoticeBar(frame);
                notice->SetCloseText(S(StringID::NOTICE_CLOSE));

                if (crash)
                {
                    notice->SetNotice(ui::NoticeBar::Kind::Error, S(StringID::NOTICE_CRASH_TITLE), S(StringID::NOTICE_CRASH_TEXT),
                        S(StringID::BUTTON_REPORT));
                }
                else
                {
                    notice->SetNotice(ui::NoticeBar::Kind::Warning, S(StringID::NOTICE_NOT_FOUND_TITLE), S(StringID::NOTICE_PUBLIC_TEXT),
                        S(StringID::BUTTON_MAKE_PRIVATE));
                }
                frameLayout->addWidget(notice);
                layout->addWidget(frame);
                auto view = MainView(context, MainState::Idle);
                layout->addWidget(view.release(), 1);
                context.Save(Grab(&window), crash ? QStringLiteral("main-notice-crash") : QStringLiteral("main-notice-network"));
            }
        }
        QPixmap playing;
        {
            auto view = MainView(context, MainState::Playing);
            playing = Grab(view.get());
            context.Save(playing, QStringLiteral("main-playing"));

            // the menu (right click, F10) below the button "Settings"
            unique_ptr<QMenu> menu(MoreMenu(context));
            const QPixmap menuPixmap = RenderMenu(menu.get(), playing.devicePixelRatio());
            const QWidget* button = view->SettingsButton();
            const int shadow = ui::Theme::Instance().IsHighContrast() ? 0 : ui::Style::MenuShadow;
            const QPoint anchor = button->mapTo(view.get(), QPoint(0, button->height() + 4));
            const QSizeF menuSize = QSizeF(menuPixmap.size()) / menuPixmap.devicePixelRatio();

            QPixmap composed = playing;
            QPainter painter(&composed);
            painter.drawPixmap(QPointF(std::min<qreal>(anchor.x() - shadow, view->width() - menuSize.width()),
                std::min<qreal>(anchor.y() - shadow, view->height() - menuSize.height())), menuPixmap);
            painter.end();
            context.Save(composed, QStringLiteral("main-menu"));
            context.Save(Framed(Grab2x(view.get()), ui::Theme::Instance().IsDark()), QStringLiteral("readme-main"));
        }
        if (full)
        {
            auto paused = MainView(context, MainState::PausedNoArt);
            context.Save(Grab(paused.get()), QStringLiteral("main-paused"));

            auto bright = MainView(context, MainState::PlayingBright);
            context.Save(Grab(bright.get()), QStringLiteral("main-bright"));

            // the smallest size
            auto smallest = MainView(context, MainState::Playing);
            smallest->resize(smallest->minimumSizeHint());
            context.Save(Grab(smallest.get()), QStringLiteral("main-small"));

            // 2x: crisp glyphs and corners?
            auto view = MainView(context, MainState::Playing);
            Grab(view.get());
            QPixmap twice(view->size() * 2);
            twice.setDevicePixelRatio(2.);
            twice.fill(Qt::black);
            view->render(&twice);
            context.Save(twice, QStringLiteral("main-playing-2x"));
        }

        // the banner of an update
        context.Save(BannerView(context, ui::UpdateBanner::Mode::Offer), QStringLiteral("update-offer"));

        if (full)
        {
            context.Save(BannerView(context, ui::UpdateBanner::Mode::Downloading), QStringLiteral("update-downloading"));
            context.Save(BannerView(context, ui::UpdateBanner::Mode::Waiting), QStringLiteral("update-waiting"));
        }

        // the mini player (on a "desktop", and as it is for the README)
        context.Save(MiniView(context, MainState::Playing), QStringLiteral("mini-playing"));
        context.Save(MiniView(context, MainState::Playing, false), QStringLiteral("readme-mini"));

        if (full)
        {
            context.Save(MiniView(context, MainState::PausedNoArt), QStringLiteral("mini-paused"));
            context.Save(MiniView(context, MainState::Idle), QStringLiteral("mini-idle"));
        }

        // settings: every page, the search
        {
            SettingsValues values = SampleSettings(context);
            values.hasPassword = context.scheme == QStringLiteral("dark");  // (the password row and the AirPlay 2 note)
            SettingsDlg dialog(values, S, context.config, nullptr);
            dialog.resize(1024, 640);
            Grab(&dialog);

            const std::pair<SettingsDlg::Page, const char*> pages[] = {
                { SettingsDlg::Page::Receiver, "settings-receiver" },
                { SettingsDlg::Page::Sound, "settings-sound" },
                { SettingsDlg::Page::Equalizer, "settings-equalizer" },
                { SettingsDlg::Page::Control, "settings-control" },
                { SettingsDlg::Page::Window, "settings-window" },
                { SettingsDlg::Page::System, "settings-system" },
                { SettingsDlg::Page::About, "settings-about" },
            };
            for (const auto& [page, name] : pages)
            {
                if (!full && page != SettingsDlg::Page::Receiver && page != SettingsDlg::Page::Sound)
                {
                    continue;
                }
                dialog.ShowPage(page);
                Settle();
                context.Save(dialog.grab(), QString::fromLatin1(name));

                // a long page: its end, too
                QScrollBar* bar = dialog.PageScrollArea(page)->verticalScrollBar();

                if (bar->maximum() > 0)
                {
                    bar->setValue(bar->maximum());
                    Settle();
                    context.Save(dialog.grab(), QString::fromLatin1(name) + QStringLiteral("-end"));
                    bar->setValue(0);
                }
            }
            // the explanation of a setting (the "?")
            {
                dialog.ShowPage(SettingsDlg::Page::Sound);
                Settle();
                ui::Row* exclusive = nullptr;

                for (ui::Row* row : dialog.findChildren<ui::Row*>())
                {
                    if (row->Title()->text() == S(StringID::LABEL_EXCLUSIVE_MODE))
                    {
                        exclusive = row;
                    }
                }
                if (exclusive && exclusive->Help())
                {
                    QWidget* flyout = exclusive->Help()->ShowFlyout();
                    Settle();
                    const QPoint offset = flyout->geometry().topLeft() - dialog.geometry().topLeft();
                    QPixmap composed = dialog.grab();
                    QPixmap composed2x = Grab2x(&dialog);
                    {
                        QPainter painter(&composed);
                        painter.drawPixmap(offset, flyout->grab());
                        QPainter painter2x(&composed2x);
                        painter2x.drawPixmap(offset, Grab2x(flyout));
                    }
                    flyout->close();
                    Settle();
                    context.Save(composed, QStringLiteral("settings-help"));
                    context.Save(Framed(composed2x, ui::Theme::Instance().IsDark()), QStringLiteral("readme-settings"));
                }
            }
            if (full)
            {
                dialog.SetSearchText(context.language == QStringLiteral("ru") ? QStringLiteral("мини") : QStringLiteral("mini"));
                Settle();
                context.Save(dialog.grab(), QStringLiteral("settings-search"));

                dialog.SetSearchText(QStringLiteral("xyz"));
                Settle();
                context.Save(dialog.grab(), QStringLiteral("settings-search-none"));
                dialog.SetSearchText({});
            }
        }

        // "Report a problem"
        if (full)
        {
            BugReportDlg::Input input;
            input.systemDetails = QStringLiteral("Sonora Play 1.2.0 (installed, x86_64)\nWindows: Windows 11 Version 24H2 (10.0.26100, x86_64)\n"
                "AirPlay 2: on | password: off | service discovery: Windows\nOutput: Windows default device | exclusive mode: off\n"
                "Last sender: iPhone16,1, iPhone OS 18.2, AirPlay 870.14.1\nNetwork: private | firewall: allowed | VPN: off");
            input.device = QStringLiteral("iPhone16,1, iPhone OS 18.2, AirPlay 870.14.1");
            input.debugLog = true;

            for (int i = 0; i < 80; ++i)
            {
                input.log << QStringLiteral("[2026-12-08 10:%1:00.000] [info] RTSP SET_PARAMETER from <ip1>").arg(i % 60, 2, 10, QLatin1Char('0'));
            }
            {
                BugReportDlg report(S, input, nullptr);
                report.SetKind(BugReportDlg::Kind::NoSound);
                report.WhatField()->setPlainText(context.language == QStringLiteral("ru") ? QStringLiteral("После паузы звук не возвращается") :
                    QStringLiteral("After a pause, the sound doesn't come back"));
                context.Save(Grab(&report), QStringLiteral("report"));
            }
            {
                BugReportDlg::Input notFound = input;
                notFound.device.clear();
                notFound.debugLog = false;
                notFound.networkProblem = S(StringID::NOTICE_PUBLIC_TEXT);
                notFound.canFixNetwork = true;
                BugReportDlg report(S, notFound, nullptr);
                report.SetKind(BugReportDlg::Kind::NotFound);
                context.Save(Grab(&report), QStringLiteral("report-not-found"));
            }
            {
                BugReportDlg::Input crash = input;
                crash.crash = QStringLiteral("Sonora Play 1.2.0, 2026-12-08 10:41:07\nexception 0xC0000005 in SonoraPlay.exe+0x1A2B3C, thread 7412");
                BugReportDlg report(S, crash, nullptr);
                context.Save(Grab(&report), QStringLiteral("report-crash"));
            }
        }

        // tray menu, message boxes
        if (full)
        {
            unique_ptr<QMenu> tray(TrayMenu(context));
            const QPixmap menuPixmap = RenderMenu(tray.get(), playing.devicePixelRatio());
            QPixmap canvas(menuPixmap.size() + QSize(40, 40) * menuPixmap.devicePixelRatio());
            canvas.setDevicePixelRatio(menuPixmap.devicePixelRatio());
            canvas.fill(ui::Theme::Instance().IsDark() ? QColor(0x20, 0x24, 0x2C) : QColor(0xD8, 0xE2, 0xEE));
            QPainter painter(&canvas);
            painter.drawPixmap(QPointF(20, 20), menuPixmap);
            painter.end();
            context.Save(canvas, QStringLiteral("tray-menu"));

            QMessageBox box;
            box.setIcon(QMessageBox::Information);
            box.setText(S(StringID::UPDATE_UP_TO_DATE).arg(QString::fromUtf8(AppInfo::Version)));
            box.addButton(S(StringID::OK), QMessageBox::AcceptRole);
            context.Save(Grab(&box), QStringLiteral("message"));

            QMessageBox warning;
            warning.setIcon(QMessageBox::Warning);
            warning.setText(S(StringID::RECONFIG_RAOP_SERVICE));
            warning.addButton(S(StringID::OK), QMessageBox::AcceptRole);
            warning.addButton(S(StringID::CANCEL), QMessageBox::RejectRole);
            context.Save(Grab(&warning), QStringLiteral("message-warning"));
        }
    }

    // the icons: every size of the .ico, at 1:1 and enlarged, on light and dark
    void RenderIcons(Context& context)
    {
        const QList<int> sizes = { 16, 20, 24, 32, 40, 48, 64, 128, 256 };
        const QDir icons(context.directory.filePath(QStringLiteral("icons")));
        QDir().mkpath(icons.path());

        ui::AppIcon::WriteIco(icons.filePath(QStringLiteral("SonoraPlay.ico")), sizes);
        ui::AppIcon::Render(256).save(icons.filePath(QStringLiteral("SonoraPlay.png")));
        context.written.append(icons.filePath(QStringLiteral("SonoraPlay.ico")));

        QImage sheet(940, 560, QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&sheet);
        painter.fillRect(QRect(0, 0, 940, 280), QColor(0xF3, 0xF3, 0xF3));
        painter.fillRect(QRect(0, 280, 940, 280), QColor(0x1F, 0x1F, 0x1F));

        for (int row = 0; row < 2; ++row)
        {
            int x = 16;

            for (const int size : sizes)
            {
                painter.drawImage(x, row * 280 + 16, ui::AppIcon::Render(size));
                x += size + 14;
            }
            // 16, 24, 32 enlarged (nearest neighbour)
            int zx = 16;

            for (const int size : { 16, 24, 32 })
            {
                const QImage icon = ui::AppIcon::Render(size).scaled(size * 4, size * 4, Qt::IgnoreAspectRatio, Qt::FastTransformation);
                painter.drawImage(zx, row * 280 + 140, icon);
                zx += size * 4 + 20;
            }
            // the placeholder art
            painter.drawImage(zx + 20, row * 280 + 152, ui::AppIcon::PlaceholderArt(116));
        }
        painter.end();
        context.directory.mkpath(QStringLiteral("."));
        const QString path = context.directory.filePath(QStringLiteral("icons.png"));
        sheet.save(path);
        context.written.append(path);

        // the glyphs
        constexpr int glyphCount = static_cast<int>(ui::Glyph::Eye) + 1;
        QImage glyphs(glyphCount * 40 + 20, 2 * 48 + 20, QImage::Format_ARGB32_Premultiplied);
        glyphs.fill(QColor(0xFA, 0xFA, 0xFA));
        QPainter glyphPainter(&glyphs);
        glyphPainter.setRenderHint(QPainter::Antialiasing);
        glyphPainter.fillRect(QRect(0, 58, glyphs.width(), 58), QColor(0x1C, 0x1C, 0x1E));

        for (int i = 0; i < glyphCount; ++i)
        {
            ui::Icons::Paint(glyphPainter, static_cast<ui::Glyph>(i), QRectF(10 + i * 40, 14, 28, 28), QColor(0x1C, 0x1C, 0x1E));
            ui::Icons::Paint(glyphPainter, static_cast<ui::Glyph>(i), QRectF(10 + i * 40, 72, 16, 16), QColor(0xF4, 0xF4, 0xF6));
            ui::Icons::Paint(glyphPainter, static_cast<ui::Glyph>(i), QRectF(28 + i * 40, 92, 12, 12), QColor(0xF4, 0xF4, 0xF6));
        }
        glyphPainter.end();
        const QString glyphPath = context.directory.filePath(QStringLiteral("glyphs.png"));
        glyphs.save(glyphPath);
        context.written.append(glyphPath);
    }
}

int RunUiPreview(int argc, char** argv, const QString& directory)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QString::fromUtf8(AppInfo::Name));
    QApplication::setApplicationDisplayName(QString::fromUtf8(AppInfo::Name));
    QApplication::setWindowIcon(ui::AppIcon::Icon());

    Context context;
    context.directory = QDir(directory);
    QDir().mkpath(directory);

    // an in-memory config: strings, sound settings
    context.config = MakeShared<ValueCollection>();
    VariantValue::Key("LanguageManager").Set(context.config, MakeShared<Localization::LanguageManager>());

    Dsp::Settings sound;
    sound.eqEnabled = true;
    const float gains[Dsp::EqBands] = { 5.f, 4.f, 2.5f, 1.f, 0.f, -0.5f, 0.5f, 2.f, 3.5f, 4.f };
    std::copy(std::begin(gains), std::end(gains), std::begin(sound.eqGainDb));
    sound.preampDb = -3.f;
    sound.crossfeedEnabled = true;
    sound.crossfeedLevel = 1;
    AppSettings::StoreSoundSettings(context.config, sound);

    ui::Theme& theme = ui::Theme::Instance();
    theme.SetPreviewMode(ui::Scheme::Light);
    theme.Install(&app);
    ui::InstallAccessibility();

    // which fonts are used?
    {
        QFile file(context.directory.filePath(QStringLiteral("fonts.txt")));

        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            QTextStream out(&file);

            for (const auto style : { ui::TextStyle::LargeTitle, ui::TextStyle::Title, ui::TextStyle::Body, ui::TextStyle::Footnote })
            {
                const QFont font = ui::Theme::Font(style);
                out << font.family() << " -> " << QFontInfo(font).family() << " " << QFontInfo(font).pixelSize() << "px\n";
            }
        }
    }

    for (const QString& language : { QStringLiteral("en"), QStringLiteral("ru") })
    {
        GetLanguageManager(context.config)->SetCurrentLanguage(language == QStringLiteral("en") ? "en-en" : "ru-ru");
        context.language = language;

        for (const auto scheme : { ui::Scheme::Light, ui::Scheme::Dark })
        {
            theme.SetPreviewMode(scheme);
            context.scheme = scheme == ui::Scheme::Dark ? QStringLiteral("dark") : QStringLiteral("light");
            RenderSet(context, true);
        }
    }
    context.language = QStringLiteral("en");
    context.scheme = QStringLiteral("light");
    RenderIcons(context);

    QFile list(context.directory.filePath(QStringLiteral("files.txt")));

    if (list.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        QTextStream out(&list);

        for (const QString& path : context.written)
        {
            out << path << "\n";
        }
    }
    return 0;
}

int RunIconExport(int argc, char** argv, const QString& directory)
{
    QApplication app(argc, argv);
    const QDir dir(directory);
    QDir().mkpath(directory);

    const bool ico = ui::AppIcon::WriteIco(dir.filePath(QStringLiteral("SonoraPlay.ico")), { 16, 20, 24, 32, 40, 48, 64, 128, 256 });
    const bool png = ui::AppIcon::Render(256).save(dir.filePath(QStringLiteral("SonoraPlay.png")));
    return ico && png ? 0 : 1;
}

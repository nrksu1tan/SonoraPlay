#include "SettingsDlg.h"
#include "AppInfo.h"
#include "SoundSettings.h"
#include "definitions.h"
#include "localization/StringIDs.h"
#include "ui/AppIcon.h"
#include "ui/Controls.h"
#include "ui/Graphics.h"
#include "ui/Grouped.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QAction>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

using AppSettings::LatencyPreset;

namespace
{
    constexpr int FieldWidth = 260;

    // "Check for &Updates..." -> "Check for Updates"
    QString PlainMenuText(QString text)
    {
        text.remove(QLatin1Char('&'));

        if (text.endsWith(QStringLiteral("...")))
        {
            text.chop(3);
        }
        else if (text.endsWith(QChar(0x2026)))
        {
            text.chop(1);
        }
        return text.trimmed();
    }

    // tooltips are made of lines: as a subtitle, they flow
    QString OneLine(QString text)
    {
        return text.replace(QLatin1Char('\n'), QLatin1Char(' '));
    }

    void SetTextColor(QWidget* widget, const QColor& color)
    {
        if (!ui::Theme::Instance().IsHighContrast())
        {
            QPalette p = widget->palette();
            p.setColor(QPalette::Active, QPalette::WindowText, color);
            p.setColor(QPalette::Inactive, QPalette::WindowText, color);
            widget->setPalette(p);
        }
    }

    //
    // a section in the list on the left: icon and name, the current one marked by a bar of the accent color
    //
    class NavButton
        : public QAbstractButton
    {
    public:
        NavButton(ui::Glyph glyph, const QString& text, QWidget* parent)
            : QAbstractButton(parent)
            , m_glyph{ glyph }
        {
            setText(text);
            setCheckable(true);
            setAutoExclusive(true);
            setAttribute(Qt::WA_Hover);
            setFocusPolicy(Qt::StrongFocus);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            setAccessibleName(text);
        }

        QSize sizeHint() const override
        {
            return QSize(200, 38);
        }

    protected:
        bool event(QEvent* event) override
        {
            if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave)
            {
                update();
            }
            return QAbstractButton::event(event);
        }

        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);

            const ui::Colors& c = ui::Palette();
            const bool hc = ui::Theme::Instance().IsHighContrast();
            const QRectF bounds(rect());
            const bool current = isChecked();

            if (current || underMouse() || isDown())
            {
                painter.setPen(Qt::NoPen);
                painter.setBrush(hc ? palette().color(QPalette::Highlight) : (isDown() ? c.fillPressed : (current ? c.fillHover : c.fill)));
                painter.drawRoundedRect(bounds, 6., 6.);
            }
            if (current)
            {
                painter.setPen(Qt::NoPen);
                painter.setBrush(hc ? palette().color(QPalette::HighlightedText) : c.accent);
                painter.drawRoundedRect(QRectF(0., bounds.center().y() - 8., 3., 16.), 1.5, 1.5);
            }
            const QColor ink = hc ? palette().color(current || underMouse() ? QPalette::HighlightedText : QPalette::WindowText) : c.text;
            ui::Icons::Paint(painter, m_glyph, QRectF(14., bounds.center().y() - 9., 18., 18.), ink);

            QFont font = ui::Theme::Font(ui::TextStyle::Body);

            if (current)
            {
                font.setWeight(QFont::DemiBold);
            }
            painter.setFont(font);
            painter.setPen(ink);
            const QRectF textRect(44., 0., bounds.width() - 50., bounds.height());
            painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                QFontMetrics(font).elidedText(text(), Qt::ElideRight, qRound(textRect.width())));

            if (ui::ShowsFocusRing(this))
            {
                painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : c.focusRing, 2.));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(bounds.adjusted(1., 1., -1., -1.), 6., 6.);
            }
        }

    private:
        const ui::Glyph m_glyph;
    };

    //
    // the corner of the mini player: four little screens, each with the window in another corner
    //
    class CornerPicker
        : public ui::ChoiceGroup
    {
    public:
        explicit CornerPicker(QWidget* parent = nullptr)
            : ChoiceGroup(parent)
        {
            setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        }

        QSize sizeHint() const override
        {
            return QSize(4 * ButtonWidth + 3 * Gap, ButtonHeight);
        }

        QSize minimumSizeHint() const override
        {
            return sizeHint();
        }

    protected:
        void LayoutChoices() override
        {
            for (int i = 0; i < Count(); ++i)
            {
                m_buttons[i]->setGeometry(i * (ButtonWidth + Gap), 0, ButtonWidth, ButtonHeight);
            }
        }

        void PaintChoice(QPainter& painter, const ui::ChoiceButton* button) const override
        {
            const ui::Colors& c = ui::Palette();
            const bool hc = ui::Theme::Instance().IsHighContrast();
            const bool selected = button->IsSelected();
            const QRectF bounds = QRectF(button->rect()).adjusted(0.5, 0.5, -0.5, -0.5);

            if (!isEnabled())
            {
                painter.setOpacity(0.45);
            }
            painter.setPen(QPen(hc ? palette().color(selected ? QPalette::Highlight : QPalette::WindowText) :
                (selected ? c.accent : c.border), selected ? 1.5 : 1.));
            painter.setBrush(selected || (button->underMouse() && isEnabled()) ? (hc ? QColor(Qt::transparent) : c.fill) : QColor(Qt::transparent));
            painter.drawRoundedRect(bounds, 6., 6.);

            // the screen, the window in its corner
            const QRectF screen(bounds.center().x() - 13., bounds.center().y() - 9., 26., 18.);
            const QColor line = hc ? palette().color(QPalette::WindowText) : ui::gfx::WithAlpha(c.text, 0.6);
            painter.setPen(QPen(line, 1.2));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(screen, 2.5, 2.5);

            const int corner = button->Index();
            const bool left = corner == 0 || corner == 2;
            const bool top = corner == 0 || corner == 1;
            const QRectF window(left ? screen.left() + 2.5 : screen.right() - 2.5 - 10., top ? screen.top() + 2.5 : screen.bottom() - 2.5 - 6., 10., 6.);
            painter.setPen(Qt::NoPen);
            painter.setBrush(hc ? palette().color(QPalette::WindowText) : (selected ? c.accent : c.textSecondary));
            painter.drawRoundedRect(window, 1.2, 1.2);

            if (ui::ShowsFocusRing(button))
            {
                painter.setOpacity(1.);
                painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : c.focusRing, 2.));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(bounds.adjusted(-1., -1., 1., 1.), 7., 7.);
            }
        }

    private:
        static constexpr int ButtonWidth = 46;
        static constexpr int ButtonHeight = 34;
        static constexpr int Gap = 6;
    };

    // a value on the right of a row (e.g. "AirPlay 1 and AirPlay 2")
    QLabel* ValueLabel(const QString& text)
    {
        auto* label = new QLabel(text);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        SetTextColor(label, ui::Palette().textSecondary);
        return label;
    }
}

SettingsDlg::SettingsDlg(const SettingsValues& values, std::function<QString(int)> getString, const SharedPtr<IValueCollection>& config, QWidget* parent)
    : QDialog(parent)
    , m_initial{ values }
    , m_getString{ std::move(getString) }
    , m_config{ config }
{
    const auto S = [this](int id) { return m_getString(id); };

    // a window of its own (like the Windows settings): minimize, maximize, a button in the taskbar
    setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setWindowTitle(S(StringID::BUTTON_SETTINGS) + QStringLiteral(" — ") + QString::fromUtf8(AppInfo::Name));
    ui::Theme::Instance().RegisterWindow(this);

    m_sound = new SoundSettings(config, this);

    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    //
    // the sections on the left, the search above them
    //
    auto* sidebar = new QWidget(this);
    sidebar->setFixedWidth(272);
    auto* sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(12, 12, 12, 12);
    sideLayout->setSpacing(2);

    m_search = new QLineEdit(sidebar);
    m_search->setPlaceholderText(S(StringID::SEARCH_PLACEHOLDER));
    m_search->setAccessibleName(S(StringID::SEARCH_PLACEHOLDER));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(ui::Icons::Icon(ui::Glyph::Search, []() { return ui::Palette().textSecondary; }), QLineEdit::TrailingPosition);
    m_search->installEventFilter(this);
    sideLayout->addWidget(m_search);
    sideLayout->addSpacing(12);

    const std::pair<Page, ui::Glyph> sections[] = {
        { Page::Receiver, ui::Glyph::Broadcast },
        { Page::Sound, ui::Glyph::Speaker },
        { Page::Equalizer, ui::Glyph::Equalizer },
        { Page::Control, ui::Glyph::PlayCircle },
        { Page::Window, ui::Glyph::MiniPlayer },
        { Page::System, ui::Glyph::Monitor },
        { Page::About, ui::Glyph::InfoCircle },
    };
    for (const auto& [page, glyph] : sections)
    {
        auto* button = new NavButton(glyph, PageTitle(page), sidebar);
        connect(button, &QAbstractButton::clicked, this, [this, page = page]()
            {
                if (m_search && !m_search->text().isEmpty())
                {
                    const QSignalBlocker blocker(m_search);
                    m_search->clear();
                }
                ShowPage(page);
            });
        m_navButtons.append(button);
        sideLayout->addWidget(button);
    }
    sideLayout->addStretch(1);
    outer->addWidget(sidebar);

    //
    // the pages
    //
    m_pages = new QStackedWidget(this);
    outer->addWidget(m_pages, 1);

    CreateReceiverPage();
    CreateSoundPage();
    CreateEqualizerPage();
    CreateControlPage();
    CreateWindowPage();
    CreateSystemPage();
    CreateAboutPage();
    CreateSearchPage();

    connect(m_search, &QLineEdit::textChanged, this, [this]() { UpdateSearch(); });
    connect(m_sound, &SoundSettings::Changed, this, [this]() { UpdateDynamicParts(); });

    UpdateDynamicParts();
    ShowPage(Page::Receiver);
    m_loading = false;

    // as large as the design, but not larger than the screen
    QSize size(1024, 640);

    if (screen())
    {
        const QRect available = screen()->availableGeometry();
        size = size.boundedTo(available.size() - QSize(40, 60));
    }
    resize(size);
    setMinimumSize(760, 460);
}

QString SettingsDlg::PageTitle(Page page) const
{
    switch (page)
    {
    case Page::Receiver:
        return m_getString(StringID::PAGE_RECEIVER);

    case Page::Sound:
        return m_getString(StringID::DIALOG_SOUND);

    case Page::Equalizer:
        return m_getString(StringID::LABEL_EQUALIZER);

    case Page::Control:
        return m_getString(StringID::PAGE_CONTROL);

    case Page::Window:
        return m_getString(StringID::PAGE_WINDOW);

    case Page::System:
        return m_getString(StringID::PAGE_SYSTEM);

    case Page::About:
        return m_getString(StringID::SECTION_ABOUT);

    default:
        return {};
    }
}

QScrollArea* SettingsDlg::AddPage(Page page, const QString& title, QVBoxLayout*& layout)
{
    auto* area = new QScrollArea(m_pages);
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->viewport()->setAutoFillBackground(false);

    auto* content = new QWidget;
    content->setAutoFillBackground(false);
    layout = new QVBoxLayout(content);
    layout->setContentsMargins(24, 8, 32, 32);
    layout->setSpacing(0);

    auto* heading = new QLabel(title, content);
    heading->setFont(ui::Theme::Font(ui::TextStyle::LargeTitle));
    heading->setAccessibleName(title);
    layout->addWidget(heading);

    area->setWidget(content);
    m_pages->addWidget(area);

    if (page != Page::Count)
    {
        while (m_pageAreas.size() <= static_cast<int>(page))
        {
            m_pageAreas.append(nullptr);
        }
        m_pageAreas[static_cast<int>(page)] = area;
    }
    return area;
}

ui::Card* SettingsDlg::AddGroup(QVBoxLayout* layout, const QString& header)
{
    layout->addWidget(ui::SectionHeader(header));
    auto* card = new ui::Card;
    layout->addWidget(card);
    return card;
}

ui::Row* SettingsDlg::AddRow(Page page, ui::Card* card, const QString& title, QWidget* control, const QString& subtitle, const QString& help)
{
    auto* row = new ui::Row(title, control, subtitle);
    row->SetHelp(help);
    card->AddRow(row);
    m_entries.push_back({ page, title, subtitle, help, row });
    return row;
}

void SettingsDlg::CreateReceiverPage()
{
    const auto S = [this](int id) { return m_getString(id); };
    const auto toggle = [this](bool checked)
    {
        auto* toggle = new ui::ToggleSwitch;
        toggle->setChecked(checked);
        connect(toggle, &QAbstractButton::toggled, this, [this]()
            {
                UpdateDynamicParts();
                NotifyChanged();
            });
        return toggle;
    };
    QVBoxLayout* layout = nullptr;
    AddPage(Page::Receiver, PageTitle(Page::Receiver), layout);

    // connection: name, password, AirPlay 2
    ui::Card* card = AddGroup(layout, S(StringID::GROUP_CONNECTION));

    m_name = new QLineEdit(m_initial.apName);
    m_name->setFixedWidth(FieldWidth);
    m_name->setMaxLength(63);
    AddRow(Page::Receiver, card, S(StringID::LABEL_AIRPORT_NAME), m_name, S(StringID::SUBTITLE_AIRPLAY_NAME),
        S(StringID::HELP_AIRPLAY_NAME));
    connect(m_name, &QLineEdit::editingFinished, this, [this]() { NotifyChanged(); });

    m_requirePassword = toggle(m_initial.hasPassword);
    AddRow(Page::Receiver, card, S(StringID::LABEL_REQUIRE_PASSWORD), m_requirePassword, S(StringID::SUBTITLE_REQUIRE_PASSWORD),
        S(StringID::HELP_REQUIRE_PASSWORD));
    connect(m_requirePassword, &QAbstractButton::toggled, this, [this](bool checked)
        {
            if (checked && m_password && m_password->text().isEmpty())
            {
                QTimer::singleShot(0, m_password, [this]() { m_password->setFocus(Qt::OtherFocusReason); });
            }
        });

    m_password = new QLineEdit(m_initial.password);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setFixedWidth(FieldWidth);
    {
        QAction* eye = m_password->addAction(ui::Icons::Icon(ui::Glyph::Eye, []() { return ui::Palette().textSecondary; }), QLineEdit::TrailingPosition);
        eye->setToolTip(S(StringID::SHOW_PASSWORD));
        connect(eye, &QAction::triggered, this, [this]()
            {
                m_password->setEchoMode(m_password->echoMode() == QLineEdit::Password ? QLineEdit::Normal : QLineEdit::Password);
            });
    }
    m_passwordRow = AddRow(Page::Receiver, card, S(StringID::LABEL_AIRPORT_PASSWORD), m_password, S(StringID::SUBTITLE_PASSWORD),
        S(StringID::HELP_PASSWORD));
    connect(m_password, &QLineEdit::textChanged, this, [this]() { UpdateDynamicParts(); });
    connect(m_password, &QLineEdit::editingFinished, this, [this]() { NotifyChanged(); });

    // the iPhone sends all its sound to an AirPlay 1 receiver, to an AirPlay 2 one only the app it was chosen in
    m_airPlay2 = new ui::SegmentedControl;
    m_airPlay2->AddItem(S(StringID::AIRPLAY_MODE_ALL), false);
    m_airPlay2->AddItem(QStringLiteral("AirPlay 2"), true);
    m_airPlay2->SetCurrentIndex(m_initial.airPlay2 && m_initial.airPlay2Supported ? 1 : 0);
    m_airPlay2->SetGroupName(S(StringID::LABEL_AIRPLAY_MODE));
    // AirPlay 2 requires FFmpeg for audio decoding
    m_airPlay2->setEnabled(m_initial.airPlay2Supported);
    m_airPlay2Row = AddRow(Page::Receiver, card, S(StringID::LABEL_AIRPLAY_MODE), m_airPlay2, S(StringID::SUBTITLE_AIRPLAY2),
        S(StringID::HELP_AIRPLAY2));
    connect(m_airPlay2, &ui::ChoiceGroup::Activated, this, [this]()
        {
            UpdateDynamicParts();
            NotifyChanged();
        });

    // network
    card = AddGroup(layout, S(StringID::GROUP_NETWORK));

    m_dnsSd = new ui::ComboBox;
    m_dnsSd->addItem(S(StringID::LABEL_SYSTEM), QStringLiteral("system"));
    m_dnsSd->addItem(S(StringID::LABEL_BONJOUR_IF_AVAILABLE), QStringLiteral("bonjour"));
    m_dnsSd->setCurrentIndex(m_initial.forceNativeDnsSD ? 0 : 1);
    m_dnsSd->setFixedWidth(FieldWidth);
    AddRow(Page::Receiver, card, S(StringID::LABEL_DNS_SD), m_dnsSd, S(StringID::SUBTITLE_DNS_SD),
        S(StringID::HELP_DNS_SD));
    connect(m_dnsSd, qOverload<int>(&QComboBox::activated), this, [this]() { NotifyChanged(); });

    layout->addStretch(1);
}

void SettingsDlg::CreateSoundPage()
{
    const auto S = [this](int id) { return m_getString(id); };
    QVBoxLayout* layout = nullptr;
    AddPage(Page::Sound, PageTitle(Page::Sound), layout);

    // output
    ui::Card* card = AddGroup(layout, S(StringID::GROUP_OUTPUT));

    m_device = new ui::ComboBox;

    for (const auto& [id, name] : m_initial.devices)
    {
        m_device->addItem(name, id);
    }
    m_device->setCurrentIndex((std::max)(0, m_device->findData(m_initial.audioDevice)));
    m_device->setFixedWidth(300);
    AddRow(Page::Sound, card, S(StringID::LABEL_SOUND_DEVICE), m_device, S(StringID::SUBTITLE_SOUND_DEVICE),
        S(StringID::HELP_SOUND_DEVICE));
    connect(m_device, qOverload<int>(&QComboBox::activated), this, [this]() { NotifyChanged(); });

    m_exclusive = new ui::ToggleSwitch;
    m_exclusive->setChecked(m_initial.exclusive);
    m_exclusiveRow = AddRow(Page::Sound, card, S(StringID::LABEL_EXCLUSIVE_MODE), m_exclusive, S(StringID::SUBTITLE_EXCLUSIVE),
        S(StringID::HELP_EXCLUSIVE));
    connect(m_exclusive, &QAbstractButton::toggled, this, [this](bool on)
        {
            if (!on)
            {
                // (turned on again, every device is tried again)
                m_initial.exclusiveNote.clear();
            }
            UpdateDynamicParts();
            NotifyChanged();
        });

    // latency: the presets, the start buffer by hand with "Custom"
    card = AddGroup(layout, S(StringID::LABEL_LATENCY));

    m_latency = new ui::SegmentedControl;
    m_latency->AddItem(S(StringID::LATENCY_SHORT_MINIMAL), static_cast<int>(LatencyPreset::Minimal));
    m_latency->AddItem(S(StringID::LATENCY_SHORT_BALANCED), static_cast<int>(LatencyPreset::Balanced));
    m_latency->AddItem(S(StringID::LATENCY_SHORT_STABLE), static_cast<int>(LatencyPreset::Stable));
    m_latency->AddItem(S(StringID::LATENCY_CUSTOM), static_cast<int>(LatencyPreset::Custom));
    m_latency->SetCurrentIndex((std::max)(0, m_latency->FindData(static_cast<int>(m_initial.latencyPreset))));
    m_latency->SetGroupName(S(StringID::LABEL_LATENCY));
    m_latencyRow = AddRow(Page::Sound, card, S(StringID::LABEL_LATENCY_MODE), m_latency, {}, S(StringID::HELP_LATENCY));
    connect(m_latency, &ui::ChoiceGroup::Activated, this, [this]()
        {
            UpdateDynamicParts();
            NotifyChanged();
        });

    auto* bufferBox = new QWidget;
    auto* bufferLayout = new QHBoxLayout(bufferBox);
    bufferLayout->setContentsMargins(0, 0, 0, 0);
    bufferLayout->setSpacing(14);

    m_buffer = new ui::Slider(Qt::Horizontal);
    m_buffer->setMinimum(MIN_FILL_MS);
    m_buffer->setMaximum(MAX_FILL_MS);
    m_buffer->setSingleStep(10);
    m_buffer->setPageStep(100);
    m_buffer->setValue(std::clamp(m_initial.startFillMs, MIN_FILL_MS, MAX_FILL_MS));
    m_buffer->setAccessibleName(S(StringID::LABEL_DATA_BUFFER));
    m_buffer->setFixedWidth(200);
    bufferLayout->addWidget(m_buffer);

    m_bufferValue = new QLabel;
    QFont valueFont = m_bufferValue->font();
    valueFont.setFeature(QFont::Tag("tnum"), 1);
    m_bufferValue->setFont(valueFont);
    m_bufferValue->setFixedWidth(QFontMetrics(valueFont).horizontalAdvance(QStringLiteral("0000 ") + S(StringID::UNIT_MS)) + 4);
    m_bufferValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    bufferLayout->addWidget(m_bufferValue);

    m_bufferRow = AddRow(Page::Sound, card, S(StringID::LABEL_DATA_BUFFER), bufferBox, S(StringID::SUBTITLE_START_BUFFER),
        S(StringID::HELP_START_BUFFER));
    bufferBox->setAccessibleName({});
    layout->addWidget(ui::SectionFooter(OneLine(S(StringID::TOOLTIP_LATENCY))));

    auto* bufferDelay = new QTimer(this);
    bufferDelay->setSingleShot(true);
    bufferDelay->setInterval(400);
    connect(bufferDelay, &QTimer::timeout, this, [this]() { NotifyChanged(); });
    connect(m_buffer, &QSlider::valueChanged, this, [this, bufferDelay]()
        {
            UpdateDynamicParts();

            if (m_loading)
            {
                return;
            }

            if (!m_buffer->isSliderDown())
            {
                bufferDelay->start();
            }
        });
    connect(m_buffer, &QSlider::sliderReleased, this, [this, bufferDelay]()
        {
            bufferDelay->stop();
            NotifyChanged();
        });

    // processing: volume leveling, crossfeed, the way to the equalizer
    layout->addWidget(ui::SectionHeader(S(StringID::GROUP_PROCESSING)));
    ui::Card* processing = m_sound->CreateProcessingCard(nullptr);
    layout->addWidget(processing);

    for (const auto& [id, help] : { std::pair{ StringID::LABEL_NORMALIZE_VOLUME, StringID::HELP_NORMALIZE },
        std::pair{ StringID::LABEL_CROSSFEED, StringID::HELP_CROSSFEED } })
    {
        m_entries.push_back({ Page::Sound, S(id), {}, S(help), processing });
    }
    m_equalizerRow = new ui::NavigationRow(S(StringID::LABEL_EQUALIZER), m_sound->Summary());
    m_equalizerRow->SetSubtitle(S(StringID::SUBTITLE_EQUALIZER_NAV));
    processing->AddRow(m_equalizerRow);
    connect(m_equalizerRow, &QAbstractButton::clicked, this, [this]() { ShowPage(Page::Equalizer); });

    layout->addStretch(1);
}

void SettingsDlg::CreateEqualizerPage()
{
    const auto S = [this](int id) { return m_getString(id); };
    QVBoxLayout* layout = nullptr;
    AddPage(Page::Equalizer, PageTitle(Page::Equalizer), layout);

    auto* hint = new QLabel(S(StringID::EQ_HINT));
    hint->setFont(ui::Theme::Font(ui::TextStyle::Callout));
    hint->setWordWrap(true);
    SetTextColor(hint, ui::Palette().textSecondary);
    layout->addSpacing(4);
    layout->addWidget(hint);
    layout->addSpacing(18);

    QWidget* equalizer = m_sound->CreateEqualizer(nullptr);
    layout->addWidget(equalizer);

    for (const auto& [id, help] : { std::pair{ StringID::LABEL_EQUALIZER, StringID::HELP_EQUALIZER },
        std::pair{ StringID::LABEL_EQ_PRESET, StringID::HELP_EQ_PRESET }, std::pair{ StringID::LABEL_PREAMP, StringID::HELP_PREAMP } })
    {
        m_entries.push_back({ Page::Equalizer, S(id), {}, S(help), equalizer });
    }
    layout->addStretch(1);
}

void SettingsDlg::CreateControlPage()
{
    const auto S = [this](int id) { return m_getString(id); };
    const auto toggle = [this](bool checked)
    {
        auto* toggle = new ui::ToggleSwitch;
        toggle->setChecked(checked);
        connect(toggle, &QAbstractButton::toggled, this, [this]()
            {
                UpdateDynamicParts();
                NotifyChanged();
            });
        return toggle;
    };
    QVBoxLayout* layout = nullptr;
    AddPage(Page::Control, PageTitle(Page::Control), layout);

    ui::Card* card = AddGroup(layout, S(StringID::GROUP_PLAYBACK));

    m_mediaControl = toggle(!m_initial.noMediaControl);
    AddRow(Page::Control, card, S(StringID::LABEL_MEDIA_CONTROLS), m_mediaControl, S(StringID::SUBTITLE_MEDIA_CONTROLS),
        S(StringID::HELP_MEDIA_CONTROLS));

    m_sysMediaControl = toggle(m_initial.sysMediaControl);
    AddRow(Page::Control, card, S(StringID::LABEL_SMTC), m_sysMediaControl, S(StringID::SUBTITLE_SMTC),
        S(StringID::HELP_SMTC));

    card = AddGroup(layout, S(StringID::GROUP_TRAY));

    m_trayIcon = toggle(m_initial.trayAvailable && m_initial.trayIcon);
    m_trayIcon->setEnabled(m_initial.trayAvailable);
    AddRow(Page::Control, card, S(StringID::LABEL_TRAY_ICON), m_trayIcon, S(StringID::SUBTITLE_TRAY_ICON),
        S(StringID::HELP_TRAY_ICON));

    m_trayTrackInfo = toggle(m_initial.trayTrackInfo);
    AddRow(Page::Control, card, PlainMenuText(S(StringID::MENU_SHOW_TRACK_INFO_IN_TRAY)), m_trayTrackInfo, S(StringID::SUBTITLE_TRAY_TRACK_INFO),
        S(StringID::HELP_TRAY_TRACK_INFO));

    layout->addStretch(1);
}

void SettingsDlg::CreateWindowPage()
{
    const auto S = [this](int id) { return m_getString(id); };
    const auto toggle = [this](bool checked)
    {
        auto* toggle = new ui::ToggleSwitch;
        toggle->setChecked(checked);
        connect(toggle, &QAbstractButton::toggled, this, [this]()
            {
                UpdateDynamicParts();
                NotifyChanged();
            });
        return toggle;
    };
    QVBoxLayout* layout = nullptr;
    AddPage(Page::Window, PageTitle(Page::Window), layout);

    // the main window
    ui::Card* card = AddGroup(layout, S(StringID::GROUP_MAIN_WINDOW));

    m_theme = new ui::SegmentedControl;
    m_theme->AddItem(S(StringID::THEME_SYSTEM), static_cast<int>(ui::SchemePreference::System));
    m_theme->AddItem(S(StringID::THEME_LIGHT), static_cast<int>(ui::SchemePreference::Light));
    m_theme->AddItem(S(StringID::THEME_DARK), static_cast<int>(ui::SchemePreference::Dark));
    m_theme->SetCurrentIndex((std::max)(0, m_theme->FindData(m_initial.theme)));
    m_theme->SetGroupName(S(StringID::LABEL_THEME));
    AddRow(Page::Window, card, S(StringID::LABEL_THEME), m_theme, S(StringID::SUBTITLE_THEME),
        S(StringID::HELP_THEME));
    connect(m_theme, &ui::ChoiceGroup::Activated, this, [this]() { NotifyChanged(); });

    m_keepSticky = toggle(m_initial.keepSticky);
    AddRow(Page::Window, card, S(StringID::LABEL_KEEP_STICKY), m_keepSticky, S(StringID::SUBTITLE_KEEP_STICKY),
        S(StringID::HELP_KEEP_STICKY));

    m_spinRecord = toggle(m_initial.spinRecord);
    AddRow(Page::Window, card, S(StringID::LABEL_SPIN_RECORD), m_spinRecord, S(StringID::SUBTITLE_SPIN_RECORD),
        S(StringID::HELP_SPIN_RECORD));

    m_trackInfo = toggle(m_initial.showTrackInfo);
    AddRow(Page::Window, card, S(StringID::LABEL_SHOW_TRACK_INFO), m_trackInfo, S(StringID::SUBTITLE_SHOW_TRACK_INFO),
        S(StringID::HELP_TRACK_INFO));

    m_connectionInfo = toggle(m_initial.showConnectionInfo);
    AddRow(Page::Window, card, S(StringID::LABEL_CONNECTION_DETAILS), m_connectionInfo, S(StringID::SUBTITLE_CONNECTION_DETAILS),
        S(StringID::HELP_CONNECTION_DETAILS));

    // the mini player
    card = AddGroup(layout, S(StringID::LABEL_MINI_PLAYER));

    m_miniPlayer = toggle(m_initial.miniPlayer);
    AddRow(Page::Window, card, S(StringID::LABEL_MINI_PLAYER), m_miniPlayer, S(StringID::SUBTITLE_MINI_PLAYER),
        S(StringID::HELP_MINI_PLAYER));

    auto* corner = new CornerPicker;
    corner->AddItem(S(StringID::CORNER_TOP_LEFT), 0);
    corner->AddItem(S(StringID::CORNER_TOP_RIGHT), 1);
    corner->AddItem(S(StringID::CORNER_BOTTOM_LEFT), 2);
    corner->AddItem(S(StringID::CORNER_BOTTOM_RIGHT), 3);
    corner->SetCurrentIndex(std::clamp(m_initial.miniPlayerCorner, 0, 3));
    corner->SetGroupName(S(StringID::LABEL_MINI_CORNER));
    m_miniCorner = corner;
    m_miniCornerRow = AddRow(Page::Window, card, S(StringID::LABEL_MINI_CORNER), corner, S(StringID::SUBTITLE_MINI_CORNER),
        S(StringID::HELP_MINI_CORNER));
    connect(corner, &ui::ChoiceGroup::Activated, this, [this]() { NotifyChanged(); });

    m_miniMode = new ui::ComboBox;
    m_miniMode->addItem(S(StringID::MINI_WHEN_MINIMIZED), static_cast<int>(MiniPlayerMode::WhenMinimized));
    m_miniMode->addItem(S(StringID::MINI_WHEN_ALWAYS), static_cast<int>(MiniPlayerMode::Always));
    m_miniMode->addItem(S(StringID::MINI_WHEN_MANUALLY), static_cast<int>(MiniPlayerMode::Manually));
    m_miniMode->setCurrentIndex((std::max)(0, m_miniMode->findData(m_initial.miniPlayerMode)));
    m_miniMode->setFixedWidth(300);
    m_miniModeRow = AddRow(Page::Window, card, S(StringID::LABEL_MINI_WHEN), m_miniMode, S(StringID::SUBTITLE_MINI_WHEN),
        S(StringID::HELP_MINI_WHEN));
    connect(m_miniMode, qOverload<int>(&QComboBox::activated), this, [this]() { NotifyChanged(); });

    layout->addStretch(1);
}

void SettingsDlg::CreateSystemPage()
{
    const auto S = [this](int id) { return m_getString(id); };
    const auto toggle = [this](bool checked)
    {
        auto* toggle = new ui::ToggleSwitch;
        toggle->setChecked(checked);
        connect(toggle, &QAbstractButton::toggled, this, [this]()
            {
                UpdateDynamicParts();
                NotifyChanged();
            });
        return toggle;
    };
    QVBoxLayout* layout = nullptr;
    AddPage(Page::System, PageTitle(Page::System), layout);

    ui::Card* card = AddGroup(layout, S(StringID::GROUP_STARTUP));

    m_autostart = toggle(m_initial.autostart);
    AddRow(Page::System, card, S(StringID::OPTION_AUTOSTART), m_autostart, S(StringID::SUBTITLE_AUTOSTART),
        S(StringID::HELP_AUTOSTART));

    m_startMinimized = toggle(m_initial.startMinimized);
    AddRow(Page::System, card, S(StringID::OPTION_MINIMIZED), m_startMinimized, S(StringID::SUBTITLE_START_MINIMIZED),
        S(StringID::HELP_START_MINIMIZED));

    card = AddGroup(layout, S(StringID::GROUP_UPDATES_LANGUAGE));

    m_checkForUpdates = toggle(m_initial.checkForUpdates);
    AddRow(Page::System, card, S(StringID::LABEL_CHECK_UPDATES), m_checkForUpdates, S(StringID::SUBTITLE_CHECK_UPDATES),
        S(StringID::HELP_CHECK_UPDATES));

    m_language = new ui::ComboBox;

    for (const auto& [name, code] : m_initial.languages)
    {
        m_language->addItem(name, code);
    }
    m_language->setCurrentIndex(m_initial.languageIndex);
    m_language->setFixedWidth(FieldWidth);
    AddRow(Page::System, card, S(StringID::LABEL_LANGUAGE), m_language, S(StringID::SUBTITLE_LANGUAGE),
        S(StringID::HELP_LANGUAGE));
    connect(m_language, qOverload<int>(&QComboBox::activated), this, [this]() { NotifyChanged(); });

    card = AddGroup(layout, S(StringID::GROUP_DIAGNOSTICS));

    m_logToFile = toggle(m_initial.logToFile);
    AddRow(Page::System, card, S(StringID::LABEL_LOG_TO_FILE), m_logToFile, S(StringID::SUBTITLE_LOG_TO_FILE),
        S(StringID::HELP_LOG_TO_FILE));

    auto* openFolder = new QPushButton(S(StringID::BUTTON_OPEN_FOLDER));
    openFolder->setAutoDefault(false);
    AddRow(Page::System, card, S(StringID::LABEL_LOG_FOLDER), openFolder, S(StringID::SUBTITLE_LOG_FOLDER),
        S(StringID::HELP_LOG_FOLDER));
    connect(openFolder, &QPushButton::clicked, this, &SettingsDlg::OpenLogFolderRequested);

    layout->addStretch(1);
}

void SettingsDlg::CreateAboutPage()
{
    const auto S = [this](int id) { return m_getString(id); };
    const ui::Colors& c = ui::Palette();
    QVBoxLayout* layout = nullptr;
    QScrollArea* area = AddPage(Page::About, PageTitle(Page::About), layout);
    QWidget* content = area->widget();
    layout->addSpacing(14);

    const QString version = QString::fromUtf8(AppInfo::Version);
    const QString repositoryUrl = QString::fromUtf8(AppInfo::RepositoryUrl);
    const auto openUrl = [](const QString& url) { QDesktopServices::openUrl(QUrl(url)); };

    // the app: the record, the name, the version, the author, "Check for updates"
    {
        auto* card = new ui::Card(content);
        auto* row = new QWidget;
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(22, 20, 22, 20);
        rowLayout->setSpacing(20);

        constexpr int recordSize = 88;
        auto* record = new QLabel(row);
        record->setFixedSize(recordSize, recordSize);
        QPixmap recordPixmap = QPixmap::fromImage(ui::AppIcon::Render(qRound(recordSize * devicePixelRatioF())));
        recordPixmap.setDevicePixelRatio(devicePixelRatioF());
        record->setPixmap(recordPixmap);
        record->setAccessibleName(QString::fromUtf8(AppInfo::Name));
        rowLayout->addWidget(record, 0, Qt::AlignVCenter);

        auto* texts = new QVBoxLayout;
        texts->setSpacing(2);
        texts->addStretch(1);

        auto* name = new QLabel(QString::fromUtf8(AppInfo::Name), row);
        name->setFont(ui::Theme::Font(ui::TextStyle::LargeTitle));
        texts->addWidget(name);

        auto* details = new QLabel(S(StringID::ABOUT_VERSION).arg(version) + QStringLiteral(" · ") + S(StringID::ABOUT_TAGLINE), row);
        details->setWordWrap(true);
        SetTextColor(details, c.textSecondary);
        texts->addWidget(details);

        const QString authorName = QString::fromUtf8(AppInfo::Author);
        auto* by = new QLabel(S(StringID::ABOUT_BY).arg(QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:none\">%3</a>")
            .arg(QString::fromUtf8(AppInfo::AuthorUrl), c.accentText.name(), authorName.toHtmlEscaped())), row);
        by->setTextFormat(Qt::RichText);
        by->setOpenExternalLinks(true);
        by->setTextInteractionFlags(Qt::TextBrowserInteraction);
        by->setAccessibleName(S(StringID::ABOUT_BY).arg(authorName));
        SetTextColor(by, c.textSecondary);
        texts->addWidget(by);
        texts->addSpacing(12);

        auto* updates = new QPushButton(PlainMenuText(S(StringID::MENU_CHECK_UPDATES)), row);
        updates->setAutoDefault(false);
        m_updatesButton = updates;
        connect(updates, &QPushButton::clicked, this, [this]()
            {
                if (m_updateVersion.isEmpty())
                {
                    emit CheckUpdatesRequested();
                }
                else
                {
                    emit InstallUpdateRequested();
                }
            });
        texts->addWidget(updates, 0, Qt::AlignLeft);
        texts->addStretch(1);
        rowLayout->addLayout(texts, 1);

        card->AddRow(row);
        layout->addWidget(card);
    }
    layout->addSpacing(4);

    // help and feedback
    {
        auto* card = AddGroup(layout, S(StringID::GROUP_HELP));
        const auto addLink = [this, card](const QString& title, const QString& subtitle, auto action)
        {
            auto* row = new ui::NavigationRow(title);
            row->SetSubtitle(subtitle);
            card->AddRow(row);
            connect(row, &QAbstractButton::clicked, this, action);
            m_entries.push_back({ Page::About, title, subtitle, {}, row });
            return row;
        };
        addLink(S(StringID::REPORT_PROBLEM), S(StringID::REPORT_PROBLEM_SUBTITLE), [this]() { emit ReportProblemRequested(); });
        addLink(S(StringID::SUGGEST_IDEA), S(StringID::SUGGEST_IDEA_SUBTITLE), [openUrl, repositoryUrl]()
            {
                openUrl(repositoryUrl + QStringLiteral("/issues/new?template=feature_request.yml"));
            });
        addLink(S(StringID::UPDATE_RELEASE_NOTES), S(StringID::WHATS_NEW_SUBTITLE).arg(version), [openUrl, repositoryUrl, version]()
            {
                openUrl(repositoryUrl + QStringLiteral("/releases/tag/v") + version);
            });
        addLink(S(StringID::STAR_PROJECT), S(StringID::STAR_PROJECT_SUBTITLE), [openUrl, repositoryUrl]() { openUrl(repositoryUrl); });
    }

    // the project
    {
        auto* card = AddGroup(layout, QString::fromUtf8(AppInfo::Name));
        const QString repositoryText = QString(repositoryUrl).remove(QStringLiteral("https://"));
        auto* link = new QLabel(QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:none\">%3</a>")
            .arg(repositoryUrl, c.accentText.name(), repositoryText.toHtmlEscaped()));
        link->setTextFormat(Qt::RichText);
        link->setOpenExternalLinks(true);
        link->setTextInteractionFlags(Qt::TextBrowserInteraction);
        link->setAccessibleName(repositoryText);
        card->AddRow(new ui::Row(S(StringID::ABOUT_PROJECT_PAGE), link));
        card->AddRow(new ui::Row(S(StringID::ABOUT_PROTOCOLS), ValueLabel(S(StringID::ABOUT_PROTOCOLS_VALUE))));
        card->AddRow(new ui::Row(S(StringID::ABOUT_BASED_ON), ValueLabel(QStringLiteral("ShairportQt"))));
    }

    // credits (names and projects aren't translated)
    {
        auto* card = AddGroup(layout, S(StringID::ABOUT_CREDITS));
        const QList<QPair<QString, QString>> people = {
            { QStringLiteral("Frank Friemel"), QStringLiteral("ShairportQt") },
            { QStringLiteral("James Laird"), S(StringID::ABOUT_CREDIT_SHAIRPORT) },
            { QStringLiteral("Adrien Toubiana"), S(StringID::ABOUT_CREDIT_AIRPLAY2) },
            { QStringLiteral("Mike Brady"), S(StringID::ABOUT_CREDIT_SHAIRPORT_SYNC) },
            { QStringLiteral("David Hammerton"), S(StringID::ABOUT_CREDIT_ALAC) },
            { QStringLiteral("maboroshin"), S(StringID::ABOUT_CREDIT_JAPANESE) },
        };
        for (const auto& person : people)
        {
            auto* row = new ui::Row(person.first, ValueLabel(person.second));
            row->setMinimumHeight(48);
            card->AddRow(row);
        }
    }

    // libraries, license
    {
        auto* card = AddGroup(layout, S(StringID::ABOUT_LIBRARIES));
        auto* row = new ui::Row(QStringLiteral("Qt, OpenSSL, FFmpeg, spdlog, sockpp, WinToast, cpp-httplib, RapidJSON"), nullptr);
        row->Title()->setTextInteractionFlags(Qt::TextSelectableByMouse);
        row->setMinimumHeight(48);
        card->AddRow(row);
        layout->addWidget(ui::SectionFooter(S(StringID::ABOUT_LICENSE)));
    }
    layout->addStretch(1);

    m_entries.push_back({ Page::About, PlainMenuText(S(StringID::MENU_CHECK_UPDATES)), {}, {}, content });
}

void SettingsDlg::CreateSearchPage()
{
    QVBoxLayout* layout = nullptr;
    m_searchArea = AddPage(Page::Count, m_getString(StringID::SEARCH_TITLE), layout);

    m_searchTitle = ui::SectionHeader({});
    layout->addWidget(m_searchTitle);

    m_searchResults = new ui::Card;
    layout->addWidget(m_searchResults);

    m_searchEmpty = new QLabel(m_getString(StringID::SEARCH_NOTHING_FOUND));
    m_searchEmpty->setWordWrap(true);
    SetTextColor(m_searchEmpty, ui::Palette().textSecondary);
    layout->addSpacing(16);
    layout->addWidget(m_searchEmpty);
    layout->addStretch(1);
}

void SettingsDlg::UpdateSearch()
{
    const QString text = m_search ? m_search->text().trimmed() : QString{};

    if (text.isEmpty())
    {
        ShowPage(m_page);
        return;
    }
    for (auto* button : m_navButtons)
    {
        button->setAutoExclusive(false);
        button->setChecked(false);
        button->setAutoExclusive(true);
    }
    qDeleteAll(m_searchRows);
    m_searchRows.clear();

    for (const Entry& entry : m_entries)
    {
        if (!entry.row)
        {
            continue;
        }
        const bool matches = entry.title.contains(text, Qt::CaseInsensitive) || entry.subtitle.contains(text, Qt::CaseInsensitive) ||
            entry.help.contains(text, Qt::CaseInsensitive);

        // (a row which is hidden now, e.g. the password while none is required, isn't offered)
        if (!matches || (!entry.row->isVisibleTo(entry.row->window()) && entry.row->parentWidget() && entry.row->parentWidget()->isVisibleTo(entry.row->window())))
        {
            continue;
        }
        auto* result = new ui::NavigationRow(entry.title, PageTitle(entry.page));
        result->SetSubtitle(entry.subtitle);
        m_searchResults->AddRow(result);
        m_searchRows.append(result);
        connect(result, &QAbstractButton::clicked, this, [this, entry]() { Reveal(entry); });
    }
    m_searchTitle->setText(m_getString(StringID::SEARCH_FOUND).arg(m_searchRows.size()));
    m_searchTitle->setVisible(!m_searchRows.isEmpty());
    m_searchResults->setVisible(!m_searchRows.isEmpty());
    m_searchEmpty->setVisible(m_searchRows.isEmpty());
    m_pages->setCurrentWidget(m_searchArea);
}

void SettingsDlg::Reveal(const Entry& entry)
{
    {
        const QSignalBlocker blocker(m_search);
        m_search->clear();
    }
    ShowPage(entry.page);
    QPointer<QWidget> row = entry.row;
    QScrollArea* area = PageScrollArea(entry.page);

    QTimer::singleShot(0, this, [row, area]()
        {
            if (!row || !area)
            {
                return;
            }
            area->ensureWidgetVisible(row, 0, 80);

            if (auto* settingRow = qobject_cast<ui::Row*>(row.data()); settingRow && settingRow->Control())
            {
                settingRow->Control()->setFocus(Qt::OtherFocusReason);
            }
        });
}

void SettingsDlg::ShowPage(Page page)
{
    if (page == Page::Count)
    {
        return;
    }
    m_page = page;

    if (m_search && !m_search->text().trimmed().isEmpty())
    {
        const QSignalBlocker blocker(m_search);
        m_search->clear();
    }
    const int index = static_cast<int>(page);

    if (index < m_navButtons.size())
    {
        m_navButtons[index]->setChecked(true);
    }
    if (QScrollArea* area = PageScrollArea(page))
    {
        m_pages->setCurrentWidget(area);
    }
}

SettingsDlg::Page SettingsDlg::CurrentPage() const noexcept
{
    return m_page;
}

QScrollArea* SettingsDlg::PageScrollArea(Page page) const
{
    const int index = static_cast<int>(page);
    return index >= 0 && index < m_pageAreas.size() ? m_pageAreas[index] : nullptr;
}

void SettingsDlg::SetSearchText(const QString& text)
{
    m_search->setText(text);
}

void SettingsDlg::SetUpdateVersion(const QString& version)
{
    m_updateVersion = version;

    if (m_updatesButton)
    {
        m_updatesButton->setText(version.isEmpty() ? PlainMenuText(m_getString(StringID::MENU_CHECK_UPDATES)) :
            m_getString(StringID::MENU_UPDATE_TO).arg(version));
    }
}

void SettingsDlg::SetMiniPlayerCorner(int corner)
{
    if (m_miniCorner)
    {
        m_miniCorner->SetCurrentIndex(std::clamp(corner, 0, 3));
    }
}

void SettingsDlg::Reload(const SettingsValues& values)
{
    const bool loading = std::exchange(m_loading, true);
    m_initial = values;

    m_name->setText(values.apName);
    m_password->setText(values.password);
    m_password->setEchoMode(QLineEdit::Password);
    m_requirePassword->setChecked(values.hasPassword);
    m_airPlay2->SetCurrentIndex(values.airPlay2 && values.airPlay2Supported ? 1 : 0);
    m_airPlay2->setEnabled(values.airPlay2Supported);
    m_dnsSd->setCurrentIndex(values.forceNativeDnsSD ? 0 : 1);

    m_device->clear();
    SetDevices(values.devices, values.audioDevice);
    m_exclusive->setChecked(values.exclusive);
    m_latency->SetCurrentIndex((std::max)(0, m_latency->FindData(static_cast<int>(values.latencyPreset))));
    m_buffer->setValue(std::clamp(values.startFillMs, MIN_FILL_MS, MAX_FILL_MS));

    m_mediaControl->setChecked(!values.noMediaControl);
    m_sysMediaControl->setChecked(values.sysMediaControl);
    m_trayIcon->setChecked(values.trayAvailable && values.trayIcon);
    m_trayIcon->setEnabled(values.trayAvailable);
    m_trayTrackInfo->setChecked(values.trayTrackInfo);

    m_theme->SetCurrentIndex((std::max)(0, m_theme->FindData(values.theme)));
    m_keepSticky->setChecked(values.keepSticky);
    m_spinRecord->setChecked(values.spinRecord);
    m_trackInfo->setChecked(values.showTrackInfo);
    m_connectionInfo->setChecked(values.showConnectionInfo);
    m_miniPlayer->setChecked(values.miniPlayer);
    m_miniCorner->SetCurrentIndex(std::clamp(values.miniPlayerCorner, 0, 3));
    m_miniMode->setCurrentIndex((std::max)(0, m_miniMode->findData(values.miniPlayerMode)));

    m_autostart->setChecked(values.autostart);
    m_startMinimized->setChecked(values.startMinimized);
    m_checkForUpdates->setChecked(values.checkForUpdates);
    m_language->clear();

    for (const auto& [name, code] : values.languages)
    {
        m_language->addItem(name, code);
    }
    m_language->setCurrentIndex(values.languageIndex);
    m_logToFile->setChecked(values.logToFile);

    if (m_sound)
    {
        m_sound->Reload();
    }
    UpdateDynamicParts();
    m_loading = loading;
}

void SettingsDlg::SetDevices(const std::vector<std::pair<QString, QString>>& devices, const QString& current)
{
    const bool loading = std::exchange(m_loading, true);

    // (a device picked meanwhile stays picked)
    const QString selected = m_device->count() > 0 ? m_device->currentData().toString() : current;
    m_initial.devices = devices;
    m_device->clear();

    for (const auto& [id, name] : devices)
    {
        m_device->addItem(name, id);
    }
    int index = m_device->findData(selected);

    if (index < 0)
    {
        index = (std::max)(0, m_device->findData(current));
    }
    m_device->setCurrentIndex(index);
    m_loading = loading;
}

SettingsValues SettingsDlg::Values() const
{
    SettingsValues values = m_initial;

    // an empty name isn't taken; a password is required only once there is one
    const QString name = m_name->text().trimmed();
    values.apName = name.isEmpty() ? m_initial.apName : name;
    values.password = m_password->text();
    values.hasPassword = m_requirePassword->isChecked() && !values.password.isEmpty();
    // (without FFmpeg the setting stays as it is)
    values.airPlay2 = m_initial.airPlay2Supported ? m_airPlay2->CurrentData().toBool() : m_initial.airPlay2;
    values.forceNativeDnsSD = m_dnsSd->currentData().toString() == QStringLiteral("system");

    values.audioDevice = m_device->currentData().toString();
    values.latencyPreset = static_cast<LatencyPreset>(m_latency->CurrentData().toInt());
    values.startFillMs = m_buffer->value();
    values.exclusive = m_exclusive->isChecked();

    values.noMediaControl = !m_mediaControl->isChecked();
    values.sysMediaControl = m_sysMediaControl->isChecked();
    values.trayIcon = m_trayIcon->isChecked();
    values.trayTrackInfo = m_trayTrackInfo->isChecked();

    values.theme = m_theme->CurrentData().toInt();
    values.keepSticky = m_keepSticky->isChecked();
    values.spinRecord = m_spinRecord->isChecked();
    values.showTrackInfo = m_trackInfo->isChecked();
    values.showConnectionInfo = m_connectionInfo->isChecked();
    values.miniPlayer = m_miniPlayer->isChecked();
    values.miniPlayerCorner = (std::max)(0, m_miniCorner->CurrentIndex());
    values.miniPlayerMode = m_miniMode->currentData().toInt();

    values.autostart = m_autostart->isChecked();
    values.startMinimized = m_startMinimized->isChecked();
    values.languageIndex = m_language->currentIndex();
    values.checkForUpdates = m_checkForUpdates->isChecked();
    values.logToFile = m_logToFile->isChecked();
    return values;
}

void SettingsDlg::UpdateDynamicParts()
{
    const auto S = [this](int id) { return m_getString(id); };

    // password: the field only while one is required
    const bool requirePassword = m_requirePassword->isChecked();
    m_passwordRow->setVisible(requirePassword);
    m_passwordRow->SetSubtitle(requirePassword && m_password->text().isEmpty() ? S(StringID::SUBTITLE_PASSWORD_EMPTY) : S(StringID::SUBTITLE_PASSWORD));

    // a password turns AirPlay 2 off
    const bool airPlay2 = m_airPlay2->CurrentData().toBool();
    m_airPlay2Row->SetSubtitle(!m_initial.airPlay2Supported ? S(StringID::SUBTITLE_AIRPLAY2_UNAVAILABLE) :
        !airPlay2 ? S(StringID::SUBTITLE_AIRPLAY_ALL) :
        requirePassword ? S(StringID::LABEL_AIRPLAY2_PASSWORD_NOTE) : S(StringID::SUBTITLE_AIRPLAY2));

    // exclusive mode: where it doesn't work
    m_exclusiveRow->SetSubtitle(m_exclusive->isChecked() && !m_initial.exclusiveNote.isEmpty() ? m_initial.exclusiveNote :
        S(StringID::SUBTITLE_EXCLUSIVE));

    // latency: "Custom" keeps the device buffer of the settings
    const auto preset = static_cast<LatencyPreset>(m_latency->CurrentData().toInt());
    const bool custom = preset == LatencyPreset::Custom;
    const auto presetValues = AppSettings::GetPresetValues(preset);
    const int startFillMs = custom ? m_buffer->value() : presetValues.startFillMs;
    const int deviceBufferMs = custom ? m_initial.customDeviceBufferMs : presetValues.deviceBufferMs;

    m_bufferValue->setText(QString::number(m_buffer->value()) + QStringLiteral(" ") + S(StringID::UNIT_MS));
    m_bufferRow->setVisible(custom);
    m_latencyRow->SetSubtitle(S(StringID::LATENCY_DETAILS).arg(startFillMs).arg(deviceBufferMs));

    // the mini player
    const bool mini = m_miniPlayer->isChecked();
    m_miniCornerRow->setEnabled(mini);
    m_miniModeRow->setEnabled(mini);

    // the equalizer's state on the page "Sound"
    if (m_equalizerRow && m_sound)
    {
        m_equalizerRow->SetValue(m_sound->Summary());
    }
}

void SettingsDlg::NotifyChanged()
{
    if (!m_loading)
    {
        emit Changed();
    }
}

void SettingsDlg::done(int result)
{
    // (a text field which still has the focus has its last word)
    NotifyChanged();

    if (m_sound)
    {
        m_sound->Flush();
    }
    QDialog::done(result);
}

bool SettingsDlg::eventFilter(QObject* watched, QEvent* event)
{
    // Esc in the search: clears it first, closes the window only then
    if (watched == m_search && event->type() == QEvent::KeyPress)
    {
        const auto* key = static_cast<QKeyEvent*>(event);

        if (key->key() == Qt::Key_Escape && !m_search->text().isEmpty())
        {
            m_search->clear();
            return true;
        }
        if ((key->key() == Qt::Key_Down || key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && !m_searchRows.isEmpty())
        {
            m_searchRows.front()->setFocus(Qt::TabFocusReason);
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

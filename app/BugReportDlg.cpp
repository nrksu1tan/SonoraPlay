#include "BugReportDlg.h"
#include "AppInfo.h"
#include "localization/StringIDs.h"
#include "ui/Controls.h"
#include "ui/Graphics.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
    // GitHub refuses very long URLs: the text is cut, the details are short anyway, the log gets what's left
    constexpr int MaxWhatLength = 3000;
    constexpr int MaxTitleLength = 70;

    using Kind = BugReportDlg::Kind;

    void SetSecondary(QLabel* label)
    {
        if (!ui::Theme::Instance().IsHighContrast())
        {
            QPalette p = label->palette();
            p.setColor(QPalette::Active, QPalette::WindowText, ui::Palette().textSecondary);
            p.setColor(QPalette::Inactive, QPalette::WindowText, ui::Palette().textSecondary);
            label->setPalette(p);
        }
    }

    // the first line, shortened: the title of the issue
    QString TitleOf(const QString& what)
    {
        QString title = what.trimmed().section(QLatin1Char('\n'), 0, 0).simplified();

        if (title.size() > MaxTitleLength)
        {
            title = title.left(MaxTitleLength - 1).trimmed() + QChar(0x2026);
        }
        return title;
    }

    // the kinds as the dropdown "kind" of .github/ISSUE_TEMPLATE/bug_report.yml names them (English, for the issues)
    QString KindKey(Kind kind)
    {
        switch (kind)
        {
        case Kind::NotFound:    return QStringLiteral("Not in the AirPlay list");
        case Kind::NoSound:     return QStringLiteral("No sound");
        case Kind::Stutter:     return QStringLiteral("Sound stutters or drops");
        case Kind::Video:       return QStringLiteral("Video or screen mirroring");
        case Kind::Control:     return QStringLiteral("Pause and buttons");
        case Kind::Crash:       return QStringLiteral("Closes or freezes");
        default:                return QStringLiteral("Something else");
        }
    }

    int KindText(Kind kind)
    {
        switch (kind)
        {
        case Kind::NotFound:    return StringID::KIND_NOT_FOUND;
        case Kind::NoSound:     return StringID::KIND_NO_SOUND;
        case Kind::Stutter:     return StringID::KIND_STUTTER;
        case Kind::Video:       return StringID::KIND_VIDEO;
        case Kind::Control:     return StringID::KIND_CONTROL;
        case Kind::Crash:       return StringID::KIND_CRASH;
        default:                return StringID::KIND_OTHER;
        }
    }

    // the tip: a card with a hint of the accent color
    class TipCard
        : public QWidget
    {
    public:
        explicit TipCard(QWidget* parent)
            : QWidget(parent)
        {
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            const ui::Colors& c = ui::Palette();
            const bool hc = ui::Theme::Instance().IsHighContrast();
            QPainterPath shape;
            shape.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8., 8.);
            painter.fillPath(shape, hc ? palette().color(QPalette::Window) : c.surface);

            if (!hc)
            {
                painter.fillPath(shape, ui::gfx::WithAlpha(c.accent, ui::Theme::Instance().IsDark() ? 0.12 : 0.08));
            }
            painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : ui::gfx::WithAlpha(c.accent, 0.35), 1.));
            painter.drawPath(shape);
        }
    };
}

BugReportDlg::BugReportDlg(std::function<QString(int)> getString, Input input, QWidget* parent)
    : QDialog(parent)
    , m_getString{ std::move(getString) }
    , m_input{ std::move(input) }
{
    const auto S = [this](int id) { return m_getString(id); };

    setWindowTitle(S(StringID::REPORT_PROBLEM) + QStringLiteral(" — ") + QString::fromUtf8(AppInfo::Name));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    ui::Theme::Instance().RegisterWindow(this);
    setMinimumWidth(580);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(6);

    auto* title = new QLabel(S(StringID::REPORT_PROBLEM), this);
    title->setFont(ui::Theme::Font(ui::TextStyle::Title));
    layout->addWidget(title);

    auto* intro = new QLabel(S(StringID::REPORT_INTRO), this);
    intro->setWordWrap(true);
    intro->setFont(ui::Theme::Font(ui::TextStyle::Callout));
    SetSecondary(intro);
    layout->addWidget(intro);
    layout->addSpacing(12);

    // what kind of problem
    auto* kindLabel = new QLabel(S(StringID::REPORT_KIND), this);
    kindLabel->setFont(ui::Theme::Font(ui::TextStyle::Headline));
    layout->addWidget(kindLabel);
    m_kind = new ui::ChipGroup(this);
    m_kind->SetGroupName(S(StringID::REPORT_KIND));

    for (int i = 0; i < static_cast<int>(Kind::Count); ++i)
    {
        m_kind->AddItem(S(KindText(static_cast<Kind>(i))), i);
    }
    m_kind->SetCurrentIndex(static_cast<int>(m_input.crash.isEmpty() ? Kind::Other : Kind::Crash));
    layout->addWidget(m_kind);
    layout->addSpacing(4);

    // its answer, if there is one
    m_tip = new TipCard(this);
    {
        auto* tipLayout = new QHBoxLayout(m_tip);
        tipLayout->setContentsMargins(14, 10, 10, 10);
        tipLayout->setSpacing(12);
        m_tipText = new QLabel(m_tip);
        m_tipText->setWordWrap(true);
        m_tipText->setTextFormat(Qt::PlainText);
        m_tipText->setFont(ui::Theme::Font(ui::TextStyle::Callout));
        tipLayout->addWidget(m_tipText, 1);
        m_tipButton = new QPushButton(m_tip);
        m_tipButton->setAutoDefault(false);
        tipLayout->addWidget(m_tipButton, 0, Qt::AlignVCenter);
    }
    layout->addWidget(m_tip);
    layout->addSpacing(8);

    connect(m_kind, &ui::ChoiceGroup::CurrentIndexChanged, this, [this]() { UpdateTip(); });
    connect(m_tipButton, &QPushButton::clicked, this, [this]()
        {
            switch (CurrentKind())
            {
            case Kind::NotFound:
                emit FixNetworkRequested();
                break;
            case Kind::Crash:
                emit OpenCrashFolderRequested();
                break;
            case Kind::Video:
                emit OpenReceiverSettingsRequested();
                break;
            default:
                emit OpenSoundSettingsRequested();
                break;
            }
        });

    // what happened
    auto* whatLabel = new QLabel(S(StringID::REPORT_WHAT), this);
    whatLabel->setFont(ui::Theme::Font(ui::TextStyle::Headline));
    layout->addWidget(whatLabel);
    m_what = new QPlainTextEdit(this);
    m_what->setPlaceholderText(S(StringID::REPORT_WHAT_PLACEHOLDER));
    m_what->setAccessibleName(S(StringID::REPORT_WHAT));
    m_what->setTabChangesFocus(true);
    m_what->setMinimumHeight(90);

    if (!m_input.crash.isEmpty())
    {
        m_what->setPlainText(S(StringID::REPORT_CRASH_WHAT) + QStringLiteral("\n\n") + m_input.crash);
    }
    whatLabel->setBuddy(m_what);
    layout->addWidget(m_what);
    layout->addSpacing(10);

    // from where (what the last sender is, if known)
    auto* deviceLabel = new QLabel(S(StringID::REPORT_DEVICE), this);
    deviceLabel->setFont(ui::Theme::Font(ui::TextStyle::Headline));
    layout->addWidget(deviceLabel);
    m_device = new QLineEdit(this);
    m_device->setPlaceholderText(S(StringID::REPORT_DEVICE_PLACEHOLDER));
    m_device->setAccessibleName(S(StringID::REPORT_DEVICE));
    m_device->setMaxLength(200);
    m_device->setText(m_input.device);
    deviceLabel->setBuddy(m_device);
    layout->addWidget(m_device);
    layout->addSpacing(14);

    // the details of the app and of Windows, and the log
    {
        auto* row = new QHBoxLayout;
        auto* texts = new QVBoxLayout;
        texts->setSpacing(1);
        auto* label = new QLabel(S(StringID::REPORT_SYSTEM), this);
        label->setFont(ui::Theme::Font(ui::TextStyle::Headline));
        texts->addWidget(label);
        auto* hint = new QLabel(S(StringID::REPORT_SYSTEM_HINT), this);
        hint->setFont(ui::Theme::Font(ui::TextStyle::Footnote));
        hint->setWordWrap(true);
        SetSecondary(hint);
        texts->addWidget(hint);
        row->addLayout(texts, 1);

        m_addDetails = new ui::ToggleSwitch(this);
        m_addDetails->setChecked(true);
        m_addDetails->setAccessibleName(S(StringID::REPORT_SYSTEM));
        row->addWidget(m_addDetails, 0, Qt::AlignVCenter);
        layout->addLayout(row);
    }
    // (what is sent, as plain lines)
    m_detailsView = new QLabel(m_input.systemDetails, this);
    m_detailsView->setFont(ui::Theme::Font(ui::TextStyle::Footnote));
    m_detailsView->setWordWrap(true);
    m_detailsView->setTextFormat(Qt::PlainText);
    m_detailsView->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_detailsView->setContentsMargins(0, 4, 0, 0);
    m_detailsView->setAccessibleName(S(StringID::REPORT_SYSTEM));
    SetSecondary(m_detailsView);
    layout->addWidget(m_detailsView);

    // "and the last lines of the log", which can be looked at
    m_logLink = new QLabel(this);
    m_logLink->setFont(ui::Theme::Font(ui::TextStyle::Footnote));
    m_logLink->setTextFormat(Qt::RichText);
    m_logLink->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    SetSecondary(m_logLink);
    layout->addWidget(m_logLink);

    m_logView = new QPlainTextEdit(this);
    m_logView->setReadOnly(true);
    m_logView->setPlainText(m_input.log.join(QLatin1Char('\n')));
    m_logView->setFont(ui::Theme::Font(ui::TextStyle::Footnote));
    m_logView->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_logView->setFixedHeight(130);
    m_logView->setAccessibleName(S(StringID::REPORT_LOG_LINES).arg(m_input.log.size()));
    m_logView->setVisible(false);
    layout->addWidget(m_logView);

    const auto updateLogLink = [this]()
    {
        const QString link = m_logView->isVisible() ? m_getString(StringID::REPORT_HIDE) : m_getString(StringID::REPORT_SHOW);
        m_logLink->setText(m_getString(StringID::REPORT_LOG_LINES).arg(m_input.log.size()) +
            QStringLiteral(" <a href=\"#\" style=\"color:%1; text-decoration:none\">%2</a>").arg(ui::Palette().accentText.name(), link.toHtmlEscaped()));
    };
    updateLogLink();
    m_logLink->setVisible(!m_input.log.isEmpty());
    connect(m_logLink, &QLabel::linkActivated, this, [this, updateLogLink]()
        {
            m_logView->setVisible(!m_logView->isVisible());
            updateLogLink();
            adjustSize();
        });
    connect(m_addDetails, &QAbstractButton::toggled, this, [this](bool on)
        {
            m_detailsView->setVisible(on);
            m_logLink->setVisible(on && !m_input.log.isEmpty());
            m_logView->setVisible(on && m_logView->isVisible());
        });
    layout->addSpacing(8);

    // the detailed log, the crash report: files to attach
    const auto addFileHint = [this, layout](const QString& text, auto signal)
    {
        auto* row = new QHBoxLayout;
        auto* hint = new QLabel(text, this);
        hint->setWordWrap(true);
        hint->setFont(ui::Theme::Font(ui::TextStyle::Footnote));
        SetSecondary(hint);
        row->addWidget(hint, 1);
        auto* folder = new QPushButton(m_getString(StringID::BUTTON_OPEN_FOLDER), this);
        folder->setAutoDefault(false);
        connect(folder, &QPushButton::clicked, this, signal);
        row->addWidget(folder, 0, Qt::AlignVCenter);
        layout->addLayout(row);
    };
    if (!m_input.crash.isEmpty())
    {
        addFileHint(S(StringID::REPORT_CRASH_HINT), &BugReportDlg::OpenCrashFolderRequested);
    }
    if (m_input.debugLog)
    {
        addFileHint(S(StringID::REPORT_LOG_ON), &BugReportDlg::OpenLogFolderRequested);
    }
    layout->addSpacing(16);

    // Copy, Cancel, Open on GitHub
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    m_copy = new QPushButton(S(StringID::BUTTON_COPY), this);
    m_copy->setAutoDefault(false);
    buttons->addWidget(m_copy);
    buttons->addStretch(1);
    auto* cancel = new QPushButton(S(StringID::CANCEL), this);
    cancel->setAutoDefault(false);
    buttons->addWidget(cancel);
    m_open = new QPushButton(S(StringID::BUTTON_OPEN_GITHUB), this);
    m_open->setDefault(true);
    buttons->addWidget(m_open);
    layout->addLayout(buttons);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_what, &QPlainTextEdit::textChanged, this, [this]() { UpdateButtons(); });
    connect(m_copy, &QPushButton::clicked, this, [this]()
        {
            QApplication::clipboard()->setText(Report());
            m_copy->setText(m_getString(StringID::REPORT_COPIED));
            QTimer::singleShot(1500, m_copy, [this]() { m_copy->setText(m_getString(StringID::BUTTON_COPY)); });
        });
    connect(m_open, &QPushButton::clicked, this, [this]()
        {
            QDesktopServices::openUrl(QUrl::fromEncoded(IssueUrl(CurrentKind(), m_what->toPlainText(), m_device->text(), Details(), Log()).toLatin1()));
            accept();
        });

    UpdateTip();
    UpdateButtons();
    m_what->setFocus();
}

BugReportDlg::Kind BugReportDlg::CurrentKind() const
{
    const int index = m_kind->CurrentIndex();
    return index >= 0 && index < static_cast<int>(Kind::Count) ? static_cast<Kind>(index) : Kind::Other;
}

void BugReportDlg::SetKind(Kind kind)
{
    m_kind->SetCurrentIndex(static_cast<int>(kind));
}

void BugReportDlg::UpdateTip()
{
    const auto S = [this](int id) { return m_getString(id); };
    QString text;
    QString button;

    switch (CurrentKind())
    {
    case Kind::NotFound:
        if (!m_input.networkProblem.isEmpty())
        {
            text = m_input.networkProblem;
            button = m_input.canFixNetwork ? S(StringID::BUTTON_FIX) : QString{};
        }
        else
        {
            text = S(StringID::TIP_NOT_FOUND);
        }
        break;

    case Kind::NoSound:
        text = S(StringID::TIP_NO_SOUND);
        button = S(StringID::BUTTON_OPEN_SETTINGS);
        break;

    case Kind::Stutter:
        text = S(StringID::TIP_STUTTER);
        button = S(StringID::BUTTON_OPEN_SETTINGS);
        break;

    case Kind::Video:
        text = S(StringID::TIP_VIDEO);
        button = S(StringID::BUTTON_OPEN_SETTINGS);
        break;

    case Kind::Control:
        text = S(StringID::TIP_CONTROL);
        break;

    default:
        break;
    }
    m_tipText->setText(text);
    m_tipButton->setText(button);
    m_tipButton->setVisible(!button.isEmpty());
    m_tip->setVisible(!text.isEmpty());

    if (isVisible())
    {
        adjustSize();
    }
}

QString BugReportDlg::Details() const
{
    return m_addDetails->isChecked() ? m_input.systemDetails : QString{};
}

QStringList BugReportDlg::Log() const
{
    return m_addDetails->isChecked() ? m_input.log : QStringList{};
}

void BugReportDlg::UpdateButtons()
{
    const bool described = !m_what->toPlainText().trimmed().isEmpty();
    m_open->setEnabled(described);
    m_copy->setEnabled(described);
}

QString BugReportDlg::IssueUrl(Kind kind, const QString& what, const QString& device, const QString& details, const QStringList& log)
{
    QString text = what.trimmed();
    const bool cut = text.size() > MaxWhatLength;

    if (cut)
    {
        text = text.left(MaxWhatLength);
    }
    const QString base = QString::fromUtf8(AppInfo::RepositoryUrl) + QStringLiteral("/issues/new?");

    // everything but the log
    const auto build = [&](const QString& whatText)
    {
        // (each value fully percent-encoded: a "+" would become a space, "&" would end the value)
        QByteArray query = "template=bug_report.yml";
        const auto add = [&query](const char* key, const QString& value)
        {
            query += '&';
            query += key;
            query += '=';
            query += QUrl::toPercentEncoding(value);
        };
        // "[No sound] The first line"
        if (const QString title = TitleOf(whatText); !title.isEmpty())
        {
            add("title", QStringLiteral("[%1] %2").arg(KindKey(kind), title));
        }
        // the ids of the fields of .github/ISSUE_TEMPLATE/bug_report.yml
        add("kind", KindKey(kind));
        add("what", whatText);

        if (!device.trimmed().isEmpty())
        {
            add("device", device.trimmed());
        }
        if (!details.isEmpty())
        {
            add("system", details);
        }
        return query;
    };
    QByteArray query = build(cut ? text + QChar(0x2026) : text);

    // The limit counts the encoded URL: a Cyrillic letter takes six characters of it, so a text well below
    // MaxWhatLength may be too long. It's cut until the URL fits (a character takes nine at most).
    while (base.size() + query.size() > MaxUrlLength && text.size() > 1)
    {
        const qsizetype excess = base.size() + query.size() - MaxUrlLength;
        text.chop(std::min<qsizetype>(std::max<qsizetype>(excess / 9, 1), text.size() - 1));

        // (not half of a surrogate pair)
        if (text.size() > 1 && text.back().isHighSurrogate())
        {
            text.chop(1);
        }
        query = build(text + QChar(0x2026));
    }

    // the log: as many of its last lines as fit
    if (!log.isEmpty())
    {
        const qsizetype room = MaxUrlLength - base.size() - query.size() - static_cast<qsizetype>(strlen("&log="));
        QByteArray encoded;
        QStringList lines;

        for (qsizetype i = log.size() - 1; i >= 0; --i)
        {
            QStringList candidate = lines;
            candidate.prepend(log[i]);
            const QByteArray next = QUrl::toPercentEncoding(candidate.join(QLatin1Char('\n')));

            if (next.size() > room)
            {
                break;
            }
            lines = std::move(candidate);
            encoded = next;
        }
        if (!lines.isEmpty())
        {
            query += "&log=";
            query += encoded;
        }
    }
    return base + QString::fromLatin1(query);
}

QString BugReportDlg::Report() const
{
    QString report = QStringLiteral("### Problem\n\n") + KindKey(CurrentKind()) + QStringLiteral("\n\n### What happened?\n\n") +
        m_what->toPlainText().trimmed() + QStringLiteral("\n");

    if (!m_device->text().trimmed().isEmpty())
    {
        report += QStringLiteral("\n### Sending device and app\n\n") + m_device->text().trimmed() + QStringLiteral("\n");
    }
    if (const QString details = Details(); !details.isEmpty())
    {
        report += QStringLiteral("\n### Sonora Play and Windows\n\n```\n") + details + QStringLiteral("\n```\n");
    }
    if (const QStringList log = Log(); !log.isEmpty())
    {
        report += QStringLiteral("\n### Log\n\n```\n") + log.join(QLatin1Char('\n')) + QStringLiteral("\n```\n");
    }
    return report;
}

QPlainTextEdit* BugReportDlg::WhatField() const noexcept
{
    return m_what;
}

QLineEdit* BugReportDlg::DeviceField() const noexcept
{
    return m_device;
}

QPushButton* BugReportDlg::OpenButton() const noexcept
{
    return m_open;
}

ui::ToggleSwitch* BugReportDlg::DetailsSwitch() const noexcept
{
    return m_addDetails;
}

ui::ChipGroup* BugReportDlg::KindChoice() const noexcept
{
    return m_kind;
}

QLabel* BugReportDlg::TipLabel() const noexcept
{
    return m_tipText;
}

QPushButton* BugReportDlg::TipButton() const noexcept
{
    return m_tipButton;
}

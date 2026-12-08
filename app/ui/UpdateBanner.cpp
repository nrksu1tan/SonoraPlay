#include "ui/UpdateBanner.h"
#include "ui/AppIcon.h"
#include "ui/Graphics.h"
#include "ui/Theme.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>

namespace ui
{
    namespace
    {
        // around the content: the room for the shadow (more below: the light comes from above)
        constexpr QMargins ShadowMargins(16, 10, 16, 22);
        constexpr int Gap = 12;                 // between the banner and the edges of the work area
        constexpr int MinContentWidth = 420;
        constexpr int MaxContentWidth = 560;
        constexpr qreal Radius = 8.;

        void SetTextColor(QWidget* widget, const QColor& color)
        {
            QPalette p = widget->palette();
            p.setColor(QPalette::Active, QPalette::WindowText, color);
            p.setColor(QPalette::Inactive, QPalette::WindowText, color);
            widget->setPalette(p);
        }
    }

    UpdateBanner::UpdateBanner()
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::NoDropShadowWindowHint)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setObjectName(QStringLiteral("UpdateBanner"));

        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(ShadowMargins.left() + 16, ShadowMargins.top() + 14, ShadowMargins.right() + 10,
            ShadowMargins.bottom() + 14);
        outer->setSpacing(12);

        // icon, title and text, close
        auto* top = new QHBoxLayout;
        top->setSpacing(14);

        m_icon = new QLabel(this);
        m_icon->setFixedSize(40, 40);
        m_icon->setPixmap(AppIcon::Icon().pixmap(QSize(40, 40), devicePixelRatioF()));
        top->addWidget(m_icon, 0, Qt::AlignTop);

        auto* texts = new QVBoxLayout;
        texts->setSpacing(3);
        m_title = new QLabel(this);
        m_title->setFont(Theme::Font(TextStyle::Headline));
        m_title->setWordWrap(true);
        texts->addWidget(m_title);

        m_text = new QLabel(this);
        m_text->setFont(Theme::Font(TextStyle::Callout));
        m_text->setWordWrap(true);
        m_text->setTextFormat(Qt::PlainText);
        texts->addWidget(m_text);

        m_notes = new QLabel(this);
        m_notes->setFont(Theme::Font(TextStyle::Callout));
        m_notes->setTextFormat(Qt::RichText);
        m_notes->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
        connect(m_notes, &QLabel::linkActivated, this, [this]() { emit NotesClicked(); });
        texts->addWidget(m_notes);
        top->addLayout(texts, 1);

        m_close = new GlyphButton(Glyph::Cross, 28, 11, this);
        connect(m_close, &QAbstractButton::clicked, this, &UpdateBanner::LaterClicked);
        top->addWidget(m_close, 0, Qt::AlignTop);
        outer->addLayout(top);

        // the download
        m_progress = new LevelBar(this);
        m_progress->SetThickness(4.);
        m_progress->setFixedHeight(8);
        outer->addWidget(m_progress);

        // the buttons
        m_buttons = new QWidget(this);
        auto* buttons = new QHBoxLayout(m_buttons);
        buttons->setContentsMargins(0, 0, 6, 0);
        buttons->setSpacing(8);
        buttons->addStretch(1);

        const auto makeButton = [this, buttons](bool primary)
        {
            auto* button = new QPushButton(m_buttons);
            button->setAutoDefault(false);
            button->setDefault(primary);
            button->setFont(Theme::Font(TextStyle::Callout));
            buttons->addWidget(button);
            return button;
        };
        m_skip = makeButton(false);
        m_later = makeButton(false);
        m_update = makeButton(true);
        m_installNow = makeButton(true);
        connect(m_skip, &QPushButton::clicked, this, &UpdateBanner::SkipClicked);
        connect(m_later, &QPushButton::clicked, this, &UpdateBanner::LaterClicked);
        connect(m_update, &QPushButton::clicked, this, &UpdateBanner::UpdateClicked);
        connect(m_installNow, &QPushButton::clicked, this, &UpdateBanner::InstallNowClicked);
        outer->addWidget(m_buttons);

        connect(&Theme::Instance(), &Theme::Changed, this, [this]() { ApplyColors(); });
        ApplyColors();
        SetMode(Mode::Offer, {}, {});
    }

    void UpdateBanner::SetButtonTexts(const QString& update, const QString& later, const QString& skip, const QString& installNow,
        const QString& notes, const QString& close)
    {
        m_update->setText(update);
        m_later->setText(later);
        m_skip->setText(skip);
        m_installNow->setText(installNow);
        m_notes->setText(QStringLiteral("<a href=\"#\" style=\"color:%1; text-decoration:none\">%2</a>")
            .arg(Palette().accentText.name(), notes.toHtmlEscaped()));
        m_notes->setAccessibleName(notes);
        m_close->setAccessibleName(close);
        m_close->setToolTip(close);
        Relayout();
    }

    void UpdateBanner::SetMode(Mode mode, const QString& title, const QString& text)
    {
        m_mode = mode;
        m_title->setText(title);
        m_text->setText(text);
        m_text->setVisible(!text.isEmpty());
        setAccessibleName(title);
        setAccessibleDescription(text);

        m_progress->setVisible(mode == Mode::Downloading);
        m_update->setVisible(mode == Mode::Offer);
        m_later->setVisible(mode == Mode::Offer);
        m_skip->setVisible(mode == Mode::Offer);
        m_installNow->setVisible(mode == Mode::Waiting);
        m_buttons->setVisible(mode == Mode::Offer || mode == Mode::Waiting);
        m_notes->setVisible(mode == Mode::Offer);

        if (mode == Mode::Downloading)
        {
            m_progress->SetValue(0., false);
        }
        Relayout();
    }

    UpdateBanner::Mode UpdateBanner::GetMode() const noexcept
    {
        return m_mode;
    }

    void UpdateBanner::SetProgress(std::optional<qreal> progress)
    {
        m_progress->SetValue(progress ? std::optional<qreal>(std::clamp(*progress, 0., 1.)) : std::nullopt, true);
    }

    void UpdateBanner::Relayout()
    {
        // as wide as the buttons need (the Russian ones are long), between the limits
        ensurePolished();
        m_buttons->layout()->invalidate();
        const int buttonsWidth = m_buttons->sizeHint().width();
        const int contentWidth = std::clamp(buttonsWidth + 16 + 10, MinContentWidth, MaxContentWidth);
        const int textWidth = contentWidth - 16 - 10 - m_icon->width() - 14 - m_close->width() - 14;

        for (QLabel* label : { m_title, m_text })
        {
            label->setFixedWidth(std::max(120, textWidth));
        }
        setFixedWidth(contentWidth + ShadowMargins.left() + ShadowMargins.right());
        layout()->invalidate();
        layout()->activate();
        const int height = layout()->hasHeightForWidth() ? layout()->heightForWidth(width()) : layout()->sizeHint().height();
        setFixedHeight(std::max(height, layout()->minimumSize().height()));
        update();
    }

    void UpdateBanner::ApplyColors()
    {
        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();

        SetTextColor(m_title, hc ? palette().color(QPalette::WindowText) : c.text);
        SetTextColor(m_text, hc ? palette().color(QPalette::WindowText) : c.textSecondary);
        m_progress->SetColors(hc ? palette().color(QPalette::Disabled, QPalette::WindowText) : c.toggleOff,
            hc ? palette().color(QPalette::Highlight) : c.accent);
        m_icon->setPixmap(AppIcon::Icon().pixmap(QSize(40, 40), devicePixelRatioF()));
        update();
    }

    QPoint UpdateBanner::PositionIn(const QRect& workArea, const QSize& size, const QRect& avoid)
    {
        const QSize content = size.shrunkBy(ShadowMargins);
        const int x = workArea.right() + 1 - Gap - content.width() - ShadowMargins.left();
        int bottom = workArea.bottom() + 1 - Gap;

        // above the mini player, if it's in the same corner
        const QRect banner(QPoint(x + ShadowMargins.left(), bottom - content.height()), content);

        if (avoid.isValid() && banner.intersects(avoid))
        {
            bottom = avoid.top() - Gap;
        }
        const int y = std::max(workArea.top() + Gap, bottom - content.height()) - ShadowMargins.top();
        return QPoint(x, y);
    }

    void UpdateBanner::Place(QWidget* anchor, const QRect& avoid)
    {
        QScreen* screen = anchor && anchor->isVisible() ? anchor->screen() : nullptr;

        if (!screen)
        {
            screen = QGuiApplication::primaryScreen();
        }
        const QRect area = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
        move(PositionIn(area, size(), avoid));
    }

    QPushButton* UpdateBanner::UpdateButton() const noexcept
    {
        return m_update;
    }

    QPushButton* UpdateBanner::LaterButton() const noexcept
    {
        return m_later;
    }

    QPushButton* UpdateBanner::SkipButton() const noexcept
    {
        return m_skip;
    }

    QPushButton* UpdateBanner::InstallNowButton() const noexcept
    {
        return m_installNow;
    }

    void UpdateBanner::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();
        const QRectF content = QRectF(rect()).marginsRemoved(QMarginsF(ShadowMargins));

        if (!hc)
        {
            gfx::DrawShadow(painter, content, Radius, 16., QPointF(0., 6.), QColor(0, 0, 0, Theme::Instance().IsDark() ? 130 : 70));
        }
        painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : c.border, 1.));
        painter.setBrush(hc ? palette().color(QPalette::Window) : c.surfaceRaised);
        painter.drawRoundedRect(content.adjusted(0.5, 0.5, -0.5, -0.5), Radius, Radius);
    }
}

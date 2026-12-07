#include "ui/Grouped.h"
#include "ui/Theme.h"
#include "ui/Graphics.h"
#include "ui/Icons.h"

#include <QEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>

namespace ui
{
    namespace
    {
        constexpr qreal CardRadius = 8.;
        constexpr int RowPaddingH = 16;
        constexpr int RowMinHeight = 64;

        void PolishSecondary(QLabel* label, TextStyle style)
        {
            label->setFont(Theme::Font(style));
            label->setForegroundRole(QPalette::PlaceholderText);

            // secondary text: a little stronger than the placeholder color
            QPalette p = label->palette();
            const QColor secondary = Theme::Instance().IsHighContrast() ? p.color(QPalette::WindowText) : Palette().textSecondary;
            p.setColor(QPalette::Active, QPalette::PlaceholderText, secondary);
            p.setColor(QPalette::Inactive, QPalette::PlaceholderText, secondary);
            label->setPalette(p);
        }
    }

    namespace
    {
        // the title of a row: as wide as its text (the "?" follows right after it), wrapped only when the row is narrow
        class RowTitle
            : public QLabel
        {
        public:
            RowTitle(const QString& text, QWidget* parent)
                : QLabel(text, parent)
            {
                setWordWrap(true);
                setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
            }

            QSize sizeHint() const override
            {
                const QMargins margins = contentsMargins();
                const int width = fontMetrics().horizontalAdvance(QString(text()).remove(QLatin1Char('&'))) + margins.left() + margins.right() + 2;
                return QSize(width, heightForWidth(width));
            }
        };
    }

    QLabel* SectionHeader(const QString& text, QWidget* parent)
    {
        auto* label = new QLabel(text, parent);
        label->setFont(Theme::Font(TextStyle::Headline));
        label->setContentsMargins(0, 22, 0, 8);
        label->setAccessibleName(text);
        return label;
    }

    QLabel* SectionFooter(const QString& text, QWidget* parent)
    {
        auto* label = new QLabel(text, parent);
        PolishSecondary(label, TextStyle::Footnote);
        label->setWordWrap(true);
        label->setContentsMargins(2, 8, 2, 0);
        return label;
    }

    //
    // Card
    //
    Card::Card(QWidget* parent)
        : QWidget(parent)
    {
        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(0);
    }

    void Card::AddRow(QWidget* row)
    {
        m_layout->addWidget(row);
        m_rows.append(row);
        row->installEventFilter(this);
        update();
    }

    bool Card::eventFilter(QObject* watched, QEvent* event)
    {
        switch (event->type())
        {
        case QEvent::Show:
        case QEvent::Hide:
        case QEvent::Move:
        case QEvent::Resize:
            update();
            break;

        default:
            break;
        }
        return QWidget::eventFilter(watched, event);
    }

    void Card::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();
        const QRectF bounds(rect());

        painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : c.separator, 1.));
        painter.setBrush(hc ? palette().color(QPalette::Base) : c.surface);
        painter.drawRoundedRect(bounds.adjusted(0.5, 0.5, -0.5, -0.5), CardRadius, CardRadius);

        // separators between the visible rows
        bool first = true;

        for (const auto& row : m_rows)
        {
            if (!row || !row->isVisible())
            {
                continue;
            }
            if (!first)
            {
                const qreal y = row->geometry().top();
                painter.fillRect(QRectF(1., y - 0.5, bounds.width() - 2., 1.),
                    hc ? palette().color(QPalette::WindowText) : c.separator);
            }
            first = false;
        }
    }

    //
    // Row
    //
    Row::Row(const QString& title, QWidget* control, const QString& subtitle, bool stacked, QWidget* parent)
        : QWidget(parent)
        , m_control{ control }
    {
        m_title = new RowTitle(title, this);
        m_title->setFont(Theme::Font(TextStyle::Body));

        // the title and (SetHelp) the "?"
        m_titleLine = new QHBoxLayout;
        m_titleLine->setContentsMargins(0, 0, 0, 0);
        m_titleLine->setSpacing(6);
        m_titleLine->addWidget(m_title, 0);
        m_titleLine->addStretch(1);

        m_subtitle = new QLabel(subtitle, this);
        PolishSecondary(m_subtitle, TextStyle::Footnote);
        m_subtitle->setWordWrap(true);
        m_subtitle->setVisible(!subtitle.isEmpty());

        auto* texts = new QVBoxLayout;
        texts->setContentsMargins(0, 0, 0, 0);
        texts->setSpacing(2);
        texts->addLayout(m_titleLine);
        texts->addWidget(m_subtitle);

        if (control)
        {
            if (control->accessibleName().isEmpty())
            {
                control->setAccessibleName(title);
            }
            if (!subtitle.isEmpty() && control->accessibleDescription().isEmpty())
            {
                control->setAccessibleDescription(subtitle);
            }
            m_title->setBuddy(control);
        }

        if (stacked)
        {
            auto* layout = new QVBoxLayout(this);
            layout->setContentsMargins(RowPaddingH, 12, RowPaddingH, 14);
            layout->setSpacing(10);
            layout->addLayout(texts);

            if (control)
            {
                layout->addWidget(control);
            }
        }
        else
        {
            auto* layout = new QHBoxLayout(this);
            layout->setContentsMargins(RowPaddingH, 10, RowPaddingH, 10);
            layout->setSpacing(20);
            layout->addLayout(texts, 1);

            if (control)
            {
                layout->addWidget(control, 0, Qt::AlignVCenter | Qt::AlignRight);
            }
        }
        setMinimumHeight(RowMinHeight);
    }

    QLabel* Row::Title() const noexcept
    {
        return m_title;
    }

    QLabel* Row::Subtitle() const noexcept
    {
        return m_subtitle;
    }

    QWidget* Row::Control() const noexcept
    {
        return m_control;
    }

    void Row::SetSubtitle(const QString& subtitle)
    {
        m_subtitle->setText(subtitle);
        m_subtitle->setVisible(!subtitle.isEmpty());
    }

    void Row::SetHelp(const QString& help)
    {
        if (help.isEmpty())
        {
            if (m_help)
            {
                m_help->hide();
            }
            return;
        }
        delete m_help;
        m_help = new HelpButton(m_title->text(), help, this);
        m_titleLine->insertWidget(1, m_help, 0, Qt::AlignVCenter);
        m_help->show();

        if (m_control && m_control->accessibleDescription().isEmpty())
        {
            m_control->setAccessibleDescription(help);
        }
    }

    HelpButton* Row::Help() const noexcept
    {
        return m_help;
    }

    void Row::mouseReleaseEvent(QMouseEvent* event)
    {
        // a click anywhere on the row of a switch toggles it (a bigger target)
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        {
            if (auto* button = qobject_cast<QAbstractButton*>(m_control.data()); button && button->isCheckable() && button->isEnabled())
            {
                button->click();
            }
        }
        QWidget::mouseReleaseEvent(event);
    }

    //
    // NavigationRow
    //
    NavigationRow::NavigationRow(const QString& title, const QString& value, QWidget* parent)
        : QAbstractButton(parent)
        , m_value{ value }
    {
        setText(title);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName(QString(title).remove(QLatin1Char('&')));
    }

    void NavigationRow::SetValue(const QString& value)
    {
        m_value = value;
        update();
    }

    void NavigationRow::SetSubtitle(const QString& subtitle)
    {
        m_subtitle = subtitle;
        setAccessibleDescription(subtitle);
        updateGeometry();
        update();
    }

    QString NavigationRow::Subtitle() const
    {
        return m_subtitle;
    }

    QSize NavigationRow::sizeHint() const
    {
        const QFontMetrics metrics(Theme::Font(TextStyle::Body));
        return QSize(metrics.horizontalAdvance(text()) + metrics.horizontalAdvance(m_value) + 2 * RowPaddingH + 40,
            m_subtitle.isEmpty() ? 52 : RowMinHeight);
    }

    QSize NavigationRow::minimumSizeHint() const
    {
        return QSize(120, sizeHint().height());
    }

    bool NavigationRow::event(QEvent* event)
    {
        switch (event->type())
        {
        case QEvent::HoverEnter:
        case QEvent::HoverLeave:
        case QEvent::FocusIn:
        case QEvent::FocusOut:
            update();
            break;

        default:
            break;
        }
        return QAbstractButton::event(event);
    }

    void NavigationRow::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();
        const QRectF bounds(rect());

        // the highlight follows the card's rounded corners
        QPainterPath clip;
        clip.addRect(bounds);

        if (parentWidget())
        {
            clip = gfx::ContinuousRoundedRect(QRectF(parentWidget()->rect()), CardRadius).translated(-QPointF(pos()));
        }
        if (isEnabled() && (isDown() || underMouse()))
        {
            painter.save();
            painter.setClipPath(clip);
            painter.fillRect(bounds, hc ? palette().color(QPalette::Highlight) : (isDown() ? c.fillPressed : c.highlight));
            painter.restore();
        }
        const QColor textColor = hc ? palette().color(isDown() || underMouse() ? QPalette::HighlightedText : QPalette::WindowText) :
            (isEnabled() ? c.text : c.textTertiary);

        painter.setFont(Theme::Font(TextStyle::Body));
        painter.setPen(textColor);

        const QRectF chevron(bounds.right() - RowPaddingH - 12., bounds.center().y() - 6., 12., 12.);
        qreal right = chevron.left() - 8.;

        if (!m_value.isEmpty())
        {
            painter.setPen(hc ? textColor : c.textSecondary);
            const QFontMetrics metrics(painter.font());
            const int valueWidth = metrics.horizontalAdvance(m_value);
            painter.drawText(QRectF(right - valueWidth, bounds.top(), valueWidth, bounds.height()), Qt::AlignVCenter | Qt::AlignRight, m_value);
            right -= valueWidth + 12.;
            painter.setPen(textColor);
        }
        const QFontMetrics metrics(painter.font());
        const QString title = QString(text()).remove(QLatin1Char('&'));

        if (m_subtitle.isEmpty())
        {
            const QRectF titleRect(RowPaddingH, bounds.top(), right - RowPaddingH, bounds.height());
            painter.drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                metrics.elidedText(title, Qt::ElideRight, qRound(titleRect.width())));
        }
        else
        {
            // title and subtitle, centered as a block
            const QFont small = Theme::Font(TextStyle::Footnote);
            const QFontMetrics smallMetrics(small);
            const qreal block = 20. + 2. + 16.;
            const qreal top = bounds.center().y() - block / 2.;
            const qreal width = right - RowPaddingH;

            painter.drawText(QRectF(RowPaddingH, top, width, 20.), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                metrics.elidedText(title, Qt::ElideRight, qRound(width)));
            painter.setFont(small);
            painter.setPen(hc ? textColor : c.textSecondary);
            painter.drawText(QRectF(RowPaddingH, top + 22., width, 16.), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                smallMetrics.elidedText(m_subtitle, Qt::ElideRight, qRound(width)));
        }

        Icons::Paint(painter, Glyph::ChevronRight, chevron, hc ? textColor : c.textTertiary);

        if (ShowsFocusRing(this))
        {
            painter.setClipPath(clip);
            painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : c.focusRing, 2.));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(bounds.adjusted(2., 2., -2., -2.), 6., 6.);
        }
    }

    //
    // HelpButton and its flyout
    //
    namespace
    {
        QString g_helpNameTemplate = QStringLiteral("More about %1");

        constexpr int FlyoutShadow = 14;        // the transparent margin for the shadow
        constexpr int FlyoutWidth = 340;        // of the text
        constexpr qreal FlyoutRadius = 8.;

        class HelpFlyout
            : public QWidget
        {
        public:
            HelpFlyout(const QString& topic, const QString& text, QWidget* owner)
                : QWidget(owner, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
            {
                setAttribute(Qt::WA_DeleteOnClose);
                setAttribute(Qt::WA_TranslucentBackground, !Theme::Instance().IsHighContrast());
                setObjectName(QStringLiteral("HelpFlyout"));
                setAccessibleName(topic);

                auto* layout = new QVBoxLayout(this);
                layout->setContentsMargins(FlyoutShadow + 16, FlyoutShadow + 12, FlyoutShadow + 16, FlyoutShadow + 14);
                layout->setSpacing(6);

                const Colors& c = Palette();
                const bool hc = Theme::Instance().IsHighContrast();

                auto* title = new QLabel(topic, this);
                title->setFont(Theme::Font(TextStyle::Headline));
                title->setWordWrap(true);
                title->setFixedWidth(FlyoutWidth);
                layout->addWidget(title);

                auto* body = new QLabel(text, this);
                body->setObjectName(QStringLiteral("HelpText"));
                body->setFont(Theme::Font(TextStyle::Callout));
                body->setWordWrap(true);
                body->setTextFormat(Qt::PlainText);
                body->setTextInteractionFlags(Qt::TextSelectableByMouse);
                body->setFixedWidth(FlyoutWidth);
                layout->addWidget(body);

                if (!hc)
                {
                    for (QLabel* label : { title, body })
                    {
                        QPalette p = label->palette();
                        const QColor color = label == title ? c.text : c.textSecondary;
                        p.setColor(QPalette::Active, QPalette::WindowText, color);
                        p.setColor(QPalette::Inactive, QPalette::WindowText, color);
                        label->setPalette(p);
                    }
                }
                adjustSize();
            }

            // below the anchor (above, if there is no room), inside the screen
            void Place(const QWidget* anchor)
            {
                const QRect screen = anchor->screen() ? anchor->screen()->availableGeometry() : QRect(0, 0, 1280, 720);
                const QPoint below = anchor->mapToGlobal(QPoint(anchor->width() / 2, anchor->height() + 6));
                const QPoint above = anchor->mapToGlobal(QPoint(anchor->width() / 2, -6));

                int x = below.x() - 28 - FlyoutShadow;
                int y = below.y() - FlyoutShadow;

                if (y + height() - FlyoutShadow > screen.bottom())
                {
                    y = above.y() - height() + FlyoutShadow;
                }
                x = std::clamp(x, screen.left() - FlyoutShadow, screen.right() + 1 - width() + FlyoutShadow);
                y = std::max(y, screen.top() - FlyoutShadow);
                move(x, y);
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);

                const Colors& c = Palette();
                const bool hc = Theme::Instance().IsHighContrast();
                const QRectF surface = QRectF(rect()).adjusted(FlyoutShadow, FlyoutShadow, -FlyoutShadow, -FlyoutShadow);

                if (hc)
                {
                    painter.fillRect(rect(), palette().color(QPalette::Window));
                    painter.setPen(QPen(palette().color(QPalette::WindowText), 1.));
                    painter.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
                    return;
                }
                gfx::DrawShadow(painter, surface, FlyoutRadius, 12., QPointF(0., 4.), QColor(0, 0, 0, Theme::Instance().IsDark() ? 110 : 50));
                painter.setPen(QPen(c.border, 1.));
                painter.setBrush(c.surfaceRaised);
                painter.drawRoundedRect(surface.adjusted(0.5, 0.5, -0.5, -0.5), FlyoutRadius, FlyoutRadius);
            }

            void keyPressEvent(QKeyEvent* event) override
            {
                if (event->key() == Qt::Key_Escape)
                {
                    close();
                    return;
                }
                QWidget::keyPressEvent(event);
            }
        };
    }

    HelpButton::HelpButton(const QString& topic, const QString& text, QWidget* parent)
        : QAbstractButton(parent)
        , m_topic{ QString(topic).remove(QLatin1Char('&')) }
        , m_text{ text }
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setAccessibleName(QString(g_helpNameTemplate).replace(QStringLiteral("%1"), m_topic));
        setAccessibleDescription(text);
        connect(this, &QAbstractButton::clicked, this, [this]() { ShowFlyout(); });
    }

    void HelpButton::SetAccessibleTemplate(const QString& nameTemplate)
    {
        g_helpNameTemplate = nameTemplate;
    }

    QString HelpButton::Topic() const
    {
        return m_topic;
    }

    QString HelpButton::HelpText() const
    {
        return m_text;
    }

    QWidget* HelpButton::ShowFlyout()
    {
        if (m_flyout)
        {
            m_flyout->close();
        }
        auto* flyout = new HelpFlyout(m_topic, m_text, this);

        // (a window rendered off screen, e.g. for previews and tests: its flyout as well)
        if (window() && window()->testAttribute(Qt::WA_DontShowOnScreen))
        {
            flyout->setAttribute(Qt::WA_DontShowOnScreen);
        }
        flyout->Place(this);
        flyout->show();
        m_flyout = flyout;
        return flyout;
    }

    QSize HelpButton::sizeHint() const
    {
        return QSize(20, 20);
    }

    QSize HelpButton::minimumSizeHint() const
    {
        return sizeHint();
    }

    bool HelpButton::event(QEvent* event)
    {
        if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave)
        {
            update();
        }
        return QAbstractButton::event(event);
    }

    void HelpButton::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();
        const bool hot = underMouse() || isDown() || (m_flyout && m_flyout->isVisible());
        const QRectF circle = QRectF(rect()).adjusted(2., 2., -2., -2.);
        const QColor ink = hc ? palette().color(QPalette::WindowText) : (hot ? c.text : c.textSecondary);

        if (hot && !hc)
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(isDown() ? c.fillPressed : c.fill);
            painter.drawEllipse(circle.adjusted(-1.5, -1.5, 1.5, 1.5));
        }
        painter.setPen(QPen(ink, 1.2));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(circle);

        QFont font = Theme::Font(TextStyle::Caption);
        font.setWeight(QFont::DemiBold);
        painter.setFont(font);
        painter.setPen(ink);
        painter.drawText(circle.translated(0., 0.5), Qt::AlignCenter, QStringLiteral("?"));

        if (ShowsFocusRing(this))
        {
            painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : c.focusRing, 2.));
            painter.drawEllipse(QRectF(rect()).adjusted(1., 1., -1., -1.));
        }
    }
}

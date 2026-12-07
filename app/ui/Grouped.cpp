#include "ui/Grouped.h"
#include "ui/Theme.h"
#include "ui/Graphics.h"
#include "ui/Icons.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>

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
        m_title = new QLabel(title);
        m_title->setFont(Theme::Font(TextStyle::Body));
        m_title->setWordWrap(true);
        m_title->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

        m_subtitle = new QLabel(subtitle);
        PolishSecondary(m_subtitle, TextStyle::Footnote);
        m_subtitle->setWordWrap(true);
        m_subtitle->setVisible(!subtitle.isEmpty());

        auto* texts = new QVBoxLayout;
        texts->setContentsMargins(0, 0, 0, 0);
        texts->setSpacing(2);
        texts->addWidget(m_title);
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
}

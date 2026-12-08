#include "ui/NoticeBar.h"
#include "ui/Graphics.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

namespace ui
{
    namespace
    {
        constexpr int IconSize = 18;
        constexpr int Inset = 14;           // the icon from the left edge
        constexpr qreal Radius = 8.;

        void SetTextColor(QLabel* label, const QColor& color)
        {
            QPalette p = label->palette();
            p.setColor(QPalette::Active, QPalette::WindowText, color);
            p.setColor(QPalette::Inactive, QPalette::WindowText, color);
            label->setPalette(p);
        }
    }

    NoticeBar::NoticeBar(QWidget* parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_StyledBackground, false);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);

        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(Inset + IconSize + 12, 10, 8, 10);
        layout->setSpacing(12);

        auto* texts = new QVBoxLayout;
        texts->setSpacing(2);
        m_title = new QLabel(this);
        m_title->setFont(Theme::Font(TextStyle::Headline));
        m_title->setWordWrap(true);
        m_title->setTextFormat(Qt::PlainText);
        texts->addWidget(m_title);
        m_text = new QLabel(this);
        m_text->setFont(Theme::Font(TextStyle::Callout));
        m_text->setWordWrap(true);
        m_text->setTextFormat(Qt::PlainText);
        texts->addWidget(m_text);
        layout->addLayout(texts, 1);

        m_action = new QPushButton(this);
        m_action->setAutoDefault(false);
        connect(m_action, &QPushButton::clicked, this, &NoticeBar::ActionClicked);
        layout->addWidget(m_action, 0, Qt::AlignVCenter);

        m_close = new GlyphButton(Glyph::Cross, 28, 11, this);
        connect(m_close, &QAbstractButton::clicked, this, &NoticeBar::Closed);
        layout->addWidget(m_close, 0, Qt::AlignVCenter);

        connect(&Theme::Instance(), &Theme::Changed, this, [this]() { ApplyColors(); });
        ApplyColors();
    }

    void NoticeBar::SetNotice(Kind kind, const QString& title, const QString& text, const QString& action)
    {
        m_kind = kind;
        m_title->setText(title);
        m_title->setVisible(!title.isEmpty());
        m_text->setText(text);
        m_text->setVisible(!text.isEmpty());
        m_action->setText(action);
        m_action->setVisible(!action.isEmpty());
        setAccessibleName(title.isEmpty() ? text : title);
        setAccessibleDescription(title.isEmpty() ? QString{} : text);
        ApplyColors();
    }

    NoticeBar::Kind NoticeBar::GetKind() const noexcept
    {
        return m_kind;
    }

    void NoticeBar::SetCloseText(const QString& text)
    {
        m_close->setToolTip(text);
        m_close->setAccessibleName(text);
    }

    QLabel* NoticeBar::TitleLabel() const noexcept
    {
        return m_title;
    }

    QLabel* NoticeBar::TextLabel() const noexcept
    {
        return m_text;
    }

    QPushButton* NoticeBar::ActionButton() const noexcept
    {
        return m_action;
    }

    GlyphButton* NoticeBar::CloseButton() const noexcept
    {
        return m_close;
    }

    void NoticeBar::ApplyColors()
    {
        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();
        SetTextColor(m_title, hc ? palette().color(QPalette::WindowText) : c.text);
        SetTextColor(m_text, hc ? palette().color(QPalette::WindowText) : c.textSecondary);
        update();
    }

    void NoticeBar::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();
        const QColor tone = m_kind == Kind::Error ? c.danger : m_kind == Kind::Warning ? c.warning : c.accent;
        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

        // a card with a hint of the color (as Windows 11 does it)
        QPainterPath shape;
        shape.addRoundedRect(bounds, Radius, Radius);
        painter.fillPath(shape, hc ? palette().color(QPalette::Window) : c.surface);

        if (!hc)
        {
            painter.fillPath(shape, gfx::WithAlpha(tone, Theme::Instance().IsDark() ? 0.14 : 0.10));
        }
        painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : gfx::WithAlpha(tone, 0.45), 1.));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(shape);

        // the icon, at the height of the first line
        const qreal top = (m_title->isVisible() ? m_title : m_text)->geometry().top() +
            ((m_title->isVisible() ? m_title : m_text)->fontMetrics().height() - IconSize) / 2.;
        const QRectF icon(Inset, std::max(8., top), IconSize, IconSize);
        const Glyph glyph = m_kind == Kind::Info ? Glyph::InfoLetter : Glyph::Exclamation;

        painter.setPen(Qt::NoPen);
        painter.setBrush(hc ? palette().color(QPalette::WindowText) : tone);
        painter.drawEllipse(icon);
        Icons::Paint(painter, glyph, icon.adjusted(4., 4., -4., -4.), hc ? palette().color(QPalette::Window) : QColor(Qt::white));
    }
}

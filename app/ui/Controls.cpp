#include "ui/Controls.h"
#include "ui/Theme.h"
#include "ui/Graphics.h"

#include <QAbstractItemView>
#include <QAccessible>
#include <QAccessibleWidget>
#include <QKeyEvent>
#include <QPainter>
#include <QStyleOptionSlider>
#include <QVariantAnimation>

#include <algorithm>

namespace ui
{
    namespace
    {
        QVariantAnimation* MakeAnimation(QObject* parent, std::function<void(const QVariant&)> onValue)
        {
            auto* animation = new QVariantAnimation(parent);
            animation->setEasingCurve(QEasingCurve::OutCubic);
            QObject::connect(animation, &QVariantAnimation::valueChanged, parent, std::move(onValue));
            return animation;
        }

        // animates a number (or sets it right away without animations)
        void AnimateTo(QWidget* widget, QVariantAnimation* animation, qreal& value, qreal target, int durationMs)
        {
            animation->stop();

            if (!Theme::Instance().AnimationsEnabled() || !widget->isVisible())
            {
                value = target;
                widget->update();
                return;
            }
            animation->setDuration(durationMs);
            animation->setStartValue(value);
            animation->setEndValue(target);
            animation->start();
        }

        bool HighContrast()
        {
            return Theme::Instance().IsHighContrast();
        }

        QString StripMnemonic(QString text)
        {
            return text.replace(QStringLiteral("&&"), QStringLiteral("\x01")).remove(QLatin1Char('&')).replace(QLatin1Char('\x01'), QLatin1Char('&'));
        }

        //
        // accessibility: a switch is a check box, a choice a radio button
        //
        class SwitchAccessible
            : public QAccessibleWidget
        {
        public:
            explicit SwitchAccessible(QWidget* widget)
                : QAccessibleWidget(widget, QAccessible::CheckBox)
            {
            }

            QAbstractButton* Button() const
            {
                return static_cast<QAbstractButton*>(widget());
            }

            QString text(QAccessible::Text t) const override
            {
                if (t == QAccessible::Name)
                {
                    const QString name = widget()->accessibleName();
                    return name.isEmpty() ? StripMnemonic(Button()->text()) : name;
                }
                return QAccessibleWidget::text(t);
            }

            QAccessible::State state() const override
            {
                QAccessible::State s = QAccessibleWidget::state();
                s.checkable = true;
                s.checked = Button()->isChecked();
                return s;
            }

            QStringList actionNames() const override
            {
                return { QAccessibleActionInterface::toggleAction() };
            }

            void doAction(const QString& name) override
            {
                if (name == QAccessibleActionInterface::toggleAction() || name == QAccessibleActionInterface::pressAction())
                {
                    if (widget()->isEnabled())
                    {
                        Button()->click();
                    }
                }
            }

            QStringList keyBindingsForAction(const QString&) const override
            {
                return {};
            }
        };

        class ChoiceAccessible
            : public QAccessibleWidget
        {
        public:
            explicit ChoiceAccessible(QWidget* widget)
                : QAccessibleWidget(widget, QAccessible::RadioButton)
            {
            }

            ChoiceButton* Button() const
            {
                return static_cast<ChoiceButton*>(widget());
            }

            QString text(QAccessible::Text t) const override
            {
                if (t == QAccessible::Name)
                {
                    const QString name = widget()->accessibleName();
                    return name.isEmpty() ? StripMnemonic(Button()->text()) : name;
                }
                return QAccessibleWidget::text(t);
            }

            QAccessible::State state() const override
            {
                QAccessible::State s = QAccessibleWidget::state();
                s.checkable = true;
                s.checked = Button()->IsSelected();
                return s;
            }

            QStringList actionNames() const override
            {
                return { QAccessibleActionInterface::pressAction() };
            }

            void doAction(const QString& name) override
            {
                if (name == QAccessibleActionInterface::pressAction() && widget()->isEnabled())
                {
                    Button()->click();
                }
            }

            QStringList keyBindingsForAction(const QString&) const override
            {
                return {};
            }
        };

        QAccessibleInterface* AccessibleFactory(const QString& className, QObject* object)
        {
            if (!object || !object->isWidgetType())
            {
                return nullptr;
            }
            if (className == QLatin1String("ui::ToggleSwitch"))
            {
                return new SwitchAccessible(static_cast<QWidget*>(object));
            }
            if (className == QLatin1String("ui::ChoiceButton"))
            {
                return new ChoiceAccessible(static_cast<QWidget*>(object));
            }
            return nullptr;
        }

        void NotifyChecked(QWidget* widget, bool checked)
        {
            if (QAccessible::isActive())
            {
                QAccessible::State state;
                state.checked = true;
                QAccessibleStateChangeEvent event(widget, state);
                QAccessible::updateAccessibility(&event);
                Q_UNUSED(checked);
            }
        }
    }

    void InstallAccessibility()
    {
        static bool installed = false;

        if (!installed)
        {
            installed = true;
            QAccessible::installFactory(&AccessibleFactory);
        }
    }

    //
    // GlyphButton
    //
    GlyphButton::GlyphButton(Glyph glyph, int diameter, int glyphSize, QWidget* parent)
        : QAbstractButton(parent)
        , m_glyph{ glyph }
        , m_previousGlyph{ glyph }
        , m_diameter{ diameter }
        , m_glyphSize{ glyphSize }
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setFixedSize(diameter, diameter);

        m_pressAnimation = MakeAnimation(this, [this](const QVariant& value)
            {
                m_press = value.toReal();
                update();
            });
        m_glyphAnimation = MakeAnimation(this, [this](const QVariant& value)
            {
                m_glyphFade = value.toReal();
                update();
            });

        connect(this, &QAbstractButton::pressed, this, [this]() { Animate(m_pressAnimation, m_press, 1., 90); });
        connect(this, &QAbstractButton::released, this, [this]() { Animate(m_pressAnimation, m_press, 0., 220); });
    }

    void GlyphButton::SetGlyph(Glyph glyph, bool animate)
    {
        if (glyph == m_glyph)
        {
            return;
        }
        m_previousGlyph = m_glyph;
        m_glyph = glyph;
        m_glyphFade = 0.;

        if (animate)
        {
            Animate(m_glyphAnimation, m_glyphFade, 1., 180);
        }
        else
        {
            m_glyphAnimation->stop();
            m_glyphFade = 1.;
            update();
        }
    }

    Glyph GlyphButton::GetGlyph() const noexcept
    {
        return m_glyph;
    }

    void GlyphButton::SetColors(const QColor& glyph, const QColor& highlight, const QColor& focusRing)
    {
        m_color = glyph;
        m_highlight = highlight;
        m_focusRing = focusRing;
        update();
    }

    void GlyphButton::SetGlass(const QColor& fill, const QColor& border)
    {
        m_glassFill = fill;
        m_glassBorder = border;
        update();
    }

    QSize GlyphButton::sizeHint() const
    {
        return QSize(m_diameter, m_diameter);
    }

    QSize GlyphButton::minimumSizeHint() const
    {
        return sizeHint();
    }

    void GlyphButton::Animate(QVariantAnimation* animation, qreal& value, qreal target, int durationMs)
    {
        AnimateTo(this, animation, value, target, durationMs);
    }

    bool GlyphButton::event(QEvent* event)
    {
        switch (event->type())
        {
        case QEvent::HoverEnter:
        case QEvent::HoverLeave:
        case QEvent::FocusIn:
        case QEvent::FocusOut:
        case QEvent::EnabledChange:
            update();
            break;

        default:
            break;
        }
        return QAbstractButton::event(event);
    }

    bool GlyphButton::hitButton(const QPoint& pos) const
    {
        const QPointF d = QPointF(pos) - QRectF(rect()).center();
        return d.x() * d.x() + d.y() * d.y() <= (m_diameter / 2.) * (m_diameter / 2.);
    }

    void GlyphButton::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool hc = HighContrast();

        QColor glyph = hc ? palette().color(QPalette::ButtonText) : (m_color.isValid() ? m_color : c.text);
        QColor highlight = hc ? palette().color(QPalette::Highlight) : (m_highlight.isValid() ? m_highlight : gfx::WithAlpha(c.text, 0.08));
        const QColor ring = hc ? palette().color(QPalette::Highlight) : (m_focusRing.isValid() ? m_focusRing : c.focusRing);

        const QRectF bounds(rect());
        const QPointF center = bounds.center();
        const QRectF circle(center.x() - m_diameter / 2., center.y() - m_diameter / 2., m_diameter, m_diameter);

        const qreal scale = 1. - 0.08 * m_press;
        painter.translate(center);
        painter.scale(scale, scale);
        painter.translate(-center);

        const bool glass = m_glassFill.isValid() && !hc;

        if (glass && !isEnabled())
        {
            // a filled button fades as a whole
            painter.setOpacity(0.38);
        }
        if (glass)
        {
            painter.setPen(m_glassBorder.isValid() ? QPen(m_glassBorder, 1.) : Qt::NoPen);
            painter.setBrush(m_glassFill);
            painter.drawEllipse(circle.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        const bool hover = isEnabled() && underMouse();
        const qreal emphasis = (hover ? 1. : 0.) + 0.9 * m_press;

        if (emphasis > 0.01 && isEnabled())
        {
            if (hc)
            {
                painter.setPen(QPen(highlight, 2.));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(circle.adjusted(1, 1, -1, -1));
            }
            else
            {
                highlight.setAlphaF(static_cast<float>(qMin(1., highlight.alphaF() * emphasis)));
                painter.setPen(Qt::NoPen);
                painter.setBrush(highlight);
                painter.drawEllipse(circle);
            }
        }
        if (!isEnabled() && !glass)
        {
            glyph.setAlphaF(glyph.alphaF() * (hc ? 0.5f : 0.32f));
        }
        const QRectF glyphRect(center.x() - m_glyphSize / 2., center.y() - m_glyphSize / 2., m_glyphSize, m_glyphSize);

        if (m_glyphFade < 1.)
        {
            painter.save();
            painter.setOpacity(1. - m_glyphFade);
            const qreal s = 1. - 0.25 * m_glyphFade;
            painter.translate(center);
            painter.scale(s, s);
            painter.translate(-center);
            Icons::Paint(painter, m_previousGlyph, glyphRect, glyph);
            painter.restore();

            painter.save();
            painter.setOpacity(m_glyphFade);
            const qreal t = 0.75 + 0.25 * m_glyphFade;
            painter.translate(center);
            painter.scale(t, t);
            painter.translate(-center);
            Icons::Paint(painter, m_glyph, glyphRect, glyph);
            painter.restore();
        }
        else
        {
            Icons::Paint(painter, m_glyph, glyphRect, glyph);
        }

        if (ShowsFocusRing(this))
        {
            painter.setPen(QPen(ring, 2.));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(circle.adjusted(1., 1., -1., -1.));
        }
    }

    //
    // ToggleSwitch
    //
    namespace
    {
        // Windows 11: a 40 x 20 track, the state ("On"/"Off") left of it
        constexpr int SwitchWidth = 40;
        constexpr int SwitchHeight = 20;
        constexpr int SwitchMargin = 4;
        constexpr int SwitchTextGap = 12;

        QString& SwitchOnText()
        {
            static QString text = QStringLiteral("On");
            return text;
        }

        QString& SwitchOffText()
        {
            static QString text = QStringLiteral("Off");
            return text;
        }
    }

    void ToggleSwitch::SetStateTexts(const QString& on, const QString& off)
    {
        SwitchOnText() = on;
        SwitchOffText() = off;
    }

    ToggleSwitch::ToggleSwitch(QWidget* parent)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

        m_positionAnimation = MakeAnimation(this, [this](const QVariant& value)
            {
                m_position = value.toReal();
                update();
            });
        m_positionAnimation->setEasingCurve(QEasingCurve::InOutCubic);

        m_pressAnimation = MakeAnimation(this, [this](const QVariant& value)
            {
                m_press = value.toReal();
                update();
            });

        connect(this, &QAbstractButton::toggled, this, [this](bool checked)
            {
                AnimateTo(this, m_positionAnimation, m_position, checked ? 1. : 0., 180);
                NotifyChecked(this, checked);
            });
        connect(this, &QAbstractButton::pressed, this, [this]() { AnimateTo(this, m_pressAnimation, m_press, 1., 100); });
        connect(this, &QAbstractButton::released, this, [this]() { AnimateTo(this, m_pressAnimation, m_press, 0., 160); });
    }

    void ToggleSwitch::SetShowsState(bool showsState)
    {
        if (m_showsState != showsState)
        {
            m_showsState = showsState;
            updateGeometry();
            update();
        }
    }

    int ToggleSwitch::StateTextWidth() const
    {
        if (!m_showsState)
        {
            return 0;
        }
        const QFontMetrics metrics(Theme::Font(TextStyle::Body));
        return qMax(metrics.horizontalAdvance(SwitchOnText()), metrics.horizontalAdvance(SwitchOffText()));
    }

    QSize ToggleSwitch::sizeHint() const
    {
        const int text = StateTextWidth();
        return QSize(SwitchWidth + 2 * SwitchMargin + (text ? text + SwitchTextGap : 0), SwitchHeight + 2 * SwitchMargin);
    }

    QSize ToggleSwitch::minimumSizeHint() const
    {
        return sizeHint();
    }

    bool ToggleSwitch::hitButton(const QPoint& pos) const
    {
        return rect().contains(pos);
    }

    bool ToggleSwitch::event(QEvent* event)
    {
        switch (event->type())
        {
        case QEvent::HoverEnter:
        case QEvent::HoverLeave:
        case QEvent::FocusIn:
        case QEvent::FocusOut:
        case QEvent::EnabledChange:
            update();
            break;

        case QEvent::Show:
            // (a change while hidden isn't animated)
            m_positionAnimation->stop();
            m_position = isChecked() ? 1. : 0.;
            break;

        default:
            break;
        }
        return QAbstractButton::event(event);
    }

    void ToggleSwitch::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        if (!m_positionAnimation->state() && qAbs(m_position - (isChecked() ? 1. : 0.)) > 0.001)
        {
            // set without a "toggled" (e.g. blocked signals)
            m_position = isChecked() ? 1. : 0.;
        }
        const Colors& c = Palette();
        const QRectF bounds(rect());
        const QRectF track(bounds.right() - SwitchMargin - SwitchWidth, bounds.center().y() - SwitchHeight / 2., SwitchWidth, SwitchHeight);
        const qreal radius = track.height() / 2.;
        const bool enabled = isEnabled();
        const bool hover = enabled && underMouse();

        // the state left of the switch
        if (m_showsState)
        {
            const QRectF textRect(bounds.left(), bounds.top(), track.left() - SwitchTextGap - bounds.left(), bounds.height());
            painter.setFont(Theme::Font(TextStyle::Body));
            painter.setPen(HighContrast() ? palette().color(enabled ? QPalette::Active : QPalette::Disabled, QPalette::WindowText) :
                (enabled ? c.text : c.textTertiary));
            painter.drawText(textRect, Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine, isChecked() ? SwitchOnText() : SwitchOffText());
        }

        // the knob: 12 px, a little larger when hovered, stretched while pressed
        const qreal knobHeight = hover ? 14. : 12.;
        const qreal knobWidth = knobHeight + 5. * m_press;
        const qreal travel = track.width() - 2. * 4. - knobWidth;
        const qreal knobX = track.left() + 4. + m_position * travel;
        const QRectF knob(knobX, track.center().y() - knobHeight / 2., knobWidth, knobHeight);

        if (HighContrast())
        {
            const QPalette& p = palette();
            const QColor on = p.color(QPalette::Highlight);
            const QColor text = p.color(enabled ? QPalette::Active : QPalette::Disabled, QPalette::WindowText);

            painter.setPen(QPen(isChecked() ? on : text, 1.));
            painter.setBrush(isChecked() ? on : Qt::transparent);
            painter.drawRoundedRect(track.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            painter.setPen(Qt::NoPen);
            painter.setBrush(isChecked() ? p.color(QPalette::HighlightedText) : text);
            painter.drawRoundedRect(knob, knob.height() / 2., knob.height() / 2.);

            if (ShowsFocusRing(this))
            {
                painter.setPen(QPen(text, 2., Qt::DotLine));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(track.adjusted(-3., -3., 3., 3.), radius + 3., radius + 3.);
            }
            return;
        }

        const QColor offBorder = enabled ? c.textSecondary : c.textTertiary;
        const QColor onFill = !enabled ? c.textTertiary : (isDown() ? c.accentPressed : (hover ? c.accentHover : c.accent));
        const QColor offFill = hover ? c.fill : QColor(Qt::transparent);

        // off: an outline with a gray knob; on: the accent with a knob in its text color
        painter.setPen(m_position < 0.999 ? QPen(gfx::WithAlpha(offBorder, offBorder.alphaF() * (1. - m_position)), 1.) : Qt::NoPen);
        painter.setBrush(gfx::Mix(offFill, onFill, m_position));
        painter.drawRoundedRect(track.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5, radius - 0.5);

        painter.setPen(Qt::NoPen);
        painter.setBrush(gfx::Mix(offBorder, c.onAccent, m_position));
        painter.drawRoundedRect(knob, knob.height() / 2., knob.height() / 2.);

        if (ShowsFocusRing(this))
        {
            painter.setPen(QPen(c.focusRing, 2.));
            painter.setBrush(Qt::NoBrush);
            const QRectF ring = track.adjusted(-3., -3., 3., 3.);
            painter.drawRoundedRect(ring, ring.height() / 2., ring.height() / 2.);
        }
    }

    //
    // ChoiceButton / ChoiceGroup
    //
    ChoiceButton::ChoiceButton(ChoiceGroup* group, int index, const QString& text)
        : QAbstractButton(group)
        , m_group{ group }
        , m_index{ index }
    {
        setText(text);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::ClickFocus);
        connect(this, &QAbstractButton::clicked, this, [this]() { m_group->Activate(m_index, false); });
    }

    int ChoiceButton::Index() const noexcept
    {
        return m_index;
    }

    bool ChoiceButton::IsSelected() const
    {
        return m_group->CurrentIndex() == m_index;
    }

    ChoiceGroup* ChoiceButton::Group() const noexcept
    {
        return m_group;
    }

    void ChoiceButton::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        m_group->PaintChoice(painter, this);
    }

    void ChoiceButton::keyPressEvent(QKeyEvent* event)
    {
        const int count = m_group->Count();
        const int current = m_group->CurrentIndex() < 0 ? m_index : m_group->CurrentIndex();
        int target = -1;

        switch (event->key())
        {
        case Qt::Key_Left:
        case Qt::Key_Up:
            target = qMax(0, current - 1);
            break;

        case Qt::Key_Right:
        case Qt::Key_Down:
            target = qMin(count - 1, current + 1);
            break;

        case Qt::Key_Home:
            target = 0;
            break;

        case Qt::Key_End:
            target = count - 1;
            break;

        default:
            QAbstractButton::keyPressEvent(event);
            return;
        }
        if (target != m_group->CurrentIndex())
        {
            m_group->Activate(target, true);
        }
        event->accept();
    }

    bool ChoiceButton::event(QEvent* event)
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

    ChoiceGroup::ChoiceGroup(QWidget* parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_Hover);
    }

    int ChoiceGroup::AddItem(const QString& text, const QVariant& data)
    {
        const int index = static_cast<int>(m_buttons.size());
        auto* button = new ChoiceButton(this, index, text);
        button->setAccessibleDescription(accessibleName());
        m_buttons.append(button);
        m_data.append(data);

        UpdateFocusPolicies();
        LayoutChoices();
        updateGeometry();
        return index;
    }

    int ChoiceGroup::Count() const noexcept
    {
        return static_cast<int>(m_buttons.size());
    }

    int ChoiceGroup::CurrentIndex() const noexcept
    {
        return m_current;
    }

    QVariant ChoiceGroup::CurrentData() const
    {
        return ItemData(m_current);
    }

    QVariant ChoiceGroup::ItemData(int index) const
    {
        return index >= 0 && index < m_data.size() ? m_data[index] : QVariant{};
    }

    QString ChoiceGroup::ItemText(int index) const
    {
        return index >= 0 && index < m_buttons.size() ? m_buttons[index]->text() : QString{};
    }

    int ChoiceGroup::FindData(const QVariant& data) const
    {
        for (int i = 0; i < m_data.size(); ++i)
        {
            if (m_data[i] == data)
            {
                return i;
            }
        }
        return -1;
    }

    void ChoiceGroup::SetCurrentIndex(int index)
    {
        if (index < -1 || index >= Count() || index == m_current)
        {
            return;
        }
        const int previous = m_current;
        m_current = index;

        UpdateFocusPolicies();
        SelectionChanged(previous, isVisible());

        if (previous >= 0)
        {
            NotifyChecked(m_buttons[previous], false);
        }
        if (index >= 0)
        {
            NotifyChecked(m_buttons[index], true);
        }
        emit CurrentIndexChanged(index);
    }

    void ChoiceGroup::SetGroupName(const QString& name)
    {
        setAccessibleName(name);

        for (auto* button : m_buttons)
        {
            button->setAccessibleDescription(name);
        }
    }

    void ChoiceGroup::SelectionChanged(int, bool)
    {
        for (auto* button : m_buttons)
        {
            button->update();
        }
        update();
    }

    void ChoiceGroup::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        LayoutChoices();
    }

    void ChoiceGroup::changeEvent(QEvent* event)
    {
        if (event->type() == QEvent::EnabledChange || event->type() == QEvent::FontChange)
        {
            for (auto* button : m_buttons)
            {
                button->update();
            }
            update();
        }
        QWidget::changeEvent(event);
    }

    void ChoiceGroup::Activate(int index, bool byKeyboard)
    {
        if (index < 0 || index >= Count() || !isEnabled())
        {
            return;
        }
        SetCurrentIndex(index);

        if (byKeyboard)
        {
            m_buttons[index]->setFocus(Qt::TabFocusReason);
        }
        emit Activated(index);
    }

    void ChoiceGroup::UpdateFocusPolicies()
    {
        const int focusable = m_current >= 0 ? m_current : 0;

        for (auto* button : m_buttons)
        {
            button->setFocusPolicy(button->Index() == focusable ? Qt::StrongFocus : Qt::ClickFocus);
        }
    }

    //
    // SegmentedControl
    //
    namespace
    {
        constexpr int SegmentHeight = 34;
        constexpr int SegmentInset = 3;
        constexpr int SegmentPadding = 24;  // around the text of a segment

        QFont SegmentFont(bool selected)
        {
            QFont font = Theme::Font(TextStyle::Callout);

            if (selected)
            {
                font.setWeight(QFont::DemiBold);
            }
            return font;
        }
    }

    SegmentedControl::SegmentedControl(QWidget* parent)
        : ChoiceGroup(parent)
    {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

        m_thumbAnimation = new QVariantAnimation(this);
        m_thumbAnimation->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_thumbAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value)
            {
                m_thumb = value.toRectF();
                update();
            });
    }

    int SegmentedControl::SegmentWidth(int index) const
    {
        const QFontMetrics metrics(SegmentFont(true));
        return metrics.horizontalAdvance(m_buttons[index]->text()) + SegmentPadding;
    }

    QSize SegmentedControl::sizeHint() const
    {
        int width = 2 * SegmentInset + qMax(0, Count() - 1) * 2;

        for (int i = 0; i < Count(); ++i)
        {
            width += SegmentWidth(i);
        }
        return QSize(width, SegmentHeight);
    }

    QSize SegmentedControl::minimumSizeHint() const
    {
        return sizeHint();
    }

    QRectF SegmentedControl::ThumbRectFor(int index) const
    {
        if (index < 0 || index >= Count())
        {
            return {};
        }
        return QRectF(m_buttons[index]->geometry());
    }

    void SegmentedControl::LayoutChoices()
    {
        const int count = Count();

        if (count == 0)
        {
            return;
        }
        // each segment as wide as its text, the rest of the width shared equally
        const QRect inner = rect().adjusted(SegmentInset, SegmentInset, -SegmentInset, -SegmentInset);
        constexpr int gap = 2;
        int natural = (count - 1) * gap;

        for (int i = 0; i < count; ++i)
        {
            natural += SegmentWidth(i);
        }
        const qreal extra = qMax(0, inner.width() - natural) / static_cast<qreal>(count);
        const qreal shrink = natural > inner.width() ? inner.width() / static_cast<qreal>(natural) : 1.;
        qreal x = inner.left();

        for (int i = 0; i < count; ++i)
        {
            const qreal width = SegmentWidth(i) * shrink + extra;
            const int left = qRound(x);
            const int right = qRound(x + width);
            m_buttons[i]->setGeometry(left, inner.top(), right - left, inner.height());
            x += width + gap * shrink;
        }
        if (m_thumbAnimation->state() != QAbstractAnimation::Running)
        {
            m_thumb = ThumbRectFor(m_current);
        }
        update();
    }

    void SegmentedControl::SelectionChanged(int previous, bool animate)
    {
        const QRectF target = ThumbRectFor(m_current);
        m_thumbAnimation->stop();

        if (animate && previous >= 0 && m_current >= 0 && Theme::Instance().AnimationsEnabled() && !m_thumb.isEmpty())
        {
            m_thumbAnimation->setDuration(240);
            m_thumbAnimation->setStartValue(m_thumb);
            m_thumbAnimation->setEndValue(target);
            m_thumbAnimation->start();
        }
        else
        {
            m_thumb = target;
        }
        ChoiceGroup::SelectionChanged(previous, animate);
    }

    void SegmentedControl::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const QRectF track = QRectF(rect());
        constexpr qreal radius = 8.;

        if (HighContrast())
        {
            painter.setPen(QPen(palette().color(QPalette::WindowText), 1.));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(track.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);

            if (!m_thumb.isEmpty())
            {
                painter.setPen(Qt::NoPen);
                painter.setBrush(palette().color(QPalette::Highlight));
                painter.drawRoundedRect(m_thumb, radius - 2., radius - 2.);
            }
            return;
        }
        if (!isEnabled())
        {
            painter.setOpacity(0.45);
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(c.fill);
        painter.drawRoundedRect(track, radius, radius);

        if (!m_thumb.isEmpty())
        {
            const bool dark = Theme::Instance().IsDark();
            gfx::DrawShadow(painter, m_thumb, radius - 2., 3., QPointF(0., 1.), QColor(0, 0, 0, dark ? 90 : 40));
            painter.setBrush(c.thumb);
            painter.setPen(Qt::NoPen);
            painter.drawRoundedRect(m_thumb, radius - 2., radius - 2.);
        }
    }

    void SegmentedControl::PaintChoice(QPainter& painter, const ChoiceButton* button) const
    {
        const Colors& c = Palette();
        const bool selected = button->IsSelected();
        const QRectF rect(button->rect());

        QColor text = HighContrast() ? palette().color(selected ? QPalette::HighlightedText : QPalette::WindowText) :
            (selected || (button->underMouse() && isEnabled()) ? c.text : c.textSecondary);

        if (!isEnabled() && HighContrast())
        {
            text = palette().color(QPalette::Disabled, QPalette::WindowText);
        }
        if (!selected && !HighContrast() && button->underMouse() && isEnabled())
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(c.fill);
            painter.drawRoundedRect(rect, 6., 6.);
        }
        const QFont font = SegmentFont(selected);
        painter.setFont(font);
        painter.setPen(text);

        const QFontMetrics metrics(font);
        const QString label = metrics.elidedText(button->text(), Qt::ElideRight, qMax(0, qRound(rect.width()) - 8));
        painter.drawText(rect, Qt::AlignCenter | Qt::TextSingleLine, label);

        if (ShowsFocusRing(button))
        {
            painter.setPen(QPen(HighContrast() ? palette().color(QPalette::WindowText) : c.focusRing, 2.));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(rect.adjusted(1., 1., -1., -1.), 6., 6.);
        }
    }

    //
    // ChipGroup
    //
    namespace
    {
        constexpr int ChipHeight = 34;      // incl. 2 px for the focus ring on each side
        constexpr int ChipSpacing = 4;
        constexpr int ChipMargin = 2;
    }

    ChipGroup::ChipGroup(QWidget* parent)
        : ChoiceGroup(parent)
    {
        QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }

    int ChipGroup::ChipWidth(int index) const
    {
        const QFontMetrics metrics(SegmentFont(true));
        return metrics.horizontalAdvance(m_buttons[index]->text()) + 30 + 2 * ChipMargin;
    }

    int ChipGroup::Arrange(int width, bool apply) const
    {
        int x = 0;
        int y = 0;

        for (int i = 0; i < Count(); ++i)
        {
            const int w = qMin(ChipWidth(i), qMax(1, width));

            if (x > 0 && x + w > width)
            {
                x = 0;
                y += ChipHeight + ChipSpacing;
            }
            if (apply)
            {
                m_buttons[i]->setGeometry(x, y, w, ChipHeight);
            }
            x += w + ChipSpacing;
        }
        return y + ChipHeight;
    }

    QSize ChipGroup::sizeHint() const
    {
        int width = 0;

        for (int i = 0; i < Count(); ++i)
        {
            width += ChipWidth(i) + (i ? ChipSpacing : 0);
        }
        // (long rows wrap rather than widening the window)
        constexpr int preferredMaximum = 520;
        width = qMin(width, qMax(preferredMaximum, minimumSizeHint().width()));
        return QSize(width, heightForWidth(width));
    }

    QSize ChipGroup::minimumSizeHint() const
    {
        int widest = 0;

        for (int i = 0; i < Count(); ++i)
        {
            widest = qMax(widest, ChipWidth(i));
        }
        return QSize(widest, ChipHeight);
    }

    bool ChipGroup::hasHeightForWidth() const
    {
        return true;
    }

    int ChipGroup::heightForWidth(int width) const
    {
        return Arrange(width, false);
    }

    void ChipGroup::LayoutChoices()
    {
        Arrange(width(), true);
    }

    void ChipGroup::PaintChoice(QPainter& painter, const ChoiceButton* button) const
    {
        const Colors& c = Palette();
        const bool selected = button->IsSelected();
        const bool enabled = isEnabled();
        const QRectF chip = QRectF(button->rect()).adjusted(ChipMargin, ChipMargin, -ChipMargin, -ChipMargin);
        const qreal radius = chip.height() / 2.;

        if (HighContrast())
        {
            const QPalette& p = palette();
            painter.setPen(QPen(p.color(QPalette::WindowText), 1.));
            painter.setBrush(selected ? p.color(QPalette::Highlight) : Qt::transparent);
            painter.drawRoundedRect(chip.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            painter.setPen(p.color(selected ? QPalette::HighlightedText : QPalette::WindowText));
        }
        else
        {
            if (!enabled)
            {
                painter.setOpacity(0.45);
            }
            QColor fill;

            if (selected)
            {
                fill = button->isDown() ? c.accentPressed : (button->underMouse() && enabled ? c.accentHover : c.accent);
            }
            else
            {
                fill = button->isDown() ? c.fillPressed : (button->underMouse() && enabled ? c.fillHover : c.fill);
            }
            painter.setPen(Qt::NoPen);
            painter.setBrush(fill);
            painter.drawRoundedRect(chip, radius, radius);
            painter.setPen(selected ? c.onAccent : c.text);
        }
        const QFont font = SegmentFont(selected);
        painter.setFont(font);

        const QFontMetrics metrics(font);
        painter.drawText(chip, Qt::AlignCenter | Qt::TextSingleLine,
            metrics.elidedText(button->text(), Qt::ElideRight, qMax(0, qRound(chip.width()) - 16)));

        if (ShowsFocusRing(button))
        {
            painter.setOpacity(1.);
            painter.setPen(QPen(HighContrast() ? palette().color(QPalette::WindowText) : c.focusRing, 2.));
            painter.setBrush(Qt::NoBrush);
            const QRectF ring = QRectF(button->rect()).adjusted(1., 1., -1., -1.);
            painter.drawRoundedRect(ring, ring.height() / 2., ring.height() / 2.);
        }
    }

    //
    // Slider
    //
    Slider::Slider(Qt::Orientation orientation, QWidget* parent)
        : QSlider(orientation, parent)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
    }

    void Slider::SetBipolar(bool bipolar)
    {
        m_bipolar = bipolar;
        update();
    }

    void Slider::SetNeutral(bool neutral)
    {
        m_neutral = neutral;
        update();
    }

    bool Slider::event(QEvent* event)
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
        return QSlider::event(event);
    }

    void Slider::mouseDoubleClickEvent(QMouseEvent* event)
    {
        if (m_bipolar && event->button() == Qt::LeftButton && minimum() <= 0 && maximum() >= 0)
        {
            setValue(0);
            event->accept();
            return;
        }
        QSlider::mouseDoubleClickEvent(event);
    }

    void Slider::paintEvent(QPaintEvent* event)
    {
        if (HighContrast())
        {
            QSlider::paintEvent(event);
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool horizontal = orientation() == Qt::Horizontal;
        const bool enabled = isEnabled();

        QStyleOptionSlider option;
        initStyleOption(&option);

        // the knob sits where the style expects the handle: dragging and painting agree
        const QRect handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        const int length = style()->pixelMetric(QStyle::PM_SliderLength, &option, this);
        const int space = (horizontal ? width() : height()) - length;

        const auto centerOf = [&](int value) -> qreal
        {
            return QStyle::sliderPositionFromValue(minimum(), maximum(), value, space, option.upsideDown) + length / 2.;
        };
        const QPointF knob = QRectF(handle).center();
        constexpr qreal thickness = 4.;

        const qreal start = centerOf(option.upsideDown ? maximum() : minimum());
        const qreal end = centerOf(option.upsideDown ? minimum() : maximum());
        const qreal origin = m_bipolar ? centerOf(qBound(minimum(), 0, maximum())) : centerOf(minimum());
        const qreal position = horizontal ? knob.x() : knob.y();

        const auto bar = [&](qreal from, qreal to) -> QRectF
        {
            const qreal a = qMin(from, to);
            const qreal b = qMax(from, to);

            if (horizontal)
            {
                return QRectF(a, knob.y() - thickness / 2., b - a, thickness);
            }
            return QRectF(knob.x() - thickness / 2., a, thickness, b - a);
        };
        const QRectF track = bar(qMin(start, end), qMax(start, end));
        const QColor fillColor = !enabled ? c.textTertiary : (m_neutral ? c.text : c.accent);
        const bool hover = enabled && (underMouse() || isSliderDown());

        painter.setPen(Qt::NoPen);
        painter.setBrush(enabled ? c.toggleOff : gfx::WithAlpha(c.toggleOff, c.toggleOff.alphaF() * 0.6));
        painter.drawRoundedRect(track, thickness / 2., thickness / 2.);

        if (qAbs(position - origin) > 0.5)
        {
            painter.setBrush(fillColor);
            painter.drawRoundedRect(bar(origin, position), thickness / 2., thickness / 2.);
        }
        if (m_bipolar)
        {
            // the 0 mark
            const qreal o = origin;
            painter.setBrush(enabled ? c.textTertiary : gfx::WithAlpha(c.textTertiary, 0.5));
            painter.drawRect(horizontal ? QRectF(o - 1., knob.y() - 6., 2., 12.) : QRectF(knob.x() - 6., o - 1., 12., 2.));
        }

        if (m_neutral)
        {
            // the main window: a plain dot in the text color, a little larger while used
            const qreal diameter = hover ? 16. : 14.;
            painter.setBrush(fillColor);
            painter.drawEllipse(QRectF(knob.x() - diameter / 2., knob.y() - diameter / 2., diameter, diameter));
        }
        else
        {
            // Windows 11: a light ring around a dot of the accent color which grows when hovered
            constexpr qreal diameter = 20.;
            const QRectF knobRect(knob.x() - diameter / 2., knob.y() - diameter / 2., diameter, diameter);
            const bool dark = Theme::Instance().IsDark();

            if (enabled && !dark)
            {
                gfx::DrawShadow(painter, knobRect, diameter / 2., 2., QPointF(0., 1.), QColor(0, 0, 0, 40));
            }
            painter.setBrush(dark ? QColor(0x45, 0x46, 0x4A) : QColor(Qt::white));
            painter.setPen(QPen(c.border, 1.));
            painter.drawEllipse(knobRect.adjusted(0.5, 0.5, -0.5, -0.5));

            const qreal dot = isSliderDown() ? 10. : (hover ? 14. : 12.);
            painter.setPen(Qt::NoPen);
            painter.setBrush(fillColor);
            painter.drawEllipse(QRectF(knob.x() - dot / 2., knob.y() - dot / 2., dot, dot));
        }
        if (ShowsFocusRing(this))
        {
            painter.setPen(QPen(c.focusRing, 2.));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(QRectF(knob.x() - 13., knob.y() - 13., 26., 26.));
        }
    }

    //
    // ComboBox
    //
    namespace
    {
        constexpr int ComboHeight = 32;
        constexpr int ComboPaddingLeft = 12;
        constexpr int ComboChevronSpace = 30;
    }

    ComboBox::ComboBox(QWidget* parent)
        : QComboBox(parent)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setSizeAdjustPolicy(QComboBox::AdjustToContents);
    }

    QSize ComboBox::sizeHint() const
    {
        const QFontMetrics metrics(font());
        int widest = 40;

        for (int i = 0; i < count(); ++i)
        {
            widest = qMax(widest, metrics.horizontalAdvance(itemText(i)));
        }
        return QSize(widest + ComboPaddingLeft + ComboChevronSpace + 4, ComboHeight);
    }

    QSize ComboBox::minimumSizeHint() const
    {
        return QSize(96, ComboHeight);
    }

    void ComboBox::showPopup()
    {
        QComboBox::showPopup();
        update();
    }

    void ComboBox::hidePopup()
    {
        QComboBox::hidePopup();
        update();
    }

    bool ComboBox::event(QEvent* event)
    {
        switch (event->type())
        {
        case QEvent::HoverEnter:
        case QEvent::HoverLeave:
            update();
            break;

        default:
            break;
        }
        return QComboBox::event(event);
    }

    void ComboBox::paintEvent(QPaintEvent* event)
    {
        if (HighContrast())
        {
            QComboBox::paintEvent(event);
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool enabled = isEnabled();
        const bool open = view() && view()->isVisible();
        const QRectF field = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const QColor solid(c.fill.red(), c.fill.green(), c.fill.blue());

        QColor fill = c.control;

        if (enabled && open)
        {
            fill = gfx::Mix(c.control, solid, c.fillPressed.alphaF());
        }
        else if (enabled && underMouse())
        {
            fill = gfx::Mix(c.control, solid, c.fill.alphaF());
        }
        painter.setPen(QPen(c.border, 1.));
        painter.setBrush(fill);
        painter.drawRoundedRect(field, 6., 6.);

        const QRectF textRect = field.adjusted(ComboPaddingLeft, 0., -ComboChevronSpace, 0.);
        painter.setFont(font());
        painter.setPen(enabled ? c.text : c.textTertiary);
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
            fontMetrics().elidedText(currentText(), Qt::ElideRight, qRound(textRect.width())));

        const QRectF chevron(field.right() - 24., field.center().y() - 6., 12., 12.);
        Icons::Paint(painter, Glyph::ChevronDown, chevron, enabled ? c.textSecondary : c.textTertiary);

        if (ShowsFocusRing(this))
        {
            painter.setPen(QPen(c.focusRing, 2.));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(field.adjusted(-2., -2., 2., 2.), 8., 8.);
        }
    }

    //
    // ElidedLabel
    //
    ElidedLabel::ElidedLabel(QWidget* parent)
        : QLabel(parent)
    {
        setTextFormat(Qt::PlainText);
        setWordWrap(false);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }

    void ElidedLabel::SetElideMode(Qt::TextElideMode mode)
    {
        m_mode = mode;
        update();
    }

    void ElidedLabel::SetAutoToolTip(bool autoToolTip)
    {
        m_autoToolTip = autoToolTip;
        UpdateToolTip();
    }

    QSize ElidedLabel::sizeHint() const
    {
        const QFontMetrics metrics(font());
        const QMargins m = contentsMargins();
        return QSize(metrics.horizontalAdvance(text()) + m.left() + m.right() + 2, metrics.height() + m.top() + m.bottom());
    }

    QSize ElidedLabel::minimumSizeHint() const
    {
        const QFontMetrics metrics(font());
        const QMargins m = contentsMargins();
        return QSize(16, metrics.height() + m.top() + m.bottom());
    }

    void ElidedLabel::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        const QRect area = contentsRect();
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, foregroundRole()));
        painter.setFont(font());
        painter.drawText(area, static_cast<int>(alignment()) | Qt::TextSingleLine,
            fontMetrics().elidedText(text(), m_mode, area.width()));
    }

    void ElidedLabel::resizeEvent(QResizeEvent* event)
    {
        QLabel::resizeEvent(event);
        UpdateToolTip();
    }

    bool ElidedLabel::event(QEvent* event)
    {
        const bool result = QLabel::event(event);

        if (event->type() == QEvent::FontChange)
        {
            UpdateToolTip();
        }
        return result;
    }

    void ElidedLabel::UpdateToolTip()
    {
        if (!m_autoToolTip)
        {
            return;
        }
        const bool elided = fontMetrics().horizontalAdvance(text()) > contentsRect().width();
        const QString tip = elided ? text() : QString{};

        if (toolTip() != tip)
        {
            setToolTip(tip);
        }
    }

    //
    // LevelBar
    //
    LevelBar::LevelBar(QWidget* parent)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_animation = MakeAnimation(this, [this](const QVariant& value)
            {
                m_shown = value.toReal();
                update();
            });
    }

    void LevelBar::SetValue(std::optional<qreal> value, bool animate)
    {
        if (value)
        {
            value = std::clamp(*value, 0., 1.);
        }
        if (value == m_value)
        {
            return;
        }
        m_value = value;

        if (animate && value)
        {
            AnimateTo(this, m_animation, m_shown, *value, 260);
        }
        else
        {
            m_animation->stop();
            m_shown = value.value_or(0.);
            update();
        }
    }

    std::optional<qreal> LevelBar::Value() const noexcept
    {
        return m_value;
    }

    void LevelBar::SetColors(const QColor& track, const QColor& fill)
    {
        m_track = track;
        m_fill = fill;
        update();
    }

    void LevelBar::SetThickness(qreal thickness)
    {
        m_thickness = thickness;
        update();
    }

    QSize LevelBar::sizeHint() const
    {
        return QSize(120, qCeil(m_thickness) + 4);
    }

    void LevelBar::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const bool hc = HighContrast();
        const QColor track = hc ? palette().color(QPalette::WindowText) : (m_track.isValid() ? m_track : Palette().toggleOff);
        const QColor fill = hc ? palette().color(QPalette::Highlight) : (m_fill.isValid() ? m_fill : Palette().text);

        const qreal t = m_thickness;
        const QRectF bar(0., (height() - t) / 2., width(), t);

        if (hc)
        {
            painter.setPen(QPen(track, 1.));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(bar.adjusted(0.5, -0.5, -0.5, 0.5), t / 2., t / 2.);
        }
        else
        {
            painter.setPen(Qt::NoPen);
            painter.setBrush(track);
            painter.drawRoundedRect(bar, t / 2., t / 2.);
        }
        if (m_value && m_shown > 0.)
        {
            const qreal w = qMax(t, bar.width() * m_shown);
            painter.setPen(Qt::NoPen);
            painter.setBrush(isEnabled() ? fill : gfx::WithAlpha(fill, fill.alphaF() * 0.5));
            painter.drawRoundedRect(QRectF(bar.left(), bar.top(), w, t), t / 2., t / 2.);
        }
    }
}

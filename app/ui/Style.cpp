#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "ui/Style.h"
#include "ui/Theme.h"
#include "ui/Icons.h"
#include "ui/Graphics.h"

#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QStyleOption>

namespace ui
{
    namespace
    {
        constexpr int MenuPadding = 5;          // inside the surface, around the items
        constexpr qreal MenuRadius = 8.;
        constexpr int MenuItemHeight = 32;
        constexpr int MenuSeparatorHeight = 9;
        constexpr int ButtonRingMargin = 3;     // room for the focus ring around push buttons
        constexpr int ButtonHeight = 38;      // 32 px + the room for the focus ring

        // Windows hides the access key underlines until Alt is pressed, unless the user wants to see them
        bool AccessKeysUnderlined()
        {
            BOOL cues = FALSE;
            return ::SystemParametersInfoW(SPI_GETKEYBOARDCUES, 0, &cues, 0) && cues;
        }
    }

    Style::Style(QStyle* base)
        : QProxyStyle(base)
    {
    }

    void Style::polish(QWidget* widget)
    {
        QProxyStyle::polish(widget);

        if (qobject_cast<QMenu*>(widget))
        {
            // rounded corners and our own shadow: a translucent popup without the system's (square) shadow
            // (the native window doesn't exist yet: the flags are taken when it's created)
            widget->setAttribute(Qt::WA_TranslucentBackground);
            widget->overrideWindowFlags(widget->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        }
        else if (qobject_cast<QPushButton*>(widget))
        {
            widget->setAttribute(Qt::WA_Hover);
        }
    }

    int Style::pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const
    {
        switch (metric)
        {
        case PM_MenuPanelWidth:
            return 0;

        case PM_MenuHMargin:
        case PM_MenuVMargin:
            return MenuShadow + MenuPadding;

        case PM_ButtonShiftHorizontal:
        case PM_ButtonShiftVertical:
            return 0;

        case PM_SliderLength:
        case PM_SliderControlThickness:
            return 22;

        case PM_SliderThickness:
            return 26;

        case PM_MessageBoxIconSize:
            return 40;

        case PM_SmallIconSize:
            return 16;

        default:
            break;
        }
        return QProxyStyle::pixelMetric(metric, option, widget);
    }

    int Style::styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget, QStyleHintReturn* returnData) const
    {
        switch (hint)
        {
        case SH_UnderlineShortcut:
            return AccessKeysUnderlined() ? 1 : 0;

        case SH_ComboBox_Popup:
            // a list below the field, as Windows does it
            return 0;

        case SH_ComboBox_ListMouseTracking:
        case SH_Menu_MouseTracking:
            return 1;

        case SH_Slider_AbsoluteSetButtons:
            return Qt::LeftButton;

        case SH_Slider_PageSetButtons:
            return 0;

        case SH_DialogButtonBox_ButtonsHaveIcons:
            return 0;

        case SH_Menu_FlashTriggeredItem:
            return 0;

        default:
            break;
        }
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }

    QSize Style::sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size, const QWidget* widget) const
    {
        switch (type)
        {
        case CT_PushButton:
        {
            const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option);
            int width = size.width() + 28 + 2 * ButtonRingMargin;

            if (button && !button->text.isEmpty())
            {
                width = qMax(width, 80 + 2 * ButtonRingMargin);
            }
            return QSize(width, qMax(ButtonHeight, size.height() + 12 + 2 * ButtonRingMargin));
        }

        case CT_MenuItem:
        {
            const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option);

            if (!item)
            {
                break;
            }
            if (item->menuItemType == QStyleOptionMenuItem::Separator)
            {
                return QSize(size.width(), MenuSeparatorHeight);
            }
            const bool iconColumn = item->maxIconWidth > 0 || item->menuHasCheckableItems;
            int width = 12 + size.width() + 16 + (iconColumn ? 26 : 0);

            // (QMenu adds the width of the shortcuts itself)
            if (item->text.contains(QLatin1Char('\t')))
            {
                width += 32;
            }
            if (item->menuItemType == QStyleOptionMenuItem::SubMenu)
            {
                width += 16;
            }
            return QSize(qMax(width, 150), MenuItemHeight);
        }

        default:
            break;
        }
        return QProxyStyle::sizeFromContents(type, option, size, widget);
    }

    void Style::drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const
    {
        switch (element)
        {
        case PE_PanelMenu:
            DrawMenuPanel(option, painter, widget);
            return;

        case PE_FrameMenu:
            return;

        case PE_PanelButtonCommand:
        {
            // (a bevel without a label, e.g. for other widgets)
            const QRectF rect = QRectF(option->rect).adjusted(1, 1, -1, -1);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(option->state & State_Sunken ? Palette().fillPressed :
                (option->state & State_MouseOver ? Palette().fillHover : Palette().fill));
            painter->drawRoundedRect(rect, rect.height() / 2., rect.height() / 2.);
            painter->restore();
            return;
        }

        case PE_FrameFocusRect:
        {
            // only for keyboard users: a soft rounded ring
            if (!(option->state & State_KeyboardFocusChange))
            {
                return;
            }
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(QPen(Palette().focusRing, 1.5));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(QRectF(option->rect).adjusted(1, 1, -1, -1), 4., 4.);
            painter->restore();
            return;
        }

        default:
            break;
        }
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

    void Style::drawControl(ControlElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget) const
    {
        switch (element)
        {
        case CE_PushButton:
        case CE_PushButtonBevel:
            DrawPushButton(option, painter, widget);
            return;

        case CE_MenuItem:
            DrawMenuItem(option, painter, widget);
            return;

        case CE_MenuEmptyArea:
            // (the panel has been painted already)
            return;

        default:
            break;
        }
        QProxyStyle::drawControl(element, option, painter, widget);
    }

    QIcon Style::standardIcon(StandardPixmap icon, const QStyleOption* option, const QWidget* widget) const
    {
        const Colors& c = Palette();

        switch (icon)
        {
        case SP_MessageBoxInformation:
            return Icons::BadgeIcon(Glyph::InfoLetter, c.accent);

        case SP_MessageBoxWarning:
            return Icons::BadgeIcon(Glyph::Exclamation, c.warning);

        case SP_MessageBoxCritical:
            return Icons::BadgeIcon(Glyph::Cross, c.danger);

        case SP_MessageBoxQuestion:
            return Icons::BadgeIcon(Glyph::Question, c.accent);

        default:
            break;
        }
        return QProxyStyle::standardIcon(icon, option, widget);
    }

    void Style::DrawPushButton(const QStyleOption* option, QPainter* painter, const QWidget* widget) const
    {
        const auto* button = qstyleoption_cast<const QStyleOptionButton*>(option);

        if (!button)
        {
            QProxyStyle::drawControl(CE_PushButton, option, painter, widget);
            return;
        }
        const Colors& c = Palette();
        const bool enabled = button->state & State_Enabled;
        const bool isDefault = (button->features & QStyleOptionButton::DefaultButton) && enabled;
        const bool flat = button->features & QStyleOptionButton::Flat;
        const bool hover = enabled && (button->state & State_MouseOver);
        const bool pressed = enabled && (button->state & (State_Sunken | State_On));

        const QRectF bevel = QRectF(button->rect).adjusted(ButtonRingMargin, ButtonRingMargin, -ButtonRingMargin, -ButtonRingMargin);
        constexpr qreal radius = 6.;

        QColor fill;
        QColor text;
        QColor border = Qt::transparent;

        if (isDefault)
        {
            fill = pressed ? c.accentPressed : (hover ? c.accentHover : c.accent);
            text = c.onAccent;
        }
        else if (flat)
        {
            fill = pressed ? c.fillPressed : (hover ? c.fill : QColor(Qt::transparent));
            text = enabled ? c.text : c.textTertiary;
        }
        else
        {
            // Windows 11: a light field with a hairline, a little darker when hovered
            const QColor solid(c.fill.red(), c.fill.green(), c.fill.blue());
            fill = pressed ? gfx::Mix(c.control, solid, c.fillPressed.alphaF()) :
                (hover ? gfx::Mix(c.control, solid, c.fill.alphaF()) : c.control);
            border = c.border;
            text = enabled ? (pressed ? c.textSecondary : c.text) : c.textTertiary;
        }

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(border.alpha() ? QPen(border, 1.) : Qt::NoPen);
        painter->setBrush(fill);
        painter->drawRoundedRect(border.alpha() ? bevel.adjusted(0.5, 0.5, -0.5, -0.5) : bevel, radius, radius);

        // icon and text, centered
        QFont font = widget ? widget->font() : painter->font();

        painter->setFont(font);

        const QFontMetrics metrics(font);
        int textFlags = Qt::AlignCenter | Qt::TextShowMnemonic;

        if (!proxy()->styleHint(SH_UnderlineShortcut, button, widget))
        {
            textFlags |= Qt::TextHideMnemonic;
        }
        QString label = button->text;
        const int iconSize = button->icon.isNull() ? 0 : button->iconSize.height();
        const int gap = iconSize && !label.isEmpty() ? 6 : 0;
        const int textWidth = label.isEmpty() ? 0 : metrics.horizontalAdvance(QString(label).remove(QLatin1Char('&')));
        const qreal contentWidth = iconSize + gap + textWidth;
        qreal x = bevel.center().x() - contentWidth / 2.;

        if (iconSize)
        {
            const QRect iconRect(qRound(x), qRound(bevel.center().y() - iconSize / 2.), iconSize, iconSize);
            button->icon.paint(painter, iconRect, Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
            x += iconSize + gap;
        }
        if (!label.isEmpty())
        {
            painter->setPen(text);
            const QRectF textRect = iconSize ? QRectF(x, bevel.top(), textWidth + 2, bevel.height()) : bevel.adjusted(8, 0, -8, 0);
            painter->drawText(textRect, textFlags, label);
        }

        if ((button->state & State_HasFocus) && (button->state & State_KeyboardFocusChange))
        {
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(c.focusRing, 2.));
            const QRectF ring = bevel.adjusted(-2, -2, 2, 2);
            painter->drawRoundedRect(ring, radius + 2., radius + 2.);
        }
        painter->restore();
    }

    void Style::DrawMenuPanel(const QStyleOption* option, QPainter* painter, const QWidget* widget) const
    {
        const Colors& c = Palette();
        const QRectF rect(option->rect);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);

        if (widget && widget->testAttribute(Qt::WA_TranslucentBackground))
        {
            const QRectF surface = rect.adjusted(MenuShadow, MenuShadow, -MenuShadow, -MenuShadow);
            const QColor shadow = Theme::Instance().IsDark() ? QColor(0, 0, 0, 150) : QColor(30, 16, 50, 64);

            gfx::DrawShadow(*painter, surface, MenuRadius, 12., QPointF(0., 4.), shadow);

            const QPainterPath path = gfx::ContinuousRoundedRect(surface, MenuRadius);
            painter->fillPath(path, c.surfaceRaised);
            painter->setPen(QPen(c.border, 1.));
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(gfx::ContinuousRoundedRect(surface.adjusted(0.5, 0.5, -0.5, -0.5), MenuRadius - 0.5));
        }
        else
        {
            painter->fillRect(rect, c.surfaceRaised);
            painter->setPen(c.border);
            painter->drawRect(rect.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        painter->restore();
    }

    void Style::DrawMenuItem(const QStyleOption* option, QPainter* painter, const QWidget* widget) const
    {
        const auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(option);

        if (!item)
        {
            QProxyStyle::drawControl(CE_MenuItem, option, painter, widget);
            return;
        }
        const Colors& c = Palette();
        const QRectF rect(item->rect);

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);

        if (item->menuItemType == QStyleOptionMenuItem::Separator)
        {
            painter->fillRect(QRectF(rect.left() + 10., qRound(rect.center().y()) - 0.5, rect.width() - 20., 1.), c.separator);
            painter->restore();
            return;
        }
        const bool enabled = item->state & State_Enabled;
        const bool selected = enabled && (item->state & State_Selected);

        if (selected)
        {
            painter->setPen(Qt::NoPen);
            painter->setBrush(c.highlight);
            painter->drawPath(gfx::ContinuousRoundedRect(rect.adjusted(0., 1., 0., -1.), 6.));
        }
        const QColor textColor = enabled ? c.text : c.textTertiary;
        const bool iconColumn = item->maxIconWidth > 0 || item->menuHasCheckableItems;
        qreal x = rect.left() + 12.;

        if (iconColumn)
        {
            const QRectF iconRect(x, rect.center().y() - 8., 16., 16.);

            if (item->checkType != QStyleOptionMenuItem::NotCheckable && item->checked)
            {
                Icons::Paint(*painter, Glyph::Check, iconRect, enabled ? c.accentText : c.textTertiary);
            }
            else if (!item->icon.isNull())
            {
                item->icon.paint(painter, iconRect.toAlignedRect(), Qt::AlignCenter, enabled ? QIcon::Normal : QIcon::Disabled);
            }
            x += 26.;
        }

        QString text = item->text;
        QString shortcut;
        const auto tab = text.indexOf(QLatin1Char('\t'));

        if (tab >= 0)
        {
            shortcut = text.mid(tab + 1);
            text = text.left(tab);
        }
        int textFlags = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine | Qt::TextShowMnemonic;

        if (!proxy()->styleHint(SH_UnderlineShortcut, item, widget))
        {
            textFlags |= Qt::TextHideMnemonic;
        }
        const QRectF textRect(x, rect.top(), rect.right() - x - 14., rect.height());

        painter->setFont(item->font);
        painter->setPen(textColor);
        painter->drawText(textRect, textFlags, text);

        if (!shortcut.isEmpty())
        {
            painter->setPen(enabled ? c.textSecondary : c.textTertiary);
            painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignRight | Qt::TextSingleLine, shortcut);
        }
        if (item->menuItemType == QStyleOptionMenuItem::SubMenu)
        {
            Icons::Paint(*painter, Glyph::ChevronRight, QRectF(rect.right() - 22., rect.center().y() - 6., 12., 12.), c.textSecondary);
        }
        painter->restore();
    }
}

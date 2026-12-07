#pragma once

#include <QProxyStyle>

//
// The widget style of Sonora Play (on top of Fusion): rounded translucent menus with a soft shadow,
// capsule push buttons with a keyboard-only focus ring, our own message box icons.
// The rest (text fields, scroll bars, tooltips) is styled by the style sheet of ui::Theme;
// the custom widgets of ui/Controls paint themselves.
//
namespace ui
{
    class Style
        : public QProxyStyle
    {
        Q_OBJECT

    public:
        explicit Style(QStyle* base);

        // the margin around a menu's surface which holds its shadow
        static constexpr int MenuShadow = 14;

        void polish(QWidget* widget) override;
        using QProxyStyle::polish;

        int pixelMetric(PixelMetric metric, const QStyleOption* option = nullptr, const QWidget* widget = nullptr) const override;
        int styleHint(StyleHint hint, const QStyleOption* option = nullptr, const QWidget* widget = nullptr,
            QStyleHintReturn* returnData = nullptr) const override;
        QSize sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size, const QWidget* widget) const override;
        void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget = nullptr) const override;
        void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter, const QWidget* widget = nullptr) const override;
        QIcon standardIcon(StandardPixmap standardIcon, const QStyleOption* option = nullptr, const QWidget* widget = nullptr) const override;

    private:
        void DrawPushButton(const QStyleOption* option, QPainter* painter, const QWidget* widget) const;
        void DrawMenuItem(const QStyleOption* option, QPainter* painter, const QWidget* widget) const;
        void DrawMenuPanel(const QStyleOption* option, QPainter* painter, const QWidget* widget) const;
    };
}

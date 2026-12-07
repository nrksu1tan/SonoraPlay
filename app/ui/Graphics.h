#pragma once

#include <QColor>
#include <QImage>
#include <QPainterPath>
#include <QRectF>

//
// Drawing helpers of the Sonora Play look: continuous ("squircle") corners, soft shadows, blur, colors.
// GUI thread only (QImage/QPainter).
//
namespace ui::gfx
{
    // A rounded rectangle with continuous curvature corners (the corner blends into the edges, no visible
    // "kink" where the arc starts). radius is the nominal corner radius, clamped to the rect's size.
    QPainterPath ContinuousRoundedRect(const QRectF& rect, qreal radius);

    // Approximated gaussian blur (three box blur passes), in place. The image is converted to
    // Format_ARGB32_Premultiplied if necessary.
    void Blur(QImage& image, int radius);

    // A soft shadow of a rounded rect of the given size (logical pixels): the returned image is larger by
    // 'blur' on each side; draw it centered on the rect (plus the offset). Cached by the caller.
    QImage RoundedRectShadow(const QSizeF& size, qreal radius, qreal blur, const QColor& color, qreal devicePixelRatio);

    // Draws a soft shadow for a rounded rect (cached internally by size/radius/blur/color/DPR).
    void DrawShadow(class QPainter& painter, const QRectF& rect, qreal radius, qreal blur, const QPointF& offset, const QColor& color);

    // The heavily blurred, saturated background made of an album art (small image, scaled up when drawn).
    // dark: darkened for light text, otherwise lightened for dark text.
    QImage ArtBackdrop(const QImage& art, bool dark);

    // average color of (a part of) an image
    QColor AverageColor(const QImage& image, const QRect& area = {});

    // relative luminance (WCAG), 0..1
    qreal Luminance(const QColor& color);

    QColor Mix(const QColor& a, const QColor& b, qreal t);
    QColor WithAlpha(const QColor& color, qreal alpha);

    // a tile of subtle noise: drawn over large gradients, it avoids visible banding
    const QImage& NoiseTile();
}

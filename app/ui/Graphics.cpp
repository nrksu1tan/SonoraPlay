#include "ui/Graphics.h"

#include <QHash>
#include <QPainter>
#include <QRandomGenerator>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ui::gfx
{
    namespace
    {
        // the corner of a continuous rounded rect (the coefficients describe the curve of iOS' rounded
        // rects): c is the corner point, u points along the incoming edge towards the corner, v along the
        // outgoing edge away from it
        void AddCorner(QPainterPath& path, const QPointF& c, const QPointF& u, const QPointF& v, qreal r, bool first)
        {
            const auto at = [&](qreal a, qreal b) { return c - a * r * u + b * r * v; };

            if (first)
            {
                path.moveTo(at(1.52866483, 0.));
            }
            else
            {
                path.lineTo(at(1.52866483, 0.));
            }
            path.cubicTo(at(1.08849323, 0.), at(0.86840689, 0.), at(0.66993427, 0.06549600));
            path.cubicTo(at(0.37282392, 0.18916443), at(0.18916443, 0.37282392), at(0.06549600, 0.66993427));
            path.cubicTo(at(0., 0.86840689), at(0., 1.08849323), at(0., 1.52866471));
        }

        // one horizontal box blur pass (premultiplied ARGB32), from src to dst (rows)
        void BoxBlurRows(const quint32* src, quint32* dst, int width, int height, int srcStride, int dstStride, int radius)
        {
            const int window = radius * 2 + 1;

            for (int y = 0; y < height; ++y)
            {
                const quint32* in = src + static_cast<size_t>(y) * srcStride;
                quint32* out = dst + static_cast<size_t>(y) * dstStride;

                int sa = 0, sr = 0, sg = 0, sb = 0;

                const auto add = [&](quint32 px, int sign)
                {
                    sa += sign * static_cast<int>(px >> 24);
                    sr += sign * static_cast<int>((px >> 16) & 0xff);
                    sg += sign * static_cast<int>((px >> 8) & 0xff);
                    sb += sign * static_cast<int>(px & 0xff);
                };
                const auto pixel = [&](int x) { return in[x < 0 ? 0 : (x >= width ? width - 1 : x)]; };

                for (int x = -radius; x <= radius; ++x)
                {
                    add(pixel(x), 1);
                }
                for (int x = 0; x < width; ++x)
                {
                    out[x] = (static_cast<quint32>(sa / window) << 24) | (static_cast<quint32>(sr / window) << 16) |
                        (static_cast<quint32>(sg / window) << 8) | static_cast<quint32>(sb / window);

                    add(pixel(x - radius), -1);
                    add(pixel(x + radius + 1), 1);
                }
            }
        }

        QImage Transposed(const QImage& image)
        {
            QImage result(image.height(), image.width(), QImage::Format_ARGB32_Premultiplied);

            for (int y = 0; y < image.height(); ++y)
            {
                const quint32* in = reinterpret_cast<const quint32*>(image.constScanLine(y));

                for (int x = 0; x < image.width(); ++x)
                {
                    reinterpret_cast<quint32*>(result.scanLine(x))[y] = in[x];
                }
            }
            return result;
        }

        void BlurHorizontally(QImage& image, int radius)
        {
            QImage temp(image.size(), QImage::Format_ARGB32_Premultiplied);
            const int stride = static_cast<int>(image.bytesPerLine() / 4);
            const int tempStride = static_cast<int>(temp.bytesPerLine() / 4);

            for (int pass = 0; pass < 3; ++pass)
            {
                BoxBlurRows(reinterpret_cast<const quint32*>(image.constBits()), reinterpret_cast<quint32*>(temp.bits()),
                    image.width(), image.height(), stride, tempStride, radius);
                std::swap(image, temp);
            }
        }
    }

    QPainterPath ContinuousRoundedRect(const QRectF& rect, qreal radius)
    {
        QPainterPath path;

        if (rect.isEmpty())
        {
            return path;
        }
        // the curve needs 1.53 * r of each edge
        const qreal limit = (std::min)(rect.width(), rect.height()) / 2. / 1.52866483;
        const qreal r = std::clamp(radius, 0., limit);

        if (r <= 0.)
        {
            path.addRect(rect);
            return path;
        }
        AddCorner(path, rect.topRight(), { 1., 0. }, { 0., 1. }, r, true);
        AddCorner(path, rect.bottomRight(), { 0., 1. }, { -1., 0. }, r, false);
        AddCorner(path, rect.bottomLeft(), { -1., 0. }, { 0., -1. }, r, false);
        AddCorner(path, rect.topLeft(), { 0., -1. }, { 1., 0. }, r, false);
        path.closeSubpath();
        return path;
    }

    void Blur(QImage& image, int radius)
    {
        if (radius < 1 || image.isNull())
        {
            return;
        }
        if (image.format() != QImage::Format_ARGB32_Premultiplied)
        {
            image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
        const qreal dpr = image.devicePixelRatio();

        BlurHorizontally(image, radius);
        QImage transposed = Transposed(image);
        BlurHorizontally(transposed, radius);
        image = Transposed(transposed);
        image.setDevicePixelRatio(dpr);
    }

    QImage RoundedRectShadow(const QSizeF& size, qreal radius, qreal blur, const QColor& color, qreal devicePixelRatio)
    {
        // large shadows are soft anyway: rendered at a reduced resolution and scaled up when drawn
        // (small ones at full resolution: a few pixels can't be scaled up without showing them)
        const qreal reduction = blur >= 16. ? 0.25 : (blur >= 8. ? 0.5 : 1.);
        const qreal scale = devicePixelRatio * reduction;

        const QSizeF total(size.width() + 2. * blur, size.height() + 2. * blur);
        QImage image(qMax(1, qCeil(total.width() * scale)), qMax(1, qCeil(total.height() * scale)), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);

        {
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.scale(scale, scale);
            painter.fillPath(ContinuousRoundedRect(QRectF(QPointF(blur, blur), size), radius), color);
        }
        // three box blur passes of radius r reach ~3r far: that's the margin (blur) around the shape
        Blur(image, qMax(1, qRound(blur * scale / 3.)));
        return image;
    }

    void DrawShadow(QPainter& painter, const QRectF& rect, qreal radius, qreal blur, const QPointF& offset, const QColor& color)
    {
        if (rect.isEmpty() || color.alpha() == 0)
        {
            return;
        }
        struct Entry
        {
            QImage  image;
        };
        static QHash<QString, Entry> cache;

        const qreal dpr = painter.device() ? painter.device()->devicePixelRatioF() : 1.;
        const QString key = QStringLiteral("%1x%2/%3/%4/%5/%6").arg(qRound(rect.width())).arg(qRound(rect.height()))
            .arg(qRound(radius)).arg(qRound(blur)).arg(color.rgba(), 0, 16).arg(dpr);

        auto entry = cache.find(key);

        if (entry == cache.end())
        {
            if (cache.size() > 48)
            {
                cache.clear();
            }
            entry = cache.insert(key, Entry{ RoundedRectShadow(QSizeF(qRound(rect.width()), qRound(rect.height())), radius, blur, color, dpr) });
        }
        const QRectF target(rect.left() - blur + offset.x(), rect.top() - blur + offset.y(), rect.width() + 2. * blur, rect.height() + 2. * blur);

        const auto hints = painter.renderHints();
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(target, entry->image);
        painter.setRenderHints(hints);
    }

    QImage ArtBackdrop(const QImage& art, bool dark)
    {
        if (art.isNull())
        {
            return {};
        }
        // a heavy blur is cheap at a small size: the image is scaled up (smoothly) when drawn
        constexpr int size = 96;

        QImage small = art.convertToFormat(QImage::Format_ARGB32_Premultiplied)
            .scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        Blur(small, 7);

        // a little more color (blurring averages it away), then the scrim that keeps the text readable
        const QColor average = AverageColor(small);
        const qreal luminance = Luminance(average);

        // dark: darken to a luminance of ~0.05..0.08, light: lighten to ~0.70..0.80
        qreal scrimAlpha = 0.;
        QColor scrim;

        if (dark)
        {
            scrim = QColor(8, 8, 12);
            scrimAlpha = std::clamp(1. - 0.075 / qMax(0.0001, luminance), 0.38, 0.78);
        }
        else
        {
            scrim = QColor(250, 250, 252);
            scrimAlpha = std::clamp((0.74 - luminance) / qMax(0.0001, 1. - luminance), 0.42, 0.80);
        }

        for (int y = 0; y < small.height(); ++y)
        {
            QRgb* line = reinterpret_cast<QRgb*>(small.scanLine(y));

            for (int x = 0; x < small.width(); ++x)
            {
                QColor c = QColor::fromRgb(line[x]);
                float h = 0.f, s = 0.f, l = 0.f, a = 0.f;
                c.getHslF(&h, &s, &l, &a);
                s = qMin(1.f, s * 1.35f + 0.04f);
                c = QColor::fromHslF(h < 0.f ? 0.f : h, s, l, 1.f);
                c = Mix(c, scrim, scrimAlpha);
                line[x] = c.rgba();
            }
        }
        Blur(small, 3);
        return small;
    }

    QColor AverageColor(const QImage& image, const QRect& area)
    {
        if (image.isNull())
        {
            return Qt::black;
        }
        const QImage source = image.format() == QImage::Format_ARGB32_Premultiplied || image.format() == QImage::Format_ARGB32 ||
            image.format() == QImage::Format_RGB32 ? image : image.convertToFormat(QImage::Format_ARGB32);

        const QRect rect = area.isNull() ? source.rect() : area.intersected(source.rect());
        quint64 r = 0, g = 0, b = 0, n = 0;

        // (a sparse sample is enough)
        const int step = qMax(1, qMin(rect.width(), rect.height()) / 32);

        for (int y = rect.top(); y <= rect.bottom(); y += step)
        {
            const QRgb* line = reinterpret_cast<const QRgb*>(source.constScanLine(y));

            for (int x = rect.left(); x <= rect.right(); x += step)
            {
                const QRgb px = line[x];
                r += qRed(px);
                g += qGreen(px);
                b += qBlue(px);
                ++n;
            }
        }
        if (n == 0)
        {
            return Qt::black;
        }
        return QColor(static_cast<int>(r / n), static_cast<int>(g / n), static_cast<int>(b / n));
    }

    qreal Luminance(const QColor& color)
    {
        const auto channel = [](qreal c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
        return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) + 0.0722 * channel(color.blueF());
    }

    QColor Mix(const QColor& a, const QColor& b, qreal t)
    {
        const qreal u = 1. - t;
        return QColor::fromRgbF(static_cast<float>(a.redF() * u + b.redF() * t), static_cast<float>(a.greenF() * u + b.greenF() * t),
            static_cast<float>(a.blueF() * u + b.blueF() * t), static_cast<float>(a.alphaF() * u + b.alphaF() * t));
    }

    QColor WithAlpha(const QColor& color, qreal alpha)
    {
        QColor result = color;
        result.setAlphaF(static_cast<float>(std::clamp(alpha, 0., 1.)));
        return result;
    }

    const QImage& NoiseTile()
    {
        static const QImage tile = []()
        {
            QImage image(128, 128, QImage::Format_ARGB32_Premultiplied);
            QRandomGenerator generator(0x50c0a);

            for (int y = 0; y < image.height(); ++y)
            {
                QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));

                for (int x = 0; x < image.width(); ++x)
                {
                    const int v = static_cast<int>(generator.bounded(256));
                    line[x] = qPremultiply(qRgba(v, v, v, 255));
                }
            }
            return image;
        }();
        return tile;
    }
}

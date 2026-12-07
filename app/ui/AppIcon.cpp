#include "ui/AppIcon.h"
#include "ui/Graphics.h"
#include "ui/Theme.h"

#include <QBuffer>
#include <QFile>
#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QtEndian>
#include <QtMath>

#include <vector>

namespace ui::AppIcon
{
    namespace
    {
        // the sunset of the label: warm yellow over orange into a deep coral
        QLinearGradient SunsetGradient(const QRectF& rect)
        {
            QLinearGradient gradient(rect.topLeft(), rect.bottomLeft());
            gradient.setColorAt(0.00, QColor(0xFF, 0xC8, 0x57));
            gradient.setColorAt(0.55, QColor(0xFF, 0x78, 0x40));
            gradient.setColorAt(1.00, QColor(0xE8, 0x3E, 0x60));
            return gradient;
        }

        // the label: a round sunset, cut by horizontal lines in its lower half (the horizon), with the spindle hole
        QPainterPath LabelPath(const QRectF& circle, int stripes, bool hole)
        {
            QPainterPath label;
            label.addEllipse(circle);

            if (stripes > 0)
            {
                const qreal r = circle.width() / 2.;
                QPainterPath cuts;

                // the gaps get wider towards the bottom, the bands narrower
                qreal y = circle.top() + r * (stripes >= 4 ? 1.12 : 1.16);
                qreal gap = r * (stripes >= 4 ? 0.05 : 0.085);
                qreal step = r * (stripes >= 4 ? 0.20 : 0.30);

                for (int i = 0; i < stripes && y < circle.bottom(); ++i)
                {
                    cuts.addRect(QRectF(circle.left() - 1., y, circle.width() + 2., gap));
                    y += step;
                    gap *= 1.45;
                    step *= 0.92;
                }
                label = label.subtracted(cuts);
            }
            if (hole)
            {
                const qreal h = circle.width() * 0.05;
                QPainterPath spindle;
                spindle.addEllipse(circle.center(), h, h);
                label = label.subtracted(spindle);
            }
            return label;
        }

        class AppIconEngine
            : public QIconEngine
        {
        public:
            void paint(QPainter* painter, const QRect& rect, QIcon::Mode, QIcon::State) override
            {
                const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.;
                const int pixels = qMax(1, qRound(qMin(rect.width(), rect.height()) * dpr));
                QImage image = Cached(pixels);
                image.setDevicePixelRatio(dpr);
                painter->drawImage(QRectF(rect.topLeft(), QSizeF(pixels / dpr, pixels / dpr)), image);
            }

            QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
            {
                return scaledPixmap(size, mode, state, 1.);
            }

            QPixmap scaledPixmap(const QSize& size, QIcon::Mode, QIcon::State, qreal scale) override
            {
                const int pixels = qMax(1, qRound(qMin(size.width(), size.height()) * scale));
                QPixmap pixmap = QPixmap::fromImage(Cached(pixels));
                pixmap.setDevicePixelRatio(scale);
                return pixmap;
            }

            QSize actualSize(const QSize& size, QIcon::Mode, QIcon::State) override
            {
                return size;
            }

            QList<QSize> availableSizes(QIcon::Mode, QIcon::State) override
            {
                return { QSize(16, 16), QSize(20, 20), QSize(24, 24), QSize(32, 32), QSize(48, 48), QSize(64, 64), QSize(256, 256) };
            }

            QIconEngine* clone() const override
            {
                return new AppIconEngine;
            }

            QString key() const override
            {
                return QStringLiteral("SonoraAppIcon");
            }

            bool isNull() override
            {
                return false;
            }

        private:
            static QImage Cached(int pixels)
            {
                static QHash<int, QImage> cache;
                auto entry = cache.constFind(pixels);

                if (entry == cache.constEnd())
                {
                    entry = cache.insert(pixels, Render(pixels));
                }
                return *entry;
            }
        };

        // one image of an .ico: a 32-bit DIB (bottom-up BGRA + empty AND mask) or a PNG
        QByteArray IcoImageData(const QImage& image)
        {
            const int size = image.width();

            if (size >= 256)
            {
                QByteArray png;
                QBuffer buffer(&png);
                buffer.open(QIODevice::WriteOnly);
                image.save(&buffer, "PNG");
                return png;
            }
            const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
            const int maskStride = ((size + 31) / 32) * 4;

            QByteArray data;
            data.reserve(40 + size * size * 4 + maskStride * size);

            const auto put32 = [&data](quint32 value)
            {
                const quint32 le = qToLittleEndian(value);
                data.append(reinterpret_cast<const char*>(&le), 4);
            };
            const auto put16 = [&data](quint16 value)
            {
                const quint16 le = qToLittleEndian(value);
                data.append(reinterpret_cast<const char*>(&le), 2);
            };
            // BITMAPINFOHEADER (the height counts the color and the mask bitmap)
            put32(40);
            put32(static_cast<quint32>(size));
            put32(static_cast<quint32>(size * 2));
            put16(1);
            put16(32);
            put32(0);
            put32(static_cast<quint32>(size * size * 4 + maskStride * size));
            put32(0);
            put32(0);
            put32(0);
            put32(0);

            for (int y = size - 1; y >= 0; --y)
            {
                const QRgb* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));

                for (int x = 0; x < size; ++x)
                {
                    const QRgb px = line[x];
                    const char bgra[4] = { static_cast<char>(qBlue(px)), static_cast<char>(qGreen(px)),
                        static_cast<char>(qRed(px)), static_cast<char>(qAlpha(px)) };
                    data.append(bgra, 4);
                }
            }
            // the alpha channel decides: the AND mask is all "opaque"
            data.append(QByteArray(maskStride * size, '\0'));
            return data;
        }
    }

    QImage Render(int size)
    {
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);

        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);

        // a vinyl record seen from above, its label a sunset ("Sonora": the desert)
        const bool tiny = size <= 24;
        const bool small = size <= 48;
        const QPointF center(size / 2., size / 2.);
        const qreal radius = tiny ? size / 2. - 0.25 : size * 0.47;
        const QRectF disc(center.x() - radius, center.y() - radius, 2. * radius, 2. * radius);

        QPainterPath body;
        body.addEllipse(disc);

        if (size >= 64)
        {
            gfx::DrawShadow(painter, disc, radius, size * 0.03, QPointF(0., size * 0.012), QColor(0, 0, 0, 70));
        }
        painter.fillPath(body, QColor(0x18, 0x19, 0x1C));

        // the grooves
        if (size >= 48)
        {
            const qreal width = qMax(1., size * 0.006);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(255, 255, 255, 22), width));

            for (const qreal ring : { 0.90, 0.80, 0.70, 0.60 })
            {
                painter.drawEllipse(center, radius * ring, radius * ring);
            }
        }

        // the sheen: two opposite wedges of light
        {
            QConicalGradient sheen(center, 0.);
            const QColor light(255, 255, 255, small ? 44 : 58);
            const QColor none(255, 255, 255, 0);
            constexpr qreal spread = 22. / 360.;

            for (const qreal angle : { 60. / 360., 240. / 360. })
            {
                sheen.setColorAt(angle - spread, none);
                sheen.setColorAt(angle, light);
                sheen.setColorAt(angle + spread, none);
            }
            painter.fillPath(body, sheen);
        }

        // the rim: the record stays visible on a dark taskbar
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0x5A, 0x5C, 0x62, tiny ? 255 : 220), tiny ? 1. : qMax(1., size * 0.012)));
        const qreal inset = (tiny ? 1. : qMax(1., size * 0.012)) / 2.;
        painter.drawEllipse(disc.adjusted(inset, inset, -inset, -inset));

        // the label
        const qreal labelRadius = radius * (tiny ? 0.56 : (small ? 0.50 : 0.44));
        const QRectF label(center.x() - labelRadius, center.y() - labelRadius, 2. * labelRadius, 2. * labelRadius);
        const int stripes = size >= 64 ? 4 : (size >= 40 ? 2 : 0);
        painter.fillPath(LabelPath(label, stripes, size >= 32), SunsetGradient(label));
        painter.end();
        return image;
    }

    void PaintLabel(QPainter& painter, const QRectF& circle)
    {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillPath(LabelPath(circle, 4, false), SunsetGradient(circle));
        painter.restore();
    }

    QIcon Icon()
    {
        return QIcon(new AppIconEngine);
    }

    QImage PlaceholderArt(int size)
    {
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);

        QPainter painter(&image);
        PaintLabel(painter, QRectF(0., 0., size, size));
        painter.end();
        return image;
    }

    bool WriteIco(const QString& path, const QList<int>& sizes)
    {
        std::vector<QByteArray> images;

        for (const int size : sizes)
        {
            images.push_back(IcoImageData(Render(size)));
        }
        QByteArray file;

        const auto put16 = [&file](quint16 value)
        {
            const quint16 le = qToLittleEndian(value);
            file.append(reinterpret_cast<const char*>(&le), 2);
        };
        const auto put32 = [&file](quint32 value)
        {
            const quint32 le = qToLittleEndian(value);
            file.append(reinterpret_cast<const char*>(&le), 4);
        };
        // ICONDIR, then one ICONDIRENTRY per image
        put16(0);
        put16(1);
        put16(static_cast<quint16>(sizes.size()));

        quint32 offset = 6 + 16 * static_cast<quint32>(sizes.size());

        for (int i = 0; i < sizes.size(); ++i)
        {
            const int size = sizes[i];
            file.append(static_cast<char>(size >= 256 ? 0 : size));
            file.append(static_cast<char>(size >= 256 ? 0 : size));
            file.append('\0');
            file.append('\0');
            put16(1);
            put16(32);
            put32(static_cast<quint32>(images[static_cast<size_t>(i)].size()));
            put32(offset);
            offset += static_cast<quint32>(images[static_cast<size_t>(i)].size());
        }
        for (const auto& data : images)
        {
            file.append(data);
        }
        QFile out(path);
        return out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(file) == file.size();
    }
}

#include "ui/Record.h"
#include "ui/AppIcon.h"

#include <QConicalGradient>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace ui
{
    Record::Record(const Proportions& proportions)
        : m_proportions{ proportions }
    {
    }

    void Record::SetArtwork(const QImage& art)
    {
        if (art.cacheKey() == m_art.cacheKey() && art.isNull() == m_art.isNull())
        {
            return;
        }
        m_art = art;
        m_labelValid = false;
    }

    QRectF Record::LabelRect(const QRectF& disc) const
    {
        const qreal diameter = disc.width() * m_proportions.label;
        return QRectF(disc.center().x() - diameter / 2., disc.center().y() - diameter / 2., diameter, diameter);
    }

    void Record::Prepare(const QSizeF& size, qreal dpr)
    {
        const bool sizeChanged = size != m_size || !qFuzzyCompare(dpr, m_dpr);

        if (sizeChanged || m_grooves.isNull())
        {
            m_size = size;
            m_dpr = dpr;
            m_labelValid = false;

            const qreal side = size.width();
            QPixmap grooves(qCeil(side * dpr), qCeil(side * dpr));
            grooves.setDevicePixelRatio(dpr);
            grooves.fill(Qt::transparent);

            QPainter painter(&grooves);
            painter.setRenderHint(QPainter::Antialiasing);

            const QPointF center(side / 2., side / 2.);
            const qreal radius = side / 2.;
            QPainterPath body;
            body.addEllipse(center, radius, radius);
            painter.fillPath(body, QColor(0x14, 0x14, 0x14));

            // the grooves: a fine line every 3 px, the gaps between the tracks a little darker
            const qreal inner = radius * qMax(m_proportions.deadWax, m_proportions.label);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(255, 255, 255, 9), 1.));

            for (qreal r = inner + 2.; r < radius - 2.; r += 3.)
            {
                painter.drawEllipse(center, r, r);
            }
            if (side >= 160.)
            {
                painter.setPen(QPen(QColor(0, 0, 0, 90), 2.));

                for (const qreal gap : { 0.66, 0.79, 0.90 })
                {
                    painter.drawEllipse(center, radius * gap, radius * gap);
                }
            }

            // the light: two opposite wedges which don't turn with the record
            {
                QConicalGradient sheen(center, 0.);
                const QColor light(255, 255, 255, side >= 160. ? 20 : 26);
                const QColor none(255, 255, 255, 0);
                constexpr qreal spread = 24. / 360.;

                for (const qreal angle : { 60. / 360., 240. / 360. })
                {
                    sheen.setColorAt(angle - spread, none);
                    sheen.setColorAt(angle, light);
                    sheen.setColorAt(angle + spread, none);
                }
                painter.fillPath(body, sheen);
            }

            // the dead wax around the label, the edge
            if (m_proportions.deadWax > 0.)
            {
                const qreal r = radius * m_proportions.deadWax;
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(0x0E, 0x0E, 0x0E));
                painter.drawEllipse(center, r, r);
            }
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(255, 255, 255, 16), 1.));
            painter.drawEllipse(center, radius - 0.5, radius - 0.5);
            painter.end();

            m_grooves = grooves;
        }

        if (!m_labelValid)
        {
            const qreal diameter = size.width() * m_proportions.label;
            const int pixels = qMax(1, qCeil(diameter * dpr));
            QPixmap label(pixels, pixels);
            label.setDevicePixelRatio(dpr);
            label.fill(Qt::transparent);

            QPainter painter(&label);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);

            const QRectF circle(0., 0., pixels / dpr, pixels / dpr);

            if (m_art.isNull())
            {
                AppIcon::PaintLabel(painter, circle);
            }
            else
            {
                // the middle of the art, as large as the label
                QPainterPath clip;
                clip.addEllipse(circle);
                painter.setClipPath(clip);

                const int side = qMin(m_art.width(), m_art.height());
                const QRect source((m_art.width() - side) / 2, (m_art.height() - side) / 2, side, side);
                const QImage scaled = m_art.copy(source).scaled(pixels, pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                painter.drawImage(circle, scaled);
                painter.setClipping(false);

                // a fine edge, as printed paper has
                painter.setBrush(Qt::NoBrush);
                painter.setPen(QPen(QColor(0, 0, 0, 60), 1.));
                painter.drawEllipse(circle.adjusted(0.5, 0.5, -0.5, -0.5));
            }
            painter.end();

            m_label = label;
            m_labelValid = true;
        }
    }

    void Record::Paint(QPainter& painter, const QRectF& disc, qreal angle)
    {
        const qreal dpr = painter.device() ? painter.device()->devicePixelRatioF() : 1.;
        Prepare(disc.size(), dpr);

        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(disc.topLeft(), m_grooves);

        const QRectF label = LabelRect(disc);
        painter.translate(label.center());
        painter.rotate(angle);
        painter.drawPixmap(QPointF(-label.width() / 2., -label.height() / 2.), m_label);
        painter.restore();

        // the spindle
        const qreal spindle = disc.width() * m_proportions.spindle / 2.;
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0xC8, 0xC8, 0xC8));
        painter.drawEllipse(disc.center(), spindle, spindle);
        painter.restore();
    }
}

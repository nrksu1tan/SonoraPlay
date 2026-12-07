#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/Graphics.h"

#include <QHash>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPathStroker>
#include <QPixmap>
#include <QPolygonF>
#include <QtMath>

#include <optional>

namespace ui
{
    namespace
    {
        // Builds a glyph at its final size: curves are stroked and combined in device coordinates,
        // so they stay smooth at large sizes.
        class Builder
        {
        public:
            explicit Builder(const QRectF& rect)
            {
                m_scale = (std::min)(rect.width(), rect.height()) / 24.;
                const QPointF origin(rect.center().x() - 12. * m_scale, rect.center().y() - 12. * m_scale);
                m_transform = QTransform::fromTranslate(origin.x(), origin.y()).scale(m_scale, m_scale);
            }

            void Fill(const QPainterPath& path)
            {
                Add(m_transform.map(path));
            }

            void Stroke(const QPainterPath& path, qreal width)
            {
                QPainterPathStroker stroker;
                stroker.setWidth(width * m_scale);
                stroker.setCapStyle(Qt::RoundCap);
                stroker.setJoinStyle(Qt::RoundJoin);
                stroker.setCurveThreshold(0.02);
                Add(stroker.createStroke(m_transform.map(path)));
            }

            // a filled polygon with rounded corners
            void Rounded(const QPolygonF& polygon, qreal roundness)
            {
                QPainterPath path;
                path.addPolygon(polygon);
                path.closeSubpath();
                Fill(path);
                Stroke(path, roundness);
            }

            void Line(const QPointF& a, const QPointF& b, qreal width)
            {
                QPainterPath path(a);
                path.lineTo(b);
                Stroke(path, width);
            }

            void Polyline(std::initializer_list<QPointF> points, qreal width)
            {
                QPainterPath path;
                bool first = true;

                for (const auto& point : points)
                {
                    if (first)
                    {
                        path.moveTo(point);
                        first = false;
                    }
                    else
                    {
                        path.lineTo(point);
                    }
                }
                Stroke(path, width);
            }

            void Circle(const QPointF& center, qreal radius)
            {
                QPainterPath path;
                path.addEllipse(center, radius, radius);
                Fill(path);
            }

            void Ring(const QPointF& center, qreal radius, qreal width)
            {
                QPainterPath path;
                path.addEllipse(center, radius, radius);
                Stroke(path, width);
            }

            void Arc(const QPointF& center, qreal radius, qreal startAngle, qreal sweep, qreal width)
            {
                const QRectF rect(center.x() - radius, center.y() - radius, 2. * radius, 2. * radius);
                QPainterPath path;
                path.arcMoveTo(rect, startAngle);
                path.arcTo(rect, startAngle, sweep);
                Stroke(path, width);
            }

            void RoundedRect(const QRectF& rect, qreal radius)
            {
                QPainterPath path;
                path.addRoundedRect(rect, radius, radius);
                Fill(path);
            }

            void Cut(const QPainterPath& path)
            {
                m_result = m_result.subtracted(m_transform.map(path));
            }

            QPainterPath Result() const
            {
                return m_result;
            }

        private:
            void Add(const QPainterPath& path)
            {
                m_result = m_result.isEmpty() ? path : m_result.united(path);
            }

            QTransform      m_transform;
            qreal           m_scale{ 1. };
            QPainterPath    m_result;
        };

        void BuildTransport(Builder& b, bool next)
        {
            // triangle and bar; "previous" is the mirror image
            const auto x = [next](qreal v) { return next ? v : 24. - v; };

            b.Rounded(QPolygonF({ QPointF(x(5.4), 6.2), QPointF(x(5.4), 17.8), QPointF(x(14.8), 12.) }), 2.2);
            b.RoundedRect(QRectF(next ? 16.4 : 24. - 16.4 - 2.7, 5.4, 2.7, 13.2), 1.35);
        }

        void BuildSpeaker(Builder& b, int waves)
        {
            b.Rounded(QPolygonF({ QPointF(3.6, 9.3), QPointF(6.9, 9.3), QPointF(11.2, 5.4), QPointF(11.2, 18.6),
                QPointF(6.9, 14.7), QPointF(3.6, 14.7) }), 1.5);

            if (waves >= 1)
            {
                b.Arc(QPointF(11.4, 12.), 4.1, -44., 88., 1.9);
            }
            if (waves >= 2)
            {
                b.Arc(QPointF(11.4, 12.), 7.7, -48., 96., 1.9);
            }
        }

        QPainterPath BuildPath(Glyph glyph, const QRectF& rect)
        {
            Builder b(rect);

            switch (glyph)
            {
            case Glyph::Play:
                b.Rounded(QPolygonF({ QPointF(8.2, 5.7), QPointF(8.2, 18.3), QPointF(18.7, 12.) }), 3.);
                break;

            case Glyph::Pause:
                b.RoundedRect(QRectF(6.4, 5., 4.3, 14.), 1.7);
                b.RoundedRect(QRectF(13.3, 5., 4.3, 14.), 1.7);
                break;

            case Glyph::Next:
                BuildTransport(b, true);
                break;

            case Glyph::Previous:
                BuildTransport(b, false);
                break;

            case Glyph::VolumeLow:
                BuildSpeaker(b, 1);
                break;

            case Glyph::VolumeHigh:
                BuildSpeaker(b, 2);
                break;

            case Glyph::Ellipsis:
                b.Circle(QPointF(5.6, 12.), 1.9);
                b.Circle(QPointF(12., 12.), 1.9);
                b.Circle(QPointF(18.4, 12.), 1.9);
                break;

            case Glyph::Gear:
            {
                QPolygonF teeth;

                for (int i = 0; i < 8; ++i)
                {
                    const qreal a = i * 45.;
                    const auto point = [](qreal angle, qreal radius)
                    {
                        const qreal r = qDegreesToRadians(angle);
                        return QPointF(12. + radius * qCos(r), 12. - radius * qSin(r));
                    };
                    teeth << point(a - 17., 7.3) << point(a - 10., 9.5) << point(a + 10., 9.5) << point(a + 17., 7.3);
                }
                b.Rounded(teeth, 1.3);

                QPainterPath hole;
                hole.addEllipse(QPointF(12., 12.), 3.1, 3.1);
                b.Cut(hole);
            }
            break;

            case Glyph::Sliders:
            {
                // three tracks with knobs (the tracks pause around the knobs)
                const qreal knobs[] = { 15.2, 8.6, 13.2 };
                const qreal rows[] = { 6.6, 12., 17.4 };

                for (int i = 0; i < 3; ++i)
                {
                    const qreal y = rows[i];
                    const qreal k = knobs[i];

                    b.Line(QPointF(4., y), QPointF(k - 3.7, y), 1.7);
                    b.Line(QPointF(k + 3.7, y), QPointF(20., y), 1.7);
                    b.Ring(QPointF(k, y), 2.2, 1.7);
                }
            }
            break;

            case Glyph::Info:
                b.Ring(QPointF(12., 12.), 8.9, 1.7);
                b.Circle(QPointF(12., 7.9), 1.25);
                b.Line(QPointF(12., 11.), QPointF(12., 16.6), 2.);
                break;

            case Glyph::Power:
                b.Arc(QPointF(12., 12.8), 7.6, 128., 284., 1.9);
                b.Line(QPointF(12., 3.6), QPointF(12., 11.), 1.9);
                break;

            case Glyph::MinimizeToTray:
                b.Line(QPointF(12., 4.4), QPointF(12., 14.), 1.9);
                b.Polyline({ QPointF(8.1, 10.3), QPointF(12., 14.2), QPointF(15.9, 10.3) }, 1.9);
                b.Line(QPointF(5., 19.2), QPointF(19., 19.2), 1.9);
                break;

            case Glyph::Update:
            {
                // clockwise arrow: the gap is at the top, the head points into it
                b.Arc(QPointF(12., 12.6), 7.4, 72., -292., 1.9);

                const qreal angle = qDegreesToRadians(140.);
                const QPointF end(12. + 7.4 * qCos(angle), 12.6 - 7.4 * qSin(angle));
                const QPointF dir(qSin(angle), qCos(angle));
                const QPointF normal(-dir.y(), dir.x());

                b.Rounded(QPolygonF({ end + 2.6 * dir, end - 1.2 * dir + 2.5 * normal, end - 1.2 * dir - 2.5 * normal }), 1.1);
            }
            break;

            case Glyph::Check:
                b.Polyline({ QPointF(5.2, 12.6), QPointF(9.8, 17.1), QPointF(18.8, 7.3) }, 2.2);
                break;

            case Glyph::ChevronRight:
                b.Polyline({ QPointF(9.4, 5.8), QPointF(15.6, 12.), QPointF(9.4, 18.2) }, 2.);
                break;

            case Glyph::ChevronDown:
                b.Polyline({ QPointF(5.8, 9.2), QPointF(12., 15.2), QPointF(18.2, 9.2) }, 2.);
                break;

            case Glyph::ChevronUpDown:
                b.Polyline({ QPointF(7.8, 9.8), QPointF(12., 5.7), QPointF(16.2, 9.8) }, 1.9);
                b.Polyline({ QPointF(7.8, 14.2), QPointF(12., 18.3), QPointF(16.2, 14.2) }, 1.9);
                break;

            case Glyph::Window:
            {
                QPainterPath frame;
                frame.addRoundedRect(QRectF(3.4, 5., 17.2, 14.), 3., 3.);
                b.Stroke(frame, 1.7);
                b.Line(QPointF(3.6, 9.3), QPointF(20.4, 9.3), 1.5);
            }
            break;

            case Glyph::Warning:
            {
                QPainterPath triangle;
                triangle.addPolygon(QPolygonF({ QPointF(12., 3.8), QPointF(21., 19.6), QPointF(3., 19.6) }));
                triangle.closeSubpath();
                b.Stroke(triangle, 1.8);
                b.Line(QPointF(12., 9.4), QPointF(12., 13.6), 2.);
                b.Circle(QPointF(12., 16.6), 1.2);
            }
            break;

            case Glyph::Exclamation:
                b.Line(QPointF(12., 5.6), QPointF(12., 13.4), 2.8);
                b.Circle(QPointF(12., 18.), 1.7);
                break;

            case Glyph::InfoLetter:
                b.Circle(QPointF(12., 6.2), 1.7);
                b.Line(QPointF(12., 10.6), QPointF(12., 18.2), 2.8);
                break;

            case Glyph::Cross:
                b.Line(QPointF(7.2, 7.2), QPointF(16.8, 16.8), 2.5);
                b.Line(QPointF(16.8, 7.2), QPointF(7.2, 16.8), 2.5);
                break;

            case Glyph::Question:
            {
                QPainterPath hook(QPointF(8.6, 9.));
                hook.cubicTo(QPointF(8.6, 6.8), QPointF(10.2, 5.3), QPointF(12.1, 5.3));
                hook.cubicTo(QPointF(14.1, 5.3), QPointF(15.5, 6.7), QPointF(15.5, 8.6));
                hook.cubicTo(QPointF(15.5, 10.3), QPointF(14.4, 11.1), QPointF(13.3, 11.8));
                hook.cubicTo(QPointF(12.4, 12.4), QPointF(12., 13.), QPointF(12., 14.1));
                b.Stroke(hook, 2.5);
                b.Circle(QPointF(12., 18.2), 1.6);
            }
            break;

            case Glyph::Equalizer:
                // three vertical tracks with a knob (as a short bar) each
                b.Line(QPointF(5., 20.), QPointF(5., 14.), 1.6);
                b.Line(QPointF(5., 10.), QPointF(5., 4.), 1.6);
                b.Line(QPointF(12., 20.), QPointF(12., 12.), 1.6);
                b.Line(QPointF(12., 8.), QPointF(12., 4.), 1.6);
                b.Line(QPointF(19., 20.), QPointF(19., 16.), 1.6);
                b.Line(QPointF(19., 12.), QPointF(19., 4.), 1.6);
                b.Line(QPointF(3., 14.), QPointF(7., 14.), 1.6);
                b.Line(QPointF(10., 8.), QPointF(14., 8.), 1.6);
                b.Line(QPointF(17., 16.), QPointF(21., 16.), 1.6);
                break;

            case Glyph::MiniPlayer:
            {
                QPainterPath frame;
                frame.addRoundedRect(QRectF(3., 4., 18., 16.), 2., 2.);
                b.Stroke(frame, 1.6);
                b.RoundedRect(QRectF(11., 12., 8., 6.), 1.);
            }
            break;

            case Glyph::Expand:
                b.Polyline({ QPointF(14., 4.), QPointF(20., 4.), QPointF(20., 10.) }, 1.8);
                b.Line(QPointF(20., 4.), QPointF(13., 11.), 1.8);
                b.Polyline({ QPointF(10., 20.), QPointF(4., 20.), QPointF(4., 14.) }, 1.8);
                b.Line(QPointF(4., 20.), QPointF(11., 13.), 1.8);
                break;

            case Glyph::Broadcast:
                b.Ring(QPointF(12., 12.), 1.8, 1.6);
                b.Arc(QPointF(12., 12.), 5.2, -45., 90., 1.6);
                b.Arc(QPointF(12., 12.), 5.2, 135., 90., 1.6);
                b.Arc(QPointF(12., 12.), 9.2, -45., 90., 1.6);
                b.Arc(QPointF(12., 12.), 9.2, 135., 90., 1.6);
                break;

            case Glyph::Speaker:
            {
                QPainterPath body;
                body.addPolygon(QPolygonF({ QPointF(4., 9.5), QPointF(7., 9.5), QPointF(11.5, 6.), QPointF(11.5, 18.),
                    QPointF(7., 14.5), QPointF(4., 14.5) }));
                body.closeSubpath();
                b.Stroke(body, 1.6);
                b.Arc(QPointF(13., 12.), 3.9, -45., 90., 1.6);
                b.Arc(QPointF(12.2, 12.), 7.6, -48., 96., 1.6);
            }
            break;

            case Glyph::PlayCircle:
            {
                b.Ring(QPointF(12., 12.), 8.5, 1.6);
                QPainterPath triangle;
                triangle.addPolygon(QPolygonF({ QPointF(10., 8.8), QPointF(10., 15.2), QPointF(15., 12.) }));
                triangle.closeSubpath();
                b.Stroke(triangle, 1.6);
            }
            break;

            case Glyph::Monitor:
            {
                QPainterPath screen;
                screen.addRoundedRect(QRectF(2.5, 4.5, 19., 12.), 1.5, 1.5);
                b.Stroke(screen, 1.6);
                b.Line(QPointF(9., 20.), QPointF(15., 20.), 1.6);
                b.Line(QPointF(12., 16.5), QPointF(12., 20.), 1.6);
            }
            break;

            case Glyph::InfoCircle:
                b.Ring(QPointF(12., 12.), 8.5, 1.6);
                b.Line(QPointF(12., 11.), QPointF(12., 16.5), 1.6);
                b.Circle(QPointF(12., 7.9), 1.05);
                break;

            case Glyph::Search:
                b.Ring(QPointF(10.5, 10.5), 6.5, 2.);
                b.Line(QPointF(15.5, 15.5), QPointF(20., 20.), 2.);
                break;

            case Glyph::Eye:
            {
                QPainterPath eye(QPointF(2.5, 12.));
                eye.cubicTo(QPointF(5., 7.6), QPointF(8.4, 5.5), QPointF(12., 5.5));
                eye.cubicTo(QPointF(15.6, 5.5), QPointF(19., 7.6), QPointF(21.5, 12.));
                eye.cubicTo(QPointF(19., 16.4), QPointF(15.6, 18.5), QPointF(12., 18.5));
                eye.cubicTo(QPointF(8.4, 18.5), QPointF(5., 16.4), QPointF(2.5, 12.));
                b.Stroke(eye, 1.6);
                b.Ring(QPointF(12., 12.), 3., 1.6);
            }
            break;

            case Glyph::Waveform:
            {
                const qreal heights[] = { 6.2, 11.4, 15.4, 9.6, 5.4 };

                for (int i = 0; i < 5; ++i)
                {
                    const qreal cx = 4.4 + i * 3.8;
                    const qreal h = heights[i];
                    b.RoundedRect(QRectF(cx - 1.25, 12. - h / 2., 2.5, h), 1.25);
                }
            }
            break;
            }
            return b.Result();
        }

        class GlyphIconEngine
            : public QIconEngine
        {
        public:
            GlyphIconEngine(Glyph glyph, std::function<QColor()> color, std::optional<QColor> badge)
                : m_glyph{ glyph }
                , m_color{ std::move(color) }
                , m_badge{ badge }
            {
            }

            void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State) override
            {
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);

                if (m_badge)
                {
                    QColor background = *m_badge;

                    if (mode == QIcon::Disabled)
                    {
                        background.setAlphaF(background.alphaF() * 0.4f);
                    }
                    const QRectF circle = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(background);
                    painter->drawEllipse(circle);

                    const qreal inset = circle.width() * 0.2;
                    Icons::Paint(*painter, m_glyph, circle.adjusted(inset, inset, -inset, -inset), Qt::white);
                }
                else
                {
                    QColor color = m_color ? m_color() : Theme::Instance().GetColors().text;

                    if (mode == QIcon::Disabled)
                    {
                        color.setAlphaF(color.alphaF() * 0.38f);
                    }
                    Icons::Paint(*painter, m_glyph, QRectF(rect), color);
                }
                painter->restore();
            }

            QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
            {
                return scaledPixmap(size, mode, state, 1.);
            }

            QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override
            {
                QImage image(size * scale, QImage::Format_ARGB32_Premultiplied);
                image.fill(Qt::transparent);
                image.setDevicePixelRatio(scale);

                QPainter painter(&image);
                paint(&painter, QRect(QPoint(0, 0), size), mode, state);
                painter.end();

                return QPixmap::fromImage(image);
            }

            QSize actualSize(const QSize& size, QIcon::Mode, QIcon::State) override
            {
                return size;
            }

            QIconEngine* clone() const override
            {
                return new GlyphIconEngine(m_glyph, m_color, m_badge);
            }

            QString key() const override
            {
                return QStringLiteral("SonoraGlyph");
            }

            bool isNull() override
            {
                return false;
            }

        private:
            const Glyph                     m_glyph;
            const std::function<QColor()>   m_color;
            const std::optional<QColor>     m_badge;
        };
    }

    namespace Icons
    {
        QPainterPath Path(Glyph glyph, const QRectF& rect)
        {
            // building a glyph combines paths: cache it by its size, it's moved to the rect afterwards
            static QHash<quint64, QPainterPath> cache;

            const int w = qRound(rect.width() * 16.);
            const int h = qRound(rect.height() * 16.);
            const quint64 key = (static_cast<quint64>(glyph) << 48) | (static_cast<quint64>(w & 0xffffff) << 24) | static_cast<quint64>(h & 0xffffff);

            auto entry = cache.constFind(key);

            if (entry == cache.constEnd())
            {
                if (cache.size() > 512)
                {
                    cache.clear();
                }
                entry = cache.insert(key, BuildPath(glyph, QRectF(0., 0., w / 16., h / 16.)));
            }
            return entry->translated(rect.topLeft());
        }

        void Paint(QPainter& painter, Glyph glyph, const QRectF& rect, const QColor& color)
        {
            const bool antialiasing = painter.testRenderHint(QPainter::Antialiasing);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.fillPath(Path(glyph, rect), color);
            painter.setRenderHint(QPainter::Antialiasing, antialiasing);
        }

        QIcon Icon(Glyph glyph, std::function<QColor()> color)
        {
            return QIcon(new GlyphIconEngine(glyph, std::move(color), std::nullopt));
        }

        QIcon BadgeIcon(Glyph glyph, const QColor& background)
        {
            return QIcon(new GlyphIconEngine(glyph, {}, background));
        }
    }
}

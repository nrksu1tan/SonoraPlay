#pragma once

#include <QImage>
#include <QPixmap>
#include <QRectF>

class QPainter;

//
// A vinyl record seen from above: the grooves, the label with the album art (or our sunset) and the spindle.
// Only the label turns: the grooves look the same at any angle, the light on them doesn't move.
// The parts are cached as pixmaps, so drawing a turning record costs little. GUI thread only.
//
namespace ui
{
    class Record
    {
    public:
        struct Proportions
        {
            qreal label;        // diameter of the label, relative to the record
            qreal deadWax;      // the dark ring around the label (0: none)
            qreal spindle;      // the spindle in the center
        };

        // the record of the main window, the small one of the mini player
        static constexpr Proportions Large{ 124. / 360., 150. / 360., 8. / 360. };
        static constexpr Proportions Small{ 24. / 56., 0., 4. / 56. };

        explicit Record(const Proportions& proportions);

        // the album art (null: the sunset label)
        void SetArtwork(const QImage& art);

        // paints the record into the circle (the label turned by angle degrees, clockwise)
        void Paint(QPainter& painter, const QRectF& disc, qreal angle);

        // the part which changes when the record turns
        QRectF LabelRect(const QRectF& disc) const;

    private:
        void Prepare(const QSizeF& size, qreal dpr);

        const Proportions   m_proportions;
        QImage              m_art;
        QPixmap             m_grooves;
        QPixmap             m_label;
        QSizeF              m_size;
        qreal               m_dpr{ 0. };
        bool                m_labelValid{ false };
    };
}

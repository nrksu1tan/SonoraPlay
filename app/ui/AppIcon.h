#pragma once

#include <QIcon>
#include <QImage>
#include <QList>
#include <QRectF>
#include <QString>

//
// The Sonora Play icon: a vinyl record seen from above, its label a sunset over the horizon ("Sonora": the desert).
// Drawn in code, so every size is crisp; the small sizes (tray) get a simplified label.
//
namespace ui::AppIcon
{
    // the icon at size x size pixels
    QImage Render(int size);

    // window and tray icon: rendered for the requested size and DPI
    QIcon Icon();

    // the label of the record shown while there is no album art: a round sunset filling size x size pixels
    QImage PlaceholderArt(int size);

    // paints that label into a circle
    void PaintLabel(class QPainter& painter, const QRectF& circle);

    // writes a multi-size .ico (32-bit; 256 px as PNG)
    bool WriteIco(const QString& path, const QList<int>& sizes);
}

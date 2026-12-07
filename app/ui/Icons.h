#pragma once

#include <QColor>
#include <QIcon>
#include <QPainterPath>
#include <QRectF>

#include <functional>

class QPainter;

//
// The glyphs of Sonora Play, drawn as vector paths: crisp at every size and DPI, colored by the theme.
// (Our own drawings: no Apple symbols.)
//
namespace ui
{
    enum class Glyph
    {
        Play,
        Pause,
        Next,
        Previous,
        VolumeLow,
        VolumeHigh,
        Ellipsis,
        Gear,
        Sliders,
        Info,
        Power,
        MinimizeToTray,
        Update,
        Check,
        ChevronRight,
        ChevronDown,
        ChevronUpDown,
        Window,
        Warning,
        Exclamation,
        InfoLetter,
        Cross,
        Question,
        Waveform,

        // outlined (Windows 11 style): the settings sections and the buttons of the main window
        Equalizer,
        MiniPlayer,
        Expand,
        Broadcast,
        Speaker,
        PlayCircle,
        Monitor,
        InfoCircle,
        Search,
        Eye,
    };

    namespace Icons
    {
        // the glyph as a fillable path, fitted into rect (designed on a 24 x 24 grid)
        QPainterPath Path(Glyph glyph, const QRectF& rect);

        void Paint(QPainter& painter, Glyph glyph, const QRectF& rect, const QColor& color);

        // A QIcon which paints the glyph at any size/DPI. The color is asked for each time it's painted,
        // so the icon follows theme changes (default: the primary text color of the theme).
        QIcon Icon(Glyph glyph, std::function<QColor()> color = {});

        // a white glyph on a colored circle (message boxes)
        QIcon BadgeIcon(Glyph glyph, const QColor& background);
    }
}

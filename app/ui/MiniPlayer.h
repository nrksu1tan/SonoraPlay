#pragma once

#include <QImage>
#include <QPointer>
#include <QWidget>

#include <optional>

#include "ui/Controls.h"

class QMenu;
class QPropertyAnimation;

//
// The mini player: a small window in a corner of the screen, above all other windows. The album art (if any),
// the track, previous / play-pause / next and a button back to the main window, the progress as a line.
// It can be dragged: let go, it snaps into the nearest corner. GUI thread only.
//
namespace ui
{
    enum class ScreenCorner
    {
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight
    };

    class MiniCover;

    class MiniPlayer
        : public QWidget
    {
        Q_OBJECT

    public:
        MiniPlayer();

        // the corner of the work area (the screen of anchor, if given)
        void SetCorner(ScreenCorner corner, QWidget* anchor = nullptr);
        ScreenCorner Corner() const noexcept;

        // moves it into its corner (e.g. after a change of the screens)
        void PlaceInCorner(bool animate);

        void SetTrack(const QString& title, const QString& subtitle);
        void SetArtwork(const QImage& art);
        bool HasArtwork() const noexcept;
        void SetProgress(std::optional<qreal> progress);
        void SetPlaying(bool playing);
        void SetSession(bool active);
        void SetRemoteControlAvailable(bool available);

        // where it goes in a work area (the shadow around it is outside), the corner nearest to a point
        static QPoint CornerPosition(const QRect& workArea, ScreenCorner corner);
        static ScreenCorner NearestCorner(const QRect& workArea, const QPoint& center);

        // the texts of the context menu and the tooltip of the button to the main window
        void SetTexts(const QString& open, const QString& hide);

        GlyphButton* PreviousButton() const noexcept;
        GlyphButton* PlayPauseButton() const noexcept;
        GlyphButton* NextButton() const noexcept;
        GlyphButton* OpenButton() const noexcept;

        QSize sizeHint() const override;

    signals:
        void OpenRequested();
        void HideRequested();
        void CornerChanged(ui::ScreenCorner corner);

    protected:
        void paintEvent(QPaintEvent* event) override;
        void mousePressEvent(QMouseEvent* event) override;
        void mouseMoveEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void mouseDoubleClickEvent(QMouseEvent* event) override;
        void contextMenuEvent(QContextMenuEvent* event) override;

    private:
        QPoint CornerPosition(ScreenCorner corner) const;
        QRect WorkArea() const;
        void ApplyColors();

        ScreenCorner            m_corner{ ScreenCorner::BottomRight };
        QPointer<QWidget>       m_anchor;
        std::optional<qreal>    m_progress;
        bool                    m_session{ false };
        bool                    m_playing{ false };
        QString                 m_openText;
        QString                 m_hideText;

        bool                    m_pressed{ false };
        bool                    m_dragging{ false };
        QPoint                  m_pressOffset;
        QPoint                  m_pressGlobal;
        QPropertyAnimation*     m_moveAnimation;

        MiniCover*              m_cover;
        ElidedLabel*            m_title;
        ElidedLabel*            m_subtitle;
        GlyphButton*            m_previousTrack;
        GlyphButton*            m_playPause;
        GlyphButton*            m_nextTrack;
        QWidget*                m_divider;
        GlyphButton*            m_open;
    };
}

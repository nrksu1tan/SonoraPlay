#pragma once

#include <QPointer>
#include <QWidget>

#include <optional>

#include "ui/Controls.h"

class QLabel;
class QPushButton;

//
// The banner of an update: a small window in the bottom right corner of the screen, above all other windows,
// which doesn't take the focus. "Sonora Play 1.3.0 is out" with Update, Remind me later and Skip this version;
// then the download (a progress line), and "installs as soon as the music stops". GUI thread only.
//
namespace ui
{
    class UpdateBanner
        : public QWidget
    {
        Q_OBJECT

    public:
        enum class Mode
        {
            Offer,          // Update, Remind me later, Skip this version
            Downloading,    // a progress line
            Waiting,        // downloaded: installs when nothing plays (Install now)
            Message         // just a text (installing, an error)
        };

        UpdateBanner();

        // the texts of the buttons and links (once)
        void SetButtonTexts(const QString& update, const QString& later, const QString& skip, const QString& installNow,
            const QString& notes, const QString& close);

        void SetMode(Mode mode, const QString& title, const QString& text);
        Mode GetMode() const noexcept;

        // the download, 0..1 (nullopt: unknown)
        void SetProgress(std::optional<qreal> progress);

        // the bottom right corner of the work area of the anchor's screen (the primary screen without one),
        // above the rectangle to avoid (the mini player), if it's in that corner
        void Place(QWidget* anchor, const QRect& avoid = {});

        // where the banner goes in a work area: its content keeps a gap to the edges; above "avoid" if they overlap
        static QPoint PositionIn(const QRect& workArea, const QSize& size, const QRect& avoid);

        QPushButton* UpdateButton() const noexcept;
        QPushButton* LaterButton() const noexcept;
        QPushButton* SkipButton() const noexcept;
        QPushButton* InstallNowButton() const noexcept;

    signals:
        void UpdateClicked();
        void LaterClicked();
        void SkipClicked();
        void InstallNowClicked();
        void NotesClicked();

    protected:
        void paintEvent(QPaintEvent* event) override;

    private:
        void ApplyColors();
        void Relayout();

        Mode                m_mode{ Mode::Offer };
        QLabel*             m_icon;
        QLabel*             m_title;
        QLabel*             m_text;
        QLabel*             m_notes;
        GlyphButton*        m_close;
        LevelBar*           m_progress;
        QWidget*            m_buttons;
        QPushButton*        m_update;
        QPushButton*        m_later;
        QPushButton*        m_skip;
        QPushButton*        m_installNow;
    };
}

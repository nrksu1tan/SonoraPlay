#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QWidget>

#include <optional>

#include "ui/Controls.h"
#include "ui/Record.h"

class QLabel;
class QPushButton;
class QTimer;
class QVariantAnimation;

//
// The main window's content: a turntable on the left (the record with the album art on its label, the tone arm
// which follows the progress of the track), the track and the controls on the right, and below them the buttons
// for the sound, the settings and the mini player.
// It only shows what it's told: MainDlg feeds it. GUI thread only.
//
namespace ui
{
    class ProgressStrip;

    class TurntableView
        : public QWidget
    {
        Q_OBJECT

    public:
        enum class Status
        {
            Starting,
            Ready,
            Connected,
            Playing,
            Error
        };

        explicit TurntableView(QWidget* parent = nullptr);

        // the line at the top: a colored dot, e.g. "Connected: iPhone", and the protocol on the right
        // ("AirPlay 2 · one app", with a tooltip which explains it)
        void SetStatus(Status status, const QString& text);
        void SetProtocol(const QString& protocol, const QString& toolTip = {});

        // without a sender: a title and a hint (how to connect)
        void SetIdleTexts(const QString& title, const QString& hint);

        // a sender is connected (shows the track and the progress)
        void SetSession(bool active);
        bool HasSession() const noexcept;

        void SetTrack(const QString& title, const QString& artist, const QString& album);

        // the album art on the record's label (null: our sunset)
        void SetArtwork(const QImage& art);

        // playback position (seconds); the elapsed time is shown left, the remaining label right
        void SetProgress(int currentSeconds, int totalSeconds, const QString& elapsedText);

        // the label on the right below the progress (remaining/total time): reparented and styled by the view
        void SetRemainingLabel(QLabel* label);

        void SetPlaying(bool playing);

        // the record turns while playing (the setting "Spin the record")
        void SetSpinEnabled(bool enabled);

        // starts or stops the turning record (e.g. when the window is minimized or restored)
        void RefreshAnimation();

        // the sender can be controlled (otherwise the transport and the volume are disabled)
        void SetRemoteControlAvailable(bool available);

        // the volume of the sender 0..1, if known
        void SetVolume(std::optional<qreal> level);

        // the technical line below the track (empty: hidden); details: its tooltip
        void SetCaption(const QString& caption, const QString& details);

        // names for screen readers
        void SetAccessibleTexts(const QString& progress, const QString& volume, const QString& record);

        // the texts of the buttons below the controls
        void SetButtonTexts(const QString& sound, const QString& settings, const QString& miniPlayer);

        GlyphButton* PreviousButton() const noexcept;
        GlyphButton* PlayPauseButton() const noexcept;
        GlyphButton* NextButton() const noexcept;
        QPushButton* SoundButton() const noexcept;
        QPushButton* SettingsButton() const noexcept;
        QPushButton* MiniPlayerButton() const noexcept;

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    signals:
        // the user has moved the volume slider (0..1)
        void VolumeRequested(qreal level);

    protected:
        void paintEvent(QPaintEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void showEvent(QShowEvent* event) override;
        void hideEvent(QHideEvent* event) override;
        void changeEvent(QEvent* event) override;

    private:
        struct Deck
        {
            qreal   scale{ 1. };
            QPointF origin;         // top left of the 500 x 432 deck (design units)
            QRectF  mat;
            QRectF  disc;
            QPointF pivot;
            QRectF  deck;
        };

        Deck ComputeDeck() const;
        int MinimumPanelSize() const;
        void LayoutPanel();
        void ApplyColors();
        void UpdateTexts();
        void UpdateSpin();
        void UpdateArm(bool animate);
        void PaintArm(class QPainter& painter, const Deck& deck) const;

        Record                  m_record{ Record::Large };
        qreal                   m_angle{ 0. };              // of the label
        QTimer*                 m_spinTimer;
        QElapsedTimer           m_spinClock;
        qreal                   m_armAngle{ 0. };           // 0: at rest, 19..33: over the record
        QVariantAnimation*      m_armAnimation;
        QString                 m_recordName;

        Status                  m_status{ Status::Starting };
        bool                    m_session{ false };
        bool                    m_playing{ false };
        bool                    m_spinEnabled{ true };
        bool                    m_remote{ false };
        int                     m_current{ 0 };
        int                     m_total{ 0 };
        bool                    m_volumeDragged{ false };
        QElapsedTimer           m_volumeRequested;          // the sender takes a while to follow

        QString                 m_idleTitle;
        QString                 m_idleHint;
        QString                 m_title;
        QString                 m_artist;
        QString                 m_album;

        QWidget*                m_panel;
        QWidget*                m_statusDot;
        QLabel*                 m_statusText;
        QLabel*                 m_protocol;
        ElidedLabel*            m_titleLabel;
        ElidedLabel*            m_artistLabel;
        QLabel*                 m_hintLabel;
        ElidedLabel*            m_albumLabel;
        ElidedLabel*            m_caption;
        ProgressStrip*          m_progress;
        QWidget*                m_timesRow;
        QLabel*                 m_elapsed;
        QPointer<QLabel>        m_remaining;
        GlyphButton*            m_previousTrack;
        GlyphButton*            m_playPause;
        GlyphButton*            m_nextTrack;
        QLabel*                 m_volumeIcon;
        Slider*                 m_volume;
        QLabel*                 m_volumeValue;
        QPushButton*            m_sound;
        QPushButton*            m_settings;
        QPushButton*            m_miniPlayer;
    };
}

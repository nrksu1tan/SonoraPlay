#include "ui/TurntableView.h"
#include "ui/Graphics.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPushButton>
#include <QTimer>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace ui
{
    namespace
    {
        // the deck in design units: 500 x 432, the panel starts at 512
        constexpr qreal DeckWidth = 500.;
        constexpr qreal DeckHeight = 432.;
        constexpr qreal PanelLeft = 512.;
        constexpr int PanelRightMargin = 32;
        constexpr int PanelTopMargin = 28;
        constexpr int PanelBottomMargin = 20;
        constexpr int MinimumPanelWidth = 380;

        constexpr qreal SpinDegreesPerSecond = 200.;   // 33 1/3 rpm
        constexpr qreal ArmStart = 19.;                 // the first groove
        constexpr qreal ArmTravel = 14.;                // to the last one

        void SetTextColor(QWidget* widget, const QColor& color)
        {
            QPalette p = widget->palette();
            p.setColor(QPalette::Active, QPalette::WindowText, color);
            p.setColor(QPalette::Inactive, QPalette::WindowText, color);
            p.setColor(QPalette::Disabled, QPalette::WindowText, Palette().textTertiary);
            widget->setPalette(p);
        }

        QFont FontOf(TextStyle style, int pixelSize = 0, QFont::Weight weight = QFont::Normal, bool tabular = false)
        {
            QFont font = Theme::Font(style);

            if (pixelSize > 0)
            {
                font.setPixelSize(pixelSize);
                font.setWeight(weight);
            }
            if (tabular)
            {
                font.setFeature(QFont::Tag("tnum"), 1);
            }
            return font;
        }

        // the colored dot of the status line
        class StatusDot
            : public QWidget
        {
        public:
            explicit StatusDot(QWidget* parent)
                : QWidget(parent)
            {
                setFixedSize(8, 8);
            }

            void SetColor(const QColor& color)
            {
                m_color = color;
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(m_color);
                painter.drawEllipse(QRectF(rect()));
            }

        private:
            QColor m_color;
        };
    }

    //
    // the progress of the track: a thin bar with a dot (it can't be moved: AirPlay has no seeking)
    //
    class ProgressStrip
        : public QWidget
    {
    public:
        explicit ProgressStrip(QWidget* parent)
            : QWidget(parent)
        {
            setFixedHeight(16);
            setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        }

        void SetValue(std::optional<qreal> value)
        {
            if (value != m_value)
            {
                m_value = value;
                update();
            }
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);

            const Colors& c = Palette();
            const bool hc = Theme::Instance().IsHighContrast();
            constexpr qreal knob = 14.;
            const QRectF track(knob / 2., height() / 2. - 2., width() - knob, 4.);

            painter.setPen(Qt::NoPen);
            painter.setBrush(hc ? palette().color(QPalette::Disabled, QPalette::WindowText) : c.toggleOff);
            painter.drawRoundedRect(track, 2., 2.);

            if (m_value)
            {
                const qreal x = track.left() + std::clamp(*m_value, 0., 1.) * track.width();
                const QColor fill = hc ? palette().color(QPalette::WindowText) : c.text;
                painter.setBrush(fill);
                painter.drawRoundedRect(QRectF(track.left(), track.top(), x - track.left(), track.height()), 2., 2.);
                painter.drawEllipse(QRectF(x - knob / 2., height() / 2. - knob / 2., knob, knob));
            }
        }

    private:
        std::optional<qreal> m_value;
    };

    TurntableView::TurntableView(QWidget* parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_OpaquePaintEvent);

        m_spinTimer = new QTimer(this);
        m_spinTimer->setTimerType(Qt::PreciseTimer);
        m_spinTimer->setInterval(16);
        connect(m_spinTimer, &QTimer::timeout, this, [this]()
            {
                const qreal seconds = m_spinClock.restart() / 1000.;
                m_angle = std::fmod(m_angle + SpinDegreesPerSecond * std::min(seconds, 0.1), 360.);
                const Deck deck = ComputeDeck();
                update(m_record.LabelRect(deck.disc).adjusted(-2., -2., 2., 2.).toAlignedRect());
            });

        m_armAnimation = new QVariantAnimation(this);
        m_armAnimation->setEasingCurve(QEasingCurve::InOutCubic);
        m_armAnimation->setDuration(900);
        connect(m_armAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant& value)
            {
                m_armAngle = value.toReal();
                update(ComputeDeck().deck.toAlignedRect());
            });

        //
        // the panel on the right
        //
        m_panel = new QWidget(this);
        auto* layout = new QVBoxLayout(m_panel);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        // status: dot, text, protocol
        {
            auto* row = new QHBoxLayout;
            row->setSpacing(8);
            m_statusDot = new StatusDot(m_panel);
            row->addWidget(m_statusDot, 0, Qt::AlignVCenter);
            m_statusText = new QLabel(m_panel);
            m_statusText->setFont(FontOf(TextStyle::Callout));
            row->addWidget(m_statusText, 1);
            m_protocol = new QLabel(m_panel);
            m_protocol->setFont(FontOf(TextStyle::Callout));
            row->addWidget(m_protocol);
            layout->addLayout(row);
        }
        layout->addSpacing(28);

        // the track
        m_titleLabel = new ElidedLabel(m_panel);
        m_titleLabel->setFont(FontOf(TextStyle::LargeTitle));
        layout->addWidget(m_titleLabel);

        m_artistLabel = new ElidedLabel(m_panel);
        m_artistLabel->setFont(FontOf(TextStyle::Body, 17));
        layout->addWidget(m_artistLabel);

        // without a sender: how to connect (wrapped)
        m_hintLabel = new QLabel(m_panel);
        m_hintLabel->setFont(FontOf(TextStyle::Body, 15));
        m_hintLabel->setWordWrap(true);
        m_hintLabel->setTextFormat(Qt::PlainText);
        layout->addSpacing(4);
        layout->addWidget(m_hintLabel);

        m_albumLabel = new ElidedLabel(m_panel);
        m_albumLabel->setFont(FontOf(TextStyle::Body));
        layout->addWidget(m_albumLabel);

        layout->addSpacing(12);
        m_caption = new ElidedLabel(m_panel);
        m_caption->setFont(FontOf(TextStyle::Callout));
        layout->addWidget(m_caption);
        layout->addStretch(1);

        // progress and times
        m_progress = new ProgressStrip(m_panel);
        layout->addWidget(m_progress);
        layout->addSpacing(6);

        m_timesRow = new QWidget(m_panel);
        {
            auto* row = new QHBoxLayout(m_timesRow);
            row->setContentsMargins(0, 0, 0, 0);
            m_elapsed = new QLabel(m_timesRow);
            m_elapsed->setFont(FontOf(TextStyle::Footnote, 0, QFont::Normal, true));
            row->addWidget(m_elapsed);
            row->addStretch(1);
        }
        layout->addWidget(m_timesRow);
        layout->addSpacing(12);

        // transport and volume
        {
            auto* row = new QHBoxLayout;
            row->setSpacing(10);

            m_previousTrack = new GlyphButton(Glyph::Previous, 44, 20, m_panel);
            m_playPause = new GlyphButton(Glyph::Play, 56, 22, m_panel);
            m_nextTrack = new GlyphButton(Glyph::Next, 44, 20, m_panel);
            row->addWidget(m_previousTrack);
            row->addWidget(m_playPause);
            row->addWidget(m_nextTrack);
            row->addStretch(1);

            m_volumeIcon = new QLabel(m_panel);
            m_volumeIcon->setFixedSize(18, 18);
            row->addWidget(m_volumeIcon, 0, Qt::AlignVCenter);

            m_volume = new Slider(Qt::Horizontal, m_panel);
            m_volume->SetNeutral(true);
            m_volume->setRange(0, 100);
            m_volume->setSingleStep(5);
            m_volume->setPageStep(10);
            m_volume->setFixedWidth(140);
            row->addWidget(m_volume, 0, Qt::AlignVCenter);

            m_volumeValue = new QLabel(m_panel);
            m_volumeValue->setFont(FontOf(TextStyle::Callout, 0, QFont::Normal, true));
            m_volumeValue->setFixedWidth(28);
            m_volumeValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            row->addWidget(m_volumeValue, 0, Qt::AlignVCenter);
            layout->addLayout(row);
        }
        layout->addSpacing(16);

        // the line and the buttons below
        {
            auto* line = new QWidget(m_panel);
            line->setFixedHeight(1);
            line->setAutoFillBackground(true);
            line->setObjectName(QStringLiteral("separator"));
            layout->addWidget(line);
            layout->addSpacing(10);

            auto* row = new QHBoxLayout;
            row->setSpacing(4);

            const auto makeButton = [this](Glyph glyph)
            {
                auto* button = new QPushButton(m_panel);
                button->setFlat(true);
                button->setAutoDefault(false);
                button->setIcon(Icons::Icon(glyph));
                button->setIconSize(QSize(16, 16));
                button->setFont(FontOf(TextStyle::Callout));
                return button;
            };
            m_sound = makeButton(Glyph::Equalizer);
            m_settings = makeButton(Glyph::Gear);
            m_miniPlayer = makeButton(Glyph::MiniPlayer);
            row->addWidget(m_sound);
            row->addWidget(m_settings);
            row->addStretch(1);
            row->addWidget(m_miniPlayer);
            layout->addLayout(row);
        }

        // the volume: the sender is told when the slider is let go (or after a pause of the keyboard)
        auto* volumeDelay = new QTimer(this);
        volumeDelay->setSingleShot(true);
        volumeDelay->setInterval(300);
        connect(volumeDelay, &QTimer::timeout, this, [this]()
            {
                if (!m_volume->isSliderDown())
                {
                    m_volumeDragged = false;
                    m_volumeRequested.start();
                    emit VolumeRequested(m_volume->value() / 100.);
                }
            });
        connect(m_volume, &QSlider::valueChanged, this, [this, volumeDelay](int value)
            {
                m_volumeValue->setText(QString::number(value));

                if (!m_volumeDragged)
                {
                    return;
                }
                volumeDelay->start();
            });
        connect(m_volume, &QSlider::actionTriggered, this, [this](int)
            {
                // a change by the user (mouse or keyboard), not by SetVolume
                m_volumeDragged = true;
            });
        connect(m_volume, &QSlider::sliderPressed, this, [this]() { m_volumeDragged = true; });
        connect(m_volume, &QSlider::sliderReleased, this, [this, volumeDelay]()
            {
                volumeDelay->stop();
                m_volumeDragged = false;
                m_volumeRequested.start();
                emit VolumeRequested(m_volume->value() / 100.);
            });

        connect(&Theme::Instance(), &Theme::Changed, this, [this]() { ApplyColors(); });

        ApplyColors();
        UpdateTexts();
        SetVolume({});
        SetRemoteControlAvailable(false);
    }

    QSize TurntableView::sizeHint() const
    {
        return QSize(1024, 432);
    }

    QSize TurntableView::minimumSizeHint() const
    {
        return QSize(qMax(880, qRound(PanelLeft * 0.92) + MinimumPanelSize() + PanelRightMargin), 400);
    }

    // the panel never gets narrower than its content (e.g. the buttons with longer texts)
    int TurntableView::MinimumPanelSize() const
    {
        return qMax(MinimumPanelWidth, m_panel->minimumSizeHint().width());
    }

    TurntableView::Deck TurntableView::ComputeDeck() const
    {
        Deck deck;
        const qreal k = std::clamp(std::min(height() / DeckHeight, (width() - MinimumPanelSize() - PanelRightMargin) / PanelLeft), 0.6, 2.);
        deck.scale = k;
        deck.origin = QPointF(0., std::max(0., (height() - DeckHeight * k) / 2.));

        const auto map = [&deck, k](qreal x, qreal y) { return deck.origin + QPointF(x * k, y * k); };
        const auto circle = [&](qreal cx, qreal cy, qreal r)
        {
            const QPointF center = map(cx, cy);
            return QRectF(center.x() - r * k, center.y() - r * k, 2. * r * k, 2. * r * k);
        };
        deck.mat = circle(220., 216., 192.);
        deck.disc = circle(220., 216., 180.);
        deck.pivot = map(448., 56.);
        deck.deck = QRectF(deck.origin, QSizeF(DeckWidth * k, DeckHeight * k));
        return deck;
    }

    void TurntableView::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        LayoutPanel();
    }

    void TurntableView::LayoutPanel()
    {
        const Deck deck = ComputeDeck();
        const int left = qRound(PanelLeft * deck.scale);
        m_panel->setGeometry(left, PanelTopMargin, qMax(0, width() - left - PanelRightMargin),
            qMax(0, height() - PanelTopMargin - PanelBottomMargin));
    }

    void TurntableView::paintEvent(QPaintEvent* event)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();
        painter.fillRect(event->rect(), hc ? palette().color(QPalette::Window) : c.window);

        const Deck deck = ComputeDeck();

        if (!event->rect().intersects(deck.deck.toAlignedRect()))
        {
            return;
        }
        const qreal k = deck.scale;

        // the mat, the record
        painter.setPen(Qt::NoPen);
        painter.setBrush(hc ? palette().color(QPalette::Button) : c.mat);
        painter.drawEllipse(deck.mat);
        m_record.Paint(painter, deck.disc, m_angle);

        // the rest of the arm, the base of its pivot
        painter.setPen(Qt::NoPen);
        painter.setBrush(hc ? palette().color(QPalette::WindowText) : c.textTertiary);
        painter.drawRoundedRect(QRectF(deck.origin + QPointF(441. * k, 226. * k), QSizeF(14. * k, 10. * k)), 3. * k, 3. * k);

        painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : c.border, 1.));
        painter.setBrush(hc ? palette().color(QPalette::Button) : c.plinth);
        painter.drawEllipse(deck.pivot, 22. * k - 0.5, 22. * k - 0.5);

        PaintArm(painter, deck);
    }

    // the tone arm, drawn on a 40 x 300 grid with the pivot at (20, 30)
    void TurntableView::PaintArm(QPainter& painter, const Deck& deck) const
    {
        const auto draw = [&painter](bool shadow)
        {
            const auto color = [shadow](QColor c) { return shadow ? QColor(0, 0, 0, 46) : c; };

            painter.setPen(Qt::NoPen);
            painter.setBrush(color(QColor(0x3A, 0x3B, 0x3F)));
            painter.drawRoundedRect(QRectF(11., 2., 18., 18.), 3., 3.);

            QPen tube(color(QColor(0x6E, 0x70, 0x75)), 6., Qt::SolidLine, Qt::RoundCap);
            painter.setPen(tube);
            painter.drawLine(QPointF(20., 30.), QPointF(20., 266.));

            if (!shadow)
            {
                tube.setColor(QColor(0xB9, 0xBB, 0xBF));
                tube.setWidthF(3.5);
                painter.setPen(tube);
                painter.drawLine(QPointF(20., 30.), QPointF(20., 266.));
            }
            painter.setPen(Qt::NoPen);
            painter.setBrush(color(QColor(0x2C, 0x2D, 0x30)));
            painter.drawRoundedRect(QRectF(13., 262., 14., 26.), 2., 2.);

            painter.setBrush(color(QColor(0x8E, 0x90, 0x95)));
            painter.drawEllipse(QPointF(20., 30.), 9., 9.);

            if (!shadow)
            {
                painter.setBrush(QColor(0xD2, 0xD3, 0xD6));
                painter.drawEllipse(QPointF(20., 30.), 4., 4.);
            }
        };

        // a soft shadow below, then the arm
        for (const bool shadow : { true, false })
        {
            painter.save();
            painter.translate(deck.pivot + (shadow ? QPointF(3. * deck.scale, 4. * deck.scale) : QPointF()));
            painter.scale(deck.scale, deck.scale);
            painter.rotate(m_armAngle);
            painter.translate(-20., -30.);
            draw(shadow);
            painter.restore();
        }
    }

    void TurntableView::ApplyColors()
    {
        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();

        if (!hc)
        {
            SetTextColor(m_statusText, c.textSecondary);
            SetTextColor(m_protocol, c.textSecondary);
            SetTextColor(m_titleLabel, c.text);
            SetTextColor(m_artistLabel, c.textSecondary);
            SetTextColor(m_hintLabel, c.textSecondary);
            SetTextColor(m_albumLabel, c.textTertiary);
            SetTextColor(m_caption, c.textTertiary);
            SetTextColor(m_elapsed, c.textSecondary);
            SetTextColor(m_volumeValue, c.textSecondary);

            if (m_remaining)
            {
                SetTextColor(m_remaining, c.textSecondary);
            }
        }
        else
        {
            for (QWidget* label : std::initializer_list<QWidget*>{ m_statusText, m_protocol, m_titleLabel, m_artistLabel, m_hintLabel,
                m_albumLabel, m_caption, m_elapsed, m_volumeValue })
            {
                label->setPalette(QPalette());
            }
        }
        if (auto* line = m_panel->findChild<QWidget*>(QStringLiteral("separator")))
        {
            QPalette p = line->palette();
            p.setColor(QPalette::Window, hc ? palette().color(QPalette::WindowText) : c.separator);
            line->setPalette(p);
        }

        // the play button: a filled circle
        m_playPause->SetGlass(hc ? QColor() : c.play, QColor());
        m_playPause->SetColors(hc ? QColor() : c.onPlay, hc ? QColor() : gfx::WithAlpha(c.onPlay, 0.12), QColor());

        const qreal dpr = devicePixelRatioF();
        QPixmap speaker(qRound(18 * dpr), qRound(18 * dpr));
        speaker.setDevicePixelRatio(dpr);
        speaker.fill(Qt::transparent);
        {
            QPainter painter(&speaker);
            painter.setRenderHint(QPainter::Antialiasing);
            Icons::Paint(painter, Glyph::Speaker, QRectF(0., 0., 18., 18.), hc ? palette().color(QPalette::WindowText) : c.textSecondary);
        }
        m_volumeIcon->setPixmap(speaker);

        auto* dot = static_cast<StatusDot*>(m_statusDot);

        switch (m_status)
        {
        case Status::Connected:
        case Status::Playing:
            dot->SetColor(hc ? palette().color(QPalette::Highlight) : c.success);
            break;

        case Status::Error:
            dot->SetColor(hc ? palette().color(QPalette::WindowText) : c.danger);
            break;

        default:
            dot->SetColor(hc ? palette().color(QPalette::WindowText) : c.textTertiary);
            break;
        }
        update();
    }

    void TurntableView::SetStatus(Status status, const QString& text)
    {
        m_status = status;
        m_statusText->setText(text);
        ApplyColors();
    }

    void TurntableView::SetProtocol(const QString& protocol, const QString& toolTip)
    {
        m_protocol->setText(protocol);
        m_protocol->setToolTip(toolTip);
        m_protocol->setVisible(!protocol.isEmpty());
    }

    void TurntableView::SetIdleTexts(const QString& title, const QString& hint)
    {
        m_idleTitle = title;
        m_idleHint = hint;
        UpdateTexts();
    }

    void TurntableView::SetSession(bool active)
    {
        if (m_session == active)
        {
            return;
        }
        m_session = active;
        UpdateTexts();
        UpdateSpin();
        UpdateArm(true);
    }

    bool TurntableView::HasSession() const noexcept
    {
        return m_session;
    }

    void TurntableView::SetTrack(const QString& title, const QString& artist, const QString& album)
    {
        m_title = title;
        m_artist = artist;
        m_album = album;
        UpdateTexts();
    }

    void TurntableView::UpdateTexts()
    {
        if (m_session)
        {
            m_titleLabel->setText(m_title);
            m_artistLabel->setText(m_artist);
            m_albumLabel->setText(m_album);
            m_albumLabel->setVisible(!m_album.isEmpty());
        }
        else
        {
            m_titleLabel->setText(m_idleTitle);
            m_artistLabel->setText({});
            m_albumLabel->setText({});
            m_albumLabel->setVisible(false);
        }
        m_artistLabel->setVisible(m_session);
        m_hintLabel->setText(m_session ? QString{} : m_idleHint);
        m_hintLabel->setVisible(!m_session && !m_idleHint.isEmpty());
        m_progress->setVisible(m_session);
        m_timesRow->setVisible(m_session);
    }

    void TurntableView::SetArtwork(const QImage& art)
    {
        m_record.SetArtwork(art);
        update(ComputeDeck().disc.toAlignedRect());
    }

    void TurntableView::SetProgress(int currentSeconds, int totalSeconds, const QString& elapsedText)
    {
        m_current = currentSeconds;
        m_total = totalSeconds;
        m_elapsed->setText(elapsedText);
        m_progress->SetValue(totalSeconds > 0 ? std::optional<qreal>(static_cast<qreal>(currentSeconds) / totalSeconds) : std::nullopt);
        UpdateArm(true);
    }

    void TurntableView::SetRemainingLabel(QLabel* label)
    {
        m_remaining = label;

        if (!label)
        {
            return;
        }
        label->setParent(m_timesRow);
        label->setFont(FontOf(TextStyle::Footnote, 0, QFont::Normal, true));
        label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        static_cast<QHBoxLayout*>(m_timesRow->layout())->addWidget(label);
        label->show();
        ApplyColors();
    }

    void TurntableView::SetPlaying(bool playing)
    {
        if (m_playing == playing)
        {
            return;
        }
        m_playing = playing;
        UpdateSpin();
        UpdateArm(true);
    }

    void TurntableView::SetSpinEnabled(bool enabled)
    {
        m_spinEnabled = enabled;
        UpdateSpin();
    }

    void TurntableView::SetRemoteControlAvailable(bool available)
    {
        m_remote = available;

        for (QWidget* control : std::initializer_list<QWidget*>{ m_previousTrack, m_playPause, m_nextTrack, m_volume })
        {
            control->setEnabled(available);
        }
    }

    void TurntableView::SetVolume(std::optional<qreal> level)
    {
        // (while the sender steps towards a requested volume, the slider stays where the user has put it)
        if (m_volume->isSliderDown() || m_volumeDragged || (m_volumeRequested.isValid() && m_volumeRequested.elapsed() < 2500))
        {
            return;
        }
        const QSignalBlocker blocker(m_volume);
        m_volume->setValue(level ? qRound(std::clamp(*level, 0., 1.) * 100.) : 0);
        m_volumeValue->setText(level ? QString::number(m_volume->value()) : QString{});
    }

    void TurntableView::SetCaption(const QString& caption, const QString& details)
    {
        m_caption->setText(caption);
        m_caption->setToolTip(details);
        m_caption->setVisible(!caption.isEmpty());
    }

    void TurntableView::SetAccessibleTexts(const QString& progress, const QString& volume, const QString& record)
    {
        m_progress->setAccessibleName(progress);
        m_volume->setAccessibleName(volume);
        m_recordName = record;
        setAccessibleName(record);
    }

    void TurntableView::SetButtonTexts(const QString& sound, const QString& settings, const QString& miniPlayer)
    {
        m_sound->setText(sound);
        m_settings->setText(settings);
        m_miniPlayer->setText(miniPlayer);

        // (longer texts: a wider minimum)
        updateGeometry();
        LayoutPanel();
    }

    GlyphButton* TurntableView::PreviousButton() const noexcept
    {
        return m_previousTrack;
    }

    GlyphButton* TurntableView::PlayPauseButton() const noexcept
    {
        return m_playPause;
    }

    GlyphButton* TurntableView::NextButton() const noexcept
    {
        return m_nextTrack;
    }

    QPushButton* TurntableView::SoundButton() const noexcept
    {
        return m_sound;
    }

    QPushButton* TurntableView::SettingsButton() const noexcept
    {
        return m_settings;
    }

    QPushButton* TurntableView::MiniPlayerButton() const noexcept
    {
        return m_miniPlayer;
    }

    void TurntableView::RefreshAnimation()
    {
        UpdateSpin();
    }

    void TurntableView::UpdateSpin()
    {
        const QWidget* top = window();
        const bool active = m_session && m_playing && m_spinEnabled && isVisible() &&
            !(top && top->isMinimized()) && Theme::Instance().AnimationsEnabled();

        if (active && !m_spinTimer->isActive())
        {
            m_spinClock.start();
            m_spinTimer->start();
        }
        else if (!active && m_spinTimer->isActive())
        {
            m_spinTimer->stop();
        }
    }

    void TurntableView::UpdateArm(bool animate)
    {
        qreal target = 0.;

        if (m_session && m_playing)
        {
            const qreal progress = m_total > 0 ? std::clamp(static_cast<qreal>(m_current) / m_total, 0., 1.) : 0.;
            target = ArmStart + ArmTravel * progress;
        }
        const bool running = m_armAnimation->state() == QAbstractAnimation::Running;
        const qreal current = m_armAngle;

        if (running && qFuzzyCompare(m_armAnimation->endValue().toReal() + 1., target + 1.))
        {
            return;
        }
        if (!animate || !isVisible() || !Theme::Instance().AnimationsEnabled() || (!running && qAbs(target - current) < 0.6))
        {
            // (the slow travel while playing: no animation)
            m_armAnimation->stop();

            if (qAbs(m_armAngle - target) > 0.001)
            {
                m_armAngle = target;
                update(ComputeDeck().deck.toAlignedRect());
            }
            return;
        }
        if (running && qAbs(m_armAnimation->endValue().toReal() - target) < 0.6)
        {
            return;
        }
        m_armAnimation->stop();
        m_armAnimation->setStartValue(current);
        m_armAnimation->setEndValue(target);
        m_armAnimation->start();
    }

    void TurntableView::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        UpdateSpin();
        UpdateArm(false);
    }

    void TurntableView::hideEvent(QHideEvent* event)
    {
        QWidget::hideEvent(event);
        UpdateSpin();
    }

    void TurntableView::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);

        if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange)
        {
            update();
        }
    }
}

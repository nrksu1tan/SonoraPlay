#include "ui/MiniPlayer.h"
#include "ui/Graphics.h"
#include "ui/Theme.h"

#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace ui
{
    namespace
    {
        // the content: 396 x 78, around it the room for the shadow (more below: the light comes from above)
        constexpr int ContentWidth = 396;
        constexpr int ContentHeight = 78;
        constexpr QMargins ShadowMargins(16, 10, 16, 22);
        constexpr int CornerGap = 12;           // between the mini player and the edges of the work area
        constexpr qreal Radius = 8.;

        void SetTextColor(QWidget* widget, const QColor& color)
        {
            QPalette p = widget->palette();
            p.setColor(QPalette::Active, QPalette::WindowText, color);
            p.setColor(QPalette::Inactive, QPalette::WindowText, color);
            widget->setPalette(p);
        }
    }

    //
    // the album art: a small rounded square (hidden without art)
    //
    class MiniCover
        : public QWidget
    {
    public:
        explicit MiniCover(QWidget* parent)
            : QWidget(parent)
        {
            setFixedSize(CoverSize, CoverSize);
            setAttribute(Qt::WA_TransparentForMouseEvents);
        }

        void SetArtwork(const QImage& art)
        {
            m_art = art;
            m_scaled = {};
            setVisible(!art.isNull());
            update();
        }

        bool HasArtwork() const noexcept
        {
            return !m_art.isNull();
        }

    protected:
        void paintEvent(QPaintEvent*) override
        {
            if (m_art.isNull())
            {
                return;
            }
            const qreal dpr = devicePixelRatioF();
            const QSize pixels = (QSizeF(size()) * dpr).toSize();

            if (m_scaled.isNull() || m_scaled.size() != pixels)
            {
                // centered square, scaled once
                const int side = std::min(m_art.width(), m_art.height());
                const QImage square = m_art.copy((m_art.width() - side) / 2, (m_art.height() - side) / 2, side, side);
                m_scaled = square.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                m_scaled.setDevicePixelRatio(dpr);
            }
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            QPainterPath clip;
            clip.addRoundedRect(QRectF(rect()), 6., 6.);
            painter.setClipPath(clip);
            painter.drawImage(QRectF(rect()), m_scaled);
            painter.setClipping(false);
            painter.setPen(QPen(QColor(128, 128, 128, 60), 1.));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 5.5, 5.5);
        }

    private:
        static constexpr int CoverSize = 50;

        QImage  m_art;
        QImage  m_scaled;
    };

    MiniPlayer::MiniPlayer()
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::NoDropShadowWindowHint)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setFixedSize(sizeHint());

        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(ShadowMargins.left() + 10, ShadowMargins.top() + 10, ShadowMargins.right() + 8, ShadowMargins.bottom() + 12);
        layout->setSpacing(6);

        m_cover = new MiniCover(this);
        m_cover->setVisible(false);
        layout->addWidget(m_cover);
        layout->addSpacing(6);

        auto* texts = new QVBoxLayout;
        texts->setSpacing(0);
        texts->addStretch(1);
        m_title = new ElidedLabel(this);
        QFont titleFont = Theme::Font(TextStyle::Headline);
        titleFont.setPixelSize(13);
        m_title->setFont(titleFont);
        texts->addWidget(m_title);
        m_subtitle = new ElidedLabel(this);
        m_subtitle->setFont(Theme::Font(TextStyle::Footnote));
        texts->addWidget(m_subtitle);
        texts->addStretch(1);
        layout->addLayout(texts, 1);

        m_previousTrack = new GlyphButton(Glyph::Previous, 30, 15, this);
        m_playPause = new GlyphButton(Glyph::Play, 36, 15, this);
        m_nextTrack = new GlyphButton(Glyph::Next, 30, 15, this);
        layout->addWidget(m_previousTrack);
        layout->addWidget(m_playPause);
        layout->addWidget(m_nextTrack);

        m_divider = new QWidget(this);
        m_divider->setFixedSize(1, 28);
        m_divider->setAutoFillBackground(true);
        layout->addSpacing(2);
        layout->addWidget(m_divider, 0, Qt::AlignVCenter);
        layout->addSpacing(2);

        m_open = new GlyphButton(Glyph::Expand, 30, 14, this);
        layout->addWidget(m_open);
        connect(m_open, &QAbstractButton::clicked, this, &MiniPlayer::OpenRequested);

        m_moveAnimation = new QPropertyAnimation(this, "pos", this);
        m_moveAnimation->setDuration(220);
        m_moveAnimation->setEasingCurve(QEasingCurve::OutCubic);

        connect(&Theme::Instance(), &Theme::Changed, this, [this]() { ApplyColors(); });

        // the screens change (a monitor plugged in or out, the taskbar moved)
        const auto replace = [this]()
        {
            if (isVisible() && !m_dragging)
            {
                PlaceInCorner(false);
            }
        };
        connect(qApp, &QGuiApplication::screenAdded, this, replace);
        connect(qApp, &QGuiApplication::screenRemoved, this, replace);
        connect(qApp, &QGuiApplication::primaryScreenChanged, this, replace);

        for (QScreen* screen : QGuiApplication::screens())
        {
            connect(screen, &QScreen::availableGeometryChanged, this, replace);
        }
        connect(qApp, &QGuiApplication::screenAdded, this, [this, replace](QScreen* screen)
            {
                connect(screen, &QScreen::availableGeometryChanged, this, replace);
            });

        ApplyColors();
        SetRemoteControlAvailable(false);
    }

    QSize MiniPlayer::sizeHint() const
    {
        return QSize(ContentWidth + ShadowMargins.left() + ShadowMargins.right(), ContentHeight + ShadowMargins.top() + ShadowMargins.bottom());
    }

    void MiniPlayer::ApplyColors()
    {
        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();

        SetTextColor(m_title, hc ? palette().color(QPalette::WindowText) : c.text);
        SetTextColor(m_subtitle, hc ? palette().color(QPalette::WindowText) : c.textSecondary);

        QPalette p = m_divider->palette();
        p.setColor(QPalette::Window, hc ? palette().color(QPalette::WindowText) : c.separator);
        m_divider->setPalette(p);

        m_playPause->SetGlass(hc ? QColor() : c.play, QColor());
        m_playPause->SetColors(hc ? QColor() : c.onPlay, hc ? QColor() : gfx::WithAlpha(c.onPlay, 0.12), QColor());
        update();
    }

    void MiniPlayer::SetCorner(ScreenCorner corner, QWidget* anchor)
    {
        m_corner = corner;

        if (anchor)
        {
            m_anchor = anchor;
        }
        PlaceInCorner(isVisible());
    }

    ScreenCorner MiniPlayer::Corner() const noexcept
    {
        return m_corner;
    }

    QRect MiniPlayer::WorkArea() const
    {
        QScreen* screen = nullptr;

        if (m_anchor && m_anchor->isVisible())
        {
            screen = m_anchor->screen();
        }
        if (!screen && isVisible())
        {
            screen = this->screen();
        }
        if (!screen)
        {
            screen = QGuiApplication::primaryScreen();
        }
        return screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
    }

    QPoint MiniPlayer::CornerPosition(ScreenCorner corner) const
    {
        return CornerPosition(WorkArea(), corner);
    }

    QPoint MiniPlayer::CornerPosition(const QRect& area, ScreenCorner corner)
    {
        const bool left = corner == ScreenCorner::TopLeft || corner == ScreenCorner::BottomLeft;
        const bool top = corner == ScreenCorner::TopLeft || corner == ScreenCorner::TopRight;

        // the content (not the shadow) keeps its distance to the edges
        const int x = left ? area.left() + CornerGap - ShadowMargins.left() :
            area.right() + 1 - CornerGap - ContentWidth - ShadowMargins.left();
        const int y = top ? area.top() + CornerGap - ShadowMargins.top() :
            area.bottom() + 1 - CornerGap - ContentHeight - ShadowMargins.top();
        return QPoint(x, y);
    }

    void MiniPlayer::PlaceInCorner(bool animate)
    {
        const QPoint target = CornerPosition(m_corner);
        m_moveAnimation->stop();

        if (animate && isVisible() && Theme::Instance().AnimationsEnabled())
        {
            m_moveAnimation->setStartValue(pos());
            m_moveAnimation->setEndValue(target);
            m_moveAnimation->start();
        }
        else
        {
            move(target);
        }
    }

    void MiniPlayer::SetTrack(const QString& title, const QString& subtitle)
    {
        m_title->setText(title);
        m_subtitle->setText(subtitle);
        m_subtitle->setVisible(!subtitle.isEmpty());
    }

    void MiniPlayer::SetArtwork(const QImage& art)
    {
        m_cover->SetArtwork(art);
    }

    bool MiniPlayer::HasArtwork() const noexcept
    {
        return m_cover->HasArtwork();
    }

    ScreenCorner MiniPlayer::NearestCorner(const QRect& area, const QPoint& center)
    {
        const bool left = center.x() < area.center().x();
        const bool top = center.y() < area.center().y();
        return top ? (left ? ScreenCorner::TopLeft : ScreenCorner::TopRight) : (left ? ScreenCorner::BottomLeft : ScreenCorner::BottomRight);
    }

    void MiniPlayer::SetProgress(std::optional<qreal> progress)
    {
        if (progress != m_progress)
        {
            m_progress = progress;
            update(QRect(ShadowMargins.left(), ShadowMargins.top() + ContentHeight - 3, ContentWidth, 3));
        }
    }

    void MiniPlayer::SetPlaying(bool playing)
    {
        if (m_playing != playing)
        {
            m_playing = playing;
            m_playPause->SetGlyph(playing ? Glyph::Pause : Glyph::Play, isVisible());
        }
    }

    void MiniPlayer::SetSession(bool active)
    {
        if (m_session != active)
        {
            m_session = active;
            update();
        }
    }

    void MiniPlayer::SetRemoteControlAvailable(bool available)
    {
        m_previousTrack->setEnabled(available);
        m_playPause->setEnabled(available);
        m_nextTrack->setEnabled(available);
    }

    void MiniPlayer::SetTexts(const QString& open, const QString& hide)
    {
        m_openText = open;
        m_hideText = hide;
        m_open->setToolTip(open);
        m_open->setAccessibleName(open);
    }

    GlyphButton* MiniPlayer::PreviousButton() const noexcept
    {
        return m_previousTrack;
    }

    GlyphButton* MiniPlayer::PlayPauseButton() const noexcept
    {
        return m_playPause;
    }

    GlyphButton* MiniPlayer::NextButton() const noexcept
    {
        return m_nextTrack;
    }

    GlyphButton* MiniPlayer::OpenButton() const noexcept
    {
        return m_open;
    }

    void MiniPlayer::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const Colors& c = Palette();
        const bool hc = Theme::Instance().IsHighContrast();
        const QRectF content(ShadowMargins.left(), ShadowMargins.top(), ContentWidth, ContentHeight);

        if (!hc)
        {
            gfx::DrawShadow(painter, content, Radius, 14., QPointF(0., 6.), QColor(0, 0, 0, Theme::Instance().IsDark() ? 120 : 70));
        }
        QPainterPath shape;
        shape.addRoundedRect(content, Radius, Radius);
        painter.fillPath(shape, hc ? palette().color(QPalette::Window) : c.window);

        // the progress: a line along the bottom edge
        {
            painter.save();
            painter.setClipPath(shape);
            const QRectF line(content.left(), content.bottom() - 2., content.width(), 2.);
            painter.fillRect(line, hc ? palette().color(QPalette::Disabled, QPalette::WindowText) : c.toggleOff);

            if (m_progress && m_session)
            {
                painter.fillRect(QRectF(line.left(), line.top(), line.width() * std::clamp(*m_progress, 0., 1.), line.height()),
                    hc ? palette().color(QPalette::WindowText) : c.text);
            }
            painter.restore();
        }
        painter.setPen(QPen(hc ? palette().color(QPalette::WindowText) : c.border, 1.));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(content.adjusted(0.5, 0.5, -0.5, -0.5), Radius - 0.5, Radius - 0.5);
    }

    void MiniPlayer::mousePressEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton)
        {
            m_pressed = true;
            m_dragging = false;
            m_pressGlobal = event->globalPosition().toPoint();
            m_pressOffset = m_pressGlobal - pos();
            m_moveAnimation->stop();
        }
        QWidget::mousePressEvent(event);
    }

    void MiniPlayer::mouseMoveEvent(QMouseEvent* event)
    {
        if (m_pressed && (event->buttons() & Qt::LeftButton))
        {
            const QPoint global = event->globalPosition().toPoint();

            if (!m_dragging && (global - m_pressGlobal).manhattanLength() >= 6)
            {
                m_dragging = true;
            }
            if (m_dragging)
            {
                move(global - m_pressOffset);
            }
        }
        QWidget::mouseMoveEvent(event);
    }

    void MiniPlayer::mouseReleaseEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton && m_dragging)
        {
            // into the nearest corner of the screen it's on now
            const QRect area = screen() ? screen()->availableGeometry() : WorkArea();
            const ScreenCorner corner = NearestCorner(area, geometry().center());

            m_anchor = nullptr;
            m_corner = corner;
            PlaceInCorner(true);
            emit CornerChanged(corner);
        }
        m_pressed = false;
        m_dragging = false;
        QWidget::mouseReleaseEvent(event);
    }

    void MiniPlayer::mouseDoubleClickEvent(QMouseEvent* event)
    {
        if (event->button() == Qt::LeftButton)
        {
            emit OpenRequested();
        }
        QWidget::mouseDoubleClickEvent(event);
    }

    void MiniPlayer::contextMenuEvent(QContextMenuEvent* event)
    {
        QMenu menu(this);
        menu.addAction(Icons::Icon(Glyph::Expand), m_openText, this, &MiniPlayer::OpenRequested);
        menu.addAction(Icons::Icon(Glyph::Cross), m_hideText, this, &MiniPlayer::HideRequested);
        menu.exec(event->globalPos());
    }

}

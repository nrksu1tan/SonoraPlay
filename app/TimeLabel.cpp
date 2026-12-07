#include "TimeLabel.h"
#include "ui/Theme.h"

#include <QKeyEvent>
#include <QPainter>

#include <sstream>
#include <iomanip>

using namespace std;
using namespace literals;

const QString TimeLabel::undefinedTimeLabel(QStringLiteral("--:--"));

TimeLabel::TimeLabel(const SharedPtr<IValueCollection>& config, const QString& label)
    : QLabel(label)
    , m_config{ config }
    , m_currentSeconds{ 0 }
    , m_totalSeconds{ 0 }
{
    // reachable with Tab: Space/Enter switch between remaining and total time
    setFocusPolicy(Qt::TabFocus);
}

QString TimeLabel::FormatTimeInfo(int t, const string prefix /*= {}*/)
{
    // (a position before the start, e.g. while a sender seeks: no "-1:-5")
    t = t < 0 ? 0 : t;
    stringstream ss;

    if (!prefix.empty())
    {
        ss << prefix;
    }
    if (t >= 3600)
    {
        const int h = t / 3600;
        t -= (h * 3600);

        ss << h << ":"s << setw(2) << setfill('0') << (t / 60);
    }
    else
    {
        // (no leading zero: "2:31")
        ss << (t / 60);
    }
    ss << ":"s;
    ss << setw(2) << setfill('0') << (t % 60);

    return QString(ss.str().c_str());
}

void TimeLabel::SetValue(int currentSeconds, int totalSeconds)
{
    // synchronization is not necessary
    // because the members are being accessed
    // by Qt's main thread, only
    m_currentSeconds = currentSeconds;
    m_totalSeconds = totalSeconds;

    SetLabel(currentSeconds, totalSeconds,
        VariantValue::Key("RemainTimeMode").TryGet<bool>(m_config).value_or(true));
}

void TimeLabel::SetLabel(int currentSeconds, int totalSeconds, bool remainingMode)
{
    if (totalSeconds > 0 && currentSeconds >= 0 && currentSeconds <= totalSeconds)
    {
        if (remainingMode)
        {
            // (U+2212 MINUS SIGN: as wide as the digits)
            setText(FormatTimeInfo(totalSeconds - currentSeconds, "\xE2\x88\x92"s));
        }
        else
        {
            setText(FormatTimeInfo(totalSeconds));

        }
    }
    else
    {
        setText(undefinedTimeLabel);
    }
}

void TimeLabel::ToggleMode()
{
    if (m_totalSeconds > 0 && m_currentSeconds >= 0 && m_currentSeconds <= m_totalSeconds)
    {
        const bool newRemainingMode = !VariantValue::Key("RemainTimeMode").TryGet<bool>(m_config).value_or(true);
        VariantValue::Key("RemainTimeMode").Set(m_config, newRemainingMode);

        SetLabel(m_currentSeconds, m_totalSeconds, newRemainingMode);
    }
}

void TimeLabel::mousePressEvent(QMouseEvent* ev)
{
    ToggleMode();
    QLabel::mousePressEvent(ev);
}

void TimeLabel::keyPressEvent(QKeyEvent* ev)
{
    switch (ev->key())
    {
    case Qt::Key_Space:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        ToggleMode();
        ev->accept();
        return;

    default:
        break;
    }
    QLabel::keyPressEvent(ev);
}

void TimeLabel::paintEvent(QPaintEvent* ev)
{
    QLabel::paintEvent(ev);

    if (ui::ShowsFocusRing(this))
    {
        // around the text only
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const int textWidth = fontMetrics().horizontalAdvance(text());
        QRectF ring(contentsRect());

        if (alignment() & Qt::AlignRight)
        {
            ring.setLeft(ring.right() - textWidth);
        }
        else
        {
            ring.setWidth(textWidth);
        }
        ring.adjust(-5., 0., 5., 0.);
        ring = ring.intersected(QRectF(rect()).adjusted(1., 0., -1., 0.));

        painter.setPen(QPen(palette().color(QPalette::Highlight), 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(ring.adjusted(0.75, 0.75, -0.75, -0.75), 4., 4.);
    }
}

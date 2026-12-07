#include <time.h>
#include <string>
#include <LayerCake.h>

#include <QLabel>
#include <QString>

//
// The time on the right of the progress: the remaining ("-2:31") or the total time.
// A click (or Space/Enter) switches between them ("RemainTimeMode").
//
class TimeLabel
    : public QLabel
{
     Q_OBJECT

public:
    static const QString undefinedTimeLabel;

    TimeLabel(const SharedPtr<IValueCollection>& config, const QString& label);

    // "2:31", "1:02:03"
    static QString FormatTimeInfo(int t, const std::string prefix = {});
    void SetValue(int currentSeconds, int totalSeconds);

private:
    void SetLabel(int currentSeconds, int totalSeconds, bool remainingMode);
    void ToggleMode();

protected:
    void mousePressEvent(QMouseEvent* ev) override;
    void keyPressEvent(QKeyEvent* ev) override;
    void paintEvent(QPaintEvent* ev) override;

private:
    const SharedPtr<IValueCollection>  	m_config;

    // synchronization is not necessary
    // because the members are being accessed
    // by Qt's main thread, only
    int m_currentSeconds;
    int m_totalSeconds;
};

#pragma once

#include <QWidget>

#include "ui/Controls.h"

class QLabel;
class QPushButton;

//
// A notice at the top of the main window (like the InfoBar of Windows 11): an icon, a title and a text,
// a button (optional) and a close button. E.g. "iPhone may not find Sonora Play" with "Make it private".
// GUI thread only.
//
namespace ui
{
    class NoticeBar
        : public QWidget
    {
        Q_OBJECT

    public:
        enum class Kind
        {
            Warning,
            Error,
            Info
        };

        explicit NoticeBar(QWidget* parent = nullptr);

        // shows the notice (action empty: no button)
        void SetNotice(Kind kind, const QString& title, const QString& text, const QString& action);
        Kind GetKind() const noexcept;

        void SetCloseText(const QString& text);

        QLabel* TitleLabel() const noexcept;
        QLabel* TextLabel() const noexcept;
        QPushButton* ActionButton() const noexcept;
        GlyphButton* CloseButton() const noexcept;

    signals:
        void ActionClicked();
        void Closed();

    protected:
        void paintEvent(QPaintEvent* event) override;

    private:
        void ApplyColors();

        Kind            m_kind{ Kind::Warning };
        QLabel*         m_title;
        QLabel*         m_text;
        QPushButton*    m_action;
        GlyphButton*    m_close;
    };
}

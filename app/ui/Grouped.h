#pragma once

#include <QAbstractButton>
#include <QLabel>
#include <QList>
#include <QPointer>
#include <QWidget>

class QVBoxLayout;

//
// Settings in the style of Windows 11: cards with rows (title and description left, control right),
// thin separators, section headers and footer explanations.
//
namespace ui
{
    // the small secondary header above a card
    QLabel* SectionHeader(const QString& text, QWidget* parent = nullptr);

    // the explanation below a card
    QLabel* SectionFooter(const QString& text, QWidget* parent = nullptr);

    // a rounded card holding rows, with separators between the visible ones
    class Card
        : public QWidget
    {
        Q_OBJECT

    public:
        explicit Card(QWidget* parent = nullptr);

        void AddRow(QWidget* row);

    protected:
        void paintEvent(QPaintEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        QVBoxLayout*            m_layout;
        QList<QPointer<QWidget>> m_rows;
    };

    // a row: title (and an optional subtitle) on the left, the control on the right, or below (stacked)
    class Row
        : public QWidget
    {
        Q_OBJECT

    public:
        Row(const QString& title, QWidget* control, const QString& subtitle = {}, bool stacked = false, QWidget* parent = nullptr);

        QLabel* Title() const noexcept;
        QLabel* Subtitle() const noexcept;
        QWidget* Control() const noexcept;
        void SetSubtitle(const QString& subtitle);

    protected:
        void mouseReleaseEvent(QMouseEvent* event) override;

    private:
        QLabel*             m_title;
        QLabel*             m_subtitle;
        QPointer<QWidget>   m_control;
    };

    // a row which opens something: title, an optional value and a chevron
    class NavigationRow
        : public QAbstractButton
    {
        Q_OBJECT

    public:
        explicit NavigationRow(const QString& title, const QString& value = {}, QWidget* parent = nullptr);

        void SetValue(const QString& value);

        // a description below the title
        void SetSubtitle(const QString& subtitle);
        QString Subtitle() const;

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;
        bool event(QEvent* event) override;

    private:
        QString m_value;
        QString m_subtitle;
    };
}

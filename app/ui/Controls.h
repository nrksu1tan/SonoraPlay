#pragma once

#include <QAbstractButton>
#include <QComboBox>
#include <QLabel>
#include <QList>
#include <QPointer>
#include <QSlider>
#include <QVariant>
#include <QWidget>

#include <optional>

#include "ui/Icons.h"

class QVariantAnimation;

//
// The custom controls of Sonora Play. They paint themselves with the colors of ui::Theme, show a focus
// ring for keyboard users only, are reachable with Tab and have accessible names and states.
// In high contrast mode they paint with the system colors.
//
namespace ui
{
    // registers the accessibility interfaces of the controls below (once, at startup)
    void InstallAccessibility();

    //
    // A borderless glyph button with a circular highlight on hover/press and a slight press scale
    // (transport and volume buttons, the "more" button).
    //
    class GlyphButton
        : public QAbstractButton
    {
        Q_OBJECT

    public:
        GlyphButton(Glyph glyph, int diameter, int glyphSize, QWidget* parent = nullptr);

        void SetGlyph(Glyph glyph, bool animate);
        Glyph GetGlyph() const noexcept;

        // colors over the content (invalid: the theme's)
        void SetColors(const QColor& glyph, const QColor& highlight, const QColor& focusRing);

        // an always visible "glass" backdrop (floating controls); invalid fill: none
        void SetGlass(const QColor& fill, const QColor& border);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;
        bool event(QEvent* event) override;
        bool hitButton(const QPoint& pos) const override;

    private:
        void Animate(QVariantAnimation* animation, qreal& value, qreal target, int durationMs);

        Glyph               m_glyph;
        Glyph               m_previousGlyph;
        const int           m_diameter;
        const int           m_glyphSize;
        QColor              m_color;
        QColor              m_highlight;
        QColor              m_focusRing;
        QColor              m_glassFill;
        QColor              m_glassBorder;
        qreal               m_press{ 0. };
        qreal               m_glyphFade{ 1. };
        QVariantAnimation*  m_pressAnimation;
        QVariantAnimation*  m_glyphAnimation;
    };

    //
    // An on/off switch in the style of Windows 11 (replaces check boxes): the state ("On"/"Off") on the left,
    // an outlined track when off, the accent color when on. Space toggles it.
    //
    class ToggleSwitch
        : public QAbstractButton
    {
        Q_OBJECT

    public:
        explicit ToggleSwitch(QWidget* parent = nullptr);

        // the texts of the states (once, at startup)
        static void SetStateTexts(const QString& on, const QString& off);

        // shows "On"/"Off" left of the switch (default)
        void SetShowsState(bool showsState);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;
        bool event(QEvent* event) override;
        bool hitButton(const QPoint& pos) const override;

    private:
        int StateTextWidth() const;

        bool                m_showsState{ true };
        qreal               m_position{ 0. };   // 0: off, 1: on
        qreal               m_press{ 0. };
        QVariantAnimation*  m_positionAnimation;
        QVariantAnimation*  m_pressAnimation;
    };

    class ChoiceGroup;

    // one choice of a SegmentedControl or a ChipGroup
    class ChoiceButton
        : public QAbstractButton
    {
        Q_OBJECT

    public:
        ChoiceButton(ChoiceGroup* group, int index, const QString& text);

        int Index() const noexcept;
        bool IsSelected() const;
        ChoiceGroup* Group() const noexcept;

    protected:
        void paintEvent(QPaintEvent* event) override;
        void keyPressEvent(QKeyEvent* event) override;
        bool event(QEvent* event) override;

    private:
        ChoiceGroup* const  m_group;
        const int           m_index;
    };

    //
    // A group of mutually exclusive choices. The arrow keys move the selection, only the selected
    // choice is in the Tab chain.
    //
    class ChoiceGroup
        : public QWidget
    {
        Q_OBJECT

    public:
        int AddItem(const QString& text, const QVariant& data = {});

        int Count() const noexcept;
        int CurrentIndex() const noexcept;
        QVariant CurrentData() const;
        QVariant ItemData(int index) const;
        QString ItemText(int index) const;
        int FindData(const QVariant& data) const;

        // (doesn't emit Activated)
        void SetCurrentIndex(int index);

        // the accessible name of the group (each choice is named by its text)
        void SetGroupName(const QString& name);

    signals:
        void CurrentIndexChanged(int index);    // any change
        void Activated(int index);              // changed by the user

    protected:
        explicit ChoiceGroup(QWidget* parent);

        virtual void LayoutChoices() = 0;
        virtual void PaintChoice(QPainter& painter, const ChoiceButton* button) const = 0;
        virtual void SelectionChanged(int previous, bool animate);

        void resizeEvent(QResizeEvent* event) override;
        void changeEvent(QEvent* event) override;

        QList<ChoiceButton*>    m_buttons;
        QList<QVariant>         m_data;
        int                     m_current{ -1 };

    private:
        friend class ChoiceButton;

        void Activate(int index, bool byKeyboard);
        void UpdateFocusPolicies();
    };

    // a segmented control: the segments (as wide as their texts) on a track, the selection slides
    class SegmentedControl
        : public ChoiceGroup
    {
        Q_OBJECT

    public:
        explicit SegmentedControl(QWidget* parent = nullptr);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        void LayoutChoices() override;
        void PaintChoice(QPainter& painter, const ChoiceButton* button) const override;
        void SelectionChanged(int previous, bool animate) override;
        void paintEvent(QPaintEvent* event) override;

    private:
        QRectF ThumbRectFor(int index) const;
        int SegmentWidth(int index) const;

        QRectF              m_thumb;
        QVariantAnimation*  m_thumbAnimation;
    };

    // capsule "chips" which wrap into rows (e.g. equalizer presets)
    class ChipGroup
        : public ChoiceGroup
    {
        Q_OBJECT

    public:
        explicit ChipGroup(QWidget* parent = nullptr);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;
        bool hasHeightForWidth() const override;
        int heightForWidth(int width) const override;

    protected:
        void LayoutChoices() override;
        void PaintChoice(QPainter& painter, const ChoiceButton* button) const override;

    private:
        int ChipWidth(int index) const;
        int Arrange(int width, bool apply) const;
    };

    //
    // A slider with a rounded track, a filled part and a round knob.
    // Bipolar: the fill starts at 0 (equalizer gains), otherwise at the minimum.
    //
    class Slider
        : public QSlider
    {
        Q_OBJECT

    public:
        explicit Slider(Qt::Orientation orientation, QWidget* parent = nullptr);

        void SetBipolar(bool bipolar);

        // the fill and the knob in the text color instead of the accent (progress and volume)
        void SetNeutral(bool neutral);

    protected:
        void paintEvent(QPaintEvent* event) override;
        bool event(QEvent* event) override;

        // a bipolar slider (a gain) goes back to its middle
        void mouseDoubleClickEvent(QMouseEvent* event) override;

    private:
        bool m_bipolar{ false };
        bool m_neutral{ false };
    };

    // a combo box drawn as a Windows 11 field with a chevron
    class ComboBox
        : public QComboBox
    {
        Q_OBJECT

    public:
        explicit ComboBox(QWidget* parent = nullptr);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;
        void showPopup() override;
        void hidePopup() override;

    protected:
        void paintEvent(QPaintEvent* event) override;
        bool event(QEvent* event) override;
    };

    // a single line label which elides its text instead of growing (the full text in the tooltip)
    class ElidedLabel
        : public QLabel
    {
        Q_OBJECT

    public:
        explicit ElidedLabel(QWidget* parent = nullptr);

        void SetElideMode(Qt::TextElideMode mode);
        void SetAutoToolTip(bool autoToolTip);

        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        bool event(QEvent* event) override;

    private:
        void UpdateToolTip();

        Qt::TextElideMode   m_mode{ Qt::ElideRight };
        bool                m_autoToolTip{ true };
    };

    // a thin rounded bar (playback progress, volume level); no value: just the track
    class LevelBar
        : public QWidget
    {
        Q_OBJECT

    public:
        explicit LevelBar(QWidget* parent = nullptr);

        void SetValue(std::optional<qreal> value, bool animate);
        std::optional<qreal> Value() const noexcept;

        void SetColors(const QColor& track, const QColor& fill);
        void SetThickness(qreal thickness);

        QSize sizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;

    private:
        std::optional<qreal>    m_value;
        qreal                   m_shown{ 0. };
        QColor                  m_track;
        QColor                  m_fill;
        qreal                   m_thickness{ 4. };
        QVariantAnimation*      m_animation;
    };
}

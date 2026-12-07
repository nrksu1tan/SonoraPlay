#pragma once

#include <QColor>
#include <QFont>
#include <QHash>
#include <QObject>
#include <QPointer>

#include <optional>

class QApplication;
class QWidget;

//
// The look of Sonora Play in one place: colors (light/dark, following the Windows app theme live),
// fonts, the widget style and the integration with the Windows window frame (DWM).
// With Windows high contrast on, the plain native look is used instead.
// GUI thread only.
//
namespace ui
{
    enum class Scheme
    {
        Light,
        Dark
    };

    // semantic colors of the current scheme
    struct Colors
    {
        QColor window;          // background of the windows
        QColor surface;         // cards and their rows
        QColor surfaceRaised;   // menus, popups, tooltips
        QColor separator;       // between rows
        QColor border;          // hairline around raised surfaces and controls
        QColor control;         // background of text fields, combo boxes and buttons
        QColor text;            // primary text and glyphs
        QColor textSecondary;
        QColor textTertiary;
        QColor fill;            // subtle fill: hovered items, the track of segmented controls
        QColor fillHover;
        QColor fillPressed;
        QColor toggleOff;       // the empty part of slider tracks
        QColor thumb;           // the selected segment
        QColor accent;
        QColor accentHover;
        QColor accentPressed;
        QColor onAccent;        // text on the accent color
        QColor accentText;      // links and other accent-colored text
        QColor focusRing;
        QColor highlight;       // hovered menu items
        QColor success;
        QColor warning;
        QColor danger;
        QColor shadow;

        // the turntable of the main window
        QColor mat;             // the platter's mat around the record
        QColor plinth;          // the base of the tone arm
        QColor play;            // the play/pause button
        QColor onPlay;
    };

    // the color scheme the user has picked
    enum class SchemePreference
    {
        System,     // the Windows app theme
        Light,
        Dark
    };

    enum class TextStyle
    {
        LargeTitle,     // 28 px, display, semibold (page titles, the track title)
        Title,          // 20 px, display, semibold (the track title)
        Title2,         // 17 px, display, semibold
        Headline,       // 14 px, semibold
        Body,           // 14 px
        Callout,        // 13 px
        Footnote,       // 12 px
        Caption,        // 11 px
    };

    class Theme
        : public QObject
    {
        Q_OBJECT

    public:
        static Theme& Instance();

        // Installs the style, the palette and the fonts, and follows the Windows app theme from now on.
        void Install(QApplication* app);

        // Preview: a fixed scheme instead of the Windows app theme (and no animations).
        void SetPreviewMode(std::optional<Scheme> scheme);

        // the user's choice: the Windows app theme, or always light or dark
        void SetSchemePreference(SchemePreference preference);
        SchemePreference GetSchemePreference() const noexcept;

        Scheme GetScheme() const noexcept;
        bool IsDark() const noexcept;

        // Windows high contrast: the native look, the custom widgets use the system colors
        bool IsHighContrast() const noexcept;

        // Windows "Animation effects" (and not in the preview)
        bool AnimationsEnabled() const noexcept;

        const Colors& GetColors() const noexcept;

        static QFont Font(TextStyle style);

        // DWM: dark/light title bar, rounded corners and (Windows 11) a caption color which matches
        // the window's background. Applied whenever the window is (re-)created and on theme changes.
        // captionColor: empty for the window color of the theme.
        void RegisterWindow(QWidget* window, std::optional<QColor> captionColor = {});
        void SetCaptionColor(QWidget* window, std::optional<QColor> captionColor);

    signals:
        // the scheme, the high contrast mode or the colors have changed (the palette is updated already)
        void Changed();

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        Theme() = default;

        void Refresh(bool force);
        void Apply();
        void ApplyWindowChrome(QWidget* window);
        void ApplyPopupChrome(QWidget* popup);
        QString StyleSheet() const;

        class NativeFilter;

        QApplication*                   m_app{ nullptr };
        QString                         m_nativeStyle;
        std::optional<Scheme>           m_previewScheme;
        SchemePreference                m_preference{ SchemePreference::System };
        bool                            m_preview{ false };
        Scheme                          m_scheme{ Scheme::Light };
        bool                            m_highContrast{ false };
        bool                            m_applied{ false };
        Colors                          m_colors;
        QHash<QWidget*, std::optional<QColor>> m_windows;
        NativeFilter*                   m_nativeFilter{ nullptr };
    };

    // shorthand for the current colors
    inline const Colors& Palette()
    {
        return Theme::Instance().GetColors();
    }

    // a keyboard focus ring is shown (focus has moved by the keyboard in this window)
    bool ShowsFocusRing(const QWidget* widget);
}

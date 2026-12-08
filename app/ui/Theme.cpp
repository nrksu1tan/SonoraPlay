#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>

#include "ui/Theme.h"
#include "ui/Style.h"
#include "ui/Graphics.h"

#include <QAbstractNativeEventFilter>
#include <QApplication>
#include <QFontDatabase>
#include <QStyleFactory>
#include <QStyleHints>
#include <QTimer>
#include <QWidget>

#pragma comment(lib, "dwmapi.lib")

namespace ui
{
    namespace
    {
        // (attributes of newer Windows SDKs: their values are used, so the code builds with older SDKs as well)
        constexpr DWORD AttrImmersiveDarkModeOld = 19;  // Windows 10 1809..1909
        constexpr DWORD AttrImmersiveDarkMode = 20;
        constexpr DWORD AttrWindowCornerPreference = 33;
        constexpr DWORD AttrCaptionColor = 35;
        constexpr DWORD AttrTextColor = 36;
        constexpr DWORD CornerRound = 2;
        constexpr DWORD CornerRoundSmall = 3;
        constexpr COLORREF ColorDefault = 0xFFFFFFFF;

        // the colors of the Windows 11 apps: neutral surfaces, the Windows blue as the accent
        Colors LightColors()
        {
            Colors c;
            c.window = QColor(0xF3, 0xF3, 0xF3);
            c.surface = QColor(0xFF, 0xFF, 0xFF);
            c.surfaceRaised = QColor(0xF9, 0xF9, 0xF9);
            c.separator = QColor(0, 0, 0, 20);
            c.border = QColor(0, 0, 0, 31);
            c.control = QColor(0xFF, 0xFF, 0xFF);
            c.text = QColor(0x1B, 0x1B, 0x1B);
            c.textSecondary = QColor(0x5F, 0x63, 0x68);
            c.textTertiary = QColor(0x83, 0x86, 0x8B);
            c.fill = QColor(0, 0, 0, 13);
            c.fillHover = QColor(0, 0, 0, 20);
            c.fillPressed = QColor(0, 0, 0, 28);
            c.toggleOff = QColor(0, 0, 0, 36);
            c.thumb = QColor(0xFF, 0xFF, 0xFF);
            c.accent = QColor(0x00, 0x5F, 0xB8);
            c.accentHover = QColor(0x19, 0x6E, 0xBF);
            c.accentPressed = QColor(0x31, 0x7C, 0xC4);
            c.onAccent = QColor(0xFF, 0xFF, 0xFF);
            c.accentText = QColor(0x00, 0x5F, 0xB8);
            c.focusRing = QColor(0x1B, 0x1B, 0x1B);
            c.highlight = QColor(0, 0, 0, 13);
            c.success = QColor(0x1A, 0x7F, 0x37);
            c.warning = QColor(0x9D, 0x5D, 0x00);
            c.danger = QColor(0xC4, 0x2B, 0x1C);
            c.shadow = QColor(0, 0, 0, 64);
            c.mat = QColor(0xDC, 0xDC, 0xDE);
            c.plinth = QColor(0xE4, 0xE4, 0xE6);
            c.play = QColor(0x1B, 0x1B, 0x1B);
            c.onPlay = QColor(0xFF, 0xFF, 0xFF);
            return c;
        }

        Colors DarkColors()
        {
            Colors c;
            c.window = QColor(0x1F, 0x20, 0x23);
            c.surface = QColor(0x27, 0x28, 0x2C);
            c.surfaceRaised = QColor(0x2C, 0x2C, 0x2F);
            c.separator = QColor(255, 255, 255, 18);
            c.border = QColor(255, 255, 255, 23);
            c.control = QColor(0x2D, 0x2E, 0x32);
            c.text = QColor(0xF1, 0xF1, 0xF1);
            c.textSecondary = QColor(0xA9, 0xAB, 0xAF);
            c.textTertiary = QColor(0x7F, 0x82, 0x87);
            c.fill = QColor(255, 255, 255, 15);
            c.fillHover = QColor(255, 255, 255, 22);
            c.fillPressed = QColor(255, 255, 255, 30);
            c.toggleOff = QColor(255, 255, 255, 41);
            c.thumb = QColor(0x3A, 0x3B, 0x40);
            c.accent = QColor(0x60, 0xCD, 0xFF);
            c.accentHover = QColor(0x5A, 0xBD, 0xEB);
            c.accentPressed = QColor(0x53, 0xAE, 0xD8);
            c.onAccent = QColor(0x00, 0x00, 0x00);
            c.accentText = QColor(0x60, 0xCD, 0xFF);
            c.focusRing = QColor(0xF1, 0xF1, 0xF1);
            c.highlight = QColor(255, 255, 255, 15);
            c.success = QColor(0x3F, 0xB9, 0x50);
            c.warning = QColor(0xFC, 0xE1, 0x00);
            c.danger = QColor(0xFF, 0x99, 0xA4);
            c.shadow = QColor(0, 0, 0, 110);
            c.mat = QColor(0x2A, 0x2B, 0x2F);
            c.plinth = QColor(0x2E, 0x2F, 0x33);
            c.play = QColor(0xF1, 0xF1, 0xF1);
            c.onPlay = QColor(0x11, 0x11, 0x11);
            return c;
        }

        // high contrast: the system colors only
        Colors SystemColors(const QPalette& p)
        {
            Colors c;
            c.window = p.color(QPalette::Window);
            c.surface = p.color(QPalette::Base);
            c.surfaceRaised = p.color(QPalette::Base);
            c.separator = p.color(QPalette::WindowText);
            c.border = p.color(QPalette::WindowText);
            c.control = p.color(QPalette::Base);
            c.text = p.color(QPalette::WindowText);
            c.textSecondary = p.color(QPalette::WindowText);
            c.textTertiary = p.color(QPalette::Disabled, QPalette::WindowText);
            c.fill = p.color(QPalette::Button);
            c.fillHover = p.color(QPalette::Button);
            c.fillPressed = p.color(QPalette::Button);
            c.toggleOff = p.color(QPalette::Button);
            c.thumb = p.color(QPalette::Highlight);
            c.accent = p.color(QPalette::Highlight);
            c.accentHover = p.color(QPalette::Highlight);
            c.accentPressed = p.color(QPalette::Highlight);
            c.onAccent = p.color(QPalette::HighlightedText);
            c.accentText = p.color(QPalette::Link);
            c.focusRing = p.color(QPalette::Highlight);
            c.highlight = p.color(QPalette::Highlight);
            c.success = p.color(QPalette::Highlight);
            c.warning = p.color(QPalette::Highlight);
            c.danger = p.color(QPalette::Highlight);
            c.shadow = Qt::transparent;
            c.mat = p.color(QPalette::Window);
            c.plinth = p.color(QPalette::Button);
            c.play = p.color(QPalette::Highlight);
            c.onPlay = p.color(QPalette::HighlightedText);
            return c;
        }

        QPalette MakePalette(const Colors& c, bool dark)
        {
            QPalette p;

            const auto set = [&p](QPalette::ColorRole role, const QColor& color, const QColor& disabled)
            {
                p.setColor(QPalette::Active, role, color);
                p.setColor(QPalette::Inactive, role, color);
                p.setColor(QPalette::Disabled, role, disabled);
            };
            // solid versions of the translucent colors (some widgets need opaque ones)
            const QColor solidFill = gfx::Mix(c.surface, QColor(c.fill.red(), c.fill.green(), c.fill.blue()), c.fill.alphaF());
            const QColor disabledText = gfx::Mix(c.surface, QColor(c.text.red(), c.text.green(), c.text.blue()), 0.38);

            set(QPalette::Window, c.window, c.window);
            set(QPalette::WindowText, c.text, disabledText);
            set(QPalette::Base, c.surface, c.surface);
            set(QPalette::AlternateBase, c.window, c.window);
            set(QPalette::Text, c.text, disabledText);
            set(QPalette::Button, solidFill, solidFill);
            set(QPalette::ButtonText, c.text, disabledText);
            set(QPalette::BrightText, Qt::white, Qt::white);
            set(QPalette::Highlight, c.accent, gfx::Mix(c.surface, c.accent, 0.4));
            set(QPalette::HighlightedText, c.onAccent, c.onAccent);
            set(QPalette::ToolTipBase, c.surfaceRaised, c.surfaceRaised);
            set(QPalette::ToolTipText, c.text, c.text);
            set(QPalette::PlaceholderText, c.textTertiary, c.textTertiary);
            set(QPalette::Link, c.accentText, c.accentText);
            set(QPalette::LinkVisited, c.accentText, c.accentText);
            set(QPalette::Accent, c.accent, c.accent);

            // bevels of the Fusion base style
            set(QPalette::Light, dark ? QColor(0x4A, 0x4A, 0x50) : Qt::white, dark ? QColor(0x4A, 0x4A, 0x50) : Qt::white);
            set(QPalette::Midlight, dark ? QColor(0x3A, 0x3A, 0x40) : QColor(0xE8, 0xE8, 0xEC), dark ? QColor(0x3A, 0x3A, 0x40) : QColor(0xE8, 0xE8, 0xEC));
            set(QPalette::Mid, dark ? QColor(0x2E, 0x2E, 0x33) : QColor(0xC7, 0xC7, 0xCC), dark ? QColor(0x2E, 0x2E, 0x33) : QColor(0xC7, 0xC7, 0xCC));
            set(QPalette::Dark, dark ? QColor(0x14, 0x14, 0x16) : QColor(0xA0, 0xA0, 0xA6), dark ? QColor(0x14, 0x14, 0x16) : QColor(0xA0, 0xA0, 0xA6));
            set(QPalette::Shadow, Qt::black, Qt::black);
            return p;
        }

        QString Css(const QColor& color)
        {
            return QStringLiteral("rgba(%1,%2,%3,%4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
        }

        bool QueryHighContrast() noexcept
        {
            HIGHCONTRASTW hc{};
            hc.cbSize = sizeof(hc);
            return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
        }

        const QStringList& DisplayFamilies()
        {
            static const QStringList families = []()
            {
                QStringList result;

                for (const auto& family : { QStringLiteral("Segoe UI Variable Display"), QStringLiteral("Segoe UI Variable") })
                {
                    if (QFontDatabase::hasFamily(family))
                    {
                        result << family;
                        break;
                    }
                }
                result << QStringLiteral("Segoe UI");
                return result;
            }();
            return families;
        }

        const QStringList& TextFamilies()
        {
            static const QStringList families = []()
            {
                QStringList result;

                for (const auto& family : { QStringLiteral("Segoe UI Variable Text"), QStringLiteral("Segoe UI Variable") })
                {
                    if (QFontDatabase::hasFamily(family))
                    {
                        result << family;
                        break;
                    }
                }
                result << QStringLiteral("Segoe UI");
                return result;
            }();
            return families;
        }
    }

    // Windows broadcasts changes of the high contrast mode and of the animation setting
    class Theme::NativeFilter
        : public QAbstractNativeEventFilter
    {
    public:
        explicit NativeFilter(Theme* theme)
            : m_theme{ theme }
        {
        }

        bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr*) override
        {
            if (message && eventType == "windows_generic_MSG")
            {
                const MSG* msg = static_cast<const MSG*>(message);

                if (msg->message == WM_SETTINGCHANGE || msg->message == WM_SYSCOLORCHANGE || msg->message == WM_THEMECHANGED)
                {
                    if (!m_pending)
                    {
                        // (the message arrives for every top-level window: once is enough)
                        m_pending = true;
                        QTimer::singleShot(50, m_theme, [this]()
                            {
                                m_pending = false;
                                m_theme->Refresh(false);
                            });
                    }
                }
            }
            return false;
        }

    private:
        Theme* const    m_theme;
        bool            m_pending{ false };
    };

    Theme& Theme::Instance()
    {
        static Theme* theme = new Theme;
        return *theme;
    }

    void Theme::Install(QApplication* app)
    {
        if (m_app)
        {
            return;
        }
        m_app = app;
        m_nativeStyle = app->style() ? app->style()->name() : QString{};

        connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme)
            {
                Refresh(false);
            });

        m_nativeFilter = new NativeFilter(this);
        app->installNativeEventFilter(m_nativeFilter);

        // (re-)created windows get the window frame of the theme, popups the rounded corners of Windows 11
        app->installEventFilter(this);

        Refresh(true);
    }

    void Theme::SetPreviewMode(std::optional<Scheme> scheme)
    {
        m_preview = scheme.has_value();
        m_previewScheme = scheme;
        Refresh(true);
    }

    void Theme::SetSchemePreference(SchemePreference preference)
    {
        if (m_preference != preference)
        {
            m_preference = preference;
            Refresh(false);
        }
    }

    SchemePreference Theme::GetSchemePreference() const noexcept
    {
        return m_preference;
    }

    Scheme Theme::GetScheme() const noexcept
    {
        return m_scheme;
    }

    bool Theme::IsDark() const noexcept
    {
        return m_scheme == Scheme::Dark;
    }

    bool Theme::IsHighContrast() const noexcept
    {
        return m_highContrast;
    }

    bool Theme::AnimationsEnabled() const noexcept
    {
        if (m_preview)
        {
            return false;
        }
        BOOL enabled = TRUE;

        if (!::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
        {
            return true;
        }
        return enabled != FALSE;
    }

    const Colors& Theme::GetColors() const noexcept
    {
        return m_colors;
    }

    QFont Theme::Font(TextStyle style)
    {
        QFont font;
        bool display = false;
        int pixelSize = 14;
        QFont::Weight weight = QFont::Normal;

        switch (style)
        {
        case TextStyle::LargeTitle:
            display = true;
            pixelSize = 28;
            weight = QFont::DemiBold;
            break;

        case TextStyle::Title:
            display = true;
            pixelSize = 20;
            weight = QFont::DemiBold;
            break;

        case TextStyle::Title2:
            display = true;
            pixelSize = 17;
            weight = QFont::DemiBold;
            break;

        case TextStyle::Headline:
            pixelSize = 14;
            weight = QFont::DemiBold;
            break;

        case TextStyle::Body:
            pixelSize = 14;
            break;

        case TextStyle::Callout:
            pixelSize = 13;
            break;

        case TextStyle::Footnote:
            pixelSize = 12;
            break;

        case TextStyle::Caption:
            pixelSize = 11;
            break;
        }
        font.setFamilies(display ? DisplayFamilies() : TextFamilies());
        font.setPixelSize(pixelSize);
        font.setWeight(weight);
        return font;
    }

    void Theme::RegisterWindow(QWidget* window, std::optional<QColor> captionColor)
    {
        if (!window)
        {
            return;
        }
        const bool known = m_windows.contains(window);
        m_windows.insert(window, captionColor);

        if (!known)
        {
            connect(window, &QObject::destroyed, this, [this](QObject* object)
                {
                    m_windows.remove(static_cast<QWidget*>(object));
                });
        }
        ApplyWindowChrome(window);
    }

    void Theme::SetCaptionColor(QWidget* window, std::optional<QColor> captionColor)
    {
        auto entry = m_windows.find(window);

        if (entry == m_windows.end())
        {
            RegisterWindow(window, captionColor);
            return;
        }
        if (entry.value() != captionColor)
        {
            entry.value() = captionColor;
            ApplyWindowChrome(window);
        }
    }

    bool Theme::eventFilter(QObject* watched, QEvent* event)
    {
        const auto type = event->type();

        if ((type == QEvent::Show || type == QEvent::WinIdChange) && watched->isWidgetType())
        {
            QWidget* widget = static_cast<QWidget*>(watched);

            if (widget->isWindow())
            {
                if (m_windows.contains(widget))
                {
                    ApplyWindowChrome(widget);
                }
                else if (type == QEvent::Show)
                {
                    const auto windowType = widget->windowType();

                    if (windowType == Qt::Popup || windowType == Qt::ToolTip)
                    {
                        ApplyPopupChrome(widget);
                    }
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }

    void Theme::Refresh(bool force)
    {
        Scheme scheme = Scheme::Light;

        if (m_previewScheme)
        {
            scheme = *m_previewScheme;
        }
        else if (m_preference != SchemePreference::System)
        {
            scheme = m_preference == SchemePreference::Dark ? Scheme::Dark : Scheme::Light;
        }
        else if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark)
        {
            scheme = Scheme::Dark;
        }
        const bool highContrast = !m_preview && QueryHighContrast();

        if (!force && m_applied && scheme == m_scheme && highContrast == m_highContrast)
        {
            return;
        }
        m_scheme = scheme;
        m_highContrast = highContrast;
        Apply();
    }

    void Theme::Apply()
    {
        if (!m_app)
        {
            return;
        }
        static QFont nativeFont = m_app->font();

        // (the style sheet is set last: it's built on top of the style)
        m_app->setStyleSheet({});

        if (m_highContrast)
        {
            if (m_applied || !m_app->style() || m_app->style()->name() != m_nativeStyle)
            {
                if (QStyle* native = QStyleFactory::create(m_nativeStyle))
                {
                    m_app->setStyle(native);
                }
            }
            // the system palette
            m_app->setPalette(QPalette());
            m_app->setFont(nativeFont);
            m_colors = SystemColors(m_app->palette());
        }
        else
        {
            if (!qobject_cast<Style*>(m_app->style()))
            {
                m_app->setStyle(new Style(QStyleFactory::create(QStringLiteral("Fusion"))));
            }
            m_colors = m_scheme == Scheme::Dark ? DarkColors() : LightColors();
            m_app->setPalette(MakePalette(m_colors, m_scheme == Scheme::Dark));
            m_app->setFont(Font(TextStyle::Body));
            m_app->setStyleSheet(StyleSheet());
        }
        m_applied = true;

        for (auto window = m_windows.cbegin(); window != m_windows.cend(); ++window)
        {
            ApplyWindowChrome(window.key());
        }
        emit Changed();
    }

    QString Theme::StyleSheet() const
    {
        const Colors& c = m_colors;
        const QColor scroll = gfx::WithAlpha(c.text, IsDark() ? 0.28 : 0.26);
        const QColor scrollHover = gfx::WithAlpha(c.text, IsDark() ? 0.45 : 0.42);

        QString css = QStringLiteral(R"(
QToolTip { color: @text; background-color: @raised; border: 1px solid @border; padding: 5px 8px; }
QLineEdit { background-color: @control; color: @text; border: 1px solid @border; border-bottom: 1px solid @underline;
    border-radius: 6px; padding: 5px 10px; selection-background-color: @accent; selection-color: @onAccent; }
QLineEdit:hover { background-color: @controlHover; }
QLineEdit:focus { background-color: @focusField; border-bottom: 2px solid @accent; padding-bottom: 4px; }
QLineEdit:disabled { color: @tertiary; }
QPlainTextEdit { background-color: @control; color: @text; border: 1px solid @border; border-bottom: 1px solid @underline;
    border-radius: 6px; padding: 4px 6px; selection-background-color: @accent; selection-color: @onAccent; }
QPlainTextEdit:focus { background-color: @focusField; border-bottom: 2px solid @accent; }
QPlainTextEdit[readOnly="true"] { background-color: @fill; color: @secondary; border-bottom: 1px solid @border; }
QScrollArea { background: transparent; border: none; }
QScrollBar:vertical { background: transparent; width: 12px; margin: 3px 1px 3px 0px; }
QScrollBar::handle:vertical { background: @scroll; border-radius: 3px; min-height: 40px; margin: 0px 3px; }
QScrollBar::handle:vertical:hover, QScrollBar::handle:vertical:pressed { background: @scrollHover; border-radius: 4px; margin: 0px 2px; }
QScrollBar:horizontal { background: transparent; height: 12px; margin: 0px 3px 1px 3px; }
QScrollBar::handle:horizontal { background: @scroll; border-radius: 3px; min-width: 40px; margin: 3px 0px; }
QScrollBar::handle:horizontal:hover, QScrollBar::handle:horizontal:pressed { background: @scrollHover; border-radius: 4px; margin: 2px 0px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0px; height: 0px; border: none; background: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }
QComboBox QAbstractItemView { background-color: @raised; color: @text; border: 1px solid @border; padding: 4px;
    outline: 0px; selection-background-color: @highlight; selection-color: @text; }
QComboBox QAbstractItemView::item { min-height: 32px; padding: 0px 8px; border-radius: 4px; }
)");
        css.replace(QStringLiteral("@scrollHover"), Css(scrollHover));
        css.replace(QStringLiteral("@scroll"), Css(scroll));
        css.replace(QStringLiteral("@controlHover"), Css(gfx::Mix(c.control, QColor(c.fill.red(), c.fill.green(), c.fill.blue()), c.fill.alphaF())));
        css.replace(QStringLiteral("@control"), Css(c.control));
        css.replace(QStringLiteral("@underline"), Css(gfx::WithAlpha(c.text, IsDark() ? 0.42 : 0.45)));
        css.replace(QStringLiteral("@focusField"), Css(IsDark() ? QColor(0x1F, 0x20, 0x23) : QColor(0xFF, 0xFF, 0xFF)));
        css.replace(QStringLiteral("@fillHover"), Css(c.fillHover));
        css.replace(QStringLiteral("@fill"), Css(c.fill));
        css.replace(QStringLiteral("@text"), Css(c.text));
        css.replace(QStringLiteral("@raised"), Css(c.surfaceRaised));
        css.replace(QStringLiteral("@border"), Css(c.border));
        css.replace(QStringLiteral("@surface"), Css(c.surface));
        css.replace(QStringLiteral("@accent"), Css(c.accent));
        css.replace(QStringLiteral("@onAccent"), Css(c.onAccent));
        css.replace(QStringLiteral("@tertiary"), Css(c.textTertiary));
        css.replace(QStringLiteral("@secondary"), Css(c.textSecondary));
        css.replace(QStringLiteral("@highlight"), Css(c.highlight));
        return css;
    }

    void Theme::ApplyWindowChrome(QWidget* window)
    {
        if (!window || !window->isWindow() || !window->internalWinId())
        {
            return;
        }
        const HWND hwnd = reinterpret_cast<HWND>(window->internalWinId());

        BOOL dark = IsDark() && !m_highContrast ? TRUE : FALSE;

        if (FAILED(::DwmSetWindowAttribute(hwnd, AttrImmersiveDarkMode, &dark, sizeof(dark))))
        {
            ::DwmSetWindowAttribute(hwnd, AttrImmersiveDarkModeOld, &dark, sizeof(dark));
        }
        // Windows 11 only (the calls fail harmlessly on Windows 10)
        const DWORD corner = CornerRound;
        ::DwmSetWindowAttribute(hwnd, AttrWindowCornerPreference, &corner, sizeof(corner));

        COLORREF caption = ColorDefault;
        COLORREF text = ColorDefault;

        if (!m_highContrast)
        {
            const auto entry = m_windows.constFind(window);
            const QColor color = entry != m_windows.cend() && entry.value().has_value() ? *entry.value() : m_colors.window;

            caption = RGB(color.red(), color.green(), color.blue());
            text = gfx::Luminance(color) > 0.18 ? RGB(0x1C, 0x1C, 0x1E) : RGB(0xF4, 0xF4, 0xF6);
        }
        ::DwmSetWindowAttribute(hwnd, AttrCaptionColor, &caption, sizeof(caption));
        ::DwmSetWindowAttribute(hwnd, AttrTextColor, &text, sizeof(text));
    }

    void Theme::ApplyPopupChrome(QWidget* popup)
    {
        // our menus draw their own rounded, translucent surface
        if (!popup->internalWinId() || popup->testAttribute(Qt::WA_TranslucentBackground))
        {
            return;
        }
        const DWORD corner = m_highContrast ? 0 : CornerRoundSmall;
        ::DwmSetWindowAttribute(reinterpret_cast<HWND>(popup->internalWinId()), AttrWindowCornerPreference, &corner, sizeof(corner));
    }

    bool ShowsFocusRing(const QWidget* widget)
    {
        return widget && widget->hasFocus() && widget->window() && widget->window()->testAttribute(Qt::WA_KeyboardFocusChange);
    }
}

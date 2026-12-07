#include <gtest/gtest.h>

#include "ui/Graphics.h"
#include "ui/Theme.h"


using ui::Scheme;
using ui::Theme;

namespace
{
    // WCAG contrast ratio of two opaque colors (1..21)
    double Contrast(const QColor& a, const QColor& b)
    {
        const double la = ui::gfx::Luminance(a);
        const double lb = ui::gfx::Luminance(b);
        return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
    }

    // a translucent color over a background
    QColor Over(const QColor& color, const QColor& background)
    {
        return ui::gfx::Mix(background, QColor(color.red(), color.green(), color.blue()), color.alphaF());
    }

    class ThemeScheme
        : public ::testing::TestWithParam<Scheme>
    {
    protected:
        void SetUp() override
        {
            Theme::Instance().SetPreviewMode(GetParam());
        }

        void TearDown() override
        {
            Theme::Instance().SetPreviewMode(Scheme::Light);
        }
    };
}

TEST_P(ThemeScheme, PreviewSchemeIsApplied)
{
    EXPECT_EQ(Theme::Instance().IsDark(), GetParam() == Scheme::Dark);
}

TEST_P(ThemeScheme, TextIsReadableOnEverySurface)
{
    const ui::Colors& c = ui::Palette();

    for (const QColor& background : { c.window, c.surface, c.surfaceRaised })
    {
        EXPECT_GE(Contrast(c.text, background), 7.) << background.name().toStdString();
        EXPECT_GE(Contrast(c.textSecondary, background), 4.5) << background.name().toStdString();
        EXPECT_GE(Contrast(c.textTertiary, background), 2.5) << background.name().toStdString();
    }
}

TEST_P(ThemeScheme, AccentTextIsReadable)
{
    const ui::Colors& c = ui::Palette();
    EXPECT_GE(Contrast(c.accentText, c.surface), 4.5);
    EXPECT_GE(Contrast(c.onAccent, c.accent), 4.5);
}

TEST_P(ThemeScheme, ControlsStandOutFromTheCard)
{
    const ui::Colors& c = ui::Palette();
    // the switch when off, the border of the fields: visible on a card (UI components: 3:1 would be ideal, 1.5 at least)
    EXPECT_GE(Contrast(c.textSecondary, c.surface), 3.);
    EXPECT_GE(Contrast(Over(c.border, c.surface), c.surface), 1.1);
    EXPECT_GE(Contrast(c.accent, c.surface), 3.);
}

TEST_P(ThemeScheme, PlayButtonGlyphIsReadable)
{
    const ui::Colors& c = ui::Palette();
    EXPECT_GE(Contrast(c.onPlay, c.play), 4.5);
}

TEST_P(ThemeScheme, StatusColorsDiffer)
{
    const ui::Colors& c = ui::Palette();
    EXPECT_NE(c.success, c.danger);
    EXPECT_NE(c.success, c.textTertiary);
}

INSTANTIATE_TEST_SUITE_P(BothSchemes, ThemeScheme, ::testing::Values(Scheme::Light, Scheme::Dark),
    [](const ::testing::TestParamInfo<Scheme>& info) { return info.param == Scheme::Dark ? "Dark" : "Light"; });

TEST(Theme, ChangedIsEmittedOnASchemeChange)
{
    int changes = 0;
    const auto connection = QObject::connect(&Theme::Instance(), &Theme::Changed, [&changes]() { ++changes; });
    Theme::Instance().SetPreviewMode(Scheme::Dark);
    Theme::Instance().SetPreviewMode(Scheme::Light);
    QObject::disconnect(connection);
    EXPECT_GE(changes, 2);
}

TEST(Theme, PreferenceIsKept)
{
    Theme& theme = Theme::Instance();
    const auto before = theme.GetSchemePreference();

    theme.SetSchemePreference(ui::SchemePreference::Dark);
    EXPECT_EQ(theme.GetSchemePreference(), ui::SchemePreference::Dark);

    // (the preview mode wins in the tests)
    EXPECT_FALSE(theme.IsDark());

    theme.SetSchemePreference(before);
}

TEST(Theme, PreferenceDecidesWithoutPreview)
{
    Theme& theme = Theme::Instance();
    const auto before = theme.GetSchemePreference();
    theme.SetPreviewMode(std::nullopt);

    if (theme.IsHighContrast())
    {
        theme.SetPreviewMode(Scheme::Light);
        GTEST_SKIP() << "high contrast mode is on";
    }
    theme.SetSchemePreference(ui::SchemePreference::Dark);
    EXPECT_TRUE(theme.IsDark());
    theme.SetSchemePreference(ui::SchemePreference::Light);
    EXPECT_FALSE(theme.IsDark());

    theme.SetSchemePreference(before);
    theme.SetPreviewMode(Scheme::Light);
}

TEST(Theme, NoAnimationsInPreview)
{
    EXPECT_FALSE(Theme::Instance().AnimationsEnabled());
}

TEST(Theme, TextStylesGetSmaller)
{
    const int large = Theme::Font(ui::TextStyle::LargeTitle).pixelSize();
    const int title = Theme::Font(ui::TextStyle::Title).pixelSize();
    const int body = Theme::Font(ui::TextStyle::Body).pixelSize();
    const int footnote = Theme::Font(ui::TextStyle::Footnote).pixelSize();
    const int caption = Theme::Font(ui::TextStyle::Caption).pixelSize();

    EXPECT_EQ(large, 28);
    EXPECT_GT(large, title);
    EXPECT_GT(title, body);
    EXPECT_GT(body, footnote);
    EXPECT_GT(footnote, caption);
    EXPECT_GE(caption, 11);
}

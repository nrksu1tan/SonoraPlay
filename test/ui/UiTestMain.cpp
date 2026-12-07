#include <gtest/gtest.h>

#include <QApplication>

#include <spdlog/spdlog.h>

#include "ui/Controls.h"
#include "ui/Grouped.h"
#include "ui/Theme.h"

// the UI tests need a QApplication (the windows are shown off screen), with the theme of the app
int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);

    QApplication app(argc, argv);
    spdlog::set_level(spdlog::level::warn);

    ui::Theme& theme = ui::Theme::Instance();
    theme.SetPreviewMode(ui::Scheme::Light);
    theme.Install(&app);
    ui::InstallAccessibility();
    ui::ToggleSwitch::SetStateTexts(QStringLiteral("On"), QStringLiteral("Off"));
    ui::HelpButton::SetAccessibleTemplate(QStringLiteral("More about %1"));

    return RUN_ALL_TESTS();
}

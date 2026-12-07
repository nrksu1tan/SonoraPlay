#pragma once

#include <QApplication>
#include <QImage>
#include <QString>
#include <QWidget>

#include "LayerCake.h"
#include "SettingsDlg.h"

namespace ui
{
    class Row;
}

//
// Helpers of the UI tests: an in-memory config with the texts, windows shown off screen.
//
namespace uitest
{
    // a config with the language manager (English unless SetLanguage says otherwise) and sample sound settings
    SharedPtr<IValueCollection> MakeConfig();

    // "en-en", "ru-ru"
    void SetLanguage(const SharedPtr<IValueCollection>& config, const char* language);

    QString S(const SharedPtr<IValueCollection>& config, int id);

    // lets queued events and timers of 0 ms run
    void Settle(int rounds = 5);

    // shows a top-level widget without putting it on the screen
    void ShowOffscreen(QWidget* widget);

    // the values the settings window starts with in the tests
    SettingsValues SampleValues(const SharedPtr<IValueCollection>& config);

    // a sample "album cover" (not square: tests the cropping)
    QImage SampleArt(int width, int height);

    // the row with the title, among the children of root (null: none)
    ui::Row* FindRow(QWidget* root, const QString& title);
}

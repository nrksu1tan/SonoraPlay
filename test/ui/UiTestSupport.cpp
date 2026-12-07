#include "UiTestSupport.h"

#include "AppSettings.h"
#include "localization/LanguageManager.h"
#include "localization/StringIDs.h"
#include "ui/Grouped.h"

#include <QCoreApplication>
#include <QPainter>

namespace uitest
{
    SharedPtr<IValueCollection> MakeConfig()
    {
        auto config = MakeShared<ValueCollection>();
        VariantValue::Key("LanguageManager").Set(config, MakeShared<Localization::LanguageManager>());
        SetLanguage(config, "en-en");
        return config;
    }

    void SetLanguage(const SharedPtr<IValueCollection>& config, const char* language)
    {
        GetLanguageManager(config)->SetCurrentLanguage(language);
    }

    QString S(const SharedPtr<IValueCollection>& config, int id)
    {
        return QString::fromStdString(GetLanguageManager(config)->GetString(id));
    }

    void Settle(int rounds)
    {
        for (int i = 0; i < rounds; ++i)
        {
            QCoreApplication::processEvents();
        }
    }

    void ShowOffscreen(QWidget* widget)
    {
        widget->setAttribute(Qt::WA_DontShowOnScreen);
        widget->show();
        Settle();
    }

    SettingsValues SampleValues(const SharedPtr<IValueCollection>& config)
    {
        SettingsValues values;
        values.apName = QStringLiteral("Living Room");
        values.password = {};
        values.hasPassword = false;
        values.airPlay2 = true;
        values.airPlay2Supported = true;
        values.devices = {
            { QStringLiteral("default"), S(config, StringID::LABEL_DEFAULT_DEVICE) },
            { QStringLiteral("dev1"), QStringLiteral("Speakers (Realtek(R) Audio)") },
            { QStringLiteral("dev2"), QStringLiteral("Headphones (WH-1000XM5 Stereo)") },
        };
        values.audioDevice = QStringLiteral("default");
        values.latencyPreset = AppSettings::LatencyPreset::Balanced;
        values.startFillMs = 250;
        values.customDeviceBufferMs = 20;
        values.languages = { { S(config, StringID::LANGUAGE_AUTOMATIC), QString{} } };

        for (const auto& entry : AppSettings::GetLanguages())
        {
            values.languages.emplace_back(QString::fromUtf8(entry.nativeName), QString::fromUtf8(entry.code));
        }
        values.languageIndex = 0;
        return values;
    }

    QImage SampleArt(int width, int height)
    {
        QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&image);
        QLinearGradient gradient(0, 0, width, height);
        gradient.setColorAt(0., QColor(0x14, 0x1E, 0x4F));
        gradient.setColorAt(1., QColor(0xFF, 0x8A, 0x5B));
        painter.fillRect(image.rect(), gradient);
        return image;
    }

    ui::Row* FindRow(QWidget* root, const QString& title)
    {
        for (ui::Row* row : root->findChildren<ui::Row*>())
        {
            if (row->Title() && row->Title()->text() == title)
            {
                return row;
            }
        }
        return nullptr;
    }
}

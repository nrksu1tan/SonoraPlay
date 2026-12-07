#include <gtest/gtest.h>

#include "UiTestSupport.h"
#include "localization/StringIDs.h"

#include <QRegularExpression>
#include <QSet>

#include <string>
#include <vector>

using namespace uitest;

namespace
{
    const std::vector<const char*> Translations = { "de-de", "ja-jp", "es-es", "ca-es", "ru-ru" };

    QSet<QString> Placeholders(const QString& text)
    {
        QSet<QString> result;
        static const QRegularExpression pattern(QStringLiteral("%[1-9]"));

        for (auto match = pattern.globalMatch(text); match.hasNext();)
        {
            result.insert(match.next().captured());
        }
        return result;
    }

    QString Text(const SharedPtr<IValueCollection>& config, const char* language, int id)
    {
        SetLanguage(config, language);
        return S(config, id);
    }
}

TEST(Localization, EveryIdHasAnEnglishText)
{
    const auto config = MakeConfig();

    for (int id = StringID::OK; id < StringID::STRING_ID_END; ++id)
    {
        QString text;
        EXPECT_NO_THROW(text = Text(config, "en-en", id)) << "id " << id;
        EXPECT_FALSE(text.trimmed().isEmpty()) << "id " << id;
    }
}

TEST(Localization, EveryLanguageAnswersEveryId)
{
    const auto config = MakeConfig();

    for (const char* language : Translations)
    {
        for (int id = StringID::OK; id < StringID::STRING_ID_END; ++id)
        {
            QString text;
            EXPECT_NO_THROW(text = Text(config, language, id)) << language << " id " << id;
            EXPECT_FALSE(text.trimmed().isEmpty()) << language << " id " << id;
        }
    }
}

TEST(Localization, PlaceholdersMatchTheEnglishText)
{
    const auto config = MakeConfig();

    for (const char* language : Translations)
    {
        for (int id = StringID::OK; id < StringID::STRING_ID_END; ++id)
        {
            const QString english = Text(config, "en-en", id);
            const QString translated = Text(config, language, id);
            EXPECT_EQ(Placeholders(english), Placeholders(translated)) << language << " id " << id << ": " << translated.toStdString();
        }
    }
}

TEST(Localization, NoStrayWhitespace)
{
    const auto config = MakeConfig();

    for (const char* language : { "en-en", "ru-ru" })
    {
        for (int id = StringID::OK; id < StringID::STRING_ID_END; ++id)
        {
            const QString english = Text(config, "en-en", id);
            const QString text = Text(config, language, id);

            EXPECT_FALSE(text.startsWith(QLatin1Char(' '))) << language << " id " << id;
            // (a trailing space only where the English text has one: "Connected: " + name)
            EXPECT_EQ(text.endsWith(QLatin1Char(' ')), english.endsWith(QLatin1Char(' '))) << language << " id " << id;
            // (HTML may be indented)
            if (!text.contains(QStringLiteral("<p>")))
            {
                EXPECT_FALSE(text.contains(QStringLiteral("  "))) << language << " id " << id << ": " << text.toStdString();
            }
        }
    }
}

TEST(Localization, TheNewInterfaceIsTranslatedToRussian)
{
    const auto config = MakeConfig();

    for (int id = StringID::SWITCH_ON; id < StringID::STRING_ID_END; ++id)
    {
        const QString english = Text(config, "en-en", id);
        const QString russian = Text(config, "ru-ru", id);
        EXPECT_NE(english, russian) << "not translated: id " << id << " " << english.toStdString();
    }
}

TEST(Localization, RussianTextsAreCyrillic)
{
    const auto config = MakeConfig();
    static const QRegularExpression cyrillic(QStringLiteral("[\\x{0400}-\\x{04FF}]"));

    for (int id = StringID::SWITCH_ON; id < StringID::STRING_ID_END; ++id)
    {
        const QString russian = Text(config, "ru-ru", id);

        // (product names and units may stay Latin: "AirPlay 1 и AirPlay 2" still has Cyrillic)
        if (id == StringID::ABOUT_PROTOCOLS_VALUE || id == StringID::SUBTITLE_EXCLUSIVE)
        {
            continue;
        }
        EXPECT_TRUE(cyrillic.match(russian).hasMatch()) << "id " << id << ": " << russian.toStdString();
    }
}

TEST(Localization, HelpTextsExplainInSentences)
{
    const auto config = MakeConfig();

    for (const char* language : { "en-en", "ru-ru" })
    {
        for (int id = StringID::HELP_AIRPLAY_NAME; id <= StringID::HELP_LOG_FOLDER; ++id)
        {
            const QString help = Text(config, language, id);
            EXPECT_GE(help.length(), 50) << language << " id " << id;
            EXPECT_TRUE(help.endsWith(QLatin1Char('.'))) << language << " id " << id << ": " << help.toStdString();
            EXPECT_FALSE(help.contains(QLatin1Char('\n'))) << language << " id " << id;
        }
    }
}

TEST(Localization, HelpAccessibleNameNamesTheTopic)
{
    const auto config = MakeConfig();

    for (const char* language : { "en-en", "ru-ru" })
    {
        EXPECT_TRUE(Text(config, language, StringID::HELP_MORE).contains(QStringLiteral("%1"))) << language;
    }
}

TEST(Localization, SwitchStatesAreShort)
{
    const auto config = MakeConfig();

    for (const char* language : { "en-en", "ru-ru" })
    {
        // (they are drawn left of every switch: long texts push the switch around)
        EXPECT_LE(Text(config, language, StringID::SWITCH_ON).length(), 6) << language;
        EXPECT_LE(Text(config, language, StringID::SWITCH_OFF).length(), 6) << language;
    }
}

TEST(Localization, SearchCountHasItsNumber)
{
    const auto config = MakeConfig();

    for (const char* language : { "en-en", "ru-ru" })
    {
        EXPECT_EQ(Text(config, language, StringID::SEARCH_FOUND).arg(7).count(QStringLiteral("7")), 1) << language;
    }
}

TEST(Localization, UnknownLanguageFallsBackToEnglish)
{
    const auto config = MakeConfig();
    EXPECT_EQ(Text(config, "xx-xx", StringID::BUTTON_SETTINGS), Text(config, "en-en", StringID::BUTTON_SETTINGS));
    EXPECT_EQ(Text(config, "", StringID::BUTTON_SETTINGS), Text(config, "en-en", StringID::BUTTON_SETTINGS));
}

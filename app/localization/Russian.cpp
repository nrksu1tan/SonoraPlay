#include "StringIDs.h"
#include "exception"
#include "Languages.h"

// UTF-8 source (compiled with /utf-8)

using namespace std;
using namespace string_literals;

namespace Localization::Russian
{
	string GetString(int id)
	{
		switch (id)
		{
		case StringID::OK:
			return "ОК"s;

		case StringID::CANCEL:
			return "Отмена"s;

		case StringID::CLOSE:
			return "Закрыть"s;

		case StringID::BONJOUR_INSTALL:
			return R"(<p>Установите Bonjour для Windows:</p>
                      <p><a href="https://support.apple.com/kb/DL999">https://support.apple.com/kb/DL999</a></p>)"s;
		case StringID::TROUBLE_SHOOT_RAOP_SERVICE:
			return "Не удалось запустить службу AirPlay.\nПроверьте, что служба Bonjour включена."s;

		case StringID::RECONFIG_RAOP_SERVICE:
			return "Текущее воспроизведение прервётся, чтобы применить новые настройки."s;

		case StringID::FAILED_TO_START_DACP_BROWSER:
			return "Не удалось запустить обзор DACP. Управление воспроизведением недоступно."s;

		case StringID::MENU_FILE:
			return "&Файл"s;

		case StringID::MENU_QUIT:
			return "&Выход"s;

		case StringID::MENU_EDIT:
			return "&Правка"s;

		case StringID::MENU_OPTIONS:
			return "&Параметры..."s;

		case StringID::MENU_HELP:
			return "&Справка"s;

		case StringID::MENU_ABOUT:
			return "&О программе..."s;

		case StringID::MENU_MINIMIZE:
			return "&Свернуть"s;

		case StringID::LABEL_MINIMIZE:
			return "Свернуть"s;

		case StringID::LABEL_AIRPORT_NAME:
			return "Имя AirPlay"s;

		case StringID::LABEL_AIRPORT_PASSWORD:
			return "Пароль"s;

		case StringID::LABEL_AIRPORT_CHANGE:
			return "Изменить..."s;

		case StringID::LABEL_TITLE_INFO:
			return "Сведения о треке"s;

		case StringID::TOOLTIP_PREV_TRACK:
			return "Назад"s;

		case StringID::TOOLTIP_NEXT_TRACK:
			return "Вперёд"s;

		case StringID::TOOLTIP_VOLUME_UP:
			return "Громче"s;

		case StringID::TOOLTIP_VOLUME_DOWN:
			return "Тише"s;

		case StringID::TOOLTIP_PLAY_PAUSE:
			return "Воспроизведение/пауза"s;

		case StringID::STATUS_READY:
			return "Готово"s;

		case StringID::STATUS_CONNECTED:
			return "Подключено: "s;

		case StringID::DIALOG_CHANGE_NAME_PASSWORD:
			return "Имя, пароль и запуск"s;

		case StringID::DIALOG_ABOUT:
			return "О программе Sonora Play"s;

		case StringID::ABOUT_INFO:
			return "Sonora Play — ранее ShairportQt (Frank Friemel),\nоснован на Shairport (James Laird)"s;

		case StringID::OPTION_MINIMIZED:
			return "Запускать свёрнутым в трей"s;

		case StringID::OPTION_AUTOSTART:
			return "Запускать вместе с Windows"s;

		case StringID::DIALOG_OPTIONS:
			return "Параметры"s;

		case StringID::LABEL_DATA_BUFFER:
			return "Буфер запуска"s;

		case StringID::LABEL_MIN:
			return "мин"s;

		case StringID::LABEL_MAX:
			return "макс"s;

		case StringID::LABEL_SOUND_DEVICE:
			return "Устройство вывода"s;

		case StringID::LABEL_ENABLE_AIRPLAY2:
			return "Включить AirPlay 2"s;

		case StringID::LABEL_SHOW_CONNECTION_DETAILS:
			return "Показывать сведения о подключении (версия AirPlay, кодек...)"s;

		case StringID::LABEL_LOG_TO_FILE:
			return "Записывать журнал в файл"s;

		case StringID::LABEL_DISABLE_MM_CONTROL:
			return "Отключить управление воспроизведением"s;

		case StringID::LABEL_ENABLE_SYS_MM_CONTROL:
			return "Показывать в медиапанели Windows (SMTC)"s;
		case StringID::LABEL_DEFAULT_DEVICE:
			return "Устройство Windows по умолчанию"s;

		case StringID::LABEL_DNS_SD:
			return "Обнаружение служб"s;

		case StringID::LABEL_SYSTEM:
			return "Системное"s;

		case StringID::LABEL_BONJOUR_IF_AVAILABLE:
			return "Apple Bonjour, если установлен"s;

		case StringID::LABEL_KEEP_STICKY:
			return "Поверх всех окон"s;

		case StringID::LABEL_TRAY_ICON:
			return "Показывать значок в трее"s;

		case StringID::MENU_SHOW_APP_WINDOW:
			return "&Показать"s;

		case StringID::MENU_SHOW_TRACK_INFO_IN_TRAY:
			return "Показывать «Сейчас играет» в &трее"s;

		case StringID::ACCESSIBLE_PREV_TRACK:
			return "Предыдущий трек"s;

		case StringID::ACCESSIBLE_NEXT_TRACK:
			return "Следующий трек"s;

		case StringID::ACCESSIBLE_PLAY:
			return "Воспроизвести"s;

		case StringID::ACCESSIBLE_PAUSE:
			return "Пауза"s;

		case StringID::ACCESSIBLE_VOLUME_DOWN:
			return "Тише"s;

		case StringID::ACCESSIBLE_VOLUME_UP:
			return "Громче"s;

		case StringID::AUTOSTART_FAILED:
			return "Не удалось изменить настройку автозапуска."s;

		//
		// Sonora Play
		//
		case StringID::MENU_SOUND:
			return "&Звук..."s;

		case StringID::MENU_CHECK_UPDATES:
			return "Проверить &обновления..."s;

		case StringID::GROUP_PLAYBACK:
			return "Воспроизведение"s;

		case StringID::GROUP_GENERAL:
			return "Общие"s;

		case StringID::LABEL_LATENCY:
			return "Задержка"s;

		case StringID::LATENCY_MINIMAL:
			return "Минимальная задержка"s;

		case StringID::LATENCY_BALANCED:
			return "Сбалансированная"s;

		case StringID::LATENCY_STABLE:
			return "Максимальная стабильность"s;

		case StringID::LATENCY_CUSTOM:
			return "Своя"s;

		case StringID::LATENCY_DETAILS:
			return "Буфер запуска %1 мс, буфер устройства %2 мс"s;

		case StringID::TOOLTIP_LATENCY:
			return "Меньше задержка — быстрее отклик. Выше стабильность — меньше обрывов на слабом Wi-Fi.\nПрименяется со следующего воспроизведения."s;

		case StringID::LABEL_EXCLUSIVE_MODE:
			return "Монопольный режим (bit-perfect)"s;

		case StringID::TOOLTIP_EXCLUSIVE_MODE:
			return "Sonora Play занимает устройство целиком: другие приложения не смогут через него звучать,\nа громкость и звуковые эффекты Windows не применяются."s;

		case StringID::LABEL_AIRPLAY2_LOSSLESS_ONLY:
			return "Просить звук без потерь (ALAC, эксперимент)"s;

		case StringID::TOOLTIP_AIRPLAY2_LOSSLESS_ONLY:
			return "Сообщает iPhone, что по AirPlay 2 принимается только Apple Lossless, без AAC.\nЕсли после этого iPhone играет с задержкой около 2 секунд или не подключается, выключите.\nДействует со следующего подключения."s;

		case StringID::LABEL_AIRPLAY2_PASSWORD_NOTE:
			return "AirPlay 2 не работает с паролем: пока пароль задан, доступен только AirPlay 1."s;

		case StringID::LABEL_LANGUAGE:
			return "Язык"s;

		case StringID::LANGUAGE_AUTOMATIC:
			return "Автоматически (язык Windows)"s;

		case StringID::LANGUAGE_RESTART:
			return "Новый язык будет применён после перезапуска Sonora Play."s;

		case StringID::LABEL_CHECK_UPDATES:
			return "Автоматически проверять обновления"s;

		case StringID::DIALOG_SOUND:
			return "Звук"s;

		case StringID::LABEL_EQUALIZER:
			return "Эквалайзер"s;

		case StringID::LABEL_EQ_PRESET:
			return "Пресет"s;

		case StringID::EQ_PRESET_FLAT:
			return "Ровный"s;

		case StringID::EQ_PRESET_BASS:
			return "Усиление басов"s;

		case StringID::EQ_PRESET_TREBLE:
			return "Усиление высоких"s;

		case StringID::EQ_PRESET_VOCAL:
			return "Вокал"s;

		case StringID::EQ_PRESET_LOUDNESS:
			return "Тонкомпенсация"s;

		case StringID::EQ_PRESET_CUSTOM:
			return "Свой"s;

		case StringID::LABEL_PREAMP:
			return "Усиление"s;

		case StringID::LABEL_HZ:
			return "Гц"s;

		case StringID::LABEL_KHZ:
			return "кГц"s;

		case StringID::LABEL_DB:
			return "дБ"s;

		case StringID::BUTTON_RESET:
			return "Сбросить"s;

		case StringID::LABEL_CROSSFEED:
			return "Кроссфид (для наушников)"s;

		case StringID::TOOLTIP_CROSSFEED:
			return "Подмешивает немного каждого канала в другой,\nчтобы в наушниках звук не казался «внутри головы»."s;

		case StringID::CROSSFEED_LIGHT:
			return "Слабый"s;

		case StringID::CROSSFEED_MEDIUM:
			return "Средний"s;

		case StringID::CROSSFEED_STRONG:
			return "Сильный"s;

		case StringID::LABEL_NORMALIZE_VOLUME:
			return "Выравнивать громкость"s;

		case StringID::TOOLTIP_NORMALIZE_VOLUME:
			return "Сглаживает разницу в громкости между тихими и громкими треками."s;

		case StringID::SOUND_HINT:
			return "Изменения применяются сразу."s;

		case StringID::UPDATE_AVAILABLE_TITLE:
			return "Доступно обновление"s;

		case StringID::UPDATE_AVAILABLE_TEXT:
			return "Вышла Sonora Play %1. Нажмите, чтобы открыть страницу загрузки."s;

		case StringID::UPDATE_AVAILABLE_QUESTION:
			return "Вышла Sonora Play %1 (у вас %2).\nОткрыть страницу загрузки?"s;

		case StringID::UPDATE_UP_TO_DATE:
			return "У вас последняя версия Sonora Play (%1)."s;

		case StringID::UPDATE_FAILED:
			return "Не удалось проверить обновления. Проверьте подключение к интернету и попробуйте позже."s;

		case StringID::BUTTON_DOWNLOAD:
			return "Скачать"s;

		case StringID::LEGACY_INSTANCE_RUNNING:
			return "ShairportQt уже запущен с тем же идентификатором AirPlay.\nЗакройте ShairportQt и снова запустите Sonora Play."s;

		case StringID::ABOUT_TAGLINE:
			return "Приёмник AirPlay для Windows"s;

		case StringID::ABOUT_VERSION:
			return "Версия %1"s;

		case StringID::ABOUT_FORMERLY:
			return "Ранее — ShairportQt"s;

		case StringID::ABOUT_CREDITS:
			return "Благодарности"s;

		case StringID::ABOUT_CREDIT_SHAIRPORT:
			return "оригинальный Shairport"s;

		case StringID::ABOUT_CREDIT_AIRPLAY2:
			return "приёмник AirPlay 2"s;

		case StringID::ABOUT_CREDIT_SHAIRPORT_SYNC:
			return "shairport-sync (MIT): таблицы FairPlay и эталонная реализация"s;

		case StringID::ABOUT_CREDIT_ALAC:
			return "декодер ALAC"s;

		case StringID::ABOUT_CREDIT_JAPANESE:
			return "японский перевод"s;

		case StringID::ABOUT_LIBRARIES:
			return "Используются"s;

		case StringID::ABOUT_LICENSE:
			return "Лицензия: GNU General Public License v3.0"s;

		case StringID::CONNECTION_LATENCY:
			return "Задержка: %1"s;

		case StringID::CONNECTION_EXCLUSIVE:
			return "монопольный режим"s;
		}
		return English::GetString(id);
	}
}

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

		case StringID::EQ_PRESET_ROCK:
			return "Рок"s;

		case StringID::EQ_PRESET_POP:
			return "Поп"s;

		case StringID::EQ_PRESET_ELECTRONIC:
			return "Электроника"s;

		case StringID::EQ_PRESET_HIPHOP:
			return "Хип-хоп"s;

		case StringID::EQ_PRESET_JAZZ:
			return "Джаз"s;

		case StringID::EQ_PRESET_CLASSICAL:
			return "Классика"s;

		case StringID::EQ_PRESET_ACOUSTIC:
			return "Акустика"s;

		case StringID::EQ_PRESET_SPEECH:
			return "Речь и подкасты"s;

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

		//
		// новый интерфейс
		//
		case StringID::STATUS_STARTING:
			return "Запуск…"s;

		case StringID::STATUS_PLAYING_FROM:
			return "Воспроизведение с %1"s;

		case StringID::NOW_PLAYING_WAITING:
			return "Ожидание подключения"s;

		case StringID::NOW_PLAYING_HINT:
			return "На iPhone откройте Пункт управления, нажмите AirPlay и выберите «%1»."s;


		case StringID::ACCESSIBLE_PROGRESS:
			return "Позиция воспроизведения"s;

		case StringID::ACCESSIBLE_VOLUME_LEVEL:
			return "Громкость"s;

		case StringID::HINT_CLOSE_TO_TRAY:
			return "Sonora Play продолжает работать в трее. Выйти можно из меню значка."s;




		case StringID::SECTION_ABOUT:
			return "О программе"s;

		case StringID::LABEL_REQUIRE_PASSWORD:
			return "Требовать пароль"s;

		case StringID::LABEL_SHOW_TRACK_INFO:
			return "Показывать сведения о треке"s;

		case StringID::SUBTITLE_SHOW_TRACK_INFO:
			return "Название, исполнитель и обложка"s;

		case StringID::LABEL_CONNECTION_DETAILS:
			return "Показывать сведения о подключении"s;

		case StringID::SUBTITLE_CONNECTION_DETAILS:
			return "Версия AirPlay, кодек и формат"s;

		case StringID::LABEL_MEDIA_CONTROLS:
			return "Управлять источником"s;

		case StringID::SUBTITLE_MEDIA_CONTROLS:
			return "Пауза, переключение треков и громкость из Sonora Play и медиаклавишами"s;



		case StringID::LATENCY_SHORT_MINIMAL:
			return "Минимум"s;

		case StringID::LATENCY_SHORT_BALANCED:
			return "Баланс"s;

		case StringID::LATENCY_SHORT_STABLE:
			return "Стабильно"s;


		case StringID::SWITCH_ON:
			return "Вкл."s;

		case StringID::SWITCH_OFF:
			return "Откл."s;

		case StringID::CROSSFEED_OFF:
			return "Выкл."s;

		case StringID::SUBTITLE_EQUALIZER:
			return "10 полос от 31 Гц до 16 кГц"s;

		case StringID::SUBTITLE_PREAMP:
			return "Делает весь звук тише или громче. Искажений не будет: лишнее снимается автоматически"s;

		case StringID::EQ_HINT:
			return "Эквалайзер действует на весь звук Sonora Play — и для AirPlay 1, и для AirPlay 2. Изменения слышны сразу."s;

		case StringID::EQ_DISABLED:
			return "Выключен"s;

		case StringID::SUBTITLE_EQUALIZER_NAV:
			return "10 полос, пресеты и предусиление"s;

		case StringID::PAGE_RECEIVER:
			return "Приёмник"s;

		case StringID::PAGE_CONTROL:
			return "Управление"s;

		case StringID::PAGE_WINDOW:
			return "Окно и мини-плеер"s;

		case StringID::PAGE_SYSTEM:
			return "Система"s;

		case StringID::GROUP_CONNECTION:
			return "Подключение"s;

		case StringID::GROUP_NETWORK:
			return "Сеть"s;

		case StringID::GROUP_OUTPUT:
			return "Вывод звука"s;

		case StringID::GROUP_PROCESSING:
			return "Обработка"s;

		case StringID::GROUP_TRAY:
			return "Системный трей"s;

		case StringID::GROUP_MAIN_WINDOW:
			return "Главное окно"s;

		case StringID::GROUP_STARTUP:
			return "Запуск"s;

		case StringID::GROUP_UPDATES_LANGUAGE:
			return "Обновления и язык"s;

		case StringID::GROUP_DIAGNOSTICS:
			return "Диагностика"s;

		case StringID::SUBTITLE_AIRPLAY_NAME:
			return "Под этим именем компьютер виден в списке AirPlay на iPhone, iPad и Mac"s;

		case StringID::SUBTITLE_REQUIRE_PASSWORD:
			return "Перед воспроизведением нужно ввести пароль"s;

		case StringID::SUBTITLE_PASSWORD:
			return "Запрашивается при подключении"s;

		case StringID::SUBTITLE_PASSWORD_EMPTY:
			return "Введите пароль, иначе защита не включится"s;

		case StringID::SUBTITLE_AIRPLAY2:
			return "iPhone, iPad и Mac подключаются по AirPlay 2, старые устройства по AirPlay 1"s;

		case StringID::SUBTITLE_AIRPLAY2_UNAVAILABLE:
			return "Недоступно в этой сборке (нет FFmpeg)"s;

		case StringID::LABEL_AIRPLAY_MODE:
			return "Режим AirPlay"s;

		case StringID::AIRPLAY_MODE_ALL:
			return "Только AirPlay 1"s;

		case StringID::SUBTITLE_AIRPLAY_ALL:
			return "Все устройства подключаются по старому AirPlay 1"s;

		case StringID::SCOPE_ALL_SOUND:
			return "весь звук"s;

		case StringID::SCOPE_ONE_APP:
			return "одно приложение"s;

		case StringID::TOOLTIP_SCOPE_ALL_SOUND:
			return "Устройство передаёт весь свой звук"s;

		case StringID::TOOLTIP_SCOPE_ONE_APP:
			return "Устройство передаёт звук только одного приложения, остальные звуки остаются на нём. Это устройство выбирает само."s;

		case StringID::INSTANCE_NOT_RESPONDING:
			return "Sonora Play уже запущен, но не отвечает.\nЗавершите его в диспетчере задач и запустите Sonora Play снова."s;

		case StringID::NOTICE_EXCLUSIVE_REFUSED:
			return "Монопольный режим не работает на «%1». Sonora Play играет там через микшер Windows и больше его не пробует: каждая попытка прерывает звук других приложений."s;

		case StringID::SUBTITLE_EXCLUSIVE_REFUSED:
			return "Не работает на «%1»: там звук идёт через микшер Windows"s;

		case StringID::SUBTITLE_PREAMP_AUTO:
			return "Автоматически снижено на %1 дБ, чтобы поднятые полосы не искажали звук"s;

		case StringID::SUBTITLE_DNS_SD:
			return "Как приёмник объявляет себя в сети"s;

		case StringID::SUBTITLE_SOUND_DEVICE:
			return "Куда выводится звук"s;

		case StringID::SUBTITLE_START_BUFFER:
			return "Сколько звука накапливается перед началом воспроизведения"s;

		case StringID::LABEL_LATENCY_MODE:
			return "Режим"s;

		case StringID::LABEL_SMTC:
			return "Медиапанель Windows"s;

		case StringID::SUBTITLE_SMTC:
			return "Трек и кнопки в панели громкости и на экране блокировки"s;

		case StringID::SUBTITLE_TRAY_ICON:
			return "После закрытия окна Sonora Play продолжает работать в трее"s;

		case StringID::SUBTITLE_TRAY_TRACK_INFO:
			return "Уведомление о каждом новом треке, пока окно скрыто"s;

		case StringID::LABEL_THEME:
			return "Тема"s;

		case StringID::THEME_SYSTEM:
			return "Как в Windows"s;

		case StringID::THEME_LIGHT:
			return "Светлая"s;

		case StringID::THEME_DARK:
			return "Тёмная"s;

		case StringID::SUBTITLE_THEME:
			return "Светлая, тёмная или как в Windows"s;

		case StringID::SUBTITLE_KEEP_STICKY:
			return "Главное окно остаётся над другими окнами"s;

		case StringID::LABEL_SPIN_RECORD:
			return "Вращать пластинку"s;

		case StringID::SUBTITLE_SPIN_RECORD:
			return "Пластинка крутится, пока играет музыка"s;

		case StringID::LABEL_MINI_PLAYER:
			return "Мини-плеер"s;

		case StringID::SUBTITLE_MINI_PLAYER:
			return "Маленький плеер в углу экрана поверх всех окон"s;

		case StringID::LABEL_MINI_CORNER:
			return "Угол экрана"s;

		case StringID::SUBTITLE_MINI_CORNER:
			return "Мини-плеер можно перетащить в другой угол мышью"s;

		case StringID::CORNER_TOP_LEFT:
			return "Слева сверху"s;

		case StringID::CORNER_TOP_RIGHT:
			return "Справа сверху"s;

		case StringID::CORNER_BOTTOM_LEFT:
			return "Слева снизу"s;

		case StringID::CORNER_BOTTOM_RIGHT:
			return "Справа снизу"s;

		case StringID::LABEL_MINI_WHEN:
			return "Показывать сам"s;

		case StringID::SUBTITLE_MINI_WHEN:
			return "Пока подключено устройство"s;

		case StringID::MINI_WHEN_MINIMIZED:
			return "Когда главное окно свёрнуто"s;

		case StringID::MINI_WHEN_ALWAYS:
			return "Всегда"s;

		case StringID::MINI_WHEN_MANUALLY:
			return "Нет, только по кнопке"s;

		case StringID::SUBTITLE_AUTOSTART:
			return "Запускается в трее после входа в систему"s;

		case StringID::SUBTITLE_START_MINIMIZED:
			return "Запускается без открытия окна"s;

		case StringID::SUBTITLE_CHECK_UPDATES:
			return "Новые версии ставятся в один клик"s;

		case StringID::SUBTITLE_LANGUAGE:
			return "Применится после перезапуска"s;

		case StringID::SUBTITLE_LOG_TO_FILE:
			return "Помогает найти причину проблем"s;

		case StringID::LABEL_LOG_FOLDER:
			return "Файл журнала"s;

		case StringID::SUBTITLE_LOG_FOLDER:
			return "SonoraPlay.log в папке пользователя"s;

		case StringID::BUTTON_OPEN_FOLDER:
			return "Открыть папку"s;

		case StringID::SEARCH_PLACEHOLDER:
			return "Найти параметр"s;

		case StringID::SEARCH_TITLE:
			return "Поиск"s;

		case StringID::SEARCH_FOUND:
			return "Найдено: %1"s;

		case StringID::SEARCH_NOTHING_FOUND:
			return "Ничего не найдено. Попробуйте другое слово."s;

		case StringID::ABOUT_PROJECT_PAGE:
			return "Страница проекта"s;

		case StringID::ABOUT_PROTOCOLS:
			return "Протоколы"s;

		case StringID::ABOUT_PROTOCOLS_VALUE:
			return "AirPlay 1 и AirPlay 2"s;

		case StringID::ABOUT_BASED_ON:
			return "Основано на"s;

		case StringID::SHOW_PASSWORD:
			return "Показать пароль"s;

		case StringID::UNIT_MS:
			return "мс"s;

		case StringID::BUTTON_SETTINGS:
			return "Настройки"s;

		case StringID::BUTTON_SOUND_EQ:
			return "Звук и эквалайзер"s;

		case StringID::BUTTON_MINI_PLAYER:
			return "Мини-плеер"s;

		case StringID::MINI_OPEN:
			return "Открыть Sonora Play"s;

		case StringID::MINI_HIDE:
			return "Скрыть мини-плеер"s;

		case StringID::ACCESSIBLE_RECORD:
			return "Пластинка"s;

		case StringID::HELP_MORE:
			return "Подробнее: %1"s;

		case StringID::HELP_AIRPLAY_NAME:
			return "Это имя вы выбираете на iPhone, iPad или Mac в списке AirPlay. Дайте каждому приёмнику дома своё имя, например «Гостиная». После смены имени приёмник перезапускается: текущее воспроизведение остановится, подключитесь заново."s;

		case StringID::HELP_REQUIRE_PASSWORD:
			return "Воспроизводить смогут только те, кто знает пароль, например в общей квартире или офисе. AirPlay 2 с паролем не работает: пока он задан, устройства подключаются по AirPlay 1."s;

		case StringID::HELP_PASSWORD:
			return "Устройство спросит его при первом подключении. Пароль хранится зашифрованным под вашей учётной записью Windows и не покидает этот компьютер."s;

		case StringID::HELP_AIRPLAY2:
			return "AirPlay 2: iPhone, iPad и Mac с iOS 11, macOS 10.13 и новее подключаются по AirPlay 2, всё более старое по AirPlay 1. Звук приходит заранее, поэтому на слабом Wi-Fi меньше обрывов, и компьютер может играть вместе с другими колонками AirPlay 2. Только AirPlay 1: все устройства работают по старому протоколу. Попробуйте его, если с AirPlay 2 что-то не играет. После переключения приёмник перезапускается, и через несколько секунд iPhone снова его находит."s;

		case StringID::HELP_DNS_SD:
			return "Как приёмник сообщает о себе в сети, чтобы появиться в списке AirPlay. «Системное» — служба, встроенная в Windows, «Apple Bonjour» — служба Bonjour, если она установлена (например, вместе с iTunes). Если приёмника не видно на iPhone, попробуйте другой вариант. После переключения приёмник перезапускается."s;

		case StringID::HELP_SOUND_DEVICE:
			return "«Устройство Windows по умолчанию» следует за выходом, выбранным в Windows, даже когда он меняется (например, подключили наушники). Выберите устройство, чтобы всегда играть только на нём. Текущее воспроизведение ненадолго прервётся для переключения."s;

		case StringID::HELP_EXCLUSIVE:
			return "Sonora Play забирает устройство себе и передаёт звук без изменений, минуя микшер Windows (bit-perfect). Другие приложения в это время не смогут звучать через это устройство, а громкость и звуковые эффекты Windows не действуют. Имеет смысл с хорошим внешним ЦАП, в остальных случаях лучше не включать."s;

		case StringID::HELP_LATENCY:
			return "Сколько звука держать про запас. «Минимум»: пауза и громкость реагируют быстрее всего, но на слабом Wi-Fi возможны обрывы. «Стабильно»: больше запас, меньше обрывов, но реакция медленнее. «Баланс» подходит большинству сетей. Применяется со следующего подключения, текущее воспроизведение для этого прервётся."s;

		case StringID::HELP_START_BUFFER:
			return "Для режима «Своя»: сколько миллисекунд звука накопить перед началом воспроизведения. Больше — надёжнее старт в загруженной сети, но звук начнётся позже."s;

		case StringID::HELP_NORMALIZE:
			return "Выравнивает громкость тихих и громких треков, чтобы не крутить громкость между песнями. Немного меняет динамику, поэтому для внимательного прослушивания лучше выключить."s;

		case StringID::HELP_CROSSFEED:
			return "Для наушников: подмешивает немного каждого канала в другой, как это происходит с колонками в комнате. Жёстко разведённое стерео (например, старые записи) перестаёт звучать «внутри головы». С колонками лучше выключить."s;

		case StringID::HELP_EQUALIZER:
			return "Поднимает или опускает 10 частотных полос, от глубокого баса (31 Гц) до «воздуха» (16 кГц). Действует на весь звук Sonora Play, звук других приложений не меняется. Изменения слышны сразу. График показывает, как эквалайзер на самом деле меняет звук. Двойной щелчок по полосе возвращает её к 0 дБ."s;

		case StringID::HELP_EQ_PRESET:
			return "Готовые настройки полос. Если сдвинуть полосу вручную, включится «Свой», он сохраняется. «Сбросить» возвращает все полосы к 0 дБ."s;

		case StringID::HELP_PREAMP:
			return "Общий уровень звука с эквалайзером. Поднятые полосы могли бы сделать звук громче максимума и исказить его, поэтому Sonora Play сам снижает уровень ровно настолько, насколько нужно; на сколько именно, написано под этим параметром. Если с эквалайзером стало тише, прибавьте громкость на устройстве или в Windows."s;

		case StringID::HELP_MEDIA_CONTROLS:
			return "Кнопки Sonora Play и мультимедийные клавиши клавиатуры (пауза, следующий, предыдущий, громкость) управляют воспроизведением на iPhone. Если выключить, кнопки станут неактивными, а клавиши достанутся Windows."s;

		case StringID::HELP_SMTC:
			return "Показывает трек и обложку в медиапанели Windows (рядом с громкостью) и на экране блокировки, с кнопками паузы и переключения. Мультимедийные клавиши тогда проходят через Windows."s;

		case StringID::HELP_TRAY_ICON:
			return "Со значком закрытие окна оставляет Sonora Play работать в трее, и iPhone по-прежнему видит приёмник. Без значка закрытие окна завершает Sonora Play."s;

		case StringID::HELP_TRAY_TRACK_INFO:
			return "Пока окно скрыто, каждый новый трек показывается в уведомлении с обложкой. Трек также видно при наведении на значок в трее."s;

		case StringID::HELP_THEME:
			return "«Как в Windows» следует светлому или тёмному режиму Windows и меняется вместе с ним. Светлая и тёмная остаются такими независимо от Windows."s;

		case StringID::HELP_KEEP_STICKY:
			return "Главное окно остаётся поверх других окон, даже когда вы работаете в другом приложении."s;

		case StringID::HELP_SPIN_RECORD:
			return "Пластинка в главном окне крутится, пока играет музыка. Она стоит, если в Windows выключены анимации или окно свёрнуто. Выключите, если движение отвлекает."s;

		case StringID::HELP_TRACK_INFO:
			return "Название, исполнитель, альбом и обложка — то, что присылает iPhone. Если выключить, показывается только имя устройства, и Sonora Play вообще не запрашивает данные о треке. При повторном включении приёмник может перезапуститься."s;

		case StringID::HELP_CONNECTION_DETAILS:
			return "Строка под треком с кодеком и форматом, например «ALAC 44.1 kHz · 16-bit» (без потерь) или «AAC 44.1 kHz». Наведите на неё, чтобы увидеть всё: протокол, шифрование, задержку, режим вывода."s;

		case StringID::HELP_MINI_PLAYER:
			return "Маленький плеер в углу экрана, всегда поверх окон: трек, обложка и кнопки. Его можно перетащить в другой угол, двойной щелчок открывает главное окно, правый щелчок позволяет скрыть."s;

		case StringID::HELP_MINI_CORNER:
			return "Где находится мини-плеер. Он держит небольшой отступ от краёв и панели задач, даже когда меняются мониторы."s;

		case StringID::HELP_MINI_WHEN:
			return "«Когда главное окно свёрнуто»: появляется, как только окно свёрнуто или спрятано в трей, пока подключено устройство. «Всегда»: всё время, пока подключено устройство. «Нет»: только по кнопке «Мини-плеер» в главном окне или в меню трея."s;

		case StringID::HELP_AUTOSTART:
			return "Sonora Play запускается в трее при входе в Windows, не открывая окно, и iPhone сразу находит приёмник."s;

		case StringID::HELP_START_MINIMIZED:
			return "Когда вы запускаете Sonora Play сами, программа сразу уходит в трей (или на панель задач, если значка в трее нет)."s;

		case StringID::HELP_CHECK_UPDATES:
			return "Раз в день Sonora Play спрашивает у github.com последний выпуск. Новая версия загружается в фоне и проверяется (контрольная сумма и подпись), потом один клик устанавливает её, и Sonora Play запускается снова. Без вашего клика ничего не устанавливается, о вас и вашем компьютере ничего не отправляется."s;

		case StringID::HELP_LANGUAGE:
			return "«Автоматически» следует языку интерфейса Windows. Если перевода нет, текст показывается на английском. Новый язык включится после перезапуска Sonora Play."s;

		case StringID::HELP_LOG_TO_FILE:
			return "Записывает происходящее (подключения, форматы, ошибки) в SonoraPlay.log в папке пользователя. Помогает найти причину проблемы, например для отчёта об ошибке. Размер файла ограничен несколькими сотнями килобайт."s;

		case StringID::HELP_LOG_FOLDER:
			return "Открывает папку с SonoraPlay.log в проводнике. Приложите файл к сообщению об ошибке на GitHub."s;

		case StringID::SUBTITLE_EXCLUSIVE:
			return "Bit-perfect, в обход микшера Windows"s;

		case StringID::ABOUT_AUTHOR:
			return "Автор"s;

		case StringID::BUTTON_UPDATE:
			return "Обновить"s;


		case StringID::UPDATE_RELEASE_NOTES:
			return "Что нового"s;



		case StringID::UPDATE_DOWNLOADING:
			return "Загрузка Sonora Play %1…"s;

		case StringID::UPDATE_INSTALLING:
			return "Разрешите установку, когда Windows спросит."s;

		case StringID::UPDATE_DOWNLOAD_FAILED:
			return "Не удалось загрузить обновление. Проверьте подключение к интернету или скачайте его со страницы выпуска."s;

		case StringID::UPDATE_CHECKSUM_FAILED:
			return "Загруженный файл повреждён: контрольная сумма не совпадает. Ничего не установлено. Попробуйте ещё раз."s;

		case StringID::UPDATE_NOT_INSTALLED:
			return "Обновление не установлено: Windows не разрешила установку или установщик не запустился."s;

		case StringID::MENU_UPDATE_TO:
			return "Обновить до %1"s;

		case StringID::UPDATE_DONE:
			return "Sonora Play обновлена до версии %1."s;

		case StringID::UPDATE_SIGNATURE_FAILED:
			return "Обновление подписано не издателем Sonora Play. Ничего не установлено."s;

		case StringID::UPDATE_BANNER_TEXT:
			return "Вышла Sonora Play %1 (у вас %2). Она загрузится в фоне и установится, когда музыка не играет."s;

		case StringID::UPDATE_WAITING:
			return "Sonora Play %1 готова. Она установится, как только музыка остановится, и Sonora Play запустится снова сама."s;

		case StringID::BUTTON_REMIND_LATER:
			return "Напомнить позже"s;

		case StringID::BUTTON_SKIP_VERSION:
			return "Пропустить версию"s;

		case StringID::BUTTON_INSTALL_NOW:
			return "Установить сейчас"s;

		case StringID::GROUP_HELP:
			return "Помощь и отзывы"s;

		case StringID::REPORT_PROBLEM:
			return "Сообщить о проблеме"s;

		case StringID::REPORT_PROBLEM_SUBTITLE:
			return "Откроет обращение на GitHub с версией и сведениями о системе"s;

		case StringID::SUGGEST_IDEA:
			return "Предложить идею"s;

		case StringID::SUGGEST_IDEA_SUBTITLE:
			return "Чему Sonora Play научиться дальше?"s;

		case StringID::WHATS_NEW_SUBTITLE:
			return "Что изменилось в версии %1"s;

		case StringID::STAR_PROJECT:
			return "Поставить звезду на GitHub"s;

		case StringID::STAR_PROJECT_SUBTITLE:
			return "Так программу проще найти другим"s;

		case StringID::ABOUT_BY:
			return "Автор: %1"s;

		case StringID::REPORT_INTRO:
			return "Опишите, что случилось. Откроется GitHub с готовым обращением, его можно проверить перед отправкой."s;

		case StringID::REPORT_WHAT:
			return "Что случилось?"s;

		case StringID::REPORT_WHAT_PLACEHOLDER:
			return "Например: после паузы в несколько минут звук не возвращается"s;

		case StringID::REPORT_DEVICE:
			return "Устройство и приложение, с которого играете"s;

		case StringID::REPORT_DEVICE_PLACEHOLDER:
			return "Например: iPhone 15, iOS 18.2, Apple Music"s;

		case StringID::REPORT_SYSTEM:
			return "Добавить сведения о Sonora Play и Windows"s;

		case StringID::REPORT_SYSTEM_HINT:
			return "Версии и настройки, без личных данных."s;

		case StringID::REPORT_LOG_ON:
			return "Подробный журнал включён. Приложите к обращению файл SonoraPlay.log из этой папки."s;

		case StringID::BUTTON_OPEN_GITHUB:
			return "Открыть на GitHub"s;

		case StringID::BUTTON_COPY:
			return "Копировать"s;

		case StringID::REPORT_COPIED:
			return "Скопировано"s;

		case StringID::STATUS_PAUSED:
			return "На паузе"s;

		case StringID::REPORT_KIND:
			return "Что не так?"s;

		case StringID::KIND_NOT_FOUND:
			return "Нет в списке AirPlay"s;

		case StringID::KIND_NO_SOUND:
			return "Нет звука"s;

		case StringID::KIND_STUTTER:
			return "Звук прерывается"s;

		case StringID::KIND_VIDEO:
			return "Видео или повтор экрана"s;

		case StringID::KIND_CONTROL:
			return "Пауза и кнопки"s;

		case StringID::KIND_CRASH:
			return "Закрывается или зависает"s;

		case StringID::KIND_OTHER:
			return "Другое"s;

		case StringID::TIP_NOT_FOUND:
			return "Сеть и брандмауэр Windows в порядке. Проверьте, что iPhone и компьютер в одной сети Wi-Fi, и выключите и снова включите Wi-Fi на iPhone."s;

		case StringID::TIP_NO_SOUND:
			return "Проверьте устройство вывода и его громкость в настройках звука Sonora Play."s;

		case StringID::TIP_STUTTER:
			return "Обычно помогает задержка побольше: Настройки > Звук > Задержка. Ещё звук прерывается, если Wi-Fi слабый."s;

		case StringID::TIP_VIDEO:
			return "Sonora Play принимает только звук: видео и повтор экрана не поддерживаются. Если звук из видеоприложения сюда не идёт, попробуйте другой режим AirPlay в Настройки > Приёмник."s;

		case StringID::TIP_CONTROL:
			return "Кнопки работают, пока iPhone подключён или стоит на паузе. Журнал ниже покажет, что произошло, не убирайте его из обращения."s;

		case StringID::BUTTON_FIX:
			return "Исправить"s;

		case StringID::BUTTON_OPEN_SETTINGS:
			return "Открыть настройки"s;

		case StringID::REPORT_LOG_LINES:
			return "И последние строки журнала (%1), без адресов и имён."s;

		case StringID::REPORT_SHOW:
			return "Показать"s;

		case StringID::REPORT_HIDE:
			return "Скрыть"s;

		case StringID::REPORT_CRASH_WHAT:
			return "Sonora Play закрылась с ошибкой."s;

		case StringID::REPORT_CRASH_HINT:
			return "Приложите к обращению файл отчёта (.dmp) из этой папки."s;

		case StringID::NOTICE_NOT_FOUND_TITLE:
			return "iPhone может не найти Sonora Play"s;

		case StringID::NOTICE_PUBLIC_TEXT:
			return "В Windows эта сеть общедоступная, и Windows не пускает AirPlay. Дома сделайте её частной."s;

		case StringID::NOTICE_BLOCKED_TEXT:
			return "Брандмауэр Windows блокирует Sonora Play."s;

		case StringID::NOTICE_NO_RULE_TEXT:
			return "В брандмауэре Windows нет разрешения для Sonora Play."s;

		case StringID::NOTICE_VPN_TEXT:
			return "Включён VPN (%1). Если iPhone не находит Sonora Play, выключите его."s;

		case StringID::NOTICE_NO_NETWORK_TEXT:
			return "Компьютер не подключён к сети. Подключите его к той же сети Wi-Fi, что и iPhone."s;

		case StringID::BUTTON_MAKE_PRIVATE:
			return "Сделать частной"s;

		case StringID::NOTICE_FIX_FAILED:
			return "Не получилось: Windows не разрешила изменения."s;

		case StringID::NOTICE_FIXED:
			return "Готово. Теперь iPhone найдёт Sonora Play."s;

		case StringID::NOTICE_CRASH_TITLE:
			return "В прошлый раз Sonora Play закрылась с ошибкой"s;

		case StringID::NOTICE_CRASH_TEXT:
			return "Отчёт сохранён. Отправьте его, чтобы ошибку исправили."s;

		case StringID::BUTTON_REPORT:
			return "Сообщить"s;

		case StringID::NOTICE_CLOSE:
			return "Закрыть"s;


		}
		return English::GetString(id);
	}
}

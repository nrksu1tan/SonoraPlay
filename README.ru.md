<p align="center">
  <img src="res/SonoraPlay.png" width="104" alt="">
</p>

<h1 align="center">Sonora Play</h1>

<p align="center">
  <b>Приёмник AirPlay для Windows.</b><br>
  Музыка с iPhone, iPad или Mac — через колонки вашего компьютера.
</p>

<p align="center">
  автор — <a href="https://github.com/nrksu1tan"><b>Nursultan</b></a>
</p>

<p align="center">
  <a href="https://github.com/nrksu1tan/SonoraPlay/actions/workflows/build.yaml"><img src="https://github.com/nrksu1tan/SonoraPlay/actions/workflows/build.yaml/badge.svg" alt="Сборка"></a>
  <img src="https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4" alt="Windows 10 | 11">
  <img src="https://img.shields.io/badge/AirPlay-1%20%2B%202-555555" alt="AirPlay 1 + 2">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue" alt="GPL-3.0"></a>
</p>

<p align="center">
  <a href="https://github.com/nrksu1tan/SonoraPlay/releases/latest"><b>Скачать</b></a> ·
  <a href="#как-начать">Как начать</a> ·
  <a href="#возможности">Возможности</a> ·
  <a href="#если-что-то-не-работает">Если что-то не работает</a> ·
  <a href="#сборка">Сборка</a> ·
  <a href="README.md">English</a>
</p>

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/main-dark.png">
    <img src="docs/images/main-light.png" width="860" alt="Главное окно Sonora Play: проигрыватель с обложкой альбома на пластинке, рядом трек и кнопки управления">
  </picture>
</p>

Sonora Play появляется в списке AirPlay на iPhone, как обычная колонка AirPlay. Выберите её, и звук пойдёт из
компьютера: из Apple Music, Spotify, YouTube, подкастов и любого другого приложения. Пока играет трек, его обложка
крутится на пластинке, а управлять воспроизведением можно с компьютера, с клавиатуры или из медиапанели Windows.

> Пользовались **ShairportQt**? Sonora Play — его преемник и подхватит его настройки, подробнее в разделе
> [История](#история).

## Как начать

1. [Скачайте](https://github.com/nrksu1tan/SonoraPlay/releases/latest) и запустите `SonoraPlay-<версия>-setup.exe`.
2. Запустите Sonora Play. Программа ждёт подключения в трее.
3. На iPhone или iPad откройте **Пункт управления**, нажмите значок AirPlay на карточке музыки и выберите компьютер.
   На Mac выберите его в **Пункт управления > Звук** или кнопкой AirPlay в приложении.

Компьютер виден под своим именем или как «Sonora Play», если имя у него безликое, вроде `DESKTOP-1A2B3C`. Переименовать
его можно в **Настройки > Приёмник**.

iPhone и компьютер должны быть в одной сети, и Windows должна считать эту сеть **частной**. Если компьютера не видно,
загляните в раздел [Если что-то не работает](#если-что-то-не-работает).

## Возможности

**Воспроизведение**

- AirPlay 2 и AirPlay 1 с iPhone, iPad и Mac
- ALAC без потерь до 48 кГц / 24 бит, а также AAC
- С AirPlay 2 музыка продолжается после звонка, Siri или уведомления
- Название, исполнитель, альбом и обложка трека
- Пауза, переключение и громкость с компьютера управляют воспроизведением на iPhone
- Пароль по желанию (AirPlay 1)

**Звук**

- Вывод через WASAPI, монопольный режим (bit-perfect) в обход микшера Windows
- Режимы задержки: от самой быстрой реакции до самого стабильного звука на слабом Wi-Fi
- 10-полосный эквалайзер с пресетами и предусилением, кроссфид для наушников и выравнивание громкости

**Windows**

- Трек и кнопки в медиапанели Windows и на экране блокировки
- Мультимедийные клавиши и клавиши громкости управляют iPhone
- Мини-плеер в углу экрана поверх всех окон
- Значок в трее, уведомления о новых треках, запуск вместе с Windows
- Светлая и тёмная тема — как в Windows или на ваш выбор
- Настройки в стиле Windows 11: с поиском и объяснением к каждому параметру
- Один exe без дополнительных библиотек. Sonora Play сама сообщит о новой версии.
- Русский и английский. Немецкий, испанский, каталанский и японский переведены частично.

<table>
  <tr>
    <td width="55%">
      <picture>
        <source media="(prefers-color-scheme: dark)" srcset="docs/images/settings-dark.png">
        <img src="docs/images/settings-light.png" alt="Настройки: разделы слева, карточки справа и объяснение монопольного режима">
      </picture>
    </td>
    <td width="45%">
      <picture>
        <source media="(prefers-color-scheme: dark)" srcset="docs/images/mini-dark.png">
        <img src="docs/images/mini-light.png" alt="Мини-плеер: обложка, трек, предыдущий, пауза, следующий">
      </picture>
      <p>
        <b>Настройки</b>: у каждого параметра есть <code>?</code> — что он делает, зачем и когда его менять.<br><br>
        <b>Мини-плеер</b>: перетащите в любой угол, двойной щелчок открывает главное окно, правый щелчок позволяет скрыть.
      </p>
    </td>
  </tr>
</table>

## Установка

Нужна 64-разрядная Windows 10 (версия 1809 или новее) или Windows 11. На компьютерах с Arm64 сборка x64 работает
в режиме эмуляции. Скачать можно на [странице выпусков](https://github.com/nrksu1tan/SonoraPlay/releases/latest):

| Файл | Что это |
|---|---|
| `SonoraPlay-<версия>-setup.exe` | **Установщик (рекомендуется).** Обычная установка Windows: ставит Sonora Play для всех пользователей в `C:\Program Files\Sonora Play`, добавляет в меню «Пуск», открывает ей брандмауэр Windows в частных сетях и по желанию включает запуск вместе с Windows. Чтобы обновить программу, запустите установщик новой версии — настройки сохранятся. |
| `SonoraPlay-<версия>-win64.zip` | **Портативная версия.** Распакуйте куда угодно и запустите `SonoraPlay.exe`. Когда брандмауэр Windows спросит, разрешите доступ в частных сетях. |
| `SHA256SUMS.txt` | Хеши SHA-256 обоих файлов. Сверьте их с `Get-FileHash <файл>` в PowerShell. |

У Sonora Play пока нет цифровой подписи. При первом запуске Microsoft Defender SmartScreen может показать «Система
Windows защитила ваш компьютер»: нажмите **Подробнее**, затем **Выполнить в любом случае**.

Удалить программу можно в **Параметры > Приложения**. Настройки остаются в `%APPDATA%\Sonora Play` и подхватятся,
если установить Sonora Play снова.

## Клавиши

| Клавиши | В главном окне |
|---|---|
| <kbd>Ctrl</kbd> + <kbd>,</kbd> | Настройки |
| <kbd>Ctrl</kbd> + <kbd>E</kbd> | Звук и эквалайзер |
| <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>M</kbd> | Мини-плеер |
| <kbd>Ctrl</kbd> + <kbd>M</kbd> | Свернуть в трей |
| <kbd>F1</kbd> | О программе |
| <kbd>F10</kbd> или правый щелчок | Меню |
| <kbd>Ctrl</kbd> + <kbd>Q</kbd> | Выйти (закрытие окна оставляет Sonora Play в трее) |

Мультимедийные клавиши (пауза, следующий, предыдущий) и клавиши громкости управляют iPhone, пока он подключён, —
в любом приложении.

## Если что-то не работает

<details>
<summary><b>iPhone не видит компьютер в списке AirPlay</b></summary>

- iPhone и компьютер должны быть в одной сети. Гостевые сети часто изолируют устройства друг от друга.
- В Windows откройте **Параметры > Сеть и Интернет**, выберите подключение и сделайте его **частной сетью**. В
  общедоступной сети брандмауэр Windows блокирует AirPlay.
- Портативная версия: когда брандмауэр спрашивал доступ, его нужно было разрешить для частных сетей. Проверьте
  в **Безопасность Windows > Брандмауэр и защита сети > Разрешить работу с приложением через брандмауэр**.
- В **Настройки > Приёмник > Обнаружение служб** попробуйте другой вариант. «Apple Bonjour» нужна служба Bonjour,
  она ставится, например, вместе с iTunes.
- VPN на компьютере или на iPhone может скрывать устройства друг от друга.

</details>

<details>
<summary><b>Звук заикается или пропадает</b></summary>

Выберите **Стабильно** в **Настройки > Звук > Задержка**. Помогает и подключение компьютера кабелем, и Wi-Fi 5 ГГц на
iPhone. С AirPlay 2 звук буферизуется заранее, поэтому не выключайте его в **Настройки > Приёмник**.

</details>

<details>
<summary><b>Воспроизведение останавливается при звонке</b></summary>

Так ведёт себя AirPlay 1. С AirPlay 2 iOS сохраняет подключение во время звонков, Siri и уведомлений. AirPlay 2 включён
по умолчанию, но не работает, пока задан пароль: уберите пароль в **Настройки > Приёмник**.

</details>

<details>
<summary><b>Отправляет ли Sonora Play какие-то данные?</b></summary>

Между вашими устройствами в вашей сети ходят только звук и сведения о треке. Кроме этого, Sonora Play раз в день
спрашивает у github.com, какая версия последняя. Это можно выключить в **Настройки > Система**. О вас и о вашем
компьютере ничего не отправляется.

</details>

<details>
<summary><b>Где настройки и журнал?</b></summary>

Настройки лежат в `%APPDATA%\Sonora Play\config.json`. Пароль и ключ AirPlay 2 зашифрованы под вашей учётной записью
Windows. Если включить **Настройки > Система > Записывать журнал в файл**, Sonora Play пишет `SonoraPlay.log` в папку
пользователя. Кнопка рядом открывает эту папку. Прикладывайте журнал к сообщениям об ошибках.

</details>

## Сборка

Понадобятся Visual Studio 2022 или новее с нагрузкой «Разработка классических приложений на C++» (в неё входят CMake
и Ninja), Git и [Inno Setup](https://jrsoftware.org/isinfo.php) 6.3 или новее — для установщика. Зависимости берутся
из [vcpkg](https://github.com/microsoft/vcpkg) и линкуются статически: Qt 6 (`qtbase`), OpenSSL, spdlog, sockpp,
WinToast, GoogleTest и FFmpeg (`avcodec`, `swresample`) для AirPlay 2.

1. Склонируйте vcpkg рядом с репозиторием — там его ищут пресеты CMake. Нужен полный клон, не `--depth 1`: `vcpkg.json`
   фиксирует версии коммитом `builtin-baseline`.

   ```
   git clone https://github.com/microsoft/vcpkg ..\vcpkg
   ..\vcpkg\bootstrap-vcpkg.bat -disableMetrics
   ```

2. В «Developer PowerShell for Visual Studio» в папке репозитория выполните конфигурацию и сборку:

   ```
   cmake --preset x64-Release
   cmake --build out\build\x64-Release
   ```

   Первая конфигурация собирает Qt, FFmpeg, OpenSSL и остальное — это час или больше. vcpkg кеширует результат, и
   следующие сборки идут быстро. Чтобы сэкономить время, добавьте `-DVCPKG_HOST_TRIPLET=x64-windows-static` к первой
   команде, иначе vcpkg соберёт Qt второй раз как инструмент сборки. Результат — `out\build\x64-Release\SonoraPlay.exe`,
   которому не нужны DLL.

3. Запустите тесты: `SonoraPlayTest` (протоколы, звук, сеть) и `SonoraPlayUiTest` (настройки, окна, тексты, тема).

   ```
   ctest --test-dir out\build\x64-Release --output-on-failure
   ```

4. Соберите установщик:

   ```
   "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" /DAppVersion=1.2.3 installer\SonoraPlay.iss
   ```

   Он появится в `installer\Output\SonoraPlay-1.2.3-setup.exe`.

`SonoraPlay.exe --ui-preview=<папка>` рисует все окна в светлой и тёмной теме, на русском и английском, в файлы PNG
(скриншоты выше сделаны так). `--export-icon=<папка>` сохраняет значок программы.

GitHub Actions так же собирает и проверяет каждый пуш, а для каждого тега `v*` публикует выпуск. Подробнее —
в [docs/RELEASING.md](docs/RELEASING.md).

### Структура проекта

| Папка | Что внутри |
|---|---|
| `app/` | Приложение: главное окно, настройки, трей, интеграция с Windows |
| `app/ui/` | Внешний вид: тема, стиль, элементы управления, проигрыватель, мини-плеер, значки (всё рисуется кодом) |
| `app/localization/` | Тексты на всех языках |
| `lib/` | AirPlay 1 (RAOP) и AirPlay 2, декодирование звука, вывод через WASAPI, обработка звука |
| `test/`, `test/ui/` | Модульные тесты и тесты интерфейса (GoogleTest) |
| `installer/` | Скрипт Inno Setup |
| `docs/` | Заметки об AirPlay 2, порядок выпуска версий |

## Участие

Сообщения об ошибках и пул-реквесты приветствуются. В сообщении об ошибке укажите версию Windows, устройство и
приложение, с которого играете, и приложите `SonoraPlay.log` (см. [выше](#если-что-то-не-работает)). Делайте
пул-реквесты по одной теме и проверяйте, что обе тестовые программы проходят.

## История

Sonora Play делает [Nursultan](https://github.com/nrksu1tan). Проект начался в 2026 году как продолжение
[ShairportQt](https://github.com/Frank-Friemel/ShairportQt) Франка Фримеля (порта Shairport4w на Qt) и вырос в
самостоятельную программу: AirPlay 2 по умолчанию, вывод звука через WASAPI, обработка звука, новый интерфейс,
установщик и выпуски. В репозитории сохранена вся история, поэтому коммиты ShairportQt — тоже её часть.

Если вы пользовались ShairportQt: при первом запуске Sonora Play подхватит его настройки и автозапуск. Не запускайте их
одновременно — у них один и тот же идентификатор AirPlay.

## Благодарности

- **[Nursultan](https://github.com/nrksu1tan)** — автор и разработчик Sonora Play
- **Франк Фримель (Frank Friemel)** — автор [ShairportQt](https://github.com/Frank-Friemel/ShairportQt) и Shairport4w,
  на коде которых основана Sonora Play
- **Джеймс Лэрд (James Laird)** — автор оригинального [Shairport](https://github.com/abrasive/shairport)
- **Адриен Тубиана (Adrien Toubiana**, [adrientoub](https://github.com/adrientoub)) — автор приёмника AirPlay 2
  ([ShairportQt PR #45](https://github.com/Frank-Friemel/ShairportQt/pull/45))
- **Майк Брэди (Mike Brady)** и авторы [Shairport Sync](https://github.com/mikebrady/shairport-sync) — ответы FairPlay
  (лицензия MIT)
- **[maboroshin](https://github.com/maboroshin)** — японский перевод
- Код в составе репозитория: [cpp-httplib](https://github.com/yhirose/cpp-httplib) (Yuji Hirose, MIT),
  [RapidJSON](https://github.com/Tencent/rapidjson) (Tencent и Milo Yip, MIT), `dns_sd.h` от Apple (BSD-3-Clause)
- Библиотеки: Qt, OpenSSL, spdlog, sockpp, WinToast, FFmpeg и GoogleTest

## Лицензия

[GPL-3.0](LICENSE), как и у ShairportQt. В некоторых файлах свои уведомления MIT или BSD, они сохранены в исходниках.

AirPlay, iPhone, iPad и Mac — товарные знаки Apple Inc. Sonora Play не связана с Apple и не одобрена ею.

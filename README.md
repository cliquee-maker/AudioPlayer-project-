# LOCAL AUDIO RHYTHMIC PLAYER

[![CI](https://github.com/cliquee-maker/AudioPlayer-project-/actions/workflows/ci.yml/badge.svg)](https://github.com/cliquee-maker/AudioPlayer-project-/actions/workflows/ci.yml)

Кроссплатформенный настольный аудиоплеер на **C++17** и **Qt 6** для Linux и Windows. Объединяет локальную медиатеку с кэшированием в SQLite, плейлисты и очередь воспроизведения, визуализацию звука, синхронизированные тексты песен (караоке), локальные и внешние рекомендации, адаптивные темы оформления и интеграцию с системой через MPRIS2.

---

## Документация

- [Интерфейс и управление](docs/UI.md)
- [Медиатека, базы данных и плейлисты](docs/DB.md)
- [Воспроизведение и эквалайзер](docs/Audio.md)
- [Внешние сервисы и тексты песен](docs/API.md)
- [CI/CD и выпуск сборки Windows x64](docs/CI-CD.md)

## Возможности

### Библиотека и метаданные
- **Поддерживаемые форматы:** `MP3`, `WAV`, `OGG`, `FLAC`.
- **Сканирование папок и открытие файлов:** рекурсивное сканирование выбранной папки или быстрый запуск отдельного файла (`Ctrl+O`).
- **Чтение тегов и обложек (TagLib):** название, исполнитель, альбом, жанр, длительность и встроенная обложка альбома.
- **Инкрементальный кэш в SQLite:** при повторном сканировании неизменённые файлы (по `mtime` и размеру) не перечитываются; обложки кэшируются на диске.
- **Два вида каталога:** таблица треков и сетка альбомов с переходом к трекам альбома, мгновенный поиск и сортировка.

<img width="2560" height="1600" alt="image" src="https://github.com/user-attachments/assets/f5e721e7-d408-46c5-9b06-afc4486c4f45" />


### Воспроизведение и очередь
- **Транспорт и режимы:** воспроизведение, пауза, стоп, перемотка кликом по шкале прогресса, переключение треков, повтор (`Выкл` / `Трек` / `Плейлист`) и перемешивание (`Shuffle`).
- **Управление громкостью:** логарифмическая шкала громкости, выбор между ползунком и круглой ручкой (`VolumeDial`), быстрое приглушение звука (`Ctrl+M`).
- **Горячее переключение аудиовыхода:** автоматическое восстановление воспроизведения при подключении или отключении наушников и колонок.
- **Активная очередь:** отдельная вкладка с добавлением треков и альбомов в очередь, переупорядочиванием и быстрым переходом к любому треку.
- **Интеграция с Linux MPRIS2 (D-Bus):** отображение текущего трека и обложки в окружении рабочего стола и на экране блокировки, управление с мультимедийных клавиш и Bluetooth-гарнитур.

### Эквалайзер
Откройте **Сервис → Эквалайзер** и отметьте **Включить эквалайзер**. Выберите пресет или настройте предусиление и 10 полос от 60 Гц до 16 кГц. Диапазон каждого регулятора ±12 дБ, шаг 0,5 дБ. Если слышны искажения, уменьшите предусиление.

- Двойной щелчок возвращает полосу к 0 дБ. Кнопка **Сбросить** обнуляет все регуляторы.
- **Пользовательская** возвращает последнюю ручную настройку. Кнопка **Сохранить…** добавляет её под выбранным именем. Сохранённые пресеты и состояние эквалайзера остаются на этом компьютере.
- Обработка требует Qt 6.8+ с FFmpeg и аудиовыходом, поддерживающим стерео 48 кГц Float. При недоступности обработки используется обычный вывод плеера.

### Плейлисты
- **Управление коллекциями:** создание и удаление пользовательских плейлистов, добавление и удаление треков, добавление целых альбомов.
- **Хранение в `.plst` (JSON):** автоматическое сохранение и загрузка всех плейлистов через `nlohmann/json`.

### Синхронизированные тексты песен (LRCLIB)
- **Автозагрузка и кэш:** асинхронный поиск текстов текущего трека через [LRCLIB](https://lrclib.net) с локальным кэшированием в SQLite.
- **Караоке-режим:** парсинг `.lrc`, подсветка и плавная прокрутка активной строки, переход к нужному моменту трека по клику на строку (click-to-seek).

### Статистика и рекомендации
- **Учёт прослушиваний:** сохранение истории воспроизведения, подсчёт завершённых прослушиваний, топ исполнителей, треков и жанров по периодам (`7 дней`, `30 дней`, `Год`, `За всё время`).
- **Локальные подборки:** автоматическое формирование полок рекомендаций (*«Похожее на любимое»*, *«Любимые жанры»*, *«Для вечера»*, *«Новое из библиотеки»*), работающее полностью офлайн.
- **Внешние открытия (MusicBrainz + ListenBrainz):** поиск похожих исполнителей, популярных релизов и сайд-проектов с ограничением частоты запросов (`RateLimiter`) и кэшированием ответов (`ApiCache`).

### Интерфейс, визуализация и персонализация
- **Визуализатор (`QPainter`):** столбцы спектра и осциллограф с переключением двойным кликом или из меню.
- **Темы оформления:** системная, тёмная, светлая, адаптивная и собственный градиент.
- **Стиль обложки:** статичная обложка или вращающаяся виниловая пластинка.
- **Полноэкранный режим (`F` / `F11`):** адаптивный живой фон из обложки и переключаемая панель синхронизированных текстов.
- **Мини-режим (`M`):** компактное окно управления поверх других окон.
- **Язык интерфейса:** переключение между **Русским** и **English** на лету без перезапуска.

---

## Горячие клавиши

Одноклавишные комбинации автоматически игнорируются, когда фокус находится в поле ввода текста.

| Клавиша | Действие |
|---|---|
| `Space` / `F6` / `MediaPlayPause` | Воспроизведение / Пауза |
| `F7` / `MediaStop` | Стоп |
| `N` / `F8` / `MediaNext` | Следующий трек |
| `P` / `F5` / `MediaPrevious` | Предыдущий трек |
| `←` / `→` | Перемотка на −5 / +5 секунд |
| `↑` / `↓` | Громкость ±5% (вне списков и ползунков) |
| `Ctrl+M` | Приглушить / вернуть звук |
| `Ctrl+O` | Открыть аудиофайл |
| `Ctrl+R` | Показать / скрыть панель рекомендаций |
| `M` | Открыть мини-режим (`M` или `Esc` — выход) |
| `F` / `F11` | Полноэкранный режим (`F`, `F11` или `Esc` — выход; `L` — показать/скрыть текст) |
| `Ctrl+Q` | Выход |

---

## Технологический стек

- **Язык и сборка:** C++17, CMake ≥ 3.22 (`AUTOMOC` / `AUTOUIC` / `AUTORCC`, `CMakePresets.json`)
- **Фреймворк:** Qt 6 (`Core`, `Gui`, `Widgets`, `Multimedia`, `Sql`, `Network`, `Test`, опционально `DBus` на Linux)
- **Хранение данных:** SQLite (через `Qt6::Sql`) для медиатеки, статистики и кэшей; `nlohmann/json` для плейлистов `.plst`
- **Метаданные аудио:** TagLib
- **Внешние API:** LRCLIB, MusicBrainz, ListenBrainz (бесплатные публичные API без токенов)

---

## Сборка и запуск

`CMakeLists.txt` единый для Linux и Windows. Если `nlohmann/json` или `TagLib` не найдены в системе или vcpkg, CMake автоматически скачает и соберёт их из исходников через `FetchContent` (`-DAUDIOPLAYER_FETCH_DEPS=ON`, включено по умолчанию).

### Linux (Arch / Manjaro)

```bash
sudo pacman -S --needed base-devel cmake ninja qt6-base qt6-multimedia taglib nlohmann-json
cmake --preset linux-system
cmake --build --preset linux-system --parallel
./build/linux-system/app
```

### Linux (Ubuntu / Debian)

TagLib в Ubuntu/Debian подключается через `pkg-config` — CMake находит его автоматически.

```bash
sudo apt update
sudo apt install -y cmake ninja-build g++ pkg-config \
  qt6-base-dev qt6-multimedia-dev libqt6sql6-sqlite \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
  libtag1-dev nlohmann-json3-dev

cmake --preset linux-system
cmake --build --preset linux-system --parallel
./build/linux-system/app
```

### Windows (MSVC + vcpkg + Qt 6)

1. **Установите Qt 6** (`MSVC 2022 64-bit` и модуль **Qt Multimedia**) любым из способов:
   - Через [официальный установщик Qt](https://www.qt.io/download-qt-installer): выберите `Qt 6.x → Desktop → MSVC 2022 64-bit` и дополнительно `Qt Multimedia`.
   - Через консоль с помощью `aqtinstall` (без аккаунта):
     ```powershell
     pip install aqtinstall
     aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -m qtmultimedia
     ```
   Сохраните путь к Qt в переменную окружения `QT_ROOT_DIR`:
   ```powershell
   setx QT_ROOT_DIR "C:\Qt\6.8.3\msvc2022_64"
   ```

2. **Подготовьте vcpkg** (зависимости `taglib` и `nlohmann-json` описаны в `vcpkg.json` в корне проекта):
   ```powershell
   git clone https://github.com/microsoft/vcpkg C:\vcpkg
   C:\vcpkg\bootstrap-vcpkg.bat
   setx VCPKG_ROOT "C:\vcpkg"
   ```

3. **Соберите проект** из *Developer PowerShell for VS 2022*:
   ```powershell
   cmake --preset windows-msvc
   cmake --build --preset windows-msvc --parallel
   ```
   При наличии `windeployqt` рядом с Qt все необходимые DLL и плагины (включая бэкенд `Qt Multimedia`) копируются к `app.exe` автоматически после сборки. Если этого не произошло, выполните вручную:
   ```powershell
   & "$env:QT_ROOT_DIR\bin\windeployqt.exe" build\windows-msvc\app.exe
   ```

> **Примечания по сборке:**
> - Поддерживается любая версия **Qt 6.x** (`find_package(Qt6 ...)` без жёсткой привязки к минорной версии).
> - На Windows не форсируйте `/MT` (`CMAKE_MSVC_RUNTIME_LIBRARY`): Qt и триплет `x64-windows` в vcpkg собраны с `/MD`, смешивание рантаймов приводит к ошибке линковки `LNK2038`.
> - Чтобы запретить загрузку зависимостей через `FetchContent` и использовать только системные пакеты, передайте `-DAUDIOPLAYER_FETCH_DEPS=OFF`.

### Доступные пресеты CMake

| Пресет | Назначение |
|---|---|
| `linux-system` | Linux, системные пакеты (`RelWithDebInfo`) |
| `windows-msvc` | Windows, MSVC + Ninja + vcpkg + Qt 6 (`RelWithDebInfo`) |
| `windows-msvc-debug` | Windows, отладочная сборка MSVC (`Debug`) |
| `windows-mingw` | Windows, MinGW-w64 + Ninja (`RelWithDebInfo`) |

---

## Тестирование

Тесты написаны на **Qt Test** и запускаются через **CTest** (`BUILD_TESTING=ON` по умолчанию):

```bash
cmake --preset linux-system
cmake --build --preset linux-system --parallel
QT_QPA_PLATFORM=offscreen ctest --test-dir build/linux-system --output-on-failure
```

Набор тестов покрывает основные модули проекта:
- **БД и медиатека:** `test_database`, `test_music_library`, `musiclibrary`
- **Плейлисты и хранилище:** `playlist`, `playliststore`
- **Статистика и рекомендации:** `test_stats_database`, `test_stats`, `test_playback_tracker`, `test_recommendations`
- **Сетевые клиенты и тексты песен (с подменяемым HTTP-обработчиком):** `test_http`, `test_lyrics`, `test_musicbrainz`, `test_listenbrainz`
- **Эквалайзер и обработка звука:** `equalizer`
- **GUI и системная интеграция:** `gui`, `test_mpris` (на Linux при наличии `Qt6::DBus`)

GitHub Actions собирает и тестирует проект на Linux и Windows при обновлении PR и ветки `main`. Инструкции по скачиванию ZIP и подготовке черновика релиза см. в [документации CI/CD](docs/CI-CD.md).

---

## Архитектура и структура проекта

Кодовая база разделена на статические библиотеки CMake, чтобы бизнес-логика, работа с БД и сетевые клиенты не зависели от GUI и легко тестировались:

- **`audio`** — `AudioEngine`: обёртка над `QMediaPlayer` и `QAudioOutput`, горячее переключение устройств вывода.
- **`library`** — `MusicLibrary`, `Playlist`, `PlaylistStore`, SQLite (`Database`, `StatsDatabase`), статистика (`ListeningStats`, `PlaybackTracker`) и локальный движок рекомендаций (`RecommendationEngine`, `RecommendationService`).
- **`services`** — HTTP-слой (`HttpClient`, `RateLimiter`, `ApiCache`), клиенты `MusicBrainzClient`, `ListenBrainzClient`, `ExternalDiscoveryService` и слой текстов (`LrcParser`, `LrclibClient`, `LyricsCache`, `LyricsService`).
- **`gui`** — `MainWindow`, панели каталога/альбомов, плейлистов, очереди, рекомендаций и текстов, `Visualizer`, темы (`ThemeManager`, `AdaptiveBackdrop`), `FullscreenWindow`, `MiniPlayerWindow`, переводчик `AppTranslator` и `MprisController`.
- **`app`** — точка входа `src/main.cpp`, связывающая все компоненты.

```text
AudioPlayer-project-/
├── .github/workflows/ci.yml   # Проверки Linux и Windows, черновик релиза
├── docs/                      # Документация по модулям и сборке
├── scripts/package-windows.ps1 # Упаковка Windows x64
├── assets/
│   ├── music/                 # Папка с локальными треками по умолчанию
│   ├── themes/                # QSS-темы (dark.qss, light.qss, adaptive.qss)
│   ├── resources.qrc          # Ресурсы приложения (виниловая пластинка и др.)
│   └── themes.qrc             # Ресурсы тем оформления
├── include/                   # Заголовочные файлы (.hpp)
│   ├── api/                   # HttpClient, RateLimiter, ApiCache, MusicBrainz/ListenBrainz
│   ├── audio/                 # AudioEngine
│   ├── db/                    # Database (SQLite-кэш медиатеки)
│   ├── gui/                   # Главное окно, панели, визуализатор, темы, MPRIS2
│   ├── library/               # Track, MusicLibrary, Playlist, PlaylistStore
│   ├── lyrics/                # LrcParser, LrclibClient, LyricsCache, LyricsService
│   ├── recommend/             # RecommendationEngine, RecommendationService
│   └── stats/                 # StatsDatabase, ListeningStats, PlaybackTracker
├── src/                       # Реализации (.cpp) и main.cpp
├── tests/                     # Автотесты Qt Test + tests/CMakeLists.txt
├── CMakeLists.txt             # Конфигурация сборки и зависимостей
├── CMakePresets.json          # Пресеты для Linux и Windows
├── vcpkg.json                 # Манифест зависимостей для Windows
└── README.md
```

Пользовательские данные сохраняются в системном каталоге приложения (`QStandardPaths::AppDataLocation`):
- `audioplayer.db` и `covers/` — кэш медиатеки и извлечённых обложек;
- `stats.db` — история прослушиваний, кэш текстов LRCLIB и кэш ответов MusicBrainz/ListenBrainz;
- `playlists.plst` — пользовательские и рекомендательные плейлисты.

### Правила кроссплатформенности

- Все пути к файлам формируются через `QDir` / `QFileInfo` / `std::filesystem::path`, без ручной конкатенации через `/`.
- Доступ к встроенным ассетам осуществляется через макрос `AUDIOPLAYER_ASSETS_DIR` или ресурсы Qt (`:/...`), а не относительно текущей рабочей директории.
- Платформозависимый код (например, D-Bus / MPRIS2) изолируется за флагами сборки (`AUDIOPLAYER_HAS_MPRIS`, `Q_OS_WIN`).

---

## Команда проекта

- **Никита Рудинский** — архитектура, `AudioEngine` (воспроизведение, горячее переключение устройств вывода), интеграция MPRIS2, сборка CMake и CI.
- **Лукашевич Арсений** — графический интерфейс на Qt Widgets (каталог и альбомы, полноэкранный и мини-режим, темы и адаптивный фон, визуализатор, локализация).
- **Маскалик Алексей** — медиатека и TagLib, плейлисты (`.plst`), SQLite-базы данных, статистика прослушиваний, локальные и внешние рекомендации, тексты песен (LRCLIB) и автотесты.

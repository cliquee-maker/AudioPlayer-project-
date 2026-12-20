cmake_minimum_required(VERSION 3.22)
project(AudioPlayer VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- Общие настройки (одинаково для Linux и Windows) ---
if(MSVC)
    add_compile_options(/utf-8 /permissive- /Zc:__cplusplus)
    # Рантайм оставляем динамическим (/MD, по умолчанию): Qt и vcpkg x64-windows
    # собраны с ним же, а два разных рантайма в одном процессе — источник падений.
else()
    add_compile_options(-Wall -Wextra)
endif()

# Каталог с ассетами: на Windows другая структура папок -> путь задаём через
# макрос, а не вручную в коде.
set(AUDIOPLAYER_ASSETS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets")

# --- Qt (Qt Widgets) ---
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# --- Зависимости ---
# 1) Пробуем найти установленные пакеты:
#      Linux  -> pacman/apt: qt6-base, taglib, nlohmann-json
#      Windows-> vcpkg: qt6-base, taglib, nlohmann-json
# 2) Если не нашли и AUDIOPLAYER_FETCH_DEPS=ON -> собираем из исходников
#    (FetchContent), чтобы другу на Windows хватило только CMake + компилятора.
option(AUDIOPLAYER_FETCH_DEPS "Собирать отсутствующие зависимости из исходников" ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Multimedia Sql Network)
if(UNIX AND NOT APPLE)
    find_package(Qt6 QUIET COMPONENTS DBus)
endif()
find_package(nlohmann_json QUIET)
find_package(taglib QUIET)

# Ubuntu/Debian libtag1-dev не содержит CMake-конфига (в отличие от Arch и
# vcpkg), только pkg-config-файл taglib.pc. Пробуем его как запасной путь.
if(NOT taglib_FOUND)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(TAGLIB QUIET IMPORTED_TARGET taglib)
    endif()
endif()

# --- nlohmann/json (header-only) ---
if(NOT nlohmann_json_FOUND AND AUDIOPLAYER_FETCH_DEPS)
    message(STATUS "nlohmann_json не найден -> FetchContent")
    include(FetchContent)
    FetchContent_Declare(nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG        v3.12.0
        GIT_SHALLOW    TRUE)
    set(JSON_BuildTests OFF CACHE INTERNAL "")
    FetchContent_MakeAvailable(nlohmann_json)
    set(nlohmann_json_FOUND TRUE)
endif()

# --- TagLib ---
if(NOT taglib_FOUND AND NOT TAGLIB_FOUND AND AUDIOPLAYER_FETCH_DEPS)
    message(STATUS "taglib не найден -> FetchContent")
    include(FetchContent)
    # TagLib требует zlib
    find_package(ZLIB QUIET)
    if(NOT ZLIB_FOUND)
        FetchContent_Declare(zlib
            GIT_REPOSITORY https://github.com/madler/zlib.git
            GIT_TAG        v1.3.1
            GIT_SHALLOW    TRUE)
        set(ZLIB_BUILD_EXAMPLES OFF CACHE INTERNAL "")
        FetchContent_MakeAvailable(zlib)
        if(TARGET zlibstatic AND NOT TARGET ZLIB::ZLIB)
            add_library(ZLIB::ZLIB ALIAS zlibstatic)
        endif()
    endif()
    FetchContent_Declare(taglib
        GIT_REPOSITORY https://github.com/taglib/taglib.git
        GIT_TAG        v2.3.2
        GIT_SHALLOW    TRUE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(TAGLIB_WITH_ASF OFF CACHE BOOL "" FORCE)
    set(TAGLIB_WITH_MP4 OFF CACHE BOOL "" FORCE)
    set(TAGLIB_WITH_MATROSKA OFF CACHE BOOL "" FORCE)
    set(TAGLIB_WITH_OPUS OFF CACHE BOOL "" FORCE)
    set(TAGLIB_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(taglib)
    set(taglib_FOUND TRUE)
endif()

if(NOT nlohmann_json_FOUND)
    message(FATAL_ERROR "Не найден nlohmann/json. Установите его (vcpkg install nlohmann-json) "
                        "или включите -DAUDIOPLAYER_FETCH_DEPS=ON")
endif()
if(NOT taglib_FOUND AND NOT TAGLIB_FOUND)
    message(FATAL_ERROR "Не найден TagLib. Установите его (vcpkg install taglib, "
                        "libtag1-dev или taglib) или включите -DAUDIOPLAYER_FETCH_DEPS=ON")
endif()

# У разных дистрибутивов/способов сборки имя таргета TagLib отличается:
#   TagLib::TagLib / TagLib::tag  — системный пакет, vcpkg
#   taglib / taglib::taglib        — сборка из исходников (FetchContent)
if(TARGET TagLib::TagLib)
    set(AUDIOPLAYER_TAGLIB_TARGET TagLib::TagLib)
elseif(TARGET TagLib::tag)
    set(AUDIOPLAYER_TAGLIB_TARGET TagLib::tag)
elseif(TARGET PkgConfig::TAGLIB)
    set(AUDIOPLAYER_TAGLIB_TARGET PkgConfig::TAGLIB)
elseif(TARGET taglib::taglib)
    set(AUDIOPLAYER_TAGLIB_TARGET taglib::taglib)
elseif(TARGET taglib)
    set(AUDIOPLAYER_TAGLIB_TARGET taglib)
else()
    message(FATAL_ERROR "TagLib найден, но неизвестное имя таргета")
endif()

# --- Аудиодвижок (QMediaPlayer + QAudioOutput) ---
# Отдельная библиотека: от неё зависит GUI.
add_library(audio STATIC
    src/audio/AudioEngine.cpp
    src/audio/Equalizer.cpp
    src/audio/EqualizerOutput.cpp
    include/audio/Equalizer.hpp
    include/audio/EqualizerOutput.hpp
    include/audio/AudioEngine.hpp  # для AUTOMOC (Q_OBJECT)
)
target_include_directories(audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(audio PUBLIC Qt6::Core Qt6::Multimedia)

# --- Библиотека треков/плейлистов/данных (тестируемая логика) ---
# Вынесена из app в отдельный таргет, чтобы тесты линковались с той же
# реализацией, что и приложение. Заголовки с Q_OBJECT перечислены здесь,
# чтобы AUTOMOC генерировал метаобъекты ровно один раз.
add_library(library STATIC
    src/library/Playlist.cpp
    src/library/PlaylistStore.cpp
    src/library/MusicLibrary.cpp
    src/db/Database.cpp
    src/stats/StatsDatabase.cpp
    src/stats/ListeningStats.cpp
    src/stats/PlaybackTracker.cpp
    src/recommend/RecommendationEngine.cpp
    src/recommend/RecommendationService.cpp
    include/library/Track.hpp
    include/library/MusicLibrary.hpp
    include/library/Playlist.hpp
    include/library/PlaylistStore.hpp
    include/db/Database.hpp
    include/stats/StatsDatabase.hpp
    include/stats/ListeningStats.hpp
    include/stats/PlaybackTracker.hpp
    include/recommend/RecommendationTypes.hpp
    include/recommend/RecommendationEngine.hpp
    include/recommend/RecommendationService.hpp
)
target_include_directories(library PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(library PUBLIC
    Qt6::Core
    Qt6::Sql
    nlohmann_json::nlohmann_json
    ${AUDIOPLAYER_TAGLIB_TARGET}
)

# --- Сетевые сервисы (этап 4: тексты песен LRCLIB) ---
# Отдельный таргет: сеть не тянется в library и тестируется через
# подменяемый HttpHandler без реальных запросов.
add_library(services STATIC
    src/api/HttpClient.cpp
    src/api/RateLimiter.cpp
    src/api/ApiCache.cpp
    src/api/MusicBrainzClient.cpp
    src/api/ListenBrainzClient.cpp
    src/api/ExternalDiscoveryService.cpp
    src/lyrics/LrcParser.cpp
    src/lyrics/LrclibClient.cpp
    src/lyrics/LyricsCache.cpp
    src/lyrics/LyricsService.cpp
    include/api/ApiConfig.hpp
    include/api/HttpClient.hpp
    include/api/RateLimiter.hpp
    include/api/ApiCache.hpp
    include/api/MusicBrainzClient.hpp
    include/api/ListenBrainzClient.hpp
    include/api/ExternalDiscoveryService.hpp
    include/lyrics/LrcParser.hpp
    include/lyrics/LyricsTypes.hpp
    include/lyrics/LrclibClient.hpp
    include/lyrics/LyricsCache.hpp
    include/lyrics/LyricsService.hpp
)
target_include_directories(services PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(services PUBLIC
    library
    Qt6::Core
    Qt6::Network
)

# --- GUI (этап 3) ---
# Заголовки include/gui/*.hpp перечислены в источниках gui: AUTOMOC
# сканирует только заголовки из sources таргета, так moc сгенерируется
# ровно один раз и не будет дублей символов при линковке. Заголовки
# library/ и stats/ живут в таргете library, чтобы не дублировать moc.
add_library(gui STATIC
    assets/themes.qrc
    src/gui/AdaptiveBackdrop.cpp
    src/gui/AlbumCoverWidget.cpp
    src/gui/AppTranslator.cpp
    src/gui/ClickableSlider.cpp
    src/gui/ControlPanel.cpp
    src/gui/DiscoveryFormatter.cpp
    src/gui/FullscreenWindow.cpp
    src/gui/GradientDialog.cpp
    src/gui/EqualizerDialog.cpp
    src/gui/LibraryModel.cpp
    src/gui/LibraryPanel.cpp
    src/gui/MainWindow.cpp
    src/gui/LyricsPanel.cpp
    src/gui/MiniPlayerWindow.cpp
    src/gui/PlaylistsPanel.cpp
    src/gui/QueuePanel.cpp
    src/gui/RecommendationsPanel.cpp
    src/gui/SimulatedVisualSource.cpp
    src/gui/StatisticsDialog.cpp
    src/gui/ThemeManager.cpp
    src/gui/TrackInfoPanel.cpp
    src/gui/TransportIcons.cpp
    src/gui/Visualizer.cpp
    src/gui/VolumeDial.cpp
    # Заголовки лежат в include/gui/, а не рядом с .cpp — перечисляем явно,
    # иначе AUTOMOC их не найдёт и не будет vtable (Q_OBJECT).
    include/gui/AdaptiveBackdrop.hpp
    include/gui/AlbumCoverWidget.hpp
    include/gui/AppTranslator.hpp
    include/gui/ClickableSlider.hpp
    include/gui/ControlPanel.hpp
    include/gui/DiscoveryFormatter.hpp
    include/gui/FullscreenWindow.hpp
    include/gui/GradientDialog.hpp
    include/gui/EqualizerDialog.hpp
    include/gui/LibraryModel.hpp
    include/gui/LibraryPanel.hpp
    include/gui/MainWindow.hpp
    include/gui/LyricsPanel.hpp
    include/gui/MiniPlayerWindow.hpp
    include/gui/PlaylistsPanel.hpp
    include/gui/QueuePanel.hpp
    include/gui/RecommendationsPanel.hpp
    include/gui/SimulatedVisualSource.hpp
    include/gui/StatisticsDialog.hpp
    include/gui/ThemeManager.hpp
    include/gui/TrackInfoPanel.hpp
    include/gui/TransportIcons.hpp
    include/gui/Visualizer.hpp
    include/gui/VolumeDial.hpp
    include/gui/IVisualSource.hpp
)
target_include_directories(gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(gui PUBLIC
    audio
    library
    services
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Multimedia
)
if(TARGET Qt6::DBus)
    target_sources(gui PRIVATE
        src/gui/MprisController.cpp
        include/gui/MprisController.hpp
    )
    target_link_libraries(gui PUBLIC Qt6::DBus)
    target_compile_definitions(gui PUBLIC AUDIOPLAYER_HAS_MPRIS=1)
endif()

# --- Приложение ---
# Реализации контрактов живут в таргете library, поэтому приложение
# линкуется только с ним.
add_executable(app
    src/main.cpp
    assets/resources.qrc
)
target_link_libraries(app PRIVATE gui library)

# Путь к assets на случай запуска не из корня проекта
target_compile_definitions(app PRIVATE
    AUDIOPLAYER_ASSETS_DIR="${AUDIOPLAYER_ASSETS_DIR}"
    AUDIOPLAYER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    AUDIOPLAYER_VERSION="${PROJECT_VERSION}"
)

if(WIN32)
    # GUI-приложение без консольного окна (уберите WIN32, если нужен вывод в консоль)
    set_target_properties(app PROPERTIES WIN32_EXECUTABLE TRUE)

    # После сборки кладём DLL Qt и плагины (в т.ч. FFmpeg-бэкенд Multimedia)
    # рядом с app.exe — иначе он не запустится и не будет звука.
    find_program(AUDIOPLAYER_WINDEPLOYQT windeployqt HINTS "${QT6_INSTALL_PREFIX}/bin")
    if(AUDIOPLAYER_WINDEPLOYQT)
        add_custom_command(TARGET app POST_BUILD
            COMMAND "${AUDIOPLAYER_WINDEPLOYQT}" --no-translations --no-compiler-runtime
                    --no-opengl-sw "$<TARGET_FILE:app>"
            COMMENT "windeployqt: copying Qt DLLs next to app.exe")
    else()
        message(WARNING "windeployqt не найден — DLL Qt придётся копировать вручную")
    endif()
endif()

# --- Тесты (CTest) ---
# Тесты описаны в tests/CMakeLists.txt. BUILD_TESTING=OFF полностью
# отключает их сборку (например, для релизной сборки приложения).
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

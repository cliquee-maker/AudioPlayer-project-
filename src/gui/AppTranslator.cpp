#include "gui/AppTranslator.hpp"

#include <QByteArray>
#include <QCoreApplication>
#include <QHash>
#include <QPointer>

#include <cstring>

namespace {

const QHash<QByteArray, QString>& englishTable() {
    static const QHash<QByteArray, QString> table = {
        // --- MainWindow: меню и действия ---
        {"Музыка", QStringLiteral("Music")},
        {"Открыть файл…", QStringLiteral("Open file…")},
        {"Открыть аудиофайл", QStringLiteral("Open audio file")},
        {"Аудиофайлы (*.mp3 *.wav *.ogg *.flac);;Все файлы (*)",
         QStringLiteral("Audio files (*.mp3 *.wav *.ogg *.flac);;All files (*)")},
        {"Предыдущий трек", QStringLiteral("Previous track")},
        {"Играть", QStringLiteral("Play")},
        {"Пауза", QStringLiteral("Pause")},
        {"Стоп", QStringLiteral("Stop")},
        {"Следующий трек", QStringLiteral("Next track")},
        {"Приглушить звук", QStringLiteral("Mute")},
        {"В любимые", QStringLiteral("Add to favorites")},
        {"Выход", QStringLiteral("Quit")},
        {"Плейлист", QStringLiteral("Playlist")},
        {"Открыть папку…", QStringLiteral("Open folder…")},
        {"Очистить очередь", QStringLiteral("Clear queue")},
        {"Мои плейлисты", QStringLiteral("My playlists")},
        {"Создать плейлист…", QStringLiteral("New playlist…")},
        {"Сервис", QStringLiteral("Tools")},
        {"Рекомендации", QStringLiteral("Recommendations")},
        {"Мини-режим", QStringLiteral("Mini-mode")},
        {"Полноэкранный режим", QStringLiteral("Fullscreen mode")},
        {"Выйти из полноэкранного режима", QStringLiteral("Exit fullscreen mode")},
        {"Показать текст песни", QStringLiteral("Show lyrics")},
        {"Скрыть текст песни", QStringLiteral("Hide lyrics")},
        {"Текст", QStringLiteral("Lyrics")},
        {"Развернуть окно плеера", QStringLiteral("Expand player window")},
        {"Следующий эффект визуализации", QStringLiteral("Next visualizer effect")},
        {"Эквалайзер…", QStringLiteral("Equalizer…")},
        {"Эквалайзер", QStringLiteral("Equalizer")},
        {"Стандартная", QStringLiteral("Flat")},
        {"Классика", QStringLiteral("Classical")},
        {"Рок", QStringLiteral("Rock")},
        {"Поп", QStringLiteral("Pop")},
        {"Джаз", QStringLiteral("Jazz")},
        {"Хип-хоп", QStringLiteral("Hip-hop")},
        {"Клуб", QStringLiteral("Club")},
        {"Танцевальная", QStringLiteral("Dance")},
        {"Техно", QStringLiteral("Techno")},
        {"Регги", QStringLiteral("Reggae")},
        {"Бас", QStringLiteral("Bass")},
        {"Бас и высокие", QStringLiteral("Bass and treble")},
        {"Высокие частоты", QStringLiteral("Treble")},
        {"Вокал", QStringLiteral("Vocals")},
        {"Пользовательская", QStringLiteral("Custom")},
        {"Включить эквалайзер", QStringLiteral("Enable equalizer")},
        {"Сохранить…", QStringLiteral("Save…")},
        {"Сбросить", QStringLiteral("Reset")},
        {"Предусиление", QStringLiteral("Preamp")},
        {"%1 Гц", QStringLiteral("%1 Hz")},
        {"Частота в Гц  ·  Усиление ±12 дБ  ·  Двойной щелчок сбрасывает полосу", QStringLiteral("Frequency in Hz  ·  Gain ±12 dB  ·  Double-click to reset a band")},
        {"Для обработки звука нужен Qt 6.8 или новее с FFmpeg.", QStringLiteral("Audio processing requires Qt 6.8 or later with FFmpeg.")},
        {"Сохранить пресет", QStringLiteral("Save preset")},
        {"Название пресета", QStringLiteral("Preset name")},
        {"Такое название уже занято.", QStringLiteral("This name is already in use.")},
        {"Удалить выбранный пресет?", QStringLiteral("Delete the selected preset?")},
        {"Обработка недоступна. Проверьте устройство вывода и поддержку FFmpeg.", QStringLiteral("Processing unavailable. Check your output device and FFmpeg support.")},
        {"Персонализация", QStringLiteral("Personalization")},
        {"Круглая ручка громкости", QStringLiteral("Rotary volume knob")},
        {"Обычный ползунок громкости", QStringLiteral("Standard volume slider")},
        {"Обычная обложка", QStringLiteral("Standard album cover")},
        {"Крутящийся винил (обложка)", QStringLiteral("Spinning vinyl cover")},
        {"Тема", QStringLiteral("Theme")},
        {"Системная", QStringLiteral("System")},
        {"Тёмная", QStringLiteral("Dark")},
        {"Светлая", QStringLiteral("Light")},
        {"Адаптивная", QStringLiteral("Adaptive")},
        {"Свой градиент…", QStringLiteral("Custom gradient…")},
        {"Свой градиент", QStringLiteral("Custom gradient")},
        {"Начальный цвет", QStringLiteral("Start color")},
        {"Конечный цвет", QStringLiteral("End color")},
        {"Пресет", QStringLiteral("Preset")},
        {"Пресет градиента", QStringLiteral("Gradient preset")},
        {"Ночь", QStringLiteral("Night")},
        {"Закат", QStringLiteral("Sunset")},
        {"Океан", QStringLiteral("Ocean")},
        {"Лес", QStringLiteral("Forest")},
        {"Свой вариант", QStringLiteral("Custom")},
        {"Язык", QStringLiteral("Language")},
        {"Справка", QStringLiteral("Help")},
        {"О программе", QStringLiteral("About")},
        {"<b>LOCAL AUDIO PLAYER</b><br>"
         "Локальный аудиоплеер с библиотекой, плейлистами и визуализацией.",
         QStringLiteral("<b>LOCAL AUDIO PLAYER</b><br>"
                        "Local audio player with library, playlists and visualizer.")},
        {"Текст песни / Очередь", QStringLiteral("Lyrics / Queue")},
        {"ПКМ — развернуть", QStringLiteral("Right-click to expand")},
        {"Текст песни", QStringLiteral("Lyrics")},
        {"Очередь", QStringLiteral("Queue")},
        {"ПКМ — свернуть", QStringLiteral("Right-click to collapse")},
        {"Свернуть", QStringLiteral("Collapse")},
        {"Развернуть", QStringLiteral("Expand")},
        {"Воспроизведение", QStringLiteral("Playback")},
        {"Не удалось открыть файл:\n%1", QStringLiteral("Could not open file:\n%1")},
        {"Добавить в плейлист", QStringLiteral("Add to playlist")},
        {"Сначала создайте плейлист.", QStringLiteral("Create a playlist first.")},
        {"Плейлист:", QStringLiteral("Playlist:")},

        // --- MainWindow: MusicBrainz и ListenBrainz ---
        {"Добавьте треки с тегом исполнителя, чтобы загрузить рекомендации из MusicBrainz.",
         QStringLiteral("Add tracks with an artist tag to load recommendations from MusicBrainz.")},
        {"Загрузка данных MusicBrainz для «%1»…",
         QStringLiteral("Loading MusicBrainz data for \"%1\"…")},
        {"Ошибка MusicBrainz для «%1»: %2",
         QStringLiteral("MusicBrainz error for \"%1\": %2")},
        {"Исполнитель «%1» не найден в MusicBrainz.",
         QStringLiteral("Artist \"%1\" not found on MusicBrainz.")},
        {"Исполнитель (MusicBrainz): %1",
         QStringLiteral("Artist (MusicBrainz): %1")},
        {"Жанры: %1", QStringLiteral("Genres: %1")},
        {"Не удалось получить список релизов: %1",
         QStringLiteral("Failed to load releases: %1")},
        {"Загрузка релизов…", QStringLiteral("Loading releases…")},
        {"Все найденные релизы уже есть в вашей библиотеке.",
         QStringLiteral("All found releases are already in your library.")},
        {"Релизы, которых нет в библиотеке:",
         QStringLiteral("Releases not in your library:")},
        {"дата неизвестна", QStringLiteral("date unknown")},
        {"Похожие исполнители (ListenBrainz):",
         QStringLiteral("Similar artists (ListenBrainz):")},
        {"Загрузка похожих исполнителей из ListenBrainz…",
         QStringLiteral("Loading similar artists from ListenBrainz…")},
        {"Не удалось получить похожих исполнителей: %1",
         QStringLiteral("Failed to load similar artists: %1")},
        {"Похожие исполнители не найдены.",
         QStringLiteral("No similar artists found.")},
        {" [в библиотеке]", QStringLiteral(" [in library]")},
        {"  Загрузка альбомов и треков…",
         QStringLiteral("  Loading albums and tracks…")},
        {"  Альбомы: %1", QStringLiteral("  Albums: %1")},
        {"  Треки: %1", QStringLiteral("  Tracks: %1")},
        {"Сайд-проекты (MusicBrainz):",
         QStringLiteral("Side projects (MusicBrainz):")},
        {" — сайд-проект (%1)", QStringLiteral(" — side project (%1)")},
        {" — подгруппа", QStringLiteral(" — subgroup")},
        {" — коллаборация", QStringLiteral(" — collaboration")},
        {" — участник", QStringLiteral(" — member")},
        {"Поиск сайд-проектов в MusicBrainz…",
         QStringLiteral("Searching side projects on MusicBrainz…")},
        {"Сайд-проекты не найдены.", QStringLiteral("No side projects found.")},
        {"Пустое имя артиста", QStringLiteral("Empty artist name")},
        {"Пустой MBID артиста", QStringLiteral("Empty artist MBID")},
        {"Пустой список MBID артистов", QStringLiteral("Empty artist MBID list")},
        {"HTTP-клиент не задан", QStringLiteral("HTTP client is not set")},
        {"Артист не найден", QStringLiteral("Artist not found")},
        {"Некорректный ответ MusicBrainz",
         QStringLiteral("Invalid MusicBrainz response")},
        {"Данные ListenBrainz не найдены",
         QStringLiteral("ListenBrainz data not found")},
        {"Некорректный ответ ListenBrainz",
         QStringLiteral("Invalid ListenBrainz response")},
        {"Ошибка ListenBrainz (код %1)",
         QStringLiteral("ListenBrainz error (code %1)")},
        {"Ошибка MusicBrainz (код %1)",
         QStringLiteral("MusicBrainz error (code %1)")},
        {"HTTPS недоступен: установите OpenSSL",
         QStringLiteral("HTTPS is unavailable: install OpenSSL")},

        // --- Статистика прослушиваний ---
        {"Статистика", QStringLiteral("Statistics")},
        {"Статистика прослушиваний", QStringLiteral("Listening statistics")},
        {"Неделя", QStringLiteral("Week")},
        {"Месяц", QStringLiteral("Month")},
        {"Год", QStringLiteral("Year")},
        {"Топ-5 треков", QStringLiteral("Top 5 tracks")},
        {"Топ-5 исполнителей", QStringLiteral("Top 5 artists")},
        {"Время прослушивания: %1", QStringLiteral("Listening time: %1")},
        {"Пока нет прослушиваний за этот период",
         QStringLiteral("No listening history for this period yet")},
        {"%1 ч %2 мин", QStringLiteral("%1 h %2 min")},
        {"%1 мин", QStringLiteral("%1 min")},
        {"%1 с", QStringLiteral("%1 s")},

        // --- LibraryModel и LibraryPanel ---
        {"Название", QStringLiteral("Title")},
        {"Исполнитель", QStringLiteral("Artist")},
        {"Альбом", QStringLiteral("Album")},
        {"Длительность", QStringLiteral("Duration")},
        {"Поиск по названию…", QStringLiteral("Search by title…")},
        {"Папка не выбрана", QStringLiteral("No folder selected")},
        {"Треков в библиотеке: %1", QStringLiteral("Tracks in library: %1")},
        {"Выберите папку с музыкой", QStringLiteral("Choose music folder")},
        {"Добавить в очередь", QStringLiteral("Add to queue")},
        {"Добавить в плейлист…", QStringLiteral("Add to playlist…")},
        {"Все треки", QStringLiteral("All tracks")},
        {"Альбомы", QStringLiteral("Albums")},
        {"Без альбома", QStringLiteral("Unknown album")},
        {"К альбомам", QStringLiteral("Back to albums")},
        {"Разные исполнители", QStringLiteral("Various artists")},
        {"Вид каталога", QStringLiteral("Catalog view")},

        // --- ControlPanel, Visualizer, VolumeDial ---
        {"Громкость", QStringLiteral("Volume")},
        {"Громкость: %1%", QStringLiteral("Volume: %1%")},
        {"Повтор: выкл", QStringLiteral("Repeat: off")},
        {"Повтор: трек", QStringLiteral("Repeat: track")},
        {"Повтор: список", QStringLiteral("Repeat: playlist")},
        {"Эффект: Полосы", QStringLiteral("Effect: Bars")},
        {"Эффект: %1", QStringLiteral("Effect: %1")},
        {"Перемешать", QStringLiteral("Shuffle")},
        {"Полосы", QStringLiteral("Bars")},
        {"Осциллограф", QStringLiteral("Oscilloscope")},

        // --- QueuePanel ---
        {"Очередь пуста", QStringLiteral("Queue is empty")},
        {"Выше", QStringLiteral("Move up")},
        {"Ниже", QStringLiteral("Move down")},
        {"Удалить", QStringLiteral("Remove")},
        {"Убрать из очереди", QStringLiteral("Remove from queue")},

        // --- LyricsPanel и ответы LRCLIB ---
        {"Синхронизация текста", QStringLiteral("Lyrics sync")},
        {"Текст раньше на 0,5 с", QStringLiteral("Lyrics earlier by 0.5 s")},
        {"Текст позже на 0,5 с", QStringLiteral("Lyrics later by 0.5 s")},
        {"Задать смещение…", QStringLiteral("Set offset…")},
        {"Сбросить смещение текста", QStringLiteral("Reset lyrics offset")},
        {"Смещение текста: %1 мс", QStringLiteral("Lyrics offset: %1 ms")},
        {"Смещение текста", QStringLiteral("Lyrics offset")},
        {"Смещение текста в миллисекундах:\n"
         "положительное — текст показывается раньше,\n"
         "отрицательное — позже.",
         QStringLiteral("Lyrics offset in milliseconds:\n"
                        "positive — lyrics appear earlier,\n"
                        "negative — later.")},
        {"Здесь появится текст песни…", QStringLiteral("Lyrics will appear here…")},
        {"Нажмите на строку для перемотки", QStringLiteral("Click a line to seek")},
        {"Загрузка текста…", QStringLiteral("Loading lyrics…")},
        {"Инструментальная композиция (без текста).",
         QStringLiteral("Instrumental track (no lyrics).")},
        {"Текст песни не найден.", QStringLiteral("Lyrics not found.")},
        {"Не удалось загрузить текст песни.", QStringLiteral("Could not load lyrics.")},
        {"Недостаточно тегов для поиска текста",
         QStringLiteral("Not enough tags to search for lyrics")},
        {"Текст не найден", QStringLiteral("Lyrics not found")},
        {"Нет соединения. Текст будет загружен позже.",
         QStringLiteral("No connection. Lyrics will be loaded later.")},
        {"Сеть отключена. Текст будет загружен позже.",
         QStringLiteral("Network is disabled. Lyrics will be loaded later.")},
        {"Некорректный запрос к LRCLIB", QStringLiteral("Invalid LRCLIB request")},
        {"Слишком много запросов к LRCLIB", QStringLiteral("Too many requests to LRCLIB")},
        {"Сервис LRCLIB временно недоступен",
         QStringLiteral("LRCLIB service is temporarily unavailable")},

        // --- PlaylistsPanel ---
        {"Мои плейлисты", QStringLiteral("My playlists")},
        {"К каталогу", QStringLiteral("Back to catalog")},
        {"Создать плейлист", QStringLiteral("Create playlist")},
        {"Удалить плейлист", QStringLiteral("Delete playlist")},
        {"Удалить трек", QStringLiteral("Delete track")},
        {"Выберите плейлист и нажмите «Добавить треки…» либо используйте "
         "ПКМ в каталоге.",
         QStringLiteral("Select a playlist and click \"Add tracks…\", or right-click a track in the catalog.")},
        {"Добавить треки…", QStringLiteral("Add tracks…")},
        {"Новый плейлист", QStringLiteral("New playlist")},
        {"Название:", QStringLiteral("Name:")},
        {"Введите уникальное непустое название.",
         QStringLiteral("Enter a unique non-empty name.")},
        {"Добавить треки", QStringLiteral("Add tracks")},
        {"Треков: %1", QStringLiteral("Tracks: %1")},

        // --- RecommendationsPanel и имена подборок ---
        {"Папки собраны по вашим локальным файлам",
         QStringLiteral("Folders built from your local files")},
        {"Рекомендации из API", QStringLiteral("API Recommendations")},
        {"Обновить", QStringLiteral("Refresh")},
        {"Нажмите «Обновить» или откройте раздел, чтобы загрузить "
         "рекомендации из MusicBrainz и ListenBrainz.",
         QStringLiteral("Click \"Refresh\" or open this section to load recommendations from MusicBrainz and ListenBrainz.")},
        {"К папкам", QStringLiteral("Back to folders")},
        {"В этой папке пока нет треков",
         QStringLiteral("No tracks in this folder yet")},
        {"Открыть подборку «%1»", QStringLiteral("Open \"%1\"")},
        {"Похожее на любимое", QStringLiteral("Similar to favorites")},
        {"Любимые жанры", QStringLiteral("Favorite genres")},
        {"Для вечера", QStringLiteral("For the evening")},
        {"Новое из библиотеки", QStringLiteral("New from library")},
    };
    return table;
}

QPointer<AppTranslator>& translatorInstance() {
    static QPointer<AppTranslator> instance;
    return instance;
}

QString& activeLanguageStorage() {
    static QString activeLang = QStringLiteral("ru");
    return activeLang;
}

}  // namespace

AppTranslator::AppTranslator(QObject* parent) : QTranslator(parent) {}

bool AppTranslator::isEmpty() const {
    return false;
}

QString AppTranslator::translate(const char*, const char* sourceText,
                                 const char*, int) const {
    if (sourceText == nullptr) return {};
    const QByteArray key = QByteArray::fromRawData(
        sourceText, static_cast<int>(std::strlen(sourceText)));
    return englishTable().value(key);
}

void AppTranslator::apply(const QString& language) {
    const QString normalized =
        language.compare(QStringLiteral("en"), Qt::CaseInsensitive) == 0
            ? QStringLiteral("en")
            : QStringLiteral("ru");

    QPointer<AppTranslator>& instance = translatorInstance();
    QString& activeLang = activeLanguageStorage();

    if (normalized == QStringLiteral("en")) {
        if (!instance) {
            instance = new AppTranslator(QCoreApplication::instance());
        }
        if (activeLang != QStringLiteral("en")) {
            QCoreApplication::installTranslator(instance);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LanguageChange);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LanguageChange);
        }
    } else if (instance && activeLang == QStringLiteral("en")) {
        QCoreApplication::removeTranslator(instance);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LanguageChange);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LanguageChange);
    }
    activeLang = normalized;
}

QString AppTranslator::currentLanguage() {
    return activeLanguageStorage();
}

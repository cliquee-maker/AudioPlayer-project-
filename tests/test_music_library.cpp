#include <QtTest/QtTest>

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <attachedpictureframe.h>
#include <id3v2tag.h>
#include <tag.h>
#include <wavfile.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>

#include "db/Database.hpp"
#include "library/MusicLibrary.hpp"

namespace {
std::filesystem::path toPath(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}
}  // namespace

// Тесты этапа 2: инкрементальный скан библиотеки, теги/жанр, кэш обложек.
class TestMusicLibrary : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void incrementalScanSkipsUnchangedFiles();
    void readsTagsGenreAndCachesCover();

private:
    static QString uniqueConnectionName();
    static bool writeSilentWav(const QString& filePath);
    static bool writeTags(const QString& filePath);
};

void TestMusicLibrary::initTestCase() {
    QCoreApplication::setOrganizationName(QStringLiteral("AudioPlayerTests"));
    QCoreApplication::setApplicationName(QStringLiteral("TestMusicLibrary"));
    // Не трогаем реальный AppDataLocation пользователя при тестах кэша обложек.
    QStandardPaths::setTestModeEnabled(true);
}

QString TestMusicLibrary::uniqueConnectionName() {
    static int counter = 0;
    return QStringLiteral("audioplayer-library-test-%1").arg(++counter);
}

bool TestMusicLibrary::writeSilentWav(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) return false;

    const quint16 channels = 1;
    const quint32 sampleRate = 8000;
    const quint16 bitsPerSample = 16;
    const quint32 dataSize = sampleRate * channels * bitsPerSample / 8;  // 1 секунда

    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);

    out.writeRawData("RIFF", 4);
    out << quint32(36 + dataSize);
    out.writeRawData("WAVE", 4);
    out.writeRawData("fmt ", 4);
    out << quint32(16) << quint16(1) << channels << sampleRate
        << quint32(sampleRate * channels * bitsPerSample / 8)
        << quint16(channels * bitsPerSample / 8) << bitsPerSample;
    out.writeRawData("data", 4);
    out << dataSize;

    const QByteArray silence(static_cast<int>(dataSize), '\0');
    return out.writeRawData(silence.constData(), silence.size()) == silence.size();
}

bool TestMusicLibrary::writeTags(const QString& filePath) {
#ifdef _WIN32
    TagLib::RIFF::WAV::File wav(filePath.toStdWString().c_str());
#else
    TagLib::RIFF::WAV::File wav(filePath.toUtf8().constData());
#endif
    if (!wav.isValid() || wav.tag() == nullptr) return false;

    wav.tag()->setTitle("Tagged Track");
    wav.tag()->setArtist("Test Artist");
    wav.tag()->setAlbum("Test Album");
    wav.tag()->setGenre("Jazz");
    wav.tag()->setTrack(3);

    auto* id3 = wav.ID3v2Tag();
    if (id3 == nullptr) return false;

    // Обложка: содержимое не обязано быть валидным PNG для TagLib, но
    // MusicLibrary определяет расширение по сигнатуре — сигнатуру даём.
    QByteArray png = QByteArray::fromHex("89504e470d0a1a0a0000000d49484452");
    png.append(QByteArrayLiteral("not-a-real-png-payload"));

    auto* picture = new TagLib::ID3v2::AttachedPictureFrame;
    picture->setMimeType("image/png");
    picture->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
    picture->setPicture(TagLib::ByteVector(png.constData(), png.size()));
    id3->addFrame(picture);

    return wav.save();
}

void TestMusicLibrary::incrementalScanSkipsUnchangedFiles() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString musicDir = tempDir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir + QStringLiteral("/nested")));

    const QString alpha = musicDir + QStringLiteral("/Alpha.mp3");
    const QString beta = musicDir + QStringLiteral("/nested/Beta.flac");
    QVERIFY(QFile(alpha).open(QIODevice::WriteOnly));
    QVERIFY(QFile(beta).open(QIODevice::WriteOnly));

    Database db(uniqueConnectionName());
    QVERIFY(db.open(tempDir.filePath(QStringLiteral("library.db"))));
    QVERIFY(db.migrate());

    MusicLibrary library(db);
    QSignalSpy changed(&library, &MusicLibrary::libraryChanged);

    library.scan(toPath(musicDir));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(library.tracks().size(), std::size_t(2));
    // Сортировка альбомная (альбом -> исполнитель -> номер -> название),
    // при пустых тегах решает название: Alpha раньше Beta.
    QCOMPARE(library.tracks().at(0).title, QStringLiteral("Alpha"));
    QCOMPARE(library.tracks().at(1).title, QStringLiteral("Beta"));

    {
        QSqlQuery count(db.handle());
        QVERIFY(count.exec(QStringLiteral("SELECT COUNT(*) FROM tracks")));
        QVERIFY(count.next());
        QCOMPARE(count.value(0).toInt(), 2);
    }

    // Подменяем title прямо в кэше. Если второй скан пропустит неизменившийся
    // файл (mtime + size совпали), то прочитает именно подменённое значение.
    {
        QSqlQuery tamper(db.handle());
        QVERIFY2(tamper.exec(QStringLiteral("UPDATE tracks SET title = 'Cached Title' WHERE title = 'Alpha'")),
                 qPrintable(tamper.lastError().text()));
        QCOMPARE(tamper.numRowsAffected(), 1);
    }

    library.scan(toPath(musicDir));
    QCOMPARE(changed.count(), 2);
    QCOMPARE(library.tracks().size(), std::size_t(2));
    // Порядок альбомный (по названию), поэтому ищем трек, а не позицию:
    // важно, что вернулся именно подменённый заголовок из кэша.
    const auto cached = std::find_if(
        library.tracks().begin(), library.tracks().end(), [](const Track& t) {
            return t.title == QStringLiteral("Cached Title");
        });
    QVERIFY(cached != library.tracks().end());
    QCOMPARE(QString::fromStdString(cached->path.filename().string()),
             QStringLiteral("Alpha.mp3"));

    // Меняем mtime -> скан обязан перечитать теги и вернуть fallback-имя.
    QFile alphaFile(alpha);
    QVERIFY(alphaFile.open(QIODevice::ReadWrite));
    QVERIFY(alphaFile.setFileTime(QDateTime::currentDateTime().addSecs(60),
                                  QFileDevice::FileModificationTime));
    alphaFile.close();

    library.scan(toPath(musicDir));
    QCOMPARE(changed.count(), 3);
    QCOMPARE(library.tracks().size(), std::size_t(2));
    QCOMPARE(library.tracks().at(0).title, QStringLiteral("Alpha"));

    // Удалённый файл вычищается из кэша (prune).
    QVERIFY(QFile::remove(beta));
    library.scan(toPath(musicDir));
    QCOMPARE(changed.count(), 4);
    QCOMPARE(library.tracks().size(), std::size_t(1));
    QCOMPARE(library.tracks().at(0).title, QStringLiteral("Alpha"));

    {
        QSqlQuery count(db.handle());
        QVERIFY(count.exec(QStringLiteral("SELECT COUNT(*) FROM tracks")));
        QVERIFY(count.next());
        QCOMPARE(count.value(0).toInt(), 1);
    }
}

void TestMusicLibrary::readsTagsGenreAndCachesCover() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString musicDir = tempDir.filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(musicDir));
    const QString wav = musicDir + QStringLiteral("/tagged.wav");
    QVERIFY(writeSilentWav(wav));
    QVERIFY(writeTags(wav));
    {
        QFile raw(wav);
        QVERIFY(raw.open(QIODevice::ReadOnly));
        const QByteArray bytes = raw.readAll();
        qWarning() << "DIAG raw wav:" << bytes.size()
                   << "ID3 " << bytes.contains("ID3 ")
                   << "APIC" << bytes.contains("APIC");
    }

    // Чистим прежние кэшированные обложки в test-mode AppDataLocation.
    QDir(Database::coversDir()).removeRecursively();

    Database db(uniqueConnectionName());
    QVERIFY(db.open(tempDir.filePath(QStringLiteral("library.db"))));
    QVERIFY(db.migrate());

    MusicLibrary library(db);
    library.scan(toPath(musicDir));
    QCOMPARE(library.tracks().size(), std::size_t(1));

    const Track& track = library.tracks().front();
    QCOMPARE(track.title, QStringLiteral("Tagged Track"));
    QCOMPARE(track.artist, QStringLiteral("Test Artist"));
    QCOMPARE(track.album, QStringLiteral("Test Album"));
    QCOMPARE(track.genre, QStringLiteral("Jazz"));
    QCOMPARE(track.trackNumber, 3);
    QVERIFY(track.durationMs > 900 && track.durationMs < 1100);
    QVERIFY(!track.coverData.isEmpty());

    {
        QSqlQuery query(db.handle());
        QVERIFY(query.exec(QStringLiteral(
            "SELECT t.cover_path, g.name, t.track_number "
            "FROM tracks t JOIN genres g ON g.id = t.genre_id")));
        QVERIFY(query.next());

        const QString coverPath = query.value(0).toString();
        QVERIFY(!coverPath.isEmpty());
        QVERIFY(QFileInfo(coverPath).isAbsolute());
        QVERIFY(QFileInfo::exists(coverPath));
        QVERIFY(QDir::cleanPath(coverPath).startsWith(
            QDir::cleanPath(QDir(Database::coversDir()).absolutePath()),
            Qt::CaseInsensitive));
        QCOMPARE(query.value(1).toString(), QStringLiteral("Jazz"));
        QCOMPARE(query.value(2).toInt(), 3);

        // Вторая строка в genres при повторном скане не появляется.
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM genres WHERE name = 'Jazz'")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
    }
}

int main(int argc, char** argv) {
    // QtTest writes to stdout via stdio; on Windows a piped stdout is fully
    // buffered, so an early crash would lose all test diagnostics.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    // On Windows QtTest sends its plain-text log to OutputDebugString unless
    // stderr logging is forced, so ctest would capture no test results at all.
    qputenv("QT_FORCE_STDERR_LOGGING", "1");
    QCoreApplication app(argc, argv);
    TestMusicLibrary test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_music_library.moc"

#include "gui/MprisController.hpp"

#include "audio/AudioEngine.hpp"
#include "library/Playlist.hpp"
#include "library/Track.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace {

constexpr auto kMprisPath = "/org/mpris/MediaPlayer2";
constexpr auto kMprisPlayerInterface = "org.mpris.MediaPlayer2.Player";
constexpr auto kMprisBaseService = "org.mpris.MediaPlayer2.LocalAudioPlayer";

}  // namespace

// --- MprisRootAdaptor ---

MprisRootAdaptor::MprisRootAdaptor(MprisController* controller)
    : QDBusAbstractAdaptor(controller), controller_(controller) {}

bool MprisRootAdaptor::canQuit() const {
    return true;
}

bool MprisRootAdaptor::canRaise() const {
    return true;
}

bool MprisRootAdaptor::canSetFullscreen() const {
    return false;
}

bool MprisRootAdaptor::fullscreen() const {
    return false;
}

void MprisRootAdaptor::setFullscreen(bool) {}

bool MprisRootAdaptor::hasTrackList() const {
    return false;
}

QString MprisRootAdaptor::identity() const {
    return QStringLiteral("LOCAL AUDIO PLAYER");
}

QString MprisRootAdaptor::desktopEntry() const {
    return QStringLiteral("local-audio-player");
}

QStringList MprisRootAdaptor::supportedUriSchemes() const {
    return {QStringLiteral("file")};
}

QStringList MprisRootAdaptor::supportedMimeTypes() const {
    return {
        QStringLiteral("audio/mpeg"),
        QStringLiteral("audio/flac"),
        QStringLiteral("audio/ogg"),
        QStringLiteral("audio/wav"),
        QStringLiteral("audio/x-wav"),
        QStringLiteral("audio/mp4"),
    };
}

void MprisRootAdaptor::Raise() {
    if (controller_ != nullptr) controller_->raise();
}

void MprisRootAdaptor::Quit() {
    if (controller_ != nullptr) controller_->quit();
}

// --- MprisPlayerAdaptor ---

MprisPlayerAdaptor::MprisPlayerAdaptor(MprisController* controller)
    : QDBusAbstractAdaptor(controller), controller_(controller) {}

QString MprisPlayerAdaptor::playbackStatus() const {
    return controller_ != nullptr ? controller_->playbackStatus()
                                  : QStringLiteral("Stopped");
}

QString MprisPlayerAdaptor::loopStatus() const {
    return controller_ != nullptr ? controller_->loopStatus()
                                  : QStringLiteral("None");
}

void MprisPlayerAdaptor::setLoopStatus(const QString& status) {
    if (controller_ != nullptr) controller_->setLoopStatus(status);
}

double MprisPlayerAdaptor::rate() const {
    return 1.0;
}

void MprisPlayerAdaptor::setRate(double) {}

bool MprisPlayerAdaptor::shuffle() const {
    return controller_ != nullptr && controller_->shuffle();
}

void MprisPlayerAdaptor::setShuffle(bool on) {
    if (controller_ != nullptr) controller_->setShuffle(on);
}

QVariantMap MprisPlayerAdaptor::metadata() const {
    return controller_ != nullptr ? controller_->metadata() : QVariantMap{};
}

double MprisPlayerAdaptor::volume() const {
    return controller_ != nullptr ? controller_->volume() : 1.0;
}

void MprisPlayerAdaptor::setVolume(double v) {
    if (controller_ != nullptr) controller_->setVolume(v);
}

qlonglong MprisPlayerAdaptor::position() const {
    return controller_ != nullptr ? controller_->positionUs() : 0;
}

double MprisPlayerAdaptor::minimumRate() const {
    return 1.0;
}

double MprisPlayerAdaptor::maximumRate() const {
    return 1.0;
}

bool MprisPlayerAdaptor::canGoNext() const {
    return controller_ != nullptr && controller_->canGoNext();
}

bool MprisPlayerAdaptor::canGoPrevious() const {
    return controller_ != nullptr && controller_->canGoPrevious();
}

bool MprisPlayerAdaptor::canPlay() const {
    return controller_ != nullptr && controller_->canPlay();
}

bool MprisPlayerAdaptor::canPause() const {
    return controller_ != nullptr && controller_->canPause();
}

bool MprisPlayerAdaptor::canSeek() const {
    return controller_ != nullptr && controller_->canSeek();
}

bool MprisPlayerAdaptor::canControl() const {
    return true;
}

void MprisPlayerAdaptor::Next() {
    if (controller_ != nullptr) controller_->next();
}

void MprisPlayerAdaptor::Previous() {
    if (controller_ != nullptr) controller_->previous();
}

void MprisPlayerAdaptor::Pause() {
    if (controller_ != nullptr) controller_->pause();
}

void MprisPlayerAdaptor::PlayPause() {
    if (controller_ != nullptr) controller_->playPause();
}

void MprisPlayerAdaptor::Stop() {
    if (controller_ != nullptr) controller_->stop();
}

void MprisPlayerAdaptor::Play() {
    if (controller_ != nullptr) controller_->play();
}

void MprisPlayerAdaptor::Seek(qlonglong offsetUs) {
    if (controller_ != nullptr) controller_->seek(offsetUs);
}

void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath& trackId,
                                     qlonglong positionUs) {
    if (controller_ != nullptr) controller_->setPosition(trackId, positionUs);
}

void MprisPlayerAdaptor::OpenUri(const QString&) {}

// --- MprisController ---

MprisController::MprisController(AudioEngine& engine, Playlist& playlist,
                                 QObject* parent)
    : QObject(parent), engine_(engine), playlist_(playlist) {
    if (playlist_.current() != nullptr) trackSerial_ = 1;

    rootAdaptor_ = new MprisRootAdaptor(this);
    playerAdaptor_ = new MprisPlayerAdaptor(this);

    connect(&engine_, &AudioEngine::playbackStateChanged, this,
            [this](AudioEngine::PlaybackState) {
                emitPropertiesChanged(
                    {{QStringLiteral("PlaybackStatus"), playbackStatus()}});
            });

    connect(&engine_, &AudioEngine::durationChanged, this, [this](qint64) {
        if (playlist_.current() != nullptr) {
            emitPropertiesChanged({{QStringLiteral("Metadata"), metadata()}});
        }
    });

    connect(&engine_, &AudioEngine::volumeChanged, this, [this](float) {
        emitPropertiesChanged({{QStringLiteral("Volume"), volume()}});
    });

    connect(&engine_, &AudioEngine::seeked, this, [this](qint64 positionMs) {
        if (playerAdaptor_ != nullptr) {
            emit playerAdaptor_->Seeked(positionMs * 1000LL);
        }
    });

    connect(&playlist_, &Playlist::currentChanged, this, [this](int) {
        if (playlist_.current() != nullptr) {
            ++trackSerial_;
        } else {
            clearCoverFile();
        }
        notifyTrackMetadataChanged();
    });

    connect(&playlist_, &Playlist::changed, this, [this] {
        if (playlist_.current() != nullptr && trackSerial_ == 0) {
            trackSerial_ = 1;
        }
        notifyCapabilitiesChanged();
    });

    connect(&playlist_, &Playlist::repeatChanged, this,
            [this](Playlist::Repeat) {
                emitPropertiesChanged(
                    {{QStringLiteral("LoopStatus"), loopStatus()}});
            });
}

MprisController::~MprisController() {
    clearCoverFile();
    if (registered_) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.isConnected()) {
            bus.unregisterObject(QString::fromLatin1(kMprisPath));
            if (!serviceName_.isEmpty()) {
                bus.unregisterService(serviceName_);
            }
        }
    }
}

bool MprisController::registerOnSessionBus() {
    if (registered_) return true;

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;

    if (!bus.registerObject(QString::fromLatin1(kMprisPath), this,
                            QDBusConnection::ExportAdaptors)) {
        return false;
    }

    QString candidate = QString::fromLatin1(kMprisBaseService);
    if (!bus.registerService(candidate)) {
        candidate = QStringLiteral("%1.instance%2")
                        .arg(QString::fromLatin1(kMprisBaseService))
                        .arg(QCoreApplication::applicationPid());
        if (!bus.registerService(candidate)) {
            bus.unregisterObject(QString::fromLatin1(kMprisPath));
            return false;
        }
    }

    serviceName_ = candidate;
    registered_ = true;
    return true;
}

bool MprisController::isRegistered() const {
    return registered_;
}

QString MprisController::serviceName() const {
    return serviceName_;
}

MprisRootAdaptor* MprisController::rootAdaptor() const {
    return rootAdaptor_;
}

MprisPlayerAdaptor* MprisController::playerAdaptor() const {
    return playerAdaptor_;
}

QString MprisController::playbackStatus() const {
    switch (engine_.playbackState()) {
    case AudioEngine::PlaybackState::Playing:
        return QStringLiteral("Playing");
    case AudioEngine::PlaybackState::Paused:
        return QStringLiteral("Paused");
    case AudioEngine::PlaybackState::Stopped:
    default:
        return QStringLiteral("Stopped");
    }
}

QString MprisController::loopStatus() const {
    switch (playlist_.repeat()) {
    case Playlist::Repeat::Track:
        return QStringLiteral("Track");
    case Playlist::Repeat::Playlist:
        return QStringLiteral("Playlist");
    case Playlist::Repeat::Off:
    default:
        return QStringLiteral("None");
    }
}

void MprisController::setLoopStatus(const QString& status) {
    if (status == QStringLiteral("Track")) {
        playlist_.setRepeat(Playlist::Repeat::Track);
    } else if (status == QStringLiteral("Playlist")) {
        playlist_.setRepeat(Playlist::Repeat::Playlist);
    } else if (status == QStringLiteral("None")) {
        playlist_.setRepeat(Playlist::Repeat::Off);
    }
}

bool MprisController::shuffle() const {
    return playlist_.shuffle();
}

void MprisController::setShuffle(bool on) {
    playlist_.setShuffle(on);
}

QDBusObjectPath MprisController::currentTrackId() const {
    if (playlist_.current() == nullptr || trackSerial_ == 0) {
        return QDBusObjectPath(
            QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack"));
    }
    return QDBusObjectPath(
        QStringLiteral("/org/mpris/MediaPlayer2/Track/%1").arg(trackSerial_));
}

void MprisController::updateCoverFile(const QByteArray& coverData) {
    if (coverData.isEmpty()) {
        clearCoverFile();
        return;
    }

    const QByteArray hash =
        QCryptographicHash::hash(coverData, QCryptographicHash::Sha1)
            .toHex()
            .left(16);
    QString cacheDir =
        QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cacheDir.isEmpty()) cacheDir = QDir::tempPath();
    QDir().mkpath(cacheDir);

    const QString targetPath = QDir(cacheDir).filePath(
        QStringLiteral("mpris-cover-%1.img").arg(QString::fromLatin1(hash)));
    if (coverFilePath_ == targetPath && QFileInfo::exists(targetPath)) return;

    clearCoverFile();
    QFile file(targetPath);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (file.write(coverData) == coverData.size()) {
            coverFilePath_ = targetPath;
        } else {
            file.remove();
        }
    }
}

void MprisController::clearCoverFile() {
    if (!coverFilePath_.isEmpty()) {
        QFile::remove(coverFilePath_);
        coverFilePath_.clear();
    }
}

QVariantMap MprisController::metadata() const {
    QVariantMap map;
    const Track* track = playlist_.current();
    map.insert(QStringLiteral("mpris:trackid"),
               QVariant::fromValue(currentTrackId()));
    if (track == nullptr) return map;

    const qint64 durationMs =
        engine_.durationMs() > 0 ? engine_.durationMs() : track->durationMs;
    if (durationMs > 0) {
        map.insert(QStringLiteral("mpris:length"),
                   static_cast<qlonglong>(durationMs * 1000LL));
    }

    QString title = track->title.trimmed();
    if (title.isEmpty() && !track->path.empty()) {
        title = QFileInfo(track->path).completeBaseName();
    }
    if (!title.isEmpty()) {
        map.insert(QStringLiteral("xesam:title"), title);
    }

    if (!track->artist.trimmed().isEmpty()) {
        map.insert(QStringLiteral("xesam:artist"),
                   QStringList{track->artist.trimmed()});
    }
    if (!track->album.trimmed().isEmpty()) {
        map.insert(QStringLiteral("xesam:album"), track->album.trimmed());
    }
    if (!track->path.empty()) {
        map.insert(QStringLiteral("xesam:url"),
                   QUrl::fromLocalFile(QFileInfo(track->path).absoluteFilePath())
                       .toString());
    }
    if (track->trackNumber > 0) {
        map.insert(QStringLiteral("xesam:trackNumber"), track->trackNumber);
    }

    const_cast<MprisController*>(this)->updateCoverFile(track->coverData);
    if (!coverFilePath_.isEmpty()) {
        map.insert(QStringLiteral("mpris:artUrl"),
                   QUrl::fromLocalFile(coverFilePath_).toString());
    }

    return map;
}

double MprisController::volume() const {
    return static_cast<double>(engine_.volume()) / 100.0;
}

void MprisController::setVolume(double v) {
    engine_.setVolume(static_cast<float>(std::clamp(v, 0.0, 1.0) * 100.0));
}

qlonglong MprisController::positionUs() const {
    return static_cast<qlonglong>(engine_.positionMs()) * 1000LL;
}

bool MprisController::canGoNext() const {
    return playlist_.size() > 0;
}

bool MprisController::canGoPrevious() const {
    return playlist_.size() > 0;
}

bool MprisController::canPlay() const {
    return playlist_.size() > 0;
}

bool MprisController::canPause() const {
    return playlist_.size() > 0;
}

bool MprisController::canSeek() const {
    return playlist_.current() != nullptr;
}

void MprisController::raise() {
    emit raiseRequested();
}

void MprisController::quit() {
    emit quitRequested();
}

void MprisController::next() {
    emit nextRequested();
}

void MprisController::previous() {
    emit previousRequested();
}

void MprisController::pause() {
    engine_.pause();
}

void MprisController::playPause() {
    if (engine_.isPlaying()) {
        pause();
    } else {
        play();
    }
}

void MprisController::stop() {
    engine_.stop();
}

void MprisController::play() {
    if (playlist_.currentIndex() < 0 && playlist_.size() > 0) {
        playlist_.setCurrentIndex(0);
    }
    engine_.play();
}

void MprisController::seek(qlonglong offsetUs) {
    const qint64 targetMs = engine_.positionMs() + (offsetUs / 1000LL);
    engine_.seek(targetMs);
}

void MprisController::setPosition(const QDBusObjectPath& trackId,
                                  qlonglong positionUs) {
    if (trackId != currentTrackId() || positionUs < 0) return;
    engine_.seek(positionUs / 1000LL);
}

void MprisController::emitPropertiesChanged(const QVariantMap& changed) {
    if (changed.isEmpty()) return;
    emit propertiesChanged(changed);

    if (!registered_) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;

    QDBusMessage msg = QDBusMessage::createSignal(
        QString::fromLatin1(kMprisPath),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"));
    msg << QString::fromLatin1(kMprisPlayerInterface) << changed
        << QStringList();
    bus.send(msg);
}

void MprisController::notifyTrackMetadataChanged() {
    QVariantMap changed;
    changed.insert(QStringLiteral("Metadata"), metadata());
    changed.insert(QStringLiteral("CanSeek"), canSeek());
    changed.insert(QStringLiteral("CanGoNext"), canGoNext());
    changed.insert(QStringLiteral("CanGoPrevious"), canGoPrevious());
    changed.insert(QStringLiteral("CanPlay"), canPlay());
    changed.insert(QStringLiteral("CanPause"), canPause());
    emitPropertiesChanged(changed);
}

void MprisController::notifyCapabilitiesChanged() {
    QVariantMap changed;
    changed.insert(QStringLiteral("Shuffle"), shuffle());
    changed.insert(QStringLiteral("CanGoNext"), canGoNext());
    changed.insert(QStringLiteral("CanGoPrevious"), canGoPrevious());
    changed.insert(QStringLiteral("CanPlay"), canPlay());
    changed.insert(QStringLiteral("CanPause"), canPause());
    changed.insert(QStringLiteral("CanSeek"), canSeek());
    emitPropertiesChanged(changed);
}

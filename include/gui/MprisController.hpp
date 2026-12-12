#pragma once

// ============================================================================
// MprisController — интеграция со звуковой подсистемой Linux (MPRIS2 / D-Bus).
//
// Публикует интерфейсы org.mpris.MediaPlayer2 и org.mpris.MediaPlayer2.Player
// на шине сеанса (/org/mpris/MediaPlayer2), чтобы DE, экран блокировки,
// виджеты плееров и кнопки Bluetooth-наушников видели текущий трек, обложку,
// статус и могли управлять воспроизведением, перемоткой и громкостью.
// ============================================================================

#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

class AudioEngine;
class MprisController;
class Playlist;

class MprisRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")

    Q_PROPERTY(bool CanQuit READ canQuit CONSTANT)
    Q_PROPERTY(bool CanRaise READ canRaise CONSTANT)
    Q_PROPERTY(bool CanSetFullscreen READ canSetFullscreen CONSTANT)
    Q_PROPERTY(bool Fullscreen READ fullscreen WRITE setFullscreen)
    Q_PROPERTY(bool HasTrackList READ hasTrackList CONSTANT)
    Q_PROPERTY(QString Identity READ identity CONSTANT)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry CONSTANT)
    Q_PROPERTY(QStringList SupportedUriSchemes READ supportedUriSchemes CONSTANT)
    Q_PROPERTY(QStringList SupportedMimeTypes READ supportedMimeTypes CONSTANT)

public:
    explicit MprisRootAdaptor(MprisController* controller);

    bool canQuit() const;
    bool canRaise() const;
    bool canSetFullscreen() const;
    bool fullscreen() const;
    void setFullscreen(bool);
    bool hasTrackList() const;
    QString identity() const;
    QString desktopEntry() const;
    QStringList supportedUriSchemes() const;
    QStringList supportedMimeTypes() const;

public slots:
    void Raise();
    void Quit();

private:
    MprisController* controller_ = nullptr;
};

class MprisPlayerAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")

    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(QString LoopStatus READ loopStatus WRITE setLoopStatus)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double MinimumRate READ minimumRate CONSTANT)
    Q_PROPERTY(double MaximumRate READ maximumRate CONSTANT)
    Q_PROPERTY(bool CanGoNext READ canGoNext)
    Q_PROPERTY(bool CanGoPrevious READ canGoPrevious)
    Q_PROPERTY(bool CanPlay READ canPlay)
    Q_PROPERTY(bool CanPause READ canPause)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ canControl CONSTANT)

public:
    explicit MprisPlayerAdaptor(MprisController* controller);

    QString playbackStatus() const;
    QString loopStatus() const;
    void setLoopStatus(const QString& status);
    double rate() const;
    void setRate(double);
    bool shuffle() const;
    void setShuffle(bool on);
    QVariantMap metadata() const;
    double volume() const;
    void setVolume(double v);
    qlonglong position() const;
    double minimumRate() const;
    double maximumRate() const;
    bool canGoNext() const;
    bool canGoPrevious() const;
    bool canPlay() const;
    bool canPause() const;
    bool canSeek() const;
    bool canControl() const;

public slots:
    void Next();
    void Previous();
    void Pause();
    void PlayPause();
    void Stop();
    void Play();
    void Seek(qlonglong offsetUs);
    void SetPosition(const QDBusObjectPath& trackId, qlonglong positionUs);
    void OpenUri(const QString& uri);

signals:
    void Seeked(qlonglong Position);

private:
    MprisController* controller_ = nullptr;
};

class MprisController : public QObject {
    Q_OBJECT
public:
    MprisController(AudioEngine& engine, Playlist& playlist,
                    QObject* parent = nullptr);
    ~MprisController() override;

    bool registerOnSessionBus();
    bool isRegistered() const;
    QString serviceName() const;

    MprisRootAdaptor* rootAdaptor() const;
    MprisPlayerAdaptor* playerAdaptor() const;

    QString playbackStatus() const;
    QString loopStatus() const;
    void setLoopStatus(const QString& status);
    bool shuffle() const;
    void setShuffle(bool on);
    QVariantMap metadata() const;
    double volume() const;
    void setVolume(double v);
    qlonglong positionUs() const;
    bool canGoNext() const;
    bool canGoPrevious() const;
    bool canPlay() const;
    bool canPause() const;
    bool canSeek() const;

    void raise();
    void quit();
    void next();
    void previous();
    void pause();
    void playPause();
    void stop();
    void play();
    void seek(qlonglong offsetUs);
    void setPosition(const QDBusObjectPath& trackId, qlonglong positionUs);

signals:
    void nextRequested();
    void previousRequested();
    void raiseRequested();
    void quitRequested();
    void propertiesChanged(const QVariantMap& changed);

private:
    QDBusObjectPath currentTrackId() const;
    void updateCoverFile(const QByteArray& coverData);
    void clearCoverFile();
    void emitPropertiesChanged(const QVariantMap& changed);
    void notifyTrackMetadataChanged();
    void notifyCapabilitiesChanged();

    AudioEngine& engine_;
    Playlist& playlist_;
    MprisRootAdaptor* rootAdaptor_ = nullptr;
    MprisPlayerAdaptor* playerAdaptor_ = nullptr;
    quint64 trackSerial_ = 0;
    mutable QString coverFilePath_;
    bool registered_ = false;
    QString serviceName_;
};

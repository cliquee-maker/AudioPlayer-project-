#pragma once

#include "audio/Equalizer.hpp"

#include <QObject>

class QMediaPlayer;

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QByteArray>
#include <QTimer>
class QAudioBuffer;
class QAudioBufferOutput;
class QAudioSink;
class QIODevice;
#endif

// QMediaPlayer отвечает за декодирование и транспорт. Подключаем отдельный
// вывод PCM только на время работы эквалайзера.
class EqualizerOutput : public QObject {
    Q_OBJECT
public:
    explicit EqualizerOutput(QMediaPlayer* player);
    void apply(bool enabled, const Equalizer::Curve& curve);
    void flush();

signals:
    void unavailable();

private:
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    void receive(QAudioBuffer buffer);
    void drain();
    void fail();
    void bindOutput();

    QMediaPlayer* player_;
    QAudioBufferOutput* tap_ = nullptr;
    QAudioSink* sink_ = nullptr;
    QIODevice* stream_ = nullptr;
    Equalizer filter_;
    QByteArray pending_;
    QTimer retry_, watchdog_;
    QMetaObject::Connection volumeConnection_;
    QMetaObject::Connection bufferConnection_;
    quint64 generation_ = 0;
    bool enabled_ = false;
#endif
};

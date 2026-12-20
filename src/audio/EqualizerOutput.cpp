#include "audio/EqualizerOutput.hpp"

#include <QMediaPlayer>

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QAudioBuffer>
#include <QAudioBufferOutput>
#include <QAudioDevice>
#include <QAudioOutput>
#include <QAudioSink>
#include <algorithm>

namespace {
QAudioFormat stereoFormat() {
    QAudioFormat format;
    format.setSampleRate(48000);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Float);
    return format;
}
} // namespace

EqualizerOutput::EqualizerOutput(QMediaPlayer* player)
    : QObject(player), player_(player), tap_(new QAudioBufferOutput(stereoFormat(), this)) {
    retry_.setInterval(5);
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, &EqualizerOutput::drain);
    watchdog_.setInterval(2000);
    watchdog_.setSingleShot(true);
    connect(&watchdog_, &QTimer::timeout, this, &EqualizerOutput::fail);
    connect(player_, &QMediaPlayer::audioOutputChanged, this, &EqualizerOutput::bindOutput);
    bindOutput();
    connect(player_, &QMediaPlayer::sourceChanged, this, &EqualizerOutput::flush);
    connect(player_, &QMediaPlayer::playbackStateChanged, this,
            [this](QMediaPlayer::PlaybackState state) {
        watchdog_.stop();
        if (state == QMediaPlayer::StoppedState) {
            flush();
        } else if (state == QMediaPlayer::PausedState) {
            retry_.stop();
            if (sink_) sink_->suspend();
        } else if (enabled_) {
            if (sink_) sink_->resume();
            drain();
            watchdog_.start();
        }
    });
}

void EqualizerOutput::bindOutput() {
    flush();
    disconnect(volumeConnection_);
    if (auto* output = player_->audioOutput()) {
        volumeConnection_ = connect(output, &QAudioOutput::volumeChanged, this, [this](float v) {
            if (sink_) sink_->setVolume(v);
        });
    }
}

void EqualizerOutput::apply(bool enabled, const Equalizer::Curve& curve) {
    filter_.configure(curve, tap_->format().sampleRate());
    if (enabled == enabled_) return;
    enabled_ = enabled;
    if (enabled) {
        flush();
        player_->setAudioBufferOutput(tap_);
    } else {
        player_->setAudioBufferOutput(nullptr);
        flush();
    }
}

void EqualizerOutput::flush() {
    watchdog_.stop();
    retry_.stop();
    pending_.clear();
    filter_.reset();
    if (sink_) {
        sink_->reset();
        delete sink_;
        sink_ = nullptr;
        stream_ = nullptr;
    }
    // При старте и перемотке не пропускаем первые кадры мимо фильтра.
    if (auto* output = player_->audioOutput()) output->setMuted(enabled_);

    // Сигналы, уже попавшие в очередь до перемотки, относятся к старой позиции.
    disconnect(bufferConnection_);
    ++generation_;
    if (enabled_) {
        bufferConnection_ = connect(tap_, &QAudioBufferOutput::audioBufferReceived, this,
            [this, id = generation_](const QAudioBuffer& b) {
                if (id == generation_) receive(b);
            }, Qt::QueuedConnection);
        if (player_->isPlaying()) watchdog_.start();
    }
}

void EqualizerOutput::receive(QAudioBuffer buffer) {
    if (!buffer.isValid() || !player_->isPlaying()) return;
    auto* output = player_->audioOutput();
    if (!output) return;
    watchdog_.start();
    if (!sink_) {
        const auto format = tap_->format();
        if (buffer.format().sampleFormat() != QAudioFormat::Float ||
            buffer.format().channelCount() != 2 || buffer.format().sampleRate() != format.sampleRate() ||
            !output->device().isFormatSupported(format))
            return fail();
        sink_ = new QAudioSink(output->device(), format, this);
        sink_->setBufferSize(format.bytesForDuration(150000));
        sink_->setVolume(output->volume());
        stream_ = sink_->start();
        if (!stream_) return fail();
    }
    filter_.process(buffer.data<float>(), buffer.frameCount());
    pending_.append(buffer.constData<char>(), buffer.byteCount());
    drain();
}

void EqualizerOutput::drain() {
    if (!sink_ || !player_->isPlaying()) return;
    if (sink_->state() == QAudio::StoppedState) return fail();
    const auto count = std::min(pending_.size(), sink_->bytesFree());
    if (count > 0) {
        const qint64 written = stream_->write(pending_.constData(), count);
        if (written < 0) return fail();
        pending_.remove(0, written);
    }
    // Не накапливаем задержку при зависании устройства.
    if (pending_.size() > tap_->format().bytesForDuration(500000)) return fail();
    if (!pending_.isEmpty()) retry_.start();
}

void EqualizerOutput::fail() {
    apply(false, {});
    emit unavailable();
}

#else
EqualizerOutput::EqualizerOutput(QMediaPlayer* player) : QObject(player) {}
void EqualizerOutput::apply(bool enabled, const Equalizer::Curve&) {
    if (enabled) emit unavailable();
}
void EqualizerOutput::flush() {}
#endif

#include "audio/AudioEngine.hpp"
#include "audio/EqualizerOutput.hpp"
#include "gui/AppTranslator.hpp"
#include "gui/EqualizerDialog.hpp"
#include "gui/ThemeManager.hpp"

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QAudioBuffer>
#include <QAudioBufferOutput>
#endif
#include <QAudioOutput>
#include <QAudioSink>
#include <QCheckBox>
#include <QComboBox>
#include <QInputDialog>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

class EqualizerTest : public QObject {
    Q_OBJECT
    QTemporaryDir dir_;

    static double gain(Equalizer::Curve curve, int hz) {
        Equalizer eq;
        eq.configure(curve, 48000);
        std::vector<float> pcm(24000, 0);
        for (int i = 0; i < 12000; ++i)
            pcm[2 * i] = 0.1f * std::sin(i * hz * (6.283185307 / 48000));
        eq.process(pcm.data(), 6000);
        eq.process(pcm.data() + 12000, 6000);
        double energy = 0;
        for (int i = 6000; i < 12000; ++i) {
            if (pcm[2 * i + 1] != 0) return -100;
            energy += pcm[2 * i] * pcm[2 * i];
        }
        return 10 * std::log10(energy / 30.0);
    }

private slots:
    void initTestCase() {
        QVERIFY(dir_.isValid());
        QCoreApplication::setOrganizationName("AudioPlayerTests");
        QCoreApplication::setApplicationName("Equalizer");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir_.path());
    }

    void frequencyResponse() {
        QVERIFY(std::abs(gain({}, 1000)) < 0.01);
        Equalizer::Curve curve{};
        curve[0] = -12;
        QVERIFY(std::abs(gain(curve, 1000) + 6) < 0.01);
        for (std::size_t i = 0; i < Equalizer::frequencies.size(); ++i) {
            curve = {};
            curve[i + 1] = 12;
            const int hz = Equalizer::frequencies[i];
            QVERIFY(std::abs(gain(curve, hz) - 6) < 0.1);
            QVERIFY(std::abs(gain(curve, hz < 1000 ? 12000 : 60)) < 0.2);
            curve[i + 1] = -12;
            QVERIFY(std::abs(gain(curve, hz) + 6) < 0.1);
        }
    }

    void safetyAndReset() {
        Equalizer eq;
        Equalizer::Curve curve{};
        curve.fill(24);
        eq.configure(curve, 48000);
        std::vector<float> pcm(2048, 0.9f);
        eq.process(pcm.data(), 1024);
        for (float x : pcm) QVERIFY(std::abs(x) <= 1);
        eq.configure({}, 48000);
        eq.reset();
        float pair[] = {0.5f, -0.75f};
        eq.process(pair, 1);
        QCOMPARE(pair[0], 0.5f);
        QCOMPARE(pair[1], -0.75f);
    }

    void presetsAndSettings() {
        AudioEngine engine;
        ThemeManager::apply("dark");
        {
            EqualizerDialog dialog(engine.equalizer());
            dialog.show();
            auto* combo = dialog.findChild<QComboBox*>();
            auto* bass = dialog.findChild<QSlider*>("eqBand1");
            auto* enabled = dialog.findChild<QCheckBox*>();
            QVERIFY(combo && bass && enabled);
            QCOMPARE(dialog.findChildren<QSlider*>().size(), 11);
            const int rock = combo->findText("Рок");
            QVERIFY(rock > 0);
            combo->setCurrentIndex(rock);
            combo->activated(rock);
            QVERIFY(bass->value() > 0);
            enabled->click();
            QTest::mouseDClick(bass, Qt::LeftButton);
            QCOMPARE(bass->value(), 0);
            bass->setValue(7);
            QCOMPARE(combo->currentText(), QString("Пользовательская"));
            const int manualIndex = combo->currentIndex();
            combo->setCurrentIndex(rock);
            combo->activated(rock);
            combo->setCurrentIndex(manualIndex);
            combo->activated(manualIndex);
            QCOMPARE(bass->value(), 7);
            QTimer::singleShot(0, [] {
                auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                if (input) {
                    input->setTextValue("Test 1");
                    input->accept();
                }
            });
            for (auto* b : dialog.findChildren<QPushButton*>())
                if (b->text() == "Сохранить…") b->click();
            QCOMPARE(combo->currentText(), QString("Test 1"));
        }
        EqualizerDialog restored(engine.equalizer());
        restored.show();
        auto* combo = restored.findChild<QComboBox*>();
        QCOMPARE(combo->currentText(), QString("Test 1"));
        QCOMPARE(restored.findChild<QSlider*>("eqBand1")->value(), 7);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        QVERIFY(restored.findChild<QCheckBox*>()->isChecked());
#endif
        AppTranslator::apply("en");
        QCOMPARE(restored.windowTitle(), QString("Equalizer"));
        QCOMPARE(combo->currentText(), QString("Test 1"));
        QTimer::singleShot(0, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (box) box->button(QMessageBox::Yes)->click();
        });
        for (auto* b : restored.findChildren<QPushButton*>()) {
            if (b->text() == "Remove") b->click();
            if (b->text() == "Reset") b->click();
        }
        QCOMPARE(combo->findText("Test 1"), -1);
        for (auto* slider : restored.findChildren<QSlider*>()) QCOMPARE(slider->value(), 0);
        AppTranslator::apply("ru");
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    void playback() {
        if (QMediaDevices::defaultAudioOutput().isNull()) QSKIP("No audio device");
        QFile file(dir_.filePath("tone.wav"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QDataStream out(&file);
        out.setByteOrder(QDataStream::LittleEndian);
        constexpr int rate = 44100, frames = 6 * rate;
        file.write("RIFF");
        out << quint32(frames * 2 + 36);
        file.write("WAVEfmt ");
        out << quint32(16) << quint16(1) << quint16(1) << quint32(rate)
            << quint32(rate * 2) << quint16(2) << quint16(16);
        file.write("data");
        out << quint32(frames * 2);
        for (int i = 0; i < frames; ++i) out << qint16(500 * std::sin(0.1 * i));
        file.close();

        AudioEngine engine;
        engine.setVolume(0);
        auto& eq = engine.equalizer();
        QSignalSpy unavailable(&eq, &EqualizerOutput::unavailable);
        auto* original = engine.findChild<QMediaPlayer*>()->audioOutput();
        QVERIFY(engine.open(file.filesystemFileName()));
        engine.play();
        QTRY_VERIFY_WITH_TIMEOUT(engine.positionMs() > 100, 3000);
        Equalizer::Curve curve{};
        curve[1] = 12;
        eq.apply(true, curve);
        QVERIFY(original->isMuted());
        bool decoded = false;
        auto* tap = engine.findChild<QMediaPlayer*>()->audioBufferOutput();
        QVERIFY(tap);
        QObject observer;
        connect(tap, &QAudioBufferOutput::audioBufferReceived, &observer,
                [&decoded](const QAudioBuffer& b) {
            if (!b.isValid() || b.format().sampleFormat() != QAudioFormat::Float) return;
            for (int i = 0; i < b.sampleCount(); ++i)
                if (std::abs(b.constData<float>()[i]) > 0.001f) decoded = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(eq.findChild<QAudioSink*>() || unavailable.count(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(decoded, 1500);
        QCOMPARE(unavailable.count(), 0);
        auto* sink = eq.findChild<QAudioSink*>();
        QVERIFY(sink);
        QTRY_VERIFY_WITH_TIMEOUT(sink->processedUSecs() > 100000, 1500);
        engine.pause();
        QCOMPARE(sink->state(), QAudio::SuspendedState);
        engine.seek(1800);
        engine.play();
        QTRY_VERIFY_WITH_TIMEOUT(eq.findChild<QAudioSink*>(), 2000);
        QVERIFY(original->isMuted());
        QTest::qWait(500);
        QCOMPARE(unavailable.count(), 0);
        engine.stop();
        QVERIFY(!eq.findChild<QAudioSink*>());
        engine.play();
        QTRY_VERIFY_WITH_TIMEOUT(eq.findChild<QAudioSink*>(), 2500);
        QTRY_VERIFY_WITH_TIMEOUT(eq.findChild<QAudioSink*>() &&
                                 eq.findChild<QAudioSink*>()->processedUSecs() > 100000, 1500);
        eq.apply(false, {});
        QVERIFY(!original->isMuted());
        QVERIFY(!eq.findChild<QAudioSink*>());
        engine.stop();
    }
#endif
};

QTEST_MAIN(EqualizerTest)
#include "test_equalizer.moc"

// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include <QtTest>
#include <QPluginLoader>
#include <QTemporaryDir>
#include <QImage>
#include <QDataStream>
#include <QElapsedTimer>
#include <QProcess>
#include <QScopeGuard>
#include <QSettings>
#include "referenceaudio/spectrumfactory.h"
#include "referenceaudio/mediaexportfactory.h"
#include "referenceaudio/auditionfilter.h"
#include "referenceaudio/audiofileidentity.h"
#include "referenceaudio/ffmpegtool.h"
#include "workflow/referencepaths.h"
#include <cmath>

class TestSpectrum : public QObject {
    Q_OBJECT
    QTemporaryDir _dir{
        QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS", QDir::tempPath())).filePath("spectrum-XXXXXX")};
    QPluginLoader _loader;
    QObject *_session = nullptr;
    QString tone(const QString &name, int rate = 44100, int channels = 1, bool silent = false,
                 double frequency = 440, bool harmonics = false, double startAt = 0, bool pulse = false, int seconds = 0) {
        const auto path = _dir.filePath(name + ".wav");
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return {};
        const int frames = rate * (seconds>0?seconds:(pulse?8:2));
        QDataStream s(&file);
        s.setByteOrder(QDataStream::LittleEndian);
        s.writeRawData("RIFF", 4);
        s << quint32(36 + frames * channels * 2);
        s.writeRawData("WAVEfmt ", 8);
        s << quint32(16) << quint16(1) << quint16(channels) << quint32(rate) << quint32(rate * channels * 2)
          << quint16(channels * 2) << quint16(16);
        s.writeRawData("data", 4);
        s << quint32(frames * channels * 2);
        for (int f = 0; f < frames; ++f) {
            const double phase = 2 * 3.14159265358979323846 * frequency * f / rate;
            const double v =
                silent || f < startAt * rate ? 0
                : harmonics ? .30 * std::sin(phase) + .15 * std::sin(2 * phase) + .10 * std::sin(3 * phase)
                            : .45 * std::sin(phase);
            for (int c = 0; c < channels; ++c)
                s << qint16(v * (pulse && std::fmod(double(f)/rate,.5)>.08 ? 0 : 1) * (c ? -1 : 1) * 32767);
        }
        return path;
    }
    QVariantMap options(const QString &path) const {
        return {{"path", path},  {"from", 200.}, {"until", 1200.},
                {"columns", 96}, {"rows", 352},  {"fftSize", 16384}};
    }
    void request(const QVariantMap &value) {
        QVERIFY(QMetaObject::invokeMethod(_session, "request", Q_ARG(QVariantMap, value)));
    }
    QImage image() const { return qvariant_cast<QImage>(_session->property("image")); }
  private slots:
    void initTestCase() {
        QVERIFY(_dir.isValid());
        _loader.setFileName(qEnvironmentVariable(
            "KUMO_SPECTRUM_MODULE", QCoreApplication::applicationDirPath() + "/kumo_referenceaudio"));
        auto factory = qobject_cast<KumoSpectrumFactory *>(_loader.instance());
        QVERIFY2(factory, qPrintable(_loader.errorString()));
        _session = factory->createSpectrum(this);
        QVERIFY(_session);
        QVERIFY(_session->property("available").toBool());
        QVERIFY(QMetaObject::invokeMethod(_session, "setCacheOptions", Q_ARG(QString, _dir.path()),
                                          Q_ARG(int, 8), Q_ARG(int, 8)));
    }
    void monoPitchAndDiskRestore() {
        auto value = options(tone("a440"));
        QElapsedTimer timer;
        timer.start();
        request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        auto result = image();
        QVERIFY2(!result.isNull(), qPrintable(_session->property("status").toString()));
        int maximum = -1, row = -1;
        for (int y = 0; y < result.height(); ++y) {
            const int v = result.constScanLine(y)[48];
            if (v > maximum) {
                maximum = v;
                row = y;
            }
        }
        const double pitch = 108.5 - (row + .5) / 352 * 88.;
        QVERIFY(qAbs(pitch - 69) < .6);
        QVERIFY(maximum > 200);
        qInfo() << "STFT mono milliseconds" << timer.elapsed();
        const auto files = QDir(_dir.filePath("kumo-spectrum-v1")).entryList({"*.kspec"}, QDir::Files);
        QCOMPARE(files.size(), 1);
        auto factory = qobject_cast<KumoSpectrumFactory *>(_loader.instance());
        QScopedPointer<QObject> restored(factory->createSpectrum(this));
        QMetaObject::invokeMethod(restored.data(), "setCacheOptions", Q_ARG(QString, _dir.path()),
                                  Q_ARG(int, 8), Q_ARG(int, 8));
        QMetaObject::invokeMethod(restored.data(), "request", Q_ARG(QVariantMap, value));
        QTRY_VERIFY_WITH_TIMEOUT(!restored->property("busy").toBool(), 10000);
        QCOMPARE(qvariant_cast<QImage>(restored->property("image")), result);
    }
    void fixedBlocksReuseAcrossPanAndZoom() {
        auto value=options(tone("fixed-block", 44100, 1, false, 440, false, 0, false, 8));request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);
        QCOMPARE(_session->property("info").toMap()["computedBlocks"].toInt(),1);
        value["from"]=450.;value["until"]=1800.;value["columns"]=384;request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);
        auto info=_session->property("info").toMap();QCOMPARE(info["computedBlocks"].toInt(),0);QCOMPARE(info["cachedBlocks"].toInt(),1);QCOMPARE(image().width(),384);
        value["from"]=3900.;value["until"]=4100.;request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);
        info=_session->property("info").toMap();QCOMPARE(info["computedBlocks"].toInt(),1);QCOMPARE(info["cachedBlocks"].toInt(),1);
        value["refresh"]=true;request(value);QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);
        info=_session->property("info").toMap();QCOMPARE(info["computedBlocks"].toInt(),2);QCOMPARE(info["cachedBlocks"].toInt(),0);
        qInfo()<<"Fixed block memory KiB"<<_session->property("cacheOptions").toMap()["usedMemoryKiB"]<<"worker ms"<<info["workerMilliseconds"];
    }

    void canonicalTuningAndPitchReuse162() {
        auto value=options(tone("canonical-162"));request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);
        QCOMPARE(_session->property("info").toMap()["computedBlocks"].toInt(),1);
        value["tuning"]=444.;value["rows"]=720;value["columns"]=768;
        value["lowPitch"]=48.;value["highPitch"]=84.;value["from"]=450.;value["until"]=1700.;
        request(value);QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);
        auto info=_session->property("info").toMap();QCOMPARE(info["computedBlocks"].toInt(),0);QCOMPARE(info["cachedBlocks"].toInt(),1);QCOMPARE(info["canonicalRows"].toInt(),1024);
        const auto result=image();QCOMPARE(result.size(),QSize(768,720));int row=-1,maximum=-1;
        for(int y=0;y<result.height();++y)if(result.constScanLine(y)[300]>maximum){maximum=result.constScanLine(y)[300];row=y;}
        const double pitch=84.-(row+.5)/720.*36.;
        QVERIFY(qAbs(pitch-(69.-12.*std::log2(444./440.)))<.5);QVERIFY(maximum>200);
        qInfo()<<"162 tuning/range reuse"<<info["workerMilliseconds"]<<"ms"<<pitch;
    }
    void wholeTrackPreparationAndCancel162() {
        auto value=options(tone("whole-162",22050,1,false,440,false,0,false,40));value["preload"]=true;
        request(value);QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);
        const auto first=image();QVERIFY(!first.isNull());
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("backgroundBusy").toBool(),30000);
        auto info=_session->property("info").toMap();QCOMPARE(info["totalBlocks"].toInt(),10);QCOMPARE(info["preparedBlocks"].toInt(),10);QCOMPARE(first.cacheKey(),image().cacheKey());
        value["from"]=33100.;value["until"]=34300.;value["preload"]=false;request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);
        info=_session->property("info").toMap();QCOMPARE(info["computedBlocks"].toInt(),0);QCOMPARE(info["cachedBlocks"].toInt(),1);
        QVERIFY(_session->property("cacheOptions").toMap()["usedMemoryKiB"].toInt()<=8192);
        const auto retained=image();
        value["path"]=tone("cancel-162",22050,1,false,220,false,0,false,40);value["fftSize"]=32768;value["preload"]=true;request(value);
        QVERIFY(QMetaObject::invokeMethod(_session,"cancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);
        QVERIFY(!_session->property("backgroundBusy").toBool());QCOMPARE(image().cacheKey(),retained.cacheKey());
    }

    void oppositeStereoAndResampled() {
        auto value = options(tone("stereo", 48000, 2));
        request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        auto result = image();
        QVERIFY(!result.isNull());
        const int row = qRound((108.5 - 69) / 88. * 352);
        QVERIFY(result.constScanLine(row)[48] > 190);
        QCOMPARE(_session->property("info").toMap().value("sampleRate").toInt(), 48000);
    }

    void decodedFormats_data() {
        QTest::addColumn<QString>("name");
        QTest::newRow("flac") << "a440.flac";
        QTest::newRow("vbr-mp3") << "a440-vbr.mp3";
    }

    void decodedFormats() {
        QFETCH(QString, name);
        const auto folder = qEnvironmentVariable("SPECTRUM_FORMAT_FIXTURES");
        if (folder.isEmpty())
            QSKIP("Set SPECTRUM_FORMAT_FIXTURES to the generated audio fixtures.");
        const auto path = QDir(folder).filePath(name);
        QVERIFY(QFileInfo::exists(path));
        request(options(path));
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        const auto result = image();
        QVERIFY2(!result.isNull(), qPrintable(_session->property("status").toString()));
        const int row = qRound((108.5 - 69) / 88. * 352);
        QVERIFY(result.constScanLine(row)[48] > 170);
    }
    void portableReferenceUsesRelativeThenAbsolute()
    {
        const auto original = _dir.filePath("旧工程/原曲/a440.wav");
        const auto portable = _dir.filePath("移动后/原曲/a440.wav");
        const auto newScore = _dir.filePath("移动后/编曲/乐谱.mscz");
        for (const auto& destination : {original, portable}) {
            QVERIFY(QDir().mkpath(QFileInfo(destination).absolutePath()));
            QVERIFY(QFile::copy(tone(QFileInfo(destination).absoluteDir().dirName() +
                                     QString::number(destination == original)), destination));
        }
        QFile migrated(portable);
        QVERIFY(migrated.open(QIODevice::ReadWrite));
        QVERIFY(migrated.setFileTime(QDateTime::currentDateTime().addDays(-2), QFileDevice::FileModificationTime));
        migrated.close();
        QVERIFY(KumoAudio::matchesAudioIdentity(QFileInfo(portable), KumoAudio::audioIdentity(QFileInfo(original))));
        QVariantMap track{{"path", original}, {"originalPath", original},
                          {"relativePath", "../原曲/a440.wav"}, {"associations", QVariantList{1}}};
        QCOMPARE(Ms::resolveReferenceTrack(track, newScore), portable);
        const auto alternate = _dir.filePath("导出副本/乐谱.mscz");
        const auto updated = Ms::referenceDocumentForSave(
            {{"schema", 2}, {"tracks", QVariantList{track}}}, newScore, alternate);
        const auto saved = updated["tracks"].toList().first().toMap();
        QCOMPARE(saved["relativePath"].toString(), QString("../移动后/原曲/a440.wav"));
        QCOMPARE(saved["originalPath"].toString(), portable);
        QCOMPARE(saved["associations"], track["associations"]);
        QVERIFY(QFile::rename(portable, _dir.filePath("移动后/原曲/改名.wav")));
        QCOMPARE(Ms::resolveReferenceTrack(track, newScore), original);
        QVERIFY(QFile::rename(original, _dir.filePath("原录音已移开.wav")));
        const auto missing = Ms::referenceDocumentForSave(
            {{"schema", 2}, {"tracks", QVariantList{track}}}, newScore, alternate)
                                 .value("tracks").toList().first().toMap();
        QCOMPARE(missing["relativePath"].toString(), QString("../移动后/原曲/a440.wav"));
        QCOMPARE(missing["originalPath"].toString(), original);
        QCOMPARE(missing["associations"], track["associations"]);
    }

    void ffmpegReferenceFormats_data()
    {
        QTest::addColumn<QString>("extension");
        QTest::addColumn<QString>("encoder");
        QTest::newRow("m4a-aac") << QString("m4a") << QString("aac");
        QTest::newRow("m4a-alac") << QString("m4a") << QString("alac");
        QTest::newRow("adts-aac") << QString("aac") << QString("aac");
        QTest::newRow("vorbis") << QString("ogg") << QString("libvorbis");
        QTest::newRow("opus") << QString("opus") << QString("libopus");
        QTest::newRow("aiff") << QString("aiff") << QString("pcm_s16be");
    }

    void ffmpegReferenceFormats()
    {
        QFETCH(QString, extension);
        QFETCH(QString, encoder);
        const auto ffmpeg = qEnvironmentVariable("KUMO_TEST_FFMPEG", KumoAudio::ffmpegExecutable());
        if (ffmpeg.isEmpty())
            QSKIP("Set KUMO_TEST_FFMPEG to the installed FFmpeg binary for format checks.");
        QSettings settings;
        const auto oldFfmpeg = settings.value("scoreVideo/ffmpeg");
        const auto restoreSettings = qScopeGuard([&] {
            if (oldFfmpeg.isValid())
                settings.setValue("scoreVideo/ffmpeg", oldFfmpeg);
            else
                settings.remove("scoreVideo/ffmpeg");
        });
        settings.setValue("scoreVideo/ffmpeg", ffmpeg);
        settings.sync();
        const auto source = tone("频谱原声", 48000, 1, false, 440, false, .3);
        const auto recording = _dir.filePath("录音 " + encoder + "." + extension);
        QProcess process;
        process.start(ffmpeg, {"-hide_banner", "-loglevel", "error", "-y", "-i", source,
                               "-c:a", encoder, recording});
        QVERIFY2(process.waitForFinished(10000), qPrintable(process.errorString()));
        QVERIFY2(process.exitCode() == 0, process.readAllStandardError().constData());

        auto value = options(recording);
        value["from"] = 600.;
        value["until"] = 1600.;
        request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        const auto result = image();
        QVERIFY2(!result.isNull(), qPrintable(_session->property("status").toString()));
        const int row = qRound((108.5 - 69) / 88. * 352);
        QVERIFY(result.constScanLine(row)[48] > 170);
    }
    void lowPianoPitch() {
        auto value = options(tone("low-a0", 44100, 1, false, 27.5));
        value["fftSize"] = 32768;
        request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        const auto result = image();
        QVERIFY(!result.isNull());
        int maximum = -1, row = -1;
        for (int y = 0; y < result.height(); ++y)
            if (result.constScanLine(y)[48] > maximum) {
                maximum = result.constScanLine(y)[48];
                row = y;
            }
        const double pitch = 108.5 - (row + .5) / 352. * 88.;
        QVERIFY(qAbs(pitch - 21.) < .7);
        QVERIFY(maximum > 190);
    }

    void harmonicLocations() {
        request(options(tone("harmonics", 44100, 1, false, 110., true)));
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        const auto result = image();
        QVERIFY(!result.isNull());
        auto brightness = [&](double pitch) {
            return result.constScanLine(qRound((108.5 - pitch) / 88. * 352))[48];
        };
        QVERIFY(brightness(45) > 190);
        QVERIFY(brightness(57) > 170);
        QVERIFY(brightness(64.02) > 150);
        QVERIFY(brightness(53) < 80);
    }

    void fundamentalDisplayUsesExistingAnalysis(){
        auto value=options(tone("fundamental-mix",44100,1,false,440,true));request(value);QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);const auto original=image();
        value["fundamentalMix"]=1.;request(value);QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);const auto shaped=image();QCOMPARE(_session->property("info").toMap()["computedBlocks"].toInt(),0);
        auto peak=[](const QImage& image,int pitch){int row=qRound((108.5-pitch)/88.*image.height()),v=0;for(int y=qMax(0,row-1);y<=qMin(image.height()-1,row+1);++y)v=qMax(v,int(image.constScanLine(y)[48]));return v;};
        QVERIFY(peak(shaped,69)>=peak(original,69)-5);QVERIFY(peak(shaped,81)<peak(original,81)-5);
        value["fundamentalMix"]=0.;request(value);QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),10000);QCOMPARE(image(),original);
    }
    void lowPresetKeepsOnsetTime() {
        auto value = options(tone("step", 44100, 1, false, 440., false, 1.));
        value["from"] = 0.;
        value["until"] = 2000.;
        value["columns"] = 80;
        value["fftSize"] = 32768;
        request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        const auto result = image();
        QVERIFY(!result.isNull());
        const auto row = result.constScanLine(qRound((108.5 - 69) / 88. * 352));
        int maximum = 0;
        for (int x = 0; x < 80; ++x)
            maximum = qMax(maximum, int(row[x]));
        int crossing = 0;
        while (crossing < 80 && row[crossing] < maximum - 18)
            ++crossing;
        const double milliseconds = (crossing + .5) / 80. * 2000.;
        QVERIFY2(qAbs(milliseconds - 1000.) < 50., qPrintable(QString::number(milliseconds)));
    }

    void silenceAndInvalidSource() {
        auto value = options(tone("silence", 22050, 1, true));
        request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        auto result = image();
        QVERIFY(!result.isNull());
        for (int y = 0; y < result.height(); ++y)
            for (int x = 0; x < result.width(); ++x)
                QCOMPARE(result.constScanLine(y)[x], uchar(0));
        request(options(_dir.filePath("missing.wav")));
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        QVERIFY(image().isNull());
        QVERIFY(!_session->property("status").toString().contains("已更新"));
    }
    void rapidRequestsPublishLatest() {
        auto value = options(tone("rapid"));
        value["columns"] = 1024;
        value["fftSize"] = 32768;
        request(value);
        value["columns"] = 64;
        for (int i = 0; i < 30; ++i) {
            value["from"] = i * 10.;
            value["until"] = 1000 + i * 10.;
            request(value);
        }
        QTRY_COMPARE_WITH_TIMEOUT(_session->property("info").toMap().value("from").toDouble(), 290., 10000);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        QVERIFY(!image().isNull());
        QVERIFY(_session->property("cacheOptions").toMap().value("usedMemoryKiB").toInt() <= 8192);
    }
    void cancellationAndBounds() {
        auto value = options(tone("cancel"));
        value["columns"] = 1024;
        value["fftSize"] = 32768;
        request(value);
        QVERIFY(QMetaObject::invokeMethod(_session, "cancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        value["until"] = 86401000.;
        request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 10000);
        QVERIFY(image().isNull());
    }
    void longSourceBrowseAndReuse_data() {
        QTest::addColumn<QString>("format");
        for (const auto& format : {"wav", "mp3", "flac"})
            QTest::newRow(format) << QString(format);
    }
    void longSourceBrowseAndReuse() {
        QFETCH(QString, format);
        const auto folder = qEnvironmentVariable("P2_REFERENCE_LONG_AUDIO");
        if (folder.isEmpty())
            QSKIP("Provide the generated three-minute audio directory.");
        const auto path = QDir(folder).filePath("long." + format);
        QVERIFY(QFileInfo::exists(path));
        auto value = options(path);
        value["from"] = 88000.; value["until"] = 96000.;
        QElapsedTimer timer; timer.start();
        request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 20000);
        auto info = _session->property("info").toMap();
        QCOMPARE(info["sourcePath"].toString(), path);
        QVERIFY(qAbs(info["duration"].toDouble() - 180000.) < 100.);
        QVERIFY2(!image().isNull(), qUtf8Printable(_session->property("status").toString()));
        int peak = 0, row = 0;
        for (int y = 0; y < image().height(); ++y)
            if (image().constScanLine(y)[48] > peak) { peak = image().constScanLine(y)[48]; row = y; }
        const double pitch = 108.5 - (row + .5) / image().height() * 88.;
        QVERIFY(qAbs(pitch - (69. + 12. * std::log2(330. / 440.))) < .6);
        qInfo() << "Long spectrum" << format << "first viewport ms" << timer.elapsed() << "peak pitch" << pitch;
        value["from"] = 90000.; value["until"] = 94000.; value["columns"] = 384;
        timer.restart(); request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 20000);
        info = _session->property("info").toMap();
        QCOMPARE(info["computedBlocks"].toInt(), 0); QCOMPARE(info["cachedBlocks"].toInt(), 2);
        qInfo() << "Long spectrum" << format << "cached zoom ms" << timer.elapsed();
        value["from"] = 60000.; value["until"] = 180000.; value["columns"] = 1024;
        timer.restart(); request(value);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 30000);
        info = _session->property("info").toMap();
        QVERIFY2(!image().isNull(), qUtf8Printable(_session->property("status").toString()));
        QCOMPARE(info["requestedBlocks"].toInt(), 30);
        QVERIFY(_session->property("cacheOptions").toMap()["usedMemoryKiB"].toInt() <= 8192);
        qInfo() << "Long spectrum" << format << "120 seconds ms" << timer.elapsed()
                << "memory KiB" << _session->property("cacheOptions").toMap()["usedMemoryKiB"];
        const auto expected = image();
        auto factory = qobject_cast<KumoSpectrumFactory*>(_loader.instance());
        QScopedPointer<QObject> reopened(factory->createSpectrum(this));
        QMetaObject::invokeMethod(reopened.data(), "setCacheOptions", Q_ARG(QString, _dir.path()), Q_ARG(int, 8), Q_ARG(int, 8));
        QMetaObject::invokeMethod(reopened.data(), "request", Q_ARG(QVariantMap, value));
        QTRY_VERIFY_WITH_TIMEOUT(!reopened->property("busy").toBool(), 10000);
        QCOMPARE(qvariant_cast<QImage>(reopened->property("image")), expected);
        QCOMPARE(reopened->property("info").toMap()["computedBlocks"].toInt(), 0);
        QCOMPARE(reopened->property("info").toMap()["cachedBlocks"].toInt(), 30);
        if(format=="wav"){
            value["from"]=0.;value["until"]=180000.;timer.restart();request(value);
            QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(),30000);
            QCOMPARE(_session->property("info").toMap()["requestedBlocks"].toInt(),45);
            QCOMPARE(_session->property("info").toMap()["until"].toDouble(),180000.);
            QVERIFY(!image().isNull());QVERIFY(_session->property("cacheOptions").toMap()["usedMemoryKiB"].toInt()<=8192);
            qInfo()<<"Whole three-minute view ms"<<timer.elapsed();
        }
    }
    void cancelAndChangeLongSource() {
        const auto folder = qEnvironmentVariable("P2_REFERENCE_LONG_AUDIO");
        if (folder.isEmpty()) QSKIP("Provide the generated three-minute audio directory.");
        auto value = options(QDir(folder).filePath("long.wav"));
        value["from"] = 0.; value["until"] = 120000.; value["fftSize"] = 32768;
        value["columns"] = 1024; value["refresh"] = true;
        QElapsedTimer timer; timer.start(); request(value);
        QTest::qWait(20);
        QVERIFY(QMetaObject::invokeMethod(_session, "cancel"));
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 3000);
        qInfo() << "Cancel long spectrum ms" << timer.elapsed();
        request(value);
        const auto next = options(tone("after-long-change", 48000, 2, false, 880.));
        request(next);
        QTRY_VERIFY_WITH_TIMEOUT(!_session->property("busy").toBool(), 15000);
        QCOMPARE(_session->property("info").toMap()["sourcePath"].toString(), next["path"].toString());
        QVERIFY(!image().isNull());
        const int row = qRound((108.5 - 81.) / 88. * image().height());
        QVERIFY(image().constScanLine(row)[48] > 190);
    }
    void pulseTempoAndCancellation(){
        const auto path=tone("pulse-120",44100,1,false,440,false,0,true);QSignalSpy ready(_session,SIGNAL(tempoReady(QVariantMap)));
        QVariantMap request{{"path",path},{"from",0.},{"until",8000.}};
        QVERIFY(QMetaObject::invokeMethod(_session,"estimateTempo",Q_ARG(QVariantMap,request)));QTRY_COMPARE_WITH_TIMEOUT(ready.count(),1,10000);auto result=ready.front()[0].toMap();QVERIFY2(!result.contains("error"),qUtf8Printable(result["error"].toString()));auto candidates=result["candidates"].toList();QVERIFY(!candidates.isEmpty());qInfo()<<"Tempo candidates"<<candidates;QVERIFY(qAbs(candidates.front().toMap()["bpm"].toDouble()-120)<1.);const double phase=std::fmod(candidates.front().toMap()["firstBeat"].toDouble(),500.);QVERIFY(qMin(phase,500-phase)<35.);
        ready.clear();QVERIFY(QMetaObject::invokeMethod(_session,"estimateTempo",Q_ARG(QVariantMap,request)));QVERIFY(QMetaObject::invokeMethod(_session,"cancel"));QTest::qWait(100);QVERIFY(!_session->property("tempoBusy").toBool());QCOMPARE(ready.count(),0);
    }
    void listeningFilterResponse(){
        auto render=[](double frequency,const QVariantMap& options){KumoAudio::AuditionFilter filter(48000,options);QVector<float> samples(96000);for(int i=0;i<48000;++i){const float value=float(.1*std::sin(2*3.14159265358979323846*frequency*i/48000));samples[i*2]=value;samples[i*2+1]=-value;}filter.process(samples.data(),48000);double power=0;for(int i=24000;i<48000;++i){power+=double(samples[i*2])*samples[i*2];if(qAbs(samples[i*2]+samples[i*2+1])>1e-5)return -1.;}return std::sqrt(power/24000);};
        const double original=render(900,{}),boost=render(900,{{"enabled",true},{"middle",6.}});QVERIFY(qAbs(boost/original-std::pow(10.,6./20))<.02);
        const double center=render(440,{{"selectedFrequency",true},{"frequency",440.},{"width",.5}}),outside=render(1760,{{"selectedFrequency",true},{"frequency",440.},{"width",.5}});QVERIFY(qAbs(center/original-1)<.02);QVERIFY(outside<center*.15);
        QVector<float> untouched{.1f,-.1f,.2f,-.2f},copy=untouched;KumoAudio::AuditionFilter bypass(48000,{{"enabled",false},{"middle",12.}});bypass.process(copy.data(),2);QCOMPARE(copy,untouched);
    }
    void cacheCapacityAndEviction() {
        const auto folder=qEnvironmentVariable("P2_REFERENCE_LONG_AUDIO");if(folder.isEmpty())QSKIP("Provide the generated three-minute audio directory.");
        auto factory=qobject_cast<KumoSpectrumFactory*>(_loader.instance());QScopedPointer<QObject> session(factory->createSpectrum(this));QVERIFY(session);
        QVERIFY(QMetaObject::invokeMethod(session.data(),"setCacheOptions",Q_ARG(QString,_dir.path()),Q_ARG(int,8),Q_ARG(int,0)));
        auto value=options(QDir(folder).filePath("long.wav"));value["rows"]=1024;value["columns"]=1024;value["from"]=0.;value["until"]=120000.;
        auto prepare=[&]{return QMetaObject::invokeMethod(session.data(),"request",Q_ARG(QVariantMap,value));};QVERIFY(prepare());QTRY_VERIFY_WITH_TIMEOUT(!session->property("busy").toBool(),30000);
        QCOMPARE(session->property("info").toMap()["computedBlocks"].toInt(),30);
        value["from"]=60000.;value["until"]=180000.;QVERIFY(prepare());QTRY_VERIFY_WITH_TIMEOUT(!session->property("busy").toBool(),30000);
        auto info=session->property("info").toMap();QCOMPARE(info["cachedBlocks"].toInt(),15);QCOMPARE(info["computedBlocks"].toInt(),15);QVERIFY(session->property("cacheOptions").toMap()["usedMemoryKiB"].toInt()<=8192);
        qInfo()<<"Spectrum cache after eviction KiB"<<session->property("cacheOptions").toMap()["usedMemoryKiB"];
        value["from"]=0.;value["until"]=4000.;QVERIFY(prepare());QTRY_VERIFY_WITH_TIMEOUT(!session->property("busy").toBool(),10000);QCOMPARE(session->property("info").toMap()["computedBlocks"].toInt(),1);
        const auto directory=_dir.filePath("capacity-check"),cache=QDir(directory).filePath("kumo-spectrum-v1");QVERIFY(QDir().mkpath(cache));
        for(const auto letter:{'a','b'}){QFile old(QDir(cache).filePath(QString(64,QLatin1Char(letter))+".kspec"));QVERIFY(old.open(QIODevice::WriteOnly));QCOMPARE(old.write(QByteArray(700*1024,'x')),qint64(700*1024));}
        const auto notePath=QDir(cache).filePath("notes.kspec");QFile notes(notePath);QVERIFY(notes.open(QIODevice::WriteOnly));QCOMPARE(notes.write("keep this file"),qint64(14));notes.close();
        QVERIFY(QMetaObject::invokeMethod(session.data(),"setCacheOptions",Q_ARG(QString,directory),Q_ARG(int,8),Q_ARG(int,1)));
        value["from"]=40000.;value["until"]=44000.;value["refresh"]=true;QVERIFY(prepare());QTRY_VERIFY_WITH_TIMEOUT(!session->property("busy").toBool(),10000);QVERIFY(!qvariant_cast<QImage>(session->property("image")).isNull());
        qint64 bytes=0;for(const auto& file:QDir(cache).entryInfoList({"*.kspec"},QDir::Files))bytes+=file.size();QVERIFY(bytes<=1024*1024);QVERIFY(notes.open(QIODevice::ReadOnly));QCOMPARE(notes.readAll(),QByteArray("keep this file"));
        qInfo()<<"Spectrum disk cache bytes"<<bytes;
    }
    void videoAudioExport164(){
        auto factory=qobject_cast<KumoMediaExportFactory*>(_loader.instance());QVERIFY(factory);QScopedPointer<QObject> render(factory->createAudioExport(this));QVERIFY(render);
        const auto path=tone("video-source-164",22050,1,false,330,false,0,false,4),destination=_dir.filePath(QString::fromUtf8("视频 声音164.f32"));
        const QVariantList pieces{QVariantMap{{"from",100.},{"until",600.},{"at",0.},{"duration",500.}},QVariantMap{{"from",800.},{"until",1200.},{"at",700.},{"duration",400.}}};
        const QVariantMap request{{"path",path},{"destination",destination},{"sampleRate",48000},{"duration",1100.},{"pieces",pieces}};QSignalSpy finished(render.data(),SIGNAL(finished(QVariantMap)));
        QVERIFY(QMetaObject::invokeMethod(render.data(),"render",Q_ARG(QVariantMap,request)));QTRY_COMPARE_WITH_TIMEOUT(finished.count(),1,10000);const auto result=finished[0][0].toMap();QVERIFY2(!result.contains("error"),qPrintable(result.value("error").toString()));QCOMPARE(result.value("frames").toLongLong(),52800LL);
        QFile output(destination);QVERIFY(output.open(QIODevice::ReadOnly));const auto bytes=output.readAll();QCOMPARE(bytes.size(),52800*8);const auto samples=reinterpret_cast<const float*>(bytes.constData());double energy=0;for(int i=1000;i<20000;++i)energy+=double(samples[i*2])*samples[i*2];QVERIFY(std::sqrt(energy/19000)>.25);for(int i=24500;i<33300;++i)QCOMPARE(samples[i*2],0.f);QCOMPARE(samples[4000],samples[4001]);
        qInfo()<<"Video reference audio frames"<<result.value("frames")<<"ms"<<result.value("milliseconds");
        output.close();QFile previous(destination);QVERIFY(previous.open(QIODevice::WriteOnly|QIODevice::Truncate));previous.write("keep");previous.close();finished.clear();auto invalid=request;invalid["sampleRate"]=0;QVERIFY(QMetaObject::invokeMethod(render.data(),"render",Q_ARG(QVariantMap,invalid)));QTRY_COMPARE(finished.count(),1);QVERIFY(finished[0][0].toMap().contains("error"));QVERIFY(previous.open(QIODevice::ReadOnly));QCOMPARE(previous.readAll(),QByteArray("keep"));previous.close();
        const auto folder=qEnvironmentVariable("P2_REFERENCE_LONG_AUDIO");QVERIFY(!folder.isEmpty());auto longRequest=request;longRequest["path"]=QDir(folder).filePath("long.mp3");longRequest["duration"]=180000.;longRequest["pieces"]=QVariantList{QVariantMap{{"from",0.},{"until",180000.},{"at",0.},{"duration",180000.}}};finished.clear();QVERIFY(QMetaObject::invokeMethod(render.data(),"render",Q_ARG(QVariantMap,longRequest)));QTest::qWait(20);QElapsedTimer cancel;cancel.start();QVERIFY(QMetaObject::invokeMethod(render.data(),"cancel"));QTRY_COMPARE_WITH_TIMEOUT(finished.count(),1,3000);QVERIFY(finished[0][0].toMap().value("cancelled").toBool());QVERIFY(previous.open(QIODevice::ReadOnly));QCOMPARE(previous.readAll(),QByteArray("keep"));qInfo()<<"Video audio cancel ms"<<cancel.elapsed();
    }
    void cleanupTestCase() {
        delete _session;
        _session = nullptr;
    }
};
QTEST_GUILESS_MAIN(TestSpectrum)
#include "tst_spectrum.moc"

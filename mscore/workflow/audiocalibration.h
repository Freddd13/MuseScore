// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#pragma once
#include <QWidget>
#include <QPointer>
#include <QProcess>
#include <QElapsedTimer>
#include <QTimer>
#include <memory>
#include "libmscore/score.h"
class QDoubleSpinBox;class QToolButton;class QLabel;class QProgressBar;class QTemporaryDir;class QComboBox;class QSlider;class QSpinBox;class QStackedWidget;
namespace Ms {
class Score;
class Channel;
bool writeAudioPeak(Score*,const QString&);
QString prepareAudioProbe(Score*, const QVariantMap&, const QString& program,
                          std::unique_ptr<QTemporaryDir>&, QProcess&);
class AudioCalibrationPanel final : public QWidget {
    Q_OBJECT
    QPointer<Score> owner;
    QPointer<Score> jobOwner;
    QToolButton *toggle,*measure,*cancel,*preview,*stop,*apply,*restore;
    QStackedWidget* measurementAction;
    QDoubleSpinBox* target;
    QLabel* message;QProgressBar* progress;
    QWidget* contents;
    QComboBox* scope;
    QLabel* explanation;
    QWidget* volumeRow;
    QSlider* volumeSlider;
    QSpinBox* volumeValue;
    QTimer probeTimer;
    QElapsedTimer probeClock;
    int instrumentId=-1,jobInstrumentId=-1,probeEvent=0;
    bool scopeInitialized=false;
    QString instrumentName;
    Channel* instrument() const;
    bool instrumentMode() const;
    QString resultKey() const;
    void loadResult();void updateVolume();void setVolume(int);
    void stopProbe();
    QProcess process;
    std::unique_ptr<QTemporaryDir> files;
    QVariantMap result;
    QByteArray output;
    ScoreContentState revision;
    QByteArray fingerprint;
    QString renderer;
    float measuredGain=0;
    bool cancelled=false;
    void selectScore(Score*);
    void start();void complete(int);
    void updateResult();void saveResult();
    void previewChanged(bool);
    float proposedGain()const;
  public:
    explicit AudioCalibrationPanel(QWidget*,const QString& rendererProgram = QString());
    void setInstrument(int channel,const QString& name);
    ~AudioCalibrationPanel()override;
};
}

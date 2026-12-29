// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include "audio/midi/fluid/fluid.h"
#include "pianotouch.h"
#include "temporaryscore.h"
#include "audiocalibration.h"
#include "../referenceaudio/referencecache.h"
#include "instrumentprobe.h"
#include "scoremixstate.h"
#include "documentsettings.h"
#include "featuregate.h"
#include "controlflowlayout.h"
#include "vstpanel.h"
#include "mscore/musescore.h"
#include "mscore/preferences.h"
#include "mscore/seq.h"
#include "mscore/scoreview.h"
#include "mscore/shortcut.h"
#include "audio/midi/msynthesizer.h"
#include "audio/midi/synthesizer.h"
#include "libmscore/instrument.h"
#include "libmscore/part.h"
#include <QtWidgets>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTemporaryDir>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
namespace Ms {
namespace {
class PeakSink final : public QIODevice {
  public:
    double peak=0;bool finite=true;qint64 samples=0;
    qint64 readData(char*,qint64)override{return -1;}
    qint64 writeData(const char* data,qint64 bytes)override {
        const auto values=reinterpret_cast<const float*>(data);
        for(qint64 i=0;i<bytes/qint64(sizeof(float));++i) {
            if(std::isfinite(values[i]))peak=qMax(peak,double(std::abs(values[i])));else finite=false;
        }
        samples+=bytes/sizeof(float);return bytes;
    }
};
QByteArray soundIdentity(Score* score,bool includeVolume=true) {
    QVariantList groups,channels;
    auto sound=replaceScoreMix(score->masterScore()->synthesizerState(),synti->mixState());
    if(auto fluid=synti->synthesizer("Fluid")){SynthesizerState bank;bank.push_back(fluid->state());sound=replaceScoreMix(sound,bank);}
    for(const auto& group:sound) {
        QVariantList values;for(const auto& value:group)values.append(QVariantList{value.id,value.data});
        groups.append(QVariantMap{{"name",group.name()},{"values",values}});
    }
    for(const auto& mapping:score->masterScore()->midiMapping()) {
        auto channel=mapping.articulation();
        channels.append(QVariantList{channel->synti(),channel->bank(),channel->program(),includeVolume?int(channel->volume()):0,channel->pan(),channel->reverb(),channel->chorus(),channel->mute(),channel->soloMute()});
    }
    return QCryptographicHash::hash(QJsonDocument::fromVariant(QVariantList{groups,channels}).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256);
}
}
bool writeAudioPeak(Score* score,const QString& path)
{
    if(!personalFeaturesEnabled())return false;
    const auto probe=QJsonDocument::fromJson(score->metaTag("kumo.calibration.probe").toUtf8()).toVariant().toMap();
    if(!probe.isEmpty())return writeInstrumentProbe(score,path,probe.value("channel").toInt(),probe.value("targetDb",-6).toDouble(),probe.value("touch").toBool());
    PeakSink sink;QElapsedTimer timer;timer.start();
    const bool ok=mscore->saveAudio(score,&sink,[&](float fraction) {
        if(timer.elapsed()>250){fprintf(stderr,"KUMO_GAIN_PROGRESS=%.4f\n",qBound(0.,double(fraction),1.));fflush(stderr);timer.restart();}
        return true;
    },false);
    const QVariantMap result=!ok?QVariantMap{{"error",QObject::tr("无法测量当前音源，请检查音源及音色是否已准备好。")}}
      :!sink.finite?QVariantMap{{"error",QObject::tr("音源输出含有异常数值，请检查效果器或重新加载音源。")}}
      :sink.peak<=1e-8?QVariantMap{{"error",QObject::tr("没有测到声音。请检查静音、独听及音源输出。")}}
      :QVariantMap{{"peak",sink.peak},{"peakDb",20.*std::log10(sink.peak)},
                   {"seconds",double(sink.samples)/2/preferences.getInt(PREF_EXPORT_AUDIO_SAMPLERATE)}};
    QSaveFile file(path);if(!file.open(QIODevice::WriteOnly))return false;
    file.write(QJsonDocument::fromVariant(result).toJson(QJsonDocument::Compact));return file.commit()&&!result.contains("error");
}
AudioCalibrationPanel::AudioCalibrationPanel(QWidget* parent,const QString& program):QWidget(parent),renderer(program.isEmpty()?QCoreApplication::applicationFilePath():program)
{
    setObjectName("audioCalibrationPanel");
    auto layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(6);
    layout->setAlignment(Qt::AlignTop);
    toggle=new QToolButton(this);toggle->setObjectName("audioCalibrationToggle");toggle->setText(tr("音量校准"));
    toggle->setCheckable(true);toggle->setArrowType(Qt::RightArrow);toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    layout->addWidget(toggle,0,Qt::AlignLeft);
    auto touch=new QPushButton(tr("测量当前钢琴响应"),this);
    touch->setObjectName("instrumentTouch");
    touch->setToolTip(tr("测量不同音区的轻重变化，给已采用的乐句做触键补偿。"));
    layout->addWidget(touch,0,Qt::AlignLeft);
    connect(touch,&QPushButton::clicked,this,[this]{PianoTouch::open(this,instrumentId);});
    contents=new QWidget(this);auto body=new QVBoxLayout(contents);body->setContentsMargins(8,0,0,0);body->setSpacing(6);
    body->setAlignment(Qt::AlignTop);
    scope=new QComboBox(contents);scope->setObjectName("audioCalibrationScope");
    scope->addItem(tr("当前乐器电平"),"instrument");scope->addItem(tr("整曲总音量"),"score");scope->setCurrentIndex(1);scope->hide();body->addWidget(scope);
    explanation=new QLabel(contents);explanation->setWordWrap(true);body->addWidget(explanation);
    volumeRow=new QWidget(contents);auto volumeLayout=new QHBoxLayout(volumeRow);volumeLayout->setContentsMargins(0,0,0,0);volumeLayout->setSpacing(6);
    volumeLayout->addWidget(new QLabel(tr("乐器音量"),volumeRow));
    volumeSlider=new QSlider(Qt::Horizontal,volumeRow);volumeSlider->setObjectName("instrumentVolumeSlider");volumeSlider->setRange(0,127);volumeLayout->addWidget(volumeSlider,1);
    volumeValue=new QSpinBox(volumeRow);volumeValue->setObjectName("instrumentVolumeValue");volumeValue->setRange(0,127);volumeValue->setKeyboardTracking(false);volumeLayout->addWidget(volumeValue);
    volumeSlider->setToolTip(tr("与混音器中这件乐器的音量一致。拖动后可 Ctrl+Z 撤销。"));body->addWidget(volumeRow);volumeRow->hide();
    connect(volumeSlider,&QSlider::valueChanged,this,[this](int value){QSignalBlocker b(volumeValue);volumeValue->setValue(value);if(volumeSlider->isSliderDown()){if(seq&&instrument())seq->setController(instrumentId,CTRL_VOLUME,value);}else setVolume(value);});
    connect(volumeSlider,&QSlider::sliderReleased,this,[this]{setVolume(volumeSlider->value());});
    connect(volumeValue,qOverload<int>(&QSpinBox::valueChanged),this,[this](int value){setVolume(value);});
    connect(scope,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{preview->setChecked(false);if(process.state()!=QProcess::NotRunning){cancelled=true;process.kill();}DocumentSettings(owner).setValue("audioCalibration/scope",scope->currentData());loadResult();});
    auto row=new QHBoxLayout;row->addWidget(new QLabel(tr("目标峰值"),contents));
    target=new QDoubleSpinBox(contents);target->setObjectName("audioCalibrationTarget");target->setRange(-24,0);target->setDecimals(1);target->setSuffix(" dBFS");target->setValue(-6);
    target->setToolTip(tr("建议 −6 dBFS，便于保留重音和后续调整的余量。"));row->addWidget(target);row->addStretch();body->addLayout(row);
    const auto button=[&](const char* name,const QString& text){auto value=new QToolButton(contents);value->setObjectName(name);value->setText(text);value->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);return value;};
    measure=button("audioCalibrationMeasure",tr("测量全曲"));cancel=button("audioCalibrationCancel",tr("取消"));
    preview=button("audioCalibrationPreview",tr("试听建议"));preview->setCheckable(true);
    stop=button("audioCalibrationStop",tr("停止播放"));stop->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
    stop->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    apply=button("audioCalibrationApply",tr("采用建议"));restore=button("audioCalibrationRestore",tr("恢复校准前"));
    stop->setToolTip(tr("停止乐谱试听，回到已采用的总音量。"));
    apply->setToolTip(tr("使用建议的总增益；Ctrl+S 随谱保存，停止播放后可 Ctrl+Z 撤销。"));
    restore->setToolTip(tr("恢复这份谱第一次采用校准前的总音量。"));
    auto measurementRow=new QHBoxLayout;
    measurementRow->setSpacing(6);
    measurementAction=new QStackedWidget(contents);
    measurementAction->setObjectName("audioCalibrationMeasurementAction");
    measurementAction->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
    measurementAction->addWidget(measure);measurementAction->addWidget(cancel);
    measurementRow->addWidget(measurementAction);measurementRow->addWidget(preview);measurementRow->addStretch();
    body->addLayout(measurementRow);
    auto resultRow=new QHBoxLayout;resultRow->setSpacing(6);
    resultRow->addWidget(stop);resultRow->addWidget(apply);resultRow->addWidget(restore);resultRow->addStretch();
    body->addLayout(resultRow);
    progress=new QProgressBar(contents);progress->setObjectName("audioCalibrationProgress");progress->setRange(0,100);progress->setTextVisible(false);progress->setFixedHeight(4);body->addWidget(progress);
    message=new QLabel(contents);message->setObjectName("audioCalibrationStatus");message->setWordWrap(true);body->addWidget(message);
    layout->addWidget(contents);contents->hide();cancel->hide();progress->hide();
    connect(toggle,&QToolButton::toggled,this,[this](bool shown){contents->setVisible(shown);toggle->setArrowType(shown?Qt::DownArrow:Qt::RightArrow);DocumentSettings(owner).setValue("audioCalibration/expanded",shown);});
    connect(measure,&QToolButton::clicked,this,&AudioCalibrationPanel::start);
    connect(cancel,&QToolButton::clicked,this,[this]{cancelled=true;process.kill();});
    connect(target,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this]{preview->setChecked(false);updateResult();saveResult();});
    connect(preview,&QToolButton::toggled,this,&AudioCalibrationPanel::previewChanged);
    connect(stop,&QToolButton::clicked,this,[this]{
        if(!instrumentMode()&&seq&&(seq->isPlaying()||preview->isChecked())&&mscore->currentScoreView())mscore->currentScoreView()->cmd("play");
        preview->setChecked(false);updateResult();
    });
    connect(apply,&QToolButton::clicked,this,[this]{
        preview->setChecked(false);
        if(instrumentMode()) {
            if(!instrument()||!result.contains("chosenVolume")||soundIdentity(owner,!instrumentMode())!=fingerprint){message->setText(tr("声音设置已改变，请重新测量。"));return;}
            if(!result.contains("originalVolume"))result["originalVolume"]=int(instrument()->volume());
            setVolume(result.value("chosenVolume").toInt());saveResult();return;
        }
        if(!owner||result.isEmpty()||owner->state()!=revision||soundIdentity(owner,!instrumentMode())!=fingerprint){message->setText(tr("乐谱或声音设置已改变，请重新测量。"));return;}
        if(!result.contains("originalGain"))result["originalGain"]=synti->gain();
        applyScoreMasterGain(owner,proposedGain());revision=owner->state();fingerprint=soundIdentity(owner,!instrumentMode());saveResult();updateResult();
    });
    connect(restore,&QToolButton::clicked,this,[this]{
        preview->setChecked(false);
        if(instrumentMode()){if(instrument()&&result.contains("originalVolume"))setVolume(result.value("originalVolume").toInt());return;}
        if(!owner||!result.contains("originalGain"))return;
        applyScoreMasterGain(owner,result.value("originalGain").toFloat());revision=owner->state();fingerprint=soundIdentity(owner,!instrumentMode());updateResult();
    });
    connect(documentUiState(),&DocumentUiState::scoreChanged,this,[this](Score* score){selectScore(score);});
    connect(&process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus){complete(code);});
    connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){if(error==QProcess::FailedToStart)complete(-1);});
    connect(&process,&QProcess::readyReadStandardError,this,[this]{
        output+=process.readAllStandardError();int end;
        while((end=output.indexOf('\n'))>=0){const auto line=output.left(end);output.remove(0,end+1);
            if(line.startsWith("KUMO_GAIN_PROGRESS="))progress->setValue(qBound(0,int(line.mid(19).toDouble()*100),99));}
    });
    if(seq){
        connect(seq,&Seq::stopped,this,[this]{preview->setChecked(false);updateResult();});
        connect(seq,&Seq::started,this,[this]{if(instrumentMode())preview->setChecked(false);updateResult();});
    }
    if(synti)connect(synti,&MasterSynthesizer::gainChanged,this,[this](float){preview->setChecked(false);if(process.state()==QProcess::NotRunning)updateResult();});
    probeTimer.setInterval(5);probeTimer.setTimerType(Qt::PreciseTimer);
    connect(&probeTimer,&QTimer::timeout,this,[this]{
        if(!seq||!owner||seq->score()!=owner||!instrument()){preview->setChecked(false);return;}
        const auto events=instrumentProbeEvents(instrumentId);
        while(probeEvent<events.size()&&events[probeEvent].at<=probeClock.elapsed())seq->sendEvent(events[probeEvent++].event);
        if(probeClock.elapsed()>=8200)preview->setChecked(false);
    });
    selectScore(mscore?mscore->currentScore():nullptr);
}
AudioCalibrationPanel::~AudioCalibrationPanel()
{
    preview->setChecked(false);disconnect(&process,nullptr,this,nullptr);
    if(process.state()!=QProcess::NotRunning){process.kill();process.waitForFinished(1000);}
}
void AudioCalibrationPanel::selectScore(Score* score)
{
    preview->setChecked(false);
    if(process.state()!=QProcess::NotRunning){cancelled=true;process.kill();}
    owner=score?score->masterScore():nullptr;
    if(scopeInitialized){QSignalBlocker b(scope);scope->setCurrentIndex(DocumentSettings(owner).value("audioCalibration/scope","instrument")=="score"?1:0);}
    result=owner?DocumentSettings(owner).value(resultKey()).toMap():QVariantMap();
    revision=owner?owner->state():ScoreContentState();
    fingerprint=owner&&synti?soundIdentity(owner,!instrumentMode()):QByteArray();
    const auto expected=owner;
    QTimer::singleShot(0,this,[this,expected]{if(owner==expected&&owner&&synti&&!result.contains("soundIdentity"))fingerprint=soundIdentity(owner,!instrumentMode());});
    {QSignalBlocker blocked(target);target->setValue(result.value("targetDb",-6.).toDouble());}
    const bool expanded=owner&&DocumentSettings(owner).value("audioCalibration/expanded",false).toBool();
    {QSignalBlocker blocked(toggle);toggle->setChecked(expanded);}
    contents->setVisible(expanded);toggle->setArrowType(expanded?Qt::DownArrow:Qt::RightArrow);
    loadResult();
}
void AudioCalibrationPanel::saveResult()
{
    if(owner){result["targetDb"]=target->value();if(result.contains("peak"))result["soundIdentity"]=QString::fromLatin1(fingerprint.toHex());DocumentSettings(owner).setValue(resultKey(),result);}
}
float AudioCalibrationPanel::proposedGain()const
{
    const double peak=result.value("peak").toDouble(),gain=result.value("measuredGain").toDouble();
    return peak>0?float(qBound(0.,gain*std::pow(10.,target->value()/20)/peak,10.)):0;
}
void AudioCalibrationPanel::updateResult()
{
    const bool running=process.state()!=QProcess::NotRunning;
    stop->setEnabled(preview->isChecked()||(seq&&seq->isPlaying()));
    measure->setEnabled(owner&&synti&&!running);measurementAction->setCurrentWidget(running?cancel:measure);progress->setVisible(running);
    const bool ready=owner&&synti&&result.contains("peak")&&!running;
    if(instrumentMode()) {
        const auto c=instrument();const bool matched=ready&&soundIdentity(owner,false)==fingerprint&&result.contains("chosenVolume")&&qAbs(result.value("probeTargetDb").toDouble()-target->value())<.01;
        measure->setEnabled(c&&synti&&!running);
        const bool different=matched&&c&&int(c->volume())!=result.value("chosenVolume").toInt();
        apply->setEnabled(different);preview->setEnabled(matched&&seq&&seq->isRunning()&&!seq->isPlaying());
        stop->setEnabled(preview->isChecked());restore->setEnabled(c&&result.contains("originalVolume")&&!running&&int(c->volume())!=result.value("originalVolume").toInt());
        if(running)return;
        if(!c)message->setText(tr("在上方选择一件乐器后，可以校准它的音量。"));
        else if(matched)message->setText(tr("测量时：音量 %1，强奏峰值 %2 dBFS\n建议：音量 %3，实测峰值 %4 dBFS%5\n当前乐器音量：%6")
            .arg(result.value("measuredVolume").toInt()).arg(result.value("peakDb").toDouble(),0,'f',1).arg(result.value("chosenVolume").toInt())
            .arg(20*std::log10(qMax(1e-10,result.value("chosenPeak").toDouble())),0,'f',1)
            .arg(result.value("chosenVolume").toInt()==127?tr(" · 已到音量上限"):QString()).arg(int(c->volume())));
        else message->setText(tr("点“测量乐器”：用当前音色、效果和强奏和弦，找到合适的混音器音量。"));
        return;
    }
    const bool changed=ready&&qAbs(proposedGain()-synti->gain())>1e-6;
    apply->setEnabled(changed);preview->setEnabled(changed||preview->isChecked());restore->setEnabled(owner&&synti&&result.contains("originalGain")&&!running&&qAbs(result.value("originalGain").toFloat()-synti->gain())>1e-6);
    if(running)return;
    if(!owner)message->setText(tr("打开乐谱后，可测量当前音源的全曲输出。"));
    else if(ready){
        const double adjustment=20*std::log10(qMax(1e-8,double(proposedGain()))/qMax(1e-8,result.value("measuredGain").toDouble()));
        const double changeNow=20*std::log10(qMax(1e-8,double(proposedGain()))/qMax(1e-8,double(synti->gain())));
        message->setText(tr("测得峰值 %1 dBFS；建议调节 %2%3 dB\n预计峰值 %4 dBFS · %5").arg(result.value("peakDb").toDouble(),0,'f',1).arg(changeNow>=0?"+":"").arg(changeNow,0,'f',1).arg(result.value("peakDb").toDouble()+adjustment,0,'f',1).arg(preview->isChecked()?tr("正在试听建议音量"):changed?tr("采用后可 Ctrl+Z 撤销"):tr("当前已采用建议增益")));
    } else message->setText(tr("选择目标后点“测量全曲”。测量期间可以继续浏览乐谱。"));
}
void AudioCalibrationPanel::previewChanged(bool on)
{
    if(!synti)return;
    if(instrumentMode()) {
        if(on) {
            if(!instrument()||!seq||!seq->isRunning()||seq->isPlaying()||!result.contains("chosenVolume")||soundIdentity(owner,!instrumentMode())!=fingerprint) {
                QSignalBlocker b(preview);preview->setChecked(false);message->setText(tr("先测量乐器，再停止乐谱播放，即可试听测量乐句。"));return;
            }
            seq->setController(instrumentId,CTRL_VOLUME,result.value("chosenVolume").toInt());probeEvent=0;probeClock.start();probeTimer.start();preview->setText(tr("停止试听"));
        } else {stopProbe();preview->setText(tr("试听测量乐句"));}
        updateResult();return;
    }
    if(on) {
        if(!owner||result.isEmpty()||owner->state()!=revision||soundIdentity(owner,!instrumentMode())!=fingerprint){QSignalBlocker blocked(preview);preview->setChecked(false);message->setText(tr("乐谱或声音设置已改变，请重新测量。"));return;}
        synti->setPreviewGain(proposedGain());
        if(seq&&!seq->isPlaying()&&mscore->currentScoreView())mscore->currentScoreView()->cmd("play");
        preview->setText(tr("切回原音量"));
    } else {
        synti->clearPreviewGain();preview->setText(tr("试听建议"));
    }
    updateResult();
}
QString prepareAudioProbe(Score* owner,const QVariantMap& probe,const QString& renderer,
                          std::unique_ptr<QTemporaryDir>& files,QProcess& process)
{
    const QString cache = KumoAudio::referenceCacheDirectory();
    QDir().mkpath(cache+"/calibration");files.reset(new QTemporaryDir(cache+"/calibration/measure-XXXXXX"));
    if(!files->isValid())return QObject::tr("无法建立测量目录 %1").arg(cache);
    const auto snapshot=files->filePath("score.mscz");
    TemporaryScore copy(owner->masterScore()->clone());
    if(!copy)return QObject::tr("无法准备当前乐谱。");
    // Only this private worker copy needs the resolved, local bank paths.
    // Normal documents keep the portable bank names.
    if(auto fluid=dynamic_cast<FluidS::Fluid*>(synti->synthesizer("Fluid"))) {
        auto state=copy->synthesizerState();
        const auto paths=fluid->activeBankPaths();
        for(auto& g:state)if(g.name()=="Fluid") {
            int index=0;
            for(auto& item:g)if(item.id==0 && index<paths.size())item.data=paths[index++];
        }
        copy->setSynthesizerState(state);
    }
    if(!probe.isEmpty())copy->setMetaTag("kumo.calibration.probe",QString::fromUtf8(QJsonDocument::fromVariant(probe).toJson(QJsonDocument::Compact)));
    QFileInfo snapshotInfo(snapshot);
    if(!copy->saveCompressedFile(snapshotInfo,false))return QObject::tr("无法准备测量用的乐谱副本。");
    const auto profile=files->filePath("settings");QDir().mkpath(profile);
    const auto settingsPath=profile+"/"+QCoreApplication::organizationName()+"/"+QCoreApplication::applicationName()+".ini";
    QDir().mkpath(QFileInfo(settingsPath).absolutePath());
    QSettings settings(settingsPath,QSettings::IniFormat);QSettings current;
    for(const auto& key:current.allKeys())settings.setValue(key,current.value(key));settings.sync();
    auto environment=QProcessEnvironment::systemEnvironment();environment.insert("QT_QPA_PLATFORM","offscreen");environment.insert("KUMO_MCP_AUTOSTART","0");environment.insert("TEMP",files->path());environment.insert("TMP",files->path());process.setProcessEnvironment(environment);
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args){args->flags|=CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS;});
#endif
    process.setProgram(renderer);
    process.setArguments({"-s","-m","-c",profile,"-o",files->filePath("result.gain-peak.json"),snapshot});
    return {};
}
void AudioCalibrationPanel::start()
{
    if(!owner||!synti||process.state()!=QProcess::NotRunning)return;
    preview->setChecked(false);
    if(hasPendingCfxEdits(owner)){message->setText(tr("请先关闭 CFX 音色窗口，待读取当前音色后再测量。"));return;}
    captureScoreMix(owner);saveVstEdits(owner);
    QVariantMap probe;
    if(instrumentMode())probe={{"channel",instrumentId},{"targetDb",target->value()}};
    const auto error=prepareAudioProbe(owner,probe,renderer,files,process);
    if(!error.isEmpty()){message->setText(error);return;}
    jobOwner=owner;jobInstrumentId=instrumentMode()?instrumentId:-1;revision=owner->state();measuredGain=synti->gain();fingerprint=soundIdentity(owner,!instrumentMode());cancelled=false;output.clear();
    result.remove("peak");result.remove("peakDb");
    message->setText(instrumentMode()?tr("正在后台测量当前乐器的强奏输出，并比较混音器音量…"):tr("正在后台测量全曲，包括反复、踏板和效果尾音…"));progress->setValue(0);process.start();updateResult();
}
void AudioCalibrationPanel::complete(int code)
{
    updateResult();
    if(jobOwner!=owner||jobInstrumentId!=(instrumentMode()?instrumentId:-1))return;
    if(cancelled){message->setText(tr("测量已取消。"));return;}
    QFile file(files?files->filePath("result.gain-peak.json"):QString());QVariantMap measured;
    if(file.open(QIODevice::ReadOnly))measured=QJsonDocument::fromJson(file.readAll()).toVariant().toMap();
    if(code||!measured.contains("peak")){message->setText(measured.value("error",tr("测量未完成，请检查音源后重试。退出码：%1").arg(code)).toString());return;}
    if(!owner||owner->state()!=revision||soundIdentity(owner,!instrumentMode())!=fingerprint){message->setText(tr("测量期间乐谱或声音设置已改变，请重新测量。"));return;}
    const auto original=result.value("originalGain"),originalVolume=result.value("originalVolume");result=measured;result["measuredGain"]=measuredGain;
    if(originalVolume.isValid())result["originalVolume"]=originalVolume;
    if(original.isValid())result["originalGain"]=original;saveResult();updateResult();
}

bool AudioCalibrationPanel::instrumentMode() const {return scope->currentData()=="instrument";}
QString AudioCalibrationPanel::resultKey() const {return instrumentMode()?QString("audioCalibration/instrument/%1").arg(instrumentId):QString("audioCalibration/result");}
Channel* AudioCalibrationPanel::instrument() const {
    if(owner)for(auto& mapping:owner->masterScore()->midiMapping())if(mapping.articulation()->channel()==instrumentId)return mapping.articulation();
    return nullptr;
}
void AudioCalibrationPanel::setInstrument(int channel,const QString& name) {
    if(instrumentId==channel&&instrumentName==name&&scopeInitialized){updateVolume();if(process.state()==QProcess::NotRunning)updateResult();return;}
    preview->setChecked(false);if(process.state()!=QProcess::NotRunning){cancelled=true;process.kill();}
    instrumentId=channel;instrumentName=name;scope->setVisible(channel>=0);
    if(!scopeInitialized){QSignalBlocker b(scope);scope->setCurrentIndex(DocumentSettings(owner).value("audioCalibration/scope","instrument")=="score"?1:0);scopeInitialized=true;}
    loadResult();
}
void AudioCalibrationPanel::loadResult() {
    result=owner?DocumentSettings(owner).value(resultKey()).toMap():QVariantMap();
    revision=owner?owner->state():ScoreContentState();fingerprint=owner&&synti?soundIdentity(owner,!instrumentMode()):QByteArray();
    {QSignalBlocker b(target);target->setValue(result.value("targetDb",-6.).toDouble());}
    explanation->setText(instrumentMode()?tr("测量 %1 的当前音色和效果，用强奏和弦检查输出，再调整这件乐器的混音器音量。").arg(instrumentName)
        :tr("按当前音源和混音测量全曲，调整总输出，为最响处留出余量。"));
    volumeRow->setVisible(instrumentMode());measure->setText(instrumentMode()?tr("测量乐器"):tr("测量全曲"));
    preview->setText(instrumentMode()?tr("试听测量乐句"):tr("试听建议"));
    apply->setToolTip(instrumentMode()?tr("采用建议的乐器音量；一次操作可 Ctrl+Z 撤销，Ctrl+S 随谱保存。"):tr("采用建议总增益，Ctrl+S 随谱保存。"));
    stop->setToolTip(instrumentMode()?tr("停止测量乐句，恢复当前乐器音量。"):tr("停止乐谱试听，回到已采用的总音量。"));
    restore->setToolTip(instrumentMode()?tr("恢复这件乐器第一次采用校准前的音量。"):tr("恢复这份谱第一次采用校准前的总音量。"));
    if(result.contains("soundIdentity"))fingerprint=QByteArray::fromHex(result.value("soundIdentity").toByteArray());
    updateVolume();updateResult();
}
void AudioCalibrationPanel::updateVolume() {
    const auto c=instrument();volumeRow->setEnabled(c);
    if(c&&!volumeSlider->isSliderDown()&&!volumeValue->hasFocus()){QSignalBlocker a(volumeSlider),b(volumeValue);volumeSlider->setValue(int(c->volume()));volumeValue->setValue(int(c->volume()));}
}
void AudioCalibrationPanel::setVolume(int value) {
    if(!instrument()||int(instrument()->volume())==value)return;
    preview->setChecked(false);applyScoreInstrumentVolume(owner,instrumentId,value);revision=owner->state();fingerprint=soundIdentity(owner,!instrumentMode());updateVolume();updateResult();
}
void AudioCalibrationPanel::stopProbe() {
    if(!probeTimer.isActive())return;probeTimer.stop();
    if(!seq||!owner||seq->score()!=owner)return;
    for(const auto& event:instrumentProbeEvents(instrumentId))if(event.event.type()==ME_NOTEON&&event.event.velo()==0)seq->sendEvent(event.event);
    seq->setController(instrumentId,CTRL_SUSTAIN,0);
    if(auto c=instrument())seq->setController(instrumentId,CTRL_VOLUME,int(c->volume()));
}
}

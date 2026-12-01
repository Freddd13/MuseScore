// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include "instrumentprobe.h"
#include "vstpanel.h"
#include "mscore/musescore.h"
#include "audio/midi/msynthesizer.h"
#include "libmscore/instrument.h"
#include "libmscore/score.h"
#include <QJsonDocument>
#include <QSaveFile>
#include <QMap>
#include <array>
#include <cmath>
#include <memory>
namespace Ms {
QVector<InstrumentProbeEvent> instrumentProbeEvents(int channel)
{
    const QVector<QVector<int>> chords{
        {36,48,55,60,64,67,72,79}, {45,52,57,60,64,69,76,81},
        {24,36,43,48,55,60,64,67}, {60,64,67,72,76,79,84,88}};
    QVector<InstrumentProbeEvent> result;
    for(int n=0;n<chords.size();++n) {
        const int start=n*2000;
        result.append({start,NPlayEvent(ME_CONTROLLER,channel,CTRL_SUSTAIN,127)});
        for(int pitch:chords[n])result.append({start,NPlayEvent(ME_NOTEON,channel,pitch,127)});
        for(int pitch:chords[n])result.append({start+650,NPlayEvent(ME_NOTEON,channel,pitch,0)});
        result.append({start+1050,NPlayEvent(ME_CONTROLLER,channel,CTRL_SUSTAIN,0)});
    }
    return result;
}
bool writeInstrumentProbe(Score* score,const QString& output,int channelId,double targetDb)
{
    QVariantMap result;
    const auto master=score?score->masterScore():nullptr;
    const Channel* channel=nullptr;
    if(master)for(const auto& mapping:master->midiMapping())
        if(mapping.articulation()->channel()==channelId)channel=mapping.articulation();
    const auto write=[&] {
        QSaveFile file(output);if(!file.open(QIODevice::WriteOnly))return false;
        file.write(QJsonDocument::fromVariant(result).toJson(QJsonDocument::Compact));
        return file.commit()&&!result.contains("error");
    };
    if(!channel){result["error"]=QObject::tr("这件乐器已经改变，请重新选择后测量。");return write();}
    std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory(true));
    synth->init();constexpr int rate=44100;synth->setSampleRate(rate);
    prepareVstForScore(synth.get(),score);
    if(!synth->setState(localSourceState(score,master->synthesizerState()))) {
        result["error"]=QObject::tr("音源或效果尚未准备好，请检查后重新测量。");return write();
    }
    routeVstChannels(synth.get(),score);
    const unsigned engine=synth->index(channel->synti());
    for(auto event:channel->initList())if(event.type()!=ME_INVALID) {
        event.setChannel(channelId);synth->play(event,engine);
    }
    const auto events=instrumentProbeEvents(channelId);
    const int endFrame=rate*10+qMax(0,synth->processingLatency());
    std::array<float,1024> buffer{};QMap<int,double> measured;bool finite=true;
    const auto measure=[&](int volume) {
        if(measured.contains(volume))return measured.value(volume);
        synth->allSoundsOff(channelId);
        synth->play(NPlayEvent(ME_CONTROLLER,channelId,CTRL_SUSTAIN,0),engine);
        // Let any effect tail from the preceding pass finish before probing.
        for(int at=0;at<rate*2;at+=512) {buffer.fill(0);synth->process(512,buffer.data());}
        synth->play(NPlayEvent(ME_CONTROLLER,channelId,CTRL_VOLUME,volume),engine);
        int next=0;double peak=0;
        for(int frame=0;frame<endFrame;) {
            while(next<events.size()&&qint64(events[next].at)*rate/1000<=frame)
                synth->play(events[next++].event,engine);
            int count=qMin(512,endFrame-frame);
            if(next<events.size())count=qMin(count,int(qint64(events[next].at)*rate/1000-frame));
            if(count<=0)continue;
            buffer.fill(0);synth->setPlaybackContext(frame,double(frame)*2/rate,120,true);
            synth->process(unsigned(count),buffer.data());
            for(int i=0;i<count*2;++i) {
                if(std::isfinite(buffer[i]))peak=qMax(peak,double(std::abs(buffer[i])));
                else finite=false;
            }
            frame+=count;
        }
        measured.insert(volume,peak);
        fprintf(stderr,"KUMO_GAIN_PROGRESS=%.4f\n",qMin(.97,measured.size()/10.));fflush(stderr);
        return peak;
    };
    const int current=qBound(0,int(channel->volume()),127);
    const double currentPeak=measure(current),limit=std::pow(10.,qBound(-24.,targetDb,0.)/20.);
    int low=0,high=127;
    while(low<high) {
        const int middle=(low+high+1)/2;
        if(measure(middle)<=limit)low=middle;else high=middle-1;
    }
    const double chosenPeak=measure(low);
    if(!finite)result["error"]=QObject::tr("音源或效果输出异常，请先检查效果参数。");
    else if(currentPeak<=1e-8&&chosenPeak<=1e-8)result["error"]=QObject::tr("没有测到乐器声音，请检查音色和输出。");
    else if(chosenPeak>limit*1.001)result["error"]=QObject::tr("这个音源没有响应混音器音量，请先检查音源的 MIDI 音量设置。");
    else {
        QVariantList curve;for(auto i=measured.cbegin();i!=measured.cend();++i)
            curve.append(QVariantMap{{"volume",i.key()},{"peak",i.value()}});
        result={{"peak",currentPeak},{"peakDb",20*std::log10(qMax(1e-10,currentPeak))},
                {"chosenVolume",low},{"chosenPeak",chosenPeak},{"measuredVolume",current},
                {"probeTargetDb",targetDb},{"curve",curve},{"probeVersion",1},{"seconds",8}};
    }
    return write();
}
}

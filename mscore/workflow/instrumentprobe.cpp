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
bool writeInstrumentProbe(Score* score,const QString& output,int channelId,double targetDb,bool touch)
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
    if(touch) {
        // Start each new register at soft velocity, after damping the previous
        // release. Use a short RMS window and a normalized first difference
        // as a relative brightness measure, not the peak used by the mixer.
        const int pitches[]={24,33,43,52,60,67,76,88,100};
        const int steps[]={8,16,26,36,46,56,68,80,92,104,116,127};
        const int latency=qMax(0,synth->processingLatency());
        std::array<float,1024> audio{};
        int processed=0,progress=0;
        auto render=[&](int frames, auto sample) {
            for(int offset=0;offset<frames;) {
                int n=qMin(512,frames-offset);
                audio.fill(0);
                synth->setPlaybackContext(processed,2.*processed/rate,120,true);
                synth->process(n,audio.data());
                for(int i=0;i<n;++i) sample(audio[2*i],audio[2*i+1]);
                processed+=n;offset+=n;
            }
        };
        const auto skip=[](float,float){};
        auto send=[&](int key,int velocity) {synth->play(NPlayEvent(ME_NOTEON,channelId,key,velocity),engine);};
        synth->play(NPlayEvent(ME_CONTROLLER,channelId,CTRL_SUSTAIN,0),engine);
        render(rate/2,skip);
        QVariantList rows;
        int audible=0;
        for(int key:pitches) {
            QVariantList samples;
            render(rate,skip);
            for(int velocity:steps) {
                double energy=0,edge=0,peak=0;
                double lastL=0,lastR=0;
                const int length=rate/3;
                send(key,velocity);
                render(latency,skip);
                render(length,[&](double l,double r){
                    energy+=l*l+r*r;
                    edge+=(l-lastL)*(l-lastL)+(r-lastR)*(r-lastR);
                    lastL=l;lastR=r;peak=qMax(peak,qMax(std::abs(l),std::abs(r)));
                });
                send(key,0);
                if(!std::isfinite(energy)||!std::isfinite(edge)) {
                    result["error"]=QObject::tr("音源输出异常。请检查音源与效果后重试。");return write();
                }
                const double db=10.*std::log10(qMax(1.e-12,energy/(2*length)));
                if(db>-90)++audible;
                samples.append(QVariantMap{{"velocity",velocity},{"dB",db},{"peak",peak},
                    {"brightness",qMin(1.,std::sqrt(edge/qMax(1.e-14,energy))*.5)}});
                render(rate/3,skip);
                synth->allSoundsOff(channelId);
                fprintf(stderr,"KUMO_TOUCH=%d\n",++progress);fflush(stderr);
            }
            rows.append(QVariantMap{{"pitch",key},{"points",samples}});
        }
        if(audible<36)result["error"]=QObject::tr("有效采样太少。请确认当前音源可发声，混音器音量大于零。");
        else {result["rows"]=rows;result["samples"]=progress;result["rate"]=rate;}
        return write();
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

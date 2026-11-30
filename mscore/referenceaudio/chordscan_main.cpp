// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
// Chordino: Matthias Mauch and Queen Mary University of London, GPL-2.0-or-later.
#include "audioreader.h"
#include "vendor/chordino/Chordino.h"
#include "vendor/kissfft/kiss_fftr.h"
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QJsonDocument>
#include <QVariantMap>
#include <QFile>
#include <cmath>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include <memory>

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);
    QCommandLineParser parser;
    parser.addOptions({{{"f","from"},"Start in milliseconds","ms","0"},
                       {{"u","until"},"End in milliseconds; zero means the whole recording","ms","0"}});
    parser.addPositionalArgument("audio","Local audio file");parser.process(app);
    QString error;
    QVariantMap result;
    const auto fail=[&](const QString& message){result={{"error",message}};};
    KumoAudio::Reader reader;
    if(parser.positionalArguments().size()!=1 || !reader.open(parser.positionalArguments().value(0),&error))
        fail(error.isEmpty()?QStringLiteral("请选择可读取的音频文件。"):error);
    else {
        const int rate=reader.rate(),channels=reader.channels();
        const double duration=double(reader.frames())*1000/rate;
        const double from=qBound(0.,parser.value("from").toDouble(),duration);
        const double until=parser.value("until").toDouble()>from?qMin(duration,parser.value("until").toDouble()):duration;
        Chordino plugin{float(rate)};
        const auto outputs=plugin.getOutputDescriptors();
        int chordOutput=-1;for(size_t i=0;i<outputs.size();++i)if(outputs[i].identifier=="simplechord")chordOutput=int(i);
        const int block=int(plugin.getPreferredBlockSize()),hop=int(plugin.getPreferredStepSize());
        if(!plugin.initialise(1,hop,block))fail(QStringLiteral("无法准备和弦识别。"));
        else {
            std::unique_ptr<kiss_fftr_state,decltype(&free)> fft(kiss_fftr_alloc(block,0,nullptr,nullptr),&free);
            std::vector<float> window(block),samples(size_t(block)*channels),mono(block),frequency(block+2);
            std::vector<kiss_fft_cpx> transformed(block/2+1);
            for(int i=0;i<block;++i)window[i]=float(.5-.5*std::cos(2*3.14159265358979323846*i/block));
            const qint64 first=qMax<qint64>(0,qRound64((from-2000)*rate/1000.));
            const qint64 last=qMin(reader.frames(),qRound64((until+2000)*rate/1000.));
            for(qint64 centre=first;centre<last;centre+=hop) {
                std::fill(mono.begin(),mono.end(),0.f);
                const qint64 begin=centre-block/2,readAt=qMax<qint64>(0,begin);
                const int offset=int(readAt-begin);
                reader.seek(readAt);
                const int count=int(reader.read(samples.data(),block-offset));
                for(int i=0;i<count;++i)for(int channel=0;channel<channels;++channel)
                    mono[i+offset]+=samples[size_t(i)*channels+channel]/channels;
                for(int i=0;i<block;++i)mono[i]*=window[i];
                kiss_fftr(fft.get(),mono.data(),transformed.data());
                for(int i=0;i<=block/2;++i){frequency[2*i]=transformed[i].r;frequency[2*i+1]=transformed[i].i;}
                const float* input=frequency.data();
                plugin.process(&input,Vamp::RealTime::frame2RealTime(centre,rate));
                if((centre-first)/hop%25==0){fprintf(stderr,"KUMO_CHORD_PROGRESS=%d\n",int(70.*(centre-first)/qMax<qint64>(1,last-first)));fflush(stderr);}
            }
            fprintf(stderr,"KUMO_CHORD_PROGRESS=80\n");fflush(stderr);
            const auto features=plugin.getRemainingFeatures();
            QVariantList events;
            const auto found=features.find(chordOutput);
            if(found!=features.end()) {
                const auto& chords=found->second;
                for(size_t i=0;i<chords.size();++i) {
                    const double start=chords[i].timestamp.sec*1000.+chords[i].timestamp.nsec/1e6;
                    const double end=i+1<chords.size()?chords[i+1].timestamp.sec*1000.+chords[i+1].timestamp.nsec/1e6:duration;
                    if(end<=from||start>=until||end<=start)continue;
                    events.append(QVariantMap{{"from",qMax(from,start)},{"until",qMin(until,end)},
                                               {"label",QString::fromStdString(chords[i].label)}});
                }
            }
            result={{"engine","Chordino"},{"version",1},{"from",from},{"until",until},{"items",events}};
        }
    }
    const auto json=QJsonDocument::fromVariant(result).toJson(QJsonDocument::Compact);
    fwrite(json.constData(),1,size_t(json.size()),stdout);fflush(stdout);
    return result.contains("error")?1:0;
}

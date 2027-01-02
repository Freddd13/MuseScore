// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include <array>
#include "spectrum.h"
#include "audioreader.h"
#include <QObject>
#include "vendor/kissfft/kiss_fftr.h"
#include <QFileInfo>
#include <QDateTime>
#include <QCryptographicHash>
#include <QDataStream>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace KumoAudio {
QString spectrumKey(const SpectrumRequest &r) {
    const QFileInfo file(r.path);
    QByteArray values;
    QDataStream stream(&values, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_5_9);
    stream << quint32(5) << file.absoluteFilePath() << file.size() << file.lastModified().toMSecsSinceEpoch()
           << r.fromMs << r.untilMs << r.columns << r.rows << r.fftSize << r.lowPitch << r.highPitch
           << r.tuning;
    return QString::fromLatin1(QCryptographicHash::hash(values, QCryptographicHash::Sha256).toHex());
}

QString validateSpectrumRequest(const SpectrumRequest &r) {
    if (!std::isfinite(r.fromMs) || !std::isfinite(r.untilMs) || r.fromMs < 0 || r.untilMs > 1e12 || r.untilMs <= r.fromMs ||
        r.untilMs - r.fromMs > 86400000 || r.columns < 1 || r.columns > 1024 || r.rows < 1 || r.rows > 1024 ||
        (r.fftSize != 4096 && r.fftSize != 16384 && r.fftSize != 32768) || !std::isfinite(r.lowPitch) ||
        !std::isfinite(r.highPitch) || r.lowPitch < 0 || r.highPitch > 128 || r.highPitch <= r.lowPitch ||
        !std::isfinite(r.tuning) || r.tuning < 400 || r.tuning > 480) {
        return QObject::tr("频谱参数超出可用范围。请恢复显示预设后重试。");
    }
    return {};
}

namespace {
// Each band shares the same sample centre. Work at a lower frame rate
// only in the bass, where the window is much longer than one time pixel.
class PitchBand {
    using Plan = std::unique_ptr<kiss_fftr_state,decltype(&free)>;
    int size, stride, previous=-1;
    double lower, upper, normalizer=0.;
    Plan fft;
    std::vector<float> window, input;
    std::vector<kiss_fft_cpx> bins;
    QVector<double> energy, levels;
public:
    PitchBand(int n, int hop, double from, double until, int rows)
        : size(n),stride(hop),lower(from),upper(until),
          fft(kiss_fftr_alloc(n,0,nullptr,nullptr),&free), window(n),input(n),
          bins(n/2+1),energy(n/2+1),levels(rows) {
        double sum=0;
        for (int i=0;i<n;++i) {
            // Four-term Blackman-Harris. Normalize coherent gain per band.
            const double a=2.*3.14159265358979323846*i/(n-1);
            window[i]=float(.35875-.48829*std::cos(a)+.14128*std::cos(2*a)-.01168*std::cos(3*a));
            sum+=window[i];
        }
        normalizer=4./(sum*sum);
    }
    bool valid()const {return bool(fft);}
    void analyze(const std::vector<float>& samples,int channels,const SpectrumRequest& r,
                 SpectrumTile& tile,int x,bool final,const std::atomic_bool& cancel) {
        if (!final && previous>=0 && x-previous<stride) return;
        const double hz=double(tile.sampleRate)/size;
        const int first=qMax(1,int(lower/hz)-1),last=qMin(size/2-1,int(std::ceil(upper/hz))+1);
        if (last<first)return;
        const int start=qMax(0,first-9),end=qMin(size/2,last+9);
        std::fill(energy.begin()+start,energy.begin()+end+1,0.);
        const int offset=(int(samples.size())/channels-size)/2*channels;
        const double scale=normalizer/channels;
        for (int c=0;c<channels;++c) {
            if (cancel) return;
            const float* center=samples.data()+offset+c;
            for(int j=0;j<size;++j)input[j]=center[j*channels]*window[j];
            kiss_fftr(fft.get(),input.data(),bins.data());
            // Keep stereo channels independent, including phase-inverted sources.
            for(int j=start;j<=end;++j)
                energy[j]+=(double(bins[j].r)*bins[j].r+double(bins[j].i)*bins[j].i)*scale;
        }
        const int rows=r.rows;
        const double pixels=rows/(r.highPitch-r.lowPitch);
        const double spread=qMax(1.15,pixels*.18);
        levels.fill(0.);
        auto db=[&](int j){return 10.*std::log10(qMax(1.e-14,energy[j]));};
        for(int j=first;j<=last;++j) {
            if (energy[j]<3.e-9 || energy[j]<energy[j-1] || energy[j]<=energy[j+1])continue;
            const double left=db(j-1),middle=db(j),right=db(j+1);
            const double delta=qBound(-.5,.5*(left-right)/qMin(-1.e-6,left-2*middle+right),.5);
            const double frequency=(j+delta)*hz;
            if (frequency<lower || frequency>=upper) continue;
            const double y=(r.highPitch-69.-12.*std::log2(frequency/r.tuning))*pixels-.5;
            if(y<-2*spread || y>=rows+2*spread)continue;
            // Median outside the central lobe is a local estimate of diffuse
            // energy. Limit subtraction so a quiet inner part remains recoverable.
            std::array<double,8> floor;
            for(int i=0;i<4;++i) {
                floor[i]=energy[qMax(start,j-5-i)];
                floor[4+i]=energy[qMin(end,j+5+i)];
            }
            std::nth_element(floor.begin(),floor.begin()+3,floor.end());
            const double prominence=middle-10.*std::log10(qMax(1.e-14,floor[3]));
            const double level=middle-.25*(left-right)*delta-qBound(0.,(18.-prominence)*.8,13.);
            const int a=qMax(0,int(y-2.6*spread)),b=qMin(rows-1,int(y+2.6*spread));
            for(int row=a;row<=b;++row) {
                const double distance=(row-y)/spread;
                levels[row]=qMax(levels[row],level+85.-15.*distance*distance);
            }
        }
        for(int row=0;row<rows;++row) {
            const int brightness=qBound(0,qRound(levels[row]*255./85.),255);
            auto data=tile.image.scanLine(row);
            if (previous>=0 && x>previous+1) {
                const int prior=data[previous];
                for (int i=previous+1;i<x;++i)
                    data[i]=uchar(qMax(int(data[i]),prior+(brightness-prior)*(i-previous)/(x-previous)));
            }
            data[x]=uchar(qMax(int(data[x]),brightness));
        }
        previous=x;
    }
};
} // namespace

SpectrumTile spectrum(const SpectrumRequest &r, const std::atomic_bool &cancel) {
    SpectrumTile tile;
    tile.fromMs = r.fromMs;
    tile.untilMs = r.untilMs;
    tile.lowPitch = r.lowPitch;
    tile.highPitch = r.highPitch;
    tile.error = validateSpectrumRequest(r);
    if (!tile.error.isEmpty()) return tile;
    if (cancel)
        return tile;
    Reader reader;
    if (!reader.open(r.path, &tile.error, &cancel)) {
        if (tile.error.isEmpty() && !cancel)
            tile.error = QObject::tr("无法读取音频：%1").arg(r.path);
        return tile;
    }
    const int rate=reader.rate(),channels=reader.channels();
    tile.sampleRate=rate;
    tile.durationMs=double(reader.frames())*1000./rate;
    const int preset=r.fftSize==4096?16384:r.fftSize==32768?65536:32768;
    const int n=rate<32000 ? preset/2 : (rate>64000 ? qMin(131072,preset*2) : preset);
    const double msPerColumn=(r.untilMs-r.fromMs)/r.columns;
    const int hop=qBound(1,int(50./qMax(1.,msPerColumn)),5);
    PitchBand bass(n,hop,0,155.,r.rows);
    PitchBand mid(n/4,1,145.,730.,r.rows);
    PitchBand treble(n/16,1,680.,rate/2.,r.rows);
    if(!bass.valid() || !mid.valid() || !treble.valid()){
        tile.error=QObject::tr("频谱计算内存不足。");
        return tile;
    }
    std::vector<float> samples(size_t(n)*channels,0);
    tile.image = QImage(r.columns, r.rows, QImage::Format_Grayscale8);
    tile.image.fill(0);
    qint64 buffered = -1;
    for (int x = 0; x < r.columns && !cancel; ++x) {
        const double ms = r.fromMs + (x + .5) / r.columns * (r.untilMs - r.fromMs);
        // The last fixed-size block may end in the middle of a column.
        // Leave the remaining pixels silent without seeking past the recording.
        if (ms >= tile.durationMs)
            break;
        const qint64 wanted = qint64(std::llround(ms * rate / 1000.)) - n / 2;
        // Reuse the overlap. A pan/zoom request never decodes an entire file into memory.
        const qint64 advance = wanted - buffered;
        int retained = 0;
        if (buffered >= 0 && advance >= 0 && advance < n) {
            retained = n - int(advance);
            std::move(samples.begin() + size_t(advance) * channels, samples.end(), samples.begin());
        } else {
            if (!reader.seek(qBound<qint64>(0, wanted, reader.frames()))) {
                tile.error = QObject::tr("无法定位音频的这一段。");
                tile.image = QImage();
                return tile;
            }
            retained = int(qMin<qint64>(n, qMax<qint64>(0, -wanted)));
            std::fill(samples.begin(), samples.begin() + size_t(retained) * channels, 0);
        }
        const auto count = reader.read(samples.data() + size_t(retained) * channels, n - retained);
        std::fill(samples.begin() + size_t(retained + count) * channels, samples.end(), 0);
        buffered = wanted;
        const bool last=x+1==r.columns || ms+msPerColumn>=tile.durationMs;
        bass.analyze(samples,channels,r,tile,x,last,cancel);
        mid.analyze(samples,channels,r,tile,x,last,cancel);
        treble.analyze(samples,channels,r,tile,x,last,cancel);
    }
    if (cancel)
        tile.image = QImage();
    return tile;
}
// Harmonic-weighted peak support guides optional display attenuation. Raw blocks
// remain unchanged; the user can mix the result with the measured spectrum.
QImage emphasizeFundamental(const SpectrumTile& tile,double mix,const std::atomic_bool& cancel){
    if(tile.image.isNull()||!std::isfinite(mix)||mix<=0)return tile.image;
    mix=qBound(0.,mix,1.);const auto& raw=tile.image;QImage result=raw.copy();
    QVector<double> amplitude(raw.height()),support(raw.height());
    QVector<int> offsets;for(int h=1;h<=8;++h)offsets.append(qRound(12.*std::log2(h)*raw.height()/(tile.highPitch-tile.lowPitch)));
    double levels[256];for(int i=0;i<256;++i)levels[i]=std::pow(10.,(i/255.*85.-85.)/20.);
    for(int x=0;x<raw.width()&&!cancel;++x){
        double maximum=0;
        for(int y=0;y<raw.height();++y){amplitude[y]=levels[raw.constScanLine(y)[x]];maximum=qMax(maximum,amplitude[y]);}
        auto peak=[&](int at){double v=0;for(int dy=-1;dy<=1;++dy)if(at+dy>=0&&at+dy<amplitude.size())v=qMax(v,amplitude[at+dy]);return v;};
        for(int y=0;y<raw.height();++y){double value=0,weight=1;for(int h=0;h<offsets.size();++h){value+=peak(y-offsets[h])*weight;weight*=.8;}support[y]=value;}
        for(int y=0;y<raw.height();++y){
            double reduction=0;
            for(int h=1;h<offsets.size();++h){const int below=y+offsets[h];if(below>=amplitude.size())break;
                if(peak(below)<maximum*.01||peak(below)<amplitude[y]*.15)continue;
                reduction=qMax(reduction,qBound(0.,(support[below]/qMax(1e-7,support[y])-1.)*.5,.9));
            }
            const double db=20.*std::log10(qMax(1e-8,amplitude[y]*(1-mix*reduction)));
            result.scanLine(y)[x]=uchar(qBound(0,qRound((db+85.)/85.*255.),255));
        }
    }
    return cancel?QImage():result;
}
} // namespace KumoAudio

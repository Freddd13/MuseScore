// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include <QPainter>
#include "spectrumsession.h"
#include "spectrumprojection.h"
#include "tempoestimate.h"
#include "referencecache.h"
#include <QThread>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QSaveFile>
#include <QBuffer>
#include <QFileInfo>
#include <QDataStream>
#include <QDateTime>
#include <QUrl>
#include <QElapsedTimer>
#include <QtConcurrent>
#include <QMutexLocker>
#include <cmath>
#include <algorithm>

namespace {
QString cachePath(const QString &directory, const QString &key) {
    return QDir(directory).filePath(key + ".kspec");
}
bool readCache(const QString &path, KumoAudio::SpectrumTile *tile) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024)
        return false;
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_5_9);
    quint32 magic = 0;
    stream >> magic;
    if (magic != 0x4b535031)
        return false;
    stream >> tile->fromMs >> tile->untilMs >> tile->durationMs >> tile->lowPitch >> tile->highPitch >>
        tile->sampleRate;
    QByteArray png;
    stream >> png;
    if (stream.status() != QDataStream::Ok)
        return false;
    tile->image = QImage::fromData(png, "PNG");
    return !tile->image.isNull() && tile->image.width() <= 1024 && tile->image.height() <= 1024;
}
void writeCache(const QString &directory, const QString &key, const KumoAudio::SpectrumTile &tile,
                int limitMiB) {
    if (!limitMiB || tile.image.isNull() || !QDir().mkpath(directory))
        return;
    QSaveFile file(cachePath(directory, key));
    if (!file.open(QIODevice::WriteOnly))
        return;
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    tile.image.save(&buffer, "PNG");
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_5_9);
    stream << quint32(0x4b535031) << tile.fromMs << tile.untilMs << tile.durationMs << tile.lowPitch
           << tile.highPitch << tile.sampleRate << png;
    if (stream.status() != QDataStream::Ok || !file.commit())
        return;
    KumoAudio::pruneReferenceCache(QFileInfo(directory).absolutePath(),
                                   qint64(limitMiB) * 1024 * 1024);
}
} // namespace

ReferenceSpectrumSession::ReferenceSpectrumSession(QObject *parent) : QObject(parent), _memory(128 * 1024) {
    _pool.setMaxThreadCount(1);_trackPool.setMaxThreadCount(1);_tempoPool.setMaxThreadCount(1);
    QSettings settings;
    _directory = QDir(KumoAudio::referenceCacheDirectory())
                     .filePath("kumo-spectrum-v1");
    _memory.setMaxCost(qBound(8, settings.value("spectrum/memoryMiB", 128).toInt(), 1024) * 1024);
    _limitKiB = _memory.maxCost();
    _diskMiB = qBound(0, settings.value("spectrum/diskMiB", 1024).toInt(), 16384);
    _status = tr("选择原曲音轨后查看频谱。");
}
ReferenceSpectrumSession::~ReferenceSpectrumSession() {
    if (_cancel)
        *_cancel = true;
    if(_tempoCancel)*_tempoCancel=true;
    if (_trackCancel) *_trackCancel = true;
    _trackPool.waitForDone();
    _pool.waitForDone();_tempoPool.waitForDone();
}
void ReferenceSpectrumSession::cancel() {
    ++_generation;++_tempoGeneration;if(_tempoCancel)*_tempoCancel=true;
    if(_tempoBusy){_tempoBusy=false;emit tempoStateChanged();}
    _pending.clear();
    releaseTrack();
    if (_cancel)
        *_cancel = true;
    _status=tr("频谱分析已停止，已有结果保留。");
    emit changed();
}
QVariantMap ReferenceSpectrumSession::info() const {
    return {{"sourcePath", _publishedPath},   {"from", _tile.fromMs},
            {"until", _tile.untilMs},         {"duration", _tile.durationMs},
            {"lowPitch", _tile.lowPitch},     {"highPitch", _tile.highPitch},
            {"sampleRate", _tile.sampleRate}, {"computeMilliseconds", _elapsedMs},
            {"workerMilliseconds",_workerMs},{"computedBlocks",_computedBlocks},{"cachedBlocks",_cachedBlocks},{"requestedBlocks",_requestedBlocks},{"blockMs",4000},{"canonicalRows",1024},{"preparedBlocks",_preparedBlocks},{"totalBlocks",_totalBlocks},{"backgroundComputed",_backgroundComputed},{"backgroundBusy",_backgroundBusy}};
}
QVariantMap ReferenceSpectrumSession::cacheOptions() const {
    QMutexLocker lock(&_memoryMutex);
    return {{"directory", QFileInfo(_directory).absolutePath()},
            {"memoryMiB", _limitKiB / 1024},
            {"diskMiB", _diskMiB},
            {"usedMemoryKiB", _memory.totalCost()+_overviewKiB}, {"overviewKiB",_overviewKiB}};
}
void ReferenceSpectrumSession::setCacheOptions(const QString &directory, int memoryMiB, int diskMiB) {
    cancel();
    QSettings s;
    s.setValue("spectrum/cacheDirectory", directory);
    _directory = QDir(KumoAudio::referenceCacheDirectory(directory)).filePath("kumo-spectrum-v1");
    {QMutexLocker lock(&_memoryMutex);
    _limitKiB = qBound(8, memoryMiB, 1024) * 1024;
    _memory.setMaxCost(_limitKiB);}
    _diskMiB = qBound(0, diskMiB, 16384);
    s.setValue("spectrum/memoryMiB", _limitKiB / 1024);
    s.setValue("spectrum/diskMiB", _diskMiB);
    emit cacheOptionsChanged();
}
void ReferenceSpectrumSession::request(const QVariantMap &values) {
    ++_generation;
    if(_cancel)*_cancel=true;
    if (_busy) {
        if (_cancel)
            *_cancel = true;
        _pending = values;
        return;
    }
    begin(values);
}
void ReferenceSpectrumSession::begin(const QVariantMap& values) {
    KumoAudio::SpectrumRequest r;
    const auto path=values.value("path").toString();
    r.path=QUrl(path).isLocalFile()?QUrl(path).toLocalFile():path;
    r.fromMs=values.value("from",0).toDouble();r.untilMs=values.value("until",8000).toDouble();
    r.columns=values.value("columns",512).toInt();r.rows=values.value("rows",352).toInt();
    r.fftSize=values.value("fftSize",16384).toInt();
    r.lowPitch=values.value("lowPitch",20.5).toDouble();r.highPitch=values.value("highPitch",108.5).toDouble();
    r.tuning=values.value("tuning",440).toDouble();
    const auto issue=KumoAudio::validateSpectrumRequest(r);
    if(!issue.isEmpty()) {releaseTrack();_tile={};_tile.error=issue;_publishedPath=r.path;_status=issue;emit changed();return;}
    const bool refresh=values.value("refresh",false).toBool();
    const bool preload=values.value("preload",false).toBool();
    const auto key=preload ? KumoAudio::spectrumKey(KumoAudio::spectrumBlock(r,0)) : QString();
    if (refresh || key != _trackKey) {
        releaseTrack();
        _trackKey = key;
    }
    _busy=true;
    _status=tr("正在准备这一段的频谱…");emit changed();
    _cancel=std::make_shared<std::atomic_bool>(false);
    const auto cancelled=_cancel;const auto version=_generation;const auto directory=_directory;
    const int diskMiB=_diskMiB;
    const double fundamentalMix=qBound(0.,values.value("fundamentalMix",0.).toDouble(),1.);
    QtConcurrent::run(&_pool,[this,r,version,cancelled,directory,diskMiB,refresh,preload,fundamentalMix] {
        QThread::currentThread()->setPriority(QThread::LowPriority);
        QElapsedTimer clock;clock.start();
        constexpr double blockMs=4000.;
        const int first=int(std::floor(r.fromMs/blockMs));
        int last=int(std::ceil(r.untilMs/blockMs))-1;
        int count=last-first+1;
        KumoAudio::SpectrumTile tile;tile.fromMs=r.fromMs;tile.untilMs=r.untilMs;tile.lowPitch=r.lowPitch;tile.highPitch=r.highPitch;
        tile.image=QImage(r.columns,r.rows,QImage::Format_Grayscale8);tile.image.fill(0);
        int computed=0,cached=0,completed=0;
        for(int index=first;index<=last && !*cancelled;++index) {
            bool found=false;auto block=fetch(KumoAudio::spectrumBlock(r,index),directory,diskMiB,refresh,found,*cancelled);
            if(*cancelled)break;
            if(!block.error.isEmpty()){tile.error=block.error;break;}
            if(block.image.isNull()){tile.error=tr("这一段的频谱尚未生成，请重新分析。");break;}
            tile.durationMs=block.durationMs;tile.sampleRate=block.sampleRate;
            if (index == first) {
                // The score timeline may extend beyond the audio. Keep the
                // original projection width, but read only real source blocks.
                last=qMin(last,int(std::ceil(tile.durationMs/blockMs))-1);
                count=qMax(0,last-first+1);
                if (!count)
                    break;
            }
            if(found)++cached;else ++computed;
            if(fundamentalMix>0) {
                const auto key=KumoAudio::spectrumKey(KumoAudio::spectrumBlock(r,index))+":fundamental:"+QString::number(qRound(fundamentalMix*1000));
                bool filtered=false;
                if(!refresh){QMutexLocker lock(&_memoryMutex);if(auto prior=_memory.object(key)){block=*prior;filtered=true;}}
                if(!filtered) {
                    block.image=KumoAudio::emphasizeFundamental(block,fundamentalMix,*cancelled);
                    if(!*cancelled){QMutexLocker lock(&_memoryMutex);_memory.insert(key,new KumoAudio::SpectrumTile(block),qMax(1,int(qint64(block.image.bytesPerLine())*block.image.height()/1024)));}
                }
            }
            KumoAudio::projectSpectrumBlock(r,block,tile.image,*cancelled);++completed;
            QMetaObject::invokeMethod(this,[this,version,completed,count] {
                if(version!=_generation)return;
                _status=tr("频谱已准备 %1 / %2 段").arg(completed).arg(count);emit changed();
            },Qt::QueuedConnection);
        }
        if(!tile.error.isEmpty() || completed!=count)tile.image={};
        const auto elapsed=clock.elapsed();
        const int total=tile.durationMs>0?int(std::ceil(tile.durationMs/blockMs)):0;
        const bool background=preload && count>0 && total>0 && tile.error.isEmpty() && !tile.image.isNull() && !*cancelled;
        QMetaObject::invokeMethod(this,[this,tile,version,cancelled,elapsed,computed,cached,count,background,total,r,first,last,refresh] {
            _busy=false;
            if(version!=_generation && _pending.isEmpty())_status=tr("频谱分析已停止，已有结果保留。");
            if(version==_generation && !*cancelled) {
                _elapsedMs=computed?elapsed:0;_workerMs=elapsed;_computedBlocks=computed;_cachedBlocks=cached;_requestedBlocks=count;
                _tile=tile;_publishedPath=r.path;
                if (background && !_trackCancel) prepareTrack(r,total,first,last,refresh);
                else if (!_trackCancel) { _totalBlocks=total; _preparedBlocks=qMin(total,count); }
                _status=tile.error.isEmpty()?tr("频谱已更新 · %1 段复用，%2 段新分析").arg(cached).arg(computed):tile.error;
            }
            emit changed();
            if(!_pending.isEmpty()){const auto next=_pending;_pending.clear();begin(next);}
        },Qt::QueuedConnection);
    });
}

KumoAudio::SpectrumTile ReferenceSpectrumSession::fetch(const KumoAudio::SpectrumRequest& raw,
    const QString& directory, int diskMiB, bool force, bool& found, const std::atomic_bool& cancelled)
{
    const auto key=KumoAudio::spectrumKey(raw);
    KumoAudio::SpectrumTile block;found=false;
    if(!force) {QMutexLocker lock(&_memoryMutex);if(auto item=_memory.object(key)){found=true;return *item;}}
    if(!found&&!force&&diskMiB)found=readCache(cachePath(directory,key),&block);
    if(found && (block.image.format()!=QImage::Format_Grayscale8 || block.image.width()!=raw.columns ||
       block.image.height()!=raw.rows || block.lowPitch!=raw.lowPitch || block.highPitch!=raw.highPitch ||
       block.fromMs!=raw.fromMs || block.untilMs!=raw.untilMs || block.sampleRate<=0))found=false;
    if(!found)block=KumoAudio::spectrum(raw,cancelled);
    if(cancelled || !block.error.isEmpty() || block.image.isNull() || raw.fromMs>=block.durationMs)return block;
    if(!found)writeCache(directory,key,block,diskMiB);
    {QMutexLocker lock(&_memoryMutex);if(!cancelled)_memory.insert(key,new KumoAudio::SpectrumTile(block),qMax(1,int(qint64(block.image.bytesPerLine())*block.image.height()/1024)));}
    return block;
}

void ReferenceSpectrumSession::releaseTrack()
{
    if (_trackCancel) *_trackCancel = true;
    _trackPool.clear();
    _trackCancel.reset();
    _trackKey.clear();
    _overview.clear();
    _backgroundBusy = false;
    _preparedBlocks = _totalBlocks = _backgroundComputed = _overviewKiB = 0;
    QMutexLocker lock(&_memoryMutex);
    _memory.setMaxCost(_limitKiB);
}

void ReferenceSpectrumSession::prepareTrack(const KumoAudio::SpectrumRequest& view, int total,
                                            int first, int last, bool refresh)
{
    _trackCancel = std::make_shared<std::atomic_bool>(false);
    const auto cancel = _trackCancel;
    const auto directory = _directory;
    const int diskMiB = _diskMiB;
    _totalBlocks = total;
    _preparedBlocks = _backgroundComputed = 0;
    _backgroundBusy = true;
    _overview.fill(QImage(),total);
    // Retain a peak-preserving image of every 4 s interval. Use at most one
    // third of the configured cache, reducing resolution for very long files.
    const int bytes = qMax(4, _limitKiB*1024 / 3 / total);
    const int width = qBound(4, (bytes / 256) & ~3, KumoAudio::spectrumBlock(view,0).columns);
    const int height = qBound(1,bytes/width,512);
    _overviewKiB = int((qint64(width)*height*total+1023)/1024);
    {
        QMutexLocker lock(&_memoryMutex);
        _memory.setMaxCost(qMax(0,_limitKiB-_overviewKiB));
    }

    QtConcurrent::run(&_trackPool,[this,view,first,last,total,refresh,width,height,cancel,directory,diskMiB]{
        QThread::currentThread()->setPriority(QThread::LowPriority);
        QElapsedTimer notify; notify.start();
        int fresh=0;
        QString error;
        for (int step=0; step<total && !*cancel; ++step) {
            const int index = (first + step) % total;
            const auto raw = KumoAudio::spectrumBlock(view,index);
            bool found=false;
            auto tile = fetch(raw,directory,diskMiB,refresh && (index<first || index>last),found,*cancel);
            if (*cancel) return;
            if (!tile.error.isEmpty() || tile.image.isNull()) {
                error = tile.error.isEmpty() ? tr("这一段音频未能读取。") : tile.error;
                break;
            }
            if (!found) ++fresh;
            auto reduced = raw;
            reduced.columns=width; reduced.rows=height;
            QImage preview(width,height,QImage::Format_Grayscale8);
            preview.fill(0);
            KumoAudio::projectSpectrumBlock(reduced,tile,preview,*cancel);
            if (*cancel) return;
            const bool report = notify.elapsed() >= 120;
            if (report) notify.restart();
            QMetaObject::invokeMethod(this,[this,cancel,index,preview,report,fresh] {
                if (cancel != _trackCancel) return;
                _overview[index]=preview;
                ++_preparedBlocks;
                _backgroundComputed=fresh;
                if (report) emit changed();
            },Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(this,[this,cancel,error] {
            if (cancel != _trackCancel) return;
            _backgroundBusy=false;
            if (error.isEmpty()) _status=tr("整条录音的频谱已准备好 · %1 段").arg(_totalBlocks);
            else {
                _status=tr("后台准备暂停，当前频谱仍可用。%1").arg(error);
                _trackCancel.reset();
            }
            emit changed();
        },Qt::QueuedConnection);
    });
}

// Paint the new viewport synchronously from memory while the detailed worker
// handles optional filtering and projection. Never decode or touch disk here.
QImage ReferenceSpectrumSession::overview(double from, double until, int columns, double tuning) const
{
    if (_overview.isEmpty() || !std::isfinite(from) || !std::isfinite(until) ||
        from<0 || from>=until || until>86400000. || tuning<350 || tuning>550 ||
        !std::isfinite(tuning) || columns<1 || columns>2048) return {};
    const int first=int(from/4000.);
    const int last=qMin(_overview.size(),int(std::ceil(until/4000.)));
    if (first>=last) return {};
    QImage image(columns,512,QImage::Format_Grayscale8);
    image.fill(0);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const double left=from/4000., scale=4000.*columns/(until-from);
    const double top=12.*std::log2(tuning/440.) * image.height()/128.;
    bool any=false;
    for (int i=first; i<last; ++i) {
        const auto& tile=_overview[i];
        if (tile.isNull()) continue;
        const double x=(i-left)*scale;
        painter.drawImage(QRectF(x,top,scale,image.height()),tile);
        any=true;
    }
    painter.end();
    return any ? image : QImage();
}

void ReferenceSpectrumSession::estimateTempo(const QVariantMap& request){
    if(_tempoCancel)*_tempoCancel=true;
    const auto generation=++_tempoGeneration;_tempoCancel=std::make_shared<std::atomic_bool>(false);const auto cancel=_tempoCancel;_tempoBusy=true;emit tempoStateChanged();
    QtConcurrent::run(&_tempoPool,[this,request,generation,cancel]{
        QThread::currentThread()->setPriority(QThread::LowPriority);
        const auto result=KumoAudio::estimateTempo(request,*cancel);
        QMetaObject::invokeMethod(this,[this,result,generation,cancel]{if(generation!=_tempoGeneration)return;_tempoBusy=false;emit tempoStateChanged();if(!*cancel)emit tempoReady(result);},Qt::QueuedConnection);
    });
}

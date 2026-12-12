// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QPainter>
#include <QMouseEvent>
#include <QPointer>
#include <QWidget>
#include <functional>

namespace Ms {
// The project already decodes 4096 peaks per recording. Rasterise once at
// the current width and move the cursor independently of spectrum analysis.
class SpectrumOverview final : public QWidget {
    QPointer<QObject> recording;
    QPixmap wave;
    QString path;
    double duration=0., left=0., right=0., position=0.;
    int pixel(double ms) const {
        return duration>0. ? qBound(0,qRound(ms/duration*qMax(0,width()-1)),width()-1) : 0;
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(),QColor("#181d24"));
        if (!recording || duration<=0) return;
        if (wave.isNull() || wave.size()!=size()) {
            const auto peaks=recording->property("waveform").toList();
            if (!peaks.isEmpty()) {
                wave=QPixmap(size());
                wave.fill(Qt::transparent);
                QPainter shape(&wave);
                shape.setPen(QColor("#55ae98"));
                for (int x=0;x<width();x++) {
                    int from=x*peaks.size()/width(), end=qMax(from+1,(x+1)*peaks.size()/width());
                    double peak=0;
                    for (int i=from;i<end;i++) peak=qMax(peak,peaks.at(i).toDouble());
                    int h=qBound(0,qRound(peak*(height()/2-2)),height()/2);
                    shape.drawLine(x,height()/2-h,x,height()/2+h);
                }
            }
        }
        if (!wave.isNull())p.drawPixmap(0,0,wave);
        int a=pixel(left),b=pixel(right),x=pixel(position);
        p.fillRect(QRect(a,0,qMax(1,b-a),height()),QColor(110,210,178,32));
        p.setPen(QColor("#6ed2b2"));
        p.drawRect(QRect(a,0,qMax(1,b-a),height()-1));
        p.setPen(QColor("#e7effb"));
        p.drawLine(x,0,x,height());
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button()!=Qt::LeftButton || !recording || duration<=0) {
            event->ignore();
            return;
        }
        if (jump) jump(qBound(0.,event->localPos().x()/qMax(1,width()),1.)*duration);
        event->accept();
    }
public:
    std::function<void(double)> jump;
    explicit SpectrumOverview(QWidget* owner):QWidget(owner) {
        setObjectName("studioWaveform");
        setFixedHeight(38);
        setCursor(Qt::PointingHandCursor);
        setToolTip(tr("整条录音。亮框是当前可见范围，单击定位。"));
    }
    void bind(QObject* media) {
        const QString nextPath=media ? media->property("path").toString() : QString();
        if (recording==media && media && path==nextPath && duration==media->property("duration").toDouble()) return;
        path=nextPath;
        if (recording) disconnect(recording,nullptr,this,nullptr);
        recording=media;
        duration=media ? media->property("duration").toDouble() : 0.;
        wave=QPixmap();
        if (media) connect(media,SIGNAL(waveformChanged()),this,SLOT(update()));
        update();
    }
    void setRange(double start,double end) {
        if (start==left && end==right) return;
        left=start;right=end;
        update();
    }
    void setPosition(double ms) {
        int old=pixel(position);
        position=ms;
        if (pixel(ms)==old) return;
        update(old-1,0,3,height());
        update(pixel(ms)-1,0,3,height());
    }
};
} // namespace Ms

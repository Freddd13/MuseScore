// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QWidget>
#include <QImage>
#include <QTimer>
#include "libmscore/score.h"

namespace Ms {
class SpectrumPane;
class SpectrumScorePeek final : public QWidget {
    SpectrumPane* pane;
    QTimer refresh;
    QImage paper;
    ScoreContentState version;
    int heldKey=0, firstTick=0, untilTick=0;
    qreal scale=1, left=0, playhead=0;
    QString caption;
    void sync();
    void drawSystem(Measure*, int tick);
    void paintEvent(QPaintEvent*) override;
public:
    explicit SpectrumScorePeek(SpectrumPane*);
    void begin(int key=0);
    void closePeek();
    bool handleKey(QObject*,QEvent*);
};
}

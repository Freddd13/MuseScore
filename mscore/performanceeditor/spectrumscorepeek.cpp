// SPDX-License-Identifier: GPL-2.0-or-later
#include "spectrumscorepeek.h"
#include "spectrumpane.h"
#include "performanceeditor.h"
#include "mscore/seq.h"
#include "libmscore/measure.h"
#include "libmscore/mscore.h"
#include "libmscore/page.h"
#include "libmscore/repeatlist.h"
#include "libmscore/segment.h"
#include "libmscore/sig.h"
#include "libmscore/system.h"
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QPainter>
#include <QPlainTextEdit>
#include <QScopedValueRollback>
#include "mscore/shortcut.h"
#include <QSplitter>
#include <QTextEdit>
#include <algorithm>
#include <cmath>
#include <QtMath>

namespace Ms {
namespace {
// Match the engraved column even with unequal beat spacing.
qreal playheadX(Measure* measure, int tick) {
    int leftTick=measure->tick().ticks(), rightTick=measure->endTick().ticks();
    qreal left=0.,right=measure->width();
    for (auto s=measure->first(SegmentType::ChordRest);s;s=s->next(SegmentType::ChordRest)) {
        if (!s->enabled()) continue;
        const int at=s->tick().ticks();
        if (at>tick) { rightTick=at; right=s->x(); break; }
        leftTick=at;
        left=s->x();
    }
    return measure->pagePos().x()+left+(right-left)*(tick-leftTick)/qMax(1,rightTick-leftTick);
}
bool belongsTo(Element* element,System* system) {
    for (auto parent=element;parent;parent=parent->parent())
        if (parent->isSystem()) return parent==system;
    return false;
}
}

SpectrumScorePeek::SpectrumScorePeek(SpectrumPane* host):QWidget(host),pane(host) {
    setObjectName("spectrumScorePeek");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFocusPolicy(Qt::NoFocus);
    hide();
    refresh.setInterval(33);
    connect(&refresh,&QTimer::timeout,this,&SpectrumScorePeek::sync);
}
void SpectrumScorePeek::begin(int key) {
    if (!isHidden() || !pane->isVisible() || !pane->_editor->score()) return;
    caption.clear();
    heldKey=key;
    // This view never reparents the real score or runs a workspace restore.
    show();
    raise();
    sync();
    if (!isHidden()) refresh.start();
}
void SpectrumScorePeek::closePeek() {
    refresh.stop();
    heldKey=0;
    hide();
    paper=QImage();
}
bool SpectrumScorePeek::handleKey(QObject* object,QEvent* event) {
    const auto type=event->type();
    if (type==QEvent::ApplicationDeactivate ||
        (type==QEvent::WindowDeactivate && object==pane->window())) {
        if (!isHidden()) closePeek();
        return false;
    }
    if (type!=QEvent::KeyPress && type!=QEvent::ShortcutOverride && type!=QEvent::KeyRelease)
        return false;
    auto key=static_cast<QKeyEvent*>(event);
    if (heldKey && key->key()==heldKey) {
        if (type==QEvent::KeyRelease && !key->isAutoRepeat()) closePeek();
        event->accept();
        return true;
    }
    if (!isHidden() && key->key()==Qt::Key_Escape && type!=QEvent::KeyRelease) {
        if (type==QEvent::KeyPress) closePeek();
        event->accept();
        return true;
    }
    if (!isHidden() || type==QEvent::KeyRelease || !pane->isVisible() ||
        !pane->_editor->score() || key->isAutoRepeat()) return false;
    auto widget=qobject_cast<QWidget*>(object);
    if (!widget || (widget!=pane && !pane->isAncestorOf(widget) &&
                    widget!=pane->_editor && !pane->_editor->isAncestorOf(widget))) return false;
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget() ||
        qobject_cast<QLineEdit*>(widget) || qobject_cast<QTextEdit*>(widget) ||
        qobject_cast<QPlainTextEdit*>(widget) || qobject_cast<QAbstractSpinBox*>(widget) ||
        qobject_cast<QKeySequenceEdit*>(widget)) return false;
    auto binding=Shortcut::getShortcut("spectrum-peek-score");
    if (!binding || !binding->keys().contains(QKeySequence(key->key()|int(key->modifiers())))) return false;
    if (type==QEvent::KeyPress) begin(key->key());
    event->accept();
    return true;
}

void SpectrumScorePeek::sync() {
    auto score=pane->_editor->score();
    if (!score || !score->lastMeasure() || !pane->isVisible()) { closePeek(); return; }
    // The pressed button keeps its mouse grab beneath the transparent sheet.
    // Cover the whole pane without hiding, moving or reparenting that button.
    const auto area=pane->_sourceArea->geometry();
    const QRect desired=pane->_studio || area.height()<155 ? pane->rect() : area;
    if (desired.size()!=size()) paper=QImage();
    if (geometry()!=desired) setGeometry(desired);
    int tick=score->playPos().ticks(), pass=0;
    bool aligned=false;
    auto master=score->masterScore();
    if (seq && seq->isPlaying() && seq->score()==master) {
        const int utick=qMax(0,seq->getCurTick());
        const auto& repeats=master->repeatList();
        tick=repeats.utick2tick(utick);
        for (auto span:repeats) {
            if (span->utick>utick) break;
            if (tick>=span->tick && tick<span->tick+span->len()) ++pass;
        }
        aligned=true;
    } else {
        const auto ms=pane->sourceInPlayback() ? pane->sourcePosition() : pane->_cursorMs;
        const auto link=pane->associationAt(ms);
        if (!link.isEmpty()) {
            const auto mapping=link==pane->_clip ? pane->_alignment : ReferenceAlignment(link);
            if (mapping.valid()) {
                tick=qMin(link.value("end").toInt()-1,qRound(mapping.tick(ms)));
                pass=link.value("occurrence",1).toInt();
                aligned=true;
            }
        }
    }
    tick=qBound(0,tick,score->lastMeasure()->endTick().ticks()-1);
    const auto measure=score->tick2measureMM(Fraction::fromTicks(tick));
    if (!measure || !measure->system()) { closePeek(); return; }
    const auto state=master->state();
    if (paper.isNull() || version!=state || tick<firstTick || tick>=untilTick) {
        version=state;
        drawSystem(measure,tick);
    }
    int bar=0,beat=0,sub=0;
    master->sigmap()->tickValues(tick,&bar,&beat,&sub);
    const QString summary=tr("第 %1 小节   ·   第 %2 拍").arg(bar+1).arg(beat+1)
                         + (aligned ? tr("   ·   第 %1 遍").arg(qMax(1,pass))
                                    : tr("   ·   当前谱位，选择关联可跟随原曲"));
    const qreal x=(playheadX(measure,tick)-left)*scale;
    if (summary!=caption || !qFuzzyCompare(x,playhead)) {
        caption=summary;
        playhead=x;
        setAccessibleName(caption);
        update();
    }
}

// Draw only the current engraved system. Narrow or continuous views use a
// measure-aligned excerpt. Reuse the paper as the cursor advances.
void SpectrumScorePeek::drawSystem(Measure* measure,int) {
    auto score=measure->score();
    auto system=measure->system();
    auto page=system->page();
    if (!page) return;
    const double sp=score->spatium();
    const int maxWidth=qMax(16,width()-32), maxHeight=qMax(16,height()-46);
    const qreal limit=qMax(measure->width(),maxWidth*sp/7.5);
    auto first=measure,last=measure;
    for (;;) {
        auto next=last->nextMeasure();
        auto prev=first->prevMeasure();
        bool extended=false;
        if (next && next->system()==system && next->pagePos().x()+next->width()-first->pagePos().x()<=limit) {
            last=next;
            extended=true;
        }
        if (prev && prev->system()==system && last->pagePos().x()+last->width()-prev->pagePos().x()<=limit) {
            first=prev;
            extended=true;
        }
        if (!extended) break;
    }
    firstTick=first->tick().ticks();
    untilTick=last->endTick().ticks();
    left=first->pagePos().x();
    if (first==system->firstMeasure()) left=qMin(left,system->pageBoundingRect().left()-sp*1.5);
    const qreal right=last->pagePos().x()+last->width();
    QRectF crop(left,system->pagePos().y(),right-left,system->height());
    auto elements=page->items(crop.adjusted(-sp,-12*sp,sp,12*sp));
    QList<Element*> ink;
    for (auto e:elements) {
        if (!e->visible() || e->isSystem() || e->isMeasure() || e->isBox() || e->isPage() || !belongsTo(e,system)) continue;
        const auto box=e->pageBoundingRect();
        if (box.right()<left || box.left()>right) continue;
        if (box.isValid()) {
            crop.setTop(qMin(box.top(),crop.top()));
            crop.setBottom(qMax(box.bottom(),crop.bottom()));
        }
        ink.append(e);
    }
    crop.adjust(0,-sp,0,sp);
    if (!crop.isValid()) return;
    scale=qMin(maxWidth/crop.width(),maxHeight/crop.height());
    const auto ratio=devicePixelRatioF();
    const auto raster=scale*ratio;
    paper=QImage(qCeil(crop.width()*raster),qCeil(crop.height()*raster),QImage::Format_ARGB32_Premultiplied);
    if (paper.isNull()) return;
    const int density=qRound(DPI*raster*1000/INCH);
    paper.setDotsPerMeterX(density);
    paper.setDotsPerMeterY(density);
    paper.fill(QColor("#f9f8f4"));
    const bool printing=score->printing();
    score->setPrinting(true);
    QScopedValueRollback<qreal> pixels(MScore::pixelRatio,1/raster);
    QPainter painter(&paper);
    painter.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
    painter.scale(raster,raster);
    painter.translate(-crop.topLeft());
    std::stable_sort(ink.begin(),ink.end(),elementLessThan);
    for (auto e:ink) {
        painter.save();
        painter.translate(e->pagePos());
        e->draw(&painter);
        painter.restore();
    }
    painter.end();
    score->setPrinting(printing);
    paper.setDevicePixelRatio(ratio);
    update();
}
void SpectrumScorePeek::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(),QColor("#20242b"));
    const int top=28;
    const QString hint=tr("松开回到频谱");
    const int hintWidth=fontMetrics().horizontalAdvance(hint);
    p.setPen(QColor("#e8ecf1"));
    p.drawText(QRect(12,0,qMax(0,width()-38-hintWidth),top),Qt::AlignVCenter,
               fontMetrics().elidedText(caption,Qt::ElideRight,qMax(0,width()-38-hintWidth)));
    p.setPen(QColor("#aab5c4"));
    p.drawText(QRect(0,0,width()-12,top),Qt::AlignRight|Qt::AlignVCenter,hint);
    p.fillRect(rect().adjusted(0,top,0,0),QColor("#f9f8f4"));
    if (paper.isNull()) return;
    const QSizeF content=QSizeF(paper.size())/paper.devicePixelRatio();
    const QPointF corner(.5*(width()-content.width()),top+.5*(height()-top-content.height()));
    p.drawImage(corner,paper);
    const qreal cursor=corner.x()+playhead;
    p.fillRect(QRectF(cursor-4,corner.y(),9,content.height()),QColor(47,134,221,48));
    p.fillRect(QRectF(cursor,corner.y(),1.5,content.height()),QColor("#297abd"));
}
}

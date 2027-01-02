// SPDX-License-Identifier: GPL-2.0-or-later
#include "controllerdeck.h"
#include "performanceeditor.h"
#ifdef SCRIPT_INTERFACE
#include "timingeditor.h"
#include "mscore/workflow/editorareas.h"
#include "mscore/seq.h"
#include "libmscore/note.h"
#include "libmscore/notevelocity.h"
#include "libmscore/performancetiming.h"
#include <QApplication>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSplitter>
#include <QToolButton>
#include <QToolTip>
#include <algorithm>

namespace Ms {
namespace {
constexpr auto gutter = PerformanceViewport::gutter;
constexpr int collapsedHeight = 23;
constexpr int expandedHeight = 48;
constexpr int grabRadius = 7;
constexpr int scale = DIVISION / 4;
constexpr int bit(int k) { return 1 << k; }

QString deltaText(int value)
{
    return (value > 0 ? "+" : "") + QString::number(value);
}
}

// One native editing canvas. Companion lanes consume its indexed score data,
// time conversion and selection; no extra ScoreViews, transport or undo stack.
class ControllerDeck::Lane final : public QWidget
{
    struct Dot {
        int index = -1, event = 0, value = 0;
        QPointF position;
        int stroke = -1;
    };
    int strokeBuild = 0;

    bool currentStroke(const Dot& point) const {
        auto timing = editor->_timingEditor;
        return point.stroke>=0 && timing->available() && strokeBuild==timing->_builds
            && point.stroke<timing->_rows.size();
    }
    ControllerDeck* deck;
    PerformanceEditor* editor;
    Kind kind;
    QToolButton *fold, *name;
    QVector<Dot> points;
    QPoint start, last;
    bool selecting = false;
    Dot held;
    int shift = 0;
    ScoreContentState started;
    QPointer<Score> owner;

    bool compact() const { return deck->folded & bit(kind); }
    bool usable() const {
        return editor->_score && !editor->_dirty &&
               editor->_score->masterScore()->state() == editor->_state;
    }
    bool offset() const { return kind == Start || kind == Release; }
    double x(int tick) const { return editor->xForTick(tick,false); }
    int tick(int pixel) const { return editor->tickForX(pixel,false); }
    void cancel() {
        selecting = false;
        held = {};
        shift = 0;
        owner = nullptr;
        update();
    }
    Dot nearest(const QPoint& pos) const {
        Dot hit;
        double distance = grabRadius * grabRadius;
        for (const auto& point : points) {
            if (point.index >= editor->_notes.size()) continue;
            const auto d = point.position - QPointF(pos);
            const double squared = QPointF::dotProduct(d,d);
            if (squared < distance || (squared == distance && editor->_notes[point.index].selected)) {
                hit = point;
                distance = squared;
            }
        }
        return hit;
    }
    int dragDelta(const QMouseEvent* mouse) const {
        const int pixels = start.y()-mouse->y();
        return (mouse->modifiers() & Qt::AltModifier) ? pixels :
            qRound(pixels*scale/qMax(1.,height()*.5-6.));
    }
    QString offsetTime(const Dot& point) const {
        const auto& note=editor->_notes[point.index];
        const double rate=editor->_score->tempo(Fraction::fromTicks(note.tick));
        if (rate<=0) return tr("%1 tick").arg(deltaText(point.value));
        return tr("%1 ms").arg(deltaText(qRound(1000.*point.value/(rate*DIVISION))));
    }
    void drawGrid(QPainter& painter, int from, int until) {
        const auto& bars = editor->_measures;
        auto it = std::lower_bound(bars.cbegin(),bars.cend(),from,
            [](const auto& m,int startTick){return m.until < startTick;});
        const auto& colors = editor->_appearance.colors;
        for (; it != bars.cend() && it->from <= until; ++it) {
            const int left = qRound(x(it->from));
            painter.setPen(colors[PerformanceAppearance::Grid].darker(120));
            painter.drawLine(left,0,left,height());
            if (it->beat <= 0 || x(it->from+it->beat) - left < 9) continue;
            painter.setPen(colors[PerformanceAppearance::Grid]);
            for (int t=it->from+it->beat; t<it->until; t+=it->beat) {
                const int px=qRound(x(t));
                painter.drawLine(px,0,px,height());
            }
        }
    }
    QString drawTempo(QPainter& painter,int from,int until) {
        const QColor color = editor->_appearance.colors[PerformanceAppearance::Tempo];
        auto y = [&](double bpm) {return height()-6-(height()-12)*qBound(0.,bpm/editor->_tempoMax,1.);};
        QPainterPath path;
        double initial = editor->_score->tempo(Fraction::fromTicks(from))*60;
        path.moveTo(gutter,y(initial));
        auto add = [&](int t,double bpm,bool ramp) {
            if (!ramp) path.lineTo(x(t),path.currentPosition().y());
            path.lineTo(x(t),y(bpm));
        };
        const auto& plot=editor->_tempoPlot;
        if (!plot.isEmpty()) {
            auto it=std::lower_bound(plot.cbegin(),plot.cend(),from,
                [](const auto& a,int t){return a.tick<t;});
            for (;it!=plot.cend();++it) {
                add(it->tick,it->bpm,it->ramp);
                if (it->tick>until) break;
            }
        } else {
            const auto& segments=editor->_segments;
            auto it=std::lower_bound(segments.cbegin(),segments.cend(),from,
                [](const auto& a,int t){return a.tick<t;});
            double previous = initial;
            for (;it!=segments.cend()&&it->tick<=until;++it) {
                if (it->bpm!=previous) add(it->tick,it->bpm,false);
                previous=it->bpm;
            }
        }
        path.lineTo(x(until),path.currentPosition().y());
        painter.setPen(QPen(color,2));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);
        painter.setBrush(color);
        const auto& tempos=editor->_tempos;
        auto first=std::lower_bound(tempos.cbegin(),tempos.cend(),from,
            [](const auto& t,int startTick){return t.tick<startTick;});
        for (;first!=tempos.cend()&&first->tick<=until;++first)
            painter.drawEllipse(QPointF(x(first->tick),y(first->bpm)),3,3);
        return tr("%1 BPM").arg(qRound(initial));
    }
    QString drawPedals(QPainter& painter,int from,int until) {
        const auto& colors=editor->_appearance.colors;
        int count=0;
        for (const auto& pedal:editor->_pedals) {
            if (pedal.until<from || pedal.from>until || !editor->pedalVisible(pedal)) continue;
            ++count;
            const double left=x(pedal.from),right=x(pedal.until);
            auto color=colors[pedal.pedal==editor->_selectedPedal ? PerformanceAppearance::Selection :
                              PerformanceAppearance::Pedal];
            QColor wash=color;wash.setAlpha(42);
            QRectF span(left,8,qMax(1.,right-left-1),height()-16);
            painter.fillRect(span,wash);
            painter.setPen(QPen(color,1.8));
            painter.drawLine(span.bottomLeft(),span.topLeft());
            painter.drawLine(span.topLeft(),span.topRight());
            painter.drawLine(span.topRight(),span.bottomRight());
        }
        if (!count) {
            painter.setPen(colors[PerformanceAppearance::Text]);
            painter.drawText(rect().adjusted(gutter+17,0,0,0),Qt::AlignVCenter,
                             tr("这里还没有踏板。点左侧“踏板”可在主通道绘制。"));
        }
        return count?tr("%1 段").arg(count):QString();
    }
    QString drawNotes(QPainter& painter,int from,int until) {
        const auto& colors=editor->_appearance.colors;
        const double middle=height()/2.;
        if (offset()) {
            painter.setPen(QPen(colors[PerformanceAppearance::Text].darker(150),1,Qt::DashLine));
            painter.drawLine(gutter,qRound(middle),width(),qRound(middle));
        }
        const bool eventsReady = !editor->_snapshotDegraded && (!seq || seq->backgroundRenderingIdle());
        auto timing = editor->_timingEditor;
        if (kind == Velocity) {
            // Use the same attacks as the main velocity lane, including attacks
            // whose written note begins outside the current time window.
            strokeBuild = timing->_builds;
            for (int i : timing->visibleRows(true)) {
                const auto& row = timing->_rows[i];
                if (row.ornament.isEmpty() || !timing->expanded(row.noteIndex) ||
                    !editor->_notes[row.noteIndex].enabled) continue;
                const int value = timing->eventValue(i);
                points.append({row.noteIndex, row.index, value,
                    {x(row.on),height()-5.-(height()-11.)*value/127.},i});
            }
        }
        const auto indices=editor->_intervals.query(from,until);
        for (int index:indices) {
            const auto& note=editor->_notes[index];
            if (!note.enabled || !note.audible || note.tick<from || note.tick>until) continue;
            if (offset()) {
                const int count=eventsReady ? note.note->playEvents().size() : 1;
                if (!count) continue;
                const auto edits=PerformanceTiming::values(note.note);
                for(int i=0;i<count;++i) {
                    int value=0;
                    for(const auto& edit:edits) {
                        if(edit.index==i && (!eventsReady || PerformanceTiming::matches(note.note,edit))) {
                            value=kind==Start ? edit.onset : edit.release;
                            break;
                        }
                    }
                    if (held.index>=0 && (editor->_selectedIndices.size()>1 ? note.selected :
                            (held.index==index && held.event==i))) value+=shift;
                    const int at = eventsReady ? note.tick+qRound(double(note.note->playEvents()[i].ontime())*
                        (note.end-note.tick)/1000.) : note.tick;
                    points.append({index,i,value,{x(at),middle-qBound(-1.,double(value)/scale,1.)*(middle-6)}});
                }
            } else {
                if (timing->expanded(index)) continue;
                const auto v=editor->_pending.value(note.note,{note.type,note.raw});
                if (note.base<0 && v.type==Note::ValueType::OFFSET_VAL) continue;
                const int value=NoteVelocity::effective(note.base,v.type,v.raw);
                points.append({index,0,value,{x(note.tick),height()-5.-(height()-11.)*value/127.}});
            }
        }
        QString descriptor;
        bool mixed=false;
        for (bool selected : {false,true}) for (const auto& point:points) {
            const auto& n=editor->_notes[point.index];
            const bool accent = point.stroke>=0 ? timing->highlighted(point.stroke) : n.highlighted();
            if (accent!=selected) continue;
            const auto pos=point.position;
            const QColor color=selected ? colors[PerformanceAppearance::Selection] :
                offset() ? QColor(kind==Start ? "#A6D4FF":"#E6BB80") :
                editor->_appearance.noteColor(point.value,n.track);
            painter.setPen(QPen(color,offset()?1.5:editor->_appearance.velocityWidth));
            painter.drawLine(QPointF(pos.x(),offset()?middle:height()-4.),pos);
            painter.setPen(QPen(color,1.4));
            painter.setBrush(selected?colors[PerformanceAppearance::Background]:color);
            const double radius=selected ? 3.6 : 2.2;
            painter.drawEllipse(pos,radius,radius);
            if (selected) {
                const auto label=offset()?offsetTime(point):QString::number(point.value);
                if (!descriptor.isEmpty() && descriptor!=label) mixed=true;
                descriptor=label;
            }
        }
        if (mixed) return tr("多个值");
        if (descriptor.isEmpty()) return offset()?tr("0 ms"):tr("MIDI");
        return descriptor;
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const auto& colors=editor->_appearance.colors;
        painter.fillRect(rect(),colors[PerformanceAppearance::Background]);
        painter.fillRect(0,0,gutter,height(),palette().color(QPalette::Window));
        points.clear();
        if (compact() || !usable()) return;
        const int first=tick(gutter),end=tick(width());
        painter.save();
        painter.setClipRect(gutter,0,width()-gutter-PerformanceViewport::rightMargin,height());
        drawGrid(painter,first,end);
        painter.setRenderHint(QPainter::Antialiasing);
        QString text;
        switch(kind) {
        case Tempo: text=drawTempo(painter,first,end);break;
        case Pedal: text=drawPedals(painter,first,end);break;
        default: text=drawNotes(painter,first,end);break;
        }
        if (selecting) {
            painter.setPen(QPen(QColor("#91C9FC"),1));
            painter.setBrush(QColor(90,160,222,40));
            painter.drawRect(QRect(start,last).normalized());
        }
        if (editor->_continuousPlayhead && !editor->_continuousPlayhead->isVisible()) {
            const int t=editor->_seeking ? editor->_seekTick : editor->_playTick;
            if (t>=0) {
                painter.setPen(QPen(colors[editor->_seeking?PerformanceAppearance::Preview:PerformanceAppearance::Playhead],1.5));
                int pos=qRound(x(editor->comparisonPlayTick(t)));
                painter.drawLine(pos,0,pos,height());
            }
        }
        painter.restore();
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(QRect(1,23,gutter-2,height()-25),Qt::AlignCenter,text);
    }
    bool event(QEvent* event) override {
        if (event->type()==QEvent::ToolTip && usable()) {
            auto help=static_cast<QHelpEvent*>(event);
            const auto point=nearest(help->pos());
            if (currentStroke(point)) {
                QToolTip::showText(help->globalPos(),editor->_timingEditor->label(point.stroke),this);
                return true;
            }
            if (point.index>=0) {
                const QString change=offset()?tr("%1（%2 tick）").arg(offsetTime(point),deltaText(point.value)):
                    QString::number(point.value);
                const QString action=!offset()?tr("点“力度”打开主编辑区"):
                    editor->_timingEditor->active()?tr("上拖推迟，下拖提前。Alt 微调，右键框选同组音。"):
                                                      tr("点左侧通道名启用演奏调整");
                QToolTip::showText(help->globalPos(),
                    tr("%1  ·  %2\n%3").arg(editor->_notes[point.index].name,change,action),this);
                return true;
            }
        }
        if (selecting || held.index>=0) {
            if (event->type()==QEvent::Hide || event->type()==QEvent::WindowDeactivate ||
                event->type()==QEvent::UngrabMouse || event->type()==QEvent::FocusOut) cancel();
            if (event->type()==QEvent::ShortcutOverride || event->type()==QEvent::KeyPress)
                if (static_cast<QKeyEvent*>(event)->key()==Qt::Key_Escape) {
                    if(event->type()==QEvent::KeyPress) cancel();
                    event->accept();
                    return true;
                }
        }
        return QWidget::event(event);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (compact() || !usable() || event->x()<gutter) return;
        editor->finishWheel();
        if (!usable()) return;
        setFocus(Qt::MouseFocusReason);
        start=last=event->pos();
        owner=editor->_score;started=editor->_state;
        if(event->button()==Qt::RightButton) {
            selecting=true;
        } else if (event->button()==Qt::LeftButton) {
            const Dot hit=nearest(start);
            if (hit.index<0) { editor->seek(tick(event->x()));return; }
            if (currentStroke(hit)) {
                editor->_timingEditor->choose(hit.stroke,event->modifiers(),false);
                return;
            }
            editor->selectIndices({hit.index},event->modifiers(),event->modifiers()==Qt::NoModifier);
            if(offset() && editor->_timingEditor->active() && event->modifiers()==Qt::NoModifier)
                held=hit;
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!selecting && held.index<0) { QWidget::mouseMoveEvent(event);return; }
        if(!usable() || editor->_score!=owner || started!=editor->_state) { cancel();return; }
        last=event->pos();
        if (held.index>=0) shift=dragDelta(event);
        update();
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if ((held.index>=0 && event->button()!=Qt::LeftButton) ||
            (selecting && event->button()!=Qt::RightButton)) return;
        if (usable() && editor->_score==owner && started==editor->_state) {
            if(selecting) {
                const QRect box=QRect(start,event->pos()).normalized();
                QVector<int> selection;
                if (kind==Pedal || kind==Tempo) {
                    const int first=tick(box.left()), end=tick(box.right());
                    for (int index:editor->_intervals.query(first,end)) {
                        const auto& n=editor->_notes[index];
                        if (n.enabled && n.tick>=first && n.tick<=end) selection.append(index);
                    }
                } else {
                    auto timing = editor->_timingEditor;
                    if (kind==Velocity)
                        timing->_chosen=event->modifiers() & (Qt::ShiftModifier|Qt::ControlModifier)
                            ? timing->selectedEvents() : QSet<TimingEditor::Key>();
                    for (const auto& dot : points) {
                        if (!box.contains(dot.position.toPoint())) continue;
                        if (currentStroke(dot)) timing->_chosen.insert(timing->_rows[dot.stroke].key());
                        if (!selection.contains(dot.index)) selection.append(dot.index);
                    }
                }
                editor->selectIndices(selection,event->modifiers());
            } else if (held.index>=0 && qAbs(event->y()-start.y())>=2) {
                const int delta=dragDelta(event);
                if(!editor->_timingEditor->nudgeEvent(held.index,held.event,kind==Release,delta))
                    QToolTip::showText(event->globalPos(),tr("请停播并在演奏调整模式下拖动。"),this);
            }
        }
        cancel();
    }
    void wheelEvent(QWheelEvent* event) override {
        if (event->modifiers()==Qt::NoModifier && deck->verticalScrollBar()->isVisible()) {
            event->ignore();return;
        }
        // Pass Ctrl+wheel to the same time ruler, including the cursor's x coordinate.
        QApplication::sendEvent(editor->_ruler,event);
    }
public:
    Lane(ControllerDeck* host,Kind type,const QString& text)
        : deck(host),editor(host->editor),kind(type) {
        setObjectName("performanceLane"+QString::number(kind));
        setFocusPolicy(Qt::ClickFocus);
        setAttribute(Qt::WA_OpaquePaintEvent);
        fold=new QToolButton(this);
        fold->setObjectName("foldController"+QString::number(kind));
        fold->setGeometry(0,0,19,collapsedHeight);
        name=new QToolButton(this);
        name->setObjectName("editController"+QString::number(kind));
        name->setGeometry(19,0,gutter-19,collapsedHeight);
        name->setText(text);
        name->setToolTip(offset()?tr("进入演奏调整。上拖推迟，下拖提前。"):
                           tr("在主通道编辑%1，保留当前通道用于对照").arg(text));
        for(auto b:{fold,name})
            b->setStyleSheet("QToolButton{border:0;min-width:0;min-height:0;padding:0px;}"
                             "QToolButton:hover{background:rgba(128,165,200,55);}");
        connect(fold,&QToolButton::clicked,this,[this] {
            deck->folded ^= bit(kind);
            deck->arrange(!compact());
        });
        connect(name,&QToolButton::clicked,this,[this]{ deck->edit(kind); });
    }
    void layoutLane(bool show) {
        if (!show) { hide();return; }
        setMinimumHeight(compact()?collapsedHeight:expandedHeight);
        setMaximumHeight(compact()?collapsedHeight:QWIDGETSIZE_MAX);
        fold->setArrowType(compact()?Qt::RightArrow:Qt::DownArrow);
        fold->setToolTip(compact()?tr("展开%1").arg(name->text()):tr("收起%1").arg(name->text()));
        setVisible(true);
        update();
    }
};

ControllerDeck::ControllerDeck(PerformanceEditor* owner,QWidget* area,QHBoxLayout* tools)
    : QScrollArea(area),editor(owner),lanes(new QSplitter(Qt::Vertical))
{
    setObjectName("performanceControllerDeck");
    setFrameShape(QFrame::NoFrame);
    setMinimumHeight(72);
    setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setWidgetResizable(true);
    lanes->setObjectName("performanceLaneSplitter");
    lanes->setHandleWidth(5);
    lanes->setChildrenCollapsible(false);
    lanes->addWidget(editor->_canvas);
    auto button=new QToolButton;
    button->setObjectName("performanceChannelMenu");
    button->setText(tr("＋ 通道"));
    button->setToolTip(tr("添加或移除对照通道。点通道名称进入编辑。"));
    button->setPopupMode(QToolButton::InstantPopup);
    tools->addWidget(button);
    auto menu=new QMenu(button);
    button->setMenu(menu);
    const QStringList names={tr("力度"),tr("速度"),tr("踏板"),tr("起音偏移"),tr("松键偏移")};
    for (auto kind : {Velocity,Pedal,Tempo,Start,Release}) {
        strips[kind]=new Lane(this,kind,names[kind]);
        lanes->addWidget(strips[kind]);
        strips[kind]->hide();
        auto action=menu->addAction(names[kind]);
        actions[kind]=action;
        action->setObjectName("showController"+QString::number(kind));
        action->setCheckable(true);
        connect(action,&QAction::triggered,this,[this,kind](bool checked) {
            if (kind==primary) return;
            if(checked) {
                extra |= bit(kind);
                folded &= ~bit(kind);
                if (!isVisible()) openEditorArea(editor,"performanceParametersArea");
            } else extra &= ~bit(kind);
            arrange(checked);
        });
    }
    menu->addSeparator();
    auto only=menu->addAction(tr("只留主通道"));
    connect(only,&QAction::triggered,this,[this] {extra=folded=0;arrange(false);});
    auto reset=menu->addAction(tr("恢复通道高度"));
    connect(reset,&QAction::triggered,this,[this] {
        primaryHeight=138;heights={{78,72,68,64,64}};folded=0;arrange(true);
    });
    connect(lanes,&QSplitter::splitterMoved,this,[this] {
        const auto sizes=lanes->sizes();
        if(sizes.front()>0)primaryHeight=sizes.front();
        for (int i=0;i<Count;++i) if ((extra&bit(i)) && !(folded&bit(i))) {
            const int h=sizes[lanes->indexOf(strips[i])];
            if (h>=expandedHeight)heights[i]=h;
        }
    });
    setWidget(lanes);
    connect(editor->_parameter,qOverload<int>(&QComboBox::currentIndexChanged),
            this,&ControllerDeck::changeMain);
    arrange(false);
}

void ControllerDeck::changeMain(int next)
{
    if (next==primary || next<0 || next>Pedal) return;
    if (extra&bit(next)) {
        extra=(extra&~bit(next))|bit(primary);
        folded&=~(bit(primary)|bit(next));
    }
    primary=next;
    arrange(false);
}

void ControllerDeck::edit(int kind)
{
    if (kind==Start || kind==Release) {
        if (folded&bit(kind)) {folded&=~bit(kind);arrange(true);}
        if (!editor->_noteCanvas->isVisible()) openEditorArea(editor,"performanceNotesArea");
        editor->_timingEditor->findChild<QToolButton*>("performanceTimingToggle")->setChecked(true);
        editor->_noteCanvas->setFocus();
    } else {
        editor->_parameter->setCurrentIndex(kind);
        verticalScrollBar()->setValue(0);
        editor->_canvas->setFocus();
    }
}

void ControllerDeck::arrange(bool expand)
{
    QList<int> sizes{primaryHeight};
    int ideal=primaryHeight+editor->_ruler->height();
    for (int i=1;i<lanes->count();++i) {
        auto strip=static_cast<Lane*>(lanes->widget(i));
        const int k=int(std::find(strips.begin(),strips.end(),strip)-strips.begin());
        const bool visible=extra&bit(k);
        strip->layoutLane(visible);
        const int h=(folded&bit(k))?collapsedHeight:heights[k];
        sizes.append(visible?h:0);
        if(visible)ideal+=h+lanes->handleWidth();
        actions[k]->setChecked(visible||primary==k);
        actions[k]->setEnabled(primary!=k);
    }
    if (expand && isVisible()) {
        // Give new lanes room only at the user's request. A short dock
        // scrolls locally instead of imposing its minimum on the main window.
        auto split=editor->_splitter;
        auto outer=split->sizes();
        const int params=split->indexOf(editor->findChild<QWidget*>("performanceParametersArea"));
        const int roll=split->indexOf(editor->findChild<QWidget*>("performanceNotesArea"));
        if (params>=0 && roll>=0) {
            const int add=qMin(ideal-outer[params],outer[roll]-148);
            if(add>0) { outer[params]+=add;outer[roll]-=add;split->setSizes(outer); }
        }
    }
    lanes->setSizes(sizes);
    if(expand) for (int k=0;k<Count;++k)
        if ((extra&bit(k)) && !(folded&bit(k))) ensureWidgetVisible(strips[k],0,0);
    editor->_canvas->update();
}

QVariantMap ControllerDeck::state() const
{
    QVariantList sizeList;
    for(int h:heights)sizeList<<h;
    return {{"rows",extra},{"folded",folded},{"heights",sizeList},{"mainHeight",primaryHeight}};
}
void ControllerDeck::restore(const QVariantMap& settings)
{
    primary=editor->_parameter->currentIndex();
    extra=settings.value("rows").toInt() & ((bit(Count)-1)&~bit(primary));
    folded=settings.value("folded").toInt()&extra;
    primaryHeight=qBound(72,settings.value("mainHeight",138).toInt(),4096);
    const auto sizes=settings.value("heights").toList();
    heights={{78,72,68,64,64}};
    if(sizes.size()==Count)
        for(int i=0;i<Count;++i) heights[i]=qBound(expandedHeight,sizes[i].toInt(),4096);
    verticalScrollBar()->setValue(0);
    arrange(false);
}
void ControllerDeck::refresh(int pos)
{
    if(!extra || !isVisible())return;
    for(int i=0;i<Count;++i) {
        if(!(extra&bit(i)) || (folded&bit(i)))continue;
        if(pos<0)strips[i]->update();
        else strips[i]->update(pos-4,0,9,strips[i]->height());
    }
}
}
#endif

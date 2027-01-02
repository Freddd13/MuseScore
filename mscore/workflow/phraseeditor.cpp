// SPDX-License-Identifier: GPL-2.0-or-later
#include <QDateTime>
#include "libmscore/note.h"
#include "pianotouch.h"
#include "phrasevelocity.h"
#include "arrangementaudition.h"
#include "arrangementcontext.h"
#include "featuregate.h"
#include "mscore/musescore.h"
#include "mscore/seq.h"
#include "mscore/plugin/api/score.h"
#include "mscore/plugin/api/scoreobserver.h"
#include "libmscore/score.h"
#include "libmscore/repeatlist.h"
#include "libmscore/select.h"
#include <QtWidgets>
#include <functional>
namespace Ms {
namespace Phrase {
namespace {
const QStringList roles={"主旋律","内声","伴奏","低音"};
const QStringList shortRoles={"旋","内","伴","低"};
const QColor inks[4]={"#83bff9","#ceb1eb","#97b5c3","#edbf86"};
class CompareGrid final:public QWidget {
    Plan& data;
    int moving=-1;
    bool boxing=false,extending=false;
    QRect area;
    QPoint origin;
    int floorY() const {return height()-45;}
    int bottom(int v) const {return floorY()-qRound(v*(floorY()-22)/127.);}
    int x(int i) const {return 11+int((i+.5)*qMax(1,width()-22)/qMax(1,data.notes.size()));}
    int index(QPoint p) const {
        if(data.notes.isEmpty()||p.x()<11||p.x()>=width()-11) return -1;
        return (p.x()-11)*data.notes.size()/(width()-22);
    }
    void describe(int i) {
        if (i<0 || i>=data.notes.size()) return;
        auto& a=data.notes[i];
        int diff=a.proposed-a.current;
        status(tr("第 %1 小节  ·  %2  ·  谱表 %3 声部 %4  ·  %5   %6 → %7  (%8%9)%10")
            .arg(a.bar).arg(a.name).arg(1+a.track/4).arg(1+a.track%4).arg(roles[a.role])
            .arg(a.current).arg(a.proposed).arg(diff>0?"+":"").arg(diff).arg(a.fixed?tr("  已锁定"):""));
    }
    void drag(QPoint p) {
        int d=p.y()-origin.y();
        if (qAbs(d)<2 && !hasMoved) return;
        auto& a=data.notes[moving];
        hasMoved=true;a.proposed=qBound(1,initial-qRound(d*127./(floorY()-22)),127);
        a.fixed=true;a.edited=true;
        changed();describe(moving);update();
    }
    int initial=0;
    bool hasMoved=false;
public:
    std::function<void(QString)> status;
    std::function<void()> changed;
    int playhead=-1;
    explicit CompareGrid(Plan& d):data(d) {
        setObjectName("phraseGrid");setMouseTracking(true);setMinimumHeight(166);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(tr("逐音力度对照。左灰原值、右蓝建议。拖蓝点微调，右键拖动框选。"));
    }
    void rebuild() {
        moving=-1;boxing=false;playhead=-1;
        setMinimumWidth(qMax(120,22+30*data.notes.size()));unsetCursor();update();
    }
    void paintEvent(QPaintEvent* e) override {
        QPainter g(this);
        const bool dark=palette().window().color().lightness()<130;
        g.fillRect(e->rect(),dark?QColor("#202124"):QColor("#f1f3f5"));
        QColor text=dark?QColor("#e2e4e9"):QColor("#30343a");
        if(data.notes.isEmpty()) {
            g.setPen(text);g.drawText(rect(),Qt::AlignCenter,tr("在谱上选一句，再点「读取选区」或「AI 钉选段」。"));return;
        }
        auto labelFont=font();labelFont.setPixelSize(11);g.setFont(labelFont);
        for(int line:{32,64,96,127}){
            g.setPen(QColor(129,137,148,53));
            g.drawLine(e->rect().left(),bottom(line),e->rect().right(),bottom(line));
        }
        int left=qMax(0,index({qMax(11,e->rect().left()),0})-1);
        // Extend a partial repaint back to the first attack of a chord.
        while (left>0 && data.notes[left-1].tick==data.notes[left].tick) --left;
        for(int i=left;i<data.notes.size() && x(i)<e->rect().right()+24;) {
            int last=i;
            while(last+1<data.notes.size() && data.notes[last+1].tick==data.notes[i].tick) ++last;
            if(last>i) {
                g.setPen(QColor(144,154,170,dark?52:67));
                g.setBrush(QColor(135,149,165,dark?21:22));
                g.drawRoundedRect(QRect(x(i)-13,17,x(last)-x(i)+26,height()-21),4,4);
            }
            i=last+1;
        }
        int cursor=-1;
        for (int i=left;i<data.notes.size();++i) {
            int c=x(i);
            if(c>e->rect().right()+24) break;
            const auto& a=data.notes[i];
            if(a.tick<=playhead && (i+1==data.notes.size()||playhead<data.notes[i+1].tick)) cursor=c;
            if(i==0||a.bar!=data.notes[i-1].bar) {
                g.setPen(QColor(144,150,160,100));g.drawLine(c-14,0,c-14,height());
                g.setPen(text);g.drawText(c-10,13,QString::number(a.bar));
            }
            if(a.picked) g.fillRect(c-13,17,26,height()-18,QColor(87,164,237,47));
            QColor role=inks[a.role];if(!dark)role=role.darker(166);
            g.setPen(Qt::NoPen);
            g.setBrush(dark?QColor("#999fa6"):QColor("#818a96"));
            g.drawRoundedRect(QRect(c-8,bottom(a.current),6,floorY()-bottom(a.current)+2),2,2);
            g.setBrush(dark?QColor("#77b7f6"):QColor("#2777bb"));
            g.drawRoundedRect(QRect(c+1,bottom(a.proposed),7,floorY()-bottom(a.proposed)+2),2,2);
            g.setRenderHint(QPainter::Antialiasing);
            g.setPen(QPen(dark?QColor("#1f282e"):Qt::white,1));
            g.drawEllipse(QPoint(c+4,bottom(a.proposed)),4,4);
            if(a.fixed) {
                g.setPen(QPen(text,1));g.setBrush(Qt::NoBrush);
                g.drawRoundedRect(QRectF(c+3,5,5,8),2.5,2.5);
                g.setBrush(text);g.drawRoundedRect(QRectF(c+1,9,9,6),1,1);
            }
            g.setRenderHint(QPainter::Antialiasing,false);
            g.setPen(text);g.drawText(QRect(c-16,floorY()+5,32,18),Qt::AlignCenter,a.name);
            g.setPen(role);g.drawText(QRect(c-15,height()-22,30,18),Qt::AlignCenter,shortRoles[a.role]);
        }
        if(cursor>0){g.setPen(QColor("#d9ac63"));g.drawLine(cursor+11,16,cursor+11,floorY());}
        if(boxing){g.setPen(QColor("#82bfff"));g.setBrush(QColor(80,150,230,50));g.drawRect(area.normalized());}
    }
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()!=Qt::LeftButton&&e->button()!=Qt::RightButton)return;
        int i=index(e->pos());origin=e->pos();
        extending=e->modifiers()&(Qt::ControlModifier|Qt::ShiftModifier);
        if(e->button()==Qt::RightButton || i<0 || (e->y()<bottom(qMax(data.notes[i].current,data.notes[i].proposed))-8)) {
            boxing=true;area=QRect(origin,origin);update();return;
        }
        if(!extending) for(auto& a:data.notes) a.picked=false;
        auto& a=data.notes[i];a.picked=!a.picked;
        if(!extending && e->x()>=x(i)-1 && qAbs(e->y()-bottom(a.proposed))<=10) {
            moving=i;initial=a.proposed;hasMoved=false;
        }
        describe(i);changed();update();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(boxing){area.setBottomRight(e->pos());update();return;}
        if(moving>=0){drag(e->pos());return;}
        int i=index(e->pos());describe(i);
        setCursor(i>=0&&e->x()>=x(i)-1&&qAbs(e->y()-bottom(data.notes[i].proposed))<10?Qt::SizeVerCursor:Qt::ArrowCursor);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if(boxing) {
            area.setBottomRight(e->pos());
            for(int i=0;i<data.notes.size();++i) {
                auto& a=data.notes[i];
                const int top=bottom(qMax(a.current,a.proposed))-3;
                if(area.normalized().intersects(QRect(x(i)-9,top,19,floorY()-top+3))) a.picked=true;
                else if(!extending) a.picked=false;
            }
            boxing=false;changed();
        }
        if(moving>=0){drag(e->pos());moving=-1;}
        unsetCursor();update();
    }
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()!=Qt::Key_Escape){QWidget::keyPressEvent(e);return;}
        boxing=false;moving=-1;for(auto& a:data.notes)a.picked=false;
        changed();unsetCursor();update();
    }
};
class Editor;
QPointer<Editor> visiblePage;
void repaintRoll()
{
    if (mscore)
        if (auto roll=mscore->findChild<QWidget*>("performanceNoteCanvas"))
            if (roll->isVisible()) roll->update();
}
class Editor final:public QWidget {
    Plan plan;
    CompareGrid* grid;
    RollMarks rollLabels;
    QList<Element*> lastSelection;
    QPointer<Score> score;
    ScoreContentState revision;
    PluginAPI::ScoreObserver observer;
    QLabel *detail,*summary;
    QPushButton *picked,*original,*proposal,*stop,*lock,*apply,*recover;
    QComboBox* role;
    QCheckBox* loop;
    std::array<QSlider*,6> sliders;
    QTimer timer;
    bool valid() const {
        return score && mscore && score==mscore->currentScore() && revision==score->masterScore()->state() && !plan.notes.isEmpty();
    }
    bool ours() const {return score && comparingArrangement(score) && playbackPreviewPrepared(score,"compare/"+plan.id);}
    void endListen() {if(ours()) stopPlaybackPreview(true);}
    void refresh() {
        int n=0,frozen=0,changed=0;
        for(const auto& tone:plan.notes) {
            n+=tone.picked;frozen+=tone.picked&&tone.fixed;changed+=tone.current!=tone.proposed;
        }
        const bool ok=valid();
        summary->setText(!ok?tr("选中一句开始"):tr("第 %1–%2 小节   ·   %3 个音   ·   改动 %4   ·   选中 %5")
            .arg(plan.notes.front().bar).arg(plan.notes.back().bar).arg(plan.notes.size()).arg(changed).arg(n));
        picked->setEnabled(ok&&n);lock->setEnabled(ok&&n);role->setEnabled(ok&&n);
        lock->setText(n&&frozen==n?tr("解锁"):tr("锁定"));
        for(auto b:{original,proposal,apply,recover}) b->setEnabled(ok);
        for(auto s:sliders)s->setEnabled(ok);
        grid->setEnabled(ok);
        rollLabels.clear();
        if(ok) {
            updatePhraseDeltas(score,plan.id,plan.deltas());
            for(const auto& a:plan.notes) rollLabels.insert(a.source,{a.role,a.fixed});
        }
        if (isVisible()) repaintRoll();
        if(!plan.notes.isEmpty()) {
            grid->setProperty("attackCount",plan.notes.size());
            grid->setProperty("firstCurrent",plan.notes.first().current);
            grid->setProperty("firstCandidate",plan.notes.first().proposed);
        }
        grid->update();
    }
    void shape() {
        std::array<int,6> controls;
        for(int i=0;i<6;++i)controls[i]=sliders[i]->value();
        plan.adjust(controls);refresh();
    }
    void listen(bool proposed) {
        if(!valid())return;
        const auto deltas=plan.deltas();
        auto source=playbackPreviewPrepared(score,"compare/"+plan.id) ? ArrangementMaterial{score,&observer} : arrangementMaterial(&observer,score,true);
        if(!source.score){detail->setText(tr("正在读取乐句，请稍后重试。"));return;}
        auto result=compareArrangement(score,source.score,{plan.id},{},int(proposed),
            {{"start",plan.start},{"end",plan.end},{"loop",loop->isChecked()}},&deltas);
        if(result.contains("error")) {detail->setText(result["error"].toString());return;}
        original->setChecked(!proposed);proposal->setChecked(proposed);
        QString label=proposed?tr("正在听建议力度"):tr("正在听原力度");
        for(const auto& a:plan.notes) if(a.picked) {
            label+=tr("   ·   %1   %2    %3 → %4  (%5%6)%7").arg(a.name,roles[a.role])
                .arg(a.current).arg(a.proposed).arg(a.proposed>a.current?"+":"").arg(a.proposed-a.current)
                .arg(a.fixed?tr("  已锁定"):"");
            break;
        }
        detail->setText(label);
    }
    void write(bool partial,bool restore) {
        if(!valid())return;
        endListen();
        if(seq&&seq->isPlaying())seq->stopWait();
        if(seq && !seq->isPlaying())seq->synchronizeStoppedGui();
        if(!valid()||(seq&&!seq->backgroundRenderingIdle())){
            detail->setText(tr("正在结束播放，请等播放线停下再采用。"));return;
        }
        const int count=plan.write(score,partial,restore);
        revision=score->masterScore()->state();
        refresh();
        detail->setText((restore?tr("已恢复 %1 个音。"):tr("已调整 %1 个音并记录角色与锁定。")).arg(count)+tr("  Ctrl+Z 撤销。"));
    }
public:
    const RollMarks* rollMarks(Score* s) const {
        return s==score && isVisible() && valid() ? &rollLabels : nullptr;
    }
    void hideEvent(QHideEvent* e) override {
        if (visiblePage==this) visiblePage.clear();
        QWidget::hideEvent(e);
        repaintRoll();
    }
    void showEvent(QShowEvent* e) override {
        QWidget::showEvent(e);
        visiblePage=this;
        repaintRoll();
    }
    void syncSelection() {
        if (!valid() || lastSelection==score->selection().elements()) return;
        // The passage stays pinned while the user edits a smaller selection.
        lastSelection=score->selection().elements();
        int count=0;
        for (auto& note:plan.notes) {
            note.picked=note.source->selected();
            if (note.picked) ++count;
        }
        refresh();
        if (count) detail->setText(tr("乐句内已选 %1 个音，可指定角色、锁定或采用。").arg(count));
    }
    void read(bool pin) {
        auto s=mscore->currentScore();
        if(!s) return;
        auto scope=pin?s->property("kumoAiPin").toMap()["scope"].toMap():QVariantMap{};
        if(pin && scope.isEmpty()) {detail->setText(tr("请先在 AI 协作中钉选乐句。"));return;}
        PluginAPI::Score wrapper(s);observer.setScore(&wrapper);
        auto marks=s->property("kumoVelocityRoleSelection").toMap();
        if(marks["snapshotId"]!=observer.analysisContentRevision())marks.clear();
        Plan fresh;
        if(!fresh.collect(s,scope,marks)) {
            detail->setText(tr("先在乐谱上选有起音的一句，再点「读取选区」。"));return;
        }
        endListen();plan=std::move(fresh);score=s;
        lastSelection=s->selection().elements();
        revision=s->masterScore()->state();
        grid->rebuild();shape();
        detail->setText(tr("左灰为原力度，右蓝为建议。拖蓝点微调并锁定，右键框选后可改角色。"));
    }
    void open() {
        if(!valid()) {
            const auto s=mscore->currentScore();
            if(s&&(!s->selection().noteList().empty()||s->selection().isRange()))read(false);
            else if(s&&!s->property("kumoAiPin").toMap().isEmpty())read(true);
        }
        refresh();
    }
    Editor() {
        auto body=new QHBoxLayout(this);body->setContentsMargins(8,4,8,6);body->setSpacing(12);
        auto left=new QVBoxLayout;left->setSpacing(5);body->addLayout(left,1);
        auto top=new QHBoxLayout;top->setSpacing(5);left->addLayout(top);
        auto button=[this](QBoxLayout* box,QString label,QString name,std::function<void()> f){
            auto b=new QPushButton(label);b->setObjectName("phrase"+name);b->setFocusPolicy(Qt::NoFocus);
            box->addWidget(b);connect(b,&QPushButton::clicked,this,[f]{f();});return b;
        };
        button(top,tr("读取选区"),"Read",[this]{read(false);});
        button(top,tr("AI 钉选段"),"Pinned",[this]{read(true);});
        summary=new QLabel;summary->setWordWrap(true);summary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        top->addWidget(summary,1);
        role=new QComboBox;role->setObjectName("phraseRole");role->addItem(tr("指定角色"));role->addItems(roles);
        connect(role,QOverload<int>::of(&QComboBox::activated),this,[this](int i){
            if(!i)return;
            for(auto& a:plan.notes)if(a.picked){a.role=Role(i-1);a.manual=true;}
            role->setCurrentIndex(0);shape();
            detail->setText(tr("已把选中音设为%1。锁定的力度保持原值。").arg(roles[i-1]));
        });
        top->addWidget(role);
        lock=button(top,tr("锁定"),"Lock",[this]{
            bool freeze=std::any_of(plan.notes.begin(),plan.notes.end(),[](const Tone& n){return n.picked&&!n.fixed;});
            for(auto& a:plan.notes)if(a.picked) {a.fixed=freeze;if(freeze&&!a.edited)a.proposed=a.current;else if(!freeze)a.edited=false;}
            shape();
        });
        auto area=new QScrollArea;area->setWidgetResizable(true);area->setFrameShape(QFrame::NoFrame);
        grid=new CompareGrid(plan);area->setWidget(grid);left->addWidget(area,1);
        area->setMinimumHeight(185);
        detail=new QLabel;detail->setWordWrap(true);detail->setMinimumHeight(18);detail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        left->addWidget(detail);
        grid->status=[this](QString text){detail->setText(text);};
        grid->changed=[this]{refresh();};
        auto controls=new QHBoxLayout;controls->setSpacing(5);left->addLayout(controls);
        original=button(controls,tr("原力度"),"Original",[this]{listen(false);});original->setCheckable(true);
        proposal=button(controls,tr("建议力度"),"Proposed",[this]{listen(true);});proposal->setCheckable(true);
        stop=button(controls,tr("停止"),"Stop",[this]{endListen();});stop->setEnabled(false);
        loop=new QCheckBox(tr("循环"));loop->setChecked(true);controls->addWidget(loop);
        connect(loop,&QCheckBox::toggled,this,[this](bool on){if(ours())setPlaybackPreviewLoop(score,on);});
        controls->addStretch();
        picked=button(controls,tr("采用选中音"),"Selected",[this]{write(true,false);});
        apply=button(controls,tr("采用整句"),"Apply",[this]{write(false,false);});
        apply->setStyleSheet("QPushButton:enabled{background:#305b84;color:white;border:1px solid #508bc3;border-radius:4px;padding:4px 8px;}");
        recover=button(controls,tr("恢复原力度"),"Restore",[this]{write(false,true);});
        recover->setToolTip(tr("恢复这句第一次采用前的力度和保存方式，可撤销。"));
        auto settings=new QGridLayout;settings->setHorizontalSpacing(8);settings->setVerticalSpacing(6);
        body->addLayout(settings);
        auto title=new QLabel(tr("声部平衡"));auto f=title->font();f.setBold(true);title->setFont(f);
        settings->addWidget(title,0,0,1,3);
        const int defaults[]={2,-1,-3,0,2,100};
        for(int i=0;i<6;++i) {
            auto label=new QLabel(i<4?roles[i]:i==4?tr("乐句起伏"):tr("采用强度"));
            if(i<4&&palette().window().color().lightness()<130)label->setStyleSheet("color:"+inks[i].name());
            auto slider=sliders[i]=new QSlider(Qt::Horizontal);
            slider->setObjectName(QString("phraseAmount%1").arg(i));
            slider->setRange(i<4?-24:0,i==5?100:24);slider->setMinimumWidth(130);slider->setMaximumWidth(190);
            slider->setValue(defaults[i]);
            auto value=new QLabel;value->setMinimumWidth(36);value->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
            auto set=[i,value](int v){value->setText(i==5?QString("%1%").arg(v):QString("%1%2").arg(v>0?"+":"").arg(v));};
            set(defaults[i]);
            connect(slider,&QSlider::valueChanged,this,[this,set](int v){set(v);shape();});
            settings->addWidget(label,i+1,0);settings->addWidget(slider,i+1,1);settings->addWidget(value,i+1,2);
        }
        auto row=new QHBoxLayout;settings->addLayout(row,7,0,1,3);
        button(row,tr("重置建议"),"Reset",[this]{
            const int values[]={2,-1,-3,0,2,100};
            for(int i=0;i<6;++i)sliders[i]->setValue(values[i]);
            shape();
        });
        button(row,tr("钢琴响应…"),"Touch",[this]{PianoTouch::open(this);});
        auto piano = new QLabel;
        piano->setObjectName("phrasePianoName");
        piano->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto caption=font();caption.setPixelSize(11);piano->setFont(caption);
        piano->setForegroundRole(QPalette::WindowText);
        row->addWidget(piano,1);
        settings->setRowStretch(8,1);refresh();
        connect(&timer,&QTimer::timeout,this,[this,piano,nextName=qint64(0)]() mutable {
            if(!isVisible())return;
            const auto now=QDateTime::currentMSecsSinceEpoch();
            if (now>=nextName && !(seq && seq->isPlaying())) {
                nextName=now+2000;
                const auto name=PianoTouch::currentPianoName(mscore->currentScore());
                piano->setToolTip(name);
                const auto instrument=name.section(QChar(0x00b7),0,0).trimmed();
                QString shortName=instrument;
                if (piano->fontMetrics().horizontalAdvance(name)<=piano->width()) shortName=name;
                else if (instrument.contains("CFX",Qt::CaseInsensitive)) shortName="CFX";
                else if (instrument.contains("Pianoteq",Qt::CaseInsensitive)) shortName="Pianoteq";
                else if (instrument.startsWith("FluidR3",Qt::CaseInsensitive)) shortName="FluidR3";
                piano->setText(piano->fontMetrics().elidedText(shortName,Qt::ElideRight,piano->width()));
            }
            syncSelection();
            if(score!=mscore->currentScore() || (!plan.notes.isEmpty()&&!valid())) {
                endListen();plan={};score=mscore->currentScore();grid->rebuild();refresh();
                detail->setText(tr("乐谱已切换或修改。请选择要处理的乐句。"));
            }
            const bool listening=ours()&&seq&&seq->isPlaying();
            stop->setEnabled(listening);
            if(!listening){original->setChecked(false);proposal->setChecked(false);}
            int position=listening?score->masterScore()->repeatList().utick2tick(seq->getCurEventTick()):-1;
            if(grid->playhead!=position){grid->playhead=position;grid->update();}
        });
        timer.start(55);
    }
};
}
const RollMarks* visibleMarks(Score* s)
{
    return visiblePage ? visiblePage->rollMarks(s) : nullptr;
}
void drawRollMark(QPainter& painter, const QRectF& rect, const RollMark& tag, bool compact)
{
    if (rect.width()<5 || rect.height()<5) return;
    painter.save();
    const QColor ink=inks[tag.role];
    const bool label=!compact && rect.height()>=10 && rect.width()>21;
    const qreal y=rect.center().y();
    const qreal right=rect.right()-1;
    if (label) {
        const int w=tag.fixed && rect.width()>30 ? 23 : 13;
        const QRectF r(right-w,y-5,w,10);
        painter.fillRect(r,QColor(24,28,33,233));
        auto font=painter.font();font.setPixelSize(10);painter.setFont(font);
        painter.setPen(ink);
        painter.drawText(r.adjusted(0,0,13-w,0),Qt::AlignCenter,shortRoles[tag.role]);
        if(w==23) {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setBrush(Qt::NoBrush);
            painter.drawArc(QRectF(right-7,y-4,4,6),0,180*16);
            painter.fillRect(QRectF(right-8,y-1,6,4),ink);
        }
    } else {
        painter.fillRect(QRectF(right-3,rect.top()+1,3,rect.height()-2),QColor("#242629"));
        painter.fillRect(QRectF(right-3,rect.top()+1,2,rect.height()-2),ink);
    }
    painter.restore();
}
}
void addPhraseAction(QMenu* menu) {
    auto action=new QAction(QObject::tr("乐句力度"),menu->parentWidget());
    action->setObjectName("kumoPhraseAction");action->setCheckable(true);
    markPersonalAction(action);menu->addAction(action);
    QObject::connect(action,&QAction::triggered,action,[action](bool checked){
        if(!personalFeaturesEnabled()||!mscore)return;
        auto dock=mscore->findChild<QDockWidget*>("kumoPhraseDock");
        if(!dock) {
            dock=new QDockWidget(QObject::tr("乐句力度"),mscore);
            dock->setObjectName("kumoPhraseDock");dock->setWidget(new Phrase::Editor);
            dock->setAllowedAreas(Qt::BottomDockWidgetArea|Qt::TopDockWidgetArea);
            auto roll=mscore->findChild<QDockWidget*>("performanceEditorDock");
            // In the performance workspace both tools need the horizontal
            // axis. Stack once, then leave any manual placement alone.
            if (roll && roll->isVisible() && !roll->isFloating() &&
                mscore->property("kumoWorkspaceView").toString()=="daw" &&
                mscore->dockWidgetArea(roll)==Qt::BottomDockWidgetArea) {
                const int height=roll->height();
                const int phrase=qBound(280,height/3,340);
                mscore->splitDockWidget(roll,dock,Qt::Vertical);
                mscore->resizeDocks({roll,dock},{qMax(180,height-phrase),phrase},Qt::Vertical);
            } else mscore->addDockWidget(Qt::BottomDockWidgetArea,dock);
            QObject::connect(dock,&QDockWidget::visibilityChanged,action,&QAction::setChecked);
        }
        if(!checked){dock->hide();return;}
        dock->show();dock->raise();static_cast<Phrase::Editor*>(dock->widget())->open();
    });
}
}

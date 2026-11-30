// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include "spectrumchords.h"
#include "spectrumpane.h"
#include "performanceeditor.h"
#include "performanceview.h"
#include "mscore/workflow/controlflowlayout.h"
#include "mscore/workflow/documentsettings.h"
#include "mscore/workflow/toolicons.h"
#include "libmscore/score.h"
#include <QtWidgets>
#include <QJsonDocument>
#include <functional>
#include <algorithm>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
namespace Ms {
namespace {
QString timeText(double ms) {
    const qint64 value=qMax<qint64>(0,qRound64(ms));
    return QString("%1:%2.%3").arg(value/60000).arg(value/1000%60,2,10,QChar('0')).arg(value%1000,3,10,QChar('0'));
}
class ChordEdit final : public QUndoCommand {
    std::function<void(const QVariantMap&)> write;QVariantMap before,after;
public:
    ChordEdit(std::function<void(const QVariantMap&)> f,QVariantMap old,QVariantMap next):write(std::move(f)),before(std::move(old)),after(std::move(next)){}
    void undo() override {write(before);}void redo() override {write(after);}
};
}
SpectrumChordControls::SpectrumChordControls(SpectrumPane* value):QWidget(value),pane(value)
{
    setObjectName("spectrumChordControls");auto layout=new QVBoxLayout(this);layout->setContentsMargins(4,4,4,4);layout->setSpacing(6);
    auto description=new QLabel(tr("从当前录音识别和弦。点结果可定位试听，名称可直接修改；结果随乐谱保存。"),this);description->setWordWrap(true);layout->addWidget(description);
    auto controls=new ControlFlowLayout;layout->addLayout(controls);
    range=new QComboBox(this);range->setObjectName("spectrumChordRange");range->addItems({tr("整条录音"),tr("当前可见片段"),tr("循环选段")});controls->addWidget(range);
    const auto button=[&](const char* id,const QString& text,const QString& icon){auto b=new QToolButton(this);b->setObjectName(id);b->setText(text);setComponentToolIcon(b,icon);b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);controls->addWidget(b);return b;};
    analyseButton=button("spectrumChordAnalyse",tr("识别和弦"),"chord");cancel=button("spectrumChordCancel",tr("取消"),"stop");
    progress=new QProgressBar(this);progress->setFixedHeight(4);progress->setTextVisible(false);layout->addWidget(progress);
    status=new QLabel(tr("使用随包的 Chordino 离线识别。"),this);status->setObjectName("spectrumChordStatus");status->setWordWrap(true);layout->addWidget(status);
    list=new QTreeWidget(this);list->setObjectName("spectrumChordResults");list->setHeaderLabels({tr("录音时间"),tr("和弦")});list->setRootIsDecorated(false);list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setMinimumHeight(110);list->setMaximumHeight(160);list->header()->setSectionResizeMode(0,QHeaderView::ResizeToContents);list->header()->setStretchLastSection(true);
    auto edit=new ControlFlowLayout;layout->addLayout(edit);
    name=new QLineEdit(this);name->setObjectName("spectrumChordName");name->setPlaceholderText(tr("和弦名，如 B7 或 C/E"));name->setMaximumWidth(200);edit->addWidget(name);
    const auto operation=[&](const char* id,const QString& text,const QString& icon){auto b=new QToolButton(this);b->setObjectName(id);b->setText(text);setComponentToolIcon(b,icon);b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);edit->addWidget(b);return b;};
    play=operation("spectrumChordPlay",tr("从这里播放"),"play");rename=operation("spectrumChordRename",tr("修改名称"),"pencil");
    add=operation("spectrumChordAdd",tr("在光标处添加"),"add");remove=operation("spectrumChordDelete",tr("删除此段"),"delete");clear=operation("spectrumChordClear",tr("清空结果"),"delete");
    undo=operation("spectrumChordUndo",tr("撤销修改"),"undo");redo=operation("spectrumChordRedo",tr("重做"),"redo");
    visible=new QCheckBox(tr("在频谱顶部显示和弦"),this);visible->setChecked(DocumentSettings().value("spectrum/showAudioChords",true).toBool());layout->addWidget(visible);layout->addWidget(list);layout->addStretch();
    connect(analyseButton,&QToolButton::clicked,this,&SpectrumChordControls::analyse);
    connect(cancel,&QToolButton::clicked,this,[this]{cancelled=true;process.kill();});
    connect(rename,&QToolButton::clicked,this,&SpectrumChordControls::renameSelected);connect(remove,&QToolButton::clicked,this,&SpectrumChordControls::removeSelected);connect(add,&QToolButton::clicked,this,&SpectrumChordControls::addAtCursor);
    connect(clear,&QToolButton::clicked,this,[this]{auto next=data;next["items"]=QVariantList();replace(next);});
    connect(undo,&QToolButton::clicked,&edits,&QUndoStack::undo);connect(redo,&QToolButton::clicked,&edits,&QUndoStack::redo);
    connect(&edits,&QUndoStack::canUndoChanged,undo,&QWidget::setEnabled);connect(&edits,&QUndoStack::canRedoChanged,redo,&QWidget::setEnabled);
    connect(visible,&QCheckBox::toggled,this,[this](bool on){DocumentSettings(owner).setValue("spectrum/showAudioChords",on);pane->_canvas->update();pane->_editor->update();if(auto canvas=pane->_editor->findChild<QWidget*>("performanceNoteCanvas"))canvas->update();});
    connect(list,&QTreeWidget::itemSelectionChanged,this,[this]{const int row=selectedRow();if(row>=0){const auto chord=data.value("items").toList().value(row).toMap();name->setText(chord.value("label").toString());pane->seekSource(chord.value("from").toDouble());pane->_canvas->update();}refresh();});
    connect(play,&QToolButton::clicked,this,[this]{const int row=selectedRow();if(row<0)return;pane->seekSource(data.value("items").toList()[row].toMap().value("from").toDouble());if(!pane->sourceTransportActive())pane->playSource();});
    connect(&process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus){finished(code);});
    connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart){refresh();status->setText(tr("找不到随包和弦识别程序，请使用完整程序包。"));}});
    connect(&process,&QProcess::readyReadStandardError,this,[this]{progressText+=process.readAllStandardError();int end;while((end=progressText.indexOf('\n'))>=0){auto line=progressText.left(end);progressText.remove(0,end+1);if(line.startsWith("KUMO_CHORD_PROGRESS=")){int value=line.mid(20).toInt();progress->setValue(qBound(0,value,99));status->setText(value>=80?tr("正在整理和弦进行…"):tr("正在识别和弦 %1%").arg(value));}}});
    for(auto widget:findChildren<QWidget*>())widget->installEventFilter(this);
    refresh();
}
SpectrumChordControls::~SpectrumChordControls(){disconnect(&process,nullptr,this,nullptr);if(process.state()!=QProcess::NotRunning){process.kill();process.waitForFinished(1000);}}
QString SpectrumChordControls::key() const {return "spectrum/audioChords/"+trackId+"/"+identity.value("fingerprint",QString::number(identity.value("size").toLongLong())).toString();}
int SpectrumChordControls::selectedRow() const {return list->currentItem()?list->indexOfTopLevelItem(list->currentItem()):-1;}
void SpectrumChordControls::setContext(Score* score,const QVariantMap& track,const QString& file)
{
    const auto nextOwner=score?score->masterScore():nullptr;const auto id=track.value("id").toString();
    if(owner!=nextOwner||trackId!=id||path!=file||identity.value("fingerprint")!=track.value("identity").toMap().value("fingerprint")) {
        if(process.state()!=QProcess::NotRunning){cancelled=true;process.kill();}
        owner=nextOwner;trackId=id;path=file;identity=track.value("identity").toMap();stored.clear();edits.clear();
        QSignalBlocker b(visible);visible->setChecked(DocumentSettings(owner).value("spectrum/showAudioChords",true).toBool());
    }
    reload();refresh();
}
void SpectrumChordControls::reload()
{
    const auto value=owner?DocumentSettings(owner).value(key()).toMap():QVariantMap();
    const auto text=QString::fromUtf8(QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact));
    if(text==stored)return;stored=text;data=value;
    const int row=selectedRow();QSignalBlocker block(list);list->clear();
    const auto items=data.value("items").toList();for(const auto& v:items){const auto c=v.toMap();new QTreeWidgetItem(list,{timeText(c.value("from").toDouble())+"–"+timeText(c.value("until").toDouble()),c.value("label").toString()});}
    if(row>=0&&row<list->topLevelItemCount())list->setCurrentItem(list->topLevelItem(row));
    pane->_canvas->update();pane->_editor->update();if(auto canvas=pane->_editor->findChild<QWidget*>("performanceNoteCanvas"))canvas->update();
}
void SpectrumChordControls::setData(const QVariantMap& value){DocumentSettings(owner).setValue(key(),value);reload();refresh();}
void SpectrumChordControls::replace(const QVariantMap& value){if(!owner||trackId.isEmpty()||value==data)return;edits.push(new ChordEdit([this](const QVariantMap& v){setData(v);},data,value));}
void SpectrumChordControls::refresh()
{
    const bool busy=process.state()!=QProcess::NotRunning,selected=selectedRow()>=0,available=owner&&!path.isEmpty()&&!trackId.isEmpty();
    analyseButton->setEnabled(available&&!busy);cancel->setVisible(busy);progress->setVisible(busy);range->setEnabled(!busy);
    add->setEnabled(available&&!busy);clear->setEnabled(!busy&&!data.value("items").toList().isEmpty());
    play->setEnabled(selected&&!busy);rename->setEnabled(selected&&!busy);remove->setEnabled(selected&&!busy);
    undo->setEnabled(!busy&&edits.canUndo());redo->setEnabled(!busy&&edits.canRedo());
    if(!busy)status->setText(!available?tr("先在原曲参考中打开音频，再选择要分析的音轨。"):tr("%1 段和弦 · Chordino 离线识别 · Ctrl+S 随谱保存").arg(data.value("items").toList().size()));
}
void SpectrumChordControls::analyse()
{
    if(!owner||path.isEmpty()||process.state()!=QProcess::NotRunning)return;
    double from=0,until=0;
    if(range->currentIndex()==1){from=qMax(0.,pane->timeAtX(PerformanceViewport::gutter));until=qMax(from,pane->timeAtX(pane->sourceWidth()-PerformanceViewport::rightMargin));}
    if(range->currentIndex()==2){if(pane->_a<0||pane->_b<=pane->_a){status->setText(tr("先在频谱中拖出循环选段，再点识别。"));return;}from=pane->_a;until=pane->_b;}
    jobOwner=owner;jobTrack=trackId;jobIdentity=identity;cancelled=false;progressText.clear();progress->setValue(0);
    QString program=QCoreApplication::applicationDirPath()+"/KumoChordAnalyzer";
#ifdef Q_OS_WIN
    program+=".exe";process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a){a->flags|=CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS;});
#endif
    process.setProgram(program);process.setArguments({"--from",QString::number(from,'f',3),"--until",QString::number(until,'f',3),path});process.start();refresh();status->setText(tr("正在读取录音并识别和弦…"));
}
void SpectrumChordControls::finished(int code)
{
    const auto raw=process.readAllStandardOutput();refresh();if(cancelled){status->setText(tr("识别已取消，已有结果保留。"));return;}
    if(jobOwner!=owner||jobTrack!=trackId)return;
    const auto value=QJsonDocument::fromJson(raw).toVariant().toMap();
    if(code||!value.contains("items")){status->setText(value.value("error",tr("和弦识别未完成，请重新尝试。")).toString());return;}
    auto next=value;next["identity"]=jobIdentity;next["automaticItems"]=value.value("items");replace(next);status->setText(tr("识别完成：%1 段。点一项可定位，修改名称后点“修改名称”。").arg(value.value("items").toList().size()));
}
void SpectrumChordControls::renameSelected(){const int row=selectedRow();if(row<0||name->text().trimmed().isEmpty())return;auto next=data;auto items=next.value("items").toList();auto c=items[row].toMap();c["label"]=name->text().trimmed();c["manual"]=true;items[row]=c;next["items"]=items;replace(next);}
void SpectrumChordControls::removeSelected(){const int row=selectedRow();if(row<0)return;auto next=data;auto items=next.value("items").toList();items.removeAt(row);next["items"]=items;replace(next);}
void SpectrumChordControls::addAtCursor()
{
    if(name->text().trimmed().isEmpty()){name->setFocus();return;}
    auto next=data;auto items=next.value("items").toList();
    const double at=qMax(0.,pane->sourcePosition());
    const double duration=pane->_audio?pane->_audio->property("duration").toDouble():0;
    double end=qMin(at+2000.,duration);
    for(int i=0;i<items.size();++i){
        auto chord=items[i].toMap();const double begin=chord.value("from").toDouble(),until=chord.value("until").toDouble();
        if(qAbs(begin-at)<1.){chord["label"]=name->text().trimmed();chord["manual"]=true;items[i]=chord;next["items"]=items;replace(next);return;}
        if(begin>at)end=qMin(end,begin);
        else if(until>at){end=until;chord["until"]=at;items[i]=chord;}
    }
    if(end<=at)return;
    items.append(QVariantMap{{"from",at},{"until",end},{"label",name->text().trimmed()},{"manual",true}});
    std::sort(items.begin(),items.end(),[](const QVariant& a,const QVariant& b){return a.toMap().value("from").toDouble()<b.toMap().value("from").toDouble();});
    next["items"]=items;replace(next);
}
bool SpectrumChordControls::eventFilter(QObject* object,QEvent* event)
{
    if(event->type()!=QEvent::KeyPress&&event->type()!=QEvent::ShortcutOverride)return false;
    if(object==name)return false;const auto key=static_cast<QKeyEvent*>(event);
    const bool back=key->matches(QKeySequence::Undo),forward=key->matches(QKeySequence::Redo);
    if((back&&edits.canUndo())||(forward&&edits.canRedo())){event->accept();if(event->type()==QEvent::KeyPress&&!key->isAutoRepeat()){if(back)edits.undo();else edits.redo();}return true;}
    return false;
}
void SpectrumChordControls::paint(QPainter& painter,const QRectF& bounds,bool overlay)
{
    Q_UNUSED(overlay);
    if(!visible->isChecked()||data.value("items").toList().isEmpty())return;
    painter.save();painter.setClipRect(bounds);const double top=bounds.top()+2,height=21;
    for(const auto& v:data.value("items").toList()){
        const auto c=v.toMap();const auto x=[&](double ms){return pane->xAtTime(ms);};
        const double left=x(c.value("from").toDouble()),right=x(c.value("until").toDouble());
        if(right<bounds.left()||left>bounds.right())continue;
        const QRectF rect(qMax(bounds.left(),left),top,qMin(bounds.right(),right)-qMax(bounds.left(),left),height);
        auto fill=palette().color(QPalette::Base);fill.setAlpha(215);painter.fillRect(rect,fill);painter.setPen(palette().color(QPalette::Text));
        painter.drawLine(QPointF(left,top),QPointF(left,top+height));
        painter.drawText(rect.adjusted(4,0,-3,0),Qt::AlignLeft|Qt::AlignVCenter,painter.fontMetrics().elidedText(c.value("label").toString(),Qt::ElideRight,qMax(0,int(rect.width())-7)));
    }
    painter.restore();
}
}

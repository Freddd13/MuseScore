// SPDX-License-Identifier: GPL-2.0-or-later
#include "pianotouch.h"
#include "audiocalibration.h"
#include "scoremixstate.h"
#include "sharedpiano.h"
#include "featuregate.h"
#include "arrangement.h"
#include "arrangementcontext.h"
#include "vstpanel.h"
#include "mscore/musescore.h"
#include "mscore/seq.h"
#include "mscore/preferences.h"
#include "mscore/plugin/api/score.h"
#include "mscore/plugin/api/scoreobserver.h"
#include "audio/exports/exportmidi.h"
#include "audio/midi/msynthesizer.h"
#include "audio/midi/synthesizer.h"
#include "libmscore/instrument.h"
#include "libmscore/chord.h"
#include "libmscore/segment.h"
#include "libmscore/note.h"
#include <QtWidgets>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
namespace Ms { namespace PianoTouch {
namespace {
constexpr auto intent="kumo.phraseVelocity.v1";
constexpr auto group="kumo/touch/v1/";
struct Source {
    QString label,key;
    int channel=-1;
};
Source identify(Score* score,int requested) {
    if(!synti||!score)return {};
    for(const auto& m:score->masterScore()->midiMapping()) {
        auto c=m.articulation();
        if(!c || (requested>=0?c->channel()!=requested:!isPianoChannel(score,c))) continue;
        auto instance=commonPianoFromCurrent(score,c);
        auto descriptor=instance["source"].toMap()["plugin"].toMap();
        auto name=descriptor["name"].toString();
        QVariantMap state{{"engine",c->synti()},{"bank",c->bank()},{"program",c->program()},
                          {"chorus",c->chorus()},{"reverb",c->reverb()}};
        // Patch state and FX matter. A new title, playback cursor or a gain
        // change does not produce a new instrument.
        if(!activeCommonPianoName(score,c).isEmpty())
            state["shared"]=pianoSettingsForScore(score)["instance"];
        const auto rack=score->masterScore()->synthesizerState().group("KumoVST");
        if(!rack.empty()) {
            const auto data=QJsonDocument::fromJson(rack.front().data.toUtf8()).toVariant().toMap();
            for(const auto& row:data["slots"].toList()) {
                auto slot=row.toMap();
                if(c->synti()=="KumoVST"&&slot["id"].toInt()==c->bank()) {
                    slot.remove("id");state["preset"]=slot;
                    name=slot["source"].toMap()["plugin"].toMap()["name"].toString();
                }
            }
            state["masterEffects"]=data["masterEffects"];
        }
        if(descriptor.value("format")=="SF2"||name.isEmpty()) {
            QStringList banks;
            if(auto fluid=synti->synthesizer("Fluid"))
                for(const auto& font:fluid->soundFontsInfo())banks<<font.fileName;
            state["soundfonts"]=banks;
            if(!banks.isEmpty())name=QFileInfo(banks.front()).completeBaseName()+"  ·  "+name;
        }
        QVariantList effects;
        for(const auto& g:synti->mixState()) {
            QVariantList values;
            for(const auto& v:g)if(g.name()!="master"||v.id!=2)values<<QVariantMap{{"id",v.id},{"value",v.data}};
            effects<<QVariantMap{{"effect",g.name()},{"parameters",values}};
        }
        state["effects"]=effects;
        const auto id=QString::fromLatin1(QCryptographicHash::hash(QJsonDocument::fromVariant(state).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
        if(name.isEmpty())name=c->synti();
        return {name,QString(group)+id,c->channel()};
    }
    return {};
}
QVariantMap profile(const QString& key) {
    if(key.isEmpty()||!QSettings().contains(key+"/plot"))return {};
    return QJsonDocument::fromJson(qUncompress(QSettings().value(key+"/plot").toByteArray())).toVariant().toMap();
}
using Curve=std::array<uchar,128>;
struct Table {
    QVector<QPair<int,Curve>> zones;
    int velocity(int pitch,int v) const {
        if(zones.isEmpty()||v<1||v>127)return v;
        auto hi=zones.cbegin();
        while(hi!=zones.cend()&&hi->first<pitch)++hi;
        if(hi==zones.cend())return zones.back().second[v];
        if(hi==zones.cbegin())return hi->second[v];
        auto lo=hi-1;
        return qRound(lo->second[v]+double(pitch-lo->first)*(hi->second[v]-lo->second[v])/(hi->first-lo->first));
    }
    void load(const QVariantMap& data) {
        zones.clear();
        for(auto value:data["rows"].toList()) {
            const auto row=value.toMap();
            QVector<double> x,y;
            for(auto point:row["points"].toList()) {
                int v=point.toMap()["velocity"].toInt();
                double db=point.toMap()["dB"].toDouble();
                if(!std::isfinite(db)||v<1||v>127||(!x.empty()&&v<=x.back()))break;
                x.append(v);y.append(y.isEmpty()?db:qMax(y.back(),db));
            }
            if(x.size()!=12||y.back()-y.front()<6)continue;
            // Aim for an even rise in perceived level between this register's
            // own soft and loud endpoints. Only correct part of the departure.
            Curve curve{};
            for(int v=1;v<128;++v) {
                double u=qBound(0.,(v-x.front())/(x.back()-x.front()),1.);
                const double db=y.front()+(y.back()-y.front())*(std::log1p(5.*u)/std::log(6.));
                auto hi=std::lower_bound(y.begin(),y.end(),db);
                int j=qBound(1,int(hi-y.begin()),y.size()-1);
                const double inv=x[j-1]+(db-y[j-1])*(x[j]-x[j-1])/qMax(.001,y[j]-y[j-1]);
                int mapped=v<=x.front()||v==127?v:v+qBound(-8,qRound(.45*(inv-v)),8);
                curve[v]=uchar(qBound(qMax(1,int(curve[v-1])),mapped,127));
            }
            zones.append(qMakePair(row["pitch"].toInt(),curve));
        }
    }
};
struct Application {
    std::unordered_map<int,Table> profiles;
    std::unordered_set<const Note*> eligible;
    void index(Score* score,Score* source) {
        profiles.clear();eligible.clear();
        if(!personalFeaturesEnabled()||!score||!source||!synti)return;
        auto marks=QJsonDocument::fromJson(score->masterScore()->metaTag(intent).toUtf8()).toVariant().toMap();
        if(marks.isEmpty())return;
        QSettings settings;
        if(!settings.value("kumo/touch/hasProfiles",false).toBool())return;
        for(const auto& m:score->masterScore()->midiMapping()) {
            auto c=m.articulation();
            if(!c||!isPianoChannel(score,c))continue;
            auto key=identify(score,c->channel()).key;
            if(!settings.contains(key+"/plot")||!settings.value(key+"/enabled",true).toBool())continue;
            profiles[c->channel()].load(profile(key));
        }
        if(profiles.empty())return;
        for(auto i=marks.cbegin();i!=marks.cend();++i) {
            if(i.value().toMap().value("lock").toBool())continue;
            auto parts=i.key().split(':');
            if(parts.size()<4)continue;
            const int track=parts[1].toInt();
            if(track<0||track>=source->ntracks())continue;
            auto cr=source->findCR(Fraction::fromTicks(parts[0].toInt()),track);
            if(!cr||!cr->isChord())continue;
            auto chord=toChord(cr);
            if(parts.size()>4)chord=chord->graceNotes().value(parts[3].mid(1).toInt());
            if(!chord)continue;
            const int index=parts[2].toInt();
            if(index<0 || index>=int(chord->notes().size()))continue;
            auto n=chord->notes()[index];
            if(n && arrangementNoteIdentity(n)+":"+QString::number(n->pitch())==i.key())eligible.insert(n);
        }
    }
    int apply(const Note* note,int pitch,int channel,int v) const {
        if(!note||eligible.empty()||!eligible.count(note))return v;
        const auto table=profiles.find(channel);
        return table==profiles.cend()?v:table->second.velocity(pitch,v);
    }
};
// Seq::start builds this immutable lookup before handing off to the driver.
Application live;
}
QString currentPianoName(Score* score)
{
    if (!score || !synti) return {};
    for (const auto& m : score->masterScore()->midiMapping()) {
        auto c = m.articulation();
        if (!c || !isPianoChannel(score,c)) continue;
        const auto shared = activeCommonPianoName(score,c);
        if (!shared.isEmpty()) return shared;
        if (c->synti() == "KumoVST") {
            const auto plugin = commonPianoFromCurrent(score,c)["source"].toMap()["plugin"].toMap();
            if (!plugin["name"].toString().isEmpty()) return plugin["name"].toString();
        } else if (auto fluid = synti->synthesizer("Fluid")) {
            for (const auto& font : fluid->soundFontsInfo())
                return QFileInfo(font.fileName).completeBaseName();
        }
        return c->synti();
    }
    return {};
}
void rememberPreset(Score* score, int channel, const QString& path)
{
    const auto source=identify(score,channel);
    if(source.key.isEmpty()) return;
    // Keep descriptive names local. No path or label becomes part of the
    // response key, and a typed name has priority over an imported filename.
    const QFileInfo file(path);
    QString title=file.completeBaseName();
    if(file.suffix().compare("ariax",Qt::CaseInsensitive)==0) {
        auto dir=file.dir();
        const auto perspective=dir.dirName();
        if(dir.cdUp() && dir.dirName().contains(QRegularExpression("^[0-9]+[- ]")))
            title=dir.dirName()+" · "+perspective+" · "+title;
    }
    QSettings().setValue(source.key+"/importedName",title);
}
void prepare(Score* score) {live.index(score,score);}
int adapt(const Note* note,int pitch,int channel,int velocity) {
    return live.apply(note,pitch,channel,velocity);
}
bool exportMidi(Score* score,const QString& path,bool adapted) {
    if(!score || path.isEmpty())return false;
    PluginAPI::Score wrapper(score);PluginAPI::ScoreObserver observer;
    observer.setScore(&wrapper);
    auto snapshot=arrangementMaterial(&observer,score,true);
    if(!snapshot.score)return false;
    Application rendering;
    if(adapted)rendering.index(score,snapshot.score);
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly))return false;
    ExportMidi exporter(snapshot.score);
    bool ok=exporter.writeAdapted(&file,preferences.getBool(PREF_IO_MIDI_EXPANDREPEATS),
        preferences.getBool(PREF_IO_MIDI_EXPORTRPNS),mscore->midiRenderingState(),{},[&](EventMap& events){
        if(!adapted)return;
        for(auto& pair:events) {
            auto& e=pair.second;
            if(e.type()==ME_NOTEON&&e.velo()>0)
                e.setVelo(rendering.apply(e.noteEventOwner()?e.noteEventOwner():e.note(),e.pitch(),e.channel(),e.velo()));
        }
    });
    return ok&&file.commit();
}
namespace {
class Plot:public QWidget {
public:
    QVariantList rows;
    int selected=4;
    Plot() {setMinimumSize(385,212);}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);p.setBrush(QColor("#202226"));p.drawRoundedRect(rect(),6,6);
        p.setPen(QColor("#87c3ff"));p.drawText(14,21,tr("平均电平  dBFS"));
        p.setPen(QColor("#edbd74"));p.drawText(rect().adjusted(0,5,-12,0),Qt::AlignTop|Qt::AlignRight,tr("相对亮度"));
        if(rows.isEmpty()){
            p.setPen(QColor("#bfccd9"));p.drawText(rect(),Qt::AlignCenter,tr("测量后可按音区查看轻奏到强奏的变化"));return;
        }
        const auto points=rows.value(selected).toMap()["points"].toList();
        const QRectF r(42,40,width()-88,height()-79);
        double bright=.01;
        for(auto v:points)bright=qMax(bright,v.toMap()["brightness"].toDouble());
        for(int i=0;i<=4;++i) {
            double y=r.bottom()-i*r.height()/4;
            p.setPen(QColor("#393f45"));p.drawLine(QPointF(r.left(),y),QPointF(r.right(),y));
            p.setPen(QColor("#b9c0cd"));p.drawText(QPointF(9,y+4),QString::number(-80+20*i));
            p.drawText(QPointF(r.right()+6,y+4),QString::number(i*25)+"%");
        }
        for(int curve=0;curve<2;++curve) {
            p.setPen(QPen(QColor(curve?"#edbd74":"#87c3ff"),2));
            QPolygonF path;
            for(auto v:points) {
                const auto map=v.toMap();
                const int velocity=map["velocity"].toInt();
                const double x=r.left()+r.width()*velocity/127.;
                double y=curve?map["brightness"].toDouble()/bright:1.+map["dB"].toDouble()/80.;
                path<<QPointF(x,r.bottom()-r.height()*qBound(0.,y,1.));
                if(!curve) {p.save();p.setPen(QColor("#b9c0cd"));p.drawText(QRectF(x-15,r.bottom()+5,30,16),Qt::AlignCenter,QString::number(velocity));p.restore();}
            }
            p.drawPolyline(path);for(auto pt:path)p.drawEllipse(pt,2.1,2.1);
        }
        p.setPen(QColor("#b9c0cd"));p.drawText(rect().adjusted(0,0,0,-3),Qt::AlignHCenter|Qt::AlignBottom,tr("输入力度"));
    }
};
class Window final:public QDialog {
    QPointer<Score> owner;
    Source source;
    std::unique_ptr<QTemporaryDir> files;
    QProcess worker;
    QProgressBar* progress;
    QLabel *heading,*message;
    QLineEdit* presetTitle;
    QPushButton *run,*cancel,*adapted;
    QCheckBox* enabled;
    Plot* chart;
    QComboBox* zone;
    bool canceled=false;
    QByteArray log;
    QString labelForPreset() const {
        if(source.key.isEmpty())return {};
        QSettings settings;
        return settings.value(source.key+"/alias",settings.value(source.key+"/importedName")).toString();
    }
    void refreshHeading() {
        const auto preset = labelForPreset();
        const auto text = preset.isEmpty() ? source.label : source.label + "  ·  " + preset;
        heading->setText(text);
        heading->setToolTip(text);
        presetTitle->setText(preset);
    }
    void load() {
        refreshHeading();
        presetTitle->setEnabled(!source.key.isEmpty());
        auto saved=profile(source.key);
        chart->rows=saved["rows"].toList();chart->update();
        const bool ready=chart->rows.size()==9;
        zone->setEnabled(ready);
        QSignalBlocker block(enabled);
        enabled->setChecked(ready&&QSettings().value(source.key+"/enabled",true).toBool());
        enabled->setEnabled(ready);adapted->setEnabled(enabled->isChecked());
        message->setText(source.key.isEmpty()?tr("请先选择钢琴音源。"):ready?
            tr("已测 108 个点。亮度以该音区最亮的采样为 100%。勾选适配后下次播放生效。"):
            tr("测量约需几十秒。可继续编辑，测量声不会送往扬声器。"));
        run->setEnabled(!source.key.isEmpty());
        run->setText(ready?tr("重新测量"):tr("测量当前钢琴响应"));
    }
    void start() {
        if(!owner||owner!=mscore->currentScore()||worker.state()!=QProcess::NotRunning)return;
        if(hasPendingCfxEdits(owner)){message->setText(tr("请先关闭 CFX 的音色窗口，等当前预设读回后再测量。"));return;}
        captureScoreMix(owner);saveVstEdits(owner);
        source=identify(owner,source.channel);load();
        if(source.key.isEmpty())return;
        const auto renderer=QCoreApplication::applicationDirPath()+"/MuseScore3Evo.exe";
#ifdef Q_OS_WIN
        const QString program=QFileInfo::exists(renderer)?renderer:QCoreApplication::applicationFilePath();
#else
        const QString program=QCoreApplication::applicationFilePath();
#endif
        const auto error=prepareAudioProbe(owner,{{"channel",source.channel},{"touch",true}},program,files,worker);
        if(!error.isEmpty()){message->setText(error);return;}
        run->setDisabled(true);cancel->show();progress->show();progress->setValue(0);
        canceled=false;log.clear();
        message->setText(tr("正在独立加载钢琴和效果…"));
        worker.start();
    }
    void finish() {
        progress->hide();cancel->hide();run->setEnabled(true);
        QVariantMap result;
        if(files) {
            QFile f(files->filePath("result.gain-peak.json"));
            if(f.open(QIODevice::ReadOnly))result=QJsonDocument::fromJson(f.readAll()).toVariant().toMap();
            f.close();files.reset();
        }
        if(canceled){message->setText(tr("已取消，保留原来的测量。"));return;}
        if(result.value("samples").toInt()!=108 || result["rows"].toList().size()!=9) {
            qWarning()<<"Piano touch probe"<<result.value("error");
            message->setText(result.value("error",tr("没有完成测量。请确认音源可以正常发声后再试。")).toString());return;
        }
        QSettings settings;
        result["label"]=source.label;
        settings.setValue(source.key+"/plot",qCompress(QJsonDocument::fromVariant(result).toJson(QJsonDocument::Compact)));
        settings.setValue("kumo/touch/hasProfiles",true);
        auto now=identify(owner,source.channel);
        bool changed=now.key!=source.key;source=now;load();
        if(changed)message->setText(tr("预设已变。刚才的测量已留给原预设，可重新测量。"));
    }
    void save(bool useTouch) {
        if(!owner||owner!=mscore->currentScore())return;
        auto file=QFileDialog::getSaveFileName(this,tr("导出已采用的演奏"),
            owner->name()+(useTouch?tr("-当前钢琴.mid"):tr("-通用.mid")),tr("MIDI 文件 (*.mid)"));
        if(file.isEmpty())return;
        if(!file.endsWith(".mid",Qt::CaseInsensitive))file+=".mid";
        message->setText(exportMidi(owner,file,useTouch)?tr("已导出 %1").arg(QFileInfo(file).fileName()):tr("无法写入 MIDI，请检查目标目录。"));
    }
public:
    Window(Score* score,int id,QWidget* parent):QDialog(parent),owner(score),source(identify(score,id)) {
        setObjectName("pianoTouchPanel");setWindowTitle(tr("钢琴触键响应"));
        setAttribute(Qt::WA_DeleteOnClose);resize(526,423);
        auto v=new QVBoxLayout(this);v->setContentsMargins(15,14,15,14);v->setSpacing(9);
        heading=new QLabel;heading->setWordWrap(true);heading->setTextFormat(Qt::PlainText);
        QFont f=heading->font();f.setBold(true);heading->setFont(f);v->addWidget(heading);
        auto presetRow=new QHBoxLayout;v->addLayout(presetRow);
        presetRow->addWidget(new QLabel(tr("预设名称")));
        presetTitle=new QLineEdit; presetTitle->setObjectName("touchPresetName");
        presetTitle->setPlaceholderText(tr("可填写音色名称，方便在本机辨认"));
        presetTitle->setClearButtonEnabled(true);
        presetTitle->setMaxLength(120);
        presetTitle->setToolTip(tr("只给这条曲线命名，不修改插件。清空可恢复导入时的文件名。"));
        presetRow->addWidget(presetTitle,1);
        connect(presetTitle,&QLineEdit::editingFinished,this,[this] {
            if(source.key.isEmpty()||!presetTitle->isModified())return;
            const auto value=presetTitle->text().trimmed();
            if(value.isEmpty())QSettings().remove(source.key+"/alias");
            else QSettings().setValue(source.key+"/alias",value);
            refreshHeading();
        });
        auto row=new QHBoxLayout;v->addLayout(row);
        run=new QPushButton(tr("测量当前钢琴响应"));run->setObjectName("touchMeasure");row->addWidget(run);
        cancel=new QPushButton(tr("取消"));cancel->setObjectName("touchCancel");cancel->hide();row->addWidget(cancel);row->addStretch();
        row->addWidget(new QLabel(tr("查看音区")));zone=new QComboBox;
        zone->addItems({"C1","A1","G2","E3","C4","G4","E5","E6","E7"});zone->setCurrentIndex(4);row->addWidget(zone);
        progress=new QProgressBar;progress->setRange(0,108);progress->setFixedHeight(5);progress->setTextVisible(false);progress->hide();v->addWidget(progress);
        chart=new Plot;v->addWidget(chart,1);
        enabled=new QCheckBox(tr("为已采用的乐句适配当前钢琴，保留锁定音"));enabled->setObjectName("touchEnabled");v->addWidget(enabled);
        message=new QLabel;message->setObjectName("touchResult");message->setWordWrap(true);message->setMinimumHeight(34);v->addWidget(message);
        auto bottom=new QHBoxLayout;v->addLayout(bottom);
        auto standard=new QPushButton(tr("导出通用 MIDI"));bottom->addWidget(standard);
        adapted=new QPushButton(tr("导出当前音源适配 MIDI"));bottom->addWidget(adapted);
        for(auto action : {standard,adapted}) {
            action->setAutoDefault(false);
            action->setDefault(false);
            action->setMinimumWidth(adapted->sizeHint().width());
        }
        bottom->addStretch();auto close=new QPushButton(tr("关闭"));bottom->addWidget(close);
        for(auto button : {run,cancel,close}) button->setAutoDefault(false);
        connect(run,&QPushButton::clicked,this,[this]{start();});
        connect(cancel,&QPushButton::clicked,this,[this]{canceled=true;worker.kill();});
        connect(standard,&QPushButton::clicked,this,[this]{save(false);});
        connect(adapted,&QPushButton::clicked,this,[this]{save(true);});
        connect(close,&QPushButton::clicked,this,&QDialog::close);
        connect(enabled,&QCheckBox::toggled,this,[this](bool checked){
            QSettings().setValue(source.key+"/enabled",checked);adapted->setEnabled(checked);
            message->setText(checked?tr("下次播放会按当前钢琴响应调整，已锁定的音保持原值。"):tr("下次播放使用谱中力度。测量曲线已保留。"));
        });
        connect(zone,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){chart->selected=i;chart->update();});
        connect(&worker,&QProcess::readyReadStandardError,this,[this]{
            log+=worker.readAllStandardError();int pos;
            while((pos=log.indexOf('\n'))>=0) {
                const auto line=log.left(pos).trimmed();log.remove(0,pos+1);
                if(line.startsWith("KUMO_TOUCH=")) {
                    int done=line.mid(11).toInt();
                    progress->setValue(done);message->setText(tr("正在测量第 %1 个音区    %2 / 108").arg((done+11)/12).arg(done));
                }
            }
        });
        connect(&worker,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this]{finish();});
        connect(&worker,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){if(error==QProcess::FailedToStart)finish();});
        load();
        auto watcher=new QTimer(this);
        connect(watcher,&QTimer::timeout,this,[this]{
            if(!owner || owner!=mscore->currentScore()){closeWindow();return;}
            if(worker.state()!=QProcess::NotRunning||!isVisible())return;
            auto now=identify(owner,source.channel);
            if(now.key==source.key && !presetTitle->hasFocus() && presetTitle->text()!=labelForPreset())
                refreshHeading();
            if(now.key!=source.key) {source=now;load();message->setText(tr("预设或效果链已变。可重新测量，其他钢琴的曲线会保留。"));}
        });
        watcher->start(1800);
    }
    void closeWindow(){close();}
    ~Window() override {worker.disconnect(this);if(worker.state()!=QProcess::NotRunning){worker.kill();worker.waitForFinished(1000);}}
};
}
void open(QWidget*,int channel) {
    if(!mscore||!mscore->currentScore()||!personalFeaturesEnabled())return;
    if(auto previous=mscore->findChild<QDialog*>("pianoTouchPanel")){previous->showNormal();previous->raise();previous->activateWindow();return;}
    auto panel=new Window(mscore->currentScore(),channel,mscore);
    panel->show();
}
}}

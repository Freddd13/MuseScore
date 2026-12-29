// Copyright (C) 2026 Freddd13 and contributors; GPL version 2.
#include <QLineEdit>
#include <QGridLayout>
#include "regionalcontrols.h"
#include "arrangementaudition.h"
#include "aicollaboration.h"
#include "arrangement.h"
#include "aiconnection.h"
#include "featuregate.h"
#include "miditracks.h"
#include "paneldock.h"
#include "panelwindowcontrols.h"
#include "playbackpreview.h"
#include "workspaceviews.h"
#include "mscore/musescore.h"
#include "mscore/plugin/api/score.h"
#include "mscore/plugin/api/scoreobserver.h"
#include "mscore/scoreview.h"
#include "mscore/shortcut.h"
#include "libmscore/measure.h"
#include "libmscore/repeatlist.h"
#include "libmscore/score.h"
#include "libmscore/select.h"
#include "libmscore/system.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDockWidget>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QTime>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

namespace Ms {
namespace {
const char pinProperty[] = "kumoAiPin";
QVariantMap pinOf(Score* s) { return s ? s->property(pinProperty).toMap() : QVariantMap{}; }
QString stamp() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString barBeat(Score* s, int tick, int ordinal, bool ending)
{
    auto m = s->tick2measure(Fraction::fromTicks(tick - int(ending)));
    if (!m) return {};
    if (ending && tick == m->endTick().ticks()) return QObject::tr("第 %1 小节末").arg(ordinal);
    const double beat = 1.+(tick-m->tick().ticks())*m->timesig().denominator()/(4.*DIVISION);
    return QObject::tr("第 %1 小节第 %2 拍").arg(ordinal).arg(beat,0,'g',5);
}
QString describe(const QVariantMap& pin)
{
    const auto brief=pin.value("taskBrief").toMap();
    QStringList guard;
    if (!brief["allowMelodyChanges"].toBool()) guard << QObject::tr("主旋律");
    if (brief["preserveHarmony"].toBool()) guard << QObject::tr("和声框架");
    if (brief["preservePedal"].toBool()) guard << QObject::tr("现有踏板");
    QString prompt=QObject::tr("请先用 read_pinned_passage 核对《%1》%2，%3。%4")
        .arg(pin["title"].toString(),pin["time"].toString(),pin["target"].toString(),
             guard.isEmpty() ? QString() : QObject::tr("保留%1。").arg(guard.join("、")));
    auto base=pin.value("baseOption").toMap();
    if (!base.isEmpty()) prompt+=QObject::tr("沿用“%1”并提交相对原谱的完整新版。").arg(base["title"].toString());
    const auto extra=pin.value("instruction").toString().trimmed();
    return prompt+pin["task"].toString()+(extra.isEmpty()?QString():QObject::tr("。补充要求：%1").arg(extra));
}

class Collaboration : public QWidget {
    PluginAPI::ScoreObserver observer;
    QPointer<Score> score;
    QPointer<QFrame> strip;
    QPointer<ScoreView> owner;
    QLabel *status, *range, *description, *feedback, *connection;
    QPushButton *pin, *unpin, *apply, *keep, *revise, *dismiss, *copy;
    QCheckBox *melody, *harmony, *pedal, *loop, *highlight;
    QComboBox *hand, *task;
    QLineEdit* instruction;
    QWidget *controls, *compare;
    QHBoxLayout* switches;
    QVariantList choices;
    QVector<QRect> lastObstacles;
    QRect lastBar;
    QSize lastCanvas;
    bool previousPlayback=false;
    QString current;
    bool filling=false;
    QTimer timer;
    static QLabel* label(QVBoxLayout* layout) {
        auto l=new QLabel;
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        l->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        layout->addWidget(l);
        return l;
    }
    static QHBoxLayout* row(QVBoxLayout* layout) {
        auto h=new QHBoxLayout;
        h->setSpacing(5);
        layout->addLayout(h);
        return h;
    }
    template<class F>
    QPushButton* button(QLayout* line, const QString& text, const QString& id, F fn) {
        auto b=new QPushButton(text);
        b->setObjectName("ai"+id);
        line->addWidget(b);
        connect(b,&QPushButton::clicked,this,[this,fn]{ if (attach()) fn(); });
        return b;
    }
    bool attach() {
        auto next=mscore ? mscore->currentScore() : nullptr;
        if (next!=score || (!next && (strip || pin->isEnabled()))) {
            PluginAPI::Score wrapper(next);
            observer.setScore(next?&wrapper:nullptr);
            score=next;
            feedback->clear();
            refresh();
        }
        return next!=nullptr;
    }
    QVariantMap option(const QString& id) const {
        for (auto v : choices) if (v.toMap().value("id")==id) return v.toMap();
        return {};
    }
    QVariantMap operate(const QString& action,const QString& id) {
        auto result=observer.arrangementRequest("arrangementOption",{
            {"action",action},{"optionId",id},{"pinId",pinOf(score).value("id")},
            {"inPlace",true},{"loop",loop->isChecked()},{"exactStart",true}});
        feedback->setText(result.value("error").toString());
        return result;
    }
    void clear(bool remove) {
        const auto old=pinOf(score);
        if (old.isEmpty()) return;
        operate("clear",{});
        if (remove) score->QObject::setProperty(pinProperty,QVariant());
        else if (!old.value("baseOption").toMap().isEmpty()) {
            auto request=pinOf(score);
            request["task"]=tr("分析这段和声与手感");
            request["prompt"]=describe(request);
            score->QObject::setProperty(pinProperty,request);
        }
        refresh();
    }
    void updatePin(bool replace) {
        if (filling || !score) return;
        auto pinned=pinOf(score);
        if (pinned.isEmpty() && !replace) return;
        if (replace) {
            const auto& sel=score->selection();
            if (!sel.isRange() && sel.elements().isEmpty()) {
                feedback->setText(tr("先在谱上选音符、休止或一段小节。"));
                return;
            }
            const auto state=observer.arrangementState({});
            if (state.contains("error")) { feedback->setText(state["error"].toString());return; }
            auto scope=state.value("scope").toMap();
            int track=scope.value("firstTrack").toInt();
            if (!sel.isRange() && sel.element()) track=qMax(0,sel.element()->track());
            auto first=score->tick2measure(Fraction::fromTicks(scope["start"].toInt()));
            auto last=score->tick2measure(Fraction::fromTicks(scope["end"].toInt()-1));
            const bool whole=first && last && first->tick().ticks()==scope["start"].toInt()
                && last->endTick().ticks()==scope["end"].toInt();
            const QString bars=first==last ? tr("第 %1 小节").arg(scope["firstMeasure"].toInt())
                : tr("第 %1–%2 小节").arg(scope["firstMeasure"].toInt()).arg(scope["lastMeasure"].toInt());
            clear(true);
            pinned={{"id",stamp()},{"title",state["title"]},{"selection",scope},{"voiceTrack",track},
                {"time",whole ? bars : tr("%1 至 %2").arg(barBeat(score,scope["start"].toInt(),scope["firstMeasure"].toInt(),false),
                                              barBeat(score,scope["end"].toInt(),scope["lastMeasure"].toInt(),true))}};
        }
        auto scope=pinned.value("selection").toMap();
        const int track=pinned["voiceTrack"].toInt();
        const int mode=hand->currentIndex();
        scope["firstTrack"]=mode==3 ? track : 0;
        scope["endTrack"]=mode==3 ? track+1 : score->ntracks();
        const QString target=mode==3 ? tr("谱表 %1 · 声部 %2").arg(1+track/VOICES).arg(1+track%VOICES) : hand->currentText();
        QVariantMap brief{{"scope",scope},{"pinId",pinned["id"]},{"hand",hand->currentData()},
            {"allowMelodyChanges",!melody->isChecked()},{"preserveHarmony",harmony->isChecked()},
            {"preservePedal",pedal->isChecked()}};
        const auto promptTask=task->currentText();
        const bool changedTarget=pinned.value("target").toString()!=target;
        // Previously returned takes retain their own brief until replaced.
        pinned["instruction"]=instruction->text().trimmed();
        brief["instruction"]=pinned["instruction"];
        pinned["scope"]=scope;
        pinned["target"]=target;
        pinned["taskBrief"]=brief;
        pinned["task"]=promptTask;
        pinned["requestId"]=stamp();
        pinned["prompt"]=describe(pinned);
        score->QObject::setProperty(pinProperty,pinned);
        if (replace) {
            feedback->clear();
            refresh();
        } else {
            if (changedTarget) buildStrip();
            feedback->setText(tr("约束已更新，下次读取生效。"));
        }
    }
    void compareVersion(const QString& id) {
        if (!attach() || choices.isEmpty() || (!id.isEmpty() && option(id).isEmpty())) return;
        const auto key=id.isEmpty() ? choices.first().toMap()["id"].toString() : id;
        auto heard=operate(id.isEmpty()?"original":"audition",key);
        if (heard.contains("error")) return;
        auto pinned=pinOf(score);
        pinned["previousAudition"]=false;
        pinned["chosen"]=id;
        score->QObject::setProperty(pinProperty,pinned);
        current=id;
        drawChanges();
        selectionChanged();
    }
    void drawChanges() {
        if (!score || mscore->currentScore()!=score) return;
        if (current.isEmpty() || !highlight->isChecked()) clearArrangementPreview(mscore->currentScoreView());
        else operate("preview",current);
    }
    void selectionChanged() {
        const auto entry=option(current);
        for (auto widget : {static_cast<QWidget*>(this),static_cast<QWidget*>(strip.data())}) {
            if (!widget) continue;
            for (auto b : widget->findChildren<QToolButton*>("aiTake")) {
                b->setChecked(b->property("version")==current);
                b->setEnabled(!option(b->property("version").toString()).value("used").toBool());
            }
        }
        for (auto b : {apply,keep,revise}) b->setEnabled(!entry.isEmpty() && !entry["used"].toBool());
        if (strip) {
            if (auto use=strip->findChild<QToolButton*>("aiStripApply")) {
                use->setVisible(apply->isEnabled());
                strip->adjustSize();
                lastBar=QRect();
                position();
            }
        }
        if (!choices.isEmpty() && choices[0].toMap()["snapshotId"]!=observer.analysisContentRevision())
            description->setText(tr("乐谱有更新。再让 Codex 读取钉选段落即可按新谱调整。"));
        else if (entry.isEmpty() && pinOf(score).value("previousAudition").toBool() && comparingArrangement(score))
            description->setText(tr("正在听上一轮写法。点新方案从当前拍比较。"));
        else if (entry.isEmpty()) description->setText(tr("原谱 · 点方案即可从同一拍比较。"));
        else {
            QString message=entry["title"].toString()+"\n"+entry["summary"].toString();
            int count=0;
            for (auto v:entry["velocityDifferences"].toList()) {
                if (++count>2) break;
                const auto edit=v.toMap();
                const int before=edit.value("before",-1).toInt(),after=edit.value("after",-1).toInt();
                if (before>=0 && after>=0 && before!=after)
                    message+=tr("\n第 %1 小节 %2 · %3 → %4").arg(edit["measure"].toInt())
                        .arg(edit["noteName"].toString()).arg(before).arg(after);
            }
            if (!entry["velocityOnly"].toBool() && highlight->isChecked())
                message+=tr("\n蓝色改音　琥珀色新增　红圈删音");
            description->setText(message);
        }
    }
    void buttons(QHBoxLayout* layout) {
        for (int i=-1;i<choices.size();++i) {
            auto b=new QToolButton;
            const auto entry=i<0 ? QVariantMap{} : choices[i].toMap();
            const QString id=entry["id"].toString();
            b->setText(i<0 ? tr("原谱") : tr("方案 %1").arg(i+1));
            b->setObjectName("aiTake");
            b->setProperty("version",id);
            b->setCheckable(true);
            b->setToolTip(i<0 ? tr("试听钉选范围的原谱") : entry["title"].toString()+"\n"+entry["summary"].toString());
            connect(b,&QToolButton::clicked,this,[this,id]{compareVersion(id);selectionChanged();});
            layout->addWidget(b);
        }
    }
    void position() {
        if (!score || !mscore || !strip || !owner) return;
        const auto scope=pinOf(score).value("scope").toMap();
        auto m=score->tick2measure(Fraction::fromTicks(scope["start"].toInt()));
        if (!m || !m->system() || !owner->isVisible() || !owner->rect().intersects(owner->toPhysical(m->canvasBoundingRect()))) {
            strip->hide();return;
        }
        const auto bar=owner->toPhysical(m->canvasBoundingRect());
        const int x=qBound(6,bar.left(),qMax(6,owner->width()-strip->width()-6));
        QVector<QRect> occupied;
        for (auto w:owner->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly)) {
            if (!w->isVisible()) continue;
            const auto name=w->objectName();
            if (name.startsWith("regionalScoreSwitch/") || name.startsWith("referenceScoreClip/"))
                occupied.append(w->geometry());
        }
        if (!strip->isVisible() || bar!=lastBar || lastCanvas!=owner->size() || lastObstacles!=occupied) {
            const auto where=clearBadgePosition(owner,m->system(),x,strip->size(),occupied);
            const bool fits=owner->rect().contains(QRect(where,strip->size()));
            if (!fits) { strip->hide();return; }
            strip->move(where);
            lastCanvas=owner->size();
            lastObstacles=occupied;
            lastBar=bar;
            strip->show();
            strip->raise();
        }
    }
    void buildStrip() {
        if (strip) { strip->hide();strip->deleteLater();strip=nullptr; }
        owner=mscore->currentScoreView();
        const auto pinned=pinOf(score);
        if (!owner || pinned.isEmpty()) return;
        strip=new QFrame(owner);
        strip->setObjectName("aiPhraseStrip");
        strip->setStyleSheet("#aiPhraseStrip{border-radius:4px;background:rgba(36,40,46,207);border-left:1px solid #77baf6;}"
            "#aiPhraseStrip QToolButton{background:transparent;color:#e8e9ec;border:0;padding:1px 5px;min-height:19px;}"
            "#aiPhraseStrip QToolButton:hover,#aiPhraseStrip QToolButton:checked{background:#34516b;color:#fff;}");
        auto line=new QHBoxLayout(strip);
        line->setContentsMargins(5,1,3,1);line->setSpacing(3);
        const auto span=pinned["scope"].toMap();
        auto name=new QToolButton;
        name->setText(tr("AI 段落 · %1–%2 小节 · %3").arg(span["firstMeasure"].toInt())
                      .arg(span["lastMeasure"].toInt()).arg(pinned["target"].toString()));
        name->setToolTip(pinned["time"].toString());
        connect(name,&QToolButton::clicked,this,[]{showAiCollaboration(true);});
        line->addWidget(name);
        if (!choices.isEmpty()) {
            buttons(line);
            auto detail=new QToolButton;
            detail->setText(tr("说明 ›"));
            connect(detail,&QToolButton::clicked,this,[]{showAiCollaboration(true);});
            line->addWidget(detail);
            auto use=new QToolButton;
            use->setObjectName("aiStripApply");
            use->setText(tr("采用"));
            use->setToolTip(tr("写入当前乐谱，可用 Ctrl+Z 撤销"));
            connect(use,&QToolButton::clicked,apply,&QPushButton::click);
            line->addWidget(use);
        }
        strip->adjustSize();
        if (strip->width()+14>owner->width()) {
            name->setText(tr("AI · %1–%2").arg(span["firstMeasure"].toInt()).arg(span["lastMeasure"].toInt()));
            strip->adjustSize();
        }
        position();
    }
    void liveStatus() {
        if (!isVisible()) return;
        auto pinned=pinOf(score);
        QString text=aiConnectionStatus();
        connection->setToolTip(text);
        if (text.startsWith(tr("Codex 已连接"))) text=tr("Codex 已连接");
        if (pinned.contains("readAt")) {
            auto scope=pinned["scope"].toMap();
            text+=tr("\n%1 已读取第 %2–%3 小节").arg(pinned["readAt"].toString())
                .arg(scope["firstMeasure"].toInt()).arg(scope["lastMeasure"].toInt());
        }
        if (connection->text()!=text) connection->setText(text);
    }
  public:
    explicit Collaboration(QWidget* parent) : QWidget(parent), observer(this) {
        auto frame=new QVBoxLayout(this);
        frame->setContentsMargins(0,0,0,0);
        frame->setSpacing(0);
        auto scroll=new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        frame->addWidget(scroll,1);
        auto body=new QWidget;
        scroll->setWidget(body);
        auto column=new QVBoxLayout(body);
        column->setContentsMargins(9,7,9,8);
        column->setSpacing(4);
        auto separator=[] {
            auto bar=new QFrame;
            bar->setFrameShape(QFrame::HLine);
            bar->setFixedHeight(1);
            bar->setStyleSheet("background:rgba(132,142,157,85);border:none;");
            return bar;
        };
        auto section=[&](const QString& title) {
            auto name=label(column);
            name->setText(title);
            auto font=name->font();font.setWeight(QFont::DemiBold);name->setFont(font);
            return name;
        };
        auto header=row(column);
        auto caption=new QLabel(tr("目标与约束"));
        auto captionFont=caption->font();captionFont.setWeight(QFont::DemiBold);caption->setFont(captionFont);
        header->addWidget(caption);
        pin=button(header,tr("钉选这段给 AI"),"Pin",[this]{updatePin(true);});
        unpin=button(header,tr("取消钉选"),"Unpin",[this]{clear(true);});
        header->addStretch();
        range=label(column);
        controls=new QWidget;
        auto prefs=new QVBoxLayout(controls);
        prefs->setContentsMargins(0,0,0,0);
        prefs->setSpacing(4);
        column->addWidget(controls);
        hand=new QComboBox;
        hand->setObjectName("aiTarget");
        hand->addItem(tr("全部谱表"),"all");
        hand->addItem(tr("仅左手"),"left");
        hand->addItem(tr("仅右手"),"right");
        hand->addItem(tr("当前选定声部"),"voice");
        prefs->addWidget(hand);
        melody=new QCheckBox(tr("保留主旋律"));
        melody->setToolTip(tr("优先保护已标记的旋律音，未标记时保护上谱表声部 1 的音高和节奏。"));
        harmony=new QCheckBox(tr("保持和声框架"));
        pedal=new QCheckBox(tr("保留现有踏板"));
        auto guards=new QGridLayout;
        guards->setVerticalSpacing(4);
        guards->setHorizontalSpacing(5);
        prefs->addLayout(guards);
        guards->addWidget(melody,0,0);
        guards->addWidget(harmony,0,1);
        guards->addWidget(pedal,1,0,1,2);
        for (auto c : {melody,harmony,pedal}) {
            c->setChecked(true);
            connect(c,&QCheckBox::toggled,this,[this]{updatePin(false);});
        }
        connect(hand,QOverload<int>::of(&QComboBox::activated),this,[this]{updatePin(false);});
        task=new QComboBox;
        task->addItems({tr("给两版左手改写"),tr("分析这段和声与手感"),tr("润色这段乐句力度"),tr("基于当前方案继续修改")});
        task->setCurrentIndex(1);
        task->setObjectName("aiTask");
        auto promptLine=row(prefs);
        promptLine->addWidget(new QLabel(tr("发给 Codex")));
        task->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        promptLine->addWidget(task,1);
        instruction=new QLineEdit;
        instruction->setObjectName("aiInstruction");
        instruction->setPlaceholderText(tr("补充要求，例如：低音再轻一点、少用八度…"));
        instruction->setClearButtonEnabled(true);
        prefs->addWidget(instruction);
        connect(instruction,&QLineEdit::textEdited,this,[this]{updatePin(false);});
        connect(task,QOverload<int>::of(&QComboBox::activated),this,[this](int i){
            if (i==0) hand->setCurrentIndex(1);
            updatePin(false);
        });
        copy=button(prefs,tr("复制段落说明"),"Copy",[this]{
            QApplication::clipboard()->setText(pinOf(score).value("prompt").toString());
            feedback->setText(tr("已复制。粘贴到 Codex，或让它直接读取钉选段落。"));
        });
        column->addWidget(separator());
        status=section({});
        compare=new QWidget;
        auto options=new QVBoxLayout(compare);
        options->setContentsMargins(0,0,0,0);
        options->setSpacing(5);
        column->addWidget(compare);
        switches=row(options);
        description=label(options);
        auto playing=row(options);
        highlight=new QCheckBox(tr("显示差异"));
        highlight->setChecked(true);
        loop=new QCheckBox(tr("循环这段"));
        playing->addWidget(highlight);playing->addWidget(loop);
        auto stop=button(playing,tr("停止试听"),"Stop",[this]{
            if (comparingArrangement(score)) stopPlaybackPreview(true);
        });
        stop->setEnabled(false);
        connect(highlight,&QCheckBox::toggled,this,[this]{drawChanges();selectionChanged();});
        connect(loop,&QCheckBox::toggled,this,[this](bool on){if(score && comparingArrangement(score))setPlaybackPreviewLoop(score,on);});
        auto use=row(options);
        apply=button(use,tr("采用这版"),"Apply",[this]{
            if (!operate("apply",current).contains("error")) {
                clearArrangementPreview(mscore->currentScoreView());
                feedback->setText(tr("已写入乐谱，按 Ctrl+Z 可撤销。"));
            }
        });
        keep=button(use,tr("存为备选方案"),"Variant",[this]{
            if (!operate("variant",current).contains("error")) feedback->setText(tr("已加入分段试写，保存乐谱后可再次切换。"));
        });
        auto again=row(options);
        revise=button(again,tr("基于这版继续改"),"Revise",[this]{
            if (operate("continue",current).contains("error")) return;
            task->setCurrentIndex(3);
            updatePin(false);
            copy->click();
        });
        dismiss=button(again,tr("清除预览"),"Clear",[this]{clear(false);});
        apply->setStyleSheet("QPushButton:enabled{background:#305b84;color:white;border:1px solid #508bc3;border-radius:4px;}"
                             "QPushButton:hover:enabled{background:#386fa5;}");
        for (auto button : {keep,revise})
            button->setStyleSheet("QPushButton:enabled{border:1px solid rgba(126,139,159,130);border-radius:4px;}"
                                  "QPushButton:hover:enabled{background:rgba(119,157,205,45);}");
        dismiss->setStyleSheet("QPushButton{background:transparent;border:0;}"
                               "QPushButton:hover{color:#eb7777;background:rgba(206,74,74,32);}");
        feedback=label(column);
        column->addStretch();
        frame->addWidget(separator());
        auto footer=new QHBoxLayout;
        footer->setContentsMargins(9,6,9,6);
        frame->addLayout(footer);
        connection=new QLabel;
        connection->setObjectName("aiConnectionFooter");
        connection->setWordWrap(true);
        connection->setTextFormat(Qt::PlainText);
        connection->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        footer->addWidget(connection,1);
        auto connectButton=new QPushButton(tr("AI 连接"));
        connectButton->setObjectName("aiConnect");
        connect(connectButton,&QPushButton::clicked,this,[]{showAIConnection();});
        footer->addWidget(connectButton);
        connect(&timer,&QTimer::timeout,this,[this,stop]{
            if (!mscore) return;
            if (mscore->currentScore()!=score || (!score && (strip || pin->isEnabled()))) attach();
            const bool playing=score && comparingArrangement(score);
            if (previousPlayback!=playing || stop->isEnabled()!=playing) {
                previousPlayback=playing;
                if (!choices.isEmpty()) selectionChanged();
                stop->setEnabled(playing);
            }
            if (owner!=mscore->currentScoreView()) buildStrip();
            if (strip && owner && owner->isVisible()) position();
            liveStatus();
        });
        timer.start(160);
    }
    ~Collaboration() override { if (strip) strip->deleteLater(); }
    void open(bool capture) {
        attach();
        if (capture && score) updatePin(true);
        refresh();
    }
    void refresh() {
        filling=true;
        const auto pinned=pinOf(score);
        pin->setEnabled(score!=nullptr);
        pin->setText(pinned.isEmpty()?tr("钉选这段给 AI"):tr("更新为当前选区"));
        unpin->setVisible(!pinned.isEmpty());
        controls->setVisible(!pinned.isEmpty());
        range->setText(!score?tr("先打开乐谱。"):pinned.isEmpty()?tr("选音符或小节后钉选。在别处试听时，这里仍保留原段落。"):
                          pinned["title"].toString()+"\n"+pinned["time"].toString());
        if (instruction->text()!=pinned.value("instruction").toString())
            instruction->setText(pinned.value("instruction").toString());
        current=pinned.value("chosen").toString();
        choices.clear();
        if (!pinned.isEmpty()) {
            const auto brief=pinned["taskBrief"].toMap();
            hand->setCurrentIndex(hand->findData(brief["hand"]));
            melody->setChecked(!brief["allowMelodyChanges"].toBool());
            harmony->setChecked(brief["preserveHarmony"].toBool());
            pedal->setChecked(brief["preservePedal"].toBool());
            task->setCurrentText(pinned["task"].toString());
            for (auto v : pinnedSuggestions(score))
                if (v.toMap()["pinId"]==pinned["id"]) choices.append(v);
        }
        compare->setVisible(!choices.isEmpty());
        while (auto item=switches->takeAt(0)) {
            if (auto b=item->widget()) { b->hide();b->setObjectName(QString());b->deleteLater(); }
            delete item;
        }
        if (!choices.isEmpty()) { buttons(switches);switches->addStretch(); }
        status->setText(pinned.isEmpty()?QString():choices.isEmpty()?tr("等待 Codex 返回写法。"):tr("改写与对比 · %1 版").arg(choices.size()));
        buildStrip();
        selectionChanged();
        liveStatus();
        filling=false;
    }
};
QPointer<QDockWidget> dock;
QPointer<Collaboration> panel;
}
void refreshAiCollaboration(Score* score) {
    if (panel && mscore && score==mscore->currentScore()) panel->open(false);
}
void showAiCollaboration(bool visible,bool capture) {
    if (!mscore || !personalFeaturesEnabled()) return;
    if (!dock && visible) {
        dock=new QDockWidget(QObject::tr("AI 协作"),mscore);
        panel=new Collaboration(dock);
        dock->setWidget(panel);
        dock->setMinimumWidth(284);
        arrangeWorkflowDock(mscore,dock,"AiCollaboration","rightTools",Qt::RightDockWidgetArea);
        addEditorDockActions(dock);
        installPanelWindowControls(dock);
        auto action=getAction("kumo-ai-work");
        QObject::connect(dock,&QDockWidget::visibilityChanged,action,[action](bool on) {
            QSignalBlocker block(action);
            action->setChecked(on);
        });
    }
    if (!dock) return;
    dock->setVisible(visible);
    if (visible) { dock->raise();panel->open(capture); }
}
QVariantMap readAiPin(Score* score,const QVariantMap &reference) {
    auto pinned=pinOf(score);
    if (pinned.isEmpty()) return {};
    pinned["readAt"]=QTime::currentTime().toString("HH:mm:ss");
    score->QObject::setProperty(pinProperty,pinned);
    QVariantList clips,tracks;
    const auto scope=pinned["scope"].toMap();
    for (auto item : reference["tracks"].toList()) {
        const auto track=item.toMap();
        for (auto v : track["associations"].toList()) {
            const auto association=v.toMap();
            if (association["end"].toInt()<=scope["start"].toInt() || association["start"].toInt()>=scope["end"].toInt()) continue;
            QVariantMap clip{{"track",track["name"]},{"trackId",track["id"]}};
            for (const auto key : {"id","start","end","from","until","occurrence","anchors","active","stale"})
                if (association.contains(key)) clip[key]=association[key];
            clips.append(clip);
        }
    }
    MidiTrackDocument midi;
    midi.setScore(score);
    for (auto v : midi.tracks()) {
        const auto track=v.toMap();
        QVariantMap row{{"noteCount",track["notes"].toList().size()}};
        for (const auto key : {"id","name","visible","mute","solo","audioId","offsetMs","associationId","anchors"})
            if (track.contains(key)) row[key]=track[key];
        tracks.append(row);
    }
    auto brief=pinned["taskBrief"].toMap();
    brief["requestId"]=pinned["requestId"];
    pinned["taskBrief"]=brief;
    pinned["referenceClips"]=clips;
    pinned["midiTracks"]=tracks;
    return pinned;
}
} // namespace Ms

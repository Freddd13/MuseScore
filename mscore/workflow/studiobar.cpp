// SPDX-License-Identifier: GPL-2.0-or-later
#include "studiobar.h"
#include "mscore/scoreview.h"
#include "mscore/scorevideo/scorevideopanel.h"
#include <QFocusEvent>
#include "mscore/musescore.h"
#include "mscore/shortcut.h"
#include "mscore/seq.h"
#include "libmscore/repeatlist.h"
#include "libmscore/sig.h"
#include "libmscore/score.h"
#ifdef SCRIPT_INTERFACE
#include "referencepanel.h"
#include "referencefactory.h"
#include "workflowcontext.h"
#include "mscore/performanceeditor/miditrackpane.h"
#endif
#include <QActionGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

namespace Ms {
namespace {
// The transport is a view on the same sequencer and QML reference session
// as the score, not a second playback engine.
QObject* player(bool prepare = false) {
#ifdef SCRIPT_INTERFACE
    return referenceTransport(prepare);
#else
    Q_UNUSED(prepare);
    return nullptr;
#endif
}
QObject* project() {
#ifdef SCRIPT_INTERFACE
    return referenceProject();
#else
    return nullptr;
#endif
}
// A temporary MIDI take can sound alone or own the score preview. Keep
// the previous source selected for the next normal play command.
constexpr int MidiPreview = 3;
constexpr int VideoPreviewSource = 4;
#ifdef SCRIPT_INTERFACE
MidiTrackPane* activeMidiPreview() {
    auto context=workflowContextIfCreated();
    auto owner=context ? qobject_cast<MidiTrackPane*>(context->playbackOwner()) : nullptr;
    return owner && owner->midiPlaying() ? owner : nullptr;
}
#endif
int liveSource() {
#ifdef SCRIPT_INTERFACE
    if (activeMidiPreview()) return MidiPreview;
#endif
    auto audio = project();
    if (audio && audio->property("playing").toBool()) {
        if (scoreVideoOwnsPlayback(audio)) return VideoPreviewSource;
        if (audio->property("joint").toBool()) return 2;
        if (!seq || !seq->isPlaying()) return 0;
    }
    return seq && seq->isPlaying() ? 1 : -1;
}
QIcon glyph(const QString& name) {
    QIcon icon;
    for (const auto state : {QIcon::Off, QIcon::On}) {
        QPixmap pm(48,48);
        pm.setDevicePixelRatio(2);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor ink = state == QIcon::On || name == "logo" ? QColor("#4EA1F3") : QColor("#becddd");
        p.setPen(QPen(ink,name=="logo"?2.3:1.65,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        if (name=="arrange") {
            p.drawPolyline(QPolygonF{QVector<QPointF>{{6,17},{6,6},{19,3},{19,14}}});
            p.setBrush(ink);
            p.drawEllipse(QPointF(4,18),2.5,1.9);
            p.drawEllipse(QPointF(17,15),2.5,1.9);
        } else if (name=="daw") {
            p.drawRoundedRect(QRectF(2,5,20,14),2,2);
            for (int x : {6,10,14,18}) p.drawLine(x,6,x,18);
            for (int x : {6,10,18}) p.fillRect(x-1,6,3,7,ink);
        } else if (name=="engrave") {
            p.translate(12,12); p.rotate(42);
            p.drawRoundedRect(QRectF(-10,-4,20,8),1,1);
            for(int x=-6;x<=6;x+=4) p.drawLine(x,-4,x,-1);
        } else if (name=="post") {
            p.drawRoundedRect(QRectF(2,4,20,16),2,2);
            for(int x : {6,18}) p.drawLine(x,4,x,20);
            for(int y : {9,15}) {p.drawLine(2,y,6,y);p.drawLine(18,y,22,y);}
        } else if (name=="transcribe") {
            for(int i=0;i<5;++i) {
                const int heights[]={3,7,5,9,4};
                p.drawLine(4+i*4,12-heights[i],4+i*4,12+heights[i]);
            }
        } else if (name=="logo") {
            p.drawLine(2,11,2,14); p.drawLine(7,6,7,18);
            p.drawLine(12,2,12,22); p.drawLine(17,6,17,18); p.drawLine(22,10,22,13);
        } else if (name=="reference-player") {
            p.drawArc(QRectF(3,3,18,18),0,180*16);
            for (int x : {3,16}) p.drawRoundedRect(QRectF(x,12,5,8),1.5,1.5);
        } else if (name=="harmony-assistant") {
            p.drawLine(16,2,16,18);
            p.setBrush(ink);
            for (int y : {7,13,19}) p.drawEllipse(QPointF(12,y),3.7,2.1);
        } else if (name=="kumo-vst") {
            for (int i=0;i<3;++i) {
                int x=5+7*i, y=i==0 ? 8 : (i==1 ? 15 : 5);
                p.drawLine(x,3,x,y-2); p.drawLine(x,y+2,x,21);
                p.drawRoundedRect(QRectF(x-2.5,y-2,5,4),1,1);
            }
        } else if (name=="arrangement-suggestions") {
            p.drawPolyline(QPolygonF{QVector<QPointF>{{3,16},{8,16},{15,7},{21,7}}});
            p.drawPolyline(QPolygonF{QVector<QPointF>{{3,16},{12,16},{17,19},{21,19}}});
            p.drawPolyline(QPolygonF{QVector<QPointF>{{18,4},{21,7},{18,10}}});
        } else if (name=="play" && state==QIcon::On) {
            p.setBrush(QColor("#b4ddff")); p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(5,5,14,14),2,2);
        } else if (name=="play") {
            p.setBrush(ink);
            p.drawPolygon(QPolygonF{QVector<QPointF>{{6,4},{20,12},{6,20}}});
        } else if (name=="back") {
            p.drawArc(QRectF(4,4,16,16),35*16,-290*16);
            p.drawPolyline(QPolygonF{QVector<QPointF>{{6,3},{4,9},{10,10}}});
        }
        p.end();
        icon.addPixmap(pm,QIcon::Normal,state);
    }
    return icon;
}
class StudioActionButton final : public QToolButton {
public:
    QIcon studioIcon;
    QString studioLabel;
protected:
    void actionEvent(QActionEvent* event) override {
        QToolButton::actionEvent(event);
        // A checked action refreshes its original toolbar glyph after changed().
        if (defaultAction() && !studioLabel.isEmpty()) {
            setText(studioLabel);
            if (!studioIcon.isNull()) setIcon(studioIcon);
        }
    }
};
QToolButton* item(QHBoxLayout* row, const QString& name, const QString& text,
                  const QString& icon = {}, QAction* action = nullptr) {
    auto button = new StudioActionButton;
    button->setObjectName("studio-" + name);
    button->setFocusPolicy(Qt::NoFocus);
    if (action) button->setDefaultAction(action);
    button->setAccessibleName(text);
    button->setToolTip(text);
    if (!icon.isEmpty()) {
        button->setIcon(glyph(icon));
        button->setIconSize(QSize(18,18));
    }
    button->setToolButtonStyle(name=="play" ? Qt::ToolButtonIconOnly
                               : icon.isEmpty() ? Qt::ToolButtonTextOnly : Qt::ToolButtonTextBesideIcon);
    button->setText(text);
    if (action) {
        button->studioIcon = button->icon();
        button->studioLabel = text;
    }
    row->addWidget(button);
    return button;
}
QString timeText(double milliseconds) {
    const auto ms = qMax<qint64>(0,qRound64(milliseconds));
    return QString("%1:%2.%3").arg(ms/60000,2,10,QChar('0')).arg(ms/1000%60,2,10,QChar('0'))
                             .arg(ms%1000,3,10,QChar('0'));
}
}
StudioBar::StudioBar(MuseScore* owner, QActionGroup* choices, QAction* studio, QAction* comparison)
    : QToolBar(tr("Kumo Studio 工作区"), owner), main(owner) {
    setObjectName("kumoStudioBar");
    setMovable(false);
    setFloatable(false);
    setAllowedAreas(Qt::TopToolBarArea);
    toggleViewAction()->setVisible(false);
    auto strip = new QWidget;
    strip->setObjectName("studioStrip");
    strip->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
    auto rows = new QVBoxLayout(strip);
    rows->setContentsMargins(0,0,0,0);
    rows->setSpacing(0);
    auto top = new QHBoxLayout;
    top->setContentsMargins(14,0,8,0);
    top->setSpacing(3);
    auto wave = new QLabel;
    wave->setPixmap(glyph("logo").pixmap(22,22));
    top->addWidget(wave);
    auto logo = new QLabel("Kumo");
    logo->setObjectName("studioLogo");
    top->addWidget(logo);
    top->addSpacing(12);
    for (auto action : choices->actions()) {
        const auto name = action->data().toString();
        auto tab = item(top,name,action->text(),name,action);
        tab->setProperty("station",true);
    }
    title = new QLabel;
    title->setObjectName("studioTitle");
    title->setAlignment(Qt::AlignCenter);
    title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    top->addWidget(title,1);
    for (const auto& entry : QList<QPair<const char*,QString>>{
            {"harmony-assistant",tr("和弦")},{"reference-player",tr("原曲参考")},
            {"kumo-vst",tr("音源")},{"arrangement-suggestions",tr("编配建议")}}) {
        QAction* action = main->findChild<QAction*>(entry.first);
#ifdef SCRIPT_INTERFACE
        if (!action && QString(entry.first)!="kumo-vst") action = getAction(entry.first);
#endif
        if (action) item(top,entry.first,entry.second,entry.first,action);
    }
    auto back = item(top,"classic",tr("经典布局"));
    connect(back,&QToolButton::clicked,studio,&QAction::trigger);
    rows->addLayout(top);
    auto transport = new QWidget;
    transport->setObjectName("studioTransport");
    auto bottom = new QHBoxLayout(transport);
    bottom->setSpacing(4);
    bottom->setContentsMargins(12,1,8,1);
    play = item(bottom,"play",tr("播放或停止当前材料"),"play");
    play->setCheckable(true);
    connect(play,&QToolButton::clicked,this,&StudioBar::toggle);
    clock = new QLabel;
    clock->setObjectName("studioClock");
    clock->setAlignment(Qt::AlignCenter);
    clock->setMinimumWidth(132);
    bottom->addWidget(clock);
    pass = new QLabel;
    pass->setAlignment(Qt::AlignCenter);
    pass->setMinimumWidth(78);
    bottom->addWidget(pass);
    auto target = new QWidget;
    target->setObjectName("studioListening");
    auto choicesRow = new QHBoxLayout(target);
    choicesRow->setContentsMargins(2,2,2,2);
    choicesRow->setSpacing(1);
    bottom->addWidget(target);
    for (int source : {1,0,2}) {
        auto label = source == 0 ? tr("原曲") : (source == 1 ? tr("乐谱") : tr("一起播放"));
        auto button = item(choicesRow,"listen-"+QString::number(source),label);
        button->setCheckable(true);
        connect(button,&QToolButton::clicked,this,[this,source]{choose(source,false);});
        sources.append(button);
    }
    auto replay = item(bottom,"replay",tr("从句首重听"),"back");
    connect(replay,&QToolButton::clicked,this,[this]{
        const int live = liveSource();
        choose(live >= 0 && live < MidiPreview ? live : selected, true);
    });
    bottom->addStretch();
    if (auto action=main->findChild<QAction*>("kumo-score-video"))
        video = item(bottom,"video",tr("动态乐谱视频"),"post",action);
    if (auto output = getAction("file-export"))
        exportScore = item(bottom, "export", tr("导出 PDF / MIDI / 音频"), {}, output);
    if (auto action=main->findChild<QAction*>("performance-editor"))
        editor = item(bottom,"editor",tr("演奏编辑"),"daw",action);
    compare = item(bottom,"comparison",tr("显示乐谱对照"),{},comparison);
    auto more = new QToolButton;
    more->setObjectName("studio-menu");
    more->setText(tr("工作视图"));
    more->setFocusPolicy(Qt::NoFocus);
    more->setMenu(main->findChild<QMenu*>("kumoWorkspaceMenu"));
    more->setPopupMode(QToolButton::InstantPopup);
    bottom->addWidget(more);
    rows->addWidget(transport);
    addWidget(strip);
    setStyleSheet(R"(
        QToolBar#kumoStudioBar {background:#1C2027; padding:0; border:0;}
        #studioStrip {background:#1C2027;}
        #studioTransport {background:#1C2027;}
        #studioListening {background:#151920; border-radius:5px;}
        #studioStrip #studioListening QToolButton {height:26px; padding:0 10px;}
        #studioStrip #studioListening QToolButton:checked {background:#2B4460;color:#A6D4FF;}
        #studioStrip QToolButton#studio-video:enabled {background:#253A50;color:#A6D4FF;}
        #studioStrip QLabel, #studioStrip QToolButton {font:12px "Microsoft YaHei UI"; color:#E6ECF5;}
        #studioStrip QLabel#studioLogo {font: bold 18px "Segoe UI"; color:#f0f5fb;}
        #studioStrip QLabel#studioTitle {font-weight:600; color:#97A3B6;}
        #studioStrip QLabel#studioClock {font: bold 14px "Consolas"; color:#E6ECF5; padding:4px 7px; background:#14171C; border-radius:4px;}
        #studioStrip QToolButton {border:none; border-radius:4px; padding:0 9px; height:28px; background:transparent;}
        #studioStrip QToolButton[station="true"] {border-radius:0; height:35px; padding:0 12px; border-bottom:2px solid transparent;}
        #studioStrip QToolButton:enabled:hover {background:#2D3440; color:#ffffff;}
        #studioStrip QToolButton:checked {background:#253A50; color:#A6D4FF;}
        #studioStrip QToolButton[station="true"]:checked {background:#253A50;color:#A6D4FF;border-bottom-color:#4EA1F3;}
        #studioStrip #studioListening QToolButton#studio-listen-0:checked {background:#1B3B34;color:#89E8C8;}
        #studioStrip QToolButton#studio-play {background:#253A50;}
        #studioStrip QToolButton#studio-play:checked {background:#104c7a;}
        #studioStrip QToolButton:disabled {color:#545E6E;}
        #studioStrip QToolButton::menu-indicator {image:none;}
    )");
    connect(&timer,&QTimer::timeout,this,&StudioBar::refresh);
}
void StudioBar::showEvent(QShowEvent* e) {
    QToolBar::showEvent(e);
    refresh();
    timer.start();
}
void StudioBar::hideEvent(QHideEvent* e) {
    timer.stop();
    QToolBar::hideEvent(e);
}
void StudioBar::setWorkspace(const QString& mode) {
    if (editor) editor->setVisible(mode=="arrange");
    if (video) video->setVisible(mode=="post");
    if (exportScore) exportScore->setVisible(mode=="post");
    compare->setVisible(mode=="daw" || mode=="transcribe");
    selectTarget(mode=="transcribe" ? 0 : 1);
    refresh();
}
void StudioBar::selectTarget(int target) {
    selected = target;
    // The source buttons deliberately keep focus on the score. A new click
    // belongs to the score even when Qt sends no second focus-in event.
    if (auto view = main->currentScoreView()) {
        if (selected == 1) view->removeEventFilter(this);
        else view->installEventFilter(this);
    }
}
bool StudioBar::eventFilter(QObject* watched, QEvent* event) {
    // Restoring the docks can focus the score briefly, even in a full-screen
    // spectrum. Only a user action on the score changes the keyboard target.
    const auto reason = event->type() == QEvent::FocusIn
        ? static_cast<QFocusEvent*>(event)->reason() : Qt::OtherFocusReason;
    if (isVisible() && selected != 1 && watched == main->currentScoreView()
        && (event->type() == QEvent::MouseButtonPress || reason == Qt::TabFocusReason
            || reason == Qt::BacktabFocusReason)) {
        selectTarget(1);
        refresh();
    }
    return QToolBar::eventFilter(watched, event);
}
void StudioBar::refresh() {
    auto score = main->currentScore();
    auto active = liveSource();
    // Polling a preview must never change what the next Space press does.
    const int display = active < 0 ? selected : active;
    const int interval=active>=0 ? 64 : 240;
    if (timer.interval()!=interval) timer.setInterval(interval);
    if (play->isChecked()!=(active>=0)) play->setChecked(active>=0);
    const QString label = active>=0 ? tr("停止当前播放（空格）") : tr("播放所选材料（空格）");
    if (play->toolTip()!=label) { play->setToolTip(label); play->setAccessibleName(label); }
    play->setEnabled(score || active>=0);
    for (auto button:sources) {
        button->setChecked(button->objectName().endsWith(QString::number(display)));
        button->setEnabled(score);
    }
    const auto name=score ? score->masterScore()->fileInfo()->completeBaseName() : QString();
    title->setText(title->fontMetrics().elidedText(name.isEmpty() && score ? score->name() : name,Qt::ElideMiddle,title->width()));
    if (!score) { clock->setText("—"); pass->clear(); return; }
#ifdef SCRIPT_INTERFACE
    if (auto midi=activeMidiPreview()) {
        clock->setText(timeText(midi->playbackMs()));
        pass->setText(midi->playbackLabel());
        return;
    }
#endif
    auto master=score->masterScore();
    const bool playing=seq && seq->isPlaying() && seq->score()==master;
    int t=qMax(0,score->playPos().ticks()), occurrence=0;
    if (playing) {
        const int ut=qMax(0,seq->getCurTick());
        const auto& repeats=master->repeatList();
        t=repeats.utick2tick(ut);
        for (auto r:repeats) {
            if (r->utick>ut) break;
            if (t>=r->tick && t<r->tick+r->len()) ++occurrence;
        }
    }
    if (display==VideoPreviewSource) {
        clock->setText(timeText(project()->property("position").toDouble()));
        pass->setText(tr("视频预览"));
    } else if (display==0) {
        if (!player()) { clock->setText(tr("请打开原曲")); pass->clear(); return; }
        const bool ready=player()->property("audioReady").toBool();
        clock->setText(ready ? timeText(player()->property("shownPosition").toDouble()) : tr("请打开原曲"));
        pass->setText(active==0?tr("正在听原曲"):tr("原曲位置"));
    } else {
        int bar=0,beat=0,tick=0;
        master->sigmap()->tickValues(qMax(0,t),&bar,&beat,&tick);
        clock->setText(tr("%1 小节  %2 拍").arg(bar+1).arg(beat+1));
        pass->setText(playing ? tr("第 %1 遍").arg(qMax(1,occurrence)) : tr("已停止"));
    }
}
void StudioBar::showHint(QObject* root) {
    if (!root) return;
    auto hint = root->property("transportHint").toString();
    if (hint.isEmpty() && liveSource()<0) hint = root->property("status").toString();
    if (!hint.isEmpty()) main->showMessage(hint,4500);
}
void StudioBar::choose(int target, bool restart) {
#ifdef SCRIPT_INTERFACE
    if (activeMidiPreview() || liveSource() == VideoPreviewSource) {
        stopSession();
        selectTarget(target);
        if (!restart) { toggle(); return; }
    }
#endif
    const int current=liveSource();
    if (current<0 && !restart) {
        selectTarget(target);
        refresh();
        return;
    }
    auto root=player(target!=1 || current==0);
    if (target==1 && (!root || root->property("selectedAssociation").toInt()<0) && (current<0 || current==1)) {
        selectTarget(1);
        getAction("rewind")->trigger();
        if (current<0) getAction("play")->trigger();
    } else if (root) {
        QMetaObject::invokeMethod(root,"chooseTransport",Q_ARG(QVariant,target),Q_ARG(QVariant,restart));
        selectTarget(root->property("transportTarget").toInt());
        showHint(root);
    }
    refresh();
}
bool StudioBar::playKey(bool scoreCommand) {
    const auto live=liveSource();
    // A joint take stops as a unit. For a separate recording, leave the
    // decision to pause it to the existing "stop audio on score" preference.
    if (scoreCommand && (live == 1 || live == VideoPreviewSource ||
                         (selected == 1 && (live < 0 || live == 0))))
        return false;
    toggle();
    if (scoreCommand) getAction("play")->setChecked(seq && seq->isPlaying());
    return true;
}
void StudioBar::toggle() {
    if (liveSource()>=0) {stopSession();return;}
    if (selected==1) getAction("play")->trigger();
    else if (auto root=player(true)) {
        if (!root->property("audioReady").toBool()) {
#ifdef SCRIPT_INTERFACE
            showReferencePanel(true);
#endif
            main->showMessage(tr("请在原曲参考里打开录音。"),4000);
            return;
        }
        if (selected==0 && main->property("kumoWorkspaceView").toString()=="transcribe") {
            auto source=main->findChild<QToolButton*>("transcriptionPlay");
            if (source && source->isEnabled() && source->parentWidget()->isVisible()) {source->click();refresh();return;}
        }
        root->setProperty("transportTarget",selected);
        QMetaObject::invokeMethod(root,"toggleReferencePlayback");
        showHint(root);
    }
    refresh();
}
void StudioBar::stopSession() {
#ifdef SCRIPT_INTERFACE
    if (auto midi=activeMidiPreview()) { midi->stopPreview(); refresh(); return; }
#endif
    if (auto audio=project()) {
        if (audio->property("playing").toBool()) {
            if (scoreVideoOwnsPlayback(audio)) {
                if (auto panel = main->findChild<ScoreVideoPanel*>()) panel->stopPlayback();
                else QMetaObject::invokeMethod(audio,"stop");
                refresh();
                return;
            }
            const bool joint=audio->property("joint").toBool();
            if (auto root=player()) QMetaObject::invokeMethod(root,"stopJoint");
            else QMetaObject::invokeMethod(audio,"stop");
            if (joint) { refresh(); return; }
        }
    }
    if (seq && seq->isPlaying()) getAction("play")->trigger();
    refresh();
}
} // namespace Ms

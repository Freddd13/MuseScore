// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../scoreview.h"
#include "../musescore.h"
#include "../shortcut.h"
#include "../performanceeditor/parameteredit.h"
#include "featuregate.h"
#include "libmscore/voicetransfer.h"
#include "libmscore/chord.h"
#include "libmscore/score.h"
#include "libmscore/select.h"
#include "libmscore/slur.h"
#include "libmscore/pedal.h"
#include "libmscore/undo.h"
#include <QMenu>
#include <QStatusBar>

namespace Ms { namespace NotationKeys {
inline bool personal(const QByteArray& key)
{
    return key.startsWith("kumo-voice-") || key.startsWith("kumo-slur-") || key.startsWith("kumo-pedal-");
}
inline bool handled(QAction* a)
{
    const auto key = a->data().toByteArray();
    return personal(key) || key == "add-slur" || key == "flip";
}
inline void addMenu(QMenu* popup, Element* obj)
{
    if (obj->isNote() || obj->isChord() || obj->isTuplet() || obj->score()->selection().isRange()) {
        for (bool copy : {false, true}) {
            auto group = popup->addMenu(copy ? QObject::tr("复制到声部") : QObject::tr("移到声部"));
            const QByteArray prefix = copy ? "kumo-voice-copy-" : "kumo-voice-move-";
            for (int i = 1; i <= VOICES; ++i) {
                const auto id = prefix + QByteArray::number(i);
                group->addAction(getAction(id.constData()));
            }
        }
    }
    if (obj->isNote() || obj->isRest() || obj->isChord() || obj->isMeasure()) {
        auto section = popup->addMenu(QObject::tr("踏板与圆滑线"));
        for (auto key : {"kumo-pedal-down","kumo-pedal-up","add-slur","kumo-slur-free"})
            section->addAction(getAction(key));
    } else if (obj->isPedalSegment() || obj->isPedal()) {
        auto styles = popup->addMenu(QObject::tr("踏板样式"));
        for (auto key : {"kumo-pedal-bracket","kumo-pedal-ped","kumo-pedal-star",
                         "kumo-pedal-change","kumo-pedal-line"})
            styles->addAction(getAction(key));
        styles->addAction(getAction("kumo-pedal-begin"));
        styles->addAction(getAction("kumo-pedal-end"));
    } else if (obj->isSlur() || obj->isSlurSegment()) {
        popup->addAction(getAction("flip"));
        popup->addAction(getAction("kumo-slur-free"));
        auto sides = popup->addMenu(QObject::tr("端点位置"));
        for (auto key : {"kumo-slur-start-auto","kumo-slur-start-up","kumo-slur-start-down"})
            sides->addAction(getAction(key));
        sides->addSeparator();
        for (auto key : {"kumo-slur-end-auto","kumo-slur-end-up","kumo-slur-end-down"})
            sides->addAction(getAction(key));
        popup->addAction(getAction("kumo-slur-avoid"));
        popup->addAction(getAction("kumo-slur-reset"));
    }
}
inline void pedalStyle(Pedal* line, const QByteArray& key)
{
    auto set = [&](Pid pid, QVariant value) { static_cast<ScoreElement*>(line)->undoChangeProperty(pid,value); };
    if (key=="kumo-pedal-line") set(Pid::LINE_VISIBLE,!line->lineVisible());
    else if (key=="kumo-pedal-begin") set(Pid::BEGIN_HOOK_TYPE,int(line->beginHookType()==HookType::HOOK_90 ? HookType::NONE : HookType::HOOK_90));
    else if (key=="kumo-pedal-end") set(Pid::END_HOOK_TYPE,int(line->endHookType()==HookType::HOOK_90 ? HookType::NONE : HookType::HOOK_90));
    else {
        const bool star = key=="kumo-pedal-star";
        const bool ped = star || key=="kumo-pedal-ped";
        const auto hook = key=="kumo-pedal-change" ? HookType::HOOK_45 : HookType::HOOK_90;
        set(Pid::BEGIN_TEXT,ped ? QString("<sym>keyboardPedalPed</sym>") : QString());
        set(Pid::CONTINUE_TEXT,ped ? QString("(<sym>keyboardPedalPed</sym>)") : QString());
        set(Pid::END_TEXT,star ? QString("<sym>keyboardPedalUp</sym>") : QString());
        set(Pid::BEGIN_HOOK_TYPE,int(ped ? HookType::NONE : hook));
        set(Pid::END_HOOK_TYPE,int(star ? HookType::NONE : hook));
        set(Pid::LINE_VISIBLE,!star);
    }
}
inline void freeSlur(Slur* slur, const QByteArray& key)
{
    auto set = [&](Pid pid, QVariant value) { static_cast<ScoreElement*>(slur)->undoChangeProperty(pid,value); };
    if (key=="kumo-slur-free") {
        const bool enable=!slur->getProperty(Pid::FREE_SLUR_MODE).toBool();
        set(Pid::FREE_SLUR_MODE,enable);
        if(enable && slur->getProperty(Pid::FREE_SLUR_NODES).toString().size()<=2)
            set(Pid::FREE_SLUR_AUTO,true);
        return;
    }
    set(Pid::FREE_SLUR_MODE,true);
    if(key=="kumo-slur-avoid")
        set(Pid::FREE_SLUR_AUTO,!slur->getProperty(Pid::FREE_SLUR_AUTO).toBool());
    else if(key=="kumo-slur-reset") {
        set(Pid::FREE_SLUR_NODES,QString("[]"));
        set(Pid::FREE_SLUR_AUTO,true);
    } else {
        set(key.startsWith("kumo-slur-start-") ? Pid::FREE_SLUR_START_SIDE : Pid::FREE_SLUR_END_SIDE,
            key.endsWith("-up") ? -1 : key.endsWith("-down") ? 1 : 0);
    }
}
inline bool transfer(Score* score, int voice, bool copy)
{
    const QString problem = transferVoice(score, voice, copy);
    if (!problem.isEmpty()) {
        mscore->statusBar()->showMessage(problem, 6500);
        return false;
    }
    mscore->statusBar()->clearMessage();
    return true;
}
inline bool dispatch(ScoreView* view, const QByteArray& key, Element* edited)
{
    if (!personal(key)) return false;
    if (!personalFeaturesEnabled() || !view->score() || view->textEditMode()) return true;
    auto score = view->score();
    if (key.startsWith("kumo-voice-")) {
        transfer(score, key.right(1).toInt()-1, key.startsWith("kumo-voice-copy-"));
        return true;
    }
    auto tip = [](QString text){mscore->statusBar()->showMessage(text,2600);};
    const auto& selection=score->selection();
    if (key=="kumo-pedal-down" || key=="kumo-pedal-up") {
        int track=selection.isRange() ? selection.staffStart()*VOICES : -1;
        int start=selection.isRange() ? selection.tickStart().ticks() : INT_MAX;
        int end=selection.isRange() ? selection.tickEnd().ticks() : 0;
        if (!selection.isRange()) for(auto cr:score->getSelectedChordRests()) {
            if(cr->isGrace()) continue;
            if(cr->tick().ticks()<start) {track=cr->track();start=cr->tick().ticks();}
            end=qMax(end,cr->tick().ticks()+cr->actualTicks().ticks());
        }
        if(track<0 || end<=start) {tip(QObject::tr("请先选中音符、休止符或要调整踏板的范围。"));return true;}
        QString message;
        if(!ParameterEdit::paintPedal(score,track,start,end,key=="kumo-pedal-down",&message))
            tip(message.isEmpty()?QObject::tr("这段踏板已是指定状态。"):message);
        return true;
    }
    const bool pedal=key.startsWith("kumo-pedal-");
    QSet<Element*> targets;
    auto add=[&](Element* e){
        if(!e)return;
        if(e->isPedalSegment() || e->isSlurSegment()) e=toSpannerSegment(e)->spanner();
        if(e && (pedal ? e->isPedal() : e->isSlur()))targets.insert(e);
    };
    if(edited) add(edited);
    else if(!selection.isRange()) for(auto e:selection.elements()) add(e);
    if(targets.isEmpty()) {
        if(!edited && key=="kumo-slur-free" && !score->getSelectedChordRests().isEmpty()) {
            Slur model(score);
            model.setProperty(Pid::FREE_SLUR_MODE,true);
            model.setProperty(Pid::FREE_SLUR_AUTO,true);
            view->cmdAddSlur(&model);
        } else tip(pedal ? QObject::tr("请先选择一条踏板线。") : QObject::tr("请先选中圆滑线。"));
        return true;
    }
    const bool own=!score->undoStack()->active();
    if (own) score->startCmd();
    for(auto target:targets) {
        if (pedal) pedalStyle(toPedal(target),key);
        else freeSlur(toSlur(target),key);
    }
    if (own) score->endCmd();
    else score->update();
    return true;
}
}}

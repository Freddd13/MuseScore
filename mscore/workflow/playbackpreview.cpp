// Copyright (C) 2026 Freddd13 and contributors; GPL version 2.
#include "arrangementaudition.h"
#include <atomic>
#include <unordered_map>
#include <array>
#include "playbackpreview.h"
#include "workflowcontext.h"
#include "referencebus.h"
#include "libmscore/chord.h"
#include "libmscore/note.h"
#include "libmscore/measure.h"
#include "libmscore/segment.h"
#include "libmscore/score.h"
#include "libmscore/playbacktiming.h"
#include "libmscore/repeatlist.h"
#include "libmscore/repeatexpansion.h"
#include "libmscore/rendermidi.h"
#include "libmscore/synthesizerstate.h"
#include "libmscore/tempo.h"
#include "libmscore/tie.h"
#include "libmscore/spannermap.h"
#include "libmscore/spanner.h"
#include "libmscore/harmony.h"
#include "libmscore/instrument.h"
#include "libmscore/part.h"
#include "mscore/musescore.h"
#include "mscore/scoreview.h"
#include "mscore/seq.h"
#include "mscore/shortcut.h"
#include <QAction>
#include <QCoreApplication>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QSignalBlocker>
#include <cmath>
#include <algorithm>
#include <memory>
namespace Ms {
namespace {
// Built before publication to the sequencer. On the audio thread each attack samples
// the selected version, and each release belongs to the take which played it.
struct VoiceGate {
    int take = 0;
    std::atomic<int> delta{0};
    std::atomic<bool> played{false};
};
struct Audition {
    QVector<PlaybackPreviewMaterial> versions;
    QHash<const Note*,int> deltas;
    std::atomic<int> selected{0};
    std::atomic<bool> enabled{false};
    std::atomic<const EventMap*> overlay{nullptr};
    std::array<uchar,256*128> held{};
    QHash<const NPlayEvent*,int> tags;
    std::unordered_map<const NPlayEvent*, VoiceGate> byEvent;

    void addNotes(EventMap& stream, int resume) {
        tags.clear();
        if (versions.isEmpty()) return;
        for (int i=0; i<versions.size(); ++i) {
            auto add=[&](const EventMap& source) {
                for (const auto& value:source) {
                    const auto type=value.second.type();
                    if (type!=ME_NOTEON && type!=ME_NOTEOFF) continue;
                    auto pos=stream.insert(value);
                    tags.insert(&pos->second,i+1);
                }
            };
            if (resume>0) add(restoredPlaybackEvents(versions[i].events,resume));
            add(versions[i].events);
        }
    }
};
Audition audition;
struct Session {
      QPointer<Score> score;
      ScoreContentState state;
      QString key;
      PlaybackPreviewMaterial original, proposed;
      EventMap activeEvents;
      std::unique_ptr<RepeatExpansionScope> repeatPolicy;
      bool active=false,candidate=false,restoringLoop=false,loopTouched=false,oldLoop=false;
      bool restoringCount=false,countTouched=false,oldCount=false,repeating=false,stopping=false,joint=false;
      quint64 generation=0;
      QPointer<QObject> restartOwner;
      std::function<void()> restart;
      int position=-1, begin=-1, end=-1;
      bool hasPosition=false;
      QVariantMap range;
      QPointer<QObject> connections;
};
Session& session(){static Session value;return value;}
bool current(Score* score){auto& s=session();return score&&s.score==score&&s.state==score->masterScore()->state();}
void publish(bool playing){auto& s=session();workflowContext()->setAudition({{"mode",s.candidate?"candidate":"score"},{"playing",playing},{"tick",s.position},{"fromUtick",s.begin},{"untilUtick",s.end}});}
QString noteKey(const Note* n){
      auto chord=n->chord();int grace=-1;if(chord->isGrace()&&chord->parent()&&chord->parent()->isChord())grace=toChord(chord->parent())->graceNotes().indexOf(chord);
      const auto& notes=chord->notes();auto found=std::find(notes.begin(),notes.end(),n);
      return QString("%1:%2:%3:%4").arg(chord->tick().ticks()).arg(n->track()).arg(grace).arg(found-notes.begin());
}
QHash<QString,const Note*> sourceNotes(Score* score){
      QHash<QString,const Note*> result;
      for(auto seg=score->firstSegment(SegmentType::ChordRest);seg;seg=seg->next1(SegmentType::ChordRest))for(int t=0;t<score->ntracks();++t){auto e=seg->element(t);if(!e||!e->isChord())continue;auto chords=toChord(e)->graceNotes();chords.append(toChord(e));for(auto chord:chords)for(auto note:chord->notes())result.insert(noteKey(note),note);}
      return result;
}
void release(){
      auto& s=session();s.active=false;audition.overlay.store(nullptr);audition.enabled.store(false);setReferenceClock({});setReferenceEndTick(-1);
      if(seq)seq->invalidatePlaybackEvents();
      s.repeatPolicy.reset();
      if(auto action=getAction("loop")){if(!s.loopTouched){s.restoringLoop=true;action->setChecked(s.oldLoop);s.restoringLoop=false;}}
      if(auto action=getAction("countin")){if(!s.countTouched){s.restoringCount=true;action->setChecked(s.oldCount);s.restoringCount=false;}}
      publish(false);
}
double mapClock(const QVector<QPair<double,double>>& points,double value,bool inverse=false){
      if(points.size()<2)return value;
      auto x=[inverse](const QPair<double,double>& p){return inverse?p.second:p.first;};auto y=[inverse](const QPair<double,double>& p){return inverse?p.first:p.second;};
      auto next=std::upper_bound(points.cbegin(),points.cend(),value,[&](double v,const QPair<double,double>& p){return v<x(p);});
      if(next==points.cbegin())return value+y(points.front())-x(points.front());if(next==points.cend())return value+y(points.back())-x(points.back());auto before=next-1;return y(*before)+(value-x(*before))*(y(*next)-y(*before))/(x(*next)-x(*before));
}
}
PlaybackPreviewMaterial renderPlaybackPreview(Score* original,Score* rendered,bool pianoPedal,int repeatPolicy){
      PlaybackPreviewMaterial result;auto source=original->masterScore(),copy=rendered->masterScore();
      const bool expand=repeatPolicy<0?MScore::playRepeats:bool(repeatPolicy);
      RepeatExpansionScope sourcePolicy(source,expand),copyPolicy(copy,expand);
      result.repeatPolicy=repeatPolicy;
      copy->tempomap()->setRelTempo(source->tempomap()->relTempo());
      if (pianoPedal) rendered->renderMidi(&result.events,true,expand,mscore->midiRenderingState());
      else {
            const bool previous = copy->expandRepeats(); copy->setExpandRepeats(expand);
            const auto synthState = mscore->midiRenderingState();
            MidiRenderer::Context context(synthState); context.renderHarmony = true; context.pedalPlayback = false;
            MidiRenderer(rendered).renderScore(&result.events, context);
            copy->setExpandRepeats(previous);
            }
      const auto notes=sourceNotes(original);
      QHash<int,int> channels;
      for(int part=0;part<qMin(original->parts().size(),rendered->parts().size());++part){
            auto from=rendered->parts()[part],to=original->parts()[part];
            for(const auto& change:*from->instruments()){
                  const auto old=change.second,now=to->instrument(Fraction::fromTicks(change.first));
                  for(int i=0;i<qMin(old->channel().size(),now->channel().size());++i){const int a=old->channel(i)->channel(),b=now->channel(i)->channel();if(a>=0&&b>=0&&b<256)channels.insert(a,b);}
                  }
            }
      QHash<QString,const Harmony*> harmonies;
      original->scanElements(&harmonies,[](void* context,Element* element){if(element->isHarmony()){auto h=toHarmony(element);static_cast<QHash<QString,const Harmony*>*>(context)->insert(QString("%1:%2:%3").arg(h->tick().ticks()).arg(h->track()).arg(h->harmonyName()),h);}},false);
      QHash<const Note*,const Note*> remapped;
      auto remap=[&](const Note* note)->const Note*{if(!note)return nullptr;auto it=remapped.constFind(note);if(it!=remapped.cend())return *it;auto mapped=notes.value(noteKey(note),nullptr);remapped.insert(note,mapped);return mapped;};
      for(auto& pair:result.events){auto& e=pair.second;if(e.type()>=0x80&&e.type()<0xf0&&channels.contains(e.channel()))e.setChannel(uchar(channels.value(e.channel())));e.setNote(remap(e.note()));e.setNoteEventOwner(remap(e.noteEventOwner()));if(auto h=e.harmony())e.setHarmony(harmonies.value(QString("%1:%2:%3").arg(h->tick().ticks()).arg(h->track()).arg(h->harmonyName()),nullptr));}
      QSet<int> ticks{0,source->repeatList().ticks()};
      for(auto repeat:source->repeatList()){
            ticks.insert(repeat->utick);ticks.insert(repeat->utick+repeat->len());
            for(auto map:{source->tempomap(),copy->tempomap()})for(const auto& tempo:*map)if(tempo.first>=repeat->tick&&tempo.first<=repeat->tick+repeat->len()){
                  const int t=repeat->utick+tempo.first-repeat->tick;ticks.insert(t);if(t>0)ticks.insert(t-1);
                  }
            }
      auto ordered=ticks.values();std::sort(ordered.begin(),ordered.end());
      for(int tick:ordered){const double from=PlaybackTiming::time(source,tick),to=PlaybackTiming::time(copy,tick);if(result.clock.isEmpty()||(from>result.clock.back().first&&to>result.clock.back().second))result.clock.append({from,to});}
      return result;
}
void alignPreviewReference(PlaybackPreviewMaterial& material){
      if(material.reference.isEmpty())return;
      QVector<QPair<double,double>> audio;for(auto v:material.reference.value("clock").toList()){auto p=v.toMap();audio.append({p.value("score").toDouble(),p.value("output").toDouble()});}
      QVector<double> positions;for(const auto& point:material.clock)positions.append(point.first);for(const auto& point:audio)positions.append(mapClock(material.clock,point.first,true));std::sort(positions.begin(),positions.end());positions.erase(std::unique(positions.begin(),positions.end()),positions.end());
      QVariantList clock;for(double position:positions)clock.append(QVariantMap{{"score",position},{"output",mapClock(audio,mapClock(material.clock,position))}});material.reference["clock"]=clock;
}
QVariantMap playbackPreviewReferencePlan(Score* score,bool proposed,int resumeTick){
      if(!current(score))return {};const auto& material=proposed?session().proposed:session().original;auto plan=material.reference;if(plan.isEmpty())return plan;
      QVector<QPair<double,double>> clock;for(auto v:plan.value("clock").toList()){auto point=v.toMap();clock.append({point.value("score").toDouble(),point.value("output").toDouble()});}
      const int startFrame=plan.value("startFrame").toInt();const double output=mapClock(clock,PlaybackTiming::time(score->masterScore(),resumeTick));
      const double offset=(output-double(startFrame)/MScore::sampleRate)*1000.;
      if(offset>0){QVariantList clips;for(auto value:plan.value("clips").toList()){auto clip=value.toMap();QVariantList pieces;
                  for(auto v:clip.value("pieces").toList()){auto piece=v.toMap();const double at=piece.value("at").toDouble(),duration=piece.value("duration").toDouble(),cut=qMax(0.,offset-at);if(cut>=duration-.000001)continue;const double from=piece.value("from").toDouble(),until=piece.value("until").toDouble();piece["from"]=from+(until-from)*cut/duration;piece["at"]=qMax(0.,at-offset);piece["duration"]=duration-cut;pieces.append(piece);}if(!pieces.isEmpty()){clip["pieces"]=pieces;clips.append(clip);}}
            plan["clips"]=clips;plan["startFrame"]=int(std::llround(output*MScore::sampleRate));plan["resumeOffset"]=offset;}
      plan["fromUtick"]=resumeTick;plan["usesPreview"]=true;return plan;
}
bool playbackPreviewActive(Score* score,bool proposed){auto& s=session();return current(score)&&s.active&&s.candidate==proposed&&((seq&&seq->isPlaying())||workflowContext()->audition().value("preparing").toBool());}
bool playbackPreviewPrepared(Score* score,const QString& key){return current(score)&&session().key==key;}
EventMap restoredPlaybackEvents(const EventMap& events,int tick){
      struct Key {NPlayEvent attack;bool pressed=true;};
      QHash<int,Key> keys;QHash<int,int> pedal;
      auto controls=[&](const NPlayEvent& e){
            const int channel=e.channel(),controller=e.controller();
            if(controller!=64&&controller!=120&&controller!=121&&controller!=123)return;
            if(controller==64)pedal[channel]=e.value();
            else if(controller==121)pedal[channel]=0;
            for(auto note=keys.begin();note!=keys.end();){
                  if(note->attack.channel()!=channel){++note;continue;}
                  if(controller==123)note->pressed=false;
                  if(controller==120 || ((controller==64||controller==121||controller==123)&&pedal.value(channel)<64&&!note->pressed))note=keys.erase(note);
                  else ++note;
            }
      };
      for(auto it=events.cbegin();it!=events.lower_bound(tick);++it){
            const auto& e=it->second;const int key=e.channel()*128+e.pitch();
            if(e.type()==ME_NOTEON&&e.velo())keys.insert(key,{e,true});
            else if(e.type()==ME_NOTEOFF||(e.type()==ME_NOTEON&&!e.velo())){
                  auto found=keys.find(key);if(found!=keys.end()){if(pedal.value(e.channel())>=64)found->pressed=false;else keys.erase(found);}
            }else if(e.type()==ME_CONTROLLER)controls(e);
      }
      QSet<int> boundary;auto at=events.equal_range(tick);
      for(auto it=at.first;it!=at.second;++it){
            const auto& e=it->second;
            if(e.type()==ME_NOTEON||e.type()==ME_NOTEOFF)boundary.insert(e.channel()*128+e.pitch());
            else if(e.type()==ME_CONTROLLER)controls(e);
      }
      EventMap result;
      // Pedal state precedes restored note-on/off pairs at the same output frame.
      for(auto it=pedal.cbegin();it!=pedal.cend();++it)if(it.value()>0){NPlayEvent event(ME_CONTROLLER,it.key(),64,it.value());event.setNominalTick(qMax(0,tick));result.insert({tick,event});}
      for(auto it=keys.cbegin();it!=keys.cend();++it){
            if(boundary.contains(it.key()))continue;auto attack=it->attack;
            if(attack.note()&&attack.note()->part()->instrument(attack.note()->tick())->useDrumset())continue;
            attack.setNominalTick(qMax(0,tick));result.insert({tick,attack});
            if(!it->pressed){attack.setVelo(0);result.insert({tick,attack});}
      }
      return result;
}
EventMap resumePlaybackPreview(const EventMap& events,int tick){
      auto result=restoredPlaybackEvents(events,tick);result.insert(events.cbegin(),events.cend());return result;
}
void preparePlaybackPreview(Score* score,const QString& key,PlaybackPreviewMaterial original,PlaybackPreviewMaterial proposed){
      auto& s=session();const bool hadPosition=current(score)&&s.hasPosition;const int resume=hadPosition?(s.active&&seq&&seq->isPlaying()?seq->getCurEventTick():s.position):-1;stopPlaybackPreview();if(s.connections)delete s.connections;
      if (!audition.versions.isEmpty() && s.restartOwner==s.score) {
            s.restartOwner.clear();
            s.restart={};
      }
      audition.versions.clear();
      audition.deltas.clear();
      audition.tags.clear();
      audition.byEvent.clear();
      s.score=score;s.state=score->masterScore()->state();s.key=key;s.original=std::move(original);s.proposed=std::move(proposed);s.position=resume;s.hasPosition=hadPosition;
      auto context=new QObject(qApp);s.connections=context;
      QObject::connect(score,&QObject::destroyed,context,[]{stopPlaybackPreview(true);auto& s=session();s.score.clear();s.original={};s.proposed={};audition.versions.clear();audition.byEvent.clear();audition.tags.clear();});
      if(seq){
            QObject::connect(seq,&Seq::started,context,[]{if(session().active)publish(true);});
            QObject::connect(seq,&Seq::heartBeat,context,[](int,int tick,int){auto& s=session();if(!s.active)return;if(!current(s.score)||seq->score()!=s.score->masterScore()||!mscore->currentScore()||mscore->currentScore()!=s.score){stopPlaybackPreview(true);return;}s.position=seq->getCurEventTick();});
            QObject::connect(seq,&Seq::stopped,context,[]{auto& s=session();if(s.active&&!seq->isPlaying()){s.position=referenceReachedTick()==s.end?s.end:seq->getCurEventTick();const bool again=s.repeating&&!s.stopping&&!s.joint&&s.position>=s.end;auto callback=playbackPreviewRepeat();const auto generation=s.generation;release();if(again&&callback)QTimer::singleShot(40,s.connections,[generation,callback]{auto& now=session();if(now.generation==generation&&!now.active&&now.repeating&&current(now.score))callback();});}});
            }
      if(auto loop=getAction("loop"))QObject::connect(loop,&QAction::toggled,context,[](bool){auto& s=session();if(s.active&&!s.restoringLoop)s.loopTouched=true;});
      if(auto count=getAction("countin"))QObject::connect(count,&QAction::toggled,context,[](bool){auto& s=session();if(s.active&&!s.restoringCount)s.countTouched=true;});
}
QVariantMap startPlaybackPreview(Score* score,bool proposed,const QVariantMap& range){
      if(!current(score)||!mscore||mscore->currentScore()!=score)return {{"error",QObject::tr("请回到这份乐谱，更新演奏对应后试听。")}};
      if(!seq||!seq->driver())return {{"error",QObject::tr("请在软件设置中启用声音设备后试听。")}};
      auto& s=session();int resume=s.active&&seq->score()==score->masterScore()?seq->getCurEventTick():s.position;
      const bool join=!s.active && !audition.versions.isEmpty() && range.contains("resumeUtick")
            && seq->isPlaying() && seq->score()==score->masterScore() && !workflowContext()->playbackOwner()
            && !range.value("deferStart").toBool() && referenceEndTick()<0 && !mscore->loop()
            && s.original.repeatPolicy<0 && score->masterScore()->playMode()==PlayMode::SYNTHESIZER;
      if(!join) {
            workflowContext()->finishPlaybackSession();
            if(seq->isPlaying())seq->stopWait();
            if(!seq->isPlaying())seq->synchronizeStoppedGui();
            if(seq->isPlaying()||!seq->backgroundRenderingIdle())return {{"error",QObject::tr("正在停止播放，稍后即可切换效果。")}};
      }
      if(s.active)release();
      std::unique_ptr<RepeatExpansionScope> repeatPolicy;
      const int policy=(proposed?s.proposed:s.original).repeatPolicy;
      if(policy>=0)repeatPolicy.reset(new RepeatExpansionScope(score->masterScore(),bool(policy)));
      int tick=range.value("start",-1).toInt(),end=range.value("end",-1).toInt(),occurrence=qMax(1,range.value("occurrence",1).toInt()),seen=0,from=-1,until=-1;
      for(auto r:score->masterScore()->repeatList()){
            if(from<0&&tick>=r->tick&&tick<r->tick+r->len()&&++seen==occurrence)from=r->utick+tick-r->tick;
            if(from>=0&&end>=r->tick&&end<=r->tick+r->len()&&r->utick+end-r->tick>from){until=r->utick+end-r->tick;break;}
            }
      if(range.contains("untilUtick")) {
            const int requested=range.value("untilUtick").toInt();
            if(requested<0||requested>score->masterScore()->repeatList().ticks())return {{"error",QObject::tr("试听终点已改变，请重新准备这段MIDI。")}};
            until=requested;
            }
      if(from<0||until<=from)return {{"error",QObject::tr("请选择有效谱段和播放第几遍。")}};
      int context=tick;auto measure=score->tick2measure(Fraction::fromTicks(tick));if(measure&&measure->prevMeasure())context=measure->prevMeasure()->tick().ticks();
      if(auto seg=score->tick2segment(Fraction::fromTicks(tick),false,SegmentType::ChordRest))for(int track=0;track<score->ntracks();++track){auto e=seg->element(track);if(!e||!e->isChord())continue;for(auto n:toChord(e)->notes()){QSet<Note*> visited;while(n->tieBack()&&n->tieBack()->startNote()&&!visited.contains(n)){visited.insert(n);n=n->tieBack()->startNote();context=qMin(context,n->chord()->tick().ticks());}}}
      for(auto item:score->spannerMap().map())if(item.second->isPedal()&&item.second->tick().ticks()<tick&&item.second->tick2().ticks()>tick)context=qMin(context,item.second->tick().ticks());
      const int begin=range.value("loopRestart").toBool()||range.value("exactStart").toBool()?from:qMax(0,from-(tick-context));
      if (range.contains("resumeUtick")) {
            resume=range.value("resumeUtick").toInt();
            s.hasPosition=true;
      }
      const auto& material=proposed?s.proposed:s.original;
      const int firstEvent=PlaybackTiming::startTick(material.events,0,score);
      if(!s.hasPosition||resume<begin||resume>=until) {
            if(!(s.hasPosition&&begin==0&&resume<0&&resume>=firstEvent))resume=begin==0?firstEvent:begin;
            }
      if(range.contains("fromEventTick")&&begin==0)resume=qBound(firstEvent,range.value("fromEventTick").toInt(),0);
      if (join) {
            resume=seq->getCurEventTick();
            if(resume<begin || resume>=until) {
                  auto atStart=range;
                  atStart.remove("resumeUtick");
                  s.hasPosition=false;
                  return startPlaybackPreview(score,proposed,atStart);
            }
            // No synthetic reprise of already sounding notes. Existing pedal
            // and controller messages continue to come from the normal stream.
            s.activeEvents=material.events;
            audition.addNotes(s.activeEvents,0);
      } else {
            s.activeEvents=resumePlaybackPreview(material.events,resume);
            audition.addNotes(s.activeEvents,resume);
      }
      if(begin==0&&resume<=0)s.activeEvents.erase(s.activeEvents.begin(),s.activeEvents.lower_bound(resume));
      NPlayEvent endpoint;endpoint.setType(ME_INVALID);s.activeEvents.insert({until,endpoint});
      s.range=range;s.begin=begin;s.end=until;s.position=resume;s.hasPosition=true;s.candidate=audition.versions.isEmpty()?proposed:audition.selected.load()!=0;s.repeatPolicy=std::move(repeatPolicy);s.active=true;s.loopTouched=false;s.countTouched=false;s.joint=range.value("deferStart").toBool();s.repeating=range.value("loop",false).toBool();++s.generation;
      if(auto action=getAction("loop")){s.oldLoop=action->isChecked();s.restoringLoop=true;action->setChecked(false);s.restoringLoop=false;}
      if(auto action=getAction("countin")){s.oldCount=action->isChecked();s.restoringCount=true;action->setChecked(false);s.restoringCount=false;}
      setReferenceClock(proposed?s.proposed.clock:QVector<QPair<double,double>>());setReferenceEndTick(until);
      if (join) {
            indexArrangementEvents(s.activeEvents);
            // Until a new attack is seen, outstanding releases belong to the
            // original take. Do not send all-notes-off or reset the sustain.
            audition.overlay.store(&s.activeEvents);
            publish(true);
            return {{"ok",true},{"sameTransport",true},{"fromUtick",resume},{"untilUtick",until}};
      }
      seq->invalidatePlaybackEvents();seq->setScoreView(mscore->currentScoreView());
      if(range.value("deferStart").toBool()){publish(false);auto state=workflowContext()->audition();state["preparing"]=true;workflowContext()->setAudition(state);}
      else {if(auto play=getAction("play")){QSignalBlocker block(play);play->setChecked(true);}seq->startAtUTick(qMax(0,resume),-1,qMin(0,resume));publish(true);}
      return {{"ok",true},{"mode",proposed?"candidate":"score"},{"fromUtick",resume},{"untilUtick",until}};
}
void stopPlaybackPreview(bool finish){auto& s=session();++s.generation;s.stopping=true;if(s.active&&seq){if(seq->isPlaying())seq->stopWait();if(!seq->isPlaying())seq->synchronizeStoppedGui();}if(s.active)release();if(finish){s.position=-1;s.hasPosition=false;}s.stopping=false;}
bool rewindPlaybackPreview(Score* score,bool deferStart){
      auto& s=session();if(!current(score)||s.range.isEmpty()||(!s.active&&!deferStart))return false;
      auto range=s.range;range.remove("resumeUtick");const bool candidate=s.candidate&&audition.versions.isEmpty();
      stopPlaybackPreview(true);range["exactStart"]=true;range["deferStart"]=deferStart;
      range.remove("fromEventTick");range.remove("loopRestart");
      return startPlaybackPreview(score,candidate,range).value("ok").toBool();
}
const EventMap* liveArrangementNotes() {return audition.overlay.load();}
void indexArrangementEvents(const EventMap& events) {
    auto& s=session();
    if (audition.versions.isEmpty()) return;
    audition.byEvent.clear();
    audition.byEvent.reserve(events.size());
    audition.held.fill(&events==&s.activeEvents ? 1 : 0);
    auto original=s.activeEvents.cbegin();
    for (const auto& pair:events) {
        const auto& e=pair.second;
        if (e.type()==ME_NOTEON || e.type()==ME_NOTEOFF) {
            auto& gate=audition.byEvent[&e];
            gate.take=audition.tags.value(&original->second,0);
            if (gate.take) gate.delta.store(audition.deltas.value(e.noteEventOwner()?e.noteEventOwner():e.note()));
        }
        ++original;
    }
    audition.enabled.store(true);
}
bool admitArrangementEvent(const NPlayEvent& e,bool display) {
    if (!audition.enabled.load() || (e.type()!=ME_NOTEON && e.type()!=ME_NOTEOFF)) return true;
    const auto it=audition.byEvent.find(&e);
    if (it==audition.byEvent.end()) return true;
    auto& gate=it->second;
    if (display) return gate.played.load();
    const int pitch=e.pitch(), channel=e.channel();
    if (pitch<0 || pitch>=128 || channel<0 || channel>=256) return false;
    auto& held=audition.held[channel*128+pitch];
    const bool attack=e.type()==ME_NOTEON && e.velo()>0;
    const bool accept=attack ? gate.take==audition.selected.load() : held==gate.take+1;
    if (accept) held=attack ? uchar(gate.take+1) : 0;
    gate.played.store(accept);
    return accept;
}
// A slider changes future attacks only. Never replace the event table or
// dereference an editor or score from the audio callback.
int phraseVelocityDelta(const NPlayEvent& event) {
    if (!audition.enabled.load()) return 0;
    auto it=audition.byEvent.find(&event);
    return it==audition.byEvent.end() ? 0 : it->second.delta.load(std::memory_order_relaxed);
}
void updatePhraseDeltas(Score* score, const QString& id, const QHash<const Note*,int>& deltas) {
    if (!playbackPreviewPrepared(score,"compare/"+id)) return;
    audition.deltas=deltas;
    for (auto& pair:audition.byEvent) {
        auto e=pair.first;
        if (pair.second.take)
            pair.second.delta.store(deltas.value(e->noteEventOwner()?e->noteEventOwner():e->note()),std::memory_order_relaxed);
    }
}
bool comparingArrangement(Score* score) {
    return session().active && session().score==score && !audition.versions.isEmpty();
}
QVariantMap compareArrangement(Score* score,Score* original,const QStringList& ids,
                               const QVector<Score*>& alternatives,int choice,QVariantMap range,const QHash<const Note*,int>* velocityDeltas) {
    const QString key="compare/"+ids.join('/');
    auto& s=session();
    const bool ready=playbackPreviewPrepared(score,key);
    if (ready && s.active && seq && seq->isPlaying() &&
        (!range.contains("occurrence") || range["occurrence"]==s.range["occurrence"])) {
        audition.selected.store(choice);
        s.candidate=choice!=0;
        s.repeating=range.value("loop",s.repeating).toBool();
        s.position=seq->getCurEventTick();
        publish(true);
        return {{"ok",true},{"sameTransport",true},{"resumeUtick",s.position},{"occurrence",s.range["occurrence"]}};
    }
    if (!ready) {
        auto base=renderPlaybackPreview(score,original);
        QVector<PlaybackPreviewMaterial> rendered;
        if (velocityDeltas) rendered.append(base);
        else for (auto version:alternatives) rendered.append(renderPlaybackPreview(score,version));
        preparePlaybackPreview(score,key,std::move(base),{});
        audition.versions=std::move(rendered);
        if (velocityDeltas) audition.deltas=*velocityDeltas;
    }
    // Read the playhead after preparing the materials, including repeated passes.
    if (seq && seq->isPlaying() && seq->score()==score->masterScore()) {
        const int at=seq->getCurEventTick(), start=range["start"].toInt();
        int pass=0,selected=1;
        for (auto r:score->masterScore()->repeatList()) {
            if (start<r->tick || start>=r->tick+r->len()) continue;
            ++pass;
            if (r->utick+start-r->tick<=at) selected=pass;
        }
        if (!range.contains("occurrence")) range["occurrence"]=selected;
        range["resumeUtick"]=at;
    } else {
        if (!range.contains("occurrence")) range["occurrence"]=ready?s.range.value("occurrence",1):QVariant(1);
        s.hasPosition=false;
    }
    range["exactStart"]=true;
    audition.selected.store(choice);
    setPlaybackPreviewRepeat(score,[score,key]{
        if (!mscore || mscore->currentScore()!=score || !playbackPreviewPrepared(score,key)) return;
        auto next=session().range;
        next.remove("resumeUtick");
        next["loopRestart"]=true;
        session().hasPosition=false;
        startPlaybackPreview(score,false,next);
    });
    return startPlaybackPreview(score,false,range);
}
void setPlaybackPreviewLoop(Score* score,bool enabled){if(current(score))session().repeating=enabled;}
bool playbackPreviewLoop(){return session().repeating;}
void setPlaybackPreviewRepeat(QObject* owner,std::function<void()> callback){auto& s=session();s.restartOwner=owner;s.restart=std::move(callback);}
std::function<void()> playbackPreviewRepeat(){auto& s=session();if(!s.restartOwner||!s.restart)return {};auto owner=s.restartOwner;auto callback=s.restart;return [owner,callback]{if(owner)callback();};}
const EventMap* activePlaybackPreviewEvents(MasterScore* score){auto& s=session();return s.active&&current(s.score)&&s.score->masterScore()==score?&s.activeEvents:nullptr;}
}

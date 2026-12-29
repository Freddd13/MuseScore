// Copyright (C) 2026 Freddd13 and contributors; GPL version 2.
#include "libmscore/ledgerline.h"
#include "libmscore/accidental.h"
#include "regionalcomparison.h"
#include "libmscore/chord.h"
#include "libmscore/beam.h"
#include "libmscore/measure.h"
#include "libmscore/note.h"
#include "libmscore/regionalvariants.h"
#include "libmscore/system.h"
#include "libmscore/score.h"
#include "libmscore/segment.h"
#include "mscore/musescore.h"
#include "mscore/scoreview.h"
#include "mscore/seq.h"
#include "mscore/plugin/api/score.h"
#include "mscore/plugin/api/scoreobserver.h"
#include "referencefactory.h"
#include "referencebus.h"
#include "playbackpreview.h"
#include <QWidget>
#include <QApplication>
#include <QPointer>
#include <QPainter>
#include <QEvent>
#include "mscore/workflow/documentsettings.h"
#include <QSet>
#include <QMap>
#include <QHash>
namespace Ms {
namespace {
class DrawState final {
      Element* _element;QColor _color;bool _selected;
public:
      DrawState(Element* element,const QColor& color):_element(element),_color(element->color()),_selected(element->selected()) {
            element->Element::setSelected(false);element->Element::setColor(color);
            }
      ~DrawState(){_element->Element::setColor(_color);_element->Element::setSelected(_selected);}
      };
double tickX(Score* score,int tick){
      auto measure=score->tick2measure(Fraction::fromTicks(tick));if(!measure)return 0;
      double x=measure->canvasPos().x(),until=x+measure->width();int left=measure->tick().ticks(),right=measure->endTick().ticks();
      for(auto seg=measure->first(SegmentType::ChordRest);seg;seg=seg->next(SegmentType::ChordRest)){
            const int at=seg->tick().ticks();if(at==tick)return seg->canvasPos().x();if(at>tick){until=seg->canvasPos().x();right=at;break;}x=seg->canvasPos().x();left=at;
            }
      return x+(until-x)*double(tick-left)/qMax(1,right-left);
      }
class DifferenceLayer final:public QWidget {
      ScoreView* _view;QPointer<Score> _source,_other;ScoreContentState _state;
      struct Item{Element* element;int tick,track;};QVector<Item> _items;QVector<QPair<int,int>> _current;QMap<int,QVector<int>> _itemTicks,_currentTicks;
      // Only the AI overlay needs per-note membership. Ordinary A/B drawings
      // keep their original whole-chord treatment.
      QHash<const Note*,QColor> _individual;
      bool _pinned=false;
      void matchPitches(Element* old, Element* proposed) {
            QList<Note*> removed,added;
            if (old && old->isChord()) for (auto n:toChord(old)->notes()) removed.append(n);
            if (proposed && proposed->isChord()) for (auto n:toChord(proposed)->notes()) {
                  auto match=std::find_if(removed.begin(),removed.end(),[n](Note* other){return other->pitch()==n->pitch();});
                  if (match!=removed.end()) removed.erase(match);
                  else added.append(n);
            }
            if (old && proposed && old->isChord() && proposed->isChord() &&
                toChord(old)->actualTicks()!=toChord(proposed)->actualTicks()) {
                  for (auto n:toChord(old)->notes()) _individual.insert(n,QColor("#2871ba"));
                  for (auto n:toChord(proposed)->notes()) _individual.insert(n,QColor("#146bc1"));
            }
            const int changed=qMin(removed.size(),added.size());
            for (int i=0;i<removed.size();++i)
                  _individual.insert(removed[i],i<changed ? QColor("#2871ba") : QColor("#cb4854"));
            for (int i=0;i<added.size();++i)
                  _individual.insert(added[i],i<changed ? QColor("#146bc1") : QColor("#c27a13"));
      }
      QHash<quint64,QPointF> _paintOffsets;QTransform _matrix;
      QPointF shift(int tick,int track){
            const quint64 key=(quint64(quint32(tick))<<32)|quint32(track);const auto known=_paintOffsets.constFind(key);if(known!=_paintOffsets.cend())return known.value();
            auto target=_source->tick2measure(Fraction::fromTicks(tick)),origin=_other->tick2measure(Fraction::fromTicks(tick));
            if(!target||!origin||!target->system()||!origin->system())return {};
            auto segment=_other->tick2segment(Fraction::fromTicks(tick),false,SegmentType::ChordRest);auto e=segment?segment->element(track):nullptr;
            const int visual=e&&e->isChordRest()?toChordRest(e)->vStaffIdx():track/VOICES;
            const double y=target->system()->canvasPos().y()+target->system()->staffYpage(visual)-target->system()->pagePos().y();
            const double oldY=origin->system()->canvasPos().y()+origin->system()->staffYpage(visual)-origin->system()->pagePos().y();
            const QPointF result(tickX(_source,tick)-tickX(_other,tick),y-oldY);_paintOffsets.insert(key,result);return result;
            }
      void drawBeam(QPainter& painter,Beam* beam,int track){
            struct Anchor{double oldX,newX;double dy;};QVector<Anchor> anchors;
            for(auto cr:beam->elements()){auto d=shift(cr->tick().ticks(),track);const double oldX=cr->segment()->canvasPos().x();anchors.append({oldX,oldX+d.x(),d.y()});}
            if(anchors.isEmpty())return;
            // Each span follows the same onset positions as its notes. Reflow and
            // changed rhythmic spacing therefore keep the ghost stems attached.
            auto span=[&](double from,double until,const Anchor& a,const Anchor& b){
                  if(until<=from)return;const double scale=qAbs(b.oldX-a.oldX)<.001?1.:(b.newX-a.newX)/(b.oldX-a.oldX);if(scale<=0)return;
                  painter.save();painter.translate(a.newX,a.dy);painter.scale(scale,1);painter.translate(-a.oldX,0);
                  painter.setClipRect(QRectF(from,-100000,until-from,200000),Qt::IntersectClip);painter.translate(beam->canvasPos());beam->draw(&painter);painter.restore();
                  };
            const auto first=anchors.front(),last=anchors.back();span(first.oldX-10000,first.oldX,first,first);
            for(int i=1;i<anchors.size();++i)span(anchors[i-1].oldX,anchors[i].oldX,anchors[i-1],anchors[i]);
            span(last.oldX,last.oldX+10000,last,last);
            }
      bool eventFilter(QObject* object,QEvent* event)override{if(object==_view&&(event->type()==QEvent::Paint||event->type()==QEvent::Resize)){if(geometry()!=_view->rect())setGeometry(_view->rect());if(_matrix!=_view->matrix()){_matrix=_view->matrix();update();}}return false;}
      void paintEvent(QPaintEvent*)override{
            if(!_source||!_other||_view->score()!=_source||_source->masterScore()->state()!=_state){hide();return;}if(_source->printing()||_view->fotoMode())return;
            QVector<int> items,current;_paintOffsets.clear();const auto visible=_view->toLogical(QRectF(rect()));
            for(auto system:_source->systems()){
                  if(!system->canvasBoundingRect().adjusted(-12*_source->spatium(),-12*_source->spatium(),12*_source->spatium(),12*_source->spatium()).intersects(visible))continue;
                  auto first=system->firstMeasure(),last=system->lastMeasure();if(!first||!last)continue;const int from=first->tick().ticks(),until=last->endTick().ticks();
                  for(auto i=_itemTicks.lowerBound(from);i!=_itemTicks.end()&&i.key()<until;++i)items+=i.value();
                  for(auto i=_currentTicks.lowerBound(from);i!=_currentTicks.end()&&i.key()<until;++i)current+=i.value();
                  }
            QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setWorldTransform(_view->matrix());
            if (_pinned) {
                  for (int index:current) {
                        auto pair=_current[index];
                        auto seg=_source->tick2segment(Fraction::fromTicks(pair.first),false,SegmentType::ChordRest);
                        auto chord=seg ? seg->element(pair.second) : nullptr;
                        if (!chord || !chord->isChord()) continue;
                        for (auto n:toChord(chord)->notes()) {
                              auto color=_individual.value(n);
                              if (!color.isValid()) continue;
                              p.setPen(QPen(color,1.4,Qt::DashLine));
                              p.setBrush(Qt::NoBrush);
                              p.drawEllipse(n->bbox().translated(n->canvasPos()).adjusted(-2,-2,2,2));
                        }
                  }
                  QSet<Chord*> guides;
                  for (int index:items) {
                        const auto& item=_items[index];
                        if (!item.element->isNote()) continue;
                        auto n=toNote(item.element);
                        const auto color=_individual.value(n);
                        if (!color.isValid()) continue;
                        const auto point=n->canvasPos()+shift(item.tick,item.track);
                        // Keep the candidate's spelling and ledger lines with its
                        // head. Omit duplicated stems and beams on unchanged attacks.
                        auto chord=n->chord();
                        auto mark=[&](Element* el) {
                              DrawState appearance(el,color);
                              p.save();
                              p.setPen(color);
                              p.translate(el->canvasPos()+shift(item.tick,item.track));
                              el->draw(&p);
                              p.restore();
                        };
                        if (!guides.contains(chord)) {
                              guides.insert(chord);
                              for (auto line=chord->ledgerLines();line;line=line->next()) mark(line);
                        }
                        if (n->accidental() && n->accidental()->visible()) mark(n->accidental());
                        p.save();p.translate(point);
                        p.setPen(Qt::NoPen);
                        auto background=color;background.setAlpha(42);p.setBrush(background);
                        p.drawEllipse(n->bbox().adjusted(-2.5,-2.5,2.5,2.5));
                        DrawState draw(n,color);p.setPen(color);n->draw(&p,color);p.restore();
                  }
                  return;
            }
            const auto accent=QApplication::palette().color(QPalette::Active,QPalette::Highlight);p.setPen(QPen(accent,0));p.setBrush(Qt::NoBrush);
            for(int index:current){const auto& item=_current[index];auto segment=_source->tick2segment(Fraction::fromTicks(item.first),false,SegmentType::ChordRest);auto e=segment&&segment->tick().ticks()==item.first?segment->element(item.second):nullptr;if(!e)continue;const auto box=e->canvasBoundingRect();if(!_view->matrix().mapRect(box).intersects(rect()))continue;p.drawRoundedRect(box.adjusted(-1,-1,1,1),1,1);}
            p.setOpacity(.4);
            for(int index:items){const auto& item=_items[index];auto e=item.element;DrawState draw(e,accent);if(e->isBeam()){drawBeam(p,toBeam(e),item.track);continue;}const auto point=e->canvasPos()+shift(item.tick,item.track);if(!_view->matrix().mapRect(e->bbox().translated(point)).intersects(rect()))continue;p.save();p.translate(point);if(e->isNote())toNote(e)->draw(&p,accent);else e->draw(&p);p.restore();}
            }
public:
      explicit DifferenceLayer(ScoreView* view):QWidget(view),_view(view){setObjectName("regionalDifferenceLayer");setAttribute(Qt::WA_TransparentForMouseEvents);setAttribute(Qt::WA_NoSystemBackground);view->installEventFilter(this);hide();}
      void display(Score* other,const QVariantList& changes){
            _source=_view->score();_other=other;_items.clear();_current.clear();_itemTicks.clear();_currentTicks.clear();if(!other||!_source){hide();return;}_state=_source->masterScore()->state();QSet<Element*> seen;
            _pinned=property("comparisonOwner")=="pinned";
            _individual.clear();
            for(auto value:changes){const auto row=value.toMap();const int tick=row.value("tick").toInt(),track=row.value("track").toInt();
                  auto target=_source->tick2measure(Fraction::fromTicks(tick));auto origin=other->tick2measure(Fraction::fromTicks(tick));if(!target||!origin||!target->system()||!origin->system())continue;
                  auto a=_source->tick2segment(Fraction::fromTicks(tick),false,SegmentType::ChordRest),b=other->tick2segment(Fraction::fromTicks(tick),false,SegmentType::ChordRest);
                  auto current=a&&a->tick().ticks()==tick?a->element(track):nullptr,alternative=b&&b->tick().ticks()==tick?b->element(track):nullptr;
                  if (_pinned) matchPitches(current,alternative);
                  if(current)_current.append({tick,track});
                  if(!alternative)continue;
                  QList<Element*> elements;alternative->scanElements(&elements,[](void* list,Element* element){static_cast<QList<Element*>*>(list)->append(element);},false);
                  if(alternative->isChord()&&toChord(alternative)->beam())elements.append(toChord(alternative)->beam());
                  for(auto e:elements)if(e->visible()&&!seen.contains(e)){seen.insert(e);_items.append({e,tick,track});}
                  }
            for(int i=0;i<_items.size();++i)_itemTicks[_items[i].tick].append(i);for(int i=0;i<_current.size();++i)_currentTicks[_current[i].first].append(i);
            setGeometry(_view->rect());setProperty("differenceCount",changes.size());show();raise();update();
            }
};
}
void showRegionalDifference(ScoreView *view, Score *other, const QVariantList &changes, const QString &owner)
{
    if (!view) return;
    DifferenceLayer *layer = nullptr;
    for (auto child : view->children())
        if ((layer = dynamic_cast<DifferenceLayer *>(child))) break;
    if (!layer && other) layer = new DifferenceLayer(view);
    if (!layer) return;
    if (other) layer->setProperty("comparisonOwner", owner);
    if (layer->property("comparisonOwner") == owner) layer->display(other, changes);
}
bool regionalAuditionEnabled(){return DocumentSettings().value("regionalVariants/auditionCompare",false).toBool();}
void setRegionalAuditionEnabled(bool value){DocumentSettings().setValue("regionalVariants/auditionCompare",value);}
namespace {
enum class RegionalAction { Writing, Combination, Replay };

QVariantMap changeTake(ScoreView* view, const QString& groupId, RegionalAction action, const QString& choice)
{
      if (!view || !view->score() || !view->score()->isMaster())
            return {{"error", QObject::tr("请回到可编辑的总谱。")}};
      if (mscore->currentScoreView() != view)
            mscore->setCurrentScoreView(view);
      auto score = view->score();
      QVariantMap group;
      for (const auto& entry : RegionalVariants::state(score).value("groups").toList()) {
            if (entry.toMap().value("id").toString() == groupId) {
                  group = entry.toMap();
                  break;
                  }
            }
      if (group.isEmpty() && action != RegionalAction::Combination)
            return {{"error", QObject::tr("请先选中一组写法。")}};
      if (action == RegionalAction::Writing && group.value("active").toString() == choice)
            return {{"ok", true}, {"unchanged", true}};

      auto observer = view->findChild<PluginAPI::ScoreObserver*>("regionalAuditionObserver");
      if (!observer) {
            observer = new PluginAPI::ScoreObserver(view);
            observer->setObjectName("regionalAuditionObserver");
            }
      PluginAPI::Score wrapped(score);
      observer->setScore(&wrapped);
      // Read the sounding position before stopping. Selecting a different
      // writing can replace every chord in this range, including the cue note.
      QVariantMap range;
      if (!group.isEmpty() && (action == RegionalAction::Replay || regionalAuditionEnabled())) {
            const auto position = observer->workflowStatus().value("playback").toMap();
            const int start = group.value("start").toInt(), end = group.value("end").toInt();
            const int tick = position.value("tick", -1).toInt();
            const bool inside = start <= tick && tick < end;
            range = {{"start", start}, {"end", end}, {"firstTrack", group.value("tracks").toList().value(0)},
                     {"occurrence", inside ? position.value("occurrence").toInt() : 1},
                     {"listenTick", inside && action != RegionalAction::Replay ? tick : start}};
            }
      if (observer->stopWorkflowPlayback().contains("error"))
            return {{"error", QObject::tr("声音正在准备，请稍后切换。")}};
      auto media = referenceProject();
      if (media->property("playing").toBool())
            QMetaObject::invokeMethod(media, "stop");
      setReferenceClock({});
      setReferenceEndTick(-1);
      QVariantMap result{{"ok", true}};
      if (action != RegionalAction::Replay) {
            result = action == RegionalAction::Combination
                  ? RegionalVariants::selectCombination(score, choice)
                  : RegionalVariants::select(score, groupId, choice);
            if (result.contains("error"))
                  return result;
            mscore->endCmd();
            view->update();
            }
      if (!range.isEmpty()) {
            const auto play = observer->navigateWorkflow(range, true);
            if (play.contains("error"))
                  result["playbackError"] = play.value("error");
            else
                  result["audition"] = range;
            }
      return result;
}
}

QVariantMap switchRegionalWriting(ScoreView* view, const QString& group, const QString& variant)
{
      return changeTake(view, group, RegionalAction::Writing, variant);
}
QVariantMap switchRegionalCombination(ScoreView* view, const QString& group, const QString& combination)
{
      return changeTake(view, group, RegionalAction::Combination, combination);
}
QVariantMap replayRegionalWriting(ScoreView* view, const QString& group)
{
      return changeTake(view, group, RegionalAction::Replay, {});
}
}

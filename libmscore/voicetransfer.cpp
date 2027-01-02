// SPDX-License-Identifier: GPL-2.0-or-later
#include <algorithm>

#include "voicetransfer.h"
#include "articulation.h"
#include "chord.h"
#include "excerpt.h"
#include "measure.h"
#include "note.h"
#include "pastevelocity.h"
#include "rest.h"
#include "score.h"
#include "segment.h"
#include "select.h"
#include "staff.h"
#include "tie.h"
#include "tremolo.h"
#include "tuplet.h"
#include "undo.h"

namespace Ms {
namespace {

// Plan in exact score time. A newly created tuplet occupies its entire outer
// interval even when the user extracts only one note of an inner tuplet.
struct Slot {
    ChordRest* model = nullptr;
    ChordRest* target = nullptr;
    QVector<Note*> notes;
};
struct Span {
    DurationElement* root = nullptr;
    QMap<Fraction, Slot> cells;
    bool reuseTuplet = false;
};
struct Lane {
    int track = -1;
    Measure* measure = nullptr;
    QMap<Fraction, Span> spans;
    QSet<Rest*> displaced;
};

using Picks = QHash<Chord*, QSet<Note*>>;

int destination(Chord* c, int voice)
{
    return c->staffIdx() * VOICES + voice;
}

QString issue(ChordRest* c, int voice, const QString& reason)
{
    auto m = c->measure();
    const Fraction at = (c->tick() - m->tick()) * c->staff()->timeStretch(c->tick());
    return QObject::tr("第 %1 小节 · 第 %2 拍 · 声部 %3　%4")
        .arg(m->no()+1).arg(1.0 + double(at.numerator()) * m->timesig().denominator()
                                           / at.denominator(), 0, 'g', 4)
        .arg(voice+1).arg(reason);
}

void leaves(DurationElement* de, QVector<ChordRest*>& out)
{
    if (de->isTuplet()) {
        for (auto child : toTuplet(de)->elements())
            leaves(child, out);
    } else if (de->isChordRest())
        out.append(toChordRest(de));
}

bool sameGrid(DurationElement* a, DurationElement* b)
{
    if (!a || !b || a->tick()!=b->tick() || a->ticks()!=b->ticks() || a->isTuplet()!=b->isTuplet())
        return false;
    if (!a->isTuplet())
        return true;
    const auto left = toTuplet(a);
    const auto right = toTuplet(b);
    const auto& x = left->elements();
    const auto& y = right->elements();
    if (left->ratio().numerator()!=right->ratio().numerator()
        || left->ratio().denominator()!=right->ratio().denominator()
        || left->baseLen().fraction()!=right->baseLen().fraction() || x.size()!=y.size())
        return false;
    for (size_t i=0; i<x.size(); ++i)
        if (!sameGrid(x[i],y[i])) return false;
    return true;
}

QString reserve(Lane& lane, Chord* chord, const QSet<Note*>& notes)
{
    DurationElement* root = chord->topTuplet();
    if (!root) root = chord;
    auto it = lane.spans.lowerBound(root->tick());
    if (it == lane.spans.end() || it.key()!=root->tick()) {
        if ((it!=lane.spans.end() && it.key()<root->endTick())
            || (it!=lane.spans.begin() && (it-1)->root->endTick()>root->tick()))
            return QObject::tr("所选声部的节奏互相交叠，请分开移入不同声部。");
        Span span;
        span.root = root;
        QVector<ChordRest*> all;
        leaves(root,all);
        for (auto cr : all) span.cells[cr->tick()].model = cr;
        it = lane.spans.insert(root->tick(),span);
    } else if (it->root!=root && !sameGrid(it->root,root))
        return QObject::tr("所选音的时值或连音组合不同，请分开选择。");
    auto& slot = it->cells[chord->tick()];
    if (!slot.model) return QObject::tr("连音组里缺少对应拍位，请检查这一组。");
    for (auto n : chord->notes()) {
        if (!notes.contains(n)) continue;
        for (auto other : slot.notes)
            if (other->pitch()==n->pitch() && other->chord()!=chord)
                return QObject::tr("多个声部在这里有同音，请只选其中一份。");
        slot.notes.append(n);
    }
    return {};
}

QString inspect(Lane& lane)
{
    auto measure=lane.measure;
    auto segment=measure->first(SegmentType::ChordRest);
    for (auto& span : lane.spans) {
        auto root = span.root;
        auto start = root->tick();
        auto end = root->endTick();
        const int voice = lane.track % VOICES;
        auto conflict = [voice](ChordRest* cr) {
            return issue(cr,voice,QObject::tr("已有音符或连音组占用这段时值。请选择空声部，或先对齐时值。"));
        };
        for (; segment && segment->tick()<end; segment=segment->next(SegmentType::ChordRest)) {
            auto element=segment->element(lane.track);
            if (!element) continue;
            if (!element->isChord() && !element->isRest()) return conflict(span.cells.first().model);
            auto cr=toChordRest(element);
            auto existing=cr->topTuplet();
            if ((existing ? existing->endTick() : cr->endTick())<=start) continue;
            if (existing) {
                if (!span.reuseTuplet && !sameGrid(root,existing)) return conflict(cr);
                span.reuseTuplet=true;
            } else if (cr->isRest()) {
                lane.displaced.insert(toRest(cr));
                // One rest may extend across several consecutive insertions.
                if (cr->endTick()>end) break;
                continue;
            } else if (root->isTuplet() || start!=cr->tick() || end!=cr->endTick())
                return conflict(cr);
            auto slot=span.cells.find(cr->tick());
            if (slot==span.cells.end() || cr->actualTicks()!=slot->model->actualTicks()) return conflict(cr);
            slot->target=cr;
            if (!cr->isChord() || slot->notes.isEmpty()) continue;
            auto target=toChord(cr);
            for (auto n : slot->notes) {
                if (target->findNote(n->pitch()))
                    return issue(cr,voice,QObject::tr("这个音已经在目标和弦里。整次操作未写入。"));
                if (target->staffMove()!=n->chord()->staffMove())
                    return issue(cr,voice,QObject::tr("两组音显示在不同谱表，请另选一个空声部。"));
            }
        }
        if (span.reuseTuplet)
            for (const auto& slot : qAsConst(span.cells))
                if (!slot.target) return conflict(slot.model);
    }
    return {};
}

// Only remove intersecting rests. Rebuild uncovered beats after the new notes
// exist, so setRest can also back-fill the start of a previously unused voice.
bool fillGaps(Score* score, Measure* m, int track)
{
    auto cursor=m->tick();
    QVector<QPair<Fraction,Fraction>> gaps;
    for (auto s=m->first(SegmentType::ChordRest);s;s=s->next(SegmentType::ChordRest)) {
        auto element=s->element(track);
        if (!element) continue;
        if (!element->isChordRest() || s->tick()<cursor) return false;
        if (cursor<s->tick()) gaps.append(qMakePair(cursor,s->tick()));
        cursor=toChordRest(element)->endTick();
    }
    if (m->endTick()<cursor) return false;
    if (cursor<m->endTick()) gaps.append(qMakePair(cursor,m->endTick()));
    auto staff=score->staff(track/VOICES);
    for (const auto& g : gaps) {
        if (g.first==m->tick() && g.second==m->endTick()) {
            score->addRest(g.first,track,TDuration(TDuration::DurationType::V_MEASURE),nullptr);
            continue;
        }
        const Fraction length=(g.second-g.first)*staff->timeStretch(g.first);
        auto added=score->setRests(g.first,track,length,true,nullptr,false);
        if (added.empty() || added.back()->endTick()!=g.second) return false;
    }
    return true;
}

class Writer {
    Score* score;
    const Picks& picks;
    const bool copy;
    QHash<Tuplet*,Tuplet*> groups;
    QHash<Chord*,Chord*> anchors;
    QHash<Note*,Note*> moved;
    QList<Element*> result;

    Tuplet* cloneGroup(Tuplet* source, const Lane& lane)
    {
        if (!source) return nullptr;
        if (groups.contains(source)) return groups.value(source);
        auto group=source->clone();
        group->setParent(lane.measure);
        group->setTrack(lane.track);
        group->setSelected(false);
        group->setTuplet(cloneGroup(source->tuplet(),lane));
        groups.insert(source,group);
        return group;
    }

    void remember(Note* original, Note* target)
    {
        // The Note copy constructor creates a forward tie without an endpoint.
        // Resolve both endpoints together once all destination notes exist.
        delete target->tieFor();
        target->setTieFor(nullptr);
        target->setSelected(false);
        moved.insert(original,target);
        if (picks.value(original->chord()).contains(original))
            result.append(target);
    }

    void mapChord(Chord* original, Chord* target)
    {
        anchors.insert(original,target);
        target->setSelected(false);
        for (size_t i=0; i<original->notes().size(); ++i)
            remember(original->notes()[i],target->notes()[i]);
        for (int i=0; i<original->graceNotes().size(); ++i)
            mapChord(original->graceNotes()[i],target->graceNotes()[i]);
    }

    void copyGraces(Chord* original, Chord* anchor, int track, bool separate=false)
    {
        for (auto g : original->graceNotes()) {
            if (separate && !picks.contains(g)) continue;
            auto grace=g->clone();
            grace->setParent(anchor);
            grace->setTrack(track);
            grace->setGraceIndex(anchor->graceNotes().size());
            if (separate && !complete(g)) {
                for (int i=int(g->notes().size())-1; i>=0; --i) {
                    auto source=g->notes()[i];
                    auto n=grace->notes()[i];
                    if (picks.value(g).contains(source))
                        remember(source,n);
                    else {
                        grace->remove(n);
                        delete n;
                    }
                }
            } else {
                mapChord(g,grace);
            }
            score->undoAddElement(grace);
        }
    }

    void insert(Slot& cell, const Lane& lane, bool reuseTuplet)
    {
        auto cr=cell.model;
        if (cell.notes.isEmpty() && reuseTuplet) return;
        auto tuplet=reuseTuplet ? cell.target->tuplet() : cloneGroup(cr->tuplet(),lane);
        if (cell.target && cell.target->isRest()) score->undoRemoveElement(cell.target);
        if (cell.notes.isEmpty()) {
            auto rest=cr->isRest() ? toRest(cr)->clone() : new Rest(score,cr->actualDurationType());
            rest->setTicks(cr->ticks());
            rest->setTuplet(tuplet);
            rest->setTrack(lane.track);
            rest->setSelected(false);
            score->undoAddCR(rest,lane.measure,cr->tick());
            return;
        }
        Chord* target=cell.target && cell.target->isChord() ? toChord(cell.target) : nullptr;
        auto first=cell.notes.first()->chord();
        const bool create=!target;
        const bool clone=create && complete(first);
        if (clone) {
            target=first->clone();
            target->setTrack(lane.track);
            mapChord(first,target);
        } else if (create) {
            target=new Chord(score);
            target->setTrack(lane.track);
            target->setDurationType(first->actualDurationType());
            target->setTicks(first->ticks());
            target->setSmall(first->isSmall());
            target->setStaffMove(first->staffMove());
        }
        QSet<Chord*> included;
        for (auto n : cell.notes) {
            auto source=n->chord();
            if (clone && source==first) continue;
            auto fresh=n->clone();
            remember(n,fresh);
            fresh->setParent(target);
            fresh->setTrack(lane.track);
            if (create) target->add(fresh);
            else score->undoAddElement(fresh);
            if (included.contains(source)) continue;
            included.insert(source);
            for (auto mark : source->articulations()) {
                if (target->hasArticulation(mark)) continue;
                auto symbol=mark->clone();
                symbol->setSelected(false);
                symbol->setParent(target);
                symbol->setTrack(lane.track);
                if (create) target->add(symbol);
                else score->undoAddElement(symbol);
            }
            if (complete(source)) anchors.insert(source,target);
        }
        if (create) {
            target->setTuplet(tuplet);
            score->undoAddCR(target,lane.measure,cr->tick());
        }
        for (auto source : included)
            if (complete(source)) copyGraces(source,target,lane.track);
    }

    void reconnect()
    {
        QSet<Spanner*> lines;
        const auto policy=copy ? PasteVelocity::policy() : PasteVelocity::KeepOffset;
        for (auto n : moved.keys()) {
            if (copy) PasteVelocity::Value::source(n).apply(moved.value(n),policy);
            if (n->tieFor()) lines.insert(n->tieFor());
            if (n->tieBack()) lines.insert(n->tieBack());
            for (auto s : n->spannerFor()) lines.insert(s);
            for (auto s : n->spannerBack()) lines.insert(s);
        }
        for (auto line : lines) {
            if (!line->startElement() || !line->endElement()
                || !line->startElement()->isNote() || !line->endElement()->isNote()) continue;
            auto start=toNote(line->startElement()), end=toNote(line->endElement());
            if (copy) {
                if (!moved.contains(start) || !moved.contains(end)) continue;
                auto duplicate=toSpanner(line->clone());
                duplicate->setNoteSpan(moved.value(start),moved.value(end));
                score->undoAddElement(duplicate);
            } else {
                score->undoChangeSpannerElements(line,moved.value(start,start),moved.value(end,end));
            }
        }
        if (anchors.isEmpty()) return;
        // A slur belongs to the entire attack. Keep it on the original chord
        // when extracting a single inner voice. Never move pedal or tempo lines.
        QVector<Spanner*> slurs;
        for (const auto& entry : score->spannerMap().map()) {
            auto sp=entry.second;
            if (sp->isSlur() && sp->startElement() && sp->endElement()
                    && sp->startElement()->isChord() && sp->endElement()->isChord())
                slurs.append(sp);
        }
        for (auto line : slurs) {
            auto a=toChord(line->startElement()), b=toChord(line->endElement());
            if (!anchors.contains(a) && !anchors.contains(b)) continue;
            auto start=anchors.value(a,a), end=anchors.value(b,b);
            if (copy) {
                if (a==start || b==end) continue;
                auto duplicate=toSpanner(line->clone());
                duplicate->setTrack(start->track());
                duplicate->setTrack2(end->track());
                duplicate->setStartElement(start);
                duplicate->setEndElement(end);
                score->undoAddElement(duplicate);
            } else {
                score->undoChangeSpannerElements(line,start,end);
                line->undoChangeProperty(Pid::TRACK,start->track());
                line->undoChangeProperty(Pid::SPANNER_TRACK2,end->track());
            }
        }
    }

    bool complete(Chord* c) const
    {
        return picks.contains(c) && picks.value(c).size()==int(c->notes().size());
    }

    bool clearSource()
    {
        QSet<Tuplet*> whole;
        for (auto c : picks.keys()) {
            if (c->isGrace()) continue;
            auto root=c->topTuplet();
            if (!root || whole.contains(root)) continue;
            QVector<ChordRest*> contents;
            leaves(root,contents);
            bool all=true;
            for (auto item : contents)
                if (item->isChord() && !complete(toChord(item))) { all=false; break; }
            if (all) whole.insert(root);
        }
        for (auto c : picks.keys()) {
            if (c->isGrace()) {
                if (complete(c))
                    score->undoRemoveElement(c);
                else
                    for (auto n : picks.value(c)) score->undoRemoveElement(n);
                continue;
            }
            if (whole.contains(c->topTuplet())) continue;
            if (!complete(c)) {
                for (auto n : picks.value(c)) score->undoRemoveElement(n);
                continue;
            }
            auto rest=new Rest(score,c->actualDurationType());
            rest->setTrack(c->track());
            rest->setTicks(c->ticks());
            rest->setTuplet(c->tuplet());
            auto measure=c->measure();
            const auto at=c->tick();
            score->undoRemoveElement(c);
            score->undoAddCR(rest,measure,at);
        }
        for (auto group : whole) {
            auto measure=toMeasure(group->parent());
            const int track=group->track();
            score->cmdDeleteTuplet(group,false);
            if (!fillGaps(score,measure,track)) return false;
        }
        return true;
    }

public:
    Writer(Score* s, const Picks& p, bool duplicating) : score(s), picks(p), copy(duplicating) {}
    bool write(QMap<QPair<int,Fraction>,Lane>& lanes, const QMap<Chord*,Chord*>& separate)
    {
        score->deselectAll();
        for (auto& lane : lanes) {
            for (auto rest : lane.displaced) score->undoRemoveElement(rest);
            for (auto& span : lane.spans)
                for (auto& cell : span.cells)
                    insert(cell,lane,span.reuseTuplet);
            if (!fillGaps(score,lane.measure,lane.track)) return false;
        }
        for (auto source : separate.keys()) {
            auto dest=separate.value(source);
            copyGraces(source,dest,dest->track(),true);
        }
        reconnect();
        if (!copy && !clearSource()) return false;
        score->selection().add(result);
        score->setSelectionChanged(true);
        score->setPlaylistDirty();
        return !result.empty();
    }
};

} // namespace

QString transferVoice(Score* score, int voice, bool copy)
{
    if (!score || voice<0 || voice>=VOICES || score->readOnly() || score->selection().isLocked())
        return QObject::tr("请先回到可编辑的乐谱。");
    Picks picks;
    auto add=[&](Note* n) {
        auto c=n->chord();
        if (c && c->voice()!=voice)
            picks[c].insert(n);
    };
    for (auto n : score->selection().noteList()) add(n);
    if (!score->selection().isRange()) {
        for (auto el : score->selection().elements()) {
            if (el->isText() && el->parent() && el->parent()->isTuplet()) el=el->parent();
            if (!el->isTuplet() && !el->isChord()) continue;
            QVector<ChordRest*> all;
            leaves(el->isTuplet() ? static_cast<DurationElement*>(toTuplet(el)) : toChord(el),all);
            for (auto cr : all)
                if (cr->isChord())
                    for (auto n : toChord(cr)->notes()) add(n);
        }
    }
    if (picks.isEmpty())
        return QObject::tr("请选择其它声部的音符或连音组，再指定目标声部。");

    QMap<QPair<int,Fraction>,Lane> lanes;
    QMap<Chord*,Chord*> separate;
    auto sources=picks.keys();
    std::sort(sources.begin(),sources.end(),[](Chord* a, Chord* b) {
        return a->tick()==b->tick() ? a->track()<b->track() : a->tick()<b->tick();
    });
    for (auto chord : sources) {
        int track=destination(chord,voice);
        if (score->excerpt() && !score->excerpt()->tracks().isEmpty()
                && score->excerpt()->tracks().key(track,-1)<0)
            return QObject::tr("分谱中没有这个声部，请在总谱中操作。");
        if (chord->isGrace()) {
            auto source=toChord(chord->parent());
            if (picks.value(source).size()==int(source->notes().size())) {
                picks.remove(chord); // already included with the principal chord
                continue;
            }
            auto anchor=source->segment()->element(track);
            if (!anchor || !anchor->isChord())
                return issue(source,voice,QObject::tr("这个拍位没有主音。请先添加主音，或连同原主音一起选择。"));
            separate.insert(source,toChord(anchor));
            continue;
        }
        if (chord->tremolo() && chord->tremolo()->twoNotes())
            return issue(chord,voice,QObject::tr("请先解除这对和弦之间的震音，再移入目标声部。"));
        auto m=chord->measure();
        auto& lane=lanes[qMakePair(track,m->tick())];
        lane.track=track;
        lane.measure=m;
        auto problem=reserve(lane,chord,picks.value(chord));
        if (!problem.isEmpty()) return issue(chord,voice,problem);
    }
    for (auto& lane : lanes) {
        auto problem=inspect(lane);
        if (!problem.isEmpty()) return problem;
    }
    if (score->undoStack()->active())
        return QObject::tr("请先结束当前编辑，再切换声部。");
    score->startCmd();
    Writer writer(score,picks,copy);
    const bool ok=writer.write(lanes,separate);
    score->endCmd(!ok);
    return ok ? QString() : QObject::tr("这里无法按原拍位补齐休止符，已取消整次操作。");
}

} // namespace Ms

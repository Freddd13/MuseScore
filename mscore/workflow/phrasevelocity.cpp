// SPDX-License-Identifier: GPL-2.0-or-later
#include "mscore/musescore.h"
#include <QtMath>
#include "phrasevelocity.h"
#include "arrangement.h"
#include "libmscore/score.h"
#include "libmscore/measure.h"
#include "libmscore/select.h"
#include "libmscore/segment.h"
#include "libmscore/notevelocity.h"
#include "libmscore/chord.h"
#include "libmscore/velocitybackup.h"
#include "libmscore/pitchspelling.h"
#include "libmscore/undo.h"
#include <QUuid>
#include <QJsonDocument>
#include <cmath>
namespace Ms { namespace Phrase {
namespace {
constexpr auto metadata="kumo.phraseVelocity.v1";
QVariantMap saved(Score* s) {
    return QJsonDocument::fromJson(s->masterScore()->metaTag(metadata).toUtf8()).toVariant().toMap();
}
// Each potential melody attack competes with nearby predecessors. A held
// line may skip quick ornamental groups and can cross staves at any onset.
void infer(QVector<Tone>& notes,int start,int end) {
    QVector<double> score(notes.size());
    QVector<int> prev(notes.size(),-1);
    int best=0;
    for(int i=0;i<notes.size();++i) {
        auto& a=notes[i];
        int below=0,above=0,fast=0;
        for(int j=i;j>=0&&notes[j].tick==a.tick;--j)
            below+=notes[j].pitch<a.pitch;
        for(int j=i+1;j<notes.size()&&notes[j].tick==a.tick;++j)
            above+=notes[j].pitch>a.pitch;
        for(int j=i-1;j>=0 && notes[j].tick>=a.tick-DIVISION && i-j<48;--j)
            fast+=notes[j].track==a.track && notes[j].tick!=a.tick;
        const bool bass=below==0 && (a.pitch<49 || (a.pitch<58 && above));
        a.role=bass ? Bass : (a.grace || fast>=2 || a.duration<=DIVISION/2 ? Background : Inner);
        const double length=qBound(.1,a.duration/double(DIVISION),2.);
        double weight=.18+1.8*length + .12*qMin(below,2) - .20*qMin(above,2)
            + qBound(-.6,(a.current-70)*.014,.55) - (bass?1.1:0) - (a.grace?5:0)
            - (fast>=2 && length<=.5 ? .96:0);
        double top=0;
        for(int j=i-1;j>=0 && i-j<=128;--j) {
            const auto& b=notes[j];
            int gap=a.tick-b.tick;
            if(!gap) continue;
            if(gap>DIVISION*6 && gap>b.duration+DIVISION) break;
            const int jump=qAbs(a.pitch-b.pitch);
            const double cost=.085*jump+.15*qMax(0,jump-5)
                +qMin(3.,1.65*qMax(0,b.duration-gap)/double(DIVISION))
                +qMin(1.4,.25*qMax(0,gap-b.duration)/double(DIVISION))
                +(b.track==a.track?0.:.16);
            const double value=score[j]+.32-cost;
            if(value>top) {top=value;prev[i]=j;}
        }
        score[i]=top+weight;
        if(score[i]>score[best]) best=i;
    }
    if(score[best]>0)
        for(int i=best;i>=0;i=prev[i]) notes[i].role=Melody;
    for(auto& tone:notes) {
        const double pos=double(tone.tick-start)/qMax(1,end-start);
        // Round off a phrase at its end, with a little more room after the peak.
        tone.shape=qSin(M_PI*qPow(pos,1.25))-.46;
    }
}
}
bool Plan::collect(Score* s,const QVariantMap& scope,const QVariantMap& marked) {
    QVector<Tone> result;
    const auto& sel=s->selection();
    const bool pin=!scope.isEmpty();
    const bool range=pin||sel.isRange();
    int from=pin?scope["start"].toInt():range?sel.tickStart().ticks():INT_MAX;
    int to=pin?scope["end"].toInt():range?sel.tickEnd().ticks():0;
    int first=pin?scope.value("firstTrack",0).toInt():range?sel.staffStart()*4:0;
    int last=pin?scope.value("endTrack",s->ntracks()).toInt():range?sel.staffEnd()*4:s->ntracks();
    auto take=[&](Note* n) {
        if (!n || n->tieBack() || !n->play()) return;
        auto chord=n->chord();
        auto main=chord->isGrace()?toChord(chord->parent()):chord;
        Tone a;
        a.tick=main->tick().ticks();a.duration=qMax(1,main->actualTicks().ticks());
        a.bar=main->measure()->no()+1;a.track=n->track();a.pitch=n->pitch();
        a.source=n;a.grace=chord->isGrace();
        a.id=arrangementNoteIdentity(n)+":"+QString::number(a.pitch);
        a.name=tpc2name(n->tpc1(),NoteSpellingType::STANDARD,NoteCaseType::AUTO,false)
            +QString::number((a.pitch-int(tpc2alter(n->tpc1())))/12-1);
        a.base=NoteVelocity::referenceBase(n);
        a.current=a.proposed=NoteVelocity::effective(a.base,n->veloType(),n->veloOffset());
        result.push_back(a);
        if(!range){from=qMin(from,a.tick);to=qMax(to,a.tick+a.duration);}
    };
    if(range) {
        auto m=s->tick2measure(Fraction::fromTicks(from));
        if(!m || from>=to) return false;
        for(auto seg=m->first(SegmentType::ChordRest);seg && seg->tick().ticks()<to;seg=seg->next1(SegmentType::ChordRest)) {
            if(seg->tick().ticks()<from) continue;
            for(int k=qMax(0,first);k<qMin(s->ntracks(),last);++k) {
                auto e=seg->element(k);
                if(!e||!e->isChord()||(!pin&&!s->selectionFilter().canSelectVoice(k))) continue;
                auto chord=toChord(e);
                for(auto grace:chord->graceNotes()) for(auto n:grace->notes()) take(n);
                for(auto n:chord->notes()) take(n);
            }
        }
    } else for(auto n:sel.noteList()) take(n);
    if(result.isEmpty()) return false;
    std::stable_sort(result.begin(),result.end(),[](const Tone& x,const Tone& y){
        return x.tick==y.tick ? x.pitch<y.pitch : x.tick<y.tick;
    });
    infer(result,from,to);
    const auto remembered=saved(s);
    const auto roles=marked.value("roles").toMap();
    const auto locked=marked.value("locked").toStringList();
    const QStringList keys={"melody","inner","background","bass"};
    for(auto& a:result) {
        auto keep=remembered.value(a.id).toMap();
        if(!keep.isEmpty()) {
            if(keep["manual"].toBool())a.role=Role(qBound(0,keep["role"].toInt(),3));
            a.fixed=keep["lock"].toBool();a.manual=keep["manual"].toBool();
        }
        const auto key=arrangementNoteIdentity(a.source);
        const int index=keys.indexOf(roles.value(key).toString());
        if(index>=0) {a.role=Role(index);a.manual=true;}
        a.fixed|=locked.contains(key);
    }
    start=from;end=to;notes=std::move(result);
    id="phrase-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
    return true;
}
void Plan::adjust(const std::array<int,6>& controls) {
    for(auto& a:notes) {
        if(a.fixed||a.committed) continue;
        double contour=controls[4]*a.shape*(a.role==Melody?1.:a.role==Background?.45:.65);
        const int change=qRound((controls[int(a.role)]+contour)*controls[5]/100.);
        a.proposed=qBound(1,a.current+change,127);
    }
}
QHash<const Note*,int> Plan::deltas() const {
    QHash<const Note*,int> result;
    for(const auto& a:notes) if(a.proposed!=a.current) result.insert(a.source,a.proposed-a.current);
    return result;
}
int Plan::write(Score* score,bool selection,bool restore) {
    int count=0;
    auto old=saved(score),marks=old;
    score->startCmd();
    for(auto& a:notes) {
        if(selection&&!a.picked) continue;
        auto n=a.source;
        auto type=n->veloType();
        int raw=n->veloOffset();
        if(restore) {
            const auto original=VelocityBackup::original(n);
            marks.remove(a.id);
            if(original.first<0) continue;
            type=Note::ValueType(original.first);raw=original.second;
        } else {
            marks[a.id]=QVariantMap{{"role",int(a.role)},{"lock",a.fixed},{"manual",a.manual}};
            if(a.proposed==a.current) continue;
            VelocityBackup::remember(score,n);
            raw=type==Note::ValueType::USER_VAL ? a.proposed : NoteVelocity::offsetFor(a.base,a.proposed);
            if(NoteVelocity::effective(a.base,type,raw)!=a.proposed) {
                type=Note::ValueType::USER_VAL;raw=a.proposed;
            }
        }
        if(type!=n->veloType()||raw!=n->veloOffset()) {
            n->undoChangeProperty(Pid::VELO_TYPE,int(type));
            n->undoChangeProperty(Pid::VELO_OFFSET,raw);
            ++count;
        }
        a.current=a.proposed=NoteVelocity::effective(a.base,type,raw);
        a.edited=false;a.committed=!restore;
        if(restore) a.fixed=false;
    }
    if(old!=marks) score->undo(new ChangeMetaText(score->masterScore(),metadata,
        QString::fromUtf8(QJsonDocument::fromVariant(marks).toJson(QJsonDocument::Compact))));
    score->endCmd();
    mscore->endCmd();
    id="phrase-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
    return count;
}
}}

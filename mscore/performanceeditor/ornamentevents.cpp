// Copyright (C) 2027 Freddd13 and contributors; GPL-2.0-or-later.
#include "libmscore/notevelocity.h"
#include "timingeditor.h"
#include "performanceeditor.h"
#include "libmscore/chord.h"
#include "libmscore/note.h"
#include "libmscore/performancetiming.h"
#include "mscore/seq.h"
#include <QComboBox>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QToolTip>
#include <algorithm>

namespace Ms {
bool TimingEditor::velocityMode() const
{
    return _editor->_parameter->currentIndex() == 0
        && !_editor->comparisonActive() && _score->QObject::property("kumoVelocitySuggestion").toMap().isEmpty();
}

bool TimingEditor::expanded(int index, bool velocity) const
{
    return (!_write || !_write->isChecked()) && _expandedNotes.contains(index) && available()
        && (!velocity || velocityMode());
}

bool TimingEditor::selected(int i) const
{
    const auto& row = _rows[i];
    if (!_editor->_notes[row.noteIndex].selected) return false;
    if (_chosen.isEmpty() || _chosen.contains(row.key()) || !expanded(row.noteIndex)) return true;
    // A selection of sub-events can only narrow its own written note.
    // It must never hide a different grace, principal or chord tone.
    auto siblings = _byNote.equal_range(row.noteIndex);
    for (auto it=siblings.first; it!=siblings.second; ++it)
        if (_chosen.contains(_rows[it.value()].key())) return false;
    return true;
}

bool TimingEditor::highlighted(int i) const
{
    return selected(i) || _editor->_notes[_rows[i].noteIndex].inspected;
}

QSet<TimingEditor::Key> TimingEditor::selectedEvents() const
{
    QSet<Key> keys;
    if (!available()) return keys;
    for (int n : _editor->_selectedIndices) {
        if (!expanded(n)) continue;
        for (int i : _byNote.values(n))
            if (selected(i)) keys.insert(_rows[i].key());
    }
    return keys;
}

int TimingEditor::eventValue(int i) const
{
    return _edited.value(i, _rows[i].velocity);
}

QString TimingEditor::pitchName(int i) const
{
    const auto& r = _rows[i];
    static const char* keys[] = {"C","C♯","D","E♭","E","F","F♯","G","A♭","A","B♭","B"};
    return QString::fromUtf8(keys[r.pitch%12]) + QString::number(r.pitch/12-1);
}

// Only explicit navigation uses this span. Selecting or inspecting a mark
// must never pan or rescale a timeline the user is working on.
bool TimingEditor::selectedSpan(int& from, int& until) const
{
    if (!available() || _expandedNotes.isEmpty() || (_write && _write->isChecked()))
        return false;
    bool found = false;
    for (int index : _expandedNotes) {
        const auto& note = _editor->_notes[index];
        if (!note.enabled || !note.highlighted()) continue;
        const auto range = _byNote.equal_range(index);
        for (auto it=range.first; it!=range.second; ++it) {
            if (!highlighted(it.value())) continue;
            const auto& row = _rows[it.value()];
            from = found ? qMin(from, row.on) : row.on;
            until = found ? qMax(until, row.end+1) : row.end+1;
            found = true;
        }
    }
    return found;
}

QString TimingEditor::selectedOrnament() const
{
    if (available() && _chosen.isEmpty() && _editor->_selectedIndices.isEmpty()
        && _score->selection().element() && velocityMode()) {
        int count = 0;
        QString name;
        for (int n : _expandedNotes) {
            const auto& note = _editor->_notes[n];
            if (!note.inspected || !note.enabled || !expanded(n)) continue;
            const auto hits = _byNote.equal_range(n);
            for (auto it = hits.first; it != hits.second; ++it) {
                if (count++ == 0) name = _rows[it.value()].ornament;
            }
        }
        if (count) return tr("%1 · %2 次发声 · 点柱顶选一次，右键拖动框选").arg(name).arg(count);
    }
    if (_chosen.size() != 1 || !available() || _editor->_selectedIndices.size() != 1)
        return {};
    for (int i : _byNote.values(*_editor->_selectedIndices.constBegin())) {
        if (_chosen.contains(_rows[i].key()) && expanded(_rows[i].noteIndex))
            return label(i);
    }
    return {};
}

QString TimingEditor::label(int i) const
{
    const auto& r = _rows[i];
    const auto pitch = pitchName(i);
    if (r.ornament==tr("主音")) return tr("倚音组主音 · %1 · 力度 %2").arg(pitch).arg(eventValue(i));
    return tr("%1展开 · 第 %2 音 %3 · 力度 %4").arg(r.ornament).arg(r.ordinal).arg(pitch).arg(eventValue(i));
}

int TimingEditor::displayVelocity(int i, int velocity) const
{
    if (!_editor->rangeKind()) return velocity;
    const int base = _editor->_notes[_rows[i].noteIndex].base;
    return NoteVelocity::offsetFor(base, velocity);
}

int TimingEditor::velocityFromDisplay(int i, int value) const
{
    if (!_editor->rangeKind()) return qBound(1, value, 127);
    const int base = _editor->_notes[_rows[i].noteIndex].base;
    return NoteVelocity::effective(qMax(1, base), Note::ValueType::OFFSET_VAL, value);
}

QPointF TimingEditor::velocityPoint(int i) const
{
    const auto& row = _rows[i];
    const auto lane = _editor->velocityLane(row.noteIndex, _editor->laneRect(), false);
    if (lane.isEmpty()) return {-1000,-1000};
    return {_editor->xForTick(row.on,false), _editor->yForValue(displayVelocity(i,eventValue(i)),lane)};
}

void TimingEditor::paintOrnamentVelocity(QPainter& paint, const QRectF& bounds)
{
    if (!available() || _expandedNotes.isEmpty() || (_write && _write->isChecked()) || !velocityMode()) return;
    paint.save();
    paint.setRenderHint(QPainter::Antialiasing);
    const auto clip = paint.clipBoundingRect().intersected(bounds).adjusted(-6,-6,6,6);
    auto rows = visibleRows(true);
    std::stable_partition(rows.begin(),rows.end(),[this](int i){ return !highlighted(i); });
    for (int i : rows) {
        const auto& row = _rows[i];
        const auto& n = _editor->_notes[row.noteIndex];
        if (row.ornament.isEmpty() || !n.inScope || (!n.enabled && !_editor->_ghostVoices)) continue;
        const auto p = velocityPoint(i);
        if (p.x() < clip.left() || p.x() > clip.right()) continue;
        const auto lane = _editor->velocityLane(row.noteIndex,bounds,false);
        if (lane.isEmpty()) continue;
        const double bottom = qBound(lane.top(),_editor->yForValue(_editor->rangeKind() ? 0 : 1,lane),lane.bottom());
        const bool accent = highlighted(i);
        QColor ink = _editor->_appearance.noteColor(eventValue(i),n.track);
        const bool roundHead = row.ornament==tr("琶音") || row.ornament==tr("主音");
        if (!roundHead) ink.setBlue(qMax(130,ink.blue()));
        if (!n.enabled) ink.setAlpha(50);
        const int width = qMax(1,_editor->_appearance.velocityWidth - (roundHead ? 0 : 1));
        paint.save();
        paint.setClipRect(lane.adjusted(-2,-4,2,2),Qt::IntersectClip);
        if (accent) {
            paint.setPen(QPen(Qt::white,width+2));
            paint.drawLine(p,QPointF(p.x(),bottom));
        }
        paint.setPen(QPen(ink,width));
        paint.drawLine(p,QPointF(p.x(),bottom));
        paint.setBrush(ink);
        paint.setPen(QPen(accent ? QColor(Qt::white) : ink.darker(120),accent ? 1.6 : .7));
        if (accent) {
            paint.setPen(Qt::NoPen);
            paint.drawEllipse(p,2.5,2.5);
            paint.setBrush(Qt::NoBrush);
            paint.setPen(QPen(Qt::white,1.7));
            paint.drawEllipse(p,5.,5.);
        } else if (roundHead) paint.drawEllipse(p,3.5,3.5);
        else {
            QPolygonF diamond;
            diamond << p+QPointF(-3,0) << p+QPointF(0,-3) << p+QPointF(3,0) << p+QPointF(0,3);
            paint.drawPolygon(diamond);
        }
        paint.restore();
    }
    paint.restore();
}

int TimingEditor::hitExpanded(QPointF point, bool parameter) const
{
    if (!available() || point.x()<PerformanceViewport::gutter || (parameter && !velocityMode())) return -1;
    int result = -1;
    double best = 1e9;
    for (int i : visibleRows(parameter)) {
        const auto& r = _rows[i];
        if (r.ornament.isEmpty() || !_editor->_notes[r.noteIndex].enabled) continue;
        double distance = 0;
        if (parameter) {
            const auto head = velocityPoint(i);
            const auto lane = _editor->velocityLane(r.noteIndex,_editor->laneRect(),false);
            if (lane.isEmpty() || qAbs(point.x()-head.x())>5) continue;
            const auto base = _editor->yForValue(_editor->rangeKind() ? 0 : 1, lane);
            if (point.y()<qMin(head.y(),base)-6 || point.y()>qMax(head.y(),base)+6
                || point.y()<lane.top()-4 || point.y()>lane.bottom()+3) continue;
            distance = qAbs(point.x()-head.x()) + qMin(9.,qAbs(point.y()-head.y())*.3);
        } else {
            auto rect = rectangle(r);
            if (!rect.adjusted(-1,-1,1,1).contains(point)) continue;
            distance = QLineF(point,rect.center()).length();
        }
        if (best>distance || (best==distance && selected(i))) { best=distance; result=i; }
    }
    return result;
}

void TimingEditor::choose(int i, Qt::KeyboardModifiers mods, bool preserve)
{
    const auto& row = _rows[i];
    if (preserve && selected(i) && _chosen.contains(row.key()) && _chosen.size()==1
            && _editor->_selectedIndices.size()==1) return;
    _chosen = (mods & (Qt::ShiftModifier|Qt::ControlModifier)) ? selectedEvents() : QSet<Key>();
    if ((mods & Qt::ControlModifier) && _chosen.contains(row.key())) _chosen.remove(row.key());
    else _chosen.insert(row.key());
    QVector<int> notes;
    if (mods & (Qt::ShiftModifier|Qt::ControlModifier))
        for (int n : _editor->_selectedIndices) if (!_expandedNotes.contains(n)) notes.append(n);
    for (int k = 0; k < _rows.size(); ++k)
        if (_chosen.contains(_rows[k].key()) && !notes.contains(_rows[k].noteIndex))
            notes.append(_rows[k].noteIndex);
    _editor->selectIndices(notes, Qt::NoModifier);
    _editor->status(label(i));
    _editor->_canvas->update();
    _editor->_noteCanvas->update();
}

void TimingEditor::addBoxHits(QVector<int>& indices, const QRectF& box, bool parameter)
{
    if (!available() || _expandedNotes.isEmpty() || (_write && _write->isChecked()) || (parameter && !velocityMode())) return;
    indices.erase(std::remove_if(indices.begin(),indices.end(),[this](int n){return _expandedNotes.contains(n);}),indices.end());
    _chosen = (_editor->_selectionModifiers & (Qt::ShiftModifier|Qt::ControlModifier)) ? _beforeBox : QSet<Key>();
    for (int i : visibleRows(parameter)) {
        const auto& row = _rows[i];
        if (row.ornament.isEmpty() || !_editor->_notes[row.noteIndex].enabled) continue;
        auto geometry = rectangle(row);
        if (parameter) {
            const auto pt = velocityPoint(i);
            const auto lane = _editor->velocityLane(row.noteIndex,_editor->laneRect(),false);
            if (lane.isEmpty()) continue;
            const auto base = qBound(lane.top(), _editor->yForValue(_editor->rangeKind() ? 0 : 1, lane), lane.bottom());
            geometry = QRectF(pt,QPointF(pt.x(),base)).normalized().adjusted(-3,-3,3,3);
        }
        if (!geometry.intersects(box)) continue;
        _chosen.insert(row.key());
        if (!indices.contains(row.noteIndex)) indices.append(row.noteIndex);
    }
}

void TimingEditor::drawTo(QPointF point)
{
    if (_pressed < 0 || !available()) return;
    if (!_velocityDrag && QLineF(_velocityOrigin,point).length()<3 && !_pencil) return;
    _velocityDrag=true;
    const int anchor=_rows[_pressed].noteIndex;
    const auto lane = _editor->velocityLane(anchor,_editor->laneRect(),false);
    if (_pencil) {
        const bool line = _editor->_tool->currentIndex()==2;
        if (line) _edited.clear();
        const double dx = point.x()-_velocityOrigin.x();
        for (int j : visibleRows(true)) {
            const auto& row = _rows[j];
            if (row.ornament.isEmpty() || !_editor->_notes[row.noteIndex].enabled) continue;
            const auto strip = _editor->velocityLane(row.noteIndex,_editor->laneRect(),false);
            if (strip!=lane) continue;
            const double x = _editor->xForTick(row.on,false);
            if (x < qMin(_velocityOrigin.x(),point.x())-2 || x > qMax(_velocityOrigin.x(),point.x())+2) continue;
            const double t = qAbs(dx)<1 ? 1 : qBound(0.,(x-_velocityOrigin.x())/dx,1.);
            const double y = _velocityOrigin.y() + (point.y()-_velocityOrigin.y())*t;
            _edited[j] = velocityFromDisplay(j, qRound(_editor->valueForY(y,strip)));
        }
        if (!line) _velocityOrigin=point;
    } else {
        const int delta = qRound(_editor->valueForY(point.y(),lane)-_editor->valueForY(_velocityOrigin.y(),lane));
        for (int i = 0; i < _rows.size(); ++i)
            if (i==_pressed || (!_rows[i].ornament.isEmpty() && selected(i) && _editor->_notes[_rows[i].noteIndex].enabled))
                _edited[i] = velocityFromDisplay(i, displayVelocity(i, _rows[i].velocity) + delta);
    }
    _editor->status(label(_pressed));
    _editor->_canvas->update();
    _editor->_noteCanvas->update();
}

void TimingEditor::applyHits(bool commit)
{
    _velocityStop.stop();
    _velocityDrag=false;
    _pencil=false;
    _pressed=_wheelRow=-1;
    _partialStep=0;
    if (_edited.isEmpty()) return;
    const auto pending = _edited;
    _edited.clear();
    if (!commit || !available() || _score->readOnly()) {
        _editor->_canvas->update();
        _editor->_noteCanvas->update();
        return;
    }
    QMap<Note*,PerformanceTiming::Adjustments> edits;
    for (auto it=pending.cbegin();it!=pending.cend();++it) {
        const auto& row = _rows[it.key()];
        if (row.velocity == it.value()) continue;
        if (!edits.contains(row.owner)) edits.insert(row.owner, PerformanceTiming::values(row.owner));
        auto& values=edits[row.owner];
        auto a = PerformanceTiming::value(row.owner,row.index);
        a.velocity=it.value();
        auto prev = std::find_if(values.begin(),values.end(),[&](const PerformanceTiming::Adjustment& v){return v.index==a.index;});
        if (prev==values.end()) values.append(a); else *prev=a;
    }
    if (edits.isEmpty()) return;
    _score->startCmd();
    for (auto i=edits.cbegin();i!=edits.cend();++i) PerformanceTiming::change(_score,i.key(),i.value());
    _score->endCmd();
    _editor->_dirty=true;
    _editor->scheduleRefresh();
}

void TimingEditor::resetEvents()
{
    applyHits(false);
    if (!available() || _score->readOnly()) return;
    QMap<Note*,QSet<int>> targets;
    for (int i=0;i<_rows.size();++i) {
        const auto& row=_rows[i];
        if (!row.ornament.isEmpty() && selected(i)) targets[row.owner].insert(row.index);
    }
    if (targets.isEmpty()) { _editor->status(tr("先选中要还原的展开音")); return; }
    _score->startCmd();
    for (auto it=targets.cbegin();it!=targets.cend();++it) {
        auto values=PerformanceTiming::values(it.key());
        values.erase(std::remove_if(values.begin(),values.end(),
             [&](const PerformanceTiming::Adjustment& v){return it.value().contains(v.index);}),values.end());
        PerformanceTiming::change(_score,it.key(),values);
    }
    _score->endCmd();
    _editor->_dirty=true;
    _editor->scheduleRefresh();
}

bool TimingEditor::ornamentInput(QObject* object,QEvent* event,bool parameter)
{
    if (_expandedNotes.isEmpty() || (_write && _write->isChecked())) return false;
    const auto type=event->type();
    if (type==QEvent::ShortcutOverride && _wheelRow>=0) {
        const auto key = static_cast<QKeyEvent*>(event);
        if (key->matches(QKeySequence::Save) || key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo))
            applyHits(true);
    }
    if (type==QEvent::Hide || type==QEvent::WindowDeactivate || type==QEvent::UngrabMouse) {
        if (_pressed>=0 || _wheelRow>=0) applyHits(true);
        return false;
    }
    if ((type==QEvent::ShortcutOverride || type==QEvent::KeyPress)
         && static_cast<QKeyEvent*>(event)->key()==Qt::Key_Escape && (_pressed>=0 || _wheelRow>=0)) {
        event->accept();
        if (type==QEvent::KeyPress) applyHits(false);
        return true;
    }
    if (!available() || (parameter && !velocityMode())) return false;
    if (type==QEvent::ToolTip) {
        auto help=static_cast<QHelpEvent*>(event);
        const int i=hitExpanded(help->pos(),parameter);
        if(i<0) return false;
        QToolTip::showText(help->globalPos(),label(i),static_cast<QWidget*>(object));
        return true;
    }
    if (type==QEvent::Wheel && !_score->readOnly()) {
        auto wheel=static_cast<QWheelEvent*>(event);
        const auto mods=wheel->modifiers();
        if ((mods&Qt::ControlModifier) || (!_editor->_wheelButton->isChecked() && !(mods&Qt::AltModifier))) return false;
        int i=hitExpanded(wheel->position(),parameter);
        if (_wheelRow>=0 && QLineF(wheel->position(),_velocityOrigin).length()<5) i=_wheelRow;
        if (i<0) return false;
        if (_wheelRow>=0 && i!=_wheelRow) {
            applyHits(true);
            if (!available()) return true;
        }
        _wheelRow=i;
        _velocityOrigin=wheel->position();
        _partialStep+=wheel->angleDelta().y()?wheel->angleDelta().y()/120.:wheel->pixelDelta().y()/15.;
        const int steps=int(_partialStep);
        _partialStep-=steps;
        if (steps) {
            const int delta=steps*((mods&Qt::ShiftModifier)?8:1);
            auto adjust = [&](int j) { _edited[j]=qBound(1,eventValue(j)+delta,127); };
            if (selected(i)) {
                for (int n : _editor->_selectedIndices)
                    for (int j : _byNote.values(n))
                        if (!_rows[j].ornament.isEmpty() && selected(j)) adjust(j);
            } else adjust(i);
        }
        _velocityStop.start(260);
        _editor->status(label(i));
        _editor->_canvas->update();
        _editor->_noteCanvas->update();
        wheel->accept();
        return true;
    }
    if (type==QEvent::MouseButtonPress) {
        auto m=static_cast<QMouseEvent*>(event);
        if (m->button()!=Qt::LeftButton) return false;
        const int i=hitExpanded(m->pos(),parameter);
        if (i<0) {
            if (!(m->modifiers() & (Qt::ControlModifier|Qt::ShiftModifier))) _chosen.clear();
            return false;
        }
        if (_wheelRow>=0) { applyHits(true); if (!available()) return false; }
        static_cast<QWidget*>(object)->setFocus(Qt::MouseFocusReason);
        if (parameter && selected(i) && m->modifiers()==Qt::NoModifier)
            _chosen = selectedEvents();
        const bool group=selected(i) && _chosen.contains(_rows[i].key()) && _chosen.size()>1 &&
                         !(m->modifiers() & (Qt::ControlModifier|Qt::ShiftModifier));
        if (!group || (!parameter && !active()))
            choose(i,m->modifiers(),!(m->modifiers()&Qt::ControlModifier));
        if (!parameter && active()) return false;
        if (!parameter) _editor->auditionPitch(_rows[i].pitch,eventValue(i));
        else if (!_score->readOnly() && !(m->modifiers()&Qt::ControlModifier)) {
            _pressed=i;
            _pencil=_editor->_tool->currentIndex()>0;
            _velocityOrigin=m->pos();
            if (_pencil) drawTo(m->pos());
        }
        return true;
    }
    if (_pressed>=0 && parameter) {
        if (type==QEvent::MouseMove) {
            auto m=static_cast<QMouseEvent*>(event);
            if (m->buttons()&Qt::LeftButton) drawTo(m->pos());
            else applyHits(true);
            return true;
        }
        if (type==QEvent::MouseButtonRelease && static_cast<QMouseEvent*>(event)->button()==Qt::LeftButton) {
            drawTo(static_cast<QMouseEvent*>(event)->pos());
            if (!_velocityDrag && _chosen.size()>1 && static_cast<QMouseEvent*>(event)->modifiers()==Qt::NoModifier)
                choose(_pressed,Qt::NoModifier,false);
            applyHits(true);
            return true;
        }
    }
    return false;
}
} // namespace Ms

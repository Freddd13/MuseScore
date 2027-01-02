// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include "libmscore/playbackenvelope.h"
#include "libmscore/playbacktiming.h"
#include "libmscore/trill.h"
#include "libmscore/spannermap.h"
#include <QSettings>
#include "timingeditor.h"
#include "../workflow/pointergesture.h"
#include "performanceeditor.h"
#include "miditrackpane.h"
#include "mscore/musescore.h"
#include "mscore/scoreview.h"
#include "mscore/seq.h"
#include "mscore/shortcut.h"
#include "mscore/workflow/toolicons.h"
#include "libmscore/chord.h"
#include "libmscore/measure.h"
#include "libmscore/note.h"
#include "libmscore/performancetiming.h"
#include "libmscore/rendermidi.h"
#include "libmscore/select.h"
#include "audio/midi/event.h"
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QToolButton>
#include <QToolTip>
#include <algorithm>

namespace Ms
{
TimingEditor::TimingEditor(PerformanceEditor* editor, QWidget* parent)
    : QWidget(parent), _editor(editor)
{
    setObjectName("performanceTimingEditor");
    auto layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    _toggle = new QToolButton(this);
    _toggle->setObjectName("performanceTimingToggle");
    _toggle->setText(tr("调起止"));
    _toggle->setCheckable(true);
    _toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setComponentToolIcon(_toggle, "range");
    _toggle->setToolTip(tr(
        "拖音符移动实际起音，拖两端调整按键时间；细轮廓保留谱面时值。Alt自由调整，Ctrl+Z撤销。"));
    layout->addWidget(_toggle);
    _write = editor->findChild<QToolButton*>("rollWriteToggle");
    _expand = new QToolButton(this);
    _expand->setObjectName("expandOrnaments");
    _expand->setCheckable(true);
    _expand->setChecked(QSettings().value("performance/expandOrnaments",true).toBool());
    _expand->setText(tr("展开装饰音"));
    _expand->setToolTip(tr("展开颤音、震音等逐次发声。收起后倚音和主音仍可分别选中。拖柱顶调力度，右侧菜单可还原。"));
    _expand->setPopupMode(QToolButton::MenuButtonPopup);
    auto more = new QMenu(_expand);
    auto restoreHits = more->addAction(tr("恢复默认展开 · 所选音"));
    restoreHits->setObjectName("restoreOrnamentEvents");
    connect(restoreHits,&QAction::triggered,this,&TimingEditor::resetEvents);
    _expand->setMenu(more);
    _expand->setStyleSheet("QToolButton#expandOrnaments { padding-right: 17px; }"
                           "QToolButton#expandOrnaments::menu-button { width: 16px; }");
    layout->addWidget(_expand);
    _velocityStop.setSingleShot(true);
    connect(&_velocityStop,&QTimer::timeout,this,[this]{applyHits(true);});
    connect(_expand,&QToolButton::toggled,this,[this](bool enabled){
        applyHits(true);
        _chosen.clear();
        QSettings().setValue("performance/expandOrnaments",enabled);
        resetRead();
        contextChanged();
        _editor->updateSurfaces();
    });
    _grid = new QComboBox(this);
    _grid->setObjectName("performanceTimingGrid");
    for (int denominator : {8, 16, 32, 64, 128})
        _grid->addItem(tr("1/%1").arg(denominator), DIVISION * 4 / denominator);
    _grid->addItem(tr("自由"), 1);
    _grid->setCurrentIndex(_grid->count() - 1);
    _grid->setToolTip(tr("实际起音和松键的吸附细分；按住Alt临时自由调整。"));
    layout->addWidget(_grid);
    _restore = new QToolButton(this);
    _restore->setText(tr("恢复演奏时间"));
    _restore->setObjectName("performanceTimingRestore");
    _restore->setPopupMode(QToolButton::InstantPopup);
    setComponentToolIcon(_restore, "reset");
    _restore->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    auto menu = new QMenu(_restore);
    _restore->setMenu(menu);
    for (int scope = 0; scope < 3; ++scope) {
        auto action = menu->addAction(QStringList{tr("选中音"), tr("当前选段"), tr("全谱")}[scope]);
        action->setObjectName(QString("performanceTimingRestore%1").arg(scope));
        connect(action, &QAction::triggered, this, [this, scope] { restore(scope); });
    }
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->actions()[0]->setEnabled(_score && !_score->selection().noteList().empty());
        menu->actions()[1]->setEnabled(_score && _score->selection().isRange());
        menu->actions()[2]->setEnabled(bool(_score));
    });
    layout->addWidget(_restore);
    _message = new QLabel(this);
    _message->setObjectName("performanceTimingMessage");
    layout->addWidget(_message);
    for (QWidget* control : QList<QWidget*>{_grid, _restore, _message})
        control->hide();
    _read.setSingleShot(true);
    connect(&_read, &QTimer::timeout, this, &TimingEditor::readNext);
    connect(_toggle, &QToolButton::toggled, this, &TimingEditor::setEnabledMode);
}
void TimingEditor::setEnabledMode(bool enabled)
{
    finish(false);
    for (QWidget* control : QList<QWidget*>{_grid, _restore, _message})
        control->setVisible(enabled);
    if (enabled) {
        if (auto writing = _editor->findChild<QToolButton*>("rollWriteToggle"))
            if (writing->defaultAction())
                writing->defaultAction()->setChecked(false);
        _editor->finishWheel();
        _editor->cancelGesture();
    }
    resetRead();
    contextChanged();
    _editor->updateSurfaces();
}
bool TimingEditor::active() const
{
    return _toggle->isChecked() && available();
}
bool TimingEditor::available() const
{
    return _ready && _score && _score == _editor->_score &&
           !_editor->_dirty && _state == _score->masterScore()->state() &&
           (!_editor->_midiTracks || !_editor->_midiTracks->active());
}
void TimingEditor::resetRead()
{
    applyHits(false);
    finish(false);
    _expandedNotes.clear();
    _read.stop();
    _ready = false;
    _rows.clear();
    _building.clear();
    _intervals.clear();
    _byNote.clear();
    _next = nullptr;
    _stale = 0;
}
void TimingEditor::scoreNotePressed(const QPoint& pos)
{
    // Clicking the same written note is a return from one attack to all
    // of its strokes. The native selection itself need not change.
    if (_chosen.isEmpty() || !_editor->_view || !available()) return;
    auto view = _editor->_view;
    auto item = view->elementNear(view->toLogical(pos));
    if (!item || !item->isNote() || !item->selected()) return;
    applyHits(true);
    _chosen.clear();
    _editor->updateSurfaces();
    _editor->status();
}

void TimingEditor::scoreSelectionChanged()
{
    if (_chosen.isEmpty()) return;
    if (!_score || _editor->_score != _score || _score->selection().isRange()) {
        _chosen.clear();
        return;
    }
    // An alternating tremolo stores both sets of strokes on chord 1.
    // Match by displayed note, keeping the storage key for the actual edit.
    if (!available()) return; // readNext reconciles the keys on completion.
    QSet<Key> keep;
    for (auto note : _score->selection().noteList()) {
        const auto index = _editor->_noteIndex.value(note, -1);
        const auto hits = _byNote.equal_range(index);
        for (auto it = hits.first; it != hits.second; ++it) {
            const auto key = _rows[it.value()].key();
            if (_chosen.contains(key)) keep.insert(key);
        }
    }
    _chosen.swap(keep);
}

void TimingEditor::contextChanged()
{
    if (!_toggle->isChecked() && !_expand->isChecked() && !_hasGraces) {
        if (_ready || _next || _read.isActive()) resetRead();
        return;
    }
    if (!_editor->_score || (!_editor->_noteCanvas->isVisible() && !_editor->_canvas->isVisible()) ||
        (_editor->_midiTracks && _editor->_midiTracks->active())) {
        resetRead();
        _score = nullptr;
        return;
    }
    auto score = _editor->_score;
    if (_score != score) {
        _chosen.clear();
        resetRead();
        _score = score;
        _state = score->masterScore()->state();
    }
    if (_editor->_dirty || (seq && !seq->backgroundRenderingIdle())) {
        _message->setText(tr("准备演奏时间…"));
        if (!_read.isActive())
            _read.start(30);
        return;
    }
    const auto current = score->masterScore()->state();
    if (_state != current) {
        if (_ready && _signature == signature()) {
            // Velocity and layout edits keep the same timed events and live note order.
            _state = current;
            _read.stop();
            readyMessage();
            return;
        }
        resetRead();
        _state = current;
    }
    if (_ready) {
        _read.stop();
        if (!_drag)
            readyMessage();
        return;
    }
    if (!_ready && !_read.isActive()) {
        if (!_next)
            _next = score->firstMeasure();
        _message->setText(tr("读取演奏时间…"));
        _read.start(0);
    }
}
quint64 TimingEditor::signature() const
{
    quint64 result = 1469598103934665603ULL;
    auto add = [&](quint64 value) {
        result ^= value;
        result *= 1099511628211ULL;
    };
    for (const auto& info : _editor->_notes) {
        add(quintptr(info.note));
        add(info.tick);
        add(info.end);
        add(info.pitch);
        add(info.base);
        add(info.raw);
        add(int(info.type));
        add(info.audible);
        auto chord = info.note->chord();
        if (chord->isGrace())
            chord = toChord(chord->parent());
        add(chord->actualTicks().ticks());
        add(quintptr(chord->arpeggio()));
        add(quintptr(chord->tremolo()));
        const auto& events = info.note->playEvents();
        add(events.size());
        for (const auto& event : events) {
            add(event.pitch());
            add(event.ontime());
            add(event.len());
            add(quint64(event.velocityFactor()*100000));
            add(event.velocitySourceIndex());
        }
        for (const auto& edit : PerformanceTiming::values(info.note)) {
            add(edit.index);
            add(edit.count);
            add(edit.pitch);
            add(edit.onset);
            add(edit.release);
            add(edit.velocity);
        }
    }
    return result;
}
static QString ornamentName(Note* owner)
{
    auto chord = owner->chord();
    if (chord->isGrace()) return QObject::tr("倚音");
    if (chord->tremolo()) return QObject::tr("震音");
    if (PlaybackTiming::arpeggio(chord)) return QObject::tr("琶音");
    if (owner->playEvents().size() < 2)
        return chord->graceNotesBefore().empty() && chord->graceNotesAfter().empty()
            ? QString() : QObject::tr("主音");
    for (auto s : owner->spannerFor())
        if (s->isGlissando()) return QObject::tr("刮奏");
    const int tick = chord->tick().ticks();
    for (auto s : chord->score()->spannerMap().findOverlapping(tick,tick+1))
        if (s.value->isTrill() && toTrill(s.value)->playbackTrack()==chord->track())
            return QObject::tr("颤音");
    return QObject::tr("装饰音");
}
void TimingEditor::readNext()
{
    if (!_score || (!_editor->_noteCanvas->isVisible() && !_editor->_canvas->isVisible())) {
        resetRead();
        return;
    }
    if (_ready)
        return;
    if (_state != _score->masterScore()->state() || _editor->_dirty ||
        (seq && !seq->backgroundRenderingIdle())) {
        contextChanged();
        return;
    }
    if (!_next && !_ready)
        _next = _score->firstMeasure();
    QElapsedTimer timer;
    timer.start();
    while (_next) {
        if (!_toggle->isChecked()) {
            // The editor already has the generated notes. Skip the MIDI render for plain bars.
            const auto from=_next->tick().ticks();
            const auto until=_next->endTick().ticks();
            const auto& notes=_editor->_notes;
            auto it=std::lower_bound(notes.cbegin(),notes.cend(),from,[](const PerformanceEditor::NoteInfo& n,int tick){return n.tick<tick;});
            bool needed=false;
            for (; it!=notes.cend() && it->tick<until; ++it) {
                const auto c=it->note->chord();
                if (c->isGrace() || (_expand->isChecked() &&
                        (c->arpeggio() || c->tremolo() || it->note->playEvents().size()>1))) {
                    needed=true;
                    break;
                }
            }
            if (!needed) {
                _next=_next->nextMeasure();
                if (timer.nsecsElapsed()>=2000000) break;
                continue;
            }
        }
        EventMap events;
        MidiRenderer::collectPreparedMeasure(_score, _next, &events);
        QHash<Note*, QString> names;
        QMap<QPair<quintptr, int>, Row> pending;
        for (const auto& pair : events) {
            const auto& event = pair.second;
            if (event.type() != ME_NOTEON || !event.noteEventOwner() || event.noteEventIndex() < 0)
                continue;
            auto owner = const_cast<Note*>(event.noteEventOwner());
            const auto& strokes = owner->playEvents();
            if (event.noteEventIndex() >= strokes.size()) continue;
            const auto& stroke = strokes.at(event.noteEventIndex());
            const auto source = stroke.velocitySourceIndex() >= 0
                ? PlaybackEnvelope::eventSource(owner, stroke) : event.note();
            const int noteIndex = _editor->_noteIndex.value(source, -1);
            if (noteIndex < 0)
                continue;
            auto chord = owner->chord();
            if (chord->isGrace())
                chord = toChord(chord->parent());
            if (event.nominalTick() != chord->tick().ticks())
                continue;
            if (event.velo() && event.noteEventIndex() == 0) {
                const auto adjustments = PerformanceTiming::values(owner);
                if (std::any_of(adjustments.cbegin(), adjustments.cend(),
                                [owner](const PerformanceTiming::Adjustment& a) {
                                    return !PerformanceTiming::matches(owner, a);
                                }))
                    ++_stale;
            }
            const auto key = qMakePair(quintptr(owner), event.noteEventIndex());
            if (event.velo()) {
                // Grace notes are written notes in their own right. Keep their
                // sounding positions even when generated repetitions are folded.
                if (!names.contains(owner)) {
                    const bool graceGroup = owner->chord()->isGrace()
                        || (!chord->graceNotes().isEmpty() && owner->playEvents().size() == 1);
                    names.insert(owner, _expand->isChecked() || graceGroup ? ornamentName(owner) : QString());
                }
                if (!_toggle->isChecked() && names.value(owner).isEmpty()) continue;
                Row row;
                row.owner = owner;
                row.index = event.noteEventIndex();
                row.noteIndex = noteIndex;
                row.pitch = event.pitch();
                row.velocity = event.velo();
                row.ornament = names.value(owner);
                row.on = pair.first;
                const auto edit = PerformanceTiming::value(owner, row.index);
                row.originalOn = row.on - edit.onset;
                pending.insert(key, row);
            } else if (pending.contains(key)) {
                auto row = pending.take(key);
                row.end = pair.first;
                const auto edit = PerformanceTiming::value(owner, row.index);
                row.originalEnd = row.end - edit.release;
                _building.append(row);
            }
        }
        _next = _next->nextMeasure();
        if (timer.nsecsElapsed() >= 2000000)
            break;
    }
    if (_next) {
        _read.start(0);
        return;
    }
    _rows = std::move(_building);
    _building.clear();
    _intervals.clear();
    std::stable_sort(_rows.begin(), _rows.end(),
                     [](const Row& a, const Row& b) { return a.on < b.on; });
    _first = 0;
    _last = 0;
    QHash<quintptr,int> positions;
    for (int i = 0; i < _rows.size(); ++i) {
        auto& row = _rows[i];
        auto chord = row.owner->chord();
        if (!row.ornament.isEmpty() && chord->isGrace())
            row.ordinal=++positions[quintptr(chord->parent())];
        else if (!row.ornament.isEmpty() && row.ornament==tr("琶音"))
            row.ordinal=++positions[quintptr(PlaybackTiming::arpeggio(chord))];
        else row.ordinal=row.index+1;
        if (!_rows[i].ornament.isEmpty()) _expandedNotes.insert(_rows[i].noteIndex);
        _byNote.insert(_rows[i].noteIndex, i);
        _intervals.add(i, _rows[i].on, qMax(_rows[i].on + 1, _rows[i].end), _rows[i].pitch);
        _first = qMin(_first, _rows[i].on);
        _last = qMax(_last, _rows[i].end);
    }
    _ready = true;
    QSet<Key> selectedKeys;
    for (const auto& row : _rows)
        if (_editor->_notes[row.noteIndex].selected && _chosen.contains(row.key()))
            selectedKeys.insert(row.key());
    _chosen.swap(selectedKeys);
    if (!_chosen.isEmpty() || _score->selection().element()) _editor->status();
    _signature = signature();
    ++_builds;
    readyMessage();
    _editor->surfaceResized(PerformanceSurface::Notes);
}
void TimingEditor::readyMessage()
{
    _message->setText(_stale ? tr("%1次发声 · %2处音型已改变").arg(_rows.size()).arg(_stale)
                             : tr("%1次发声").arg(_rows.size()));
    _message->setToolTip(
        _stale ? tr("这些音的发声次数或音高已经改变。可选中音，恢复演奏时间后重新拖动。")
               : QString());
}
int TimingEditor::startTick() const { return available() ? _first : 0; }
int TimingEditor::endTick() const { return available() ? _last : 0; }
QRectF TimingEditor::rectangle(const Row& row) const
{
    const double x = _editor->xForTick(row.on, false), end = _editor->xForTick(row.end, false);
    return {x, _editor->_viewport.pitchY(row.pitch) + 1, qMax(3., end - x - 1),
            qMax(2., _editor->_viewport.rowHeight - 2)};
}
QVector<int> TimingEditor::visibleRows(bool parameter) const
{
    if (!available())
        return {};
    // The roll and the controller lane can be docked in different windows.
    const auto canvas = parameter ? _editor->_canvas : _editor->_noteCanvas;
    const int from = _editor->tickForX(PerformanceViewport::gutter - 8, false, false),
              until = _editor->tickForX(canvas->width() + 8, false, false);
    auto rows = _intervals.query(from, until);
    if (_drag)
        for (int i : _targets)
            if (!rows.contains(i))
                rows.append(i);
    return rows;
}
int TimingEditor::hit(QPointF point) const
{
    if (point.x() < PerformanceViewport::gutter)
        return -1;
    int chosen = -1;
    double best = 1e20;
    for (int i : visibleRows()) {
        const auto& row = _rows[i];
        const auto& note = _editor->_notes[row.noteIndex];
        if (!note.enabled || !rectangle(row).adjusted(-2, -1, 2, 1).contains(point))
            continue;
        const double distance =
            qAbs(rectangle(row).center().y() - point.y()) + (note.selected ? 0 : 100);
        if (distance < best) {
            best = distance;
            chosen = i;
        }
    }
    return chosen;
}
void TimingEditor::paint(QPainter& painter, const QRectF& area)
{
    if (!available())
        return;
    const auto& colors = _editor->_appearance.colors;
    auto rows = visibleRows();
    std::stable_partition(rows.begin(),rows.end(),[this](int i){return !highlighted(i);});
    for (int i : rows) {
        const auto& row = _rows[i];
        const auto& note = _editor->_notes[row.noteIndex];
        if (!note.inScope || (!note.enabled && !_editor->_ghostVoices) ||
            !_editor->_viewport.showsPitch(row.pitch))
            continue;
        const bool ornament = expanded(row.noteIndex);
        if (!active() && !ornament) continue;
        const bool marked = ornament ? highlighted(i) : note.highlighted();
        const auto rect = rectangle(row);
        if (!rect.intersects(area))
            continue;
        const auto edit = _editor->_pending.value(note.note, {note.type, note.raw});
        const int velocity = ornament ? eventValue(i) : NoteVelocity::effective(note.base, edit.type, edit.raw);
        auto color = _editor->_appearance.noteColor(velocity, note.track);
        if (ornament && row.ornament!=tr("琶音") && row.ornament!=tr("主音")) {
            color.setGreen(qMin(255, color.green()+20));
            color.setBlue(qMax(123, color.blue()));
        }
        if (!note.enabled)
            color.setAlpha(45);
        painter.setBrush(color);
        painter.setPen(
            QPen(marked ? colors[PerformanceAppearance::Selection] : color.darker(125),
                 marked ? 1.5 : 1));
        painter.drawRect(rect);
        if (marked && active() && rect.width() >= 10) {
            painter.setPen(QPen(colors[PerformanceAppearance::Text], 1));
            for (double x : {rect.left() + 3, rect.right() - 3})
                painter.drawLine(QPointF(x, rect.top() + 2), QPointF(x, rect.bottom() - 2));
        }
        if (rect.width() > 40 && rect.height() >= 12) {
            painter.setPen(color.lightness() > 145 ? Qt::black : Qt::white);
            const auto title = ornament ? pitchName(i) : note.name;
            painter.drawText(rect.adjusted(5, 0, -5, 0), Qt::AlignVCenter,
                             painter.fontMetrics().elidedText(title, Qt::ElideRight,
                                                              int(rect.width() - 10)));
        }
        if (row.on != row.originalOn || row.end != row.originalEnd) {
            auto edge = colors[PerformanceAppearance::Preview];
            edge.setAlpha(210);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(edge, 1.5));
            painter.drawLine(rect.topLeft(), rect.bottomLeft());
            painter.drawLine(rect.topRight(), rect.bottomRight());
        }
    }
}
void TimingEditor::repaintNote(int index)
{
    if (!active())
        return;
    for (int row : _byNote.values(index))
        _editor->_noteCanvas->update(rectangle(_rows[row]).adjusted(-3, -3, 3, 3).toAlignedRect());
}
// The roll handles and the offset lanes share the same events, duration
// bounds, linked-note propagation and undo transaction.
void TimingEditor::collectTargets(int i)
{
    _targets.clear();
    _before.clear();
    if (_chosen.contains(_rows[i].key()) && expanded(_rows[i].noteIndex)) {
        for (int n = 0; n < _rows.size(); ++n)
            if (selected(n) && _editor->_notes[_rows[n].noteIndex].enabled)
                _targets.append(n);
    } else if (_editor->_selectedIndices.size() > 1 && _editor->_notes[_rows[i].noteIndex].selected) {
        for (int n = 0; n < _rows.size(); ++n)
            if (_editor->_notes[_rows[n].noteIndex].selected &&
                _editor->_notes[_rows[n].noteIndex].enabled)
                _targets.append(n);
    } else
        _targets.append(i);
    for (int n : _targets)
        _before.append({_rows[n].on, _rows[n].end});
}

void TimingEditor::shiftTargets(int delta)
{
    for (int n = 0; n < _targets.size(); ++n) {
        const auto b = _before[n];
        if (_handle == 1)
            delta = qMin(delta, b.second - b.first - 1);
        if (_handle == 2)
            delta = qMax(delta, b.first + 1 - b.second);
    }
    for (int n = 0; n < _targets.size(); ++n) {
        auto& row = _rows[_targets[n]];
        row.on = _before[n].first + (_handle == 2 ? 0 : delta);
        row.end = _before[n].second + (_handle == 1 ? 0 : delta);
    }
}

bool TimingEditor::nudgeEvent(int noteIndex, int eventIndex, bool release, int ticks)
{
    if (!active() || _drag || !ticks || _score->readOnly() ||
        (seq && (seq->isPlaying() || !seq->backgroundRenderingIdle())))
        return false;
    for (int i : _byNote.values(noteIndex)) {
        if (_rows[i].index != eventIndex)
            continue;
        collectTargets(i);
        _handle = release ? 2 : 1;
        shiftTargets(ticks);
        _drag = _moved = true;
        finish(true);
        return true;
    }
    return false;
}

void TimingEditor::finish(bool commit)
{
    if (!_drag)
        return;
    _drag = false;
    qApp->removeEventFilter(this);
    _editor->_noteCanvas->unsetCursor();
    if (commit && _moved && _score && _state == _score->masterScore()->state() &&
        (!seq || seq->backgroundRenderingIdle())) {
        QMap<Note*, PerformanceTiming::Adjustments> edits;
        for (int i : _targets) {
            const auto& row = _rows[i];
            auto values = edits.contains(row.owner) ? edits.value(row.owner)
                                                    : PerformanceTiming::values(row.owner);
            auto a = PerformanceTiming::value(row.owner, row.index);
            a.onset = row.on - row.originalOn;
            a.release = row.end - row.originalEnd;
            auto found = std::find_if(
                values.begin(), values.end(),
                [&](const PerformanceTiming::Adjustment& value) { return value.index == a.index; });
            if (found == values.end())
                values.append(a);
            else
                *found = a;
            edits[row.owner] = values;
        }
        _editor->finishWheel();
        _score->startCmd();
        for (auto it = edits.cbegin(); it != edits.cend(); ++it)
            PerformanceTiming::change(_score, it.key(), it.value());
        _score->endCmd();
        _editor->_dirty = true;
        _message->setText(tr("更新演奏时间…"));
        _editor->scheduleRefresh();
    } else
        for (int n = 0; n < _targets.size(); ++n) {
            _rows[_targets[n]].on = _before[n].first;
            _rows[_targets[n]].end = _before[n].second;
        }
    _targets.clear();
    _before.clear();
    _hit = -1;
    _moved = false;
    _editor->_noteCanvas->update();
}
bool TimingEditor::eventFilter(QObject* object, QEvent* event)
{
    if (!_drag)
        return false;
    auto canvas = _editor->_noteCanvas;
    if (object == canvas && staleHoverDuringDrag(event, Qt::LeftButton)) return true;
    const bool ownWindow = object == canvas || object == canvas->window() || object == canvas->window()->windowHandle();
    if (event->type() == QEvent::ApplicationDeactivate ||
        (event->type() == QEvent::WindowDeactivate && ownWindow) ||
        ((event->type() == QEvent::Hide || event->type() == QEvent::UngrabMouse) && object == canvas) ||
        (object == canvas && event->type() == QEvent::MouseMove &&
         !(static_cast<QMouseEvent*>(event)->buttons() & Qt::LeftButton)))
        finish(true);
    else if (event->type() == QEvent::KeyPress &&
             static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        finish(false);
        return true;
    }
    return false;
}
bool TimingEditor::handle(QEvent* event)
{
    if (!_toggle->isChecked())
        return false;
    if (event->type() == QEvent::Hide) {
        finish(true);
        _read.stop();
        return false;
    }
    if (event->type() == QEvent::Show) {
        contextChanged();
        return false;
    }
    if (!active())
        return false;
    if (event->type() == QEvent::ToolTip) {
        auto help = static_cast<QHelpEvent*>(event);
        const int i = hit(help->pos());
        if (i >= 0) {
            const auto& row = _rows[i];
            const auto& note = _editor->_notes[row.noteIndex];
            QToolTip::showText(help->globalPos(),
                               tr("%1 · 谱表%2／声部%3\n实际起音 %4 tick，松键 %5 "
                                  "tick\n拖主体移动，拖两端改起止；Alt自由调整。")
                                   .arg(note.name)
                                   .arg(note.track / VOICES + 1)
                                   .arg(note.track % VOICES + 1)
                                   .arg(row.on)
                                   .arg(row.end),
                               _editor->_noteCanvas);
        } else
            QToolTip::hideText();
        return true;
    }
    if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
        auto key = static_cast<QKeyEvent*>(event);
        if (_drag && key->key() == Qt::Key_Escape) {
            event->accept();
            if (event->type() == QEvent::KeyPress)
                finish(false);
            return true;
        }
        if (key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo)) {
            event->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
                finish(false);
                getAction(key->matches(QKeySequence::Undo) ? "undo" : "redo")->trigger();
                contextChanged();
            }
            return true;
        }
    }
    if (event->type() == QEvent::MouseButtonPress) {
        auto mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton)
            return false;
        const int i = hit(mouse->pos());
        if (i < 0)
            return false;
        _editor->selectIndices({_rows[i].noteIndex}, mouse->modifiers() & ~Qt::AltModifier, true);
        _editor->updateHover(_rows[i].noteIndex);
        if (expanded(_rows[i].noteIndex))
            _editor->auditionPitch(_rows[i].pitch,eventValue(i));
        else if (_rows[i].pitch == _editor->_notes[_rows[i].noteIndex].pitch)
            _editor->audition(_rows[i].noteIndex);
        else
            _editor->auditionPitch(_rows[i].pitch);
        if (_score->readOnly() || (seq && (!seq->backgroundRenderingIdle() || seq->isPlaying()))) {
            return true;
        }
        _hit = i;
        _press = mouse->pos();
        _moved = false;
        _drag = true;
        const auto rect = rectangle(_rows[i]);
        const double left = qAbs(mouse->pos().x() - rect.left()),
                     right = qAbs(mouse->pos().x() - rect.right());
        _handle = qMin(left, right) <= 5 ? (left < right ? 1 : 2) : 0;
        collectTargets(i);
        qApp->installEventFilter(this);
        _editor->_noteCanvas->setCursor(_handle ? Qt::SizeHorCursor : Qt::ClosedHandCursor);
        _editor->_noteCanvas->setFocus();
        return true;
    }
    if (event->type() == QEvent::MouseMove) {
        auto mouse = static_cast<QMouseEvent*>(event);
        if (!_drag) {
            const int i = hit(mouse->pos());
            if (i >= 0) {
                const auto rect = rectangle(_rows[i]);
                _editor->_noteCanvas->setCursor(qMin(qAbs(mouse->pos().x() - rect.left()),
                                                     qAbs(mouse->pos().x() - rect.right())) <= 5
                                                    ? Qt::SizeHorCursor
                                                    : Qt::OpenHandCursor);
            } else
                _editor->_noteCanvas->unsetCursor();
            return false;
        }
        if (!_moved &&
            (mouse->pos() - _press).manhattanLength() < ((_handle || expanded(_rows[_hit].noteIndex)) ? 2 : QApplication::startDragDistance()))
            return true;
        _moved = true;
        const int raw =
            _editor->tickForX(mouse->pos().x(), false, false) - _editor->tickForX(_press.x(), false, false);
        const int quantum =
            (mouse->modifiers() & Qt::AltModifier) ? 1 : _grid->currentData().toInt();
        // Snap movement, preserving the existing articulation/gate offset.
        // Crossing the press point must restore exactly the starting value.
        int delta = qRound(double(raw) / quantum) * quantum;
        shiftTargets(delta);
        const auto& row = _rows[_hit];
        _message->setText(tr("起音%1 · 松键%2 tick").arg(row.on).arg(row.end));
        _editor->_noteCanvas->update();
        return true;
    }
    if (event->type() == QEvent::MouseButtonRelease && _drag) {
        if (static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
            // Windows can coalesce the final move into the release event.
            auto release = static_cast<QMouseEvent*>(event);
            QMouseEvent last(QEvent::MouseMove, release->localPos(), release->screenPos(),
                             Qt::NoButton, Qt::LeftButton, release->modifiers());
            handle(&last);
            finish(true);
            return true;
        }
    }
    return false;
}
QVector<int> TimingEditor::notesIn(const QRectF& box) const
{
    QVector<int> indices;
    for (int i : visibleRows())
        if (_editor->_notes[_rows[i].noteIndex].enabled && box.intersects(rectangle(_rows[i]))
            && !indices.contains(_rows[i].noteIndex)) indices.append(_rows[i].noteIndex);
    return indices;
}
void TimingEditor::restore(int scope)
{
    finish(false);
    if (!_score || _score->readOnly() || (seq && !seq->backgroundRenderingIdle()))
        return;
    QSet<Note*> targets;
    QSet<int> indices;
    const int from = _score->selection().isRange() ? _score->selection().tickStart().ticks() : 0;
    const int until = _score->selection().isRange() ? _score->selection().tickEnd().ticks() : 0;
    for (int i = 0; i < _editor->_notes.size(); ++i) {
        const auto& info = _editor->_notes[i];
        if (scope == 0 && !info.selected)
            continue;
        if (scope == 1 && (until <= from || info.tick < from || info.tick >= until))
            continue;
        indices.insert(i);
        if (!PerformanceTiming::values(info.note).isEmpty())
            targets.insert(info.note);
        auto first = info.note->firstTiedNote();
        if (!PerformanceTiming::values(first).isEmpty())
            targets.insert(first);
    }
    for (const auto& row : _rows)
        if (indices.contains(row.noteIndex) && !PerformanceTiming::values(row.owner).isEmpty())
            targets.insert(row.owner);
    if (targets.isEmpty()) {
        _message->setText(tr("所选范围沿用原演奏时间"));
        return;
    }
    _score->startCmd();
    for (auto note : targets)
        {
            auto values = PerformanceTiming::values(note);
            for (auto& adjustment : values) adjustment.onset = adjustment.release = 0;
            PerformanceTiming::change(_score, note, values);
        }
    _score->endCmd();
    _editor->_dirty = true;
    _editor->scheduleRefresh();
}
QVariantMap TimingEditor::state() const
{
    QVariantList rows;
    const bool lane = _editor->_canvas->isVisible() &&
        (!_editor->_noteCanvas->isVisible() || _editor->_canvas->width() >= _editor->_noteCanvas->width());
    for (int i : visibleRows(lane)) {
        const auto& row = _rows[i];
        const auto& note = _editor->_notes[row.noteIndex];
        rows.append(QVariantMap{{"index", i},
                                {"event", row.index},
                                {"pitch", row.pitch},
                                {"on", row.on},
                                {"end", row.end},
                                {"originalOn", row.originalOn},
                                {"originalEnd", row.originalEnd},
                                {"track", note.track},
                                {"enabled", note.enabled},
                                {"selected", selected(i)},
                                {"highlighted", highlighted(i)},
                                {"ornament", row.ornament},
                                {"strength", eventValue(i)},
                                {"handle", velocityPoint(i)},
                                {"rect", rectangle(row)}});
    }
    return {{"expanded", available() && _expand->isChecked()}, {"builds", _builds}, {"enabled", _toggle->isChecked()}, {"ready", active()},
            {"rows", rows},      {"total", _rows.size()},           {"message", _message->text()}};
}
} // namespace Ms

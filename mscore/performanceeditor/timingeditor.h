// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#pragma once
#include <QMap>
#include <QHash>
#include "performanceview.h"
#include "libmscore/score.h"
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
class QLabel;
class QToolButton;
class QComboBox;
class QPainter;
namespace Ms
{
class PerformanceEditor;
class Measure;
class TimingEditor final : public QWidget
{
    Q_OBJECT
    PerformanceEditor* _editor;
    QToolButton *_toggle, *_restore;
    QComboBox* _grid;
    QLabel* _message;
    QPointer<Score> _score;
    ScoreContentState _state;
    quint64 _signature = 0;
    int _builds = 0;
    QTimer _read;
    Measure* _next = nullptr;
    bool _ready = false, _drag = false, _moved = false;
    QToolButton* _expand;
    QPointer<QToolButton> _write;
    QTimer _velocityStop;
    using Key = QPair<quintptr,int>;
    QSet<Key> _chosen, _beforeBox;
    QSet<int> _expandedNotes;
    QMap<int,int> _edited;
    int _pressed = -1, _wheelRow = -1;
    QPointF _velocityOrigin;
    double _partialStep = 0;
    bool _pencil = false, _velocityDrag = false;
    bool available() const;
    bool _hasGraces = false;
    QSet<Key> selectedEvents() const;
    bool velocityMode() const;
    void resetEvents();
    void applyHits(bool);
    void choose(int, Qt::KeyboardModifiers, bool);
    void drawTo(QPointF);
    int hitExpanded(QPointF, bool) const;
    QPointF velocityPoint(int) const;
    int eventValue(int) const;
    bool selected(int) const;
    QString pitchName(int) const;
    QString label(int) const;
    struct Row {
        Key key() const { return {quintptr(owner), index}; }
        int velocity = 0, ordinal = 1;
        QString ornament;
        Note* owner = nullptr;
        int index = 0, noteIndex = -1, pitch = 60;
        int on = 0, end = 1, originalOn = 0, originalEnd = 1;
    };
    QVector<Row> _rows, _building;
    PerformanceIntervalIndex _intervals;
    QMultiHash<int, int> _byNote;
    QVector<int> _targets;
    QVector<QPair<int, int>> _before;
    int _hit = -1, _handle = 0;
    int _first = 0, _last = 0;
    int _stale = 0;
    QPointF _press;
    void setEnabledMode(bool);
    void readNext();
    void resetRead();
    quint64 signature() const;
    void readyMessage();
    QRectF rectangle(const Row&) const;
    QVector<int> visibleRows(bool parameter = false) const;
    bool highlighted(int i) const;
    int displayVelocity(int row, int velocity) const;
    int velocityFromDisplay(int row, int value) const;
    int hit(QPointF) const;
    void collectTargets(int row);
    void shiftTargets(int delta);
    void finish(bool commit);
    void restore(int scope);
    bool eventFilter(QObject*, QEvent*) override;

  public:
    TimingEditor(PerformanceEditor*, QWidget* parent);
    void contextChanged();
    bool nudgeEvent(int noteIndex, int eventIndex, bool release, int ticks);
    void completeGesture() { applyHits(true); finish(true); }
    bool expanded(int index, bool velocity = false) const;
    bool ornamentInput(QObject*, QEvent*, bool);
    void setHasGraces(bool present) { _hasGraces = present; }
    void scoreSelectionChanged();
    void scoreNotePressed(const QPoint&);
    void boxStarted() { _beforeBox = selectedEvents(); }
    void boxCancelled() { _chosen = _beforeBox; }
    void addBoxHits(QVector<int>&, const QRectF&, bool);
    QString selectedOrnament() const;
    void paintOrnamentVelocity(QPainter&, const QRectF&);
    bool selectedSpan(int& from, int& until) const;
    friend class ControllerDeck;
    bool active() const;
    int noteAt(QPointF point) const
    {
        const int i = hit(point);
        return i < 0 ? -1 : _rows[i].noteIndex;
    }
    QVector<int> notesIn(const QRectF&) const;
    int startTick() const;
    int endTick() const;
    void repaintNote(int);
    bool handle(QEvent*);
    void paint(QPainter&, const QRectF&);
    Q_INVOKABLE QVariantMap state() const;
};
} // namespace Ms

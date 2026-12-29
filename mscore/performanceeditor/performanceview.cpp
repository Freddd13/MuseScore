// Copyright (C) 2026 Freddd13 and contributors; GPL version 2, see LICENCE.GPL.
#include "controllerdeck.h"
#include "performanceview.h"
#include "performanceeditor.h"
#ifdef SCRIPT_INTERFACE
#include "spectrumpane.h"
#include "miditrackpane.h"
#endif
#include "libmscore/mscore.h"
#include <QPainter>
#include <QPaintEvent>
#include <QElapsedTimer>
#include <algorithm>
#include <cmath>
namespace Ms {
double PerformanceViewport::pitchIndex(double pitch) const
      {
      if(pitchRows.isEmpty()) return pitch;
      if(pitch<=pitchRows.front()) return pitch-pitchRows.front();
      for(int i=1;i<pitchRows.size();++i) if(pitch<=pitchRows[i]) return i-1+(pitch-pitchRows[i-1])/double(pitchRows[i]-pitchRows[i-1]);
      return pitchRows.size()-1+pitch-pitchRows.back();
      }
double PerformanceViewport::pitchAtIndex(double index) const
      {
      if(pitchRows.isEmpty()) return index;
      if(index<=0) return pitchRows.front()+index;
      int i=int(index);
      if(i>=pitchRows.size()-1) return pitchRows.back()+index-(pitchRows.size()-1);
      return pitchRows[i]+(index-i)*(pitchRows[i+1]-pitchRows[i]);
      }

bool PerformanceKeyboard::isBlack(int pitch)
      { const int key = pitch % 12; return key == 1 || key == 3 || key == 6 || key == 8 || key == 10; }
QPolygonF PerformanceKeyboard::shape(int pitch, double topPitch, double rowHeight, double width)
      {
      const double y = (topPitch - pitch) * rowHeight;
      const double shoulder = width * .58, right = width - 1;
      if (isBlack(pitch)) return QPolygonF(QRectF(0, y, shoulder, rowHeight));
      // White fronts meet halfway between adjacent natural-key centres. Thus
      // C/E/F/B span 1.5 rows and D/G/A span two; black centres remain on the grid.
      const int key = pitch % 12;
      const double above = key == 4 || key == 11 ? 1 : 2;
      const double below = key == 0 || key == 5 ? 1 : 2;
      const double frontTop = y + (1 - above) * rowHeight / 2;
      const double frontBottom = y + (1 + below) * rowHeight / 2;
      QPolygonF outline;
      outline << QPointF(0, y) << QPointF(shoulder, y) << QPointF(shoulder, frontTop)
            << QPointF(right, frontTop) << QPointF(right, frontBottom) << QPointF(shoulder, frontBottom)
            << QPointF(shoulder, y + rowHeight) << QPointF(0, y + rowHeight);
      return outline;
      }
int PerformanceKeyboard::pitchAt(QPointF point, double topPitch, double rowHeight, double width)
      {
      if (point.x() < 0 || point.x() >= width) return -1;
      // The left-hand black keys and white necks use equal semitone rows.
      if (point.x() < width * .58) { const int pitch = int(std::ceil(topPitch - point.y() / rowHeight)); return pitch >= 0 && pitch <= 127 ? pitch : -1; }
      for (int pitch = 0; pitch <= 127; ++pitch)
            if (!isBlack(pitch) && shape(pitch, topPitch, rowHeight, width).containsPoint(point, Qt::OddEvenFill)) return pitch;
      return -1;
      }
PerformanceRange PerformanceViewport::limits(int kind)
      { return kind == 0 ? PerformanceRange{1, 127} : (kind == 1 ? PerformanceRange{-127, 12600} : (kind == 2 ? PerformanceRange{5, 999} : PerformanceRange{0, 127})); }
void PerformanceViewport::zoomRange(int kind, double factor, double anchor, bool keepBaseline)
      {
      if (kind == 3) return;
      auto& range = ranges[kind];
      const auto limit = limits(kind);
      const double fraction = (anchor - range.minimum) / (range.maximum - range.minimum);
      const double span = qBound(kind == 2 ? 5.0 : 8.0, (range.maximum - range.minimum) / factor, limit.maximum - limit.minimum);
      range.minimum = kind == 0 && keepBaseline ? limit.minimum : qBound(limit.minimum, anchor - fraction * span, limit.maximum - span);
      range.maximum = range.minimum + span;
      }
void PerformanceViewport::panRange(int kind, double delta)
      {
      if (kind == 3) return;
      auto& range = ranges[kind]; const auto limit = limits(kind);
      const double span = range.maximum - range.minimum;
      range.minimum = qBound(limit.minimum, range.minimum + delta, limit.maximum - span);
      range.maximum = range.minimum + span;
      }
void PerformanceIntervalIndex::clear() { for (auto& row : _rows) row.clear(); }
void PerformanceIntervalIndex::add(int index, int from, int until, int pitch)
      {
      auto& row = _rows[qBound(0, pitch, 127)];
      Q_ASSERT(row.isEmpty() || row.back().from <= from);
      row.append({index, from, until, qMax(until, row.isEmpty() ? 0 : row.back().maximumEnd)});
      }
QVector<int> PerformanceIntervalIndex::query(int from, int until, int lowPitch, int highPitch) const
      {
      QVector<int> result;
      for (int pitch = qMax(0, lowPitch); pitch <= qMin(127, highPitch); ++pitch) {
            const auto& row = _rows[pitch];
            auto it = std::upper_bound(row.cbegin(), row.cend(), until, [](int t, const Entry& e) { return t < e.from; });
            while (it != row.cbegin()) {
                  --it;
                  if (it->maximumEnd <= from) break;
                  if (it->until > from) result.append(it->index);
                  }
            }
      return result;
      }
PerformancePlayhead::PerformancePlayhead(PerformanceEditor* editor) : QWidget(editor), _editor(editor)
      { setObjectName("performanceContinuousPlayhead"); setAttribute(Qt::WA_TransparentForMouseEvents); setAttribute(Qt::WA_NoSystemBackground); }
void PerformancePlayhead::sync()
      {
      auto top = _editor->_ruler; auto bottom = _editor->_canvas;
#ifdef SCRIPT_INTERFACE
      if (_editor->_controllers) bottom = _editor->_controllers->viewport();
#endif
      if (!top || !bottom || !top->isVisible() || !bottom->isVisible() || top->window()!=_editor->window()
          || bottom->window()!=_editor->window() || _editor->_noteCanvas->window()!=_editor->window()) { hide(); return; }
      QPoint a = top->mapTo(_editor, QPoint());
      if (_editor->_noteCanvas->isVisible()) a.setY(qMin(a.y(), _editor->_noteCanvas->mapTo(_editor, QPoint()).y()));
      const QPoint b = bottom->mapTo(_editor, bottom->rect().bottomRight());
      const QRect bounds(a, b);
      if (geometry()!=bounds || !isVisible()) { setGeometry(bounds); show(); raise(); update(); }
      }
// An update of the transparent playhead also repaints the canvases underneath.
// Each clock supplies its own previous and current position in timeline pixels.
void PerformanceEditor::invalidatePlayheadLine(double x)
      {
#ifdef SCRIPT_INTERFACE
      if (_controllers && _continuousPlayhead && !_continuousPlayhead->isVisible()) _controllers->refresh(qRound(x));
#endif
      for (QWidget* surface : {static_cast<QWidget*>(_noteCanvas), _canvas,
                              static_cast<QWidget*>(_ruler), static_cast<QWidget*>(_continuousPlayhead)}) {
            if (surface && surface->isVisible())
                  surface->update(QRect(qRound(x)-4, 0, 9, surface->height()));
            }
      }
void PerformancePlayhead::paintEvent(QPaintEvent*)
      {
      QPainter painter(this);
#ifdef SCRIPT_INTERFACE
      if (_editor->_midiTracks && _editor->_midiTracks->paintPlayhead(painter, this)) return;
      if (_editor->_spectrum && _editor->_spectrum->paintRollPlayhead(painter, this)) return;
#endif
      const int tick = _editor->_seeking ? _editor->_seekTick : _editor->_playTick;
      if (tick < 0) return;
      const double x = _editor->xForTick(_editor->comparisonPlayTick(tick), false);
      if (x < PerformanceViewport::gutter || x >= width()) return;
      painter.setPen(QPen(_editor->_appearance.colors[_editor->_seeking ? PerformanceAppearance::Preview : PerformanceAppearance::Playhead], 1.5));
      painter.drawLine(QPointF(x, 0), QPointF(x, height()));
      }
PerformanceCanvas::PerformanceCanvas(PerformanceEditor* editor, PerformanceSurface surface)
      : QWidget(editor), _editor(editor), _surface(surface)
      {
      setMouseTracking(true); setFocusPolicy(Qt::StrongFocus);
      setObjectName(surface == PerformanceSurface::Notes ? "performanceNoteCanvas" : (surface == PerformanceSurface::Ruler ? "performanceRuler" : "performanceParameterCanvas"));
      if (surface == PerformanceSurface::Ruler) setFixedHeight(28);
      else setMinimumHeight(surface==PerformanceSurface::Notes?32:72);
      }
void PerformanceCanvas::resizeEvent(QResizeEvent*) { _editor->surfaceResized(_surface); }
void PerformanceCanvas::paintEvent(QPaintEvent* event)
      {
      if(width()<=0 || height()<=0)return;
      QElapsedTimer paintTimer; paintTimer.start();
      const qreal ratio = devicePixelRatioF();
      if (_background.size() != size() * ratio || _background.devicePixelRatioF() != ratio || _revision != _editor->_visualRevision) {
            _background = QPixmap(size() * ratio); _background.setDevicePixelRatio(ratio);
            _background.fill(Qt::transparent);
            QPainter background(&_background); _editor->paintBackground(background, _surface,this);
            _revision = _editor->_visualRevision;
            }
      QPainter painter(this); painter.setClipRegion(event->region()); painter.drawPixmap(0, 0, _background);
#ifdef SCRIPT_INTERFACE
      if(_surface==PerformanceSurface::Notes&&_editor->_spectrum)_editor->_spectrum->paintOverlay(painter,rect());
#endif
      _editor->paintForeground(painter, _surface,this);
      if (qEnvironmentVariableIsSet("PERFORMANCE_PAINT_PROFILE")) qInfo("Performance paint %d: %.2f ms", int(_surface), paintTimer.nsecsElapsed() / 1e6);
      }
}

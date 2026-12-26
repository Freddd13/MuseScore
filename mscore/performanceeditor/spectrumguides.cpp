// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include "spectrumpane.h"
#include "spectrumbeat.h"
#include <algorithm>
#include "../workflow/workspaceviews.h"
#include "performanceeditor.h"
#include "spectrumdisplay.h"
#include "miditrackpane.h"
#include "timingeditor.h"
#include "rollwriting.h"
#include "mscore/seq.h"
#include "libmscore/tempo.h"
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSpinBox>
#include <QTabBar>
#include <QToolButton>
#include <QApplication>
#include <QAction>
#include <cmath>
namespace Ms
{
QVariantMap SpectrumPane::viewInfo() const
{
    return {{"from", timeAtX(PerformanceViewport::gutter)},
            {"until", timeAtX(sourceWidth() - PerformanceViewport::rightMargin)},
            {"lowPitch", _low},
            {"highPitch", _high},
            {"hoverPitch", _hoverKey},
            {"overlay", _display->currentIndex() == 1},
            {"sourcePosition", sourceInPlayback() ? _lastAudioMs : _cursorMs}};
}
bool SpectrumPane::usesScoreTimeline() const
{
    return !_clip.isEmpty() || _display->currentIndex() == 1;
}
bool SpectrumPane::showMidiNotes() const
{
    return !isVisible() || _display->currentIndex() != 1 ||
           _displayControls->values().value("showMidi", true).toBool();
}
int SpectrumPane::timelineEndTick() const
{
    if (!isVisible() || _display->currentIndex() != 1 || !_clip.isEmpty() || !_editor->_score ||
        !_audioLoaded || !_audio)
        return 0;
    return _editor->_score->tempomap()->time2tick(_audio->property("duration").toDouble() / 1000.);
}
void SpectrumPane::hoverChanged(QPointF point, bool overlay)
{
    _hoverPoint = point;
    const double fractional = pitchAtY(point.y(), overlay);
    _hoverFrequency = _tuning->value() * std::pow(2., (fractional - 69.) / 12.);
    _hoverCents = (fractional - std::round(fractional)) * 100.;
    _hoverTime = timeAtX(point.x());
    if(_displayControls->values().value("pitchHint",0).toInt()<2) {
        auto surface=overlay?static_cast<QWidget*>(_editor->_noteCanvas):_canvas;
        surface->update(_hoverHintRect);
        if (_displayControls->values().value("pitchHint",0).toInt()==1)
            surface->update(QRect(PerformanceViewport::gutter,0,355,108));
        else
            surface->update(QRect(point.toPoint()-QPoint(340,98),QSize(680,196)));
        if (_hasPick && _harmonics->isChecked())
            surface->update(QRect(PerformanceViewport::gutter,0,150,surface->height()));
    }
    const int height = overlay ? _editor->_noteCanvas->height() : _canvas->height();
    int pitch = -1;
    if (point.y() >= 0 && point.y() < height) {
        if (point.x() < PerformanceViewport::gutter && !overlay)
            pitch =
                PerformanceKeyboard::pitchAt(point, _high - .5 + _transpose->value(),
                                             height / (_high - _low), PerformanceViewport::gutter);
        else
            pitch = qBound(0, qRound(pitchAtY(point.y(), overlay)) + _transpose->value(), 127);
    }
    if (pitch == _hoverKey && overlay == _hoverOnRoll)
        return;
    _hoverKey = pitch;
    _hoverOnRoll = overlay;
    _canvas->setProperty("hoverPitch", pitch);
    _canvas->update(QRect(0, 0, PerformanceViewport::gutter, height));
    _editor->_noteCanvas->update(
        QRect(0, 0, PerformanceViewport::gutter, _editor->_noteCanvas->height()));
}
void SpectrumPane::clearHover()
{
    if (_hoverKey < 0)
        return;
    _hoverKey = -1;
    _hoverOnRoll = false;
    _canvas->update(_hoverHintRect);_editor->_noteCanvas->update(_hoverHintRect);_hoverHintRect={};
    _canvas->setProperty("hoverPitch", -1);
    _canvas->update();
    _editor->_noteCanvas->update();
}
void SpectrumPane::paintKeyboardHover(QPainter& p, QWidget* widget) const
{
    if (!isVisible() || _display->currentIndex() != 1 || !_hoverOnRoll || _hoverKey < 0 ||
        !_editor->_viewport.showsPitch(_hoverKey))
        return;
    p.save();
    p.setClipRect(QRect(0, 0, PerformanceViewport::gutter, widget->height()), Qt::IntersectClip);
    const auto& view = _editor->_viewport;
    const bool black = PerformanceKeyboard::isBlack(_hoverKey);
    auto fill = _editor->_appearance.colors[PerformanceAppearance::Selection];
    p.setBrush(fill);
    p.setPen(QPen(fill.darker(140), 1));
    QRectF bounds;
    if (_editor->_keyboardMode == 2 && !view.pitchRows.isEmpty()) {
        bounds = QRectF(0, view.pitchY(_hoverKey), PerformanceViewport::gutter * (black ? .58 : 1.),
                        view.rowHeight);
        p.drawRect(bounds);
    } else {
        const auto shape = PerformanceKeyboard::shape(_hoverKey, view.topPitch, view.rowHeight,
                                                      PerformanceViewport::gutter);
        bounds = shape.boundingRect();
        p.drawPolygon(shape);
    }
    if (_editor->_keyboardNames && (view.rowHeight >= 10 || _hoverKey % 12 == 0)) {
        static const char* names[] = {"C",  "C♯", "D",  "E♭", "E",  "F",
                                      "F♯", "G",  "A♭", "A",  "B♭", "B"};
        auto font = p.font();
        font.setPixelSize(qBound(7, int(view.rowHeight * .82), 12));
        p.setFont(font);
        p.setPen(fill.lightness() > 145 ? Qt::black : Qt::white);
        p.drawText(QRectF(black ? 2 : PerformanceViewport::gutter * .58 + 2,
                          bounds.center().y() - p.fontMetrics().height() / 2.,
                          PerformanceViewport::gutter * (black ? .58 : .42) - 4,
                          p.fontMetrics().height()),
                   Qt::AlignCenter,
                   QString::fromUtf8(names[_hoverKey % 12]) + QString::number(_hoverKey / 12 - 1));
    }
    p.restore();
}
void SpectrumPane::paintReferences(QPainter& p, const QRectF& bounds, bool overlay)
{
    if (!_harmonics->isChecked() || !_hasPick)
        return;
    const auto values = _displayControls->values();
    const int count = qBound(1, values.value("harmonicCount", 10).toInt(), 16);
    auto color = QColor(values.value("harmonicColor", "#ffdd88").toString());
    const double opacity = qBound(0., values.value("harmonicOpacity", .85).toDouble(), 1.);
    if (opacity <= 0)
        return;
    p.save();
    auto font = p.font();
    font.setPixelSize(11);
    p.setFont(font);
    struct Guide { int number; double y; QString label; };
    QVector<Guide> guides;
    const qreal left = PerformanceViewport::gutter+7;
    const qreal right = bounds.right()-PerformanceViewport::rightMargin-4;
    const qreal lineHeight = p.fontMetrics().height()+2;
    const qreal top = _beatControls->values().value("visible").toBool() ? 29 : 16;
    const qreal bottom = bounds.bottom()-lineHeight-2;
    for (int harmonic = 1; harmonic <= count; ++harmonic) {
        const double y = yAtPitch(_cursorPitch + 12. * std::log2(harmonic), overlay);
        if (y < 0 || y > bounds.bottom())
            continue;
        const QString label = harmonic == 1 ? tr("1 · 基音") : tr("%1倍").arg(harmonic);
        guides.append(Guide{harmonic, y, label});
        color.setAlphaF(opacity * (harmonic == 1 ? 1. : .8));
        const auto style = harmonic == 1 ? Qt::SolidLine : Qt::DashLine;
        p.setPen(QPen(QColor(0, 0, 0, qRound(190 * opacity)), 3.5, style));
        p.drawLine(QPointF(PerformanceViewport::gutter, y), QPointF(bounds.right(), y));
        p.setPen(QPen(color, harmonic == 1 ? 1.7 : 1.2, style));
        p.drawLine(QPointF(PerformanceViewport::gutter, y), QPointF(bounds.right(), y));
    }
    // Draw labels last. Prioritise the line under the pointer in a dense stack.
    const bool hovering = _hoverKey>=0 && _hoverOnRoll==overlay && _hoverPoint.x()>=left;
    if (hovering) {
        const auto nearer = [this](const Guide& a, const Guide& b) {
            return qAbs(a.y-_hoverPoint.y()) < qAbs(b.y-_hoverPoint.y());
        };
        const auto hit = std::min_element(guides.begin(),guides.end(),nearer);
        if (hit!=guides.end() && qAbs(hit->y-_hoverPoint.y())<=5.)
            std::rotate(guides.begin(),hit,hit+1);
    }
    QVector<QRectF> used;
    p.setRenderHint(QPainter::Antialiasing);
    const auto step = p.fontMetrics().horizontalAdvance(tr("1 · 基音")) + 14.;
    for (const auto& guide : guides) {
        const bool focus = hovering && qAbs(guide.y-_hoverPoint.y())<=5.;
        if (bottom<top || (guide.y<top-3 && !focus)) continue;
        const auto y = qBound(top,guide.y-lineHeight/2,bottom);
        const qreal width = p.fontMetrics().horizontalAdvance(guide.label)+9;
        for (int column=0;column<2;++column) {
            const QRectF badge(left+step*column,y,width,lineHeight);
            if (badge.right()>right || std::any_of(used.cbegin(),used.cend(),[&](const QRectF& b){
                    return b.intersects(badge.adjusted(-2,-2,2,2)); })) continue;
            p.setPen(focus?QPen(QColor("#e2b354")):QPen(Qt::NoPen));
            p.setBrush(QColor(20,24,30,230));
            p.drawRoundedRect(badge,3,3);
            color.setAlphaF(qMin(1.,opacity*1.2));
            p.setPen(color);
            p.drawText(badge,Qt::AlignCenter,guide.label);
            used.append(badge);
            break;
        }
    }
    p.restore();
}
void SpectrumPane::paintMidi(QPainter& p, const QRectF& bounds, bool overlay)
{
    // The overlaid roll already draws MIDI with its own selection and editing targets.
    if (overlay || !_editor->_midiTracks ||
        !_displayControls->values().value("showMidi", true).toBool())
        return;
    const auto notes = _editor->_midiTracks->spectrumNotes(
        _track.value("id").toString(), timeAtX(PerformanceViewport::gutter),
        timeAtX(bounds.right() - PerformanceViewport::rightMargin),
        qMax(0, int(std::floor(_low)) + _transpose->value()),
        qMin(127, int(std::ceil(_high)) + _transpose->value()));
    p.save();
    QSet<quint64> occupied;
    for (const auto& note : notes) {
        const double x = xAtTime(note.from), right = xAtTime(note.until),
                     y = yAtPitch(note.pitch - _transpose->value(), false);
        const double height = qMax(3., _canvas->height() / (_high - _low) * .8);
        const quint64 cell = (quint64(qMax(0, int(x) / 2)) << 8) | note.pitch;
        if (!note.selected && occupied.contains(cell))
            continue;
        occupied.insert(cell);
        auto color = palette().highlight().color();
        color.setAlpha(note.current ? (note.muted ? 120 : 175) : 65);
        p.setBrush(color);
        p.setPen(QPen(note.selected ? palette().highlightedText().color() : color.lighter(150),
                      note.selected ? 2 : 1));
        p.drawRect(QRectF(x, y - height / 2, qMax(2., right - x), height));
    }
    p.restore();
}
bool SpectrumPane::rollEvent(QEvent* event, bool ruler)
{
    if (!isVisible())
        return false;
    if (event->type() == QEvent::Leave || event->type() == QEvent::Hide) {
        clearHover();
        return false;
    }
    const auto tabs = _editor->findChild<QTabBar*>("workflowExpressionTabs");
    const bool active = tabs ? tabs->currentIndex() == 2 : _display->currentIndex() == 1;
    if (!active)
        return false;
    if (!ruler && _display->currentIndex() == 0 && !_path.isEmpty() &&
        (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease)) {
        const auto mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton) {
            if (event->type() == QEvent::MouseButtonPress) {
                _rollSeeking = mouse->modifiers() == Qt::NoModifier && mouse->x() >= PerformanceViewport::gutter
                    && (!_editor->_timingEditor || !_editor->_timingEditor->active())
                    && (!_editor->_midiTracks || !_editor->_midiTracks->active())
                    && (!rollWritingAction() || !rollWritingAction()->isChecked());
                _rollPress = mouse->localPos();
            } else {
                const bool click = _rollSeeking && QLineF(_rollPress,mouse->localPos()).length() < QApplication::startDragDistance();
                _rollSeeking = false;
                if (click) seekFromRoll(mouse->x());
            }
        }
    }
    if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
        const auto key = static_cast<QKeyEvent*>(event);
        if(key->key()==Qt::Key_Home&&key->modifiers()==Qt::NoModifier&&!_path.isEmpty()) {
            event->accept();
            if(event->type()==QEvent::KeyPress&&!key->isAutoRepeat()) {
                const auto start=_clip.isEmpty()?0.:timeAtX(_editor->xForTick(_clip.value("start").toInt(),false));
                seekSource(start);_editor->seek(_clip.isEmpty()?0:_clip.value("start").toInt());viewChanged();
            }
            return true;
        }
        if (key->key() == Qt::Key_Space &&
            (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::ShiftModifier)) {
            event->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
                if (key->modifiers() == Qt::ShiftModifier)
                    tapGrid();
                else if (!_studio || !studioPlayKey())
                    playSource();
            }
            return true;
        }
    }
    if (ruler && event->type() == QEvent::MouseButtonPress) {
        const auto mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() == Qt::LeftButton && mouse->modifiers() == Qt::NoModifier &&
            _editor->_score) {
            seekFromRoll(mouse->x());
            // The same press sets the MIDI take's own start on the shared ruler.
            if (_studio && _editor->_midiTracks && _editor->_midiTracks->active()) return false;
            event->accept();
            return true;
        }
    }
    if (_studio && rollWritingAction()->isChecked() && (!_editor->_midiTracks || !_editor->_midiTracks->active()))
        return false;
    return !ruler && overlayEvent(event);
}
void SpectrumPane::seekFromRoll(double x)
{
    if (!_editor->_score) return;
    const int tick = _editor->tickForX(x,false);
    const double time = _clip.isEmpty() ? _editor->_score->tempomap()->tick2time(tick)*1000. : timeAtX(x);
    seekSource(qMax(0.,time));
    _editor->seek(tick);
    if (_clip.isEmpty() && _display->currentIndex()==0 && (time<_from || time>_from+_span))
        _from=qMax(0.,time-_span*.2);
    viewChanged();
}
void SpectrumPane::paintHoverInfo(QPainter& painter,const QRectF& bounds,bool overlay)
{
    const int mode=_displayControls->values().value("pitchHint",0).toInt();
    if(mode>=2||_hoverKey<0||_hoverOnRoll!=overlay||_hoverPoint.x()<PerformanceViewport::gutter)
        return;
    static const char* names[]={"C","C♯","D","E♭","E","F","F♯","G","A♭","A","B♭","B"};
    const auto note=QString::fromUtf8(names[_hoverKey%12])+QString::number(_hoverKey/12-1);
    const QString text=tr("%1 · %2 Hz · %3%4 音分\n%5 秒")
        .arg(note).arg(_hoverFrequency,0,'f',1).arg(_hoverCents>=0?"+":"")
        .arg(_hoverCents,0,'f',0).arg(_hoverTime/1000.,0,'f',3);
    painter.save();
    const QRect area = bounds.adjusted(PerformanceViewport::gutter+4,4,
                                       -PerformanceViewport::rightMargin-4,-4).toAlignedRect();
    const auto metrics = painter.fontMetrics();
    const int flags = Qt::AlignLeft|Qt::AlignVCenter|Qt::TextWordWrap;
    const int maxWidth = qMin(300,area.width()-16);
    if (maxWidth<40 || area.height()<metrics.height()+6) { painter.restore(); return; }
    const int width = qMin(maxWidth,metrics.boundingRect(QRect(0,0,300,80),flags,text).width()+2);
    const int height = metrics.boundingRect(QRect(0,0,width,160),flags,text).height();
    QRect rect(0,0,width+16,qMin(area.height(),height+10));
    QPoint point = mode==1 ? area.topLeft()+QPoint(4,26) : _hoverPoint.toPoint()+QPoint(14,16);
    if (mode==0 && point.x()+rect.width()>area.right()) point.setX(qRound(_hoverPoint.x())-14-rect.width());
    if (mode==0 && point.y()+rect.height()>area.bottom()) point.setY(qRound(_hoverPoint.y())-12-rect.height());
    rect.moveLeft(qBound(area.left(),point.x(),area.right()-rect.width()+1));
    rect.moveTop(qBound(area.top(),point.y(),area.bottom()-rect.height()+1));
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QColor("#E2B354"));
    painter.setBrush(QColor(24,29,36,235));
    painter.drawRoundedRect(rect,6,6);
    _hoverHintRect=rect.adjusted(-2,-2,2,2);
    painter.setPen(QColor("#E6ECF5"));
    painter.drawText(rect.adjusted(7,3,-7,-3),flags,text);
    painter.restore();
}
bool SpectrumPane::paintRollPlayhead(QPainter& p, QWidget* widget) const
{
    const auto tabs = _editor->findChild<QTabBar*>("workflowExpressionTabs");
    if (!isVisible() || (tabs && tabs->currentIndex() != 2) || _path.isEmpty() ||
        !_editor->_score || (seq && seq->isPlaying() && !sourceInPlayback()))
        return false;
    const auto position=sourceInPlayback()?_lastAudioMs:_cursorMs;
    const double x =
        _clip.isEmpty()
              ? _editor->xForTick(_editor->_score->tempomap()->time2tick(position / 1000.), false)
              : xAtTime(position);
    const auto color = palette().highlight().color();
    p.save();
    p.setPen(QPen(color, 1.5));
    p.drawLine(QPointF(x, 0), QPointF(x, widget->height()));
    if (widget == _editor->_ruler || widget->property("performanceExtraRuler").toBool()) {
        p.setBrush(color);
        QPolygonF triangle;
        triangle << QPointF(x - 3, 0) << QPointF(x + 3, 0) << QPointF(x, 5);
        p.drawPolygon(triangle);
    }
    p.restore();
    return !seq || !seq->isPlaying();
}
} // namespace Ms

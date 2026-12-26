// Copyright (C) 2026 Freddd13 and contributors; GPL version 2, see LICENCE.GPL.
#include "performanceeditor.h"
#ifdef SCRIPT_INTERFACE
#include "miditrackpane.h"
#include "spectrumpane.h"
#endif
#include "mscore/workflow/toolicons.h"
#include "editorsettings.h"
#include "mscore/scoreview.h"
#include "libmscore/select.h"
#include "libmscore/part.h"
#include "libmscore/staff.h"
#include "libmscore/chord.h"
#include "libmscore/beam.h"
#include <QApplication>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include "mscore/workflow/documentsettings.h"
#include <QTableWidget>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
namespace Ms {
// Keep display and canvas keys independent of the temporary gesture filter.
// The application's Escape handler dispatches directly to widgets, so canvas
// keys must be claimed here before that handler moves focus to the score.
class PerformancePeekKeys : public QObject {
      PerformanceEditor* _editor;
   public:
      explicit PerformancePeekKeys(PerformanceEditor* editor):QObject(editor),_editor(editor) { qApp->installEventFilter(this); }
      bool eventFilter(QObject* object,QEvent* event) override {
            if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
                  auto key = static_cast<QKeyEvent*>(event);
                  if (key->modifiers() == Qt::NoModifier && (key->key() == Qt::Key_Escape || key->key() == Qt::Key_Home)
                      && (object == _editor->_canvas || object == _editor->_noteCanvas || object == _editor->_ruler
                          || (object->property("performanceExtraRuler").toBool() && object->parent() == _editor->_noteCanvas->parent())))
                        if (_editor->eventFilter(object, event)) return true;
                  }
#ifdef SCRIPT_INTERFACE
            if (_editor->_spectrum && _editor->_spectrum->peekScoreEvent(object,event)) return true;
#endif
            return _editor->peekKeyEvent(object,event);
            }
      };
void PerformanceEditor::setupUsabilityControls()
      {
      DocumentSettings settings;
      _dragSensitivity=settings.value("performanceEditor/dragSensitivity",1.).toDouble();
      if(!std::isfinite(_dragSensitivity)||_dragSensitivity<.25||_dragSensitivity>4)_dragSensitivity=1;
      _keyboardMode=qBound(0,settings.value("performanceEditor/keyboardMode",1).toInt(),2);
      _peekKey=QKeySequence(settings.value("performanceEditor/peekKey","Ctrl+Alt+V").toString())[0];
      _peekReleaseMs=qBound(0,settings.value("performanceEditor/peekReleaseMs",0).toInt(),10000);
      _peekReleaseTimer.setSingleShot(true);
      connect(&_peekReleaseTimer,&QTimer::timeout,this,[this]{
            _peekHeld=false;invalidateOverlay();updateSurfaces();syncOverlayTracking();if(_view)_view->update();
            });
      new PerformancePeekKeys(this);
      connect(&_wheelFeedbackTimer,&QTimer::timeout,this,[this]{
            // Hold the unchanged badge without repainting, then fade it out.
            _wheelFeedbackTicks = _wheelFeedbackTicks ? _wheelFeedbackTicks + 1 : 23;
            _wheelFeedbackTimer.setInterval(30);
            if(_wheelFeedbackTicks>=30){_wheelFeedbackTimer.stop();}
            if(_wheelFeedbackSurface){auto damage=wheelBadge(_wheelFeedbackSurface).adjusted(-3,-3,3,3);if(_wheelFeedbackSurface==_view)damage=damage.united(_view->matrix().mapRect(_wheelFeedbackHead).adjusted(-6,-6,6,6));_wheelFeedbackSurface->update(damage.toAlignedRect());}
            });
      auto add=[this](QWidget* w){_topRow->addWidget(w);};
      auto filters=new QToolButton(this); filters->setText(tr("谱表／声部")); filters->setObjectName("performanceTrackFilter");
      filters->setToolTip(tr("一张表选择可编辑的谱表和声部；编辑器、谱行带、音旁手柄同步使用。"));
      connect(filters,&QToolButton::clicked,this,&PerformanceEditor::showTrackFilter); add(filters);
      auto keyMode=new QComboBox(this); keyMode->setObjectName("performanceKeyboardMode");
      keyMode->addItems({tr("完整键盘"),tr("淡化无关音高"),tr("只显示相关音高")}); keyMode->setCurrentIndex(_keyboardMode);
      keyMode->setToolTip(tr("相关音高来自当前筛选允许显示的音符；收起音高时网格和选音一起调整。"));
      connect(keyMode,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int mode){finishWheel();cancelGesture();_keyboardMode=mode;DocumentSettings().setValue("performanceEditor/keyboardMode",mode);rebuildPitchRows();centerPitch(false,true);invalidateVisual();}); add(keyMode);
      auto actual=new QCheckBox(tr("显示力度参考线"),this);actual->setObjectName("performanceActualVelocity");
      actual->setToolTip(tr("MIDI力度视图中，虚线显示各谱表由力度记号给出的力度。显示方式由上方的MIDI力度／相对%选择；音符继续按原来的相对或固定方式保存。"));
      connect(actual,&QCheckBox::toggled,this,[this](bool on){finishWheel();cancelGesture();_relativeActual=on;_visibleScoreRect=QRect();_number->setSuffix(rangeKind()==1?" %":QString());_number->setRange(rangeKind()==1?NoteVelocity::minOffset:1,rangeKind()==1?NoteVelocity::maxOffset:127);invalidateVisual();invalidateOverlay();updateSelection();});add(actual);
      actual->setChecked(settings.value("performanceEditor/markVelocityLines",true).toBool());
      connect(actual,&QCheckBox::toggled,this,[this](bool on){DocumentSettings().setValue(_comparisonGuides?"performanceEditor/comparisonVelocityLines":"performanceEditor/markVelocityLines",on);});
      auto arrangement=new QComboBox(this);arrangement->setObjectName("performanceVelocityArrangement");arrangement->addItems({tr("力度同图"),tr("按谱表分区")});arrangement->setCurrentIndex(qBound(0,settings.value("performanceEditor/velocityArrangement",0).toInt(),1));_velocityArrangement=arrangement->currentIndex();
      connect(arrangement,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int i){finishWheel();cancelGesture();_velocityArrangement=i;DocumentSettings().setValue("performanceEditor/velocityArrangement",i);invalidateVisual();});add(arrangement);
      auto together=new QComboBox(this);together->setObjectName("performanceGroupVelocity");together->addItems({tr("一起增减百分比"),tr("相同MIDI差值")});_groupRelative=settings.value("performanceEditor/groupRelative",true).toBool();together->setCurrentIndex(_groupRelative?0:1);
      together->setToolTip(tr("百分比方式分别按各音的力度参考线换算；例如80和40同时增加10%，得到88和44。"));
      connect(together,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int i){finishWheel();cancelGesture();_groupRelative=i==0;DocumentSettings().setValue("performanceEditor/groupRelative",_groupRelative);});add(together);
      connect(_parameter,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[actual,arrangement,together,filters](int i){
            actual->setVisible(i==0);
            const bool details=i==0 && !filters->isHidden();
            arrangement->setVisible(details);
            together->setVisible(details);
            });
      auto sensitivity=new QComboBox(this);sensitivity->setObjectName("performanceDragSensitivity");
      const QList<double> factors{.25,.5,1,2,4};for(double factor:factors)sensitivity->addItem(tr("拖动 %1 倍").arg(factor),factor);
      sensitivity->setCurrentIndex(qMax(0,sensitivity->findData(_dragSensitivity)));
      sensitivity->setToolTip(tr("只改变鼠标上下拖动调整力度的速度；不改变滚轮步长或显示缩放。"));
      connect(sensitivity,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this,sensitivity](int i){finishWheel();cancelGesture();_dragSensitivity=sensitivity->itemData(i).toDouble();DocumentSettings().setValue("performanceEditor/dragSensitivity",_dragSensitivity);});add(sensitivity);
      auto tools=new QWidget(this);tools->setObjectName("performanceDrawModes");auto bar=new QGridLayout(tools);bar->setContentsMargins(0,0,0,0);bar->setSpacing(1);
      const QStringList labels{tr("选择"),tr("铅笔"),tr("直线")};
      for(int i=0;i<3;++i){auto button=new QToolButton(tools);button->setText(labels[i]);
            setComponentToolIcon(button,QStringList{"select","pencil","line"}[i]);
            button->setCheckable(true);button->setAutoExclusive(true);button->setChecked(i==_tool->currentIndex());button->setObjectName(QString("performanceDrawTool%1").arg(i));
            button->setToolTip(i==0?tr("拖动已选音；速度模式下点按添加速度节点。"):(i==1?tr("拖过一段力度柱进行绘制；有选音时只改选音，没有选音时只改筛选允许的音。松开后可一次撤销。速度模式绘制速度。") : tr("从起点到终点画一条直线，调整经过的力度或速度。")));
            connect(button,&QToolButton::clicked,this,[this,i]{_tool->setCurrentIndex(i);});
            connect(_tool,QOverload<int>::of(&QComboBox::currentIndexChanged),button,[button,i](int index){button->setChecked(index==i);});
            connect(_parameter,QOverload<int>::of(&QComboBox::currentIndexChanged),button,[button,i](int index){
                  button->setEnabled(index!=2);
                  button->setChecked(i==0);
                  if (i==0) button->setText(index==1 ? tr("节点") : tr("选择"));
                  });bar->addWidget(button,0,i);}
      tools->setVisible(_parameter->currentIndex()!=2);
      connect(_parameter,QOverload<int>::of(&QComboBox::currentIndexChanged),tools,[tools](int i){tools->setVisible(i!=2);});
      sensitivity->setVisible(_parameter->currentIndex()==0);
      connect(_parameter,QOverload<int>::of(&QComboBox::currentIndexChanged),sensitivity,[sensitivity](int i){sensitivity->setVisible(i==0);});
      add(tools);
      auto operations=new QToolButton(this);operations->setText(tr("操作设置…"));operations->setObjectName("performanceOperationSettings");setComponentToolIcon(operations,"settings");
      connect(operations,&QToolButton::clicked,this,[this]{showPerformanceSettings(_score,this,[this]{
            const auto key=QKeySequence(DocumentSettings().value("performanceEditor/peekKey").toString());
            _peekKey=key.isEmpty()?0:key[0];
            _peekReleaseMs=qBound(0,DocumentSettings().value("performanceEditor/peekReleaseMs",0).toInt(),10000);
            });});add(operations);
      _wheelButton->setToolTip(tr("开启后指向音符滚轮调力度。Alt+Shift+滚轮临时选择视口内最近的音并细调 1；本次滚动中固定目标。普通 Shift 粗调 8，Ctrl 仍缩放。停转 300 ms 后写入，Esc 取消。"));
      _axis->setToolTip(tr("MIDI 力度：显示最终力度；相对 %：在力度记号和渐强渐弱给出的力度上增减百分比。切换显示不会转换音符的保存方式。"));
      }
void PerformanceEditor::quickFilter(int mode)
      {
      if(!_score)return; finishWheel();cancelGesture();
      QSet<int> tracks,staves;for(auto note:_score->selection().noteList()){tracks.insert(note->track());staves.insert(note->staffIdx());}
      if(mode&&tracks.isEmpty()){status(tr("请先在谱面选择一个音。"));return;}
      _disabledTracks.clear();_excludedStaves.clear();_voiceMask=15;
      {QSignalBlocker a(_voice),b(_scope);_voice->setCurrentIndex(0);_scope->setCurrentIndex(2);}
      for(int track=0;track<_score->nstaves()*VOICES;++track)if(mode==1?!tracks.contains(track):(mode==2&&!staves.contains(track/VOICES)))_disabledTracks.insert(track);
      rebuildFilter();invalidateVisual();invalidateOverlay();
      }
void PerformanceEditor::showTrackFilter()
      {
      if(!_score){status(tr("请先打开乐谱。"));return;}
      QDialog dialog(this);dialog.setWindowTitle(tr("选择谱表和声部"));dialog.resize(500,360);auto layout=new QVBoxLayout(&dialog);
      auto message=new QLabel(tr("勾选的音可以编辑。未勾选的音可隐藏或淡化为参考，原来在谱面选中的音仍保留选择。跨谱表音按所属谱表筛选。"));message->setWordWrap(true);layout->addWidget(message);
      auto table=new QTableWidget(_score->nstaves(),4);table->setObjectName("performanceTrackTable");table->setHorizontalHeaderLabels({tr("声部 1"),tr("声部 2"),tr("声部 3"),tr("声部 4")});table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
      for(int staff=0;staff<_score->nstaves();++staff){table->setVerticalHeaderItem(staff,new QTableWidgetItem(tr("%1 · %2").arg(staff+1).arg(_score->staff(staff)->part()->partName())));
            for(int v=0;v<4;++v){auto item=new QTableWidgetItem;item->setFlags(Qt::ItemIsEnabled|Qt::ItemIsUserCheckable);bool enabled=staffEnabled(staff*VOICES)&&!_disabledTracks.contains(staff*VOICES+v)&&(_voiceMask&(1<<v))&&(!_voice->currentIndex()||v==_voice->currentIndex()-1);
                  const bool scope=_scope->currentIndex()==2||(_scope->currentIndex()==1?staff==_contextTrack/VOICES:_score->staff(staff)->part()==_score->staff(_contextTrack/VOICES)->part());item->setCheckState(enabled&&scope?Qt::Checked:Qt::Unchecked);table->setItem(staff,v,item);}}
      layout->addWidget(table,1);
      auto quick=new QGridLayout;const QStringList choices{tr("全部"),tr("只看选音所在声部"),tr("只看选中谱表")};
      for(int mode=0;mode<3;++mode){auto button=new QPushButton(choices[mode]);button->setObjectName(QString("performanceFilterQuick%1").arg(mode));quick->addWidget(button,0,mode);
            connect(button,&QPushButton::clicked,&dialog,[this,table,mode]{QSet<int> tracks,staves;for(auto note:_score->selection().noteList()){tracks.insert(note->track());staves.insert(note->staffIdx());}if(mode&&tracks.isEmpty())return;
                  for(int staff=0;staff<table->rowCount();++staff)for(int v=0;v<4;++v)table->item(staff,v)->setCheckState(!mode||(mode==1?tracks.contains(staff*VOICES+v):staves.contains(staff))?Qt::Checked:Qt::Unchecked);});}layout->addLayout(quick);
      auto ghost=new QCheckBox(tr("淡化其它音符为参考（取消勾选则隐藏）"));ghost->setChecked(_ghostVoices);layout->addWidget(ghost);
      auto box=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);layout->addWidget(box);connect(box,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(box,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
      if(dialog.exec()!=QDialog::Accepted)return;
      quickFilter(0);for(int staff=0;staff<table->rowCount();++staff)for(int v=0;v<4;++v)if(table->item(staff,v)->checkState()!=Qt::Checked)_disabledTracks.insert(staff*VOICES+v);
      _ghostVoices=ghost->isChecked();rebuildFilter();invalidateVisual();invalidateOverlay();
      if(std::any_of(_notes.cbegin(),_notes.cend(),[](const NoteInfo& n){return n.selected&&!n.enabled;}))status(tr("部分选音已被筛掉，因此不会修改。点击‘谱表／声部’→‘只看选音所在声部’即可显示。"));
      }
void PerformanceEditor::rebuildPitchRows()
      {
      _usedPitches.clear();for(const auto& n:_notes)if(n.enabled)_usedPitches.insert(n.pitch);
#ifdef SCRIPT_INTERFACE
      if(_midiTracks)_usedPitches.unite(_midiTracks->visiblePitches());
#endif
      const auto old=_viewport.pitchRows;_viewport.pitchRows.clear();if(_keyboardMode==2){for(int p:_usedPitches)_viewport.pitchRows.append(p);std::sort(_viewport.pitchRows.begin(),_viewport.pitchRows.end());}
      if(old!=_viewport.pitchRows)invalidateVisual();
      }
int PerformanceEditor::keyboardPitch(QPointF point) const
      {
      if(_viewport.pitchRows.isEmpty())return PerformanceKeyboard::pitchAt(point,_viewport.topPitch,_viewport.rowHeight,PerformanceViewport::gutter);
      double row=std::ceil(_viewport.pitchIndex(_viewport.topPitch)-point.y()/_viewport.rowHeight);if(row<0||row>_viewport.rowMaximum())return -1;
      int pitch=qRound(_viewport.pitchAtIndex(row));if(PerformanceKeyboard::isBlack(pitch)&&point.x()>PerformanceViewport::gutter*.58)return -1;return pitch;
      }
void PerformanceEditor::rebuildVisibleScoreNotes()
      {
      if(!_view||!_score||_dirty||_geometryDirty)return;
      auto matrix=_view->matrix();if(_visibleScoreMatrix==matrix&&_visibleScoreRect==_view->rect()&&_visibleScoreState==_state)return;
      _visibleScoreNotes.clear();_visibleScoreInk.clear();_visibleScoreMatrix=matrix;_visibleScoreRect=_view->rect();_visibleScoreState=_state;
      ++_visibleScoreRevision;
      bool invertible=false;const auto logicalViewport=matrix.inverted(&invertible).mapRect(QRectF(_view->rect()));if(!invertible)return;
      // Layout already cached every head's bounds. Pointer operations must not
      // walk native parent objects across the whole score again.
      for(auto& row:_scoreNoteRows) {
            if(!logicalViewport.intersects(row.bounds))continue;
            if(!row.inkReady) {
                  QSet<const Chord*> chords;QSet<const Beam*> beams;
                  for(int i:row.indices) {
                        const auto chord=_notes[i].note->chord();if(chords.contains(chord))continue;chords.insert(chord);
                        for(const auto& shape:chord->shape())if(!shape.isEmpty())row.ink.append(shape.translated(chord->canvasPos()));
                        if(auto beam=chord->beam())if(!beams.contains(beam)){beams.insert(beam);row.ink.append(beam->canvasBoundingRect());}
                        }
                  row.inkReady=true;
                  }
            for(const auto& ink:row.ink)if(logicalViewport.intersects(ink))_visibleScoreInk.append(matrix.mapRect(ink).adjusted(-1,-1,1,1));
            for(int i:row.indices) {const auto& note=_notes[i];if(!noteEditable(note)||!logicalViewport.intersects(note.bounds))continue;
                  QRectF bounds=matrix.mapRect(note.bounds);if(_view->rect().intersects(bounds.toAlignedRect()))_visibleScoreNotes.append({i,bounds});}
            }
      }
bool PerformanceEditor::peekKeyEvent(QObject* object,QEvent* event)
      {
      if(event->type()==QEvent::ApplicationDeactivate){_peekReleaseTimer.stop();if(_peekHeld){_peekHeld=false;invalidateOverlay();updateSurfaces();syncOverlayTracking();}return false;}
      if(event->type()!=QEvent::KeyPress&&event->type()!=QEvent::KeyRelease&&event->type()!=QEvent::ShortcutOverride)return false;
      auto key=static_cast<QKeyEvent*>(event);if(!_peekKey)return false;
      const int mainKey=_peekKey&~int(Qt::KeyboardModifierMask);
      const int required=_peekKey&int(Qt::KeyboardModifierMask);
      const bool bindingKey=key->key()==mainKey
            ||(key->key()==Qt::Key_Control&&(required&Qt::ControlModifier))
            ||(key->key()==Qt::Key_Alt&&(required&Qt::AltModifier))
            ||(key->key()==Qt::Key_Meta&&(required&Qt::MetaModifier))
            ||(key->key()==Qt::Key_Shift&&(required&Qt::ShiftModifier));
      // Windows/Qt can send a synthetic release between repeated presses.
      // Only the physical release ends the held display.
      if(_peekHeld&&key->isAutoRepeat()&&(bindingKey||key->key()==Qt::Key_Shift)){event->accept();return true;}
      if(_peekHeld&&event->type()==QEvent::KeyRelease&&bindingKey){
            if(_peekReleaseMs)_peekReleaseTimer.start(_peekReleaseMs);
            else {_peekHeld=false;invalidateOverlay();updateSurfaces();syncOverlayTracking();if(_view)_view->update();}
            event->accept();return true;}
      if(_peekHeld&&key->key()==Qt::Key_Shift&&event->type()!=QEvent::ShortcutOverride){_peekAll=event->type()==QEvent::KeyPress;invalidateOverlay();updateSurfaces();if(_view)_view->update();event->accept();return true;}
      auto widget=qobject_cast<QWidget*>(object);
      const auto ownsArea = [widget](QWidget* canvas) {
            auto area = canvas ? canvas->parentWidget() : nullptr;
            return area && (area == widget || area->isAncestorOf(widget));
            };
      if(!widget||(!(widget==_view)&&!isAncestorOf(widget)&&!ownsArea(_noteCanvas)&&!ownsArea(_canvas))||!_score||!_view||_view->noteEntryMode()||_view->editMode()||_view->fotoMode())return false;
      if(qobject_cast<QLineEdit*>(widget)||qobject_cast<QAbstractSpinBox*>(widget)||qobject_cast<QTextEdit*>(widget)||qobject_cast<QPlainTextEdit*>(widget))return false;
      if(key->key()!=mainKey||(int(key->modifiers())&required)!=required||(int(key->modifiers())&~int(Qt::ShiftModifier))!=(required&~int(Qt::ShiftModifier)))return false;
      if(event->type()==QEvent::KeyRelease)return false;
      event->accept();if(event->type()==QEvent::KeyPress&&!key->isAutoRepeat()){
            _peekReleaseTimer.stop();
            _peekHeld=true;_peekAll=bool(key->modifiers()&Qt::ShiftModifier);_overlayPointer=_view->mapFromGlobal(QCursor::pos());
            if(_dirty)refresh();syncOverlayTracking();updateSurfaces();_view->update();}return true;
      }
void PerformanceEditor::paintOriginalVelocity(QPainter& painter, const QRectF& rect, bool onScore)
      {
      if (onScore) { renderOriginalVelocity(painter, rect, true); return; }
      // Cursor/playing-note damage changes many times between two edits. The
      // reference curves and their labels only change with the editor view.
      const auto ratio = _canvas->devicePixelRatioF();
      const QSize size = _canvas->size() * ratio;
      if (_velocityReferenceImage.size() != size || _velocityReferenceImage.devicePixelRatioF() != ratio
            || _velocityReferenceRevision != _visualRevision || _velocityReferenceFont != painter.font()) {
            _velocityReferenceImage = QPixmap(size); _velocityReferenceImage.setDevicePixelRatio(ratio);
            _velocityReferenceImage.fill(Qt::transparent);
            QPainter cached(&_velocityReferenceImage); cached.setFont(painter.font()); cached.setRenderHints(painter.renderHints());
            renderOriginalVelocity(cached, rect, false);
            _velocityReferenceRevision = _visualRevision; _velocityReferenceFont = painter.font();
            }
      painter.drawPixmap(0, 0, _velocityReferenceImage);
      }
void PerformanceEditor::renderOriginalVelocity(QPainter& painter, const QRectF& rect, bool onScore)
      {
      if (rangeKind() != 0 || _velocityReferences.isEmpty()) return;
      const int from = qBound(0, tickForX(rect.left(), onScore), _endTick);
      const int until = qBound(from, tickForX(rect.right(), onScore), _endTick);
      if (from >= until) return;
      struct Tag {
            int tick, value;
            QRectF lane;
            QPointF at;
            QString mark;
            QStringList staves;
            QColor color;
            bool enabled;
      };
      QVector<Tag> tags;
      QHash<QString,int> groups;
      for (int staff : _velocityStaves) {
            const int index = _velocityStaffNote.value(staff, -1);
            if (index < 0 || staff >= _velocityReferences.size()) continue;
            const auto& note = _notes[index];
            const auto lane = velocityLane(index, rect, onScore);
            if (lane.isEmpty()) continue;
            auto& reference = _velocityReferences[staff];
            QSet<int> boundaries{from, until};
            for (const auto& change : reference.values.changesInRange(Fraction::fromTicks(from), Fraction::fromTicks(until))) {
                  boundaries.insert(qBound(from, change.first.ticks(), until));
                  boundaries.insert(qBound(from, change.second.ticks(), until));
                  }
            for (auto mark = reference.names.lowerBound(from); mark != reference.names.cend() && mark.key() < until; ++mark)
                  boundaries.insert(mark.key());
            auto ticks = boundaries.values();
            std::sort(ticks.begin(), ticks.end());
            QColor color = _appearance.staves[staff % 8];
            if (!note.enabled) color.setAlpha(45);
            QPolygonF points;
            auto append = [&](double x, int tick) {
                  points.append(QPointF(x, yForValue(reference.values.val(Fraction::fromTicks(tick)), lane, onScore)));
                  };
            append(xForTick(from, onScore), from);
            for (int part = 1; part < ticks.size(); ++part) {
                  const int begin = ticks[part - 1], end = ticks[part];
                  const double left = xForTick(begin, onScore), right = xForTick(end, onScore);
                  const int beginValue = reference.values.val(Fraction::fromTicks(begin));
                  const int endValue = reference.values.val(Fraction::fromTicks(qMax(begin, end - 1)));
                  // Constant stretches use two points. Curves are sampled only
                  // across the visible width, irrespective of score length.
                  if (beginValue != endValue)
                        for (double x = left + 6; x < right; x += 6)
                              append(x, qBound(begin, tickForX(x, onScore), end - 1));
                  append(right, qMax(begin, end - 1));
                  append(right, end);
                  }
            painter.setPen(QPen(color, 1, Qt::DashLine));
            painter.drawPolyline(points);
            QSet<QString> labelled;
            for (int tick : ticks) {
                  if (tick >= until) continue;
                  const int value = reference.values.val(Fraction::fromTicks(tick));
                  auto nameAt = reference.names.upperBound(tick);
                  const QString name = nameAt == reference.names.cbegin() ? tr("默认") : (--nameAt).value();
                  const QString identity = name + QLatin1Char(':') + QString::number(value);
                  if (labelled.contains(identity)) continue;
                  const QPointF point(xForTick(tick, onScore), yForValue(value, lane, onScore));
                  const auto id = QString::number(tick) + "/" + identity + "/" + QString::number(lane.top())
                              + (note.enabled ? "/on" : "/off");
                  if (!groups.contains(id)) {
                        groups.insert(id,tags.size());
                        const QColor ink = onScore ? color.darker(160) : QColor(staff%2 ? "#E2CFA8" : "#CBE0F2");
                        tags.append({tick,value,lane,point,name,{},ink,note.enabled});
                        }
                  tags[groups.value(id)].staves.append(QString::number(staff+1));
                  labelled.insert(identity);
                  }
            }
      if (tags.isEmpty()) return;

      // Reserve a narrow vertical strip for each visible stem and its largest
      // selection ring. The cached reference layer is independent of selection.
      QVector<QRectF> slotsByX;
      const auto first = std::lower_bound(_notes.cbegin(), _notes.cend(), from,
            [](const NoteInfo& n, int t) { return n.tick < t; });
      auto reserveHandle = [&](int i) {
            const auto& n = _notes[i];
            if (!n.inScope || (!n.enabled && !_ghostVoices) || !hasNoteValue(n)) return;
            const auto lane = velocityLane(i,rect,onScore);
            const double x = xForNote(i,onScore);
            if (lane.isEmpty() || x < lane.left()-7 || x > lane.right()+7) return;
            const auto y = velocityY(i,rect,onScore);
            slotsByX.append(QRectF(x-7, y-8, 14, qMax(16.,lane.bottom()-y+8)).intersected(lane));
      };
      if (onScore) {
            for (int i : _systemIndices) reserveHandle(i);
            std::sort(slotsByX.begin(), slotsByX.end(), [](const QRectF& a, const QRectF& b) {return a.left()<b.left();});
            }
      else {
            for (auto it = first; it != _notes.cend() && it->tick <= until; ++it)
                  reserveHandle(int(it-_notes.cbegin()));
            }
      QVector<QRectF> labels;
      painter.save();
      painter.setRenderHint(QPainter::Antialiasing);
      for (const auto& tag : tags) {
            const QString text = tr("谱表 %1 · %2 %3").arg(tag.staves.join("/"),tag.mark).arg(tag.value);
            const double width = painter.fontMetrics().horizontalAdvance(text)+12;
            const double height = painter.fontMetrics().height()+3;
            const auto lane=tag.lane.adjusted(1,1,-1,-1);
            if (lane.width()<width || lane.height()<height) continue;
            QRectF box;
            for (int shift=0; shift<4 && box.isEmpty(); ++shift) {
                  const double left=qBound(lane.left(),tag.at.x()+4+shift*(width+4),lane.right()-width);
                  double bottom=qMin(lane.bottom(),tag.at.y()-5);
                  auto it=std::lower_bound(slotsByX.cbegin(),slotsByX.cend(),left,
                        [](const QRectF& handle,double pos){return handle.right()<pos;});
                  for (;it!=slotsByX.cend() && it->left()<=left+width;++it)
                        if (it->intersects(lane)) bottom=qMin(bottom,it->top()-2);
                  QRectF candidate(left,bottom-height,width,height);
                  for (const auto& used: labels)
                        if (used.intersects(candidate)) candidate.moveBottom(used.top()-3);
                  if (lane.contains(candidate) && std::none_of(labels.cbegin(),labels.cend(),
                        [&](const QRectF& used){return used.intersects(candidate);})) box=candidate;
                  }
            if (box.isEmpty()) continue;
            labels.append(box);
            painter.setOpacity(tag.enabled ? 1. : .55);
            painter.setPen(QPen(QColor(145,165,185,64),1));
            painter.setBrush(onScore ? QColor(246,247,244,239) : QColor(24,28,34,217));
            painter.drawRoundedRect(box,3,3);
            painter.setPen(tag.color);
            painter.drawText(box,Qt::AlignCenter,text);
            }
      painter.restore();
      }
void PerformanceEditor::rebuildScoreNoteRows()
      {
      _scoreNoteRows.clear();_visibleScoreRect=QRect();QHash<System*,int> rows;
      for(int i=0;i<_notes.size();++i){const auto& n=_notes[i];if(n.bounds.isEmpty())continue;
            int row=rows.value(n.system,-1);if(row<0){row=_scoreNoteRows.size();rows.insert(n.system,row);_scoreNoteRows.append({{}, {}, {}, false});}
            auto& r=_scoreNoteRows[row];r.bounds=r.bounds.united(n.bounds);r.indices.append(i);}
      }
QRectF PerformanceEditor::velocityLane(int index,const QRectF& rect,bool onScore) const
      {
      if(onScore || _velocityArrangement==0 || _parameter->currentIndex()!=0)return rect;
      if(index<0 || index>=_notes.size())return {};
      const int staff=_notes[index].track/VOICES;const int row=_velocityStaves.indexOf(staff);if(row<0)return {};
      int expanded=0;for(int s:_velocityStaves)if(!_collapsedVelocityStaves.contains(s))++expanded;
      const double header=17.,body=qMax(12.,(rect.height()-header*_velocityStaves.size())/qMax(1,expanded));double top=rect.top();
      for(int s:_velocityStaves){const bool closed=_collapsedVelocityStaves.contains(s);if(s==staff)return closed?QRectF():QRectF(rect.left(),top+header,rect.width(),body);top+=header+(closed?0:body);}
      return {};
      }
double PerformanceEditor::velocityY(int index,const QRectF& rect,bool onScore) const
      {const auto lane=velocityLane(index,rect,onScore);return lane.isEmpty()?-1e6:yForValue(noteValue(index),lane,onScore);}
bool PerformanceEditor::velocityHeaderClick(QPointF point)
      {
      if(_parameter->currentIndex()!=0 || !_velocityArrangement)return false;
      const auto rect=laneRect();int expanded=0;for(int s:_velocityStaves)if(!_collapsedVelocityStaves.contains(s))++expanded;
      const double body=qMax(12.,(rect.height()-17*_velocityStaves.size())/qMax(1,expanded));double top=rect.top();
      for(int s:_velocityStaves){if(point.y()>=top&&point.y()<top+17){finishWheel();cancelGesture();if(_collapsedVelocityStaves.contains(s))_collapsedVelocityStaves.remove(s);else _collapsedVelocityStaves.insert(s);invalidateVisual();return true;}top+=17+(_collapsedVelocityStaves.contains(s)?0:body);}
      return false;
      }
void PerformanceEditor::paintVelocityHeaders(QPainter& painter,const QRectF& rect)
      {
      if(_parameter->currentIndex()!=0 || !_velocityArrangement)return;
      int expanded=0;for(int s:_velocityStaves)if(!_collapsedVelocityStaves.contains(s))++expanded;
      const double body=qMax(12.,(rect.height()-17*_velocityStaves.size())/qMax(1,expanded));double top=rect.top();
      for(int s:_velocityStaves){const bool closed=_collapsedVelocityStaves.contains(s);painter.fillRect(QRectF(rect.left(),top,rect.width(),17),_appearance.colors[PerformanceAppearance::NaturalRow]);painter.setPen(_appearance.colors[PerformanceAppearance::Text]);
            painter.drawText(QRectF(rect.left()+4,top,rect.width()-8,17),Qt::AlignVCenter,(closed?QString::fromUtf8("▸ "):QString::fromUtf8("▾ "))+tr("谱表 %1 · 参考线／谱中力度").arg(s+1));top+=17+(closed?0:body);}
      }

}

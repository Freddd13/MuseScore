//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  Copyright (C) 2012 Werner Schweer
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENSE.GPL
//=============================================================================

#include "inspectorTrill.h"
#include "envelopeinspector.h"
#include "libmscore/trill.h"

#include "libmscore/accidental.h"
#include "libmscore/chord.h"
#include "libmscore/score.h"
#include "libmscore/segment.h"
#include <QSpinBox>

namespace Ms {

namespace {
QString pitchLabel(int pitch)
      {
      static const char* names[] = {"C","C♯","D","E♭","E","F","F♯","G","A♭","A","B♭","B"};
      return QString::fromUtf8(names[pitch%12]) + QString::number(pitch/12-1);
      }

class TrillPlaybackPanel final : public QWidget {
      Inspector* inspector;
      QComboBox *voice, *source, *target, *start, *shape, *destination;
      QSpinBox *rate, *interval;
      QLabel *detail;
      bool reading = false;
      Trill* current() const {
            auto e = inspector->element();
            if (!e) return nullptr;
            e = envelopeInspectorOwner(e);
            return e && e->isTrill() ? toTrill(e) : nullptr;
            }
      void change(QWidget* control) {
            auto t = current();
            if (reading || !t) return;
            auto p = t->performance();
            if (!control) p = Trill::Performance();
            else if (control == voice) p.voice = voice->currentIndex()-1;
            else if (control == source) {
                  p.source = qMin(2, source->currentIndex());
                  if (p.source == 2) p.pitch = source->currentData().toInt();
                  }
            else if (control == target) p.target = target->currentIndex();
            else if (control == start) p.auxiliaryFirst = start->currentIndex() == 1;
            else if (control == shape) p.slope = shape->currentIndex() - 1;
            else if (control == interval) p.interval = interval->value();
            else if (control == destination) p.auxiliary = destination->currentIndex();
            else if (control == rate) p.rate = rate->value();
            if (p.text() == t->performance().text()) return;
            auto score = t->score();
            score->startCmd();
            t->changePerformance(p);
            score->endCmd();
            sync();
            mscore->endCmd();
            }
   public:
      TrillPlaybackPanel(QWidget* parent, Inspector* owner) : QWidget(parent), inspector(owner) {
            setObjectName("trillPlaybackPanel");
            auto grid = new QGridLayout(this);
            grid->setContentsMargins(0,4,0,4);
            grid->setColumnStretch(1,1);
            grid->setColumnMinimumWidth(0,fontMetrics().horizontalAdvance(tr("装饰音记号样式:")));
            auto field = [&](int row, const QString& label, const QString& name, const QStringList& items) {
                  auto box = new QComboBox(this);
                  box->setObjectName(name);
                  box->addItems(items);
                  box->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                  grid->addWidget(new QLabel(label,this),row,0);
                  grid->addWidget(box,row,1,1,2);
                  connect(box,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this,box]{ change(box); });
                  return box;
                  };
            voice = field(0,tr("作用声部"),"trillVoice",{tr("跟随记号"),tr("声部 1"),tr("声部 2"),tr("声部 3"),tr("声部 4")});
            source = field(1,tr("颤哪个音"),"trillSource",{});
            target = field(2,tr("辅助音"),"trillTarget",{tr("上方二度 · 按谱"),tr("上方半音"),tr("上方全音"),tr("下方二度 · 按谱"),tr("自定半音数"),tr("指定音高")});
            interval = new QSpinBox(this);
            interval->setObjectName("trillInterval");
            interval->setRange(-24,24);
            interval->setSuffix(tr(" 半音"));
            grid->addWidget(interval,3,1,1,2);
            destination = new QComboBox(this);
            destination->setObjectName("trillAuxiliary");
            for (int i=0; i<128; ++i) destination->addItem(pitchLabel(i));
            grid->addWidget(destination,3,1,1,2);
            connect(destination,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{ change(destination); });
            start = field(4,tr("从哪起"),"trillFirst",{tr("主音"),tr("辅助音")});
            rate = new QSpinBox(this);
            rate->setObjectName("trillRate");
            rate->setRange(0,32);
            rate->setSpecialValueText(tr("随谱速"));
            rate->setSuffix(tr(" 音/秒"));
            for (auto box : {interval,rate}) {
                  box->setKeyboardTracking(false);
                  connect(box,QOverload<int>::of(&QSpinBox::valueChanged),this,[this,box]{change(box);});
                  }
            grid->addWidget(new QLabel(tr("密度"),this),5,0);
            grid->addWidget(rate,5,1);
            auto reset = new QToolButton(this);
            reset->setText(tr("还原"));
            reset->setToolTip(tr("还原颤音演奏设置，保留逐次力度"));
            grid->addWidget(reset,5,2);
            connect(reset,&QToolButton::clicked,this,[this]{change(nullptr);});
            shape = field(6,tr("走势"),"trillShape",{tr("渐慢"),tr("均匀"),tr("渐快")});
            detail = new QLabel(this);
            detail->setWordWrap(true);
            detail->setObjectName("trillSoundingNotes");
            grid->addWidget(detail,7,0,1,3);
            }
      void sync() {
            auto t = current();
            if (!t) return;
            reading = true;
            setEnabled(inspector->el()->size()==1);
            const auto& p = t->performance();
            voice->setItemText(0,tr("跟随记号 · 声部 %1").arg(t->voice()+1));
            voice->setCurrentIndex(p.voice+1);
            source->clear();
            source->addItems({tr("最高音"),tr("最低音")});
            auto seg = t->score()->tick2segment(t->tick(),false,SegmentType::ChordRest);
            auto e = seg ? seg->element(t->playbackTrack()) : nullptr;
            if (e && e->isChord())
                  for (auto n : toChord(e)->notes())
                        source->addItem(pitchLabel(n->pitch()),n->pitch());
            if (p.source==2 && source->findData(p.pitch)<0)
                  source->addItem(pitchLabel(p.pitch)+tr(" · 起点无此音"),p.pitch);
            source->setCurrentIndex(p.source==2 ? source->findData(p.pitch) : p.source);
            target->setCurrentIndex(p.target);
            interval->setVisible(p.target==4);
            destination->setVisible(p.target==5);
            interval->setValue(p.interval);
            destination->setCurrentIndex(p.auxiliary);
            start->setCurrentIndex(int(p.auxiliaryFirst));
            rate->setValue(p.rate);
            shape->setCurrentIndex(p.slope+1);
            QString hint;
            if (!isEnabled()) hint = tr("选一条颤音线来调整。");
            else if (!e || !e->isChord()) hint = tr("起点没有这个声部的音，请核对声部。");
            else if (t->accidental()) hint = p.target ? tr("试听按指定辅助音，谱上变音记号保留。")
                  : tr("已按谱上 %1 演奏").arg(t->accidental()->subtypeUserName());
            if (isEnabled() && e && e->isChord()) {
                  auto chord = toChord(e);
                  Note* base = p.source==1 ? chord->downNote() : chord->upNote();
                  if (p.source==2) {
                        base = nullptr;
                        for (auto note : chord->notes())
                              if (note->pitch()==p.pitch) { base=note; break; }
                        }
                  if (base) {
                        const auto mainPitch = pitchLabel(base->ppitch());
                        const auto other = pitchLabel(t->auxiliaryPitch(base));
                        const auto sequence = p.auxiliaryFirst ? other + " → " + mainPitch : mainPitch + " → " + other;
                        hint = sequence + (hint.isEmpty() ? QString() : "   " + hint);
                        }
                  else hint = tr("起点无此音，选择这个和弦中的其它音。");
                  }
            detail->setText(hint);
            detail->setVisible(!hint.isEmpty());
            reading = false;
            }
      };
}

//---------------------------------------------------------
//   InspectorTrill
//---------------------------------------------------------

InspectorTrill::InspectorTrill(QWidget* parent)
   : InspectorElementBase(parent)
      {
      t.setupUi(addWidget());

      std::vector<InspectorItem> iiList = {
            { Pid::TRILL_TYPE,     0, t.trillType,        t.resetTrillType        },
            { Pid::PLACEMENT,      0, t.placement,        t.resetPlacement        },
            { Pid::ORNAMENT_STYLE, 0, t.ornamentStyle,    t.resetOrnamentStyle    },
            { Pid::PLAY,           0, t.playArticulation, t.resetPlayArticulation }
            };
      auto grid = qobject_cast<QGridLayout*>(t.panel->layout());
      auto performance = new TrillPlaybackPanel(t.panel,inspector);
      grid->addWidget(performance,grid->rowCount(),0,1,grid->columnCount());
      const auto envelopeItems=envelopeInspectorControls(t.panel,inspector);
      auto envelope = t.panel->findChild<QWidget*>("playbackEnvelopePanel");
      grid->removeWidget(envelope);
      grid->addWidget(envelope,grid->rowCount(),0,1,grid->columnCount());
      iiList.insert(iiList.end(),envelopeItems.begin(),envelopeItems.end());
      const std::vector<InspectorPanel> ppList = {
            { t.title, t.panel }
            };

      mapSignals(iiList, ppList);
      }

void InspectorTrill::postInit() { syncEnvelopeInspector(t.panel,inspector); }

//---------------------------------------------------------
//   setElement
//---------------------------------------------------------

void InspectorTrill::setElement()
      {
      InspectorElementBase::setElement();
      if (auto panel = t.panel->findChild<QWidget*>("trillPlaybackPanel"))
            static_cast<TrillPlaybackPanel*>(panel)->sync();
      if (!t.playArticulation->isChecked()) {
            t.labelOrnamentStyle->setEnabled(false);
            t.ornamentStyle->setEnabled(false);
            t.resetOrnamentStyle->setEnabled(false);
            }
      }
}


// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QVariantMap>
class QMenu;
namespace Ms {
class Score;
class Channel;
class MasterSynthesizer;
class SynthesizerState;
void routeVstChannels(MasterSynthesizer *, Score *);
void prepareVstForScore(MasterSynthesizer *, Score *);
void addVstPanelAction(QMenu *);
void showVstPanel(Channel *channel = nullptr);
void restoreVstForScore(Score *, bool inBackground = false);
QVariantMap localVstConfiguration(Score *, const QVariantMap &);
SynthesizerState localSourceState(Score *, const SynthesizerState &);
class VstLocationsSave {
  Score* owner = nullptr;
  QString previous;
  bool accepted = false;
public:
  VstLocationsSave(Score *, const QString& targetFile);
  ~VstLocationsSave();
  void accept() { accepted = true; }
};
void saveVstEdits(Score *,bool fileSave=false);
bool hasPendingCfxEdits(Score *);
bool showPendingCfxSave(Score *);
void saveVstBeforeScoreSwitch(Score *);
QVariantMap copyVstInstrument(Score *, Channel *, int);
QVariantMap applyVstConfiguration(Score *, const QVariantMap &);
QVariantMap assignVstInstrument(Score *, Channel *,
                                const QVariantMap &descriptor,
                                bool isolated = false,
                                const QVariantMap &initialEffect = {},
                                const QVariantMap &copiedInstance = {});
} // namespace Ms

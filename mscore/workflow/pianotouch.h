// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
class QWidget;
namespace Ms {
class Score;
class Note;
namespace PianoTouch {
QString currentPianoName(Score*);
void rememberPreset(Score*, int channel, const QString& path);
void open(QWidget*,int channel=-1);
void prepare(Score*);
int adapt(const Note*,int pitch,int channel,int velocity);
bool exportMidi(Score*,const QString&,bool);
}
}

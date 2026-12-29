// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#pragma once
#include <QVector>
#include <QString>
#include "audio/midi/event.h"
namespace Ms {
class Score;
struct InstrumentProbeEvent { int at; NPlayEvent event; };
QVector<InstrumentProbeEvent> instrumentProbeEvents(int channel);
bool writeInstrumentProbe(Score*, const QString& output, int channel, double targetDb, bool touch=false);
}

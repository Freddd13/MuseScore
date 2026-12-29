// Copyright (C) 2026 Freddd13 and contributors; GPL version 2.
#pragma once
#include "playbackpreview.h"
#include <QStringList>
namespace Ms {
// The transport owns one immutable stream. Each take shares its clock, pedal and routing.
QVariantMap compareArrangement(Score*, Score* original, const QStringList& ids,
                               const QVector<Score*>& alternatives, int choice, QVariantMap range);
bool comparingArrangement(Score*);
void indexArrangementEvents(const EventMap&);
bool admitArrangementEvent(const NPlayEvent&, bool display=false);
}

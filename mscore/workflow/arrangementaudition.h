// Copyright (C) 2026 Freddd13 and contributors; GPL version 2.
#pragma once
#include "playbackpreview.h"
#include <QStringList>
namespace Ms {
class Note;
// The transport owns one immutable stream. Each take shares its clock, pedal and routing.
QVariantMap compareArrangement(Score*, Score* original, const QStringList& ids,
                               const QVector<Score*>& alternatives, int choice, QVariantMap range,
                               const QHash<const Note*,int>* velocityDeltas=nullptr);
void updatePhraseDeltas(Score*, const QString& id, const QHash<const Note*,int>&);
int phraseVelocityDelta(const NPlayEvent&);
bool comparingArrangement(Score*);
// In an ordinary score pass the transport keeps its clock, controllers and UI
// iterators. The audio callback takes only note events from this immutable map.
const EventMap* liveArrangementNotes();
void indexArrangementEvents(const EventMap&);
bool admitArrangementEvent(const NPlayEvent&, bool display=false);
}

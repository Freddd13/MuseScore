// Personal playback timing; score ticks and written durations remain unchanged.
#ifndef MS_PLAYBACKTIMING_H
#define MS_PLAYBACKTIMING_H
#include <QList>
namespace Ms {
class Chord;
class Arpeggio;
class Note;
class Score;
class EventMap;
class NPlayEvent;
namespace PlaybackTiming {
Arpeggio* arpeggio(const Chord*);
QList<Note*> arpeggioNotes(const Arpeggio*);
double arpeggioFirstMs(const Arpeggio*, const QList<Note*>&, double);
double intervalMs(const Arpeggio*);
QList<Chord*> graceNotes(const Chord*);
double graceSpanMs(const Chord*);
int tickAtTime(const Score*, double seconds);
int graceStartTick(const Chord*);
// Signed time before score tick zero uses the initial tempo, not a repeat lookup.
double time(const Score*, int utick);
int startTick(const EventMap&, int target, const Score*);
bool belongsToStart(const NPlayEvent&, int target);
int exportOffset(const EventMap&);
}
}
#endif

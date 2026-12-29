// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QHash>
#include <QMap>
#include <QVariantMap>
#include <QVector>
#include <array>
class QPainter;
class QRectF;
class QMenu;
namespace Ms {
class Score;
class Note;
void addPhraseAction(QMenu*);
namespace Phrase {
enum Role { Melody, Inner, Background, Bass };
// The editing page owns the role map. The roll only reads it while the
// page is visible, and does not change the score's voice or selection colors.
struct RollMark { Role role; bool fixed; };
using RollMarks = QHash<const Note*,RollMark>;
const RollMarks* visibleMarks(Score*);
void drawRollMark(QPainter&, const QRectF&, const RollMark&, bool compact);
struct Tone {
    Note* source=nullptr;
    QString name, id;
    int tick=0, duration=0, pitch=0, track=0, bar=0;
    int current=0, proposed=0, base=0;
    Role role=Inner;
    bool fixed=false, picked=false, manual=false, edited=false;
    bool grace=false, committed=false;
    double shape=0;
};
struct Plan {
    QVector<Tone> notes;
    int start=0,end=0;
    QString id;
    bool collect(Score*,const QVariantMap& scope, const QVariantMap& marked);
    void adjust(const std::array<int,6>& controls);
    QHash<const Note*,int> deltas() const;
    int write(Score*,bool selection,bool restore);
};
}
}

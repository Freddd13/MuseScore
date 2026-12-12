// Copyright (C) 2026 Freddd13 and contributors; GPL version 2.
#pragma once
#include <QVariantList>
#include <QVariantMap>
namespace Ms {
class Score;class ScoreView;
void showRegionalDifference(ScoreView*,Score* other,const QVariantList& changes,
                            const QString& owner = QStringLiteral("regional"));
bool regionalAuditionEnabled();
void setRegionalAuditionEnabled(bool);
QVariantMap switchRegionalWriting(ScoreView*,const QString& group,const QString& variant);
QVariantMap switchRegionalCombination(ScoreView*,const QString& group,const QString& combination);
QVariantMap replayRegionalWriting(ScoreView*,const QString& group);
}

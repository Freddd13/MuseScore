// Copyright (C) 2026 Freddd13 and contributors; GPL version 2.
#pragma once
#include <QVariantMap>
namespace Ms {
class Score;
QString aiConnectionStatus();
void showAiCollaboration(bool visible, bool pinSelection = false);
QVariantList pinnedSuggestions(Score*);
void refreshAiCollaboration(Score *);
QVariantMap readAiPin(Score *, const QVariantMap &reference);
}

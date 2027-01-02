// Copyright (C) 2026 Freddd13 and contributors; GPL version 2.
#pragma once
#include <QRect>
#include <QVector>
namespace Ms {
class ScoreView;
class System;
QPoint clearBadgePosition(ScoreView*, System*, int x, QSize size, const QVector<QRect>& occupied,
                          bool followPaper = false);
bool regionalControlsVisible();
void setRegionalControlsVisible(bool);
void updateRegionalControls(ScoreView *);
} // namespace Ms

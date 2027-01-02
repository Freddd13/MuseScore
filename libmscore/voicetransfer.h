// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>

namespace Ms {
class Score;
// Transfer the selection as a single command. A non-empty return value describes
// why the score was left unchanged.
QString transferVoice(Score*, int voice, bool copy);
}

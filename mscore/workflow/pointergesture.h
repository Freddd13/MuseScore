// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QGuiApplication>
#include <QMouseEvent>

namespace Ms {
// Windows can deliver a queued hover move from before the press to the
// new drag owner. It has neither the current button nor a usable position.
// Only the active canvas may discard it. A real release or lost capture
// still goes through the normal end-of-gesture path.
inline bool staleHoverDuringDrag(const QEvent* event, Qt::MouseButtons held)
{
    return event->type() == QEvent::MouseMove
        && !(static_cast<const QMouseEvent*>(event)->buttons() & held)
        && (QGuiApplication::mouseButtons() & held);
}
} // namespace Ms

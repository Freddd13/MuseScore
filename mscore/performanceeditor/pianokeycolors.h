// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QPainter>
namespace Ms { namespace PianoKeyColors {
// The P keyboard and the classic roll use the same input preference.
// Paint the Studio default opaquely so the dock background cannot tint it.
inline QColor pressed(QColor color, bool black)
{
    if (color == QColor(0x6AB8FF))
        return black ? QColor(0x388BE3) : color;
    color.setAlpha(180);
    return color;
}
inline QColor key(bool black, bool secondary = false)
{
    return black ? QColor(secondary ? "#343B47" : "#252A33")
                 : QColor(secondary ? "#C4CAD3" : "#ECEFF3");
}
inline void label(QPainter& p, const QRectF& rect, const QString& name, bool black, bool octave,
                  const QColor& highlight = {})
{
    p.save();
    const QColor text = highlight.isValid() ? (highlight.lightness() > 145 ? QColor("#222730") : Qt::white)
                                            : QColor(black ? "#B8C2D0" : "#222730");
    if (octave) {
        QFont font = p.font();
        font.setBold(true);
        p.setFont(font);
        // Keep the octave index inside the exposed part of the white key.
        p.fillRect(QRectF(rect.left(), rect.center().y()-3, 2, 6), QColor("#7399BE"));
    }
    p.setPen(text);
    p.drawText(rect, Qt::AlignCenter, name);
    p.restore();
}
} }

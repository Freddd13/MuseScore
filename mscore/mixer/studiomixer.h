// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "mscore/workflow/studiotheme.h"
#include <QApplication>
#include <QPushButton>

namespace Ms { namespace StudioMixer {
inline QString label(const QString& color, const QString& classic)
{
      return StudioTheme::active() ? StudioTheme::sheet(QString("QLabel { background:@field@; color:@text@;"
                  " border:none; border-left:3px solid %1; padding:6px 0; }").arg(color)) : classic;
}

// Use the existing buttons, including their shortcuts, channel bindings and focus.
inline void bind(QPushButton* button, bool solo)
{
      const auto icon = button->icon();
      const auto text = button->text();
      const auto css = button->styleSheet();
      const auto apply = [=] {
            const bool studio = StudioTheme::active();
            button->setIcon(studio ? QIcon() : icon);
            button->setText(studio ? (solo ? "S" : "M") : text);
            button->setStyleSheet(studio ? StudioTheme::sheet(QString(
                "QPushButton {background:@field@; color:@text@; border:1px solid @line@;"
                " border-radius:4px; font-weight:600; min-width:20px; min-height:22px; padding:1px 3px;}"
                "QPushButton:enabled:hover {background:@popup@;}"
                "QPushButton:enabled:checked {color:%1; background:%2; border-color:%1;}"
                "QPushButton:disabled {color:@disabled@; border-color:@disabledLine@; background:@disabledBg@;}"
                "QPushButton:focus {border-color:#4EA1F3;}")
                .arg(solo ? "#E2B354" : "#E05A5A", solo ? "#3A3120" : "#3D2327")) : css);
            };
      QObject::connect(qApp, &QApplication::paletteChanged, button, apply);
      apply();
}
} }

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QCoreApplication>
#include <QPalette>
#include <QVariantMap>

namespace Ms { namespace StudioTheme {
inline bool active()
{
    const auto app = QCoreApplication::instance();
    return app && app->property("kumoStudioTheme").toBool();
}

// Widgets and embedded Qt Quick views use the same semantic colours.
// Score ink, paper and the performance canvases have independent settings.
inline QVariantMap colors()
{
    return {{"studio",true}, {"background","#1C2027"}, {"well","#14171C"},
            {"field","#242933"}, {"button","#242933"}, {"popup","#2E3542"},
            {"line","#3A4250"}, {"separator","#2F3642"}, {"hover","#2D3440"},
            {"text","#E6ECF5"}, {"secondary","#97A3B6"}, {"hint","#6D788A"},
            {"disabled","#545E6E"}, {"disabledBg","#20252E"}, {"disabledLine","#2A303B"},
            {"accent","#4EA1F3"}, {"activeBg","#253A50"}, {"activeLine","#447BB5"},
            {"activeText","#A6D4FF"}, {"audio","#3EC89C"}, {"audioBg","#1B3B34"},
            {"audioText","#89E8C8"}, {"record","#E05A5A"}, {"solo","#E2B354"},
            {"track","#353D4B"}, {"checkLine","#5A6577"}, {"checkBg","#1A1E25"}};
}

inline void apply(QPalette& palette)
{
    const auto tokens = colors();
    auto color = [&tokens](const char* key) { return QColor(tokens.value(key).toString()); };
    palette.setColor(QPalette::Window, color("background"));
    palette.setColor(QPalette::Base, color("field"));
    palette.setColor(QPalette::AlternateBase, color("background"));
    palette.setColor(QPalette::Button, color("button"));
    palette.setColor(QPalette::Mid, color("line"));
    palette.setColor(QPalette::Dark, color("well"));
    palette.setColor(QPalette::Light, color("checkLine"));
    palette.setColor(QPalette::Highlight, color("activeBg"));
    palette.setColor(QPalette::Link, color("activeText"));
    palette.setColor(QPalette::ToolTipBase, color("well"));
    palette.setColor(QPalette::ToolTipText, color("text"));
    palette.setColor(QPalette::PlaceholderText, color("hint"));
    for (const auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText, QPalette::HighlightedText}) {
        palette.setColor(role, color("text"));
        palette.setColor(QPalette::Disabled, role, color("disabled"));
    }
}
} }

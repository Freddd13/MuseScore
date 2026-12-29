// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QScrollArea>
#include <QVariantMap>
#include <array>

class QHBoxLayout;
class QSplitter;
class QAction;
namespace Ms {
class PerformanceEditor;
class ControllerDeck final : public QScrollArea
{
    enum Kind { Velocity, Tempo, Pedal, Start, Release, Count };
    class Lane;
    PerformanceEditor* editor;
    QSplitter* lanes;
    std::array<Lane*, Count> strips {};
    std::array<QAction*, Count> actions {};
    std::array<int, Count> heights {{78, 72, 68, 64, 64}};
    int extra = 0, folded = 0, primary = 0, primaryHeight = 138;
    void arrange(bool expand);
    void changeMain(int);
    void edit(int);
public:
    ControllerDeck(PerformanceEditor*, QWidget* area, QHBoxLayout* tools);
    QVariantMap state() const;
    void restore(const QVariantMap&);
    void refresh(int x = -1);
};
}

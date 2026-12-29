// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QPointer>
#include <QToolBar>
#include <QTimer>
class QActionGroup;
class QLabel;
class QToolButton;
namespace Ms {
class MuseScore;
class StudioBar final : public QToolBar {
    MuseScore* main;
    QLabel *clock, *title, *pass;
    QToolButton *play, *compare;
    QToolButton* phrase = nullptr;
    QToolButton* video = nullptr;
    QToolButton* exportScore = nullptr;
    QToolButton* editor = nullptr;
    QList<QToolButton*> sources;
    QTimer timer;
    QPointer<QWidget> scoreLine;
    QPointer<QWidget> spectrumLine;
    void updateLines();
    void clearLines();
    void applySurface(int);
    int surface(QObject*) const;
    QString workspace;
    int selected = 1; // next play target, independent of other panels' live audio
    void selectTarget(int);
    bool eventFilter(QObject*, QEvent*) override;
    void refresh();
    void choose(int target, bool restart);
    void toggle();
    void stopSession();
    void showHint(QObject*);
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
public:
    StudioBar(MuseScore*, QActionGroup*, QAction* studio, QAction* comparison);
    void setWorkspace(const QString&);
    bool playKey(bool scoreCommand);
};
} // namespace Ms

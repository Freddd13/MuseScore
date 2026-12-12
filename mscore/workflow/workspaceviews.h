// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
class QDockWidget;
class QMainWindow;
class QMenu;
class QToolBar;
class QSplitter;
class QIcon;
class QString;
class QRect;
namespace Ms {
class MuseScore;
class ScoreView;
QRect playbackScoreViewport(const ScoreView *);
void addWorkspaceViews(QMenu *);
void addWorkspaceSelector(QToolBar *);
void addVisibleScoreFollow(QToolBar *);
void addEditorDockActions(QDockWidget *);
void finishToolFullscreen(QMainWindow *);
void syncWorkingScoreLayout(MuseScore*);
void setStudioTheme(bool);
bool studioPlayKey(bool scoreCommand = false);
void ensureEditorAreas(QSplitter *);
QIcon personalToolIcon(const QString &);
} // namespace Ms

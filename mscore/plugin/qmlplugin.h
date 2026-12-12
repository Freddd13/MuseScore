//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  Copyright (C) 2012 Werner Schweer
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#ifndef __QMLPLUGIN_H__
#define __QMLPLUGIN_H__

#include <QPointer>
#include <QVariantMap>
#include "libmscore/mscore.h"
#include "libmscore/musescoreCore.h"
#include "libmscore/utils.h"

class QDockWidget;
class QQuickWindow;

namespace Ms {

class MsProcess;
class Score;
class Element;
class MScore;

//---------------------------------------------------------
//   QmlPlugin
//   @@ MuseScore
//   @P menuPath             QString           where the plugin is placed in menu
//   @P filePath             QString           source file path, without the file name (read only)
//   @P version              QString           version of this plugin
//   @P description          QString           human readable description, displayed in Plugin Manager
//   @P pluginType           QString           type may be dialog, dock, or not defined.
//   @P dockArea             QString           where to dock on main screen. left,top,bottom, right(default)
//   @P requiresScore        bool              whether the plugin requires an existing score to run
//   @P division             int               number of MIDI ticks for 1/4 note (read only)
//   @P mscoreVersion        int               complete version number of MuseScore in the form: MMmmuu (read only)
//   @P mscoreMajorVersion   int               1st part of the MuseScore version (read only)
//   @P mscoreMinorVersion   int               2nd part of the MuseScore version (read only)
//   @P mscoreUpdateVersion  int               3rd part of the MuseScore version (read only)
//   @P mscoreDPI            qreal             (read only)
//   @P curScore             Ms::Score*        current score, if any (read only)
//   @P scores               array[Ms::Score]  all currently open scores (read only)
//---------------------------------------------------------

class QmlPlugin : public QQuickItem {
      Q_OBJECT
      Q_PROPERTY(QString panelPlacement READ panelPlacement NOTIFY panelDockChanged)
      Q_PROPERTY(bool panelFloating READ panelFloating NOTIFY panelDockChanged)
      Q_PROPERTY(QQuickItem* detailPanelHost READ detailPanelHost NOTIFY panelDetailChanged)
      Q_PROPERTY(bool detailPanelVisible READ detailPanelVisible NOTIFY panelDetailChanged)
      Q_PROPERTY(QQuickItem* summaryPanelHost READ summaryPanelHost NOTIFY panelSummaryChanged)
      Q_PROPERTY(bool summaryPanelVisible READ summaryPanelVisible NOTIFY panelSummaryChanged)
      Q_PROPERTY(bool summaryPanelFloating READ summaryPanelFloating NOTIFY panelSummaryChanged)
      QPointer<QDockWidget> _summaryDock;
      QPointer<QQuickWindow> _summaryWindow;
      QPointer<QDockWidget> _panelDock;
      QPointer<QDockWidget> _detailDock;
      QPointer<QQuickWindow> _detailWindow;
      QString _panelPlacement;
      QPointer<QQuickWindow> _spaceWindow;
      QPointer<QQuickWindow> _keyWindow;
      bool _panelSpacePressed = false;
      void finishPanelSpace(bool play);

      QString _menuPath;
      QString _pluginType;
      QString _dockArea;
      bool    _requiresScore = true;
      QString _version;
      QString _description;

   protected:
      bool eventFilter(QObject* object, QEvent* event) override;
      QString _filePath;            // the path of the source file, without file name
      MuseScoreCore* msc()             { return MuseScoreCore::mscoreCore; }
      const MuseScoreCore* msc() const { return MuseScoreCore::mscoreCore; }

   public slots:
      virtual void endCmd(const QMap<QString, QVariant>&) = 0;

   public:
      QmlPlugin(QQuickItem* parent = 0);
      ~QmlPlugin() override;
      void attachPanelDock(QDockWidget* dock);
      void disposePanelForReload();
      QString panelPlacement() const { return _panelPlacement; }
      bool panelFloating() const;
      Q_INVOKABLE void setPanelFloating(bool floating);
      Q_INVOKABLE void focusPanel();
      Q_INVOKABLE void hidePanel();
      Q_INVOKABLE bool panelMinimized() const;
      Q_INVOKABLE bool changingPanelLayout() const;
      Q_INVOKABLE void resizePanel(int width,int height);
      Q_INVOKABLE void showPanelHint(const QString& text, QQuickItem* target);
      Q_INVOKABLE QVariantMap panelScreen(QQuickItem* target) const;
      Q_INVOKABLE void fitPanelHeight(int height,bool auxiliary,bool reset);
      QQuickItem* detailPanelHost() const;
      bool detailPanelVisible() const;
      Q_INVOKABLE void showDetailPanel(bool visible);
      Q_INVOKABLE void focusDetailPanel();
      QQuickItem* summaryPanelHost() const;
      bool summaryPanelVisible() const;
      bool summaryPanelFloating() const;
      Q_INVOKABLE void showSummaryPanel(bool visible);
      Q_INVOKABLE void setSummaryPanelFloating(bool floating);
   signals:
      void panelDockChanged();
      void panelDetailChanged();
      void panelDetailClosed();
      void panelSummaryChanged();
      void panelSummaryClosed();
   public:

      void setMenuPath(const QString& s)   { _menuPath = s;    }
      QString menuPath() const             { return _menuPath; }
      void setVersion(const QString& s)    { _version = s; }
      QString version() const              { return _version; }
      void setDescription(const QString& s) { _description = s; }
      QString description() const          { return _description; }
      void setFilePath(const QString s)   { _filePath = s;        }
      QString filePath() const            { return _filePath;     }

      void setPluginType(const QString& s) { _pluginType = s;    }
      QString pluginType() const           { return _pluginType; }
      void setDockArea(const QString& s)   { _dockArea = s;    }
      QString dockArea() const             { return _dockArea; }
      void setRequiresScore(bool b)        { _requiresScore = b;    }
      bool requiresScore() const           { return _requiresScore; }

      virtual void runPlugin() = 0;

      int division() const                { return DIVISION; }
      int mscoreVersion() const           { return Ms::version();      }
      int mscoreMajorVersion() const      { return majorVersion();  }
      int mscoreMinorVersion() const      { return minorVersion();  }
      int mscoreUpdateVersion() const     { return updateVersion(); }
      qreal mscoreDPI() const             { return DPI;     }
      };


} // namespace Ms
#endif

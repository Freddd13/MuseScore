// SPDX-License-Identifier: GPL-2.0-or-later
#include <QTabBar>
#include "workspaceviews.h"
#include <QSettings>
#include "mscore/preferences.h"
#include <QPainter>
#include "studiobar.h"
#include "referencepanel.h"
#include "systemlocks.h"
#include "engravingtools.h"
#include "editorareas.h"
#include "panelwindowcontrols.h"
#include "featuregate.h"
#include "mscore/shortcut.h"
#include "mscore/musescore.h"
#include "mscore/performanceeditor/performanceeditor.h"
#include "mscore/scoreview.h"
#include "mscore/workspace.h"
#include <QActionGroup>
#include <QApplication>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include "mscore/workflow/documentsettings.h"
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyle>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>

namespace Ms {
namespace {
class WorkspaceViews : public QObject {
  QPointer<MuseScore> window;
  QMenu *menu;
  QActionGroup *choices;
  QAction *scoreComparison;
  QAction *studioAction;
  QMenu *paperMenu = nullptr;
  QMenu *toneMenu = nullptr;
  bool groupInputBar = false;
  StudioBar *bar = nullptr;
  bool studio = false;
  QByteArray classicStartup;
  QString current = "arrange";
  bool changing = false;
  bool restoring = false;
  quint64 restoreSerial = 0;
  bool initialRestorePending = true;
  QList<QPointer<QToolButton>> selectors;
  QString key(const QString &name) const {
    return QStringLiteral("personalWorkspaceViews/") + (studio ? "studio/" : "") + name;
  }
  bool editorWorkspace() const { return current == "daw" || current == "transcribe"; }
  void syncWorkspaceActions() {
    setStudioTheme(studio);
    studioAction->setChecked(studio);
    toneMenu->menuAction()->setVisible(studio);
    paperMenu->menuAction()->setVisible(studio);
    for (auto action : choices->actions()) {
      const auto mode = action->data().toString();
      if (mode == "transcribe") action->setVisible(studio);
      if (mode == "daw") action->setText(studio ? tr("演奏") : tr("DAW"));
    }
    if (studio && !bar) {
      bar = new StudioBar(window, choices, studioAction, scoreComparison);
      bar->hide();
    }
  }
  void restoreStudioBar() {
    if (!bar) return;
    if (!studio) { bar->hide(); return; }
    // Dock state is restored first. A classic layout has no Studio row.
    // Insert before the first top toolbar and keep its existing row together.
    QToolBar* first = nullptr;
    for (auto toolbar : toolbars()) {
      if (toolbar==bar || toolbar->isFloating() ||
          window->toolBarArea(toolbar)!=Qt::TopToolBarArea || toolbar->isHidden()) continue;
      if (!first || toolbar->y()<first->y() ||
          (toolbar->y()==first->y() && toolbar->x()<first->x())) first=toolbar;
    }
    if (groupInputBar) {
      first = window->findChild<QToolBar*>("entry-tools");
      groupInputBar = false;
    }
    if (first) {
      window->insertToolBar(first,bar);
      if (!window->toolBarBreak(first)) window->insertToolBarBreak(first);
    } else if (window->toolBarArea(bar)!=Qt::TopToolBarArea) {
      window->addToolBar(Qt::TopToolBarArea,bar);
    }
    bar->setWorkspace(current);
    bar->show();
  }
  bool preferStudio() const {
    // Old scores only contain this key after an explicit layout change.
    // Once chosen here the preference follows this computer across documents.
    const QSettings local;
    if (local.contains("kumo/studio/enabled"))
      return local.value("kumo/studio/enabled").toBool();
    return DocumentSettings().value("personalWorkspaceViews/studioEnabled", true).toBool();
  }
  void restoreDocument() {
    studio = preferStudio();
    syncWorkspaceActions();
    auto mode = DocumentSettings().value(key("current"),"arrange").toString();
    if (!studio && mode=="transcribe") mode="arrange";
    activate(mode,false,true);
  }
  QList<QToolBar*> toolbars() const {
    return window->findChildren<QToolBar*>(QString(), Qt::FindDirectChildrenOnly);
  }
  bool primaryToolbar(const QToolBar* toolbar) const {
    static const QSet<QString> names{"file-operations", "transport-tools", "entry-tools",
                                    "alternative-operations", "workspaces-tools", "kumoPersonalTools"};
    return names.contains(toolbar->objectName());
  }
  void restoreDefaultToolbars() {
    for (auto toolbar : toolbars()) {
      if (!primaryToolbar(toolbar) && !(studio && (toolbar->objectName()=="pitch-tools" || toolbar->objectName()=="foto-tools")))
        continue;
      const bool input = toolbar->objectName() == "entry-tools";
      if (studio)
        toolbar->setVisible(current=="arrange" && (input || toolbar->objectName()=="file-operations"));
      else
        toolbar->setVisible(!input || (current != "daw" && current != "engrave"));
    }
    // Only group the default Studio bars. Explicit layouts and floating tools
    // retain their saved positions and line breaks.
    if (studio && current == "arrange") {
      auto notes = window->findChild<QToolBar*>("entry-tools");
      auto files = window->findChild<QToolBar*>("file-operations");
      if (notes && files && !notes->isFloating() && !files->isFloating()
          && window->toolBarArea(notes) == Qt::TopToolBarArea && window->toolBarArea(files) == Qt::TopToolBarArea) {
        window->removeToolBarBreak(notes);
        window->insertToolBar(files, notes);
        window->removeToolBarBreak(files);
        groupInputBar = true;
      }
    }
  }
  void restoreToolbars() {
    const auto saved = DocumentSettings().value(key(current + "/toolbars")).toMap();
    if (!saved.isEmpty()) {
      for (auto toolbar : toolbars())
        if (toolbar!=bar && saved.contains(toolbar->objectName()))
          toolbar->setVisible(saved.value(toolbar->objectName()).toBool());
      return;
    }
    if (studio) { restoreDefaultToolbars(); return; }
    // Legacy layouts can contain every main toolbar as hidden. Repair only
    // that Arrange state; explicit choices saved above can still hide all.
    if (current != "arrange")
      return;
    bool found = false;
    for (auto toolbar : toolbars()) {
      if (!primaryToolbar(toolbar))
        continue;
      found = true;
      if (!toolbar->isHidden())
        return;
    }
    if (found)
      restoreDefaultToolbars();
  }
  QAction* toolAction(const QString& name) const {
    auto action=window->findChild<QAction*>(name);
    if(!action&&QStringList{"performance-editor","harmony-assistant","reference-player","arrangement-suggestions"}.contains(name))
      action=getAction(name.toLatin1().constData());
    return action;
  }
  QString scoreViewKey() const {
    auto score=window->currentScore();
    return key(current+"/scoreView/"+(score&& !score->isMaster()?QString::fromLatin1(score->title().toUtf8().toBase64()):QString("master")));
  }
  void save() {
    if (!window || !documentUiState()->score() || changing || restoring || !personalFeaturesEnabled())
      return;
    if (auto editor = window->findChild<PerformanceEditor *>())
      saveEditorAreaLayout(editor);
    DocumentSettings settings;
    settings.setValue(key(current + "/layout"), window->saveState(1));
    QVariantMap toolbarVisibility;
    for (auto toolbar : toolbars())
      if (toolbar!=bar && !toolbar->objectName().isEmpty())
        toolbarVisibility.insert(toolbar->objectName(), !toolbar->isHidden());
    settings.setValue(key(current + "/toolbars"), toolbarVisibility);
    QVariantMap panelStates;
    QStringList tools;
    const QMap<QString,QString> toolNames{{"performanceEditorDock","performance-editor"},
        {"kumoPanel/HarmonyAssistant_MS3","harmony-assistant"},{"kumoPanel/ReferencePlayer_MS3","reference-player"},
        {"kumoPanel/ArrangementSuggestions","arrangement-suggestions"},{"kumoVstPanel","kumo-vst"},
        {"kumoPanel/score-video","kumo-score-video"}};
    for(auto dock:window->findChildren<QDockWidget*>(QString(),Qt::FindDirectChildrenOnly)) {
      if(auto controls=dock->findChild<QObject*>("kumoPanelWindowControls",Qt::FindDirectChildrenOnly))
        panelStates[dock->objectName()]=static_cast<PanelWindowControls*>(controls)->documentState();
      if(toolNames.contains(dock->objectName())&&(!dock->isHidden()||dock->property("kumoPanelMinimized").toBool()))
        tools.append(toolNames.value(dock->objectName()));
      if(!dock->isHidden()&&dock->objectName().startsWith("kumoEditorArea/"))tools.append("performance-editor");
    }
    QVariantMap activeTools;
    for(const auto& name:toolNames.values())if(auto action=toolAction(name))
      if(action->isCheckable())activeTools[name]=action->isChecked();
    settings.setValue(key(current+"/toolStates"),activeTools);
    settings.setValue(key(current+"/panels"),panelStates);
    settings.setValue(key(current+"/tools"),tools);
    if(auto view=window->currentScoreView()) {
      const auto zoom=view->logicalZoom();
      settings.setValue(scoreViewKey(),QVariantMap{{"zoom",zoom.level},{"zoomIndex",int(zoom.index)},
          {"x",view->xoffset()},{"y",view->yoffset()}});
    }
    // saveState also contains obsolete placeholders. Record which real
    // docks belonged to this workspace and the live bottom tab extents.
    QVariantMap visibleDocks, bottomExtents;
    for (auto dock : window->findChildren<QDockWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
      if (dock->objectName().isEmpty()) continue;
      visibleDocks.insert(dock->objectName(), !dock->isHidden());
      if (dock->isFloating() || dock->isHidden() || dock->visibleRegion().isEmpty()
          || window->dockWidgetArea(dock) != Qt::BottomDockWidgetArea) continue;
      bottomExtents.insert(dock->objectName(), dock->height());
    }
    settings.setValue(key(current+"/dockVisibility"),visibleDocks);
    settings.setValue(key(current+"/bottomHeights"),bottomExtents);
    settings.setValue(key(current+"/windowHeight"),window->height());
    QVariantMap sideWidths;
    for (auto dock : window->findChildren<QDockWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
      const auto area = window->dockWidgetArea(dock);
      if (dock->isHidden() || dock->isFloating() || dock->objectName().isEmpty() ||
          (area != Qt::LeftDockWidgetArea && area != Qt::RightDockWidgetArea))
        continue;
      auto visible = dock;
      for (auto peer : window->tabifiedDockWidgets(dock))
        if (!peer->isFloating() && !peer->visibleRegion().isEmpty())
          visible = peer;
      sideWidths.insert(dock->objectName(), visible->width());
    }
    settings.setValue(key(current + "/sideWidths"), sideWidths);
    settings.setValue(key(current + "/windowWidth"), window->width());
    if (auto video = window->findChild<QDockWidget *>("kumoPanel/score-video"))
      settings.setValue(key(current + "/videoVisible"), !video->isHidden());
    if (auto dock = window->findChild<QDockWidget *>("performanceEditorDock"))
      if (!dock->isHidden() && !dock->isFloating()) {
        // Tabbed docks can retain the size of their inactive page. Save the
        // visible peer's extent so returning to this view restores the group.
        auto visible = dock;
        for (auto peer : window->tabifiedDockWidgets(dock))
          if (!peer->isFloating() && !peer->visibleRegion().isEmpty())
            visible = peer;
        settings.setValue(key(current + "/editorExtent"),
                          QVariantMap{{"width", visible->width()},
                                      {"height", visible->height()},
                                      {"windowWidth", window->width()},
                                      {"windowHeight", window->height()}});
      }
    settings.setValue(key("current"), current);
  }
  void restoreBottom(const QString& mode) {
    DocumentSettings settings;
    const auto heights = settings.value(key(mode+"/bottomHeights")).toMap();
    const auto savedHeight = settings.value(key(mode+"/windowHeight")).toInt();
    if (savedHeight<=0 || heights.isEmpty()) return;
    QList<QDockWidget*> docks;
    QList<int> sizes;
    for (auto dock : window->findChildren<QDockWidget*>(QString(),Qt::FindDirectChildrenOnly)) {
      if (!heights.contains(dock->objectName()) || dock->isFloating() || dock->isHidden()
          || window->dockWidgetArea(dock)!=Qt::BottomDockWidgetArea) continue;
      const int wanted = qRound(heights.value(dock->objectName()).toInt()*double(window->height())/savedHeight);
      if (wanted<=0 || dock->height()==wanted) continue;
      // Qt sizes a tab group including its tab strip. A matching saveState
      // has already restored it exactly, so only adjust changed groups.
      int extra=0;
      if (!window->tabifiedDockWidgets(dock).isEmpty())
        for (auto tabs:window->findChildren<QTabBar*>(QString(),Qt::FindDirectChildrenOnly))
          if (tabs->isVisible() && qAbs(tabs->x()-dock->x())<4
              && (qAbs(tabs->y()-dock->geometry().bottom())<5 ||
                  qAbs(tabs->geometry().bottom()-dock->y())<5)) {extra=tabs->height();break;}
      docks.append(dock);
      sizes.append(wanted+extra);
    }
    if (!docks.isEmpty()) window->resizeDocks(docks,sizes,Qt::Vertical);
  }
  void updateButtons() {
    auto action = choices->checkedAction();
    if (!action)
      return;
    for (auto button : selectors)
      if (button)
        button->setText(action->text());
  }
  void restoreSideWidths(const QString &mode) {
    if (!window || current != mode)
      return;
    DocumentSettings settings;
    const bool firstLayout = settings.value(key(mode + "/layout")).toByteArray().isEmpty();
    const QString source = !settings.contains(key(mode + "/sideWidths")) && firstLayout
        ? "arrange" : mode;
    const auto widths = settings.value(key(source + "/sideWidths")).toMap();
    const int savedWidth = settings.value(key(source + "/windowWidth")).toInt();
    if (widths.isEmpty() || savedWidth <= 0)
      return;
    QList<QDockWidget*> docks;
    QList<int> sizes;
    QSet<QDockWidget*> included;
    for (auto dock : window->findChildren<QDockWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
      const auto area = window->dockWidgetArea(dock);
      if (included.contains(dock) || dock->isHidden() || dock->isFloating() ||
          (area != Qt::LeftDockWidgetArea && area != Qt::RightDockWidgetArea) ||
          !widths.contains(dock->objectName()))
        continue;
      docks.append(dock);
      sizes.append(qMax(1, qRound(widths.value(dock->objectName()).toInt() *
                                 double(window->width()) / savedWidth)));
      included.insert(dock);
      for (auto peer : window->tabifiedDockWidgets(dock))
        included.insert(peer);
    }
    if (!docks.isEmpty())
      window->resizeDocks(docks, sizes, Qt::Horizontal);
  }
  void showScore(bool visible, bool arrangeFirstTime = false) {
    if (!window || !window->centralWidget())
      return;
    window->centralWidget()->setVisible(visible);
    window->setProperty("kumoScoreComparison", visible);
    if (editorWorkspace()) {
      DocumentSettings().setValue(key(current+"/showScore"), visible);
      if (visible && arrangeFirstTime)
        QTimer::singleShot(0, this, [this] {
          if (!window || !editorWorkspace() ||
              window->centralWidget()->isHidden())
            return;
          if (auto dock =
                  window->findChild<QDockWidget *>("performanceEditorDock")) {
            const int available =
                dock->height() + window->centralWidget()->height();
            window->resizeDocks({dock}, {available * 2 / 3}, Qt::Vertical);
          }
        });
    }
  }

public:
  explicit WorkspaceViews(MuseScore *main) : QObject(main), window(main) {
    window->setProperty("kumoWorkspaceView", current);
    window->setProperty("kumoEditorLayout", current);
    menu = new QMenu(tr("工作视图"), main);
    menu->setObjectName("kumoWorkspaceMenu");
    markPersonalAction(menu->menuAction());
    Workspace::addMenuAndString(menu, "menu-kumo-workspace");
    choices = new QActionGroup(this);
    choices->setExclusive(true);
    for (const auto &item :
         QList<QPair<QString, QString>>{{"arrange", tr("编曲")},
#ifdef SCRIPT_INTERFACE
                                        {"transcribe", tr("扒谱")},
#endif
                                        {"daw", tr("DAW")},
                                        {"engrave", tr("雕版")},
                                        {"post", tr("后处理")}}) {
      auto action = menu->addAction(item.second);
      action->setCheckable(true);
      action->setData(item.first);
      if (item.first=="transcribe") action->setVisible(false);
      action->setObjectName("kumo-workspace-" + item.first);
      markPersonalAction(action);
      choices->addAction(action);
      Workspace::addActionAndString(action, action->objectName());
      connect(action, &QAction::triggered, this,
              [this, item] { activate(item.first); });
      if (item.first == current)
        action->setChecked(true);
    }
    menu->addSeparator();
    studioAction = menu->addAction(tr("使用 Kumo Studio 布局"));
    studioAction->setObjectName("kumo-workspace-studio");
    studioAction->setCheckable(true);
    studioAction->setEnabled(window->currentScore());
    markPersonalAction(studioAction);
    Workspace::addActionAndString(studioAction,studioAction->objectName());
    connect(studioAction,&QAction::triggered,this,[this](bool on) {
      if (!window || changing || !personalFeaturesEnabled() || !window->currentScore()) {
        studioAction->setChecked(studio);
        return;
      }
      save();
      initialRestorePending=false;
      QSettings().setValue("kumo/studio/enabled", on);
      restoreDocument();
    });
    scoreComparison = menu->addAction(tr("显示乐谱对照"));
    scoreComparison->setObjectName("kumo-workspace-score");
    scoreComparison->setCheckable(true);
    scoreComparison->setChecked(true);
    scoreComparison->setEnabled(false);
    markPersonalAction(scoreComparison);
    Workspace::addActionAndString(scoreComparison, "kumo-workspace-score");
    connect(scoreComparison, &QAction::triggered, this,
            [this](bool shown) { showScore(shown, true); });
    toneMenu = menu->addMenu(tr("主题色调"));
    toneMenu->menuAction()->setVisible(false);
    auto tones = new QActionGroup(toneMenu);
    const bool cool = QSettings().value("kumo/studio/coolGray",false).toBool();
    qApp->setProperty("kumoCoolGray",cool);
    for (bool useCool : {false,true}) {
      auto action = toneMenu->addAction(useCool ? tr("深邃冷灰") : tr("中性炭灰"));
      action->setObjectName(useCool ? "studio-tone-cool" : "studio-tone-charcoal");
      action->setCheckable(true);
      action->setChecked(cool == useCool);
      tones->addAction(action);
      connect(action, &QAction::triggered, this, [this,useCool] {
        QSettings().setValue("kumo/studio/coolGray",useCool);
        qApp->setProperty("kumoCoolGray",useCool);
        setStudioTheme(studio);
      });
    }
    paperMenu = menu->addMenu(tr("谱纸显示颜色"));
    paperMenu->menuAction()->setVisible(false);
    auto colors = new QActionGroup(paperMenu);
    const bool plain = preferences.getBool(PREF_UI_CANVAS_FG_USECOLOR)
                       && preferences.getColor(PREF_UI_CANVAS_FG_COLOR) == QColor("#F9F9F9");
    const QString choice = QSettings().value("kumo/studio/paper", plain ? "warm" : "original").toString();
    auto paper = [this, colors, choice](QString name, QString label, QColor color) {
      auto action = paperMenu->addAction(label);
      action->setObjectName("studio-paper-" + name);
      action->setCheckable(true);
      colors->addAction(action);
      if (choice == name) {
        action->setChecked(true);
        qApp->setProperty("kumoStudioPaper", color);
      }
      connect(action, &QAction::triggered, this, [this, name, color] {
        QSettings().setValue("kumo/studio/paper", name);
        qApp->setProperty("kumoStudioPaper", color);
        for (auto view : window->findChildren<ScoreView*>())
          view->update();
      });
    };
    paper("warm", tr("柔和暖白"), QColor("#F4F3EF"));
    paper("cool", tr("浅灰白"), QColor("#ECEFF2"));
    paper("white", tr("纯白"), QColor(Qt::white));
    paperMenu->addSeparator();
    paper("original", tr("沿用原谱纸设置"), QColor());
    auto restore = menu->addAction(tr("恢复当前视图工具栏"));
    restore->setObjectName("kumo-workspace-restore-toolbars");
    markPersonalAction(restore);
    Workspace::addActionAndString(restore, restore->objectName());
    connect(restore, &QAction::triggered, this, [this] {
      restoreDefaultToolbars();
      restoreStudioBar();
      save();
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { save(); });
    connect(documentUiState(), &DocumentUiState::captureRequested, this, [this](Score*) { save(); });
    connect(documentUiState(), &DocumentUiState::scoreChanged, this, [this](Score* score) {
      // Never apply queued dock sizes or a score offset to the next document.
      ++restoreSerial;
      restoring = false;
      if (window) window->setProperty("kumoRestoringWorkspace", false);
      if (!personalFeaturesEnabled()) return;
      studioAction->setEnabled(score!=nullptr);
      if (!score) {
        if (studio) {
          studio=false;
          syncWorkspaceActions();
          if (bar) bar->hide();
          if (!classicStartup.isEmpty()) window->restoreState(classicStartup,1);
          current="arrange";
          window->setProperty("kumoWorkspaceView",current);
          window->setProperty("kumoEditorLayout",current);
          if (window->centralWidget()) window->centralWidget()->show();
        }
        return;
      }
      initialRestorePending = false;
      restoreDocument();
    });
    QTimer::singleShot(0, this, [this] {
      if (!initialRestorePending)
        return;
      initialRestorePending = false;
      const auto saved =
          DocumentSettings().value(key("current"), "arrange").toString();
      if (!personalFeaturesEnabled()) {
        if (saved != "arrange" && window)
          window->restoreState(
              DocumentSettings().value(key("arrange/layout")).toByteArray(), 1);
        if (window)
          applyPersonalFeatureVisibility(window);
        return;
      }
      if (window && window->currentScore() && (saved != "arrange" || preferStudio()))
        restoreDocument();
      else if (window)
        window->setProperty("kumoWorkspaceView", current);
    });
  }
  void addMenu(QMenu *target) {
    if (!target)
      return;
    // readMenu creates a placeholder submenu from the saved identifier.
    // Replace that entry with the existing shared menu and its live actions.
    auto restored = Workspace::findMenuFromString("menu-kumo-workspace");
    if (restored && restored != menu) {
      for (auto action : restored->actions()) {
        if (menu->actions().contains(action))
          continue;
        if (auto child = action->menu()) {
          if (child->parent() == restored)
            child->setParent(menu);
        } else if (action->parent() == restored) {
          action->setParent(menu);
        }
        menu->addAction(action);
      }
      target->removeAction(restored->menuAction());
    }
    menu->setTitle(tr("工作视图"));
    Workspace::addMenuAndString(menu, "menu-kumo-workspace");
    if (!target->actions().contains(menu->menuAction()))
      target->addMenu(menu);
    if (window)
      if (auto toolbar = window->findChild<QToolBar *>("kumoPersonalTools"))
        if (!target->actions().contains(toolbar->toggleViewAction()))
          target->addAction(toolbar->toggleViewAction());
  }

  void addButton(QToolBar *toolbar) {
    if (!personalFeaturesEnabled())
      return;
    auto button = new QToolButton(toolbar);
    button->setObjectName("kumoWorkspaceSelector");
    button->setPopupMode(QToolButton::InstantPopup);
    button->setMenu(menu);
    button->setToolTip(
        tr("工作视图：编曲、DAW、雕版和后处理；分别记住窗口布局。"));
    toolbar->addWidget(button);
    for (int i = selectors.size() - 1; i >= 0; --i)
      if (!selectors[i])
        selectors.removeAt(i);
    selectors.append(button);
    updateButtons();
  }
  void syncScoreLayout() {
    if (!window || !window->currentScore() || !window->currentScoreView() ||
        !personalFeaturesEnabled())
      return;
    auto score = window->currentScore();
    const char* savedView = "kumoArrangementLayoutMode";
    const auto previous = score->QObject::property(savedView);
    if (current == "engrave") {
      if (!previous.isValid())
        score->QObject::setProperty(savedView, int(score->layoutMode()));
      if (!score->pageMode())
        window->switchLayoutMode(LayoutMode::PAGE);
    } else if (previous.isValid()) {
      score->QObject::setProperty(savedView, QVariant());
      const auto mode = LayoutMode(previous.toInt());
      if (score->layoutMode() != mode)
        window->switchLayoutMode(mode);
    }
  }
  void activate(const QString &mode, bool rememberCurrent = true, bool forceRestore = false) {
    if (!window || !personalFeaturesEnabled() || changing)
      return;
    QAction *selected = nullptr;
    for (auto action : choices->actions())
      if (action->data().toString() == mode)
        selected = action;
    if (!selected || (mode=="transcribe" && !studio))
      return;
    // Opening a tool or choosing the current view takes priority over the
    // deferred startup restoration.
    if (rememberCurrent)
      initialRestorePending = false;
    if (mode == current && !forceRestore) {
      if (studio && editorWorkspace()) {
        window->showPerformanceEditor(true);
        if (auto dock=window->findChild<QDockWidget*>("performanceEditorDock")) dock->raise();
      }
      if (mode == "engrave")
        openEngravingTools(window);
      return;
    }
    if (rememberCurrent && !restoring)
      save();
    if (classicStartup.isEmpty() && !studio && current=="arrange")
      classicStartup=window->saveState(1);
    changing = true;
    restoring = true;
    window->setProperty("kumoRestoringWorkspace", true);
    const auto serial = ++restoreSerial;
    for(auto dock:window->findChildren<QDockWidget*>())
      if(auto controls=dock->findChild<QObject*>("kumoPanelWindowControls",Qt::FindDirectChildrenOnly))
        static_cast<PanelWindowControls*>(controls)->clearDocumentState();
    if (mode == "engrave")
      openEngravingTools(window);
    current = mode;
    window->setProperty("kumoWorkspaceView", mode);
    window->setProperty("kumoEditorLayout", studio ? "studio/"+mode : mode);
    const bool fullEditor = studio && editorWorkspace();
    const auto activeTools=fullEditor ? QVariantMap{} : DocumentSettings().value(key(mode+"/toolStates")).toMap();
    for(auto it=activeTools.cbegin();it!=activeTools.cend();++it)
      if(auto action=toolAction(it.key()))if(action->isCheckable()&&action->isChecked()!=it.value().toBool())action->trigger();
    if (!fullEditor) for(const auto& name:DocumentSettings().value(key(mode+"/tools")).toStringList()) {
      if(name=="performance-editor") {if(!window->performanceEditor())window->showPerformanceEditor(true);continue;}
      auto action=toolAction(name);
      if(activeTools.contains(name)&&action&&action->isChecked()==activeTools.value(name).toBool())continue;
      if(action) {if(action->isCheckable())action->setChecked(false);action->trigger();}
    }
    syncScoreLayout();
    const auto state = DocumentSettings().value(key(mode + "/layout")).toByteArray();
    auto initialState = state;
    if (initialState.isEmpty() && !editorWorkspace()) {
      if (mode!="arrange")
        initialState=DocumentSettings().value(key("arrange/layout")).toByteArray();
      if (initialState.isEmpty() && studio)
        initialState=DocumentSettings().value("personalWorkspaceViews/arrange/layout").toByteArray();
      if (initialState.isEmpty() && bar) initialState=classicStartup;
    }
    const bool visible =
        !editorWorkspace() || DocumentSettings().value(key(mode+"/showScore"), false).toBool();
    // Dock sizes must be restored with the destination score area present.
    // A hidden DAW centre otherwise lets side docks consume its space.
    showScore(visible);
    if (editorWorkspace()) {
#ifdef SCRIPT_INTERFACE
      if (mode=="transcribe" && window->currentScore() &&
          !window->currentScore()->masterScore()->metaTag("kumo.reference").isEmpty())
        referenceTransport(true);
#endif
      window->showPerformanceEditor(true);
    }
    if (!initialState.isEmpty()) {
      window->restoreState(initialState, 1);
      const auto docks=DocumentSettings().value(key(mode+"/dockVisibility")).toMap();
      if (!fullEditor && !docks.isEmpty())
        for (auto dock : window->findChildren<QDockWidget*>(QString(),Qt::FindDirectChildrenOnly)) {
          if (dock->objectName().isEmpty()) continue;
          const bool shown=docks.value(dock->objectName(),false).toBool();
          if (shown == dock->isHidden()) dock->setVisible(shown);
        }
    }
    if (fullEditor) {
      for (auto dock:window->findChildren<QDockWidget*>(QString(),Qt::FindDirectChildrenOnly))
        if (dock->objectName()!="performanceEditorDock" &&
            !dock->objectName().startsWith("kumoEditorArea/")) dock->hide();
      if(auto dock=window->findChild<QDockWidget*>("performanceEditorDock")) {
        if (dock->isFloating()) dock->setFloating(false);
        dock->show();
        dock->raise();
      }
    } else if (initialState.isEmpty() && editorWorkspace()) {
      for (auto dock : window->findChildren<QDockWidget *>()) {
        const bool summary =
            dock->property("kumoPanelGroup").toString() == "harmonySummary" ||
            (window->dockWidgetArea(dock) == Qt::TopDockWidgetArea &&
             dock->objectName().contains("HarmonyAssistant"));
        if (dock->objectName() != "performanceEditorDock" && (!summary || mode=="transcribe"))
          dock->hide();
      }
    }
    if (bar && !editorWorkspace() && !activeTools.contains("performance-editor") &&
        DocumentSettings().value(key(mode+"/tools")).toStringList().indexOf("performance-editor")<0)
      if (auto dock=window->findChild<QDockWidget *>("performanceEditorDock"))
        dock->hide();
    if (editorWorkspace() && !visible)
      if (auto dock=window->findChild<QDockWidget *>("performanceEditorDock")) {
        if (state.isEmpty() && dock->isFloating()) dock->setFloating(false);
        if (dock->isHidden()) dock->show();
        dock->raise();
      }
    if (auto tools = window->findChild<QDockWidget*>("kumoEngravingTools"))
      tools->setVisible(mode == "engrave" && (state.isEmpty() || !tools->isHidden()));
    if (auto video = window->findChild<QDockWidget *>("kumoPanel/score-video"))
      video->setVisible(!fullEditor && DocumentSettings().value(key(mode + "/videoVisible"), mode == "post").toBool());
    if (state.isEmpty() && mode == "engrave")
      if (auto dock = window->findChild<QDockWidget *>("performanceEditorDock"))
        dock->hide();
    if (state.isEmpty() && (mode == "daw" || mode == "engrave"))
      if (auto input = window->findChild<QToolBar *>("entry-tools"))
        input->hide();
    restoreToolbars();
    scoreComparison->setEnabled(editorWorkspace());
    restoreStudioBar();
    {
      QSignalBlocker block(scoreComparison);
      scoreComparison->setChecked(visible);
    }
    showScore(visible, state.isEmpty());
    if (window->QWidget::layout())
      window->QWidget::layout()->activate();
    if (!fullEditor) {
      restoreSideWidths(mode);
      restoreBottom(mode);
    }
    // Inner splitters and the score transform settle once, with no deferred
    // outer dock resizes that could race the next workspace.

    const QPointer<ScoreView> targetView = window->currentScoreView();
    QTimer::singleShot(0, this, [this, mode, serial, targetView] {
      if (window && current == mode && restoreSerial == serial) {
        if (auto editor = window->findChild<PerformanceEditor*>())
          settleEditorAreaLayout(editor);
        const auto panels=DocumentSettings().value(key(mode+"/panels")).toMap();
        for(auto dock:window->findChildren<QDockWidget*>())
          if ((!studio || !editorWorkspace() || dock->objectName().startsWith("kumoEditorArea/")) && panels.contains(dock->objectName()))
          if(auto controls=dock->findChild<QObject*>("kumoPanelWindowControls",Qt::FindDirectChildrenOnly))
            static_cast<PanelWindowControls*>(controls)->restoreDocumentState(panels.value(dock->objectName()).toMap());
        const auto scoreView=DocumentSettings().value(scoreViewKey()).toMap();
        if(!scoreView.isEmpty() && targetView && targetView == window->currentScoreView()) {
          auto view = targetView.data();
          auto zoom=view->logicalZoom();zoom.level=scoreView.value("zoom",zoom.level).toDouble();
          zoom.index=ZoomIndex(scoreView.value("zoomIndex",int(zoom.index)).toInt());
          view->setLogicalZoom(zoom);view->setOffset(scoreView.value("x").toDouble(),scoreView.value("y").toDouble());
        }
        restoring = false;
        window->setProperty("kumoRestoringWorkspace", false);
      }
    });
    selected->setChecked(true);
    updateButtons();
    if (auto view = window->currentScoreView())
      view->update();
    changing = false;
    DocumentSettings().setValue(key("current"), current);
  }
  bool playKey(bool scoreCommand) {
    return studio && bar && bar->isVisible() && bar->playKey(scoreCommand);
  }
  void editorClosed() {
    if (studio && !changing && !restoring && editorWorkspace()) activate("arrange");
  }
  void returnToScore() {
    if (!window)
      return;
    if (editorWorkspace())
      activate("arrange");
    window->centralWidget()->show();
    window->raise();
    window->activateWindow();
    if (auto view = window->currentScoreView())
      view->setFocus();
  }
};
QPointer<WorkspaceViews> views;
WorkspaceViews *controller(MuseScore *main = nullptr) {
  if (!main)
    main = mscore;
  if (!views && main)
    views = new WorkspaceViews(main);
  return views;
}
} // namespace
bool studioPlayKey(bool scoreCommand) {
  return views && views->playKey(scoreCommand);
}
void syncWorkingScoreLayout(MuseScore* window) {
  if (window && views)
    views->syncScoreLayout();
}
void addWorkspaceViews(QMenu *menu) {
  if (auto instance = controller(
          qobject_cast<MuseScore *>(menu ? menu->parentWidget() : nullptr)))
    instance->addMenu(menu);
}
void addWorkspaceSelector(QToolBar *toolbar) {
  addSystemLockSelector(toolbar);
  if (auto instance = controller(qobject_cast<MuseScore *>(
          toolbar ? toolbar->parentWidget() : nullptr)))
    instance->addButton(toolbar);
}
void addVisibleScoreFollow(QToolBar *toolbar) {
  if (toolbar && personalFeaturesEnabled()) {
    auto action = getAction("pan");
    QToolButton *button = nullptr;
    QAction *before = nullptr;
    const auto actions = toolbar->actions();
    for (int i=0; i<actions.size(); ++i) {
      auto current = qobject_cast<QToolButton*>(toolbar->widgetForAction(actions[i]));
      if (!current) continue;
      if (current->defaultAction() == action) button = current;
      if (current->defaultAction() == getAction("play") && i+1<actions.size()) before=actions[i+1];
    }
    const bool created = !button;
    if (created) button = new QToolButton(toolbar);
    button->setObjectName("kumoVisibleScoreFollow");
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
    button->setIconSize(toolbar->iconSize());
    button->setToolTip(QObject::tr("跟随谱面：播放时将当前谱行移入可见区域；保留当前缩放。"));
    button->setAccessibleName(QObject::tr("跟随谱面"));
    auto updateIcon = [button] { button->setIcon(personalToolIcon("kumo-score-follow")); };
    QObject::connect(action, &QAction::changed, button, updateIcon);
    QObject::connect(toolbar, &QToolBar::iconSizeChanged, button, &QToolButton::setIconSize);
    updateIcon();
    if (created) toolbar->insertWidget(before, button);
  }
}
QRect playbackScoreViewport(const ScoreView *view) {
  if (!view || !view->isVisible())
    return {};
  // A dock can reduce the visible central area before the score view is resized.
  // Keep all coordinates local to the view, including clipping by its ancestors.
  QRect visible = view->rect();
  for (auto parent = view->parentWidget(); parent; parent = parent->parentWidget()) {
    visible &= QRect(view->mapFrom(parent, QPoint()), parent->size());
    if (parent->isWindow())
      break;
  }
  visible &= view->visibleRegion().boundingRect();
  return visible;
}
void finishToolFullscreen(QMainWindow *window) {
  if (!window)
    return;
  for (auto dock : window->findChildren<QDockWidget*>())
    if (auto action = dock->findChild<QAction*>("kumoPanelFullscreen"))
      if (action->isChecked())
        action->setChecked(false);
  if (window->layout())
    window->layout()->activate();
}
void ensureEditorAreas(QSplitter *splitter) {
  if (!splitter || splitter->height() < 40)
    return;
  auto sizes = splitter->sizes();
  bool changed = false;
  splitter->setChildrenCollapsible(false);
  for (int index = 0; index < splitter->count(); ++index) {
    splitter->setCollapsible(index, false);
    if (!splitter->widget(index)->isHidden() && sizes[index] < 2) {
      sizes[index] = 80;
      changed = true;
    }
  }
  if (changed)
    splitter->setSizes(sizes);
}
QIcon personalToolIcon(const QString &key) {
  static const QStringList supported{
      "kumo-system-lock", "kumo-vst", "harmony-assistant", "reference-player",
      "performance-expression", "kumo-spectrum", "arrangement-suggestions", "kumo-rhythm",
      "kumo-roll-writing", "kumo-ai-connection", "kumo-score-follow"};
  if (!supported.contains(key))
    return QIcon();
  QPixmap image(96, 96);
  image.setDevicePixelRatio(4);
  image.fill(Qt::transparent);
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing);
  const auto ink = qApp->palette().color(QPalette::WindowText);
  const auto accent = qApp->palette().color(QPalette::Highlight);
  p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  if (key == "kumo-score-follow") {
    p.drawRoundedRect(QRectF(3, 4, 18, 16), 1, 1);
    for (int y : {8, 12, 16}) p.drawLine(6, y, 18, y);
    p.setPen(QPen(accent, 2, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(11, 6, 11, 18);
    p.drawLine(14, 7, 17, 10);
    p.drawLine(17, 10, 14, 13);
  } else if (key == "kumo-system-lock") {
    p.drawLine(3, 6, 21, 6);
    p.drawLine(3, 10, 21, 10);
    p.drawLine(3, 14, 9, 14);
    p.setPen(QPen(accent, 1.5));
    p.drawRoundedRect(QRectF(11, 13, 9, 8), 1, 1);
    p.drawArc(QRectF(13, 8, 5, 9), 0, 180 * 16);
  } else if (key == "kumo-vst") {
    p.drawRoundedRect(QRectF(3, 10, 18, 11), 1, 1);
    for (int x : {7, 11, 15, 19}) p.drawLine(x, 16, x, 21);
    for (int x : {5, 9, 15}) p.fillRect(QRectF(x, 10, 2, 6), ink);
    p.setPen(QPen(accent, 1.5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(10, 2, 10, 5); p.drawLine(14, 2, 14, 5);
    p.drawRoundedRect(QRectF(8, 5, 8, 3), 1, 1);
    p.drawLine(12, 8, 12, 10);
  } else if (key == "harmony-assistant") {
    for (int y : {8, 12, 16}) {
      p.setBrush(ink);
      p.drawEllipse(QRectF(5, y, 5, 3));
    }
    p.drawLine(10, 5, 10, 17);
    p.setPen(QPen(accent, 1.5));
    p.drawLine(15, 7, 20, 7);
    p.drawLine(15, 12, 20, 12);
  } else if (key == "reference-player") {
    const int heights[] = {4, 8, 14, 8, 18, 10, 6, 12, 4};
    for (int i = 0; i < 9; ++i)
      p.drawLine(QPointF(4+i*2,12-heights[i]/2.), QPointF(4+i*2,12+heights[i]/2.));
  } else if (key == "performance-expression") {
    for (int i = 0; i < 4; ++i) {
      const int heights[] = {8, 16, 12, 6};
      p.fillRect(QRectF(4+i*5, 20-heights[i], 3, heights[i]), i == 1 ? accent : ink);
    }
  } else if (key == "kumo-spectrum") {
    p.setPen(QPen(ink, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawRoundedRect(QRectF(3,4,18,16),1,1);
    for (int row=0;row<4;++row) {
      auto color=row%2?accent:ink;
      color.setAlpha(row==0?140:220);
      p.fillRect(QRectF(6,7+row*3, row%2?12:8,1.5),color);
    }
  } else if (key == "kumo-rhythm") {
    p.setBrush(ink);
    p.drawEllipse(QRectF(3, 13, 5, 3));
    p.drawEllipse(QRectF(14, 13, 5, 3));
    p.drawLine(8, 14, 8, 4);
    p.drawLine(19, 14, 19, 4);
    p.drawLine(8, 4, 19, 4);
    p.setPen(QPen(accent, 1.5));
    for (int x : {5, 11, 17})
      p.drawLine(x, 19, x, 21);
  } else if (key == "kumo-roll-writing") {
    p.fillRect(QRectF(3, 5, 9, 3), ink);
    p.fillRect(QRectF(3, 11, 5, 3), ink);
    p.setPen(QPen(accent, 2.5, Qt::SolidLine, Qt::SquareCap));
    p.drawLine(10, 18, 19, 9);
    p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(8, 20, 10, 18);
  } else if (key == "kumo-ai-connection") {
    p.drawRoundedRect(QRectF(3, 4, 18, 13), 3, 3);
    p.drawLine(7, 17, 7, 21);
    p.drawLine(7, 21, 12, 17);
    p.setPen(QPen(accent, 2.5, Qt::SolidLine, Qt::RoundCap));
    for (int x : {7, 12, 17})
      p.drawPoint(x, 10);
  } else {
    // A note under a magnifier: inspect the actual writing.
    p.setBrush(ink); p.drawEllipse(QRectF(3,16,6,4));
    p.drawLine(9,5,9,18); p.setBrush(Qt::NoBrush);
    p.setPen(QPen(accent,1.5,Qt::SolidLine,Qt::RoundCap));
    p.drawEllipse(QRectF(12,4,8,8)); p.drawLine(19,11,22,15);
  }
  p.end();
  // The native toolbar, tabs and QML provider share this centred 24-unit canvas.
  const auto pixels=image.toImage();
  QRect bounds;
  for(int y=0;y<pixels.height();++y)for(int x=0;x<pixels.width();++x)
    if(qAlpha(pixels.pixel(x,y))) bounds|=QRect(x,y,1,1);
  if(bounds.isEmpty()) return {};
  auto glyph=pixels.copy(bounds).scaled(QSize(80,80),Qt::KeepAspectRatio,Qt::SmoothTransformation);
  glyph.setDevicePixelRatio(1);
  QPixmap centred(96,96);centred.fill(Qt::transparent);
  {QPainter draw(&centred);draw.drawImage(QPoint((96-glyph.width())/2,(96-glyph.height())/2),glyph);}
  centred.setDevicePixelRatio(4);
  return QIcon(centred);
}
void addEditorDockActions(QDockWidget *dock) {
  if (!dock || dock->property("kumoDockActions").toBool())
    return;
  dock->setProperty("kumoDockActions", true);
  auto windows = installPanelWindowControls(dock);
  const Qt::DockWidgetAreas areas =
      Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::TopDockWidgetArea |
      Qt::BottomDockWidgetArea;
  dock->setAllowedAreas(areas);
  auto floating = new QAction(QObject::tr("保持悬浮"), dock);
  floating->setCheckable(true);
  QObject::connect(
      floating, &QAction::toggled, dock, [dock, areas](bool locked) {
        if (locked)
          dock->setFloating(true);
        dock->setAllowedAreas(locked ? Qt::DockWidgetAreas(Qt::NoDockWidgetArea)
                                     : areas);
      });
  auto toScore = new QAction(QObject::tr("回到乐谱"), dock);
  QObject::connect(toScore, &QAction::triggered, dock, [dock, windows] {
    windows->fullscreenAction()->setChecked(false);
    dock->setProperty("kumoWindowTransition", false);
    if (dock->isFloating())
      dock->hide();
    if (auto instance = controller())
      instance->returnToScore();
  });
  dock->addActions({floating, toScore});
  dock->setContextMenuPolicy(Qt::ActionsContextMenu);
  auto title = new QWidget(dock);
  auto row = new QHBoxLayout(title);
  row->setContentsMargins(5, 1, 3, 1);
  row->setSpacing(3);
  auto name = new QLabel(dock->windowTitle(), title);
  name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  row->addWidget(name, 1);
  QObject::connect(dock, &QWidget::windowTitleChanged, name, &QLabel::setText);
  auto button = new QToolButton(title);
  button->setObjectName("performanceReturnToScore");
  auto setReturnIcon = [toScore] {
    const auto pen = QApplication::palette().color(QPalette::WindowText);
    QPixmap glyph(36,36);
    glyph.fill(Qt::transparent);
    QPainter painter(&glyph);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(2,2);
    painter.setPen(QPen(pen,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    painter.drawPolyline(QPolygonF() << QPointF(7,4) << QPointF(2,9) << QPointF(7,14));
    painter.drawLine(QPointF(3,9),QPointF(15,9));
    painter.end();
    glyph.setDevicePixelRatio(2);
    toScore->setIcon(QIcon(glyph));
  };
  setReturnIcon();
  QObject::connect(qApp,&QApplication::paletteChanged,dock,[setReturnIcon](const QPalette&){setReturnIcon();});
  button->setDefaultAction(toScore);
  button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  button->setAutoRaise(true);
  button->setVisible(dock->isFloating());
  row->addWidget(button);
  QObject::connect(dock, &QDockWidget::topLevelChanged, button,
                   &QWidget::setVisible);
  auto full = new QToolButton(title);
  full->setObjectName("kumoPanelFullscreenButton");
  full->setAutoRaise(true);
  full->setDefaultAction(windows->fullscreenAction());
  row->addWidget(full);
  auto minimize = new QToolButton(title);
  minimize->setObjectName("kumoPanelMinimizeButton");
  minimize->setAutoRaise(true);
  minimize->setDefaultAction(windows->minimizeAction());
  row->addWidget(minimize);
  auto detach = new QToolButton(title);
  detach->setAutoRaise(true);
  detach->setIcon(dock->style()->standardIcon(QStyle::SP_TitleBarNormalButton));
  detach->setToolTip(QObject::tr("悬浮／放回原位置"));
  row->addWidget(detach);
  QObject::connect(detach, &QToolButton::clicked, dock, [dock, floating, windows] {
    windows->fullscreenAction()->setChecked(false);
    if (dock->isFloating())
      floating->setChecked(false);
    dock->setFloating(!dock->isFloating());
  });
  auto close = new QToolButton(title);
  close->setAutoRaise(true);
  close->setIcon(dock->style()->standardIcon(QStyle::SP_TitleBarCloseButton));
  if (dock->objectName()=="performanceEditorDock")
    close->setObjectName("performanceCloseEditor");
  close->setToolTip(QObject::tr("关闭面板"));
  row->addWidget(close);
  QObject::connect(close, &QToolButton::clicked, dock, [dock, windows] {
    windows->fullscreenAction()->setChecked(false);
    if (dock->close() && dock->objectName()=="performanceEditorDock" && views) views->editorClosed();
  });
  dock->setTitleBarWidget(title);
}
} // namespace Ms

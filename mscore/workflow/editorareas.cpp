// SPDX-License-Identifier: GPL-2.0-or-later
#include "editorareas.h"
#include "mscore/musescore.h"
#include "mscore/scoreview.h"
#include "mscore/seq.h"
#include "mscore/shortcut.h"
#include <QApplication>
#include "mscore/performanceeditor/performanceeditor.h"
#include "mscore/performanceeditor/performanceview.h"
#include "mscore/performanceeditor/spectrumpane.h"
#include "panelwindowcontrols.h"
#include "workspaceviews.h"
#include "featuregate.h"
#include <QDockWidget>
#include <QDynamicPropertyChangeEvent>
#include <QEvent>
#include <QHash>
#include <QJSValue>
#include <QMenu>
#include <QPointer>
#include "mscore/workflow/documentsettings.h"
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabBar>
#include <QComboBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace Ms {
namespace {
void setEditorPanelTransport(QDockWidget* dock, QWidget* region) {
  const QPointer<QWidget> current = region;
  auto spectrum = [current]() -> SpectrumPane* {
    auto pane = qobject_cast<SpectrumPane*>(current.data());
    return current && !pane ? current->findChild<SpectrumPane*>() : pane;
  };
  auto expression = [current]() -> QObject* {
    if (!current)
      return nullptr;
    auto host = current->objectName() == "embeddedExpressionPage"
                   ? current.data() : current->findChild<QWidget*>("embeddedExpressionPage");
    return host ? host->property("root").value<QObject*>() : nullptr;
  };
  auto isExpressionPlaying = [expression] {
    auto root = expression();
    if (!root)
      return false;
    const auto value = root->property("playbackState");
    const auto playback = value.userType() == qMetaTypeId<QJSValue>()
                              ? value.value<QJSValue>().toVariant().toMap() : value.toMap();
    return playback.value("playing").toBool() || playback.value("preparing").toBool();
  };
  auto isScorePlaying = [current] {
    const auto editor = qobject_cast<PerformanceEditor*>(current.data());
    return editor && editor->score() && seq && seq->isPlaying() &&
           seq->score() == editor->score()->masterScore();
  };
  installPanelWindowControls(dock)->setTransport([spectrum, isExpressionPlaying, isScorePlaying] {
    auto pane = spectrum();
    return (pane && pane->sourceTransportActive()) || isExpressionPlaying() || isScorePlaying();
  }, [spectrum, expression, isExpressionPlaying, isScorePlaying] {
    if (auto pane = spectrum())
      pane->stopSourceTransport();
    if (isExpressionPlaying())
      QMetaObject::invokeMethod(expression(), "stopAudition");
    else if (isScorePlaying() && mscore && mscore->currentScoreView())
      mscore->currentScoreView()->cmd("play");
  });
}
class EditorAreas : public QObject {
  struct Area {
    QPointer<QWidget> widget;
    QPointer<QDockWidget> dock;
    QPointer<PerformanceCanvas> ruler;
    QAction *shown = nullptr, *floating = nullptr, *right = nullptr,
            *restore = nullptr;
    QString title;
    int order = 0, page = 0;
  };
  PerformanceEditor *editor;
  QSplitter *split;
  QTabBar *tabs;
  QList<Area> areas;
  bool updating = false, fitQueued = false;
  QPointer<QWidget> controlStrip;
  QPointer<QWidget> controlContent;
  void fitControls() {
    if (!controlStrip || !controlContent || controlStrip->isHidden()) return;
    auto layout=controlContent->layout();
    if (!layout) return;
    // The scroll area's sizeHint is cached even when its flow layout loses
    // two rows. Use the current content and the actual viewport width.
    auto detail = controlContent->findChild<QWidget*>("performanceDetailTools");
    auto top = layout->itemAt(0) ? layout->itemAt(0)->layout() : nullptr;
    const int width = qMax(1, controlStrip->width() - 4);
    const int rows = top && detail && detail->isHidden() ? top->heightForWidth(width)
                                                         : layout->heightForWidth(width);
    const int limit=workspace().startsWith("studio/") && rows>0 ? qBound(30,rows+4,120) : 120;
    if (controlStrip->maximumHeight()!=limit) controlStrip->setMaximumHeight(limit);
  }
  void queueFit() {
    if (fitQueued)
      return;
    fitQueued = true;
    QTimer::singleShot(0, this, [this] {
      fitQueued = false;
      fitControls();
      ensureEditorDockContent(editor);
    });
  }
  int inlinePage = 0;
  bool isDetachedPage(int page) const {
    for (const auto &area : areas)
      if (area.page == page && page > 0 && area.widget &&
          area.widget->property("kumoDetachedArea").toBool())
        return true;
    return false;
  }
  void keepInlinePage(int detachedPage) {
    if (!tabs || tabs->currentIndex() != detachedPage)
      return;
    const int target = inlinePage != detachedPage && !isDetachedPage(inlinePage)
                           ? inlinePage : 0;
    editor->setProperty("kumoActivatingDetachedTool", true);
    tabs->setCurrentIndex(target);
    editor->setProperty("kumoActivatingDetachedTool", false);
  }
  QString workspace() const {
    auto mode =
        mscore ? mscore->property("kumoEditorLayout").toString() : QString();
    return mode.isEmpty() ? QString("arrange") : mode;
  }
  QString visibilityKey(const QString& area, int page) const {
    const auto mode=workspace();
    if (mode.startsWith("studio/"))
      return "performanceEditor/pageArea/" + mode + "/" + QString::number(page) + "/" + area;
    return page==2 ? "performanceEditor/pageArea/2/" + area : "performanceEditor/area/" + area;
  }
  QString heightKey() const {
    return "performanceEditor/areaHeights/" + workspace() + "/" +
           QString::number(tabs ? tabs->currentIndex() : 0);
  }
  QString key(const Area &area) const {
    return "performanceEditor/detached/" + workspace() + "/" +
           area.widget->objectName();
  }

  void saveHeights() {
    if (updating)
      return;
    QVariantMap values;
    const auto sizes = split->sizes();
    for (int i = 0; i < split->count(); ++i)
      if (!split->widget(i)->isHidden())
        values[split->widget(i)->objectName()] = sizes[i];
    DocumentSettings().setValue(heightKey(), values);
  }
  void updateChecks(Area &area) {
    if (!area.widget)
      return;
    const bool outside = area.dock && area.widget->parentWidget() == area.dock;
    const bool visible =
        outside ? area.dock->isVisible() : !area.widget->isHidden();
    if (area.widget->objectName() == "performanceWorkflowPanel")
      if (auto button =
              editor->findChild<QToolButton *>("performanceWorkflowToggle")) {
        QSignalBlocker guard(button);
        button->setChecked(visible);
      }
    QSignalBlocker block(area.shown);
    area.shown->setChecked(visible);
    area.restore->setEnabled(outside);
    area.floating->setEnabled(true);
    area.floating->setText(outside?tr("放回编辑器"):
        area.widget->objectName()=="transcriptionSpectrumPane"?tr("独立频谱"):tr("独立%1").arg(area.title));
    area.right->setEnabled(!outside || area.dock->isFloating());
  }
  void showTools(bool expanded) {
    for (const char* name : {"performanceTrackFilter","performanceKeyboardMode","performanceVelocityArrangement",
                             "performanceGroupVelocity","performanceDragSensitivity",
                             "performanceDetailTools"}) {
      auto control=editor->findChild<QWidget*>(name);
      if (!control) continue;
      const auto parameter=editor->findChild<QComboBox*>("performanceParameter");
      const bool velocityOnly=control->objectName()=="performanceVelocityArrangement" ||
                              control->objectName()=="performanceGroupVelocity";
      control->setVisible(expanded && (!velocityOnly || !parameter || !parameter->currentIndex()));
    }
  }
  void arrangeTools(QWidget* header, int page) {
    const bool studio = workspace().startsWith("studio/");
    const bool compact = studio && page == 0;
    if (auto tool = editor->findChild<QComboBox*>("performanceTool")) {
      tool->setProperty("studioSegmented", compact);
      tool->setVisible(!compact && tool->isEnabled());
    }
    if (auto play = editor->findChild<QToolButton*>("performancePlay"))
      play->setVisible(!studio || editor->window() != mscore);
    if (auto modes = editor->findChild<QWidget*>("performanceDrawModes")) {
      const QString style = compact ? QStringLiteral(
        "#performanceDrawModes {background:#151920;border-radius:5px;}"
        "#performanceDrawModes QToolButton {padding:0 6px;border:none;background:transparent;}"
        "#performanceDrawModes QToolButton:hover {background:#2D3440;}"
        "#performanceDrawModes QToolButton:checked {background:#2B4460;color:#A6D4FF;}") : QString();
      if (modes->styleSheet() != style) {
        modes->setAttribute(Qt::WA_StyledBackground,compact);
        modes->setStyleSheet(style);
        const int margin = compact ? 2 : 0;
        modes->layout()->setContentsMargins(margin,margin,margin,margin);
      }
    }
    auto toggle = header->findChild<QToolButton*>("studioMoreTools");
    if (!toggle && !compact) return;
    if (!toggle) {
      toggle = new QToolButton(header);
      toggle->setObjectName("studioMoreTools");
      toggle->setText(tr("更多编辑工具"));
      toggle->setToolTip(tr("展开谱表／声部筛选、力度写入、显示、分区、拖动灵敏度和跟随设置"));
      toggle->setCheckable(true);
      auto layout=static_cast<QHBoxLayout*>(header->layout());
      layout->insertWidget(layout->count()-1,toggle);
      connect(toggle,&QToolButton::clicked,this,[this](bool checked){
        DocumentSettings().setValue("performanceEditor/moreTools/"+workspace(),checked);
        showTools(checked);
      });
    }
    toggle->setVisible(compact);
    toggle->setChecked(compact && DocumentSettings().value("performanceEditor/moreTools/"+workspace(),false).toBool());
    showTools(!compact || toggle->isChecked());
  }
  // The spectrum is the main canvas in Studio. Move the widget, keeping
  // its zoom, transport and focus; on exit put it back in classic order.
  void placeSpectrum(QWidget* spectrum, bool first) {
    if (split->indexOf(spectrum)<0) return;
    int index=0;
    if (!first) {
      const auto order=spectrum->property("kumoAreaOrder").toInt();
      for (int i=0;i<split->count();++i)
        if (split->widget(i)->property("kumoAreaOrder").toInt()<order) ++index;
    }
    if (split->indexOf(spectrum)!=index)
      split->insertWidget(index,spectrum);
  }
  void applyPage() {
    if (updating)
      return;
    updating = true;
    const int page = tabs ? tabs->currentIndex() : 0;
    if (!isDetachedPage(page))
      inlinePage = page;
    const auto heights =
        DocumentSettings()
            .value(heightKey(),
                   DocumentSettings().value("performanceEditor/areaHeights/" +
                                     QString::number(page)))
            .toMap();
    for (auto &area : areas) {
      if (!area.widget || area.widget->property("kumoDetachedArea").toBool()) {
        updateChecks(area);
        continue;
      }
      if (page != 3) {
        const bool common = area.page == 0;
        const bool workflow =
            area.widget->objectName() == "performanceWorkflowPanel";
        bool visible =
            common ? page != 3 && !(page == 2 && area.widget->objectName() !=
                                                     "performanceNotesArea")
                   : page == area.page;
        const auto name=area.widget->objectName();
        const auto choice=visibilityKey(name,page);
        if (common && DocumentSettings().contains(choice))
          visible=DocumentSettings().value(choice).toBool();
        else if (common && page==2 && workspace()=="studio/transcribe")
          visible=false;
        else if (common && visible)
          visible=DocumentSettings().value("performanceEditor/area/"+name,!workflow).toBool();
        if (page==2 && name=="performanceNotesArea")
          if (auto display=editor->findChild<QComboBox*>("transcriptionDisplay"))
            if (display->currentIndex()==1) visible=true;
        area.widget->setVisible(visible);
        if (auto root = area.widget->property("root").value<QObject *>())
          root->setProperty("visible", visible);
      }
      updateChecks(area);
    }
#ifdef SCRIPT_INTERFACE
    const bool listen = workspace()=="studio/transcribe" && page==2 && !isDetachedPage(2);
    if (auto spectrum=editor->findChild<SpectrumPane*>("transcriptionSpectrumPane")) {
      placeSpectrum(spectrum,listen);
      spectrum->setStudioWorkspace(listen);
    }
    if (auto strip=editor->findChild<QWidget*>("performanceControlScroll"))
      strip->setVisible(!listen && page!=3);
    if (auto header=editor->findChild<QWidget*>("performancePageHeader")) {
      header->setVisible(!listen);
      arrangeTools(header,page);
    }
    if (auto footer=editor->findChild<QWidget*>("performanceFooter")) footer->setVisible(!listen);
    if (auto scroll=editor->findChild<QWidget*>("performanceTimeScroll")) {
      const auto notes=editor->findChild<QWidget*>("performanceNotesArea");
      scroll->setVisible(!listen || (notes && !notes->isHidden()));
    }
#endif
    auto sizes = split->sizes();
    for (int i = 0; i < split->count(); ++i)
      if (!split->widget(i)->isHidden() &&
          heights.contains(split->widget(i)->objectName()))
        sizes[i] =
            qMax(48, heights.value(split->widget(i)->objectName()).toInt());
#ifdef SCRIPT_INTERFACE
    if (listen && !heights.contains("performanceNotesArea")) {
      const int roll=split->indexOf(editor->findChild<QWidget*>("performanceNotesArea"));
      const int plot=split->indexOf(editor->findChild<QWidget*>("transcriptionSpectrumPane"));
      if (roll>=0 && plot>=0 && !split->widget(roll)->isHidden()) {
        // A newly shown pane has size zero. Give the keyboard useful space
        // below its tools while leaving most of the window for the spectrum.
        const int available=qMax(500,split->height());
        sizes[roll]=qBound(190,available/3,320);
        sizes[plot]=available-sizes.at(roll);
      }
    }
#endif
    split->setSizes(sizes);
    ensureEditorAreas(split);
    updating = false;
    queueFit();
  }
  void restore(int index, bool remember = true, bool geometry = true) {
    auto &area = areas[index];
    if (!area.widget || !area.dock ||
        !area.widget->property("kumoDetachedArea").toBool())
      return;
    area.widget->setProperty("kumoAreaMoving", true);
    installPanelWindowControls(area.dock)->fullscreenAction()->setChecked(false);
    if (geometry)
      DocumentSettings().setValue(key(area) + "/geometry", area.dock->saveGeometry());
    if (remember)
      DocumentSettings().setValue(key(area) + "/position", "editor");
    int insertion = 0;
    while (insertion < split->count() &&
           split->widget(insertion)->property("kumoAreaOrder").toInt() <
               area.order)
      ++insertion;
    area.widget->setProperty("kumoDetachedArea", false);
    area.widget->setProperty("kumoDetachedDock", QVariant());
    split->insertWidget(insertion, area.widget);
    area.dock->hide();
    if (area.ruler)
      area.ruler->hide();
    if (remember && mscore)
      mscore->showPerformanceEditor(true);
    if (remember && tabs && !(area.page==0 && workspace()=="studio/transcribe"))
      tabs->setCurrentIndex(area.page);
    applyPage();
    area.widget->setProperty("kumoAreaMoving", false);
  }
  void detach(int index, bool floating) {
    auto &area = areas[index];
    if (!area.widget || !mscore)
      return;
    area.widget->setProperty("kumoAreaMoving", true);
    if (tabs && area.page > 0)
      tabs->setCurrentIndex(
          area.page); // Build the existing tool before moving it.
    saveHeights();
    if (!area.dock) {
      area.dock = new QDockWidget(area.title, mscore);
      area.dock->setObjectName("kumoEditorArea/" + area.widget->objectName());
      area.dock->installEventFilter(this);
      addEditorDockActions(area.dock);
      if (area.page == 1 || area.page == 2)
        setEditorPanelTransport(area.dock, area.widget);
      mscore->addDockWidget(Qt::RightDockWidgetArea, area.dock);
      area.dock->addAction(area.restore);
      connect(area.dock, &QDockWidget::visibilityChanged, this, [this, index] {
        updateChecks(areas[index]);
        if (areas[index].widget &&
            areas[index].widget->property("kumoDetachedArea").toBool())
          if (auto root =
                  areas[index].widget->property("root").value<QObject *>())
            root->setProperty("visible", areas[index].dock->isVisible());
      });
      connect(area.dock, &QDockWidget::topLevelChanged, this,
              [this, index](bool outside) {
                auto &value = areas[index];
                if (!updating &&
                    value.widget->property("kumoDetachedArea").toBool())
                  DocumentSettings().setValue(key(value) + "/position",
                                       outside ? "floating" : "right");
                updateChecks(value);
              });
    }
    if (area.page == 0 && area.widget->objectName() == "performanceNotesArea" &&
        !area.ruler) {
      area.ruler = new PerformanceCanvas(editor, PerformanceSurface::Ruler);
      area.ruler->setObjectName("performanceDetachedNotesRuler");
      area.ruler->setProperty("performanceExtraRuler", true);
      area.ruler->installEventFilter(editor);
      qobject_cast<QVBoxLayout *>(area.widget->layout())
          ->insertWidget(0, area.ruler);
    }
    area.widget->setProperty("kumoDetachedArea", true);
    area.widget->setProperty(
        "kumoDetachedDock",
        QVariant::fromValue(static_cast<QObject *>(area.dock)));
    area.dock->setWidget(area.widget);
    if (tabs && area.page > 0)
      tabs->setCurrentIndex(0);
    if (floating) {
      area.dock->setFloating(true);
      const auto geometry =
          DocumentSettings().value(key(area) + "/geometry").toByteArray();
      if (geometry.isEmpty())
        area.dock->resize(760, 440);
      else
        area.dock->restoreGeometry(geometry);
    } else {
      area.dock->setFloating(false);
      const auto savedArea = Qt::DockWidgetArea(
          DocumentSettings()
              .value(key(area) + "/dockArea", int(Qt::RightDockWidgetArea))
              .toInt());
      const auto target = updating && (savedArea == Qt::LeftDockWidgetArea ||
                                       savedArea == Qt::TopDockWidgetArea ||
                                       savedArea == Qt::BottomDockWidgetArea)
                              ? savedArea
                              : Qt::RightDockWidgetArea;
      mscore->addDockWidget(target, area.dock);
      if (!updating && target == Qt::RightDockWidgetArea)
        for (auto other : mscore->findChildren<QDockWidget *>())
          if (other != area.dock && other->isVisible() &&
              !other->isFloating() && mscore->dockWidgetArea(other) == target) {
            mscore->tabifyDockWidget(other, area.dock);
            break;
          }
    }
    area.widget->show();
    if (area.ruler)
      area.ruler->show();
    area.dock->show();
    area.dock->raise();
    if (!updating) {
      DocumentSettings().setValue(key(area) + "/position",
                           floating ? "floating" : "right");
      DocumentSettings().setValue(key(area) + "/open", true);
    }
    area.widget->setProperty("kumoAreaMoving", false);
    applyPage();
    updateChecks(area);
  }

public:
  EditorAreas(PerformanceEditor *owner, QSplitter *splitter, QMenu *menu)
      : QObject(owner), editor(owner), split(splitter) {
    editor->installEventFilter(this);
    controlStrip=editor->findChild<QWidget*>("performanceControlScroll");
    controlContent=editor->findChild<QWidget*>("performanceToolbarContent");
    if (controlContent) controlContent->installEventFilter(this);
    tabs = editor->findChild<QTabBar *>("workflowExpressionTabs");
    if (tabs) {
      const auto tabBar = tabs;
      const auto updateIcons = [tabBar] {
        if (tabBar->count() > 0)
          tabBar->setTabIcon(0, QIcon(":/data/icons/performance-editor.svg"));
        const QStringList keys{"performance-expression", "kumo-spectrum", "kumo-rhythm"};
        for (int index = 1; index < tabBar->count() && index <= keys.size(); ++index)
          tabBar->setTabIcon(index, personalToolIcon(keys[index - 1]));
      };
      updateIcons();
      connect(qApp, &QGuiApplication::paletteChanged, tabs,
              [updateIcons](const QPalette &) { updateIcons(); });
    }
    menu->clear();
    const QHash<QString, QPair<QString, int>> names{
        {"performanceNotesArea", {tr("钢琴卷帘"), 0}},
        {"performanceParametersArea", {tr("力度／速度／踏板"), 0}},
        {"performanceWorkflowPanel", {tr("音轨／演奏对应"), 0}},
        {"embeddedExpressionPage", {tr("演奏表达"), 1}},
        {"transcriptionSpectrumPane", {tr("频谱扒谱"), 2}},
        {"rhythmWritingPane", {tr("写节奏"), 3}}};
    for (int order = 0; order < split->count(); ++order) {
      auto widget = split->widget(order);
      if (!names.contains(widget->objectName()))
        continue;
      split->setStretchFactor(order, 1);
      Area area;
      area.widget = widget;
      area.title = names.value(widget->objectName()).first;
      area.page = names.value(widget->objectName()).second;
      area.order = order;
      widget->setProperty("kumoAreaOrder", order);
      auto sub = menu->addMenu(area.title);
      area.shown = sub->addAction(tr("显示这个区域"));
      area.shown->setObjectName("editorArea/show/" + widget->objectName());
      area.shown->setCheckable(true);
      const QHash<QString,QString> actionKeys{{"performanceNotesArea","editor-float-notes"},
          {"performanceParametersArea","editor-float-parameters"},{"performanceWorkflowPanel","editor-float-workflow"},
          {"embeddedExpressionPage","editor-float-expression"},{"transcriptionSpectrumPane","editor-float-spectrum"},
          {"rhythmWritingPane","editor-float-rhythm"}};
      area.floating = getAction(actionKeys.value(widget->objectName()).toLatin1().constData());
      markPersonalAction(area.floating);
      sub->addAction(area.floating);
      area.right = sub->addAction(tr("放到右侧"));
      area.restore = sub->addAction(tr("放回编辑器"));
      area.floating->setProperty("editorAreaLegacyName","editorArea/float/"+widget->objectName());
      area.right->setObjectName("editorArea/right/" + widget->objectName());
      area.restore->setObjectName("editorArea/restore/" + widget->objectName());
      const int index = areas.size();
      areas.append(area);
      connect(area.right, &QAction::triggered, this,
              [this, index] { detach(index, false); });
      connect(area.restore, &QAction::triggered, this,
              [this, index] { restore(index); });
      connect(area.shown, &QAction::triggered, this,
              [this, index](bool visible) {
                auto &value = areas[index];
                if (value.widget->property("kumoDetachedArea").toBool()) {
                  value.dock->setVisible(visible);
                  DocumentSettings().setValue(key(value) + "/open", visible);
                } else {
                  if (visible && value.page > 0 && tabs)
                    tabs->setCurrentIndex(value.page);
                  value.widget->setVisible(visible);
                  if (value.page == 0) {
                    const int page = tabs ? tabs->currentIndex() : 0;
                    DocumentSettings().setValue(visibilityKey(value.widget->objectName(),page), visible);
                  }
                }
                if (value.page==0 && workspace()=="studio/transcribe") applyPage();
                ensureEditorAreas(split);
                updateChecks(value);
              });
      updateChecks(areas[index]);
    }
    auto reset = menu->addAction(tr("恢复区域高度"));
    connect(reset, &QAction::triggered, this, [this] {
      DocumentSettings().remove(heightKey());
      QList<int> sizes;
      for (int i = 0; i < split->count(); ++i)
        sizes.append(160);
      split->setSizes(sizes);
      applyPage();
    });
    connect(split, &QSplitter::splitterMoved, this, [this] { saveHeights(); });
    connect(menu, &QMenu::aboutToShow, this, [this] {
      for (auto &area : areas)
        updateChecks(area);
    });
    if (tabs) {
      connect(tabs, &QTabBar::currentChanged, this, [this] { applyPage(); });
      connect(tabs, &QTabBar::tabBarDoubleClicked, this, [this](int page) {
        if (page > 0)
          for (int index = 0; index < areas.size(); ++index)
            if (areas[index].page == page) {
              detach(index, true);
              break;
            }
      });
    }
    if (mscore)
      mscore->installEventFilter(this);
    connect(documentUiState(), &DocumentUiState::captureRequested, this, [this](Score*) { saveLayout(); });
    connect(documentUiState(), &DocumentUiState::scoreChanged, this, [this](Score* score) {
      if (score) restoreWorkspace();
    });
    const int initialPage = tabs ? tabs->currentIndex() : 0;
    QTimer::singleShot(0, this, [this, initialPage] {
      restoreWorkspace(tabs && tabs->currentIndex() != initialPage
                           ? tabs->currentIndex()
                           : -1);
    });
  }
  void restoreWorkspace(int requestedPage = -1) {
    updating = true;
    for (int index = 0; index < areas.size(); ++index)
      restore(index, false, false);
    const int page =
        requestedPage >= 0
            ? requestedPage
            : DocumentSettings()
                  .value("performanceEditor/activePage/" + workspace(), workspace()=="studio/transcribe" ? 2 : 0)
                  .toInt();
    if (tabs)
      tabs->setCurrentIndex(qBound(0, page, tabs->count() - 1));
    for (int index = 0; index < areas.size(); ++index) {
      const auto position =
          DocumentSettings().value(key(areas[index]) + "/position").toString();
      if (position == "floating" || position == "right") {
        const bool open =
            DocumentSettings().value(key(areas[index]) + "/open", true).toBool();
        detach(index, position == "floating");
        if (areas[index].dock)
          areas[index].dock->setVisible(open);
      }
    }
    if (tabs)
      tabs->setCurrentIndex(isDetachedPage(page) ? 0 : qBound(0, page, tabs->count() - 1));
    updating = false;
    applyPage();
  }

  void settleLayout() { applyPage(); }
  bool toggleFloating(const QString& name) {
    for (int index = 0; index < areas.size(); ++index)
      if (areas[index].widget && areas[index].widget->objectName() == name) {
        if (areas[index].widget->property("kumoDetachedArea").toBool())
          restore(index);
        else
          detach(index, true);
        return true;
      }
    return false;
  }
  void saveLayout() {
    if (updating)
      return;
    saveHeights();
    DocumentSettings().setValue("performanceEditor/activePage/" + workspace(),
                         tabs ? tabs->currentIndex() : 0);
    for (const auto &area : areas)
      if (area.widget && area.dock &&
          area.widget->property("kumoDetachedArea").toBool()) {
        const auto controls = installPanelWindowControls(area.dock)->documentState();
        const auto geometry = controls.value("fullscreen").toBool()
                                  ? controls.value("baseGeometry").toByteArray() : area.dock->saveGeometry();
        DocumentSettings().setValue(key(area) + "/geometry", geometry);
        DocumentSettings().setValue(key(area) + "/position",
                             area.dock->isFloating() ? "floating" : "right");
        if (mscore && !area.dock->isFloating())
          DocumentSettings().setValue(key(area) + "/dockArea",
                               int(mscore->dockWidgetArea(area.dock)));
      }
  }
  bool openArea(const QString &name) {
    for (auto &area : areas)
      if (area.widget && area.widget->objectName() == name) {
        if (area.page == 1 && tabs &&
            !area.widget->property("loaded").toBool()) {
          if (tabs->currentIndex() == 1)
            tabs->setCurrentIndex(0);
          tabs->setCurrentIndex(1);
        }
        if (openSaved(area.widget))
          return true;
        if (tabs && tabs->currentIndex()==2 && name=="performanceNotesArea" &&
            workspace()=="studio/transcribe")
          return setVisibleArea(name,true);
        if (tabs)
          tabs->setCurrentIndex(area.page);
        area.widget->show();
        if (auto root = area.widget->property("root").value<QObject *>())
          root->setProperty("visible", true);
        ensureEditorAreas(split);
        updateChecks(area);
        return true;
      }
    return false;
  }
  bool setVisibleArea(const QString &name, bool visible) {
    for (auto &area : areas)
      if (area.widget && area.widget->objectName() == name) {
        if (area.widget->property("kumoDetachedArea").toBool()) {
          area.dock->setVisible(visible);
          area.widget->setVisible(visible);
          DocumentSettings().setValue(key(area) + "/open", visible);
        } else {
          area.widget->setVisible(visible);
          if (area.page == 0)
            DocumentSettings().setValue(visibilityKey(name,tabs ? tabs->currentIndex() : 0),visible);
        }
        if (area.page==0 && workspace()=="studio/transcribe") applyPage();
        ensureEditorAreas(split);
        updateChecks(area);
        return true;
      }
    return false;
  }
  bool visible() const {
    for (const auto &area : areas)
      if (area.dock && area.dock->isVisible())
        return true;
    return false;
  }
  bool openSaved(QWidget *widget) {
    if (updating || widget->property("kumoAreaMoving").toBool())
      return false;
    for (int index = 0; index < areas.size(); ++index)
      if (areas[index].widget == widget) {
        if (widget->property("kumoDetachedArea").toBool()) {
          keepInlinePage(areas[index].page);
          areas[index].dock->show();
          areas[index].dock->raise();
          widget->show();
          DocumentSettings().setValue(key(areas[index]) + "/open", true);
          return true;
        }
        const auto position =
            DocumentSettings().value(key(areas[index]) + "/position").toString();
        if (position == "floating" || position == "right") {
          detach(index, position == "floating");
          return true;
        }
      }
    return false;
  }
  bool eventFilter(QObject *watched, QEvent *event) override {
    if (watched==controlContent.data() && (event->type()==QEvent::LayoutRequest || event->type()==QEvent::Resize))
      fitControls();
    if (watched == editor && (event->type() == QEvent::Show || event->type() == QEvent::Resize)) {
      queueFit();
      if (auto play = editor->findChild<QToolButton*>("performancePlay"))
        play->setVisible(!workspace().startsWith("studio/") || editor->window() != mscore);
    }
    if (watched == mscore && event->type() == QEvent::DynamicPropertyChange &&
        static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() ==
            "kumoEditorLayout") {
      restoreWorkspace();
    }

    if (event->type() == QEvent::Close && !updating)
      for (const auto &area : areas)
        if (area.dock == watched && area.widget)
          DocumentSettings().setValue(key(area) + "/open", false);
    return QObject::eventFilter(watched, event);
  }
  void updateRulers() const {
    for (const auto &area : areas)
      if (area.ruler && area.ruler->isVisible())
        area.ruler->update();
  }
  void release() {
    updating = true;
    for (int i = 0; i < areas.size(); ++i) {
      // The editor is being destroyed. Delete its external windows in place;
      // reparenting focused children here can enter Qt's dismantled focus chain.
      if (areas[i].dock) {
        disconnect(areas[i].dock, nullptr, this, nullptr);
        delete areas[i].dock;
      }
    }
  }
};
QHash<const PerformanceEditor *, QPointer<EditorAreas>> controllers;
} // namespace
void installEditorAreas(PerformanceEditor *editor, QSplitter *splitter,
                        QMenu *menu) {
  auto controller = new EditorAreas(editor, splitter, menu);
  if (auto dock = qobject_cast<QDockWidget*>(editor->parentWidget()))
    setEditorPanelTransport(dock, editor);
  controllers.insert(editor, controller);
  QObject::connect(editor, &QObject::destroyed,
                   [editor] { controllers.remove(editor); });
}
void releaseEditorAreas(PerformanceEditor *editor) {
  if (auto controller = controllers.value(editor))
    controller->release();
}
bool detachedEditorAreaVisible(const PerformanceEditor *editor) {
  auto controller = controllers.value(editor);
  return controller && controller->visible();
}
void updateDetachedRulers(const PerformanceEditor *editor) {
  if (auto controller = controllers.value(editor))
    controller->updateRulers();
}
bool showDetachedEditorArea(QWidget *widget) {
  if (!widget)
    return false;
  for (auto controller : controllers)
    if (controller && controller->openSaved(widget))
      return true;
  return false;
}
} // namespace Ms

namespace Ms {
bool setEditorAreaVisible(PerformanceEditor *editor, const QString &name,
                          bool visible) {
  auto controller = controllers.value(editor);
  return controller && controller->setVisibleArea(name, visible);
}
} // namespace Ms

namespace Ms {
bool openEditorArea(PerformanceEditor *editor, const QString &name) {
  auto controller = controllers.value(editor);
  return controller && controller->openArea(name);
}
bool toggleEditorAreaFloating(PerformanceEditor* editor, const QString& name) {
  auto controller = controllers.value(editor);
  return controller && controller->toggleFloating(name);
}
void ensureEditorDockContent(PerformanceEditor *editor) {
  if (!editor || !editor->isVisible() || !editor->layout() || !mscore)
    return;
  editor->layout()->activate();
  editor->updateGeometry();
  QWidget *owner = editor->parentWidget();
  while (owner && !qobject_cast<QDockWidget *>(owner))
    owner = owner->parentWidget();
  auto dock = qobject_cast<QDockWidget *>(owner);
  if (!dock || dock->isFloating())
    return;
  const int frame = qMax(0, dock->height() - editor->height());
  // Wrapped controls need their height at the restored width. The unwrapped
  // minimum can leave the last splitter child below the visible editor.
  const int minimum = qMax(editor->minimumSizeHint().height(),
                          editor->layout()->minimumHeightForWidth(editor->width())) + frame;
  if (dock->height() < minimum)
    mscore->resizeDocks({dock}, {minimum}, Qt::Vertical);
}
void settleEditorAreaLayout(PerformanceEditor *editor) {
  if (auto controller = controllers.value(editor))
    controller->settleLayout();
  ensureEditorDockContent(editor);
}
void saveEditorAreaLayout(PerformanceEditor *editor) {
  if (auto controller = controllers.value(editor))
    controller->saveLayout();
}
} // namespace Ms

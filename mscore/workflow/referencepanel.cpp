// GPL-2.0-or-later. Native dock lifecycle; the media module is loaded on demand.
#include <QQmlComponent>
#include "referencepanel.h"
#include "paneldock.h"
#include "featuregate.h"
#include "aiconnection.h"
#include "referencepaths.h"
#include "referencefactory.h"
#include "panelwindowcontrols.h"
#include "workspaceviews.h"
#include "libmscore/score.h"
#include "mscore/musescore.h"
#include "mscore/shortcut.h"
#include "mscore/plugin/qmlpluginengine.h"
#include "mscore/plugin/qmlplugin.h"
#include "mscore/plugin/api/score.h"
#include <QJSValue>
#include <QAction>
#include <QDockWidget>
#include <QQuickView>
#include <QPointer>
#include <QMenu>
#include <QApplication>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSignalBlocker>
namespace Ms {namespace {
QPointer<QDockWidget> referenceDock;
QPointer<QmlPlugin> referenceRoot;
QPointer<QmlPluginEngine> referenceEngine;
const QString referenceTag = QStringLiteral("kumo.reference");

bool panelOwnsScore(Score* score)
{
 if(!score||!referenceRoot)return false;
 const auto value=referenceRoot->property("owner");auto object=value.canConvert<QJSValue>()?value.value<QJSValue>().toQObject():value.value<QObject*>();auto owner=qobject_cast<PluginAPI::Score*>(object);
 return owner && owner->score() && owner->score()->masterScore()==score->masterScore();
}
}
void flushReferencePanelForScore(Score* score){
 if(!panelOwnsScore(score))return;
 QMetaObject::invokeMethod(referenceRoot,"storeTrack",Qt::DirectConnection);
 QMetaObject::invokeMethod(referenceRoot,"saveScoreProject",Qt::DirectConnection);
}

ReferenceScoreSave::ReferenceScoreSave(Score* score, const QString& targetPath)
{
    if (!score || targetPath.isEmpty())
        return;
    _master = score->masterScore();
    const auto& tags = _master->metaTags();
    _hadReference = tags.contains(referenceTag);
    _previous = tags.value(referenceTag);
    auto document = QJsonDocument::fromJson(_previous.toUtf8()).toVariant().toMap();
    if (panelOwnsScore(score)) {
        QVariant captured;
        if (QMetaObject::invokeMethod(referenceRoot, "referenceProjectSnapshot", Qt::DirectConnection,
                                      Q_RETURN_ARG(QVariant, captured))) {
            if (captured.userType() == qMetaTypeId<QJSValue>())
                captured = captured.value<QJSValue>().toVariant();
            if (!captured.toMap().isEmpty())
                document = captured.toMap();
        }
    }
    if (document.value("schema").toInt() != 2)
        return;
    const auto sourcePath = _master->created() ? QString() : _master->fileInfo()->absoluteFilePath();
    const auto serialized = QJsonDocument::fromVariant(
        referenceDocumentForSave(document, sourcePath, targetPath)).toJson(QJsonDocument::Compact);
    if (serialized.size() > 4 * 1024 * 1024)
        return;
    _master->metaTags().insert(referenceTag, QString::fromUtf8(serialized));
    _staged = true;
}

ReferenceScoreSave::~ReferenceScoreSave()
{
    if (!_staged)
        return;
    if (_hadReference)
        _master->metaTags().insert(referenceTag, _previous);
    else
        _master->metaTags().remove(referenceTag);
}

void ReferenceScoreSave::accept()
{
    if (!_staged)
        return;
    _staged = false;
    if (panelOwnsScore(_master))
        QMetaObject::invokeMethod(referenceRoot, "rememberSavedReference", Qt::DirectConnection);
}

// Keep the transport document alive without a window. Only the explicit
// panel action attaches the existing item to a native Quick surface.
static void prepareReferenceSession(){
 if(referenceRoot || !mscore || !personalFeaturesEnabled())return;
 auto engine=new QmlPluginEngine;
 engine->setParent(mscore);
 const auto file=builtinPanelPath("ReferencePlayer");
 QQmlComponent component(engine,QUrl::fromLocalFile(file));
 auto root=qobject_cast<QmlPlugin*>(component.create());
 if(!root){
  mscore->showMessage(QObject::tr("原曲参考读取失败。")+component.errorString(),8000);
  engine->deleteLater();return;
 }
 referenceEngine=engine;
 referenceRoot=root;
 root->setParent(engine);
 root->setFilePath(QFileInfo(file).absolutePath());
 QObject::connect(mscore->getPluginEngine(),&QmlPluginEngine::endCmd,root,&QmlPlugin::endCmd);
 QObject::connect(qApp,&QCoreApplication::aboutToQuit,root,[root]{root->disposePanelForReload();});
 root->runPlugin();
}

static void createReferencePanel(bool visible){
 prepareReferenceSession();
 if (!referenceRoot || !referenceEngine || !visible) return;
 auto engine=referenceEngine.data();
 auto root=referenceRoot.data();
 auto view=new QQuickView(engine,nullptr);
 engine->setParent(view);
 root->setParent(nullptr);
 view->setResizeMode(QQuickView::SizeRootObjectToView);
 view->setContent(QUrl::fromLocalFile(builtinPanelPath("ReferencePlayer")),nullptr,root);
 view->setProperty("studioSurface","audio");
 auto dock=new QDockWidget(QObject::tr("原曲参考"),mscore);referenceDock=dock;
 auto container=QWidget::createWindowContainer(view);
 container->setMinimumSize(0,0);container->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
 dock->setWidget(container);dock->setMinimumSize(270,96);
 addEditorDockActions(dock);
 const QPointer<QmlPlugin> panel = root;
 installPanelWindowControls(dock)->setTransport([] {
     auto project = referenceProject();
     if (!project || !project->property("playing").toBool())
         return false;
     const auto owner = project->property("workflowPlaybackOwner").toString();
     return owner.isEmpty() || owner == "reference-panel" || project->property("joint").toBool();
 }, [panel] {
     if (panel)
         QMetaObject::invokeMethod(panel.data(), "stopJoint");
 });
 const bool restored=arrangeWorkflowDock(mscore,dock,"ReferencePlayer_MS3","bottomTools",Qt::BottomDockWidgetArea);
 QObject::connect(root,&QObject::destroyed,dock,&QObject::deleteLater);
 root->attachPanelDock(dock);
 auto action=getAction("reference-player");
 QObject::connect(dock,&QDockWidget::visibilityChanged,action,[action](bool shown){QSignalBlocker block(action);action->setChecked(shown);});
 QObject::connect(dock,&QObject::destroyed,action,[action]{QSignalBlocker block(action);action->setChecked(false);});
 view->setColor(QApplication::palette().color(QPalette::Window));
 dock->setVisible(visible);
 if(visible){
  dock->raise();
  if(!restored)mscore->resizeDocks({dock},{350},Qt::Vertical);
 }
}
QObject* referenceTransport(bool prepare){
 if(!referenceRoot && prepare)prepareReferenceSession();
 return referenceRoot.data();
}
void showReferencePanel(bool visible){
 if(!mscore || !personalFeaturesEnabled())return;
 if(referenceDock&&referenceRoot){
  referenceDock->setVisible(visible);
  if(visible){referenceDock->raise();referenceRoot->focusPanel();}
 }else if(visible)createReferencePanel(true);
}
void addReferencePanelAction(QMenu* menu){
 auto action=getAction("reference-player");action->setCheckable(true);markPersonalAction(action);menu->addAction(action);
}
}

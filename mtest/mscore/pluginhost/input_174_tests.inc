// GPL-2.0-or-later. Native dispatch stays on the test process's private desktop.
#ifdef Q_OS_WIN
namespace {
class ReflowOnParameterFocus174 : public QObject {
    PerformanceEditor* editor;
public:
    bool fired=false;
    explicit ReflowOnParameterFocus174(PerformanceEditor* value):editor(value){}
    bool eventFilter(QObject*,QEvent* event) override {
        if(event->type()==QEvent::FocusIn&&!fired) {
            fired=true;
            // Changing focus may refresh the inspector and reflow the score.
            // This invokes the same layout notification as a real score reflow.
            editor->layoutChanged();
        }
        return false;
    }
};
}
#endif
void TestPluginHost::velocityFocusAndSelection174()
{
#ifndef Q_OS_WIN
    QSKIP("Windows widget dispatch");
#else
    auto main=Ms::mscore;guiScaling=1.;MuseScore::updateUiStyleAndTheme();
    if(!WorkspacesManager::currentWorkspace())WorkspacesManager::initCurrentWorkspace();
    auto score=performanceScore123(_settings.filePath("velocity-focus174.mscx"),2);QVERIFY(score);
    main->setCurrentScoreView(main->appendScore(score));main->resize(1360,940);main->show();
    main->showPerformanceEditor(true);auto editor=main->performanceEditor();
    editor->findChild<QComboBox*>("performanceScope")->setCurrentIndex(2);
    editor->findChild<QComboBox*>("performanceAxis")->setCurrentIndex(0);
    editor->fit();QTest::qWait(100);
    auto canvas=editor->findChild<QWidget*>("performanceParameterCanvas");QVERIFY(canvas&&canvas->isVisible());
    auto view=main->currentScoreView();
    view->setFocus();
    QTRY_VERIFY_WITH_TIMEOUT(view->hasFocus(), 500);
    ReflowOnParameterFocus174 reflow(editor);canvas->installEventFilter(&reflow);
    const QPoint stem(PerformanceViewport::timelineStart,canvas->height()-PerformanceViewport::parameterPadding-2);
    nativeClick171(canvas,stem);
    if (!reflow.fired)
        qInfo() << "Parameter press" << canvas->size() << stem << canvas->visibleRegion().contains(stem)
                << main->childAt(canvas->mapTo(main,stem)) << QApplication::focusWidget();
    QVERIFY2(reflow.fired,"The click exercised the focus/reflow path");
    qInfo()<<"after focus/reflow and release"<<QWidget::mouseGrabber()<<implicitOwner171()<<QGuiApplication::mouseButtons();
    QVERIFY2(!QWidget::mouseGrabber(),"A layout change during a velocity press must not leave an ownerless mouse grab");
    QVERIFY(!implicitOwner171());
    auto button=editor->findChild<QToolButton*>("performanceAudition");QVERIFY(button);
    const bool before=button->isChecked();nativeClick171(button);QCOMPARE(button->isChecked(),!before);
    auto note=toChord(score->tick2segment(Fraction::fromTicks(480),false,SegmentType::ChordRest)->element(0))->upNote();
    nativeClick171(view,view->matrix().mapRect(note->canvasBoundingRect()).center().toPoint());
    QCOMPARE(score->selection().noteList().size(),size_t(1));QCOMPARE(score->selection().noteList().front(),note);
#endif
}
void TestPluginHost::velocityBoxPadding174()
{
#ifndef Q_OS_WIN
    QSKIP("Windows widget dispatch");
#else
    auto main=Ms::mscore;guiScaling=1.;MuseScore::updateUiStyleAndTheme();
    if(!WorkspacesManager::currentWorkspace())WorkspacesManager::initCurrentWorkspace();
    auto score=performanceScore123(_settings.filePath("velocity-box174.mscx"),2);QVERIFY(score);
    main->setCurrentScoreView(main->appendScore(score));main->resize(1360,940);main->show();
    main->showPerformanceEditor(true);auto editor=main->performanceEditor();
    main->resizeDocks({main->findChild<QDockWidget*>("performanceEditorDock")},{560},Qt::Vertical);
    editor->findChild<QComboBox*>("performanceScope")->setCurrentIndex(2);
    editor->fit();QTest::qWait(100);
    auto canvas=editor->findChild<QWidget*>("performanceParameterCanvas");QVERIFY(canvas&&canvas->isVisible());
    const QPoint from(PerformanceViewport::timelineStart-10,3),to(canvas->width()-4,canvas->height()-3);
    NativeModifiers171 keyboard;POINT client;auto window=inputWindow171(canvas,from,&client);
    SendMessageW(window,WM_RBUTTONDOWN,MK_RBUTTON,MAKELPARAM(client.x,client.y));QTest::qWait(5);
    const auto global=canvas->mapToGlobal(to);POINT end{global.x(),global.y()};ScreenToClient(window,&end);
    SendMessageW(window,WM_MOUSEMOVE,MK_RBUTTON,MAKELPARAM(end.x,end.y));QTest::qWait(5);
    SendMessageW(window,WM_RBUTTONUP,0,MAKELPARAM(end.x,end.y));QTest::qWait(10);
    QCOMPARE(score->selection().noteList().size(),size_t(10));
    QVERIFY(!QWidget::mouseGrabber());QVERIFY(!implicitOwner171());
#endif
}
void TestPluginHost::scoreReleaseAcrossVelocityBand174()
{
#ifndef Q_OS_WIN
    QSKIP("Windows widget dispatch");
#else
    auto main=Ms::mscore;guiScaling=1.;MuseScore::updateUiStyleAndTheme();
    if(!WorkspacesManager::currentWorkspace())WorkspacesManager::initCurrentWorkspace();
    auto score=performanceScore123(_settings.filePath("score-release174.mscx"),2);QVERIFY(score);
    main->setCurrentScoreView(main->appendScore(score));main->resize(1360,940);main->show();
    main->showPerformanceEditor(true);auto editor=main->performanceEditor();
    editor->findChild<QAction*>("performanceBandPosition0")->trigger();editor->setScoreBandEnabled(true);
    main->resizeDocks({main->findChild<QDockWidget*>("performanceEditorDock")},{280},Qt::Vertical);
    QTest::qWait(100);auto view=main->currentScoreView();view->grab();
    auto note=toChord(score->tick2segment(Fraction::fromTicks(0),false,SegmentType::ChordRest)->element(0))->upNote();
    const auto from=view->matrix().mapRect(note->canvasBoundingRect()).center().toPoint();
    NativeModifiers171 keyboard;POINT client;auto window=inputWindow171(view,from,&client);
    SendMessageW(window,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(client.x,client.y));QTest::qWait(5);
    QVERIFY(view->getEditData().buttons&Qt::LeftButton);
    // Release over the strip after a score press. The native score must receive
    // the matching release even though the pointer now lies over the strip.
    const QPoint to(from.x()+24,view->height()-36);auto global=view->mapToGlobal(to);
    POINT end{global.x(),global.y()};ScreenToClient(window,&end);
    SendMessageW(window,WM_LBUTTONUP,0,MAKELPARAM(end.x,end.y));QTest::qWait(5);
    qInfo()<<"score button state after release over band"<<view->getEditData().buttons<<QWidget::mouseGrabber();
    QCOMPARE(view->getEditData().buttons,Qt::MouseButtons(Qt::NoButton));
#endif
}

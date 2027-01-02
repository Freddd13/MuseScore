// GPL-2.0-or-later. Playback, focus and restored piano failures from real use.
#include "mscore/workflow/editorareas.h"
#include "libmscore/tremolo.h"
#include <QBackingStore>
#include <QScrollBar>
#include <QScrollArea>
#include "mscore/palette.h"
#include "libmscore/trill.h"
#include "mscore/referenceaudio/spectrumfactory.h"
#include "mscore/performanceeditor/spectrumdisplay.h"
#include <QPluginLoader>
#include "libmscore/tie.h"
#include "libmscore/tuplet.h"
#include "libmscore/pedal.h"
#include "libmscore/spannermap.h"
#include "mscore/workflow/notationkeys.h"
#include "libmscore/arpeggio.h"
#include "libmscore/playbacktiming.h"
#include "mscore/workflow/documentsettings.h"
#include "libmscore/performancetiming.h"
#include "mscore/workflow/pianotouch.h"
#include "audio/vst/plugin.h"
#include "mscore/workflow/sharedpiano.h"

void TestPluginHost::referenceSpaceRelease176()
{
    auto main = Ms::mscore;
    auto score = main->readScore(QString(TESTROOT) + "/mtest/mscore/scoreobserver/piano.mscx");
    QVERIFY(score);
    main->setCurrentScoreView(main->appendScore(score));
    main->resize(1280, 850); main->show();
    showReferencePanel(true);
    QmlPlugin* root = nullptr;
    for (auto window : QGuiApplication::allWindows())
        if (auto view = qobject_cast<QQuickView*>(window))
            if (view->source().toString().contains("ReferencePlayer.view.qml"))
                root = qobject_cast<QmlPlugin*>(view->rootObject());
    QVERIFY(root);
    auto quick = root->window(); QVERIFY(quick);
    root->forceActiveFocus();
    QTest::keyPress(quick, Qt::Key_Space);
    QVERIFY(root->property("spaceDown").toBool());
    // Releasing Space with a modifier used to miss the release entirely.
    QTest::keyRelease(quick, Qt::Key_Space, Qt::ControlModifier);
    QVERIFY2(!root->property("spaceDown").toBool(), "松开空格后恢复波形指针");
    QTest::keyPress(quick, Qt::Key_Space);
    QVERIFY(root->property("spaceDown").toBool());
    QLineEdit entry(main); entry.show(); entry.setFocus();
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
    QCoreApplication::sendEvent(&entry, &release);
    QVERIFY2(!root->property("spaceDown").toBool(), "焦点变化仍结束临时平移");
    root->forceActiveFocus();
    QTest::keyPress(quick, Qt::Key_Space);
    showReferencePanel(false);
    QCoreApplication::processEvents();
    QVERIFY(!root->property("spaceDown").toBool());
    main->closeScore(score);
}

void TestPluginHost::panelsPlaybackRecovery176()
{
    auto main=Ms::mscore;
    guiScaling=1.;MuseScore::updateUiStyleAndTheme();
    if(!WorkspacesManager::currentWorkspace()) WorkspacesManager::initCurrentWorkspace();
    auto score=main->readScore(QString(TESTROOT)+"/mtest/mscore/scoreobserver/piano.mscx");QVERIFY(score);
    main->setCurrentScoreView(main->appendScore(score));main->resize(1360,900);main->show();
    std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory());synth->setSampleRate(44100);synth->init();
    QVERIFY(synth->synthesizer("Fluid")->loadSoundFonts({qEnvironmentVariable("P0_TEST_SOUNDFONT")}));
    QScopedValueRollback<MasterSynthesizer*> current(Ms::synti,synth.get());
    QScopedValueRollback<bool> sequencing(noSeq,false);
    auto sequence=new Seq;Ms::seq=sequence;
    auto guard=qScopeGuard([&]{workflowContext()->finishPlaybackSession();sequence->stopWait();sequence->synchronizeStoppedGui();sequence->waitForStoppedRendering();sequence->setScoreView(nullptr);delete sequence;Ms::seq=nullptr;});
    auto driver=new ReferenceCallbackDriver120(sequence);
    sequence->setDriver(driver);sequence->setMasterSynthesizer(synth.get());QVERIFY(sequence->init());
    sequence->setScoreView(main->currentScoreView());
    QObject::connect(sequence,SIGNAL(started()),main,SLOT(seqStarted()));
    QObject::connect(sequence,SIGNAL(stopped()),main,SLOT(seqStopped()));
    if(!main->getPaletteWidget()||main->getPaletteWidget()->isHidden())getAction("toggle-palette")->trigger();
    auto palette=main->getPaletteWidget();QVERIFY(palette);
    main->resizeDocks({palette},{260},Qt::Horizontal);
    auto paletteView=const_cast<QQuickView*>(palette->view());QVERIFY(paletteView);
    #include "hits_191_tests.inc"
    #include "pan_191_tests.inc"
    #include "grace_191_tests.inc"
#include "voices_190_tests.inc"
    #include "ornaments_189_tests.inc"
#include "rework_187_tests.inc"
    #include "studio_copy_181_tests.inc"
    #include "lanes_186_tests.inc"
    #include "touch_185_tests.inc"
    #include "phrase_184_tests.inc"
    #include "ai_182_tests.inc"
    #include "studio_open_178_tests.inc"
    main->showPerformanceEditor(true);
    // Open from the real action while the score is in a state where edit
    // commands are disabled. Window actions must remain usable.
    QStringList dialogs;
    QTimer closeUnexpected;
    connect(&closeUnexpected,&QTimer::timeout,main,[&]{for(auto widget:QApplication::topLevelWidgets())if(auto dialog=qobject_cast<QMessageBox*>(widget)){dialogs.append(dialog->text());dialog->accept();}});
    closeUnexpected.start(20);
    main->changeState(STATE_LOCK);auto action=getAction("reference-player");action->setEnabled(true);action->setChecked(true);main->cmd(action);
    main->changeState(STATE_NORMAL);closeUnexpected.stop();QVERIFY2(dialogs.isEmpty(),qPrintable(dialogs.join('\n')));
    QmlPlugin* root=nullptr;
    for(auto window:QGuiApplication::allWindows())if(auto view=qobject_cast<QQuickView*>(window))if(view->source().toString().contains("ReferencePlayer.view.qml"))root=qobject_cast<QmlPlugin*>(view->rootObject());
    QVERIFY(root);auto quick=root->window();QVERIFY(quick);
    auto windowCount=main->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly).size();
    QVERIFY(QMetaObject::invokeMethod(main,"onFocusWindowChanged",Q_ARG(QWindow*,nullptr)));
    QCOMPARE(main->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly).size(),windowCount);
    const auto path=_settings.filePath("panel-stop-176.wav");QFile file(path);QVERIFY(file.open(QIODevice::WriteOnly));
    constexpr int samples=22050*3;QDataStream data(&file);data.setByteOrder(QDataStream::LittleEndian);
    data.writeRawData("RIFF",4);data<<quint32(36+samples*2);data.writeRawData("WAVEfmt ",8);
    data<<quint32(16)<<quint16(1)<<quint16(1)<<quint32(22050)<<quint32(44100)<<quint16(2)<<quint16(16);
    data.writeRawData("data",4);data<<quint32(samples*2);for(int n=0;n<samples;++n)data<<qint16(0);file.close();
    QVERIFY(QMetaObject::invokeMethod(root,"openAudio",Q_ARG(QVariant,QUrl::fromLocalFile(path).toString())));
    auto mediaObject=[&](){auto value=root->property("media");return value.canConvert<QJSValue>()?value.value<QJSValue>().toQObject():value.value<QObject*>();};
    QTRY_VERIFY_WITH_TIMEOUT(mediaObject()&&mediaObject()->property("duration").toDouble()>2900,10000);
    root->setProperty("jointVolume",0.);auto project=referenceProject();QVERIFY(project);
    for(int round=0;round<6;++round){
        if(round<2){
            score->setPlayPos(Fraction());getAction("play")->trigger();QTRY_VERIFY(sequence->isPlaying());QTest::qWait(100);
            getAction("play")->trigger();QTRY_VERIFY(!sequence->isPlaying());
        } else {
            root->setProperty("transportTarget",round<4?0:2);root->setProperty("looping",false);
            QVERIFY(QMetaObject::invokeMethod(root,"seekAudio",Q_ARG(QVariant,0.)));
            if(round==4){
                score->selection().setRangeTicks(Fraction(),score->lastMeasure()->endTick(),0,score->nstaves());
                score->selection().updateSelectedElements();root->setProperty("a",0.);root->setProperty("b",3000.);
                QVERIFY(QMetaObject::invokeMethod(root,"associate"));
            }
            QVERIFY(QMetaObject::invokeMethod(root,"toggleReferencePlayback"));QTRY_VERIFY_WITH_TIMEOUT(project->property("playing").toBool(),10000);
            if(round>=4)QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying(),10000);
            QTest::qWait(100);
            if (round == 2) {
                root->setProperty("pauseWhenHidden", true);
                auto daw=main->findChild<QAction*>("kumo-workspace-daw");
                auto arrange=main->findChild<QAction*>("kumo-workspace-arrange");
                QVERIFY(daw && arrange);
                daw->trigger(); QTest::qWait(80);
                QVERIFY(!quick->isVisible()); QVERIFY(project->property("playing").toBool());
                arrange->trigger(); QTest::qWait(80);
                QVERIFY(quick->isVisible()); QVERIFY(project->property("playing").toBool());
                root->setProperty("pauseWhenHidden", false);
            }
            if(round==3){
                root->forceActiveFocus();QTest::keyPress(quick,Qt::Key_Space);
                QTRY_VERIFY_WITH_TIMEOUT(!project->property("playing").toBool(),6000);
                QTest::keyRelease(quick,Qt::Key_Space,Qt::ShiftModifier);QVERIFY(!root->property("spaceDown").toBool());
            }else QVERIFY(QMetaObject::invokeMethod(root,"toggleReferencePlayback"));
            QTRY_VERIFY_WITH_TIMEOUT(!project->property("playing").toBool(),10000);QTRY_VERIFY(!sequence->isPlaying());
        }
        sequence->synchronizeStoppedGui();
        QVERIFY(palette->isEnabled());QVERIFY(quick->isVisible());
        root->forceActiveFocus();
        auto loop=root->findChild<QQuickItem*>("referenceLoop");QVERIFY(loop&&loop->isVisible());
        const bool old=root->property("looping").toBool();
        QTest::mouseClick(quick,Qt::LeftButton,Qt::NoModifier,loop->mapToScene(QPointF(loop->width()/2,loop->height()/2)).toPoint());
        QTRY_COMPARE(root->property("looping").toBool(),!old);
        QQuickItem* header=nullptr;QList<QQuickItem*> pending{paletteView->rootObject()};
        while(!pending.isEmpty()){auto item=pending.takeFirst();pending.append(item->childItems());if(QByteArray(item->metaObject()->className()).startsWith("TreePaletteHeader")&&item->isVisible()&&item->width()>40){header=item;break;}}
        QVERIFY(header);const bool expanded=header->property("expanded").toBool();
        QTest::mouseClick(paletteView,Qt::LeftButton,Qt::NoModifier,header->mapToScene(QPointF(10,header->height()/2)).toPoint());
        QTRY_COMPARE(header->property("expanded").toBool(),!expanded);
        QVERIFY(!QWidget::mouseGrabber());QVERIFY(!QGuiApplication::modalWindow());
    }
    const auto folder=QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    auto saveFrame=[&](QQuickWindow* window,const QString& name){
        const auto image=window->grabWindow();if(image.isNull())return false;
        QSet<QRgb> colors;
        for(int y=0;y<image.height();y+=3)for(int x=0;x<image.width();x+=3)colors.insert(image.pixel(x,y));
        return image.save(folder.filePath(name))&&image.width()>=240&&colors.size()>12;
    };
    QVERIFY(saveFrame(quick,"reference-after-stops-176.png"));
    QVERIFY(saveFrame(paletteView,"palette-after-stops-176.png"));
    const auto demo=qEnvironmentVariable("KUMO_PIANO_STUDY");
    if(!demo.isEmpty()){
        auto tide=main->readScore(demo); QVERIFY(tide);
        tide->setExpandRepeats(true);
        main->setCurrentScoreView(main->appendScore(tide));
        sequence->setScoreView(main->currentScoreView());
        QTRY_VERIFY_WITH_TIMEOUT(root->property("audioReady").toBool()&&
                                 root->property("selectedAssociation").toInt()==1,12000);
        const int pass=tide->lastMeasure()->endTick().ticks();
        QCOMPARE(tide->repeatList().ticks(),2*pass);
        auto dock=main->findChild<QDockWidget*>("kumoPanel/ReferencePlayer_MS3");QVERIFY(dock);
        dock->show();dock->raise();QTRY_VERIFY(quick->isVisible());
        auto selector=root->findChild<QQuickItem*>("referenceTransportTarget"); QVERIFY(selector);
        auto selectNext=[&](int index){
            QVERIFY(selector->isVisible()&&selector->isEnabled());
            auto popup=selector->property("popup").value<QObject*>();QVERIFY(popup);
            QTest::mouseClick(quick,Qt::LeftButton,Qt::NoModifier,selector->mapToScene(QPointF(32,14)).toPoint());
            QTRY_VERIFY(popup->property("visible").toBool());
            auto list=popup->property("contentItem").value<QQuickItem*>();QVERIFY(list);
            QTRY_VERIFY(list->isVisible()&&list->height()>index*28+14);
            QTest::qWait(60);
            const auto choice=list->mapToScene(QPointF(35,index*28+14)).toPoint();
            qInfo()<<"Tide choose"<<index<<choice<<list->size()<<quick->size();
            QTest::mouseClick(quick,Qt::LeftButton,Qt::NoModifier,choice);
            QTest::qWait(30);
            if(popup->property("visible").toBool())quick->grabWindow().save(folder.filePath("tide-dropdown.png"));
            QVERIFY(!popup->property("visible").toBool());
            qInfo()<<"Switch"<<root->property("transportTarget")<<root->property("transportHint")
                   <<root->property("status")<<project->property("playing")<<sequence->isPlaying();
            QCOMPARE(root->property("transportTarget").toInt(),index);
        };
        // Start inside a sustained note on the second pass, with a non-linear
        // mapping. A jump to the first pass or to its nearest attack is audible.
        root->setProperty("transportTarget",0);
        root->setProperty("looping",false);
        auto chord=tide->findCR(Fraction::fromTicks(3840),0);
        QVERIFY(chord&&chord->isChord());
        auto keep=toChord(chord)->upNote();
        tide->select(keep,SelectType::SINGLE,0);
        QVERIFY(QMetaObject::invokeMethod(root,"seekAudio",Q_ARG(QVariant,6000.)));
        QVERIFY(QMetaObject::invokeMethod(root,"addAnchor"));
        const auto associations=root->property("associations").value<QJSValue>().toVariant().toList();
        const auto anchors=associations.value(1).toMap().value("anchors").toList();
        QCOMPARE(anchors.value(0).toMap().value("tick").toInt(),3840);
        QVERIFY(QMetaObject::invokeMethod(root,"seekAudio",Q_ARG(QVariant,4510.)));
#include "studio_178_tests.inc"
        QVERIFY(QMetaObject::invokeMethod(root,"toggleReferencePlayback"));
        QTRY_VERIFY_WITH_TIMEOUT(project->property("playing").toBool()&&root->property("shownPosition").toDouble()>4600.,6000);
        const double ms=root->property("shownPosition").toDouble();
        selectNext(1);if(QTest::currentTestFailed())return;
        QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&!project->property("playing").toBool(),4000);
        const int tick=sequence->getCurTick();
        qInfo()<<"Tide first switch"<<ms<<tick<<pass;
        QVERIFY(keep->selected());
        QVERIFY(qAbs(tick-pass-ms*3840./6000.)<180);
        selectNext(0);if(QTest::currentTestFailed())return;
        QTRY_VERIFY_WITH_TIMEOUT(!sequence->isPlaying()&&project->property("playing").toBool(),4000);
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(root->property("shownPosition").toDouble()-ms)<650.,4000);
        QTest::qWait(150);
        selectNext(1);if(QTest::currentTestFailed())return;
        QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&!project->property("playing").toBool(),4000);
        const auto again=sequence->getCurTick();
        selectNext(2);if(QTest::currentTestFailed())return;
        QTRY_VERIFY_WITH_TIMEOUT(project->property("joint").toBool()&&sequence->isPlaying(),6000);
        QVERIFY(qAbs(sequence->getCurTick()-again)<210);
        QVERIFY(workflowContext()->rewindPlaybackSession());
        QTRY_VERIFY_WITH_TIMEOUT(project->property("joint").toBool()&&sequence->isPlaying()&&qAbs(sequence->getCurTick()-pass)<210,6000);
        QVERIFY(saveFrame(quick,"tide-compare-177.png"));
        QVERIFY(QMetaObject::invokeMethod(root,"toggleReferencePlayback"));
        QTRY_VERIFY_WITH_TIMEOUT(!sequence->isPlaying()&&!project->property("playing").toBool(),5000);
        sequence->synchronizeStoppedGui();
        QVERIFY(!QWidget::mouseGrabber()&&!QGuiApplication::modalWindow());
        auto take=[tide]{return RegionalVariants::state(tide).value("groups").toList().value(0).toMap();};
        const auto first=take().value("active").toString();
        const auto groupId=take().value("id").toString();
        const auto choices=take().value("variants").toList();
        QCOMPARE(choices.size(),2);
        QString other;
        for(const auto &item:choices)
            if(item.toMap().value("id").toString()!=first)other=item.toMap().value("id").toString();
        QVERIFY(!first.isEmpty()&&!other.isEmpty());
        const auto combination=RegionalVariants::storeCombination(tide,"Original").value("id").toString();
        QVERIFY(!combination.isEmpty());
        showRegionalVariantPanel(groupId);
        auto compare=main->findChild<QCheckBox*>("regionalAuditionCompare");
        QVERIFY(compare);
        QTRY_VERIFY(compare->isVisible());
        if(!compare->isChecked())QTest::mouseClick(compare,Qt::LeftButton,Qt::NoModifier,QPoint(8,compare->height()/2));
        QVERIFY(regionalAuditionEnabled());
        QTest::qWait(90);
        sequence->startAtUTick(pass+3000,pass);
        QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&sequence->getCurTick()>pass+3000,4000);
        auto second=main->findChild<QPushButton*>("regionalQuick/"+other);
        QVERIFY(second&&second->isVisible());
        const int cue=sequence->getCurTick();
        const int undo=tide->undoStack()->getCurIdx();
        QTest::mouseClick(second,Qt::LeftButton);
        QCOMPARE(take().value("active").toString(),other);
        QCOMPARE(tide->undoStack()->getCurIdx(),undo+1);
        QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&qAbs(sequence->getCurTick()-cue)<220,4000);
        const int resumed=sequence->getCurTick();
        QTRY_VERIFY_WITH_TIMEOUT(sequence->getCurTick()>resumed+200,2000);
        auto combinations=main->findChild<QComboBox*>("regionalCombinations");QVERIFY(combinations);
        const int index=combinations->findData(combination);QVERIFY(index>0);
        const int old=sequence->getCurTick();
        combinations->setCurrentIndex(index);
        QVERIFY(QMetaObject::invokeMethod(combinations,"activated",Q_ARG(int,index)));
        QCOMPARE(take().value("active").toString(),first);
        QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&qAbs(sequence->getCurTick()-old)<220,4000);
        qInfo()<<"Tide A/B and combination"<<cue<<resumed<<old<<sequence->getCurTick();
        auto replay=main->findChild<QPushButton*>("regionalAudition");QVERIFY(replay&&replay->isVisible());
        QTest::mouseClick(replay,Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&qAbs(sequence->getCurTick()-pass)<220,4000);
        QTRY_VERIFY_WITH_TIMEOUT(sequence->getCurTick()>pass+250,2000);
        auto writingScroll=main->findChild<QScrollArea*>("regionalScrollArea");QVERIFY(writingScroll);
        auto writingDock=writingScroll->viewport();
        for(QWidget* control:{static_cast<QWidget*>(compare),static_cast<QWidget*>(replay)})
            QVERIFY(writingDock->rect().contains(QRect(control->mapTo(writingDock,QPoint()),control->size())));
        QVERIFY(writingDock->grab().save(folder.filePath("tide-writing-177.png")));
        getAction("play")->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(!sequence->isPlaying(),4000);
        workflowContext()->finishPlaybackSession();
        sequence->waitForStoppedRendering();
        getAction("undo")->trigger();
        QTRY_COMPARE(take().value("active").toString(),other);
        getAction("undo")->trigger();
        QTRY_COMPARE(take().value("active").toString(),first);
        sequence->setScoreView(nullptr);tide->undoStack()->setClean();main->closeScore(tide);
    }
    sequence->setScoreView(nullptr);main->closeScore(score);
}

void TestPluginHost::savedPianoChoice176()
{
#ifdef KUMO_VST_HOST
    const auto setting=QSettings().value("kumo/vst/commonPiano");
    auto restore=qScopeGuard([&]{QSettings().setValue("kumo/vst/commonPiano",setting);});
    auto main=Ms::mscore;
    std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory());synth->setSampleRate(44100);synth->init();
    QScopedValueRollback<MasterSynthesizer*> current(Ms::synti,synth.get());
    const auto font=qEnvironmentVariable("P0_TEST_SOUNDFONT");
    QVERIFY(synth->synthesizer("Fluid")->loadSoundFonts({font}));
    const auto filename=_settings.filePath("saved-piano-176.mscx");
    auto score=vstScore088(filename);QVERIFY(score);
    auto engine=static_cast<VstSynth*>(synth->synthesizer("KumoVST"));QVERIFY(engine);
    auto channel=const_cast<Channel*>(score->midiMapping().front().articulation());QVERIFY(channel);
    const QVariantMap plugin{{"format","SF2"},{"path",font},{"uid","0:0"},{"name","Saved piano"},{"instrument",true}};
    QVariantMap local{{"source",QVariantMap{{"plugin",plugin}}}};
    auto global=local;auto other=plugin;other["uid"]="0:1";other["name"]="Common piano";global["source"]=QVariantMap{{"plugin",other}};
    QVERIFY(!applyCommonPianoSettings(nullptr,{{"enabled",true},{"name","Common"},{"instance",global}}).contains("error"));
    QVERIFY(!applyVstConfiguration(score,{{"schema",1},{"pianoSource","saved"},{"commonPianoSnapshot",QVariantMap{{"schema",1},{"name","Saved"},{"instance",local}}}}).contains("error"));
    QVERIFY(scoreUsesOwnPiano(score));QVERIFY(engine->pianoSlot(channel->channel())>0);
    QCOMPARE(pianoSettingsForScore(score)["instance"].toMap()["source"].toMap()["plugin"].toMap()["uid"].toString(),QString("0:0"));
    QVERIFY(!setScoreOwnPiano(score,false).contains("error"));QVERIFY(!scoreUsesOwnPiano(score));
    QCOMPARE(pianoSettingsForScore(score)["instance"].toMap()["source"].toMap()["plugin"].toMap()["uid"].toString(),QString("0:1"));
    QVERIFY(!setScoreOwnPiano(score,true).contains("error"));QVERIFY(scoreUsesOwnPiano(score));
    auto value=pianoSettingsForScore(score);auto edited=value["instance"].toMap();
    auto localSource=edited["source"].toMap();auto localPlugin=localSource["plugin"].toMap();
    localPlugin["uid"]="0:2";localSource["plugin"]=localPlugin;edited["source"]=localSource;value["instance"]=edited;
    QVERIFY(!applyPianoSettingsForScore(score,value).contains("error"));
    QCOMPARE(pianoSettingsForScore(score)["instance"].toMap()["source"].toMap()["plugin"].toMap()["uid"].toString(),QString("0:2"));
    QCOMPARE(commonPianoSettings()["instance"].toMap()["source"].toMap()["plugin"].toMap()["uid"].toString(),QString("0:1"));
    QVERIFY(main->saveFile());
    main->closeScore(score);score=main->readScore(filename);QVERIFY(score);
    main->setCurrentScoreView(main->appendScore(score));restoreVstForScore(score);
    QVERIFY(scoreUsesOwnPiano(score));
    QCOMPARE(pianoSettingsForScore(score)["instance"].toMap()["source"].toMap()["plugin"].toMap()["uid"].toString(),QString("0:2"));
    auto localChannel=const_cast<Channel*>(score->midiMapping().front().articulation());
    QVERIFY(!assignVstInstrument(score,localChannel,plugin,false).contains("error"));
    auto legacy=engine->configuration(false);legacy.remove("pianoSource");
    QVERIFY(!applyVstConfiguration(score,legacy).contains("error"));
    QCOMPARE(engine->pianoSlot(localChannel->channel()),0);
    QVERIFY(engine->rack().plugin(localChannel->bank()));
    QVERIFY(main->saveFile());main->closeScore(score);score=main->readScore(filename);QVERIFY(score);
    main->setCurrentScoreView(main->appendScore(score));restoreVstForScore(score);
    QVERIFY(scoreUsesOwnPiano(score));QVERIFY(pianoSettingsForScore(score).isEmpty());
    QCOMPARE(engine->pianoSlot(score->midiMapping().front().articulation()->channel()),0);
    main->closeScore(score);
    QVERIFY(retiredPersonalPlugin("E:/programming/funcodes/muse3_dev/MuseScore/msvc.install_repair_0_52_x64/plugins/ReferencePlayer/ReferencePlayer_MS3.qml"));
    QVERIFY(!retiredPersonalPlugin("E:/My plugins/ReferencePlayer/ReferencePlayer_MS3.qml"));
#endif
}

void TestPluginHost::cfxCallbackBlocks176()
{
#ifdef KUMO_VST_HOST
    if (!qEnvironmentVariableIsSet("P2_CFX_AUDIO")) QSKIP("Local CFX audio capture");
    QString error;
    const auto found = VstHost::scanVst2("E:/music_fonts/CFX Concert Grand/VST/CFX Concert Grand VST_x64.dll", &error);
    QVERIFY2(!found.isEmpty(), qPrintable(error));
    auto plugin = VstHost::createIsolated(VstHost::Descriptor::fromValue(found.first().toMap()));
    QVERIFY2(plugin->prepare(44100, 2048, &error, false), qPrintable(error));
    QVERIFY2(plugin->importPreset("E:/music_fonts/CFX Concert Grand/Presets/com.Plogue.Aria/02- Compact/Player/00_Default.ariax", &error), qPrintable(error));
    const auto state = plugin->state(&error); QVERIFY2(!state.isEmpty(), qPrintable(error));
    for (int pass = 0; pass < 2; ++pass) {
        QVERIFY2(plugin->restore(state, &error), qPrintable(error));
        QVERIFY(plugin->resetAudio());
        const auto before = plugin->processingDiagnostics();
        constexpr int frames = 2048, blocks = 80;
        std::array<float, frames> zero{}, left{}, right{};
        QByteArray recording;
        double energy = 0, peak = 0;
        VstHost::Clock clock; clock.rate = 44100; clock.playing = true;
        QElapsedTimer elapsed; elapsed.start();
        for (int block = 0; block < blocks; ++block) {
            VstHost::Midi note{0, 0x90, 60, 96};
            if (block == blocks/2) note = {0, 0x80, 60, 64};
            clock.sample = qint64(block) * frames;
            QVERIFY(plugin->process(frames, zero.data(), zero.data(), left.data(), right.data(),
                                    &note, block == 0 || block == blocks/2 ? 1 : 0, clock));
            for (float value : left) {
                QVERIFY(std::isfinite(value)); energy += value*value; peak = std::max(peak, double(qAbs(value)));
            }
            recording.append(reinterpret_cast<const char*>(left.data()), frames * sizeof(float));
            const int wait = int((block+1) * frames * 1000./44100 - elapsed.elapsed());
            if (wait > 0) QTest::qWait(wait);
        }
        const auto after = plugin->processingDiagnostics();
        const auto missed = after.value("missingOutputBuffers").toULongLong() - before.value("missingOutputBuffers").toULongLong();
        const auto busy = after.value("busyInputBuffers").toULongLong() - before.value("busyInputBuffers").toULongLong();
        qInfo() << "CFX restored pass" << pass << "missed" << missed << "busy" << busy
                << "rms" << std::sqrt(energy/(frames*blocks)) << "peak" << peak << "bridge" << after;
        QFile file(QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS")).filePath(QString("cfx-live-%1.f32").arg(pass)));
        QVERIFY(file.open(QIODevice::WriteOnly)); file.write(recording);
        QVERIFY(energy > .00001);
        QVERIFY2(missed < 3 && busy < 3, "CFX按声卡实际大块提交时保持连续输出");
    }
    plugin.reset();
    // Reopen two actual saved scores through the native restore path, then
    // switch A -> B -> A on the same synthesizer, as in the reported failure.
    auto main=Ms::mscore;
    std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory());
    synth->setSampleRate(44100);synth->init();synth->noteAudioCallbackSize(2048);
    QVERIFY(synth->synthesizer("Fluid")->loadSoundFonts({qEnvironmentVariable("P0_TEST_SOUNDFONT")}));
    QScopedValueRollback<MasterSynthesizer*> currentSynth(Ms::synti,synth.get());
    const auto aPath=_settings.filePath("cfx-a-176.mscx"),bPath=_settings.filePath("cfx-b-176.mscx");
    QList<MasterScore*> scores;
    for(const auto& path:{aPath,bPath}) {
        auto score=vstScore088(path);QVERIFY(score);scores.append(score);
        auto channel=const_cast<Channel*>(score->midiMapping().front().articulation());
        const QVariantMap source{{"plugin",found.first().toMap()},{"isolated",true},{"state",QString::fromLatin1(state.toBase64())}};
        QVERIFY(!assignVstInstrument(score,channel,found.first().toMap(),true,{},{{"source",source}}).contains("error"));
        QVERIFY(main->saveFile());
    }
    for(auto score:scores)main->closeScore(score);
    scores.clear();
    QList<int> views;
    for(const auto& path:{aPath,bPath}) {auto score=main->readScore(path);QVERIFY(score);views.append(main->appendScore(score));scores.append(score);}
    auto engine=static_cast<VstSynth*>(synth->synthesizer("KumoVST"));QVERIFY(engine);
    for(int index:{0,1,0}) {
        synth->noteAudioCallbackSize(4096);
        auto score=scores[index];main->setCurrentScoreView(views[index]);restoreVstForScore(score,true);
        synth->noteAudioCallbackSize(2048);
        auto channel=score->midiMapping().front().articulation();
        QTRY_VERIFY_WITH_TIMEOUT(engine->rack().plugin(channel->bank()),60000);
        auto voice=engine->rack().plugin(channel->bank());const auto before=voice->processingDiagnostics();
        QCOMPARE(before["bridgePacketFrames"].toInt(),2048);
        synth->play(NPlayEvent(ME_NOTEON,channel->channel(),60,96),synth->index("KumoVST"));
        QElapsedTimer clock;clock.start();double energy=0;
        std::array<float,4096> audio{};
        for(int block=0;block<32;++block) {
            synth->setPlaybackContext(qint64(block)*2048,block*2048./44100*2,120,true);
            synth->process(2048,audio.data());for(auto value:audio){QVERIFY(std::isfinite(value));energy+=value*value;}
            const int wait=int((block+1)*2048*1000./44100-clock.elapsed());if(wait>0)QTest::qWait(wait);
        }
        synth->allSoundsOff(channel->channel());
        const auto after=voice->processingDiagnostics();
        qInfo()<<"CFX score"<<index<<"rms"<<std::sqrt(energy/(32*4096))<<"bridge"<<after;
        QVERIFY(energy>1e-7);
        QVERIFY(after["missingOutputBuffers"].toULongLong()-before["missingOutputBuffers"].toULongLong()<3);
        QVERIFY(after["busyInputBuffers"].toULongLong()-before["busyInputBuffers"].toULongLong()<3);
    }
    for(auto score:scores)main->closeScore(score);
#endif
}

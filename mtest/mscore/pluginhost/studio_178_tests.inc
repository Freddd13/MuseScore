// SPDX-License-Identifier: GPL-2.0-or-later
// Called from the Tide repeat fixture with a non-linear alignment at beat 9.
if (qEnvironmentVariableIsSet("KUMO_STUDIO_TEST")) {
    main->resize(1366,768);
    main->showNormal();
    auto editorDock=main->findChild<QDockWidget*>("performanceEditorDock");QVERIFY(editorDock);
    editorDock->hide();
    dock->hide();
    QTest::qWait(150);
    const int classicWidth=palette->width();
    const auto captured=[&](QString name) {
        QTest::qWait(120);
        auto image=main->grab().toImage();
        QPainter p(&image);
        for(auto surface : {static_cast<QQuickWindow*>(paletteView),quick}) {
            if (!surface->isVisible())continue;
            const auto point=main->mapFromGlobal(surface->mapToGlobal(QPoint()));
            p.drawImage(point,surface->grabWindow());
        }
        p.end();
        qInfo()<<"Studio"<<name<<main->size()<<editorDock->geometry()<<palette->width();
        return image.save(folder.filePath("studio-"+name+".png"));
    };
    auto enable=main->findChild<QAction*>("kumo-workspace-studio");QVERIFY(enable);
    auto viewMenu=main->findChild<QMenu*>("kumoWorkspaceMenu");
    QVERIFY(viewMenu&&viewMenu->actions().contains(enable)&&enable->isEnabled());
    enable->trigger();
    auto nav=main->findChild<QToolBar*>("kumoStudioBar");QVERIFY(nav);
    const auto click=[&](const QString& id){
        auto b=nav->findChild<QToolButton*>("studio-"+id);
        if (!b||!b->isVisible()||!b->isEnabled()||b->visibleRegion().isEmpty())return false;
        QTest::mouseClick(b,Qt::LeftButton);
        QTest::qWait(30);
        return true;
    };
    auto cool=main->findChild<QAction*>("studio-tone-cool");
    auto charcoal=main->findChild<QAction*>("studio-tone-charcoal");
    QVERIFY(cool&&charcoal);
    cool->trigger();
    QVERIFY(cool->isChecked());
    charcoal->trigger();
    QVERIFY(charcoal->isChecked());
    QVERIFY(captured("arrange"));
    if (qEnvironmentVariableIsSet("KUMO_SCORE_SPACE")) {
        // Leave the original audio selected for long enough to cross a Studio
        // refresh, then put the cursor on a real note and use the score shortcut.
        auto view = main->currentScoreView();
        auto playScore = getAction("play");
        main->activateWindow();
        QTRY_VERIFY(main->isActiveWindow());
        // PluginHost starts without the desktop shortcut profile.
        const auto shortcuts = playScore->shortcuts();
        const bool attach = !main->actions().contains(playScore);
        const bool linkedStop = project->property("scoreStopsAudio").toBool();
        auto restoreKeys = qScopeGuard([&] {
            project->setProperty("scoreStopsAudio", linkedStop);
            if (attach) main->removeAction(playScore);
            playScore->setShortcuts(shortcuts);
        });
        playScore->setShortcut(QKeySequence(Qt::Key_Space));
        if (attach) main->addAction(playScore);
        auto backToScore = [&] {
            view->adjustCanvasPosition(keep, false);
            const auto point = view->toPhysical(keep->canvasPos()).toPoint();
            QVERIFY(view->visibleRegion().contains(point));
            QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, point);
            QTRY_VERIFY(view->hasFocus() && keep->selected());
            QSignalSpy shortcut(playScore, &QAction::triggered);
            QTest::qWait(300);
            if (project->property("playing").toBool()) {
                QTest::keyClick(view, Qt::Key_Space);
                QTRY_VERIFY(!project->property("playing").toBool());
                QVERIFY(!sequence->isPlaying());
            }
            QTest::keyClick(view, Qt::Key_Space);
            QTest::qWait(260);
            qInfo() << "Score Space" << sequence->isPlaying() << "audio" << project->property("playing")
                    << "target" << root->property("transportTarget") << "focus" << QApplication::focusWidget();
            QCOMPARE(shortcut.size(), 1);
            QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying(), 3000);
            QVERIFY(!project->property("playing").toBool());
            QTest::keyClick(view, Qt::Key_Space);
            QTRY_VERIFY(!sequence->isPlaying());
            sequence->synchronizeStoppedGui();
        };
        project->setProperty("scoreStopsAudio", true);
        for (bool stopFirst : {true, false}) {
            QVERIFY(click("listen-0"));
            QVERIFY(click("play"));
            QTRY_VERIFY_WITH_TIMEOUT(project->property("playing").toBool(), 5000);
            QTest::qWait(300);
            if (stopFirst) {
                QVERIFY(click("play"));
                QTRY_VERIFY(!project->property("playing").toBool());
            }
            backToScore();
            if (QTest::currentTestFailed()) return;
        }
        QVERIFY(click("listen-2"));
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,view->toPhysical(keep->canvasPos()).toPoint());
        QTRY_VERIFY(nav->findChild<QToolButton*>("studio-listen-2")->isChecked());
        QTest::keyClick(view,Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&project->property("joint").toBool(),6000);
        QTest::keyClick(view,Qt::Key_Space);
        QTRY_VERIFY(!sequence->isPlaying()&&!project->property("playing").toBool());
        sequence->synchronizeStoppedGui();
        QVERIFY(click("listen-1"));
        dock->show();dock->raise();
        QTRY_VERIFY(quick->isVisible());
        QTest::mouseClick(quick,Qt::LeftButton,Qt::NoModifier,QPoint(3,4));
        QTRY_VERIFY(nav->findChild<QToolButton*>("studio-listen-0")->isChecked());
        QTest::keyClick(quick,Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(project->property("playing").toBool(),5000);
        QTest::keyClick(quick,Qt::Key_Space);
        QTRY_VERIFY(!project->property("playing").toBool());
        QTest::qWait(150);
        QVERIFY(click("listen-1"));
        QVERIFY(click("play"));
        QTRY_VERIFY(sequence->isPlaying());
        QTest::mouseClick(quick,Qt::LeftButton,Qt::NoModifier,QPoint(3,4));
        QTest::keyClick(quick,Qt::Key_Space);
        QTRY_VERIFY(!sequence->isPlaying());
        sequence->synchronizeStoppedGui();
        QVERIFY(!project->property("playing").toBool());
        QVERIFY(click("listen-1"));
        auto rect=dock->geometry();auto side=palette->width();
        QVERIFY(click("transcribe"));QTRY_VERIFY(dock->isHidden()&&palette->isHidden());
        QTRY_VERIFY(nav->findChild<QToolButton*>("studio-listen-0")->isChecked());
        auto spectrum=main->findChild<QWidget*>("transcriptionSpectrumCanvas");
        QTRY_VERIFY(spectrum && spectrum->isVisible());
        QTRY_VERIFY(spectrum->findChild<QWidget*>("studioPlaybackEdge") &&
                    spectrum->findChild<QWidget*>("studioPlaybackEdge")->isVisible());
        QTest::qWait(480);
        QVERIFY(captured("focus"));
        QTest::keyClick(spectrum,Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(project->property("playing").toBool(),5000);
        QTest::keyClick(spectrum,Qt::Key_Space);
        QTRY_VERIFY(!project->property("playing").toBool());
        QVERIFY(click("daw"));QTRY_VERIFY(dock->isHidden()&&palette->isHidden());
        QTRY_VERIFY(nav->findChild<QToolButton*>("studio-listen-1")->isChecked());
        QVERIFY(click("arrange"));QTRY_VERIFY(dock->isVisible()&&palette->isVisible());
        QTest::qWait(280);
        qInfo()<<"Frozen arrange"<<rect<<dock->geometry()<<side<<palette->width();
        QVERIFY(qAbs(rect.height()-dock->height())<5&&qAbs(side-palette->width())<5);
        dock->hide();
        auto originalView=view;
        auto other=main->readScore(QString(TESTROOT)+"/mtest/mscore/scoreobserver/piano.mscx");QVERIFY(other);
        main->setCurrentScoreView(main->appendScore(other));
        view=main->currentScoreView();QVERIFY(view&&view!=originalView);
        sequence->setScoreView(view);
        QTest::qWait(300);
        if (!enable->isChecked()) enable->trigger(); // New documents restore their own layout.
        QTRY_VERIFY(nav->isVisible());
        QVERIFY(click("listen-0"));
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,QPoint(72,62));
        QTRY_VERIFY(nav->findChild<QToolButton*>("studio-listen-1")->isChecked());
        QTest::keyClick(view,Qt::Key_Space);
        QTRY_VERIFY(sequence->isPlaying());
        QTest::keyClick(view,Qt::Key_Space);
        QTRY_VERIFY(!sequence->isPlaying());
        sequence->synchronizeStoppedGui();
        main->setCurrentScoreView(main->scores().indexOf(tide));
        view=main->currentScoreView();
        QTRY_VERIFY(view==originalView&&view->isVisible()&&nav->isVisible());
        sequence->setScoreView(view);
        QTRY_VERIFY_WITH_TIMEOUT(root->property("audioReady").toBool(),10000);
        // The video renderer shares the reference output device. Its audio
        // must not arm "original" for a subsequent score shortcut.
        QVERIFY(click("post"));
        auto videoPanel = main->findChild<ScoreVideoPanel*>();
        if (!videoPanel || !videoPanel->isVisible()) {
            QVERIFY(click("video"));
            videoPanel = main->findChild<ScoreVideoPanel*>();
        }
        QVERIFY(videoPanel);
        auto preview = videoPanel->findChild<QWidget*>("scoreVideoPreview");
        auto sound = videoPanel->findChild<QComboBox*>("scoreVideoSound");
        QTRY_VERIFY_WITH_TIMEOUT(preview && preview->isVisible() && sound && sound->count() > 2, 6000);
        auto doc = videoPanel->document();
        doc->prepare({{"audioKind", "reference"}, {"audioId", sound->itemData(2).toMap().value("id")},
                      {"width", 640}, {"height", 360}});
        QTRY_VERIFY_WITH_TIMEOUT(doc->ready(), 15000);
        main->resizeDocks({videoPanel}, {280}, Qt::Vertical);
        project->setProperty("scoreStopsAudio", false);
        for (bool stopFirst : {true, false}) {
            preview->setFocus();
            QTest::keyClick(preview, Qt::Key_Space);
            QTRY_VERIFY_WITH_TIMEOUT(videoPanel->isPlaying() && project->property("playing").toBool(), 15000);
            QTest::qWait(300);
            if (stopFirst) QTest::keyClick(preview, Qt::Key_Space);
            backToScore();
            if (QTest::currentTestFailed()) return;
            QVERIFY(!videoPanel->isPlaying());
        }
        return;
    }
    if (qEnvironmentVariableIsSet("KUMO_STUDIO_VISUAL_REVIEW")) {
        auto paper = main->findChild<QAction*>("studio-paper-warm");
        auto original = main->findChild<QAction*>("studio-paper-original");
        QVERIFY(paper && original);
        paper->trigger();
        QVERIFY(captured("warm"));
        main->findChild<QAction*>("studio-paper-cool")->trigger();
        QVERIFY(captured("cool"));
        main->findChild<QAction*>("studio-paper-white")->trigger();
        QVERIFY(captured("white"));
        original->trigger();
        paper->trigger();
        main->resize(1920,1080);
        main->resizeDocks({palette},{288},Qt::Horizontal);
        QTest::qWait(180);
        // Inspect real palette cells, not just the closed category headers.
        for (const auto& label : {QString("谱号"), QString("拍号")}) {
            QQuickItem* header = nullptr;
            QList<QQuickItem*> pending{paletteView->rootObject()};
            while (!pending.isEmpty()) {
                auto item = pending.takeFirst();
                pending.append(item->childItems());
                if (!QByteArray(item->metaObject()->className()).startsWith("TreePaletteHeader")
                    || !item->isVisible() || item->width() < 40)
                    continue;
                const auto y = item->mapToScene(QPointF()).y();
                if (y < 0 || y >= paletteView->height() - 20)
                    continue;
                if (item->property("text").toString() == label) {
                    header = item;
                    break;
                }
                if (!item->property("expanded").toBool() &&
                    (!header || y < header->mapToScene(QPointF()).y()))
                    header = item;
            }
            QVERIFY(header);
            if (!header->property("expanded").toBool()) {
                QTest::mouseClick(paletteView,Qt::LeftButton,Qt::NoModifier,
                    header->mapToScene(QPointF(10,header->height()/2)).toPoint());
                QTRY_VERIFY(header->property("expanded").toBool());
                QTest::qWait(240);
            }
        }
        getAction("toggle-mixer")->trigger();
        QTest::qWait(250);
        QVERIFY(captured("palette-mixer"));
        getAction("toggle-mixer")->trigger();
        dock->show();
        dock->raise();
        main->resizeDocks({dock},{490},Qt::Vertical);
        QTRY_VERIFY(quick->isVisible());
        QVERIFY(captured("reference"));
        auto more = root->findChild<QQuickItem*>("referenceMore");
        auto option = root->findChild<QQuickItem*>("referenceScoreStopsAudioControl");
        auto waveBar = root->findChild<QQuickItem*>("referenceWaveform");
        QVERIFY(more && more->isVisible() && option && waveBar);
        auto hit = [quick](QQuickItem* target) {
            const auto point = target->mapToScene(target->boundingRect().center()).toPoint();
            if (!QRect(QPoint(), quick->size()).contains(point)) return false;
            QTest::mouseClick(quick, Qt::LeftButton, Qt::NoModifier, point);
            return true;
        };
        QVERIFY(hit(more));
        QTRY_VERIFY(option->isVisible());
        QTest::qWait(170);
        QVERIFY(captured("reference-options"));
        const bool oldLink = project->property("scoreStopsAudio").toBool();
        QVERIFY(hit(option));
        QTRY_COMPARE(project->property("scoreStopsAudio").toBool(),!oldLink);
        QVERIFY(hit(option));
        QTRY_COMPARE(project->property("scoreStopsAudio").toBool(),oldLink);
        QTest::keyClick(quick, Qt::Key_Escape);
        QTRY_VERIFY(!option->isVisible());
        main->resize(1366,768);
        main->resizeDocks({dock},{378},Qt::Vertical);
        QTest::qWait(180);
        QVERIFY(captured("reference-small"));
        QVERIFY(hit(more));
        QTRY_VERIFY(option->isVisible());
        QTest::qWait(120);
        QVERIFY(captured("reference-small-options"));
        QTest::keyClick(quick, Qt::Key_Escape);
        return;
    }
    QVERIFY(nav->isVisible()&&enable->isChecked());
    auto before=palette->width();
    QVERIFY(QMetaObject::invokeMethod(root,"toggleReferencePlayback"));
    QTRY_VERIFY_WITH_TIMEOUT(project->property("playing").toBool()&&root->property("shownPosition").toDouble()>4600.,6000);
    const double beforeSwitch=root->property("shownPosition").toDouble();
    QVERIFY(click("transcribe"));
    QVERIFY(captured("entry"));
    auto spectrum=main->findChild<QWidget*>("transcriptionSpectrumPane");
    QTRY_VERIFY(spectrum&&spectrum->isVisible());
    QVERIFY(project->property("playing").toBool());
    QVERIFY(root->property("shownPosition").toDouble()>beforeSwitch);
    QVERIFY(keep->selected());
    QTest::qWait(500);
    QVERIFY(captured("ear"));
    const double at=root->property("shownPosition").toDouble();
    QVERIFY(click("listen-1"));
    QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&!project->property("playing").toBool(),4000);
    qInfo()<<"Studio switch"<<at<<sequence->getCurTick()<<pass;
    QVERIFY(sequence->getCurTick()>=pass);
    const double mapped=at<=6000.?at*3840./6000.:3840.+(at-6000.)*(pass-3840.)/(17143.-6000.);
    QVERIFY(qAbs(sequence->getCurTick()-pass-mapped)<210);
    const int atScore=sequence->getCurTick();
    QVERIFY(click("arrange"));
    QVERIFY(captured("return"));
    QVERIFY(sequence->isPlaying()&&sequence->getCurTick()>atScore);
    QVERIFY(keep->selected());
    QVERIFY(qAbs(before-palette->width())<6);
    // Browsing another take during playback must not jump back to pass one.
    QVERIFY(QMetaObject::invokeMethod(root,"focusAssociation",Q_ARG(QVariant,0),Q_ARG(QVariant,true)));
    QCOMPARE(root->property("selectedAssociation").toInt(),0);
    QVERIFY(click("listen-2"));
    QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&project->property("joint").toBool(),6000);
    QCOMPARE(root->property("selectedAssociation").toInt(),1);
    QVERIFY(sequence->getCurTick()>=pass);
    QVERIFY(click("replay"));
    QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&project->property("joint").toBool()&&qAbs(sequence->getCurTick()-pass)<210,6000);
    QVERIFY(click("play"));
    QTRY_VERIFY_WITH_TIMEOUT(!sequence->isPlaying()&&!project->property("playing").toBool(),6000);
    sequence->synchronizeStoppedGui();
    const auto noteAtPhrase=[](MasterScore* owner)->Note* {
        auto c=owner->findCR(Fraction::fromTicks(3840),0);
        return c&&c->isChord()?toChord(c)->upNote():nullptr;
    };
    auto edited=noteAtPhrase(tide); QVERIFY(edited);
    const int originalPitch=edited->pitch();
    tide->select(edited,SelectType::SINGLE,0);
    main->cmd(getAction("pitch-up"));
    QTRY_VERIFY(noteAtPhrase(tide)&&noteAtPhrase(tide)->pitch()>originalPitch);
    const int newPitch=noteAtPhrase(tide)->pitch();
    auto group=[&]{return RegionalVariants::state(tide).value("groups").toList().value(0).toMap();};
    const auto firstTake=group().value("active").toString();
    QString secondTake;
    for (const auto& take : group().value("variants").toList()) {
        auto id=take.toMap().value("id").toString();
        if(id!=firstTake) secondTake=id;
    }
    QVERIFY(!firstTake.isEmpty()&&!secondTake.isEmpty());
    showRegionalVariantPanel(group().value("id").toString());
    auto compare=main->findChild<QCheckBox*>("regionalAuditionCompare");
    QTRY_VERIFY(compare&&compare->isVisible());
    if(!compare->isChecked())QTest::mouseClick(compare,Qt::LeftButton,Qt::NoModifier,QPoint(8,compare->height()/2));
    QVERIFY(regionalAuditionEnabled());
    QVERIFY(click("listen-1"));
    sequence->startAtUTick(pass+3000,pass);
    QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&sequence->getCurTick()>pass+3000,4000);
    for (const auto& id : {secondTake,firstTake}) {
        auto take=main->findChild<QPushButton*>("regionalQuick/"+id);
        QVERIFY(take&&take->isVisible());
        const int atTake=sequence->getCurTick();
        QTest::mouseClick(take,Qt::LeftButton);
        QTRY_COMPARE(group().value("active").toString(),id);
        QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&qAbs(sequence->getCurTick()-atTake)<220,4000);
        QTRY_VERIFY(sequence->getCurTick()>atTake+120);
        QVERIFY(noteAtPhrase(tide)&&noteAtPhrase(tide)->pitch()==newPitch);
    }
    QVERIFY(click("play"));
    QTRY_VERIFY(!sequence->isPlaying());
    sequence->synchronizeStoppedGui();
    auto variantsDock=main->findChild<QDockWidget*>("kumoPanel/regionalVariantsDock");
    QVERIFY(variantsDock&&variantsDock->close());
    QVERIFY(click("daw"));
    QVERIFY(captured("performance"));
    auto extra=main->findChild<QToolButton*>("studioMoreTools");
    auto details=main->findChild<QWidget*>("performanceDetailTools");
    auto strip=main->findChild<QWidget*>("performanceControlScroll");
    QVERIFY(extra&&extra->isVisible()&&details&&details->isHidden()&&strip);
    const int compact=strip->height();
    QTest::mouseClick(extra,Qt::LeftButton);
    QTRY_VERIFY(details->isVisible()&&strip->height()>compact);
    auto parameter=main->findChild<QWidget*>("performanceParameterCanvas");
    auto number=main->findChild<QDoubleSpinBox*>("performanceValue");
    auto write=main->findChild<QPushButton*>("performanceWriteValue");
    QVERIFY(parameter&&number&&write&&write->isVisible());
    QTest::qWait(80);
#ifdef Q_OS_WIN
    rightBox172(parameter);
#else
    const QPoint from(PerformanceViewport::timelineStart+2,PerformanceViewport::parameterPadding+2);
    const QPoint to(parameter->width()-PerformanceViewport::rightMargin-2,parameter->height()-PerformanceViewport::parameterPadding-2);
    QTest::mousePress(parameter,Qt::RightButton,Qt::NoModifier,from);
    QMouseEvent move(QEvent::MouseMove,to,Qt::NoButton,Qt::RightButton,Qt::NoModifier);
    QCoreApplication::sendEvent(parameter,&move);
    QTest::mouseRelease(parameter,Qt::RightButton,Qt::NoModifier,to);
#endif
    const auto selectedCount=tide->selection().noteList().size();
    QVERIFY(selectedCount>2&&noteAtPhrase(tide)->selected());
    const auto offset=noteAtPhrase(tide)->veloOffset();
    const auto previous=tide->undoStack()->getCurIdx();
    number->setValue(74);
    QTest::mouseClick(write,Qt::LeftButton);
    QTRY_COMPARE(tide->undoStack()->getCurIdx(),previous+1);
    const auto editedOffset=noteAtPhrase(tide)->veloOffset();
    QVERIFY(offset!=editedOffset);
    getAction("undo")->trigger();
    QTRY_COMPARE(noteAtPhrase(tide)->veloOffset(),offset);
    getAction("redo")->trigger();
    QTRY_COMPARE(noteAtPhrase(tide)->veloOffset(),editedOffset);
    QTest::mouseClick(extra,Qt::LeftButton);
    QTRY_VERIFY(details->isHidden()&&strip->height()==compact);
    auto closeEditor=main->findChild<QToolButton*>("performanceCloseEditor");
    QVERIFY(closeEditor&&closeEditor->isVisible());
    QTest::mouseClick(closeEditor,Qt::LeftButton);
    QTRY_VERIFY(main->centralWidget()->isVisible()&&main->property("kumoWorkspaceView").toString()=="arrange");
    QVERIFY(click("editor"));
    QTRY_VERIFY(editorDock->isVisible());
    QVERIFY(click("editor"));
    QTRY_VERIFY(!editorDock->isVisible());
    QVERIFY(click("engrave"));
    auto engrave=main->findChild<QDockWidget*>("kumoEngravingTools");
    QTRY_VERIFY(engrave&&engrave->isVisible());
    QVERIFY(captured("engrave"));
    QVERIFY(click("post"));
    QVERIFY(captured("post"));
    QVERIFY(click("video"));
    auto video=main->findChild<QDockWidget*>("kumoPanel/score-video");
    QTRY_VERIFY(video&&video->isVisible());
    QVERIFY(captured("video"));
    QVERIFY(click("video"));
    QTRY_VERIFY(!video->isVisible());
    QVERIFY(click("transcribe"));
    main->resize(1920,1080);
    QTest::qWait(900);
    QVERIFY(captured("large"));
    QVERIFY(spectrum->height()>main->height()/2);
    auto wave=main->findChild<QWidget*>("studioWaveform"); QVERIFY(wave&&wave->isVisible());
    auto plot=main->findChild<QWidget*>("transcriptionSpectrumCanvas");QVERIFY(plot&&plot->isVisible());
    auto roll=main->findChild<QToolButton*>("studioRoll");QVERIFY(roll&&roll->isVisible());
    QTest::mouseClick(wave,Qt::LeftButton,Qt::NoModifier,QPoint(wave->width()/2,wave->height()/2));
    QTest::keyClick(plot,Qt::Key_Space);
    QTRY_VERIFY_WITH_TIMEOUT(project->property("playing").toBool(),6000);
    QTRY_VERIFY(root->property("shownPosition").toDouble()>8100);
    QTest::keyClick(plot,Qt::Key_Space);
    QTRY_VERIFY(!project->property("playing").toBool());
    QTest::mouseClick(roll,Qt::LeftButton);
    auto notes=main->findChild<QWidget*>("performanceNotesArea");QVERIFY(notes&&notes->isVisible());
    QVERIFY(captured("roll"));
    auto copy=folder.filePath("studio-reopen.mscz");
    QVERIFY(main->saveAs(tide,false,copy,"mscz"));
    main->closeScore(tide);
    QTest::qWait(100);
    QVERIFY(!nav->isVisible()&&!enable->isChecked());
    auto restored=main->readScore(copy);QVERIFY(restored);
    main->setCurrentScoreView(main->appendScore(restored));
    sequence->setScoreView(main->currentScoreView());
    QTRY_VERIFY(nav->isVisible()&&enable->isChecked()&&notes->isVisible()&&spectrum->isVisible());
    QCOMPARE(main->property("kumoWorkspaceView").toString(),QString("transcribe"));
    QTRY_VERIFY_WITH_TIMEOUT(wave->isVisible() && root->property("audioReady").toBool(),8000);
    QVERIFY(captured("reopen"));
    auto savedNote=noteAtPhrase(restored);QVERIFY(savedNote);
    QCOMPARE(savedNote->pitch(),newPitch);
    QCOMPARE(savedNote->veloOffset(),editedOffset);
    qInfo()<<"Studio reopened phrase"<<originalPitch<<newPitch<<"notes"<<int(selectedCount)<<"velocity"<<offset<<editedOffset;
    main->resize(1366,768);
    QVERIFY(click("classic"));
    QVERIFY(captured("classic"));
    QVERIFY(!enable->isChecked()&&!nav->isVisible());
    QVERIFY(main->centralWidget()->isVisible());
    QVERIFY(qAbs(palette->width()-classicWidth)<6);
    QVERIFY(!QWidget::mouseGrabber()&&!QGuiApplication::modalWindow());
    return;
}

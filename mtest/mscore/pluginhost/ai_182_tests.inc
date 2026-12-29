// Copyright (C) 2026 Freddd13 and contributors; GPL version 2.
// Run on a private desktop. A peer in this test directory drives the packaged
// MCP over stdio and the real per-test WebSocket bridge.
if (qEnvironmentVariableIsSet("KUMO_AI_CHECK")) {
    auto folder=QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    auto oldState=qgetenv("MCP_MUSESCORE_STATE_DIR");
    qputenv("MCP_MUSESCORE_STATE_DIR",folder.absolutePath().toUtf8());
    auto restore=qScopeGuard([&]{shutdownBuiltinAI();qputenv("MCP_MUSESCORE_STATE_DIR",oldState);});
    auto tide=main->readScore(qEnvironmentVariable("KUMO_PIANO_STUDY")); QVERIFY(tide);
    tide->setExpandRepeats(true);
    main->setCurrentScoreView(main->appendScore(tide));
    sequence->setScoreView(main->currentScoreView());
    QTRY_VERIFY(!main->property("kumoRestoringWorkspace").toBool());
    main->resize(1366,768);
    auto studio=main->findChild<QAction*>("kumo-workspace-studio");
    QVERIFY(studio);
    if (!studio->isChecked()) studio->trigger();
    main->show();
    QTest::qWait(240);
    QSettings().setValue("workflow/aiEnabled",true);
    initializeBuiltinAI();
    auto button=[&](QString id){return main->findChild<QPushButton*>("ai"+id);};
    auto file=[&](QString name){QFile out(folder.filePath(name));return out.open(QIODevice::WriteOnly);};
    auto reply=[&](QString name){return QFileInfo::exists(folder.filePath(name))||QFileInfo::exists(folder.filePath("error.txt"));};
    auto screenshot=[&](const QString& fileName){
        auto image=main->grab().toImage();
        if (paletteView->isVisible()) {
            QPainter painter(&image);
            painter.drawImage(main->mapFromGlobal(paletteView->mapToGlobal(QPoint())),paletteView->grabWindow());
        }
        return image.save(folder.filePath(fileName));
    };
    auto m1=tide->firstMeasure(),m4=m1->nextMeasure()->nextMeasure()->nextMeasure();
    auto bass=toChord(tide->findCR(m1->tick(),4))->notes().front();
    auto endRange=m4->nextMeasure()->first(SegmentType::ChordRest);
    const int old=bass->pitch();
    const int pass=tide->lastMeasure()->endTick().ticks();
    const int index=tide->undoStack()->getCurIdx();
    sequence->startAtUTick(pass+60,pass);
    QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying()&&sequence->getCurEventTick()>pass+60,4000);
    QSignalSpy stopped(sequence,SIGNAL(stopped()));
    tide->select(bass,SelectType::SINGLE,1);
    tide->selection().setRange(m1->first(SegmentType::ChordRest),endRange,1,2);
    tide->selection().updateSelectedElements();
    main->endCmd();
    auto pin=getAction("kumo-ai-pin");
    QVERIFY(pin&&pin->isEnabled());
    pin->trigger();
    QTRY_VERIFY(button("Copy")&&button("Copy")->isVisible());
    auto task=main->findChild<QComboBox*>("aiTask");
    QVERIFY(task);
    task->setFocus();
    QTest::keyClick(task,Qt::Key_Home);
    QTRY_COMPARE(main->findChild<QComboBox*>("aiTarget")->currentData().toString(),QString("left"));
    auto extra=main->findChild<QLineEdit*>("aiInstruction");
    QVERIFY(extra);
    QTest::keyClicks(extra,"legato");
    QTest::mouseClick(button("Copy"),Qt::LeftButton);
    QVERIFY(QApplication::clipboard()->text().contains("legato"));
    tide->select(toChord(tide->findCR(m4->nextMeasure()->tick(),0))->notes().front(),SelectType::SINGLE,0);
    main->endCmd();
    QVERIFY(file("read.now"));
    QTRY_VERIFY_WITH_TIMEOUT(reply("first.ok"),30000);
    QVERIFY(!QFileInfo::exists(folder.filePath("error.txt")));
    QCOMPARE(stopped.count(),0);
    QVERIFY(sequence->isPlaying());
    QCOMPARE(bass->pitch(),old);
    QCOMPARE(tide->undoStack()->getCurIdx(),index);
    auto dock=main->findChild<QDockWidget*>("kumoPanel/AiCollaboration");
    QVERIFY(dock);
    auto takes=[&]{return dock->findChildren<QToolButton*>("aiTake");};
    QTRY_COMPARE(takes().size(),3);
    auto check=dock->findChildren<QCheckBox*>();
    for (auto c:check) if(c->text()==QString::fromUtf8("循环这段"))
        QTest::mouseClick(c,Qt::LeftButton,Qt::NoModifier,QPoint(7,c->height()/2));
    QTest::mouseClick(takes()[1],Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying() && button("Apply")->isEnabled(),4000);
    QTest::qWait(430);
    auto strip=main->currentScoreView()->findChild<QFrame*>("aiPhraseStrip");
    QTRY_VERIFY(strip && strip->isVisible());
    for(auto badge:main->currentScoreView()->findChildren<QToolButton*>())
        if(badge->objectName().startsWith("regionalScoreSwitch/") && badge->isVisible())
            QVERIFY(!badge->geometry().intersects(strip->geometry()));
    auto foot=dock->findChild<QLabel*>("aiConnectionFooter");
    QVERIFY(foot && !foot->visibleRegion().isEmpty());
    auto quickUse=strip->findChild<QToolButton*>("aiStripApply");
    QVERIFY(quickUse && quickUse->isVisible());
    for (auto c:check) if(c->text()==QString::fromUtf8("保留主旋律")) {
        c->click();
        QCOMPARE(takes().size(),3);
        QVERIFY(sequence->isPlaying() && takes()[1]->isChecked());
        c->click();
    }
    QVERIFY(screenshot("ai-phrase.png"));
    QCOMPARE(stopped.count(),0);
    const int firstStops=stopped.count();
    for (int i : {2,0,1,2}) {
        const int before=sequence->getCurEventTick();
        auto onScore=strip->findChildren<QToolButton*>("aiTake");
        QCOMPARE(onScore.size(),3);
        QTest::mouseClick(onScore[i],Qt::LeftButton);
        QTest::qWait(95);
        const int after=sequence->getCurEventTick();
        qInfo()<<"take"<<i<<"at"<<before<<after<<"stops"<<stopped.count();
        QVERIFY(sequence->isPlaying() && after>=before && after-before<750);
        QVERIFY(takes()[i]->isChecked());
        QCOMPARE(stopped.count(),firstStops);
    }
    main->resize(1920,1080);
    QTest::qWait(180);
    QVERIFY(screenshot("ai-compare.png"));
    // Cross a real loop boundary, then confirm the second pass and re-edit.
    QTRY_VERIFY_WITH_TIMEOUT(stopped.count()>firstStops,10500);
    QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying() && sequence->getCurEventTick()>=pass
                             && sequence->getCurEventTick()<pass+2800,2800);
    qInfo()<<"loop resumed"<<sequence->getCurEventTick()<<"pass starts"<<pass;
    QTest::mouseClick(button("Revise"),Qt::LeftButton);
    QVERIFY(file("revise.now"));
    QTRY_VERIFY_WITH_TIMEOUT(reply("second.ok"),20000);
    QVERIFY(!QFileInfo::exists(folder.filePath("error.txt")));
    QTRY_COMPARE(takes().size(),2);
    QTest::mouseClick(takes()[1],Qt::LeftButton);
    QTRY_VERIFY(button("Apply")->isEnabled() && sequence->isPlaying());
    QTest::qWait(180);
    QTest::mouseClick(button("Variant"),Qt::LeftButton);
    QTRY_COMPARE(tide->undoStack()->getCurIdx(),index+1);
    QCOMPARE(bass->pitch(),old);
    auto savedTakes=RegionalVariants::state(tide)["groups"].toList();
    QCOMPARE(savedTakes.size(),1);
    QCOMPARE(savedTakes.first().toMap()["variants"].toList().size(),3);
    QTRY_VERIFY(sequence->isPlaying());
    QTest::qWait(180);
    QTest::mouseClick(button("Apply"),Qt::LeftButton);
    QTRY_COMPARE(tide->undoStack()->getCurIdx(),index+2);
    QCOMPARE(bass->pitch(),old+12);
    QCOMPARE(bass->veloOffset(),61);
    QTRY_VERIFY_WITH_TIMEOUT(sequence->isPlaying(),3500);
    sequence->stopWait();
    sequence->synchronizeStoppedGui();
    main->cmd(getAction("undo"));
    QCOMPARE(bass->pitch(),old);
    QCOMPARE(tide->undoStack()->getCurIdx(),index+1);
    QFileInfo savedFile(folder.filePath("ai-alternative.mscz"));
    QVERIFY(tide->saveCompressedFile(savedFile,false,false));
    std::unique_ptr<MasterScore> reopened(main->readScore(savedFile.absoluteFilePath()));
    QVERIFY(reopened);
    auto group=RegionalVariants::state(reopened.get())["groups"].toList().first().toMap();
    auto alternatives=group["variants"].toList();
    QCOMPARE(alternatives.size(),3);
    reopened->startCmd();
    auto changed=RegionalVariants::select(reopened.get(),group["id"].toString(),alternatives.last().toMap()["id"].toString());
    reopened->endCmd(changed.contains("error"));
    QVERIFY2(!changed.contains("error"),qUtf8Printable(changed["error"].toString()));
    auto retained=toChord(reopened->findCR(Fraction(),4))->notes().front();
    QCOMPARE(retained->pitch(),old+12);
    QCOMPARE(retained->veloOffset(),61);
    QTest::mouseClick(button("Clear"),Qt::LeftButton);
    QTRY_COMPARE(takes().size(),0);
    QTest::mouseClick(button("Unpin"),Qt::LeftButton);
    QVERIFY(tide->property("kumoAiPin").toMap().isEmpty());
    getAction("kumo-ai-work")->trigger();
    main->closeScore(tide);
    main->closeScore(score);
    return;
}

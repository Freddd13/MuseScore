// SPDX-License-Identifier: GPL-2.0-or-later
if(qEnvironmentVariableIsSet("KUMO_PHRASE_CHECK")) {
    auto folder=QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    auto tide=main->readScore(qEnvironmentVariable("KUMO_PIANO_STUDY"));QVERIFY(tide);
    tide->setExpandRepeats(true);
    main->setCurrentScoreView(main->appendScore(tide));sequence->setScoreView(main->currentScoreView());
    QTRY_VERIFY(!main->property("kumoRestoringWorkspace").toBool());
    main->resize(1366,768);auto studio=main->findChild<QAction*>("kumo-workspace-studio");QVERIFY(studio);
    if(!studio->isChecked())studio->trigger();
    main->show();QTest::qWait(200);
    auto m1=tide->firstMeasure();
    auto bass=toChord(tide->findCR(m1->tick(),4))->notes().front();
    const int old=bass->veloOffset();
    const auto type=bass->veloType();
    const int index=tide->undoStack()->getCurIdx();
    tide->selection().setRange(m1->first(SegmentType::ChordRest),
        m1->nextMeasure()->nextMeasure()->first(SegmentType::ChordRest),0,2);
    tide->selection().updateSelectedElements();main->endCmd();
    auto action=main->findChild<QAction*>("kumoPhraseAction");QVERIFY(action);
    action->trigger();
    auto button=[&](QString name){return main->findChild<QPushButton*>("phrase"+name);};
    auto grid=main->findChild<QWidget*>("phraseGrid");QVERIFY(grid);
    QTRY_VERIFY(grid->isVisible()&&button("Apply")->isEnabled());QTest::qWait(200);
    int count=grid->property("attackCount").toInt();
    QVERIFY(count>10);
    const int x=15+(grid->width()-22)/(2*count);
    const int y=grid->height()-45-qRound(grid->property("firstCandidate").toInt()*(grid->height()-67)/127.);
    QTest::mousePress(grid,Qt::LeftButton,Qt::NoModifier,{x,y});
    QTest::mouseRelease(grid,Qt::LeftButton,Qt::NoModifier,{x,y+10});
    const int frozen=grid->property("firstCandidate").toInt();
    QVERIFY(frozen<grid->property("firstCurrent").toInt());
    QCOMPARE(button("Lock")->text(),QString("解锁"));
    main->findChild<QSlider*>("phraseAmount3")->setValue(5);
    QCOMPARE(frozen,grid->property("firstCandidate").toInt());
    QTest::mousePress(grid,Qt::RightButton,Qt::NoModifier,{10,25});
    QTest::mouseRelease(grid,Qt::RightButton,Qt::NoModifier,{154,grid->height()-41});
    auto choice=main->findChild<QComboBox*>("phraseRole");QVERIFY(choice&&choice->isEnabled());
    QTest::keyClick(choice,Qt::Key_Down);
    QCOMPARE(frozen,grid->property("firstCandidate").toInt());
    QTest::mouseClick(button("Original"),Qt::LeftButton);
    QTRY_VERIFY(sequence->isPlaying()&&sequence->getCurEventTick()>40);
    QSignalSpy stops(sequence,SIGNAL(stopped()));
    int at=sequence->getCurEventTick();
    QTest::mouseClick(button("Proposed"),Qt::LeftButton);
    QTest::qWait(170);
    QCOMPARE(stops.count(),0);QVERIFY(sequence->getCurEventTick()>=at);
    QTest::mouseMove(grid,{x,y+10});QTest::qWait(70);
    auto image=main->grab().toImage();
    if (paletteView->isVisible()) {
        QPainter painter(&image);
        painter.drawImage(main->mapFromGlobal(paletteView->mapToGlobal(QPoint())),paletteView->grabWindow());
    }
    QVERIFY(image.save(folder.filePath("phrase.png")));
    QTest::mouseClick(button("Selected"),Qt::LeftButton);
    QTRY_COMPARE(tide->undoStack()->getCurIdx(),index+1);
    QVERIFY(bass->veloOffset()!=old || type!=bass->veloType());
    QFileInfo path(folder.filePath("phrase.mscz"));
    QVERIFY(tide->saveCompressedFile(path,false,false));
    std::unique_ptr<MasterScore> reopened(main->readScore(path.absoluteFilePath()));
    QVERIFY(reopened&&reopened->metaTag("kumo.phraseVelocity.v1").contains("lock"));
    QTest::mouseClick(button("Restore"),Qt::LeftButton);
    QCOMPARE(bass->veloOffset(),old);QVERIFY(bass->veloType()==type);
    main->cmd(getAction("undo"));main->cmd(getAction("undo"));
    QCOMPARE(tide->undoStack()->getCurIdx(),index);
    QCOMPARE(bass->veloOffset(),old);
    main->closeScore(tide);main->closeScore(score);
    return;
}

// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
// One pass through the second occurrence: take two notes, audition them,
// import a reference, then change documents and reopen the saved work.
{
    auto plot=pane->findChild<QWidget*>("transcriptionSpectrumCanvas");
    auto send=pane->findChild<QToolButton*>("studioSendToMidi");
    auto tracks=main->findChild<QWidget*>("midiTrackPane");
    auto list=main->findChild<QTreeWidget*>("midiTrackList");
    auto audition=main->findChild<QToolButton*>("midiTrackPlay");
    QVERIFY(plot&&send&&tracks&&list&&audition);
    auto snapshot=[&] {
        QVariantMap state;
        QMetaObject::invokeMethod(tracks,"state",Q_RETURN_ARG(QVariantMap,state));
        return state;
    };
    auto rows=[&]{return snapshot().value("tracks").toList();};
    QTRY_VERIFY(tracks->isVisible()&&plot->isVisible()&&send->isVisible());
    QTRY_VERIFY(rows().isEmpty());
    auto pick=[&](int percent,int height) {
        QTest::mouseClick(plot,Qt::LeftButton,Qt::NoModifier,
                          QPoint(percent*plot->width()/100,height*plot->height()/100));
    };
    // The track added above enters the score when reference playback stops.
    QTRY_COMPARE(QJsonDocument::fromJson(tide->metaTag("kumo.reference").toUtf8())
                 .toVariant().toMap().value("tracks").toList().size(),2);
    const auto previous=tide->undoStack()->getCurIdx();
    pick(65,45);
    QTRY_VERIFY(send->isEnabled());
    QCOMPARE(tide->undoStack()->getCurIdx(),previous);
    QTest::mouseClick(send,Qt::LeftButton);
    QCOMPARE(tide->undoStack()->getCurIdx(),previous+1);
    QTest::qWait(200);
    QVERIFY(main->grab().save(folder.filePath("scratch-first.png")));
    QTRY_COMPARE(rows().size(),1);
    const auto take=rows().first().toMap();
    QCOMPARE(take.value("associationId").toString(),QString("tide-2"));
    QCOMPARE(take.value("noteCount").toInt(),1);
    QCOMPARE(tide->undoStack()->getCurIdx(),previous+1);
    getAction("undo")->trigger();
    QTRY_VERIFY(rows().isEmpty());
    getAction("redo")->trigger();
    QTRY_COMPARE(rows().size(),1);
    pick(24,54);
    QTRY_VERIFY(send->isEnabled());
    QTest::mouseClick(send,Qt::LeftButton);
    QTest::qWait(200);
    QCOMPARE(rows().size(),1);
    QCOMPARE(rows().first().toMap().value("noteCount").toInt(),2);
    QCOMPARE(snapshot().value("selectedNotes").toInt(),1);
    QVERIFY(main->grab().save(folder.filePath("scratch-179.png")));
    QTRY_VERIFY(audition->isVisible()&&audition->isEnabled());
    QTRY_VERIFY(sequence->backgroundRenderingIdle());
    auto clockLabel=nav->findChild<QLabel*>("studioClock");
    QTRY_VERIFY(clockLabel && clockLabel->text().startsWith("00:03."));
    QTest::mouseClick(play,Qt::LeftButton);
    QTRY_VERIFY(audio->property("playing").toBool());
    // Keep the actual take and its clip while moving the spectrum between windows.
    {
        auto move=pane->findChild<QToolButton*>("spectrumDetach");
        QVERIFY(move&&move->isVisible());
        const auto firstPosition=root->property("shownPosition").toDouble();
        const auto sourceWidth=sources->width();
        const auto activeTake=snapshot().value("activeId");
        QTest::mouseClick(move,Qt::LeftButton);
        auto detached=main->findChild<QDockWidget*>("kumoEditorArea/transcriptionSpectrumPane");
        QTRY_VERIFY(detached&&detached->isVisible()&&detached->isFloating()&&plot->isVisible());
        QTest::qWait(260);
        auto settings=pane->findChild<QToolButton*>("spectrumDisplaySettings");
        auto grid=pane->findChild<QToolButton*>("spectrumGridSettings");
        QVERIFY(settings&&grid);
        // A saved layout may already have one narrow panel open.
        detached->resize(760,440);
        if (toggle->isChecked()) QTest::mouseClick(toggle, Qt::LeftButton);
        if (settings->isChecked()) QTest::mouseClick(settings, Qt::LeftButton);
        QTRY_VERIFY(plot->width()>560 && !sources->isVisible());
        QVERIFY(detached->grab().save(folder.filePath("floating-take.png")));
        auto peekKey=Shortcut::getShortcut("spectrum-peek-score");QVERIFY(peekKey);
        const auto previousKeys=peekKey->keys();
        peekKey->setKeys(QList<QKeySequence>{QKeySequence(Qt::CTRL|Qt::Key_F7)});
        plot->setFocus();
        QTest::keyPress(plot,Qt::Key_F7,Qt::ControlModifier);
        QTRY_VERIFY(peekSheet->isVisible());
        QKeyEvent repeated(QEvent::KeyRelease,Qt::Key_F7,Qt::ControlModifier,QString(),true);
        QApplication::sendEvent(plot,&repeated);
        QVERIFY(peekSheet->isVisible());
        QVERIFY(detached->grab().save(folder.filePath("floating-peek.png")));
        QTest::keyRelease(plot,Qt::Key_F7,Qt::ControlModifier);
        QVERIFY(!peekSheet->isVisible());
        QVERIFY(audio->property("playing").toBool());
        peekKey->setKeys(previousKeys);
        QTest::mouseClick(toggle, Qt::LeftButton);
        QTRY_VERIFY(sources->isVisible() && tracks->isVisible() && plot->width()>390);
        QTest::mouseClick(grid, Qt::LeftButton);
        QTRY_VERIFY(settings->isChecked() && !sources->isVisible() && plot->width()>360);
        auto beatScroll=pane->findChild<QScrollArea*>("spectrumBeatScroll");
        QTRY_VERIFY(beatScroll && beatScroll->isVisible());
        QTest::qWait(80);
        QVERIFY(detached->grab().save(folder.filePath("floating-grid.png")));
        QCOMPARE(beatScroll->horizontalScrollBar()->maximum(),0);
        QTest::mouseClick(settings, Qt::LeftButton);
        QTRY_VERIFY(plot->width()>560);
        QCOMPARE(snapshot().value("activeId"),activeTake);
        QVERIFY(main->grab().save(folder.filePath("floating-roll.png")));
        QVERIFY(audio->property("playing").toBool());
        auto full=detached->findChild<QAction*>("kumoPanelFullscreen");
        QVERIFY(full&&full->isEnabled());
        full->trigger();
        QTRY_VERIFY(detached->isFullScreen());
        if (detached->width()>=1080) QTRY_VERIFY(toggle->isChecked() && settings->isChecked());
        QTest::qWait(150);
        full->trigger();
        QTRY_VERIFY(!detached->isFullScreen()&&move->isVisible()&&plot->width()>560);
        QTest::mouseClick(move,Qt::LeftButton);
        QTRY_VERIFY(detached->isHidden()&&plot->isVisible());
        QTest::qWait(200);
        QVERIFY(main->grab().save(folder.filePath("returned-take.png")));
        QVERIFY(audio->property("playing").toBool());
        QTRY_VERIFY(root->property("shownPosition").toDouble()>firstPosition+100.);
        QCOMPARE(snapshot().value("activeId"),activeTake);
        QCOMPARE(active->currentData().toMap().value("id").toString(),QString("tide-2"));
        QVERIFY(tracks->isVisible()&&sources->isVisible()&&audition->isVisible()&&send->isVisible());
        QTRY_VERIFY(qAbs(sources->width()-sourceWidth)<8);
        // Unequal-height displays: an intentional span, a centre in a gap,
        // then removal of the left screen while the spectrum is floating.
        const QRect right(0,0,1366,728), left(-1920,-500,1920,1040);
        const QRect spanning(-480,80,790,430), overGap(-400,-440,940,420);
        QCOMPARE(restoredPanelFrame(spanning,{left,right},right),spanning);
        QVERIFY(left.contains(restoredPanelFrame(overGap,{left,right},right)));
        QVERIFY(right.contains(restoredPanelFrame(left,{right},right)));
        // A second display may no longer be attached at next launch.
        QTest::mouseClick(move,Qt::LeftButton);
        QTRY_VERIFY(detached->isFloating() && detached->isVisible());
        detached->move(-6000,-2200);
        QTest::mouseClick(move,Qt::LeftButton);
        QTRY_VERIFY(detached->isHidden());
        QTest::mouseClick(move,Qt::LeftButton);
        QTRY_VERIFY(detached->isVisible());
        QTRY_VERIFY(QGuiApplication::screenAt(detached->frameGeometry().center()));
        QTRY_VERIFY(detached->screen()->availableGeometry().contains(detached->frameGeometry()));
        QTest::mouseClick(move,Qt::LeftButton);
        QTRY_VERIFY(detached->isHidden() && plot->isVisible() && audition->isVisible());
        QVERIFY(audio->property("playing").toBool());
        QVERIFY(!QWidget::mouseGrabber());
    }
    QTest::mouseClick(audition,Qt::LeftButton);
    QTRY_VERIFY(!audio->property("playing").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(midiTrackPlaybackState().value("playing").toBool(),3000);
    QTRY_VERIFY(play->isChecked());
    QTest::mouseClick(play,Qt::LeftButton);
    QTRY_VERIFY(!midiTrackPlaybackState().value("playing").toBool());
    QVERIFY(!audio->property("playing").toBool());
    QVERIFY(!sequence->isPlaying());
    // A hand-drawn interval retains its span, separately from a point pick.
    auto tool=pane->findChild<QComboBox*>("transcriptionTool");
    QVERIFY(tool&&tool->isVisible());
    tool->setCurrentIndex(3);
    const QPoint edge(plot->width()*35/100,plot->height()/2);
    QTest::mousePress(plot,Qt::LeftButton,Qt::NoModifier,edge);
    QTest::mouseRelease(plot,Qt::LeftButton,Qt::NoModifier,edge+QPoint(plot->width()/10,0));
    QTRY_VERIFY(send->isEnabled());
    QTest::mouseClick(send,Qt::LeftButton);
    QTRY_COMPARE(rows().first().toMap().value("noteCount").toInt(),3);
    tool->setCurrentIndex(0);
    const auto file=qEnvironmentVariable("KUMO_EXTERNAL_MIDI");
    if (!file.isEmpty()) {
        QVERIFY(QMetaObject::invokeMethod(tracks,"importFile",Q_ARG(QString,file)));
        QTRY_VERIFY_WITH_TIMEOUT(rows().size()>1,10000);
        auto imported=rows();
        QVERIFY(imported[1].toMap().value("mute").toBool());
        auto remove=tracks->findChild<QToolButton*>("midiTrackDelete");
        auto recover=tracks->findChild<QToolButton*>("midiTrackRestore");
        QVERIFY(remove&&recover&&remove->isVisible()&&recover->isVisible());
        QTest::mouseClick(remove,Qt::LeftButton);
        QTRY_COMPARE(rows().size(),imported.size()-1);
        QTest::mouseClick(recover,Qt::LeftButton);
        QTRY_COMPARE(rows().size(),imported.size());
    }
    QTest::mouseClick(toggle,Qt::LeftButton);
    QTRY_VERIFY(!sources->isVisible());
    QTest::mouseClick(toggle,Qt::LeftButton);
    QTRY_VERIFY(tracks->isVisible()&&sources->isVisible());
    main->resize(1366,768);
    QTest::qWait(300);
    QVERIFY(main->grab().save(folder.filePath("scratch-small.png")));
    const auto expected=rows();
    const auto expectedId=snapshot().value("activeId").toString();
    QVERIFY(!expectedId.isEmpty());
    const auto copy=folder.filePath("scratch-reopen.mscz");
    QVERIFY(main->saveAs(tide,false,copy,"mscz"));
    main->closeScore(tide);
    QTest::qWait(100);
    auto restored=main->readScore(copy);QVERIFY(restored);
    main->setCurrentScoreView(main->appendScore(restored));
    sequence->setScoreView(main->currentScoreView());
    QTRY_VERIFY(nav->isVisible()&&enable->isChecked()&&tracks->isVisible());
    QTRY_COMPARE(rows().size(),expected.size());
    QTRY_COMPARE(snapshot().value("activeId").toString(),expectedId);
    QCOMPARE(rows().first().toMap().value("noteCount").toInt(),3);
    QCOMPARE(rows().first().toMap().value("associationId").toString(),QString("tide-2"));
    QTRY_VERIFY_WITH_TIMEOUT(root->property("audioReady").toBool(),10000);
    QTest::qWait(300);
    QVERIFY(main->grab().save(folder.filePath("scratch-reopened.png")));
    QTRY_COMPARE(active->currentData().toMap().value("id").toString(),QString("tide-2"));
    QTRY_COMPARE(root->property("selectedAssociation").toInt(),1);
    // The draft borrows the roll. The original take and sidebar stay accessible.
    auto chosenTake=list->topLevelItem(1);
    QVERIFY(chosenTake);
    list->scrollToItem(chosenTake);
    const auto takeRect=list->visualItemRect(chosenTake);
    QTest::mouseClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,QPoint(32,takeRect.center().y()));
    QTRY_COMPARE(snapshot().value("activeId").toString(),take.value("id").toString());
    auto draft=main->findChild<QToolButton*>("midiTrackAdopt");
    QVERIFY(draft&&draft->isVisible());
    QTest::mouseClick(draft,Qt::LeftButton);
    auto dialog=main->findChild<QDialog*>("midiTrackAdoptDialog");
    QTRY_VERIFY(dialog&&dialog->isVisible());
    auto box=dialog->findChild<QDialogButtonBox*>();
    QVERIFY(box&&box->button(QDialogButtonBox::Ok));
    QTest::mouseClick(box->button(QDialogButtonBox::Ok),Qt::LeftButton);
    auto draftBar=main->findChild<QWidget*>("rollWritingBar");
    QTRY_VERIFY(draftBar&&draftBar->isVisible()&&list->isVisible());
    QTRY_VERIFY(snapshot().value("activeId").toString().isEmpty());
    auto applyDraft=main->findChild<QToolButton*>("rollWriteApply");
    QTRY_VERIFY(applyDraft&&applyDraft->isEnabled()&&applyDraft->isVisible());
    QVERIFY(main->grab().save(folder.filePath("scratch-draft.png")));
    QVERIFY(pane->isVisible() && plot->isVisible() && sources->isVisible());
    auto writing=qApp->findChild<QAction*>("kumo-roll-writing");
    QVERIFY(writing&&writing->isChecked());
    writing->trigger();
    // Release a middle-button pan over the piano keys. Moving over the image
    // afterwards must not continue panning or alter the playback position.
    auto spectrumView=[&] {
        QVariantMap value;
        QMetaObject::invokeMethod(pane,"viewInfo",Q_RETURN_ARG(QVariantMap,value));
        return value;
    };
    QTRY_VERIFY(plot->isVisible() && plot->width()>440);
    const auto centre=plot->rect().center();
    QTest::mousePress(plot,Qt::MiddleButton,Qt::NoModifier,centre);
    QTest::mouseRelease(plot,Qt::MiddleButton,Qt::NoModifier,QPoint(18,centre.y()));
    const auto releasedView=spectrumView();
    QVERIFY(releasedView.contains("from"));
    QMouseEvent moveBack(QEvent::MouseMove,centre,Qt::NoButton,Qt::NoButton,Qt::NoModifier);
    QCoreApplication::sendEvent(plot,&moveBack);
    QCOMPARE(spectrumView().value("from"),releasedView.value("from"));
    QCOMPARE(spectrumView().value("sourcePosition"),releasedView.value("sourcePosition"));
    // Restoring an active take must still leave the score a click away.
    list->scrollToTop();
    QTest::mouseClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,
                      list->visualItemRect(list->topLevelItem(0)).center());
    QTRY_VERIFY(snapshot().value("activeId").toString().isEmpty());
    QTest::mouseClick(arrange,Qt::LeftButton);
    QTRY_VERIFY(main->centralWidget()->isVisible());
    QVERIFY(!QGuiApplication::modalWindow());
}

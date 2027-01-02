// Real palette / inspector / event editor flow. GPL-2.0-or-later.
if (qEnvironmentVariableIsSet("KUMO_ORNAMENT_CHECK")) {
    QDir output(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    QFile xml(output.filePath("exercise.mscx"));
    QVERIFY(xml.open(QIODevice::WriteOnly));
    xml.write(R"(<museScore version="3.02"><Score><Division>480</Division>
<Part><Staff id="1"><StaffType group="pitched"><name>stdNormal</name></StaffType></Staff><trackName>Piano</trackName><Instrument id="piano"><trackName>Piano</trackName><instrumentId>keyboard.piano</instrumentId><Channel/></Instrument></Part><Staff id="1">)");
    for (int measure=0; measure<3; ++measure) {
        xml.write("<Measure>");
        for(int track=0; track<(measure==0?4:1); ++track) {
            xml.write("<voice>");
            if (!measure && !track) xml.write("<TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>");
            if (measure==2)
                xml.write("<Chord><acciaccatura/><durationType>eighth</durationType><Note><pitch>62</pitch><tpc>16</tpc></Note></Chord>");
            xml.write("<Chord><durationType>whole</durationType>");
            if (!track) xml.write("<Note><pitch>60</pitch><tpc>14</tpc></Note><Note><pitch>64</pitch><tpc>18</tpc></Note>");
            xml.write("<Note><pitch>"+QByteArray::number(track ? 60-5*track : 67)+"</pitch><tpc>"
                      +QByteArray::number(track ? 14+track : 15)+"</tpc></Note></Chord></voice>");
        }
        xml.write("</Measure>");
    }
    xml.write("</Staff></Score></museScore>");
    xml.close();
    auto sheet = main->readScore(xml.fileName()); QVERIFY(sheet);
    main->setCurrentScoreView(main->appendScore(sheet));
    sequence->setScoreView(main->currentScoreView());
    main->resize(1366,768); main->show(); QTest::qWait(400);
    auto first = sheet->firstMeasure()->first(SegmentType::ChordRest);
    auto primary = toChord(first->element(0));
    Trill sample(sheet); sample.setTrack(0);
    Trill* actual = nullptr;
    for(int track=3; track>=0; --track) {
        auto chord = toChord(first->element(track));
        sheet->select(chord->upNote());sheet->update();QTest::qWait(50);
        Palette::applyPaletteElement(&sample);
        QTest::qWait(80);
        actual=nullptr;
        for (auto pair:sheet->spannerMap().map())
            if (pair.second->isTrill()) actual=toTrill(pair.second);
        QVERIFY(actual); QCOMPARE(actual->track(),track);
        sheet->createPlayEvents();
        qInfo()<<"ORNAMENT track"<<track<<chord->upNote()->playEvents().size();
        QVERIFY(chord->upNote()->playEvents().size()>1);
        for(int other=0; other<4; ++other)
            if(other!=track) QCOMPARE(toChord(first->element(other))->upNote()->playEvents().size(),1);
        if (track) { getAction("undo")->trigger(); QTest::qWait(90); }
    }
    QCOMPARE(primary->downNote()->playEvents().size(),1);
    if (!getAction("inspector")->isChecked()) getAction("inspector")->trigger();
    sheet->select(actual->frontSegment());sheet->update();main->endCmd();QTest::qWait(250);
    auto inspect = [&](QString n){return main->findChild<QComboBox*>(n);};
    auto capture = [&](QString name){QTest::qWait(150);main->grab().save(output.filePath(name+".png"));};
    auto bringBack = [&]{
        sheet->select(actual->frontSegment());sheet->update();main->endCmd();QTest::qWait(120);
        auto dock=main->findChild<QDockWidget*>("inspector");
        if (dock) main->resizeDocks({dock},{320},Qt::Horizontal);
        if (auto field=inspect("trillVoice")) {
            for (auto widget=field->parentWidget();widget;widget=widget->parentWidget()) {
                if (auto area=qobject_cast<QScrollArea*>(widget)) area->ensureWidgetVisible(field,20,35);
                if (auto panel=qobject_cast<QDockWidget*>(widget)) main->resizeDocks({panel},{320},Qt::Horizontal);
            }
        }
    };
    bringBack();
    capture("inspector");
    QVERIFY(inspect("trillSource"));
    QVERIFY(inspect("trillVoice"));
    inspect("trillVoice")->setCurrentIndex(3);
    QTest::qWait(60);sheet->createPlayEvents();
    QVERIFY(toChord(first->element(2))->upNote()->playEvents().size()>1);
    QCOMPARE(primary->upNote()->playEvents().size(),1);
    getAction("undo")->trigger();QTest::qWait(75);
    QCOMPARE(actual->playbackTrack(),0);
    bringBack();
    qInfo()<<"ORNAMENT restored"<<actual->playbackTrack();
    QVERIFY(inspect("trillSource"));
    inspect("trillSource")->setCurrentIndex(3);
    QVERIFY(inspect("trillTarget"));
    inspect("trillTarget")->setCurrentIndex(1);
    QVERIFY(inspect("trillFirst"));
    inspect("trillFirst")->setCurrentIndex(1);
    QVERIFY(main->findChild<QSpinBox*>("trillRate"));
    main->findChild<QSpinBox*>("trillRate")->setValue(6);
    QVERIFY(inspect("trillShape"));
    inspect("trillShape")->setCurrentIndex(2);
    sheet->createPlayEvents();
    auto carrier = primary->notes()[1];
    auto events = carrier->playEvents();
    qInfo()<<"ORNAMENT custom"<<events.size()<<int(actual->performance().source)<<actual->performance().pitch;
    if (auto field=inspect("trillShape")) {
        for (auto widget=field->parentWidget();widget;widget=widget->parentWidget())
            if (auto area=qobject_cast<QScrollArea*>(widget)) area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());
    }
    capture("trill");
    auto details=main->findChild<QLabel*>("trillSoundingNotes");
    QVERIFY(details);
    QVERIFY2(details->text().contains("F4") && details->text().contains("E4"),qPrintable(details->text()));
    QVERIFY(events.size()>4);
    QCOMPARE(events.front().pitch(),1);
    QCOMPARE(events[1].pitch(),0);
    QVERIFY(events.front().len()>events.back().len());
    QCOMPARE(primary->upNote()->playEvents().size(),1);
    auto next = toChord(sheet->firstMeasure()->nextMeasure()->first(SegmentType::ChordRest)->element(0));
    auto arp = new Arpeggio(sheet); arp->setTrack(0); arp->setParent(next);
    arp->setArpeggioType(ArpeggioType::DOWN);
    arp->setProperty(Pid::ARP_INTERVAL_MS,85.);
    arp->setProperty(Pid::ARP_TIMING_MODE,1);
    sheet->startCmd();sheet->undoAddElement(arp);sheet->endCmd();main->endCmd();
    sheet->select(carrier); sheet->update(); QTest::qWait(90);
    auto daw=main->findChild<QAction*>("kumo-workspace-daw");QVERIFY(daw);daw->trigger();
    QTest::qWait(460);
    auto editor=main->performanceEditor(); QVERIFY(editor);
    auto control=editor->findChild<TimingEditor*>(); QVERIFY(control);
    auto notes=editor->findChild<QWidget*>("performanceNoteCanvas");
    auto bars=editor->findChild<QWidget*>("performanceParameterCanvas");
    auto expand=editor->findChild<QToolButton*>("expandOrnaments");
    QVERIFY(notes&&bars&&expand);
    editor->fit(); QTest::qWait(360);
    auto rows=[&]{return control->state().value("rows").toList();};
    auto findRow=[&](int index){
        for(auto value : rows()) {
            auto row=value.toMap();
            if(row["on"].toInt()<1920 && row["track"].toInt()==0 && row["event"].toInt()==index
               && !row["ornament"].toString().isEmpty()) return row;
        }
        return QVariantMap();
    };
    capture("editor");
    qInfo()<<"ORNAMENT rows"<<control->state()["message"]<<notes->size()<<bars->size()<<findRow(2);
    QTRY_VERIFY(!findRow(2).isEmpty());
    QMap<QString,int> kinds;
    QSet<int> starts;
    for(auto v: rows()) {
        auto r=v.toMap();
        kinds[r["ornament"].toString()]++;
        if (r["on"].toInt()>=1920 && r["on"].toInt()<3840) starts.insert(r["on"].toInt());
    }
    qInfo()<<"ORNAMENT types"<<kinds<<starts;
    QCOMPARE(starts.size(),3);
    QCOMPARE(kinds.value(QString::fromUtf8("倚音")),1);
    auto hits=[&]{int count=0;for(auto value:rows()) if(value.toMap()["selected"].toBool()&&!value.toMap()["ornament"].toString().isEmpty())++count;return count;};
    auto checkHighlight=[&](MasterScore* subject,const QString& kind,const QString& slug) {
        auto event=[&]() -> QVariantMap {
            for (const auto& item:rows()) {
                auto r=item.toMap();
                if(r["ornament"].toString()==kind && r["track"].toInt()==0 &&
                   notes->rect().contains(r["rect"].toRectF().center().toPoint()) &&
                   bars->rect().contains(r["handle"].toPointF().toPoint())) return r;
            }
            return {};
        };
        QTRY_VERIFY(!event().isEmpty());
        const auto first=event();
        QTest::mouseClick(notes,Qt::LeftButton,Qt::NoModifier,first["rect"].toRectF().center().toPoint());
        QTest::qWait(120);
        auto selectedNotes=subject->selection().noteList();
        QCOMPARE(int(selectedNotes.size()),1);
        auto written=selectedNotes.front();
        qInfo()<<"LINK"<<slug<<written->pitch()<<written->tick().ticks()<<first["pitch"]<<hits();
        QVERIFY(event()["selected"].toBool());
        QCOMPARE(hits(),1);
        capture(slug+"-event");
        expand->setChecked(false);
        QTest::qWait(220);
        QVERIFY(written->selected());
        capture(slug+"-score");
        subject->deselectAll();subject->update();main->endCmd();
        expand->setChecked(true);QTest::qWait(200);
        subject->select(written);subject->update();main->endCmd();
        QTRY_VERIFY(event()["selected"].toBool());
        capture(slug+"-all");
        QTest::mouseClick(bars,Qt::LeftButton,Qt::NoModifier,event()["handle"].toPointF().toPoint());
        QTest::qWait(120);
        QVERIFY(written->selected());
    };
    checkHighlight(sheet,QString::fromUtf8("颤音"),"trill191");
    checkHighlight(sheet,QString::fromUtf8("琶音"),"arp191");
    auto sampleRow=findRow(2);
    const auto rect=sampleRow["rect"].toRectF();
    auto point=sampleRow["handle"].toPointF().toPoint();
    QVERIFY(notes->rect().contains(rect.center().toPoint()));
    QVERIFY(bars->rect().contains(point));
    auto drag=[&](QWidget* target,QPoint from,QPoint to,Qt::MouseButton button){
        QTest::mousePress(target,button,Qt::NoModifier,from);
        QMouseEvent move(QEvent::MouseMove,to,target->mapToGlobal(to),Qt::NoButton,button,Qt::NoModifier);
        QApplication::sendEvent(target,&move);
        QTest::mouseRelease(target,button,Qt::NoModifier,to);
        QTest::qWait(170);
    };
    drag(bars,point-QPoint(5,8),findRow(4)["handle"].toPointF().toPoint()+QPoint(5,10),Qt::RightButton);
    qInfo()<<"ORNAMENT boxed"<<hits(); capture("box");
    QCOMPARE(hits(),3);
    QTest::mouseClick(notes,Qt::LeftButton,Qt::NoModifier,findRow(1)["rect"].toRectF().center().toPoint());
    QTest::mouseClick(notes,Qt::LeftButton,Qt::NoModifier,rect.center().toPoint());
    QCOMPARE(hits(),1);
    const int before=sampleRow["strength"].toInt();
    const int command=sheet->undoStack()->getCurIdx();
    drag(bars,point,point+QPoint(0,22),Qt::LeftButton);
    QTRY_VERIFY(!PerformanceTiming::values(carrier).isEmpty());
    QTRY_VERIFY(!findRow(2).isEmpty());
    const int edited=PerformanceTiming::value(carrier,2).velocity;
    qInfo()<<"ORNAMENT override"<<before<<edited<<findRow(2);
    QVERIFY(edited>0 && edited<before);
    QCOMPARE(sheet->undoStack()->getCurIdx(),command+1);
    QCOMPARE(findRow(2)["strength"].toInt(),edited);
    QCOMPARE(findRow(1)["strength"].toInt(),before);
    getAction("undo")->trigger();QTest::qWait(200);
    QCOMPARE(PerformanceTiming::value(carrier,2).velocity,0);
    getAction("redo")->trigger();QTest::qWait(200);
    QCOMPARE(PerformanceTiming::value(carrier,2).velocity,edited);
    QTRY_VERIFY(!findRow(2).isEmpty());
    auto at=findRow(2)["handle"].toPointF().toPoint();
    QWheelEvent wheel(at,bars->mapToGlobal(at),QPoint(),QPoint(0,120),Qt::NoButton,Qt::AltModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(bars,&wheel);
    QTest::qWait(510);
    QCOMPARE(PerformanceTiming::value(carrier,2).velocity,edited+1);
    capture("velocity");
    auto footer=editor->findChild<QLabel*>("performanceFooter");QVERIFY(footer);
    QVERIFY2(footer->text().contains("F4") && footer->text().contains(QString::number(edited+1)),qPrintable(footer->text()));
    QFileInfo saved(output.filePath("ornaments.mscz"));
    QVERIFY(sheet->saveCompressedFile(saved,false,false));
    std::unique_ptr<MasterScore> loaded(main->readScore(saved.filePath()));QVERIFY(loaded);
    auto loadedNote=toChord(loaded->firstSegment(SegmentType::ChordRest)->element(0))->notes()[1];
    QCOMPARE(PerformanceTiming::values(loadedNote), PerformanceTiming::values(carrier));
    loaded->createPlayEvents();
    QCOMPARE(PerformanceTiming::value(loadedNote,2).velocity,edited+1);
    EventMap midi;
    loaded->renderMidi(&midi,false,false,main->synthesizerState());
    int changed=0;
    for (const auto& pair:midi) {
        const auto& e=pair.second;
        if(e.type()!=ME_NOTEON || !e.velo() || e.noteEventOwner()!=loadedNote) continue;
        if(e.noteEventIndex()==2) {
            QCOMPARE(int(e.velo()),edited+1);
            ++changed;
        } else QCOMPARE(int(e.velo()),before);
    }
    QCOMPARE(changed,1);
    QVERIFY(main->saveMidi(loaded.get(),output.filePath("ornaments.mid")));
    auto timeToggle=editor->findChild<QToolButton*>("performanceTimingToggle");
    QTest::mouseClick(timeToggle,Qt::LeftButton);
    QTRY_VERIFY(control->state()["ready"].toBool());
    const auto corner=findRow(2)["rect"].toRectF().center().toPoint();
    drag(notes,corner,corner+QPoint(5,0),Qt::LeftButton);
    qInfo()<<"ORNAMENT moved"<<PerformanceTiming::value(carrier,2).onset<<PerformanceTiming::value(carrier,2).release;
    capture("timing");
    QTRY_VERIFY(PerformanceTiming::value(carrier,2).onset>0);
    QCOMPARE(PerformanceTiming::value(carrier,2).velocity,edited+1);
    QCOMPARE(PerformanceTiming::value(carrier,1).onset,0);
    QTest::mouseClick(timeToggle,Qt::LeftButton);
    QTRY_VERIFY(!findRow(2).isEmpty());
    QTest::mouseClick(expand,Qt::LeftButton);
    QVERIFY(!expand->isChecked());
    QTest::mouseClick(expand,Qt::LeftButton);
    QTRY_VERIFY(!findRow(2).isEmpty());
    QTest::mouseClick(notes,Qt::LeftButton,Qt::NoModifier,findRow(2)["rect"].toRectF().center().toPoint());
    editor->findChild<QAction*>("restoreOrnamentEvents")->trigger();QTest::qWait(180);
    QCOMPARE(PerformanceTiming::value(carrier,2).velocity,0);
    QCOMPARE(PerformanceTiming::value(carrier,2).onset,0);
    getAction("undo")->trigger(); QTest::qWait(200);
    QCOMPARE(PerformanceTiming::value(carrier,2).velocity,edited+1);
    const auto testPath=qEnvironmentVariable("KUMO_ARTICULATION_EXERCISE");
    if (!testPath.isEmpty()) {
        auto exercise=main->readScore(testPath);
        QVERIFY(exercise);
        main->setCurrentScoreView(main->appendScore(exercise));
        sequence->setScoreView(main->currentScoreView());
        QTest::qWait(360);
        if (!daw->isChecked()) daw->trigger();
        QTest::qWait(320);
        editor->fit();QTest::qWait(300);
        exercise->select(toChord(exercise->findCR(Fraction(3,4),0))->upNote());
        exercise->update();QTest::qWait(90);
        auto center=editor->findChild<QToolButton*>("performancePitchReset");
        auto zoomOut=editor->findChild<QToolButton*>("performancePitchOut");
        QVERIFY(center && zoomOut);
        QTest::mouseClick(zoomOut,Qt::LeftButton);
        QTest::mouseClick(center,Qt::LeftButton);QTest::qWait(130);
        capture("glissando");
        QMap<QString,int> counts;
        for (auto item:rows()) counts[item.toMap()["ornament"].toString()]++;
        for (auto item:rows()) {
            auto row=item.toMap();
            if (row["ornament"].toString()==QString::fromUtf8("主音"))
                QCOMPARE(row["on"].toInt(),62);
        }
        qInfo()<<"ORNAMENT second score"<<counts;
        checkHighlight(exercise,QString::fromUtf8("震音"),"trem191");
        checkHighlight(exercise,QString::fromUtf8("刮奏"),"gliss191");
        QCOMPARE(counts.value(QString::fromUtf8("刮奏")),12);
        QCOMPARE(counts.value(QString::fromUtf8("震音")),4);
        QCOMPARE(counts.value(QString::fromUtf8("倚音")),1);
        QCOMPARE(counts.value(QString::fromUtf8("主音")),1);
    }
    return;
}

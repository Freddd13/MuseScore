// Copyright (C) 2027 Freddd13 and contributors; GPL-2.0-or-later.
if (qEnvironmentVariableIsSet("KUMO_GRACE_CHECK")) {
    QDir out(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    QFile xml(out.filePath("grace-study.mscx"));
    QVERIFY(xml.open(QIODevice::WriteOnly));
    xml.write(R"(<museScore version="3.02"><Score><Division>480</Division>
<Part><Staff id="1"><StaffType group="pitched"><name>stdNormal</name></StaffType></Staff><trackName>Piano</trackName><Instrument id="piano"><trackName>Piano</trackName><instrumentId>keyboard.piano</instrumentId><Channel/></Instrument></Part><Staff id="1">
<Measure><voice><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>
<Chord><acciaccatura/><durationType>eighth</durationType><Note><pitch>60</pitch><tpc>14</tpc></Note></Chord>
<Chord><grace16/><durationType>16th</durationType><Note><pitch>62</pitch><tpc>16</tpc></Note></Chord>
<Chord><grace16after/><durationType>16th</durationType><Note><pitch>65</pitch><tpc>13</tpc></Note></Chord>
<Chord><grace8after/><durationType>eighth</durationType><Note><pitch>67</pitch><tpc>15</tpc></Note></Chord>
<Chord><durationType>half</durationType><Note><pitch>64</pitch><tpc>18</tpc></Note></Chord>
<Chord><acciaccatura/><durationType>eighth</durationType><Note><pitch>62</pitch><tpc>16</tpc></Note></Chord>
<Chord><durationType>quarter</durationType><Note><pitch>64</pitch><tpc>18</tpc></Note><Note><pitch>67</pitch><tpc>15</tpc></Note></Chord>
<Chord><durationType>quarter</durationType><Note><pitch>60</pitch><tpc>14</tpc></Note></Chord>
</voice></Measure></Staff></Score></museScore>)");
    xml.close();
    auto sheet=main->readScore(xml.fileName()); QVERIFY(sheet);
    main->setCurrentScoreView(main->appendScore(sheet));
    auto view=main->currentScoreView();
    sequence->setScoreView(view);
    main->resize(1536,970);main->show();QTest::qWait(310);
    auto chord=toChord(sheet->firstSegment(SegmentType::ChordRest)->element(0));
    QCOMPARE(chord->graceNotesBefore().size(),2);
    QCOMPARE(chord->graceNotesAfter().size(),2);
    auto principal=chord->upNote();
    auto first=chord->graceNotesBefore().first()->upNote();
    auto second=chord->graceNotesBefore().last()->upNote();
    auto last=chord->graceNotesAfter().last()->upNote();
    auto origin=[&](Note* note, Qt::KeyboardModifiers mods=Qt::NoModifier) {
        auto point=view->toPhysical(note->canvasBoundingRect().center()).toPoint();
        QTest::mouseClick(view,Qt::LeftButton,mods,point);
        QTest::qWait(105);
    };
    sheet->select(principal);sheet->update();main->endCmd();
    main->showPerformanceEditor(true);
    QTest::qWait(450);
    auto editor=main->performanceEditor();QVERIFY(editor);
    for(auto parent=editor->parentWidget();parent;parent=parent->parentWidget())
        if (auto dock=qobject_cast<QDockWidget*>(parent)) {
            main->resizeDocks({dock},{550},Qt::Vertical);
            break;
        }
    auto notes=editor->findChild<QWidget*>("performanceNoteCanvas");
    auto bars=editor->findChild<QWidget*>("performanceParameterCanvas");
    auto expand=editor->findChild<QToolButton*>("expandOrnaments");
    auto control=editor->findChild<TimingEditor*>();
    QVERIFY(notes && bars && expand && control);
    expand->setChecked(true); QTest::qWait(300);
    editor->fit();QTest::qWait(350);
    auto rows=[&]{return control->state().value("rows").toList();};
    auto rowFor=[&](Note* n) {
        for(auto item:rows()) {
            auto row=item.toMap();
            if(row["pitch"].toInt()==n->pitch() && row["on"].toInt()<960) return row;
        }
        return QVariantMap();
    };
    auto shoot=[&](QString label){QTest::qWait(120);main->grab().save(out.filePath(label+".png"));};
    auto diag=[&](QString label){
        QStringList keys;
        for(auto v:rows()){
            auto r=v.toMap();if(r["selected"].toBool()) keys<<r["pitch"].toString();
        }
        qInfo()<<"GRACE"<<label<<keys<<first->selected()<<second->selected()<<principal->selected()<<last->selected();
    };
    qInfo()<<"GRACE geometry"<<view->size()<<notes->size()<<bars->size();
    for(auto note : {first,second,principal,last}) qInfo()<<"GRACE row"<<note->pitch()<<rowFor(note);
    QVERIFY(!rowFor(second).isEmpty());
    auto tap=[&](Note* n,QWidget* canvas, Qt::KeyboardModifiers mods=Qt::NoModifier) {
        const auto row=rowFor(n);
        auto pt=canvas==notes?row["rect"].toRectF().center().toPoint():row["handle"].toPointF().toPoint();
        QTest::mouseClick(canvas,Qt::LeftButton,mods,pt);
        QTest::qWait(110);
    };
    auto drag=[&](QWidget* canvas,QPoint a,QPoint b,Qt::MouseButton button){
        QTest::mousePress(canvas,button,Qt::NoModifier,a);
        QMouseEvent e(QEvent::MouseMove,b,canvas->mapToGlobal(b),Qt::NoButton,button,Qt::NoModifier);
        QApplication::sendEvent(canvas,&e);
        QTest::mouseRelease(canvas,button,Qt::NoModifier,b);QTest::qWait(240);
    };
    const bool baseline=qEnvironmentVariableIsSet("KUMO_GRACE_BASELINE");
    for(bool on : {true,false}) {
        const QString prefix=on?"open-":"closed-";
        expand->setChecked(on);QTest::qWait(240);
        if (on) tap(last,notes);
        origin(second);diag(prefix+"grace");shoot(prefix+"grace");
        origin(principal);diag(prefix+"principal");shoot(prefix+"principal");
        origin(second,Qt::ControlModifier);origin(last,Qt::ControlModifier);
        diag(prefix+"both");shoot(prefix+"both");
        if(baseline) continue;
        QVERIFY(first->selected()==false && second->selected() && principal->selected() && last->selected());
        for(auto note : {second,principal,last}) QVERIFY(rowFor(note)["selected"].toBool());
        tap(first,bars);QVERIFY(first->selected()&&!principal->selected());
        tap(principal,notes);QVERIFY(principal->selected()&&!first->selected());
        tap(second,notes,Qt::ControlModifier);QVERIFY(principal->selected()&&second->selected());
        tap(last,bars,Qt::ControlModifier);QVERIFY(principal->selected()&&second->selected()&&last->selected());
        auto point=[&](Note* n){return rowFor(n)["handle"].toPointF().toPoint();};
        drag(bars,point(first)-QPoint(4,10),point(principal)+QPoint(4,12),Qt::RightButton);
        diag(prefix+"box");shoot(prefix+"box");
        QVERIFY(first->selected()&&second->selected()&&principal->selected()&&!last->selected());
        auto count=sheet->undoStack()->getCurIdx();
        const auto strength=[&](Note* n){return rowFor(n)["strength"].toInt();};
        const int before=strength(principal), oldFirst=strength(first);
        drag(bars,point(principal),point(principal)+QPoint(0,14),Qt::LeftButton);
        QTRY_VERIFY(strength(principal)>0 && strength(principal)<before);
        QCOMPARE(strength(first)-oldFirst,strength(principal)-before);
        QCOMPARE(sheet->undoStack()->getCurIdx(),count+1);
        getAction("undo")->trigger();QTRY_COMPARE(strength(principal),before);
        getAction("redo")->trigger();QTRY_VERIFY(strength(principal)>0 && strength(principal)<before);
        getAction("undo")->trigger();QTRY_COMPARE(strength(first),oldFirst);
        tap(second,bars);
        const int base=rowFor(second)["strength"].toInt();
        auto at=point(second);
        QWheelEvent wheel(at,bars->mapToGlobal(at),QPoint(),QPoint(0,120),Qt::NoButton,Qt::AltModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(bars,&wheel); QTest::qWait(550);
        QCOMPARE(strength(second),base+1);QCOMPARE(strength(principal),before);
        qInfo()<<"GRACE wheel"<<prefix<<strength(second)<<strength(principal);
        QVERIFY(main->saveMidi(sheet,out.filePath(prefix+"wheel.mid")));
        getAction("undo")->trigger();QTRY_COMPARE(strength(second),base);
    }
    QFileInfo base(out.filePath("grace-study.mscz"));
    QVERIFY(sheet->saveCompressedFile(base,false,false));
    QVERIFY(main->saveMidi(sheet,out.filePath("grace-study.mid")));
    return;
}

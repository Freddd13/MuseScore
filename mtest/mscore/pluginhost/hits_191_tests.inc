// Copyright (C) 2027 Freddd13 and contributors; GPL-2.0-or-later.
if (qEnvironmentVariableIsSet("KUMO_HITS_CHECK")) {
    QDir out(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    QFile xml(out.filePath("tremolo-study.mscx"));
    QVERIFY(xml.open(QIODevice::WriteOnly));
    xml.write(R"(<museScore version="3.02"><Score><Division>480</Division>
<Part><Staff id="1"><StaffType group="pitched"><name>stdNormal</name></StaffType></Staff><trackName>Piano</trackName><Instrument id="piano"><trackName>Piano</trackName><instrumentId>keyboard.piano</instrumentId><Channel/></Instrument></Part><Staff id="1">
<Measure><voice><TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>
<Chord><durationType>quarter</durationType><Note><pitch>60</pitch><tpc>14</tpc></Note><Tremolo><subtype>r16</subtype></Tremolo></Chord>
<Chord><durationType>quarter</durationType><Note><pitch>65</pitch><tpc>13</tpc></Note></Chord>
<Chord><durationType>half</durationType><duration>1/4</duration><Note><pitch>64</pitch><tpc>18</tpc></Note><Tremolo><subtype>c16</subtype></Tremolo></Chord>
<Chord><durationType>half</durationType><duration>1/4</duration><Note><pitch>67</pitch><tpc>15</tpc></Note></Chord>
</voice></Measure></Staff></Score></museScore>)");
    xml.close();
    auto sheet=main->readScore(xml.fileName()); QVERIFY(sheet);
    main->setCurrentScoreView(main->appendScore(sheet));
    auto view=main->currentScoreView();
    sequence->setScoreView(view);
    main->resize(1536,970);main->show();QTest::qWait(310);
    auto chord=toChord(sheet->firstSegment(SegmentType::ChordRest)->element(0));
    auto pair = toChord(sheet->findCR(Fraction(1,2),0));
    QVERIFY(pair && pair->tremolo() && pair->tremolo()->chord2());
    auto other = pair->tremolo()->chord2();
    auto principal = chord->upNote();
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
    auto inspect = [&](const QString& name) {
        QTest::qWait(300);
        const QImage lane = bars->grab().toImage();
        int selected=0, visible=0, white=0;
        for(const auto& item : rows()) {
            const auto row=item.toMap();
            const auto head=row["handle"].toPointF().toPoint();
            if(row["highlighted"].toBool()) ++selected;
            bool green=false, ring=false;
            for(int dy=-6; dy<=6; ++dy)
                for(int dx=-6; dx<=6; ++dx) {
                    auto pt=head+QPoint(dx,dy);
                    if(!lane.rect().contains(pt)) continue;
                    const auto color=lane.pixelColor(pt);
                    if(color.green()>125 && color.green()-color.red()>55) green=true;
                    if(color.green()>220 && color.red()>220 && color.blue()>220) ring=true;
                }
            if (green) ++visible;
            if (ring && row["highlighted"].toBool()) ++white;
        }
        qInfo()<<"HITS"<<name<<notes->size()<<bars->size()<<"total"<<control->state()["total"]
               <<"rows"<<rows().size()<<"painted"<<visible<<"selected"<<selected<<"rings"<<white;
        editor->grab().save(out.filePath(name+".png"));
        return QVector<int>{rows().size(),visible,selected,white};
    };
    auto selectElement=[&](Element* e){
        sheet->select(e);sheet->update();main->endCmd();
    };
    const bool diagnose=qEnvironmentVariableIsSet("KUMO_HITS_BASELINE");
    auto single = inspect("single");
    selectElement(chord->tremolo());
    auto symbol = inspect("sign");
    selectElement(other->upNote());
    auto partner = inspect("other");
    QVERIFY(toggleEditorAreaFloating(editor, "performanceNotesArea"));
    QTest::qWait(225);
    auto detached=notes->window();
    QVERIFY(detached!=main);
    detached->resize(502,285);
    QTest::qWait(200);
    auto narrow=inspect("narrow-roll");
    selectElement(pair->tremolo());
    sheet->startCmd();
    for (auto setting : {Pid::ENVELOPE_MODE,Pid::ENVELOPE_START,Pid::ENVELOPE_END})
        pair->tremolo()->undoChangeProperty(setting,setting==Pid::ENVELOPE_MODE ? QVariant(2) :
                                  QVariant(setting==Pid::ENVELOPE_START ? 55. : 115.));
    sheet->endCmd();main->endCmd();QTest::qWait(300);
    auto envelope=inspect("crescendo");
    auto rowAt = [&](int on) {
        for (const auto& v:rows()) if(v.toMap()["on"].toInt()==on) return v.toMap();
        return QVariantMap();
    };
    auto head = [&](int tick){return rowAt(tick)["handle"].toPointF().toPoint();};
    auto strength=[&](int tick){return rowAt(tick)["strength"].toInt();};
    auto axis=editor->findChild<QComboBox*>("performanceAxis");QVERIFY(axis);
    axis->setCurrentIndex(1); auto relative=inspect("relative"); axis->setCurrentIndex(0);
    if (!diagnose) {
        QCOMPARE(single,QVector<int>({12,12,4,4}));
        QCOMPARE(symbol[3],4);
        QCOMPARE(partner,QVector<int>({12,12,4,4}));
        QCOMPARE(narrow,QVector<int>({12,12,4,4}));
        QCOMPARE(envelope[1],12);QCOMPARE(envelope[3],8);
        QVERIFY(strength(960)<strength(1680));
        QCOMPARE(relative[1],12);
        const int strike=1560, before=strength(strike), untouched=strength(1320);
        QVERIFY(before>0);
        auto pt=head(strike);
        QTest::mouseClick(bars,Qt::LeftButton,Qt::NoModifier,pt);
        QTest::qWait(170);
        QVERIFY(other->upNote()->selected() && !pair->upNote()->selected());
        QCOMPARE(inspect("hit")[3],1);
        QWheelEvent wheel(pt,bars->mapToGlobal(pt),QPoint(),QPoint(0,120),Qt::NoButton,Qt::AltModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(bars,&wheel);
        QTRY_COMPARE(strength(strike),before+1);
        QTest::qWait(500);
        QCOMPARE(strength(1320),untouched);
        QCOMPARE(strength(strike),before+1);
        QCOMPARE(inspect("after-wheel")[3],1);
        QVERIFY(main->saveMidi(sheet,out.filePath("hit.mid")));
        getAction("undo")->trigger();QTRY_COMPARE(strength(strike),before);
        getAction("redo")->trigger();QTRY_COMPARE(strength(strike),before+1);
        const QPoint start(head(1320).x()-6,qMin(head(1560).y(),head(1320).y())-8);
        const QPoint end(head(1560).x()+6,qMax(head(1560).y(),head(1320).y())+8);
        QTest::mousePress(bars,Qt::RightButton,Qt::NoModifier,start);
        QMouseEvent drag(QEvent::MouseMove,end,bars->mapToGlobal(end),Qt::NoButton,Qt::RightButton,Qt::NoModifier);
        QApplication::sendEvent(bars,&drag);
        QTest::mouseRelease(bars,Qt::RightButton,Qt::NoModifier,end);
        QCOMPARE(inspect("box")[3],3);
        selectElement(pair->tremolo());
        QTest::qWait(200);
        auto locate = editor->findChild<QToolButton*>("performanceLocateSelection");
        QVERIFY(locate);
        locate->click();
        editor->fit(true);
        QCOMPARE(inspect("detail")[3],8);
        QVERIFY(head(960).x() < 130 && head(1680).x() > bars->width()/2);
        editor->fit();
        auto parameter=editor->findChild<QComboBox*>("performanceParameter");
        auto velocity=detached->findChild<QAction*>("showController0");
        auto companion=editor->findChild<QWidget*>("performanceLane0");
        QVERIFY(parameter); QVERIFY(velocity); QVERIFY(companion);
        parameter->setCurrentIndex(2);
        if (!velocity->isChecked()) velocity->trigger();
        QTest::qWait(360);
        QVERIFY(companion->isVisible());
        editor->grab().save(out.filePath("companion.png"));
        auto y=companion->height()-5.-(companion->height()-11.)*strength(strike)/127.;
        QTest::mouseClick(companion,Qt::LeftButton,Qt::NoModifier,QPoint(head(strike).x(),qRound(y)));
        QTest::qWait(210);
        QVERIFY(other->upNote()->selected() && !pair->upNote()->selected());
        parameter->setCurrentIndex(0);
        QTest::qWait(200);
        QCOMPARE(inspect("back")[3],1);
    }
    QVERIFY(toggleEditorAreaFloating(editor,"performanceNotesArea"));
    QTest::qWait(200);
    const auto onScore = view->toPhysical(other->upNote()->canvasBoundingRect().center()).toPoint();
    QVERIFY(view->rect().contains(onScore));
    QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,onScore);
    auto pairNotes=inspect("pair");
    if(!diagnose) QCOMPARE(pairNotes[3],4);
    expand->setChecked(false);
    inspect("collapsed");
    expand->setChecked(true);
    QTest::qWait(250);
    QVERIFY(setEditorAreaVisible(editor,"performanceNotesArea",false));
    main->resize(1920,970);
    QTest::qWait(220);
    editor->fit();
    auto alone=inspect("velocity-alone");
    if(!diagnose) QCOMPARE(alone[3],4);
    main->hide();
    return;
}

// SPDX-License-Identifier: GPL-2.0-or-later
// One score, using the same actions as the menu and the voice toolbar.
if (qEnvironmentVariableIsSet("KUMO_VOICE_CHECK")) {
    QDir folder(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    QFile xml(folder.filePath("voice-study.mscx"));
    QVERIFY(xml.open(QIODevice::WriteOnly));
    xml.write(R"(<museScore version="3.02"><Score><Division>480</Division>
<Part><Staff id="1"><StaffType group="pitched"><name>stdNormal</name></StaffType></Staff><trackName>Piano</trackName><Instrument id="piano"><trackName>Piano</trackName><instrumentId>keyboard.piano</instrumentId><Channel/></Instrument></Part><Staff id="1">)");
    const QByteArray c="<Note><pitch>60</pitch><tpc>14</tpc></Note>";
    const QByteArray e="<Note><pitch>64</pitch><tpc>18</tpc><veloType>user</veloType><velocity>92</velocity><Fingering><text>3</text></Fingering></Note>";
    const QByteArray g="<Note><pitch>67</pitch><tpc>15</tpc></Note>";
    const QByteArray low="<Note><pitch>48</pitch><tpc>14</tpc></Note>";
    const QByteArray accent="<Articulation><subtype>articAccentAbove</subtype></Articulation>";
    auto attack=[](QByteArray length,QByteArray notes){
        return "<Chord><durationType>"+length+"</durationType>"+notes+"</Chord>";};
    auto bar=[&](QByteArray line,QByteArray other=QByteArray()){
        xml.write("<Measure><voice>"+line+"</voice>");
        if(!other.isEmpty())xml.write("<voice>"+other+"</voice>");
        xml.write("</Measure>");};
    const QByteArray middle=attack("quarter",c+e+g);
    bar("<TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig>"+attack("quarter",accent+c+e+g)+middle.repeated(3));
    bar(middle.repeated(4),attack("quarter",low)+"<Rest><durationType>quarter</durationType></Rest><Rest><durationType>half</durationType></Rest>");
    const QByteArray triplet="<Tuplet><normalNotes>2</normalNotes><actualNotes>3</actualNotes><baseNote>eighth</baseNote><bracketType>1</bracketType></Tuplet>";
    const QByteArray quint="<Tuplet><normalNotes>4</normalNotes><actualNotes>5</actualNotes><baseNote>16th</baseNote></Tuplet>";
    const QByteArray nested="<Tuplet><normalNotes>2</normalNotes><actualNotes>3</actualNotes><baseNote>16th</baseNote></Tuplet>";
    const QByteArray tail="<endTuplet/><Rest><durationType>quarter</durationType></Rest><Rest><durationType>half</durationType></Rest>";
    bar(triplet+attack("eighth",c+e)+attack("eighth",c)+"<Rest><durationType>eighth</durationType></Rest>"+tail);
    bar(quint+attack("16th",c+e)+attack("16th",g).repeated(4)+tail);
    bar(triplet+attack("eighth",c)+nested+attack("16th",e).repeated(3)+"<endTuplet/>"+attack("eighth",g)+tail);
    const QByteArray grace="<Chord><acciaccatura/><durationType>eighth</durationType>"+c+"</Chord><Chord><grace16/><durationType>16th</durationType>"+e+"</Chord>"
                           "<Chord><grace16after/><durationType>16th</durationType>"+c+"</Chord><Chord><grace8after/><durationType>eighth</durationType>"+e+"</Chord>";
    bar(grace+attack("whole",g));
    bar(grace+attack("whole",g),attack("whole",low));
    bar(middle.repeated(4),attack("whole",low));
    xml.write("</Staff></Score></museScore>");xml.close();

    auto sheet=main->readScore(xml.fileName());QVERIFY(sheet);
    main->setCurrentScoreView(main->appendScore(sheet));
    auto view=main->currentScoreView();
    sequence->setScoreView(view);
    main->resize(1536,930);main->show();view->setFocus();QTest::qWait(310);
    auto line=[&](int bar,int tr=0){
        QVector<ChordRest*> list;
        auto measure=sheet->tick2measure(Fraction(bar-1,1));
        for(auto s=measure->first(SegmentType::ChordRest);s;s=s->next(SegmentType::ChordRest))
            if(auto cr=s->element(tr)) list.append(toChordRest(cr));
        return list;
    };
    auto cell=[&](int bar,int i=0,int tr=0){return toChord(line(bar,tr).at(i));};
    auto selectNotes=[&](std::initializer_list<Element*> targets){
        sheet->deselectAll();
        for(auto n:targets)sheet->select(n,SelectType::ADD);
        sheet->update();main->endCmd();view->setFocus();QTest::qWait(55);
    };
    auto act=[&](const char* name){
        getAction(name)->trigger();QTest::qWait(85);
        qInfo()<<name<<main->statusBar()->currentMessage()<<sheet->undoStack()->getCurIdx();
    };
    auto shot=[&](QString name){
        QTest::qWait(135);auto frame=main->grab();
        QPainter paint(&frame);
        if(palette->isVisible())paint.drawImage(main->mapFromGlobal(paletteView->mapToGlobal(QPoint())),paletteView->grabWindow());
        for(auto w:QApplication::topLevelWidgets())if(w->isVisible()&&qobject_cast<QMenu*>(w))
            paint.drawPixmap(main->mapFromGlobal(w->mapToGlobal(QPoint())),w->grab());
        paint.end();frame.save(folder.filePath(name+".png"));
    };
    auto tied=cell(3,0)->findNote(60);
    auto tie=new Tie(sheet);
    tie->setNoteSpan(tied,cell(3,1)->findNote(60));
    sheet->startCmd();sheet->undoAddElement(tie);sheet->endCmd();
    QVERIFY(tied->tieFor());
    QFileInfo before(folder.filePath("voice-original.mscz"));
    QVERIFY(sheet->saveCompressedFile(before,false,false));
    auto inner=cell(1)->findNote(64);
    selectNotes({inner});
    auto move=getAction("kumo-voice-move-2");
    QVERIFY(move && move->isEnabled());
    move->setShortcut(QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::ALT|Qt::Key_2));
    QTimer::singleShot(360,main,[&]{
        auto active=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!active)return;
        for (auto choice : active->actions()) {
            auto sub=choice->menu();
            if (!sub || !sub->actions().contains(move)) continue;
            active->setActiveAction(choice);
            sub->popup(active->mapToGlobal(active->actionGeometry(choice).topRight()));
            sub->setActiveAction(move);
            shot("voice-context");
            sub->close();
            break;
        }
        active->close();
    });
    auto at=view->toPhysical(inner->canvasBoundingRect().center()).toPoint();
    QContextMenuEvent rightClick(QContextMenuEvent::Mouse,at,view->mapToGlobal(at));
    QApplication::sendEvent(view,&rightClick);
    QTest::qWait(390);
    QMenu popup;
    NotationKeys::addMenu(&popup,inner);
    auto choices=popup.actions().first()->menu();QVERIFY(choices);
    QCOMPARE(choices->actions().at(1),move);
    popup.popup(view->mapToGlobal(QPoint(235,156)));
    popup.setActiveAction(popup.actions().first());
    choices->popup(popup.mapToGlobal(QPoint(popup.width(),0)));
    choices->setActiveAction(move);shot("voice-menu");choices->close();popup.close();
    view->setFocus();QTest::qWait(90);
    const int begin=sheet->undoStack()->getCurIdx();
    QTest::keyClick(view,Qt::Key_2,Qt::ControlModifier|Qt::ShiftModifier|Qt::AltModifier);
    QTest::qWait(140);qInfo()<<"voice key"<<main->statusBar()->currentMessage();
    QCOMPARE(sheet->undoStack()->getCurIdx(),begin+1);
    QCOMPARE(int(cell(1)->notes().size()),2);
    QCOMPARE(cell(1,0,1)->upNote()->pitch(),64);
    QCOMPARE(cell(1,0,1)->upNote()->veloOffset(),92);
    QVERIFY(!cell(1,0,1)->upNote()->el().empty());
    QVERIFY(!cell(1,0,1)->articulations().empty());
    QVERIFY(cell(1,0,1)->upNote()->selected());shot("voice-inner");
    act("undo");QCOMPARE(int(cell(1)->notes().size()),3);QVERIFY(line(1,1).isEmpty());
    act("redo");QCOMPARE(int(cell(1)->notes().size()),2);
    selectNotes({cell(1,1)->findNote(64)});
    act("kumo-voice-copy-2");QCOMPARE(int(cell(1,1)->notes().size()),3);
    QCOMPARE(cell(1,1,1)->upNote()->pitch(),64);
    selectNotes({cell(1,2)->findNote(60),cell(1,2)->findNote(64)});
    act("kumo-voice-move-3");
    QCOMPARE(int(cell(1,2)->notes().size()),1);
    QCOMPARE(int(sheet->selection().noteList().size()),2);
    act("undo");
    selectNotes({cell(1,3)->findNote(64),cell(2)->findNote(64)});
    act("voice-2");QCOMPARE(int(cell(2,0,1)->notes().size()),2);
    QCOMPARE(int(sheet->selection().noteList().size()),2);shot("voice-across");
    qInfo()<<"voice cross-bar selection"<<sheet->selection().noteList().size();
    auto undoCount=sheet->undoStack()->getCurIdx();
    selectNotes({cell(1,2)->findNote(64),cell(8,1)->findNote(64)});
    act("kumo-voice-move-2");QCOMPARE(sheet->undoStack()->getCurIdx(),undoCount);
    QVERIFY(cell(1,2)->findNote(64));QVERIFY(!main->statusBar()->currentMessage().isEmpty());
    shot("voice-conflict");
    for(int m:{3,4,5}){
        auto group=cell(m)->topTuplet();QVERIFY(group);
        auto source=m==5?cell(m,2)->upNote():cell(m)->upNote();
        selectNotes({source});
        act("kumo-voice-copy-3");
        QVERIFY(!line(m,2).isEmpty());
        auto child=cell(m,m==5?2:0,2);
        QVERIFY(child->tuplet());QCOMPARE(child->upNote()->pitch(),source->pitch());
        if(m==5) QVERIFY(child->tuplet()->tuplet());
        QVERIFY(line(m,2).at(1)->isRest());
        if (m==5) shot("voice-nested-copy");
        if (m!=4) act("undo"); // leave one example of a second, independent voice

        selectNotes({source});act("kumo-voice-move-4");
        QVERIFY(!line(m,3).isEmpty());
        act("undo");act("redo");act("undo");
        if(m==4) {
            // The copied inner voice is still visible. Exclude it from the range.
            sheet->selectionFilter().setFiltered(SelectionFilterType::THIRD_VOICE,false);
            sheet->select(cell(4)->upNote());
            sheet->select(cell(4,4)->upNote(),SelectType::RANGE);
            QVERIFY(sheet->selection().isRange());
        } else selectNotes({group});
        act(m==3?"voice-2":"kumo-voice-move-2");
        if (m==4) sheet->selectionFilter().setFiltered(SelectionFilterType::THIRD_VOICE,true);
        QVERIFY(!line(m,1).isEmpty());QVERIFY(line(m).first()->isRest());
        if(m==3) {
            QVERIFY(cell(3,0,1)->findNote(60)->tieFor());
            QCOMPARE(cell(3,0,1)->findNote(60)->tieFor()->endNote(),cell(3,1,1)->findNote(60));
        }
        act("undo");QVERIFY(cell(m)->tuplet());act("redo");
        QVERIFY(cell(m,0,1)->topTuplet());
    }
    shot("voice-tuplets");
    selectNotes({cell(3,0,1)->topTuplet()});act("kumo-voice-copy-4");
    QVERIFY(cell(3,0,3)->findNote(60)->tieFor());act("undo");
    selectNotes({cell(4,2,1)->upNote()});act("kumo-voice-move-3");
    QVERIFY(cell(4,2,2)->topTuplet());QVERIFY(line(4,1)[2]->isRest());
    QCOMPARE(cell(6)->graceNotes().size(),4);
    selectNotes({cell(6)->upNote()});act("kumo-voice-copy-4");
    QCOMPARE(cell(6,0,3)->graceNotes().size(),4);
    act("undo");
    selectNotes({cell(6)->graceNotes().first()->upNote()});
    undoCount=sheet->undoStack()->getCurIdx();
    act("kumo-voice-move-3");QCOMPARE(sheet->undoStack()->getCurIdx(),undoCount);
    QVERIFY(!main->statusBar()->currentMessage().isEmpty());
    selectNotes({cell(6)->upNote()});act("voice-2");
    QCOMPARE(cell(6,0,1)->graceNotesBefore().size(),2);QCOMPARE(cell(6,0,1)->graceNotesAfter().size(),2);
    act("undo");act("redo");
    auto gc=cell(7)->graceNotes();selectNotes({gc[0]->upNote(),gc[3]->upNote()});
    act("kumo-voice-move-2");
    QCOMPARE(cell(7)->graceNotes().size(),2);QCOMPARE(cell(7,0,1)->graceNotes().size(),2);
    act("undo");QCOMPARE(cell(7)->graceNotes().size(),4);act("redo");
    selectNotes({cell(7)->graceNotes().first()->upNote()});act("kumo-voice-copy-2");
    QCOMPARE(cell(7)->graceNotes().size(),2);QCOMPARE(cell(7,0,1)->graceNotes().size(),3);
    shot("voice-grace");
    // An isolated chord tone in a grace chord should leave its neighbour on the source.
    auto firstGrace=cell(6,0,1)->graceNotes().first();
    auto extra=new Note(*cell(6,0,1)->upNote());
    extra->setParent(firstGrace);extra->setTrack(firstGrace->track());
    sheet->startCmd();sheet->undoAddElement(extra);sheet->endCmd();
    auto destination=new Ms::Chord(sheet);
    destination->setTrack(2);
    destination->setDurationType(TDuration(TDuration::DurationType::V_WHOLE));
    destination->setTicks(Fraction(1,1));
    destination->add(new Note(*cell(7,0,1)->downNote()));
    sheet->startCmd();sheet->undoAddCR(destination,cell(6,0,1)->measure(),Fraction(5,1));sheet->endCmd();
    selectNotes({extra});act("kumo-voice-move-3");
    QCOMPARE(int(firstGrace->notes().size()),1);
    QCOMPARE(int(destination->graceNotes().size()),1);
    QCOMPARE(int(destination->graceNotes().first()->notes().size()),1);
    act("undo");act("undo");act("undo");
    QFileInfo after(folder.filePath("voice-edited.mscz"));
    QVERIFY(sheet->saveCompressedFile(after,false,false));
    std::unique_ptr<MasterScore> loaded(main->readScore(after.filePath()));QVERIFY(loaded);
    for (int m=1;m<=8;++m) for(int track=0;track<4;++track) {
        auto measure=loaded->tick2measure(Fraction(m-1,1));
        Fraction time=measure->tick();
        for(auto s=measure->first(SegmentType::ChordRest);s;s=s->next(SegmentType::ChordRest))
            if(auto slot=s->element(track)){
                QVERIFY(time==s->tick());time+=toChordRest(slot)->actualTicks();
            }
        QVERIFY(time==measure->tick()||time==measure->endTick());
    }
    QVERIFY(toChord(loaded->tick2measure(Fraction(2,1))->first(SegmentType::ChordRest)->element(1))->findNote(60)->tieFor());
    QVERIFY(main->saveMidi(loaded.get(),folder.filePath("voice-edited.mid")));
    QVERIFY(main->saveMidi(sheet,folder.filePath("voice-live.mid")));
    sheet->deselectAll();sheet->setPlayPos(Fraction(2,1));getAction("play")->trigger();
    QTRY_VERIFY(sequence->isPlaying());QTest::qWait(550);
    getAction("play")->trigger();QTRY_VERIFY(!sequence->isPlaying());
    sequence->synchronizeStoppedGui();sequence->waitForStoppedRendering();
    return;
}

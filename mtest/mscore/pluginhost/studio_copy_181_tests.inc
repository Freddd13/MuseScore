// SPDX-License-Identifier: GPL-2.0-or-later
// Exercise the real clipboard, repeat command, undo group and MIDI exporter.
if (qEnvironmentVariableIsSet("KUMO_COPY_CHECK")) {
    const QDir out(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    auto file=out.filePath("two-dynamics.mscx");
    QFile fixture(file);
    QVERIFY(fixture.open(QIODevice::WriteOnly));
    fixture.write(R"(<museScore version="3.02"><Score><Division>480</Division>
        <Part><Staff id="1"><StaffType group="pitched"><name>stdNormal</name></StaffType></Staff>
        <Instrument><trackName>Piano</trackName><Channel><program value="0"/></Channel></Instrument>
        </Part><Staff id="1">)");
    for (int bar=0; bar<9; ++bar) {
        fixture.write("<Measure><voice>");
        if (!bar) fixture.write("<TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig><Dynamic><subtype>f</subtype><velocity>96</velocity></Dynamic>");
        if (bar==2) fixture.write("<Dynamic><subtype>mp</subtype><velocity>64</velocity></Dynamic>");
        if (bar<=2) {
            for (int i=0;i<4;++i) {
                if (bar==1 && i==3) fixture.write("<Dynamic><subtype>f</subtype><velocity>96</velocity></Dynamic>");
                if (bar==1 && i==2)
                    fixture.write("<Dynamic><subtype>ff</subtype><velocity>112</velocity></Dynamic><Harmony><root>14</root></Harmony>");
                fixture.write("<Chord><durationType>quarter</durationType><Note><pitch>60</pitch><tpc>14</tpc></Note></Chord>");
            }
        } else fixture.write("<Rest><durationType>measure</durationType><duration>4/4</duration></Rest>");
        fixture.write("</voice></Measure>");
    }
    fixture.write("</Staff></Score></museScore>");
    fixture.close();
    auto s=main->readScore(file);QVERIFY(s);
    main->setCurrentScoreView(main->appendScore(s));
    sequence->setScoreView(main->currentScoreView());
    QTest::qWait(200);
    const auto at=[&](int beat)->ChordRest* {return s->findCR(Fraction::fromTicks(beat*480),0);};
    const auto head=[&](int beat)->Note* {
        auto c=at(beat);
        return c&&c->tick().ticks()==beat*480&&c->isChord()?toChord(c)->upNote():nullptr;
    };
    const auto level=[&](int beat) {
        s->updateVelo();
        auto n=head(beat);
        return n?n->customizeVelocity(NoteVelocity::referenceBase(n)):-1;
    };
    const auto copy=[&](int first,int last=-1,bool range=false) {
        s->select(head(first),SelectType::SINGLE,0);
        if (last>=0) s->select(head(last),range?SelectType::RANGE:SelectType::ADD,0);
        auto data=new QMimeData;
        data->setData(s->selection().mimeType(),s->selection().mimeData());
        return std::unique_ptr<QMimeData>(data);
    };
    const auto paste=[&](const QMimeData* data,int beat) {
        s->select(head(beat)?static_cast<Element*>(head(beat)):static_cast<Element*>(at(beat)),SelectType::SINGLE,0);
        s->startCmd();
        s->cmdPaste(data,main->currentScoreView());
        s->endCmd();
    };
    QSettings prefs;
    const auto path="kumo/input/copyVelocity";
    const auto previous=prefs.value(path);
    auto restore=qScopeGuard([&] {if(previous.isValid())prefs.setValue(path,previous);else prefs.remove(path);});
    prefs.setValue(path,0);
    QCOMPARE(level(1),96);QCOMPARE(level(8),64);
    head(1)->setVeloOffset(-5);
    head(2)->setVeloType(Note::ValueType::USER_VAL);
    head(2)->setVeloOffset(73);
    QCOMPARE(level(1),92);
    auto oldSigns=[&](){
        int found=0;
        for (auto item:at(6)->segment()->annotations())
            if(item->isHarmony()||item->isDynamic()) ++found;
        return found;
    };
    QCOMPARE(oldSigns(),2);
    paste(copy(1,3,true).get(),5);
    QCOMPARE(oldSigns(),0);
    getAction("undo")->trigger();QCOMPARE(oldSigns(),2);
    getAction("redo")->trigger();QCOMPARE(oldSigns(),0);
    auto clip=copy(1);
    paste(clip.get(),4);
    QCOMPARE(level(4),92); QCOMPARE(head(4)->veloOffset(),-5);
    const auto index=s->undoStack()->getCurIdx();
    paste(clip.get(),9);
    QCOMPARE(s->undoStack()->getCurIdx(),index+1);
    QCOMPARE(level(9),92);QVERIFY(head(9)->veloType()==Note::ValueType::USER_VAL);
    getAction("undo")->trigger();QCOMPARE(level(9),64);
    getAction("redo")->trigger();QCOMPARE(level(9),92);
    paste(copy(0).get(),10);QCOMPARE(level(10),64);
    paste(copy(2).get(),11);QCOMPARE(level(11),73);
    paste(copy(1,2).get(),12);QCOMPARE(level(12),92);QCOMPARE(level(13),73);
    paste(copy(1,2,true).get(),16);QCOMPARE(level(16),92);QCOMPARE(level(17),73);
    prefs.setValue(path,1);paste(clip.get(),20);QCOMPARE(level(20),61);
    prefs.setValue(path,2);paste(clip.get(),24);QCOMPARE(level(24),64);
    prefs.setValue(path,0);
    head(7)->setVeloOffset(-5);
    s->select(head(7),SelectType::SINGLE,0);
    main->cmd(getAction("repeat-sel"));
    QCOMPARE(level(8),92);
    // Range repeat replaced the mp. Undo it before checking the following
    // unadjusted notes under the original mp in the exported score.
    getAction("undo")->trigger();QCOMPARE(level(8),64);
    paste(clip.get(),8);QCOMPARE(level(8),92);
    auto saved=out.filePath("velocity-copy.mscz");
    QVERIFY(main->saveAs(s,false,saved,"mscz"));
    auto reopened=main->readScore(saved);QVERIFY(reopened);
    s=reopened;
    for (int beat : {4,8,9,12,16}) QCOMPARE(level(beat),92);
    QCOMPARE(level(10),64);QCOMPARE(level(17),73);
    QVERIFY(main->saveMidi(s,out.filePath("velocity-copy.mid")));
    qInfo()<<"Velocity copy across dynamics, list, range and R"<<level(9)<<level(10)<<level(17)<<level(20)<<level(24);
    delete reopened;
    return;
}

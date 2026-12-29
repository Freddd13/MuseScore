// SPDX-License-Identifier: GPL-2.0-or-later
if(qEnvironmentVariableIsSet("KUMO_TOUCH_CHECK")) {
    const auto dir=QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    auto kind=qEnvironmentVariable("KUMO_TOUCH_CHECK");
    auto source=main->readScore(qEnvironmentVariable("KUMO_PIANO_STUDY"));QVERIFY(source);
    main->setCurrentScoreView(main->appendScore(source));sequence->setScoreView(main->currentScoreView());
    QTRY_VERIFY(!main->property("kumoRestoringWorkspace").toBool());
    main->resize(1366,768);auto studio=main->findChild<QAction*>("kumo-workspace-studio");QVERIFY(studio);
    if(!studio->isChecked())studio->trigger();
    main->show();QTest::qWait(200);
    auto channel=const_cast<Channel*>(source->midiMapping().front().articulation());
    QVERIFY(channel);
    if(kind=="Kawai") {
        QVERIFY(synth->synthesizer("Fluid")->loadSoundFonts({qEnvironmentVariable("KUMO_TOUCH_SF2")}));
    }
#ifdef KUMO_VST_HOST
    if(kind=="CFX"||kind=="Pianoteq") {
        QString problem;
        auto plugins=kind=="CFX"?VstHost::scanVst2(qEnvironmentVariable("KUMO_TOUCH_VST"),&problem):
            VstHost::scanVst3(qEnvironmentVariable("KUMO_TOUCH_VST"),&problem);
        QVERIFY2(!plugins.isEmpty(),qPrintable(problem));
        auto assigned=assignVstInstrument(source,channel,plugins.first().toMap());
        QVERIFY2(!assigned.contains("error"),qPrintable(assigned["error"].toString()));
        auto engine=static_cast<VstSynth*>(synth->synthesizer("KumoVST"));
        QTRY_VERIFY_WITH_TIMEOUT(engine&&!engine->rack().preparingSources()&&engine->rack().plugin(channel->bank()),60000);
        if(kind=="CFX") {
            auto plugin=engine->rack().plugin(channel->bank());
            QVERIFY2(plugin->importPreset(qEnvironmentVariable("KUMO_TOUCH_PRESET"),&problem),qPrintable(problem));
            QTest::qWait(700);
        }
        saveVstEdits(source);
    }
#endif
    if(kind=="CFX")
        PianoTouch::rememberPreset(source,channel->channel(),qEnvironmentVariable("KUMO_TOUCH_PRESET"));
    PianoTouch::open(main,channel->channel());
    auto panel=main->findChild<QDialog*>("pianoTouchPanel");QVERIFY(panel);
    auto presetTitle=panel->findChild<QLineEdit*>("touchPresetName");QVERIFY(presetTitle);
    if(kind=="CFX")QVERIFY(presetTitle->text().contains("00_Default"));
    auto run=panel->findChild<QPushButton*>("touchMeasure");
    auto cancel=panel->findChild<QPushButton*>("touchCancel");
    auto check=panel->findChild<QCheckBox*>("touchEnabled");
    auto label=panel->findChild<QLabel*>("touchResult");
    QVERIFY(run&&run->isEnabled()&&check&&label&&cancel);
    if(kind=="Kawai") {
        QTest::mouseClick(run,Qt::LeftButton);QTRY_VERIFY(cancel->isVisible());
        QTest::mouseClick(cancel,Qt::LeftButton);
        QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled()&&!cancel->isVisible(),9000);
        qInfo()<<"cancelled"<<label->text();
    }
    QTest::mouseClick(run,Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(run->isEnabled()&&!cancel->isVisible(),150000);
    QTest::qWait(210);
    qInfo()<<"touch result"<<kind<<label->text();
    QVERIFY(panel->grab().save(dir.filePath("touch.png")));
    QVERIFY(check->isChecked());
    for(auto key:QSettings().allKeys())if(key.startsWith("kumo/touch/v1/")&&key.endsWith("/plot")) {
        QFile out(dir.filePath("samples.json"));QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(qUncompress(QSettings().value(key).toByteArray()));
    }
    QVERIFY(PianoTouch::exportMidi(source,dir.filePath("normal.mid"),false));
    QVERIFY(PianoTouch::exportMidi(source,dir.filePath("adapted.mid"),true));
    QVERIFY(main->saveMidi(source,dir.filePath("ordinary.mid")));
    QTest::mouseClick(check,Qt::LeftButton);
    QVERIFY(PianoTouch::exportMidi(source,dir.filePath("disabled.mid"),true));
    panel->close();QTest::qWait(80);
    main->closeScore(source);main->closeScore(score);
    return;
}

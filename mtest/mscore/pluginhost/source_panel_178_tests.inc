// GPL-2.0-or-later. Narrow source panels and scores moved between computers.
void TestPluginHost::sourcePanelLayout178()
{
#ifdef KUMO_VST_HOST
    auto main=Ms::mscore;guiScaling=1.;MuseScore::updateUiStyleAndTheme();
    std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory());synth->setSampleRate(44100);synth->init();
    QScopedValueRollback<MasterSynthesizer*> current(Ms::synti,synth.get());
    auto score=vstScore088(_settings.filePath("source-layout-178.mscx"));QVERIFY(score);main->show();
    const bool studioTest = qEnvironmentVariableIsSet("KUMO_STUDIO_VISUAL_REVIEW");
    const auto restoreTheme = qScopeGuard([&] {if (studioTest) setStudioTheme(false);});
    if (studioTest) {
        QTest::qWait(200);
        setStudioTheme(true);
        auto fluid = const_cast<Channel*>(score->midiMapping().front().articulation());
        showVstPanel(fluid);
        auto sf2=main->findChild<QDockWidget*>("kumoVstPanel");
        QVERIFY(sf2);
        sf2->setFloating(true); sf2->resize(368,820); sf2->show();
        QTest::qWait(180);
        QVERIFY(sf2->grab().save(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS")+"/source-sf2.png"));
    }
    const QVariantMap plugin{{"format","VST2"},{"name","CFX Concert Grand"},{"vendor","Garritan"},{"uid","1234"},{"instrument",true},
        {"path","D:/music/music_fonts/CFX Concert Grand/VST/CFX Concert Grand VST_x64.dll"}};
    auto channel=const_cast<Channel*>(score->midiMapping().front().articulation());
    assignVstInstrument(score,channel,plugin,true);
    auto engine=static_cast<VstSynth*>(synth->synthesizer("KumoVST"));
    QTRY_VERIFY_WITH_TIMEOUT(!engine->rack().preparingSources(),10000);
    showVstPanel(channel);auto panel=main->findChild<QDockWidget*>("kumoVstPanel");QVERIFY(panel);VstPanelCleanup088 cleanup{panel};
    panel->setFloating(true);panel->resize(368,820);panel->show();
    auto details=panel->findChild<QToolButton*>("kumoVstCommonPianoDetailsToggle");QVERIFY(details);details->setChecked(true);
    auto calibration=panel->findChild<AudioCalibrationPanel*>();QVERIFY(calibration);calibration->findChild<QToolButton*>("audioCalibrationToggle")->setChecked(true);
    auto scroll=panel->findChild<QScrollArea*>();QVERIFY(scroll);
    const auto folder=QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    for(int width:{320,368,440}) {
        panel->resize(width,820);QTest::qWait(100);
        QList<QWidget*> actions;for(const auto& name:{"audioCalibrationMeasure","audioCalibrationPreview","audioCalibrationStop","audioCalibrationApply","audioCalibrationRestore"}){auto item=calibration->findChild<QToolButton*>(name);QVERIFY(item);actions.append(item);}
        auto status=calibration->findChild<QLabel*>("audioCalibrationStatus");QVERIFY(status);
        const auto box=[&](QWidget* w){return QRect(w->mapTo(calibration,QPoint()),w->size());};
        for(auto item:actions){QVERIFY(box(item).right()<calibration->width());QVERIFY(!box(item).intersects(box(status)));for(auto other:actions)if(other!=item)QVERIFY(!box(item).intersects(box(other)));}
        scroll->ensureWidgetVisible(calibration);QTest::qWait(30);
        QVERIFY(panel->grab().save(folder.filePath(QString("source-calibration-178-%1.png").arg(width))));
    }
    panel->resize(368,820);scroll->verticalScrollBar()->setValue(0);
    auto failure=panel->findChild<QLabel*>("kumoVstStatusSummary");QVERIFY(failure);QVERIFY(failure->text().contains("CFX"));
    auto expand=panel->findChild<QToolButton*>("kumoVstStatusDetailsToggle");QVERIFY(expand&&expand->isVisible());QTest::mouseClick(expand,Qt::LeftButton);
    auto text=panel->findChild<QPlainTextEdit*>("kumoVstStatusDetails");QVERIFY(text&&text->isVisible());QVERIFY(text->toPlainText().replace('\\','/').contains(plugin.value("path").toString()));
    auto locate=panel->findChild<QPushButton*>("kumoVstLocateSource");QVERIFY(locate&&locate->isVisible()&&locate->isEnabled());
    QTest::qWait(100);QVERIFY(panel->grab().save(folder.filePath("source-failure-178.png")));
    main->closeScore(score);
#endif
}

void TestPluginHost::sourceLocations178()
{
#ifdef KUMO_VST_HOST
    auto main=Ms::mscore;std::unique_ptr<MasterScore> score(main->readScore(QString(TESTROOT)+"/mtest/mscore/scoreobserver/piano.mscx"));QVERIFY(score);
    const auto root=QDir(_settings.path());const auto a=root.filePath("OneDriveA/piece"),b=root.filePath("OneDriveB/piece");
    QDir().mkpath(a+"/assets");QDir().mkpath(b+"/assets");
    for(const auto& dir:{a,b})for(const auto& name:{"piano.dll","piano.sf3"}){QFile file(dir+"/assets/"+name);QVERIFY(file.open(QIODevice::WriteOnly));file.write("test source identity");}
    const QVariantMap descriptor{{"format","VST2"},{"uid","cfx178"},{"vendor","Garritan"},{"name","Piano"},{"instrument",true},{"path",a+"/assets/piano.dll"}};
    const QString preset="the saved piano preset";
    const QVariantMap source{{"plugin",descriptor},{"state",preset},{"isolated",true}};
    QVariantMap config{{"schema",1},{"slots",QVariantList{QVariantMap{{"id",1},{"source",source}},
        QVariantMap{{"id",2},{"source",QVariantMap{{"plugin",QVariantMap{{"format","SF2"},{"uid","0:0"},{"path",a+"/assets/piano.sf3"}}}}}}}}};
    SynthesizerGroup group;group.setName("KumoVST");group.push_back({0,QString::fromUtf8(QJsonDocument::fromVariant(config).toJson(QJsonDocument::Compact))});
    auto state=score->synthesizerState();state.push_back(group);
    for(auto it=state.begin();it!=state.end();)if(it->name()=="Fluid")it=state.erase(it);else ++it;
    state.push_back({"Fluid",{{0,a+"/assets/piano.sf3"}}});
    state.setIsDefault(false);
    score->setSynthesizerState(state);score->fileInfo()->setFile(a+"/piece.mscz");
    {VstLocationsSave locations(score.get(),a+"/piece.mscz");QFileInfo file(a+"/piece.mscz");QVERIFY(score->saveCompressedFile(file,false,false));locations.accept();}
    const auto stored=score->metaTag("kumo.sourceLocations");QVERIFY(stored.contains("assets/piano.dll"));
    QVERIFY(QFile::copy(a+"/piece.mscz",b+"/piece.mscz"));
    std::unique_ptr<MasterScore> moved(main->readScore(b+"/piece.mscz"));QVERIFY(moved);
    const auto resolved=localVstConfiguration(moved.get(),config).value("slots").toList();
    QCOMPARE(resolved[0].toMap().value("source").toMap().value("plugin").toMap().value("path").toString(),b+"/assets/piano.dll");
    QCOMPARE(resolved[0].toMap().value("source").toMap().value("state").toString(),preset);
    QCOMPARE(resolved[1].toMap().value("source").toMap().value("plugin").toMap().value("path").toString(),b+"/assets/piano.sf3");
    // Save after moving, then open again while both computers' directories
    // still exist. This must keep using the moved project's own files.
    {VstLocationsSave locations(moved.get(),b+"/piece.mscz");QFileInfo file(b+"/piece.mscz");QVERIFY(moved->saveCompressedFile(file,false,false));locations.accept();}
    std::unique_ptr<MasterScore> reopened(main->readScore(b+"/piece.mscz"));QVERIFY(reopened);
    QCOMPARE(localVstConfiguration(reopened.get(),config).value("slots").toList().first().toMap().value("source").toMap().value("plugin").toMap().value("path").toString(),b+"/assets/piano.dll");
    QCOMPARE(localSourceState(reopened.get(),reopened->synthesizerState()).group("Fluid").front().data,b+"/assets/piano.sf3");
    {VstLocationsSave canceled(score.get(),root.filePath("copy/piece.mscz"));}QCOMPARE(score->metaTag("kumo.sourceLocations"),stored);
    const auto catalog=QSettings().value("kumo/vst/catalog");auto restore=qScopeGuard([&]{QSettings().setValue("kumo/vst/catalog",catalog);});
    auto old=descriptor;old["path"]="D:/previous-pc/Piano.dll";auto registered=descriptor;registered["path"]=b+"/assets/piano.dll";
    QSettings().setValue("kumo/vst/catalog",QJsonDocument::fromVariant(QVariantList{registered}).toJson(QJsonDocument::Compact));
    const auto found=localVstConfiguration(nullptr,{{"plugin",old},{"state",preset}});QCOMPARE(found.value("plugin").toMap().value("path"),registered.value("path"));QCOMPARE(found.value("state").toString(),preset);
    old["uid"]="another piano";QCOMPARE(localVstConfiguration(nullptr,{{"plugin",old}}).value("plugin").toMap().value("path"),old.value("path"));
#endif
}

void TestPluginHost::sourceRelink178()
{
#ifdef KUMO_VST_HOST
    auto main=Ms::mscore;
    const auto catalog=QSettings().value("kumo/vst/catalog");
    auto restore=qScopeGuard([&]{QSettings().setValue("kumo/vst/catalog",catalog);});
    std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory());synth->setSampleRate(44100);synth->init();
    QScopedValueRollback<MasterSynthesizer*> current(Ms::synti,synth.get());
    auto score=vstScore088(_settings.filePath("source-relink-178.mscx"));QVERIFY(score);main->show();
    auto closeScore=qScopeGuard([&]{if(main->scores().contains(score))main->closeScore(score);});
    QString error;const auto scanned=VstHost::scanVst2(effectFile088(),&error);QVERIFY2(!scanned.isEmpty(),qPrintable(error));
    auto descriptor=scanned.first().toMap();
    auto initial=VstHost::create(VstHost::Descriptor::fromValue(descriptor),&error);QVERIFY(initial);
    QVERIFY(initial->prepare(44100,2048,&error));initial->setParameter(0,.23);
    const auto preset=QString::fromLatin1(initial->state(&error).toBase64());initial.reset();
    descriptor["path"]="D:/previous-pc/KumoTestEffect.dll";
    const QVariantMap source{{"plugin",descriptor},{"state",preset},{"isolated",false}};
    QVERIFY(!applyVstConfiguration(score,{{"schema",1},{"slots",QVariantList{QVariantMap{{"id",1},{"source",source}}}}}).contains("error"));
    auto channel=const_cast<Channel*>(score->midiMapping().front().articulation());channel->setSynti("KumoVST");channel->setBank(1);channel->setProgram(0);
    routeVstChannels(synth.get(),score);showVstPanel(channel);
    auto panel=main->findChild<QDockWidget*>("kumoVstPanel");QVERIFY(panel);VstPanelCleanup088 cleanup{panel};
    auto locate=panel->findChild<QPushButton*>("kumoVstLocateSource");QVERIFY(locate&&locate->isVisible()&&locate->isEnabled());
    const auto before=score->undoStack()->getCurIdx();
    QVERIFY(selectFile088(effectFile088(),[&]{QTest::mouseClick(locate,Qt::LeftButton);}));
    auto engine=static_cast<VstSynth*>(synth->synthesizer("KumoVST"));QTRY_VERIFY_WITH_TIMEOUT(engine->rack().plugin(1),10000);
    QCOMPARE(engine->configuration(false).value("slots").toList().first().toMap().value("source").toMap().value("state").toString(),preset);
    QVERIFY(qAbs(engine->rack().plugin(1)->parameters().first().toMap().value("value").toDouble()-.23)<1e-5);
    QCOMPARE(score->undoStack()->getCurIdx(),before+1);
    const auto storedPath=[&]{
      const auto saved=score->synthesizerState().group("KumoVST");
      return QJsonDocument::fromJson(saved.front().data.toUtf8()).toVariant().toMap().value("slots").toList().first().toMap().value("source").toMap().value("plugin").toMap().value("path").toString();
    };
    main->cmd(getAction("undo"));QCOMPARE(storedPath(),descriptor.value("path").toString());
    main->cmd(getAction("redo"));QCOMPARE(storedPath(),effectFile088());QVERIFY(engine->rack().plugin(1));
    main->closeScore(score);
#endif
}

void TestPluginHost::cfxControllerReturn178()
{
#ifdef KUMO_VST_HOST
    if(!qEnvironmentVariableIsSet("P2_CFX_AUDIO"))QSKIP("Local CFX return controls");
    auto main=Ms::mscore;const auto common=QSettings().value("kumo/vst/commonPiano");auto restore=qScopeGuard([&]{QSettings().setValue("kumo/vst/commonPiano",common);});
    std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory());synth->setSampleRate(44100);synth->init();
    QScopedValueRollback<MasterSynthesizer*> current(Ms::synti,synth.get());QScopedValueRollback<bool> sequencing(noSeq,false);
    auto sequence=new Seq;Ms::seq=sequence;auto cleanup=qScopeGuard([&]{sequence->stopWait();sequence->synchronizeStoppedGui();sequence->waitForStoppedRendering();sequence->setScoreView(nullptr);delete sequence;Ms::seq=nullptr;});
    sequence->setDriver(new ReferenceCallbackDriver120(sequence));sequence->setMasterSynthesizer(synth.get());QVERIFY(sequence->init());
    QString error;const auto descriptor=VstHost::scanVst2("E:/music_fonts/CFX Concert Grand/VST/CFX Concert Grand VST_x64.dll",&error);QVERIFY2(!descriptor.isEmpty(),qPrintable(error));
    auto initial=VstHost::createIsolated(VstHost::Descriptor::fromValue(descriptor.first().toMap()));QVERIFY(initial->prepare(44100,2048,&error));
    QVERIFY(initial->importPreset("E:/music_fonts/CFX Concert Grand/Presets/com.Plogue.Aria/02- Compact/Player/00_Default.ariax",&error));const auto state=initial->state(&error);initial.reset();
    QVERIFY(!applyCommonPianoSettings(nullptr,{{"enabled",true},{"instance",QVariantMap{{"source",QVariantMap{{"plugin",descriptor.first()},{"state",QString::fromLatin1(state.toBase64())},{"isolated",true}}}}}}).contains("error"));
    auto a=vstScore088(_settings.filePath("a-controls-178.mscx"));QVERIFY(a);auto engine=static_cast<VstSynth*>(synth->synthesizer("KumoVST"));QTRY_VERIFY_WITH_TIMEOUT(!engine->rack().preparingSources(),60000);
    const int channel=a->midiMapping().front().articulation()->channel();auto piano=engine->rack().plugin(engine->pianoSlot(channel));QVERIFY(piano);
    sequence->setController(channel,11,30);sequence->setController(channel,74,22);QTest::qWait(180);
    auto parameter=[&](int id){for(const auto& value:piano->parameters())if(value.toMap().value("id").toInt()==id)return value.toMap().value("value").toDouble();return -1.;};
    const auto expression=parameter(11),brightness=parameter(74);QVERIFY(expression>=0);QVERIFY(brightness>=0);
    auto b=vstScore088(_settings.filePath("b-controls-178.mscx"));QVERIFY(b);QTRY_VERIFY_WITH_TIMEOUT(!engine->rack().preparingSources(),60000);
    sequence->setController(channel,11,110);sequence->setController(channel,74,96);QTest::qWait(180);QVERIFY(qAbs(parameter(11)-expression)>.1);
    main->setCurrentView(0,main->scores().indexOf(a));QTest::qWait(180);
    QCOMPARE(engine->rack().plugin(engine->pianoSlot(channel)),piano);
    QVERIFY(qAbs(parameter(11)-expression)<1e-5);QVERIFY(qAbs(parameter(74)-brightness)<1e-5);
    qInfo()<<"CFX return expression/brightness"<<expression<<brightness<<parameter(11)<<parameter(74);
    main->closeScore(b);main->closeScore(a);
#endif
}

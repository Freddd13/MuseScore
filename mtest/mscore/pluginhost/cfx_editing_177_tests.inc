// GPL-2.0-or-later. Editing a pitch must keep an already prepared piano.
void TestPluginHost::cfxEditingKeepsSource177()
{
#ifdef KUMO_VST_HOST
    if (!qEnvironmentVariableIsSet("P2_CFX_AUDIO")) QSKIP("Local CFX editing");
    auto main = Ms::mscore;
    const auto commonBefore = QSettings().value("kumo/vst/commonPiano");
    auto restoreSettings = qScopeGuard([&] { QSettings().setValue("kumo/vst/commonPiano", commonBefore); });
    guiScaling = 1.; MuseScore::updateUiStyleAndTheme();
    if (!WorkspacesManager::currentWorkspace()) WorkspacesManager::initCurrentWorkspace();
    std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory());
    synth->setSampleRate(44100); synth->init();
    QVERIFY(synth->synthesizer("Fluid")->loadSoundFonts({qEnvironmentVariable("P0_TEST_SOUNDFONT")}));
    QScopedValueRollback<MasterSynthesizer*> current(Ms::synti, synth.get());
    QScopedValueRollback<bool> sequencing(noSeq, false);
    auto sequence = new Seq; Ms::seq = sequence;
    auto cleanup = qScopeGuard([&] {
        if (auto panel = main->findChild<QDockWidget*>("kumoVstPanel")) delete panel;
        sequence->stopWait(); sequence->synchronizeStoppedGui(); sequence->waitForStoppedRendering();
        sequence->setScoreView(nullptr); delete sequence; Ms::seq = nullptr;
    });
    auto driver = new ReferenceCallbackDriver120(sequence);
    sequence->setDriver(driver); sequence->setMasterSynthesizer(synth.get()); QVERIFY(sequence->init());
    QObject::connect(sequence, SIGNAL(started()), main, SLOT(seqStarted()));
    QObject::connect(sequence, SIGNAL(stopped()), main, SLOT(seqStopped()));
    auto score = vstScore088(_settings.filePath("cfx-editing-177.mscx")); QVERIFY(score);
    main->resize(1280, 850); main->show();
    QString error;
    const auto plugins = VstHost::scanVst2("E:/music_fonts/CFX Concert Grand/VST/CFX Concert Grand VST_x64.dll", &error);
    QVERIFY2(!plugins.isEmpty(), qPrintable(error));
    auto initial = VstHost::createIsolated(VstHost::Descriptor::fromValue(plugins.first().toMap()));
    QVERIFY2(initial->prepare(44100, 2048, &error, false), qPrintable(error));
    QVERIFY2(initial->importPreset("E:/music_fonts/CFX Concert Grand/Presets/com.Plogue.Aria/02- Compact/Player/00_Default.ariax", &error), qPrintable(error));
    const auto saved = initial->state(&error); QVERIFY2(!saved.isEmpty(), qPrintable(error)); initial.reset();
    auto channel = const_cast<Channel*>(score->midiMapping().front().articulation());
    const QVariantMap source{{"plugin", plugins.first().toMap()}, {"isolated", true}, {"state", QString::fromLatin1(saved.toBase64())}};
    QVERIFY(!assignVstInstrument(score, channel, plugins.first().toMap(), true, {}, {{"source", source}}).contains("error"));
    auto engine = static_cast<VstSynth*>(synth->synthesizer("KumoVST"));
    QTRY_VERIFY_WITH_TIMEOUT(engine->rack().plugin(channel->bank()), 60000);
    showVstPanel(channel); QTest::qWait(700);
    main->showPerformanceEditor(true);
    auto note = toChord(score->firstSegment(SegmentType::ChordRest)->element(0))->upNote();
    qint64 longestCommandMs = 0;
    auto command = [&](const char* name) {
        QElapsedTimer elapsed; elapsed.start(); main->cmd(getAction(name));
        longestCommandMs = qMax(longestCommandMs, elapsed.elapsed());
    };
    for (const auto mode : {QString("own"), QString("common")}) {
        if (mode == "common") {
            QVERIFY(!applyCommonPianoSettings(score, {{"enabled", true}, {"name", "CFX"},
                {"instance", QVariantMap{{"source", source}}}}).contains("error"));
            QVERIFY(!setScoreOwnPiano(score, false).contains("error"));
            QTRY_VERIFY_WITH_TIMEOUT(!engine->rack().preparingSources(), 60000);
            QTest::qWait(700);
        }
        const int slot = mode == "common" ? engine->pianoSlot(channel->channel()) : channel->bank();
        auto voice = engine->rack().plugin(slot); QVERIFY(voice);
        const auto before = voice->processingDiagnostics();
        const int undoBefore = score->undoStack()->getCurIdx(), pitch = note->pitch();
        auto inspect = [&](const char* step) {
            auto active = engine->rack().plugin(slot);
            qInfo() << "CFX edit" << mode << step << "undo" << score->undoStack()->getCurIdx()
                    << "pitch" << note->pitch() << "same instance" << (active == voice)
                    << (active ? active->processingDiagnostics() : QVariantMap());
        };
        inspect("ready");
        for (int pass = 0; pass < 3; ++pass) {
            if (pass == 1) QVERIFY2(voice->openEditor(nullptr, &error), qPrintable(error));
            score->select(note); command("pitch-up");
            QCOMPARE(note->pitch(), pitch + 1); QTest::qWait(700); inspect("pitch up");
            command("undo"); QTest::qWait(700); inspect("undo");
            QCOMPARE(note->pitch(), pitch);
            command("redo"); QTest::qWait(700); inspect("redo");
            QCOMPARE(note->pitch(), pitch + 1);
            command("undo"); QTest::qWait(700);
            auto zoom = main->currentScoreView()->logicalZoom();
            zoom.level = pass % 2 ? 1.2 : .9; main->currentScoreView()->setLogicalZoom(zoom);
            score->setPlayPos(Fraction());
            getAction("play")->trigger(); QTRY_VERIFY(sequence->isPlaying()); QTest::qWait(160);
            getAction("play")->trigger(); QTRY_VERIFY(!sequence->isPlaying());
            sequence->synchronizeStoppedGui();
            if (pass == 1) voice->closeEditor();
            QTest::qWait(700); inspect("zoom and play");
        }
        QCOMPARE(engine->rack().plugin(slot), voice);
        QCOMPARE(score->undoStack()->getCurIdx(), undoBefore);
        const auto after = voice->processingDiagnostics();
        QCOMPARE(after["restoreRequests"], before["restoreRequests"]);
        QCOMPARE(after["resetRequests"], before["resetRequests"]);
        QCOMPARE(after["stateRequests"], before["stateRequests"]);
    }
    qInfo() << "CFX longest edit command ms" << longestCommandMs;
    main->closeScore(score);
#endif
}

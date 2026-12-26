// SPDX-License-Identifier: GPL-2.0-or-later
// Restore an already configured CFX project, then open the actual vendor window
// by clicking the source panel. Use the test executable's private Windows desktop.
#if defined(KUMO_VST_HOST) && defined(Q_OS_WIN)
namespace {
HWND pianoWindow181(DWORD expected) {
    if (!expected) return nullptr;
    for (auto hwnd=GetTopWindow(nullptr); hwnd; hwnd=GetWindow(hwnd,GW_HWNDNEXT)) {
        DWORD process=0;
        GetWindowThreadProcessId(hwnd,&process);
        if (process!=expected || !IsWindowVisible(hwnd)) continue;
        wchar_t title[256]{};
        GetWindowTextW(hwnd,title,256);
        if (QString::fromWCharArray(title).contains("CFX Concert Grand")) return hwnd;
    }
    return nullptr;
}
}
#endif
void TestPluginHost::cfxEditor181()
{
#if defined(KUMO_VST_HOST) && defined(Q_OS_WIN)
    const auto fixtures=qEnvironmentVariable("KUMO_CFX_PROJECTS");
    if (fixtures.isEmpty()) QSKIP("Use the local CFX test projects on a private desktop");
    auto main=Ms::mscore;
    QSettings prefs(qEnvironmentVariable("KUMO_CFX_SETTINGS"),QSettings::IniFormat);
    for (auto key : {"kumo/vst/catalog","kumo/vst/commonPiano"})
        if (prefs.contains(key)) QSettings().setValue(key,prefs.value(key));
    guiScaling=1.; MuseScore::updateUiStyleAndTheme();
    std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory()); synth->setSampleRate(44100); synth->init();
    QScopedValueRollback<MasterSynthesizer*> current(Ms::synti,synth.get());
    QScopedValueRollback<bool> sequencing(noSeq,false);
    auto sequence=new Seq;Ms::seq=sequence;
    auto cleanup=qScopeGuard([&]{sequence->stopWait();sequence->synchronizeStoppedGui();sequence->waitForStoppedRendering();sequence->setScoreView(nullptr);delete sequence;Ms::seq=nullptr;});
    sequence->setDriver(new ReferenceCallbackDriver120(sequence));sequence->setMasterSynthesizer(synth.get());QVERIFY(sequence->init());
    auto engine=static_cast<VstSynth*>(synth->synthesizer("KumoVST"));
    main->resize(1366,768);main->show();
    const bool studioTest = qEnvironmentVariableIsSet("KUMO_STUDIO_VISUAL_REVIEW");
    const auto restoreTheme = qScopeGuard([&] {if (studioTest) setStudioTheme(false);});
    QList<MasterScore*> scores;
    auto closeScores=qScopeGuard([&]{for (auto item:scores) if(main->scores().contains(item)) main->closeScore(item);});
    for (int i : {0,1,2,0}) {
        const bool returning=i<scores.size();
        if (!returning) {
            auto score=main->readScore(QDir(fixtures).filePath(QString("test-piano-%1.mscx").arg(i)));
            QVERIFY(score);scores.append(score);
            main->setCurrentScoreView(main->appendScore(score));
        } else main->setCurrentView(0,main->scores().indexOf(scores[i]));
        auto score=scores[i];
        auto channel=const_cast<Channel*>(score->midiMapping().front().articulation());
        auto slot=[&]{int j=engine->pianoSlot(channel->channel());return j?j:channel->bank();};
        if (scores.size()==1) {
            auto action=main->findChild<QAction*>("kumo-vst");
            QVERIFY(action&&action->isEnabled());
            action->trigger();
        } else showVstPanel(channel);
        auto panel=main->findChild<QDockWidget*>("kumoVstPanel");QVERIFY(panel);
        if (studioTest) { setStudioTheme(true); main->resizeDocks({panel},{362},Qt::Horizontal); QTest::qWait(60); }
        QVERIFY(panel->isVisible());
        auto open=panel->findChild<QPushButton*>("kumoVstOpenSource");QVERIFY(open);
        auto status=panel->findChild<QLabel*>("kumoVstStatusSummary");QVERIFY(status);
        qInfo()<<"CFX started"<<i<<slot()<<engine->rack().preparingSources()<<open->isEnabled()<<status->text();
        const bool early=engine->rack().preparingSource(slot());
        if (early) {
            QVERIFY(open->isEnabled());
            QTest::qWait(30);
            const auto before=open->text();
            nativeClick171(open);
            QVERIFY(open->isEnabled() && open->text()!=before);
            if (i==1 || returning) nativeClick171(open);
            if (i==2) { panel->hide(); showVstPanel(channel); }
        }
        QTRY_VERIFY_WITH_TIMEOUT(!engine->rack().preparingSources(),45000);
        QTest::qWait(600);
        auto currentPiano=engine->rack().plugin(slot());
        qInfo()<<"CFX ready"<<i<<slot()<<bool(currentPiano)<<status->text()<<open->isEnabled()<<engine->problems();
        QVERIFY(panel->grab().save(QDir(fixtures).filePath(QString("panel-%1.png").arg(i))));
        QVERIFY(currentPiano);QVERIFY(open->isEnabled());
        const auto process=currentPiano->processingDiagnostics()["workerProcessId"].toUInt();
        const auto owner=reinterpret_cast<HWND>(main->winId());
        QVERIFY(process);
        const bool queued=early&&i==0&&!returning;
        if (!queued) QVERIFY(!currentPiano->editorVisible());
        for (int attempt=0;attempt<3;++attempt) {
            if (!queued || attempt) {
                main->raise();main->activateWindow();QTest::qWait(60);
                nativeClick171(open);
            }
            QTRY_VERIFY_WITH_TIMEOUT(pianoWindow181(process),3000);
            QTest::qWait(400);
            const auto window=pianoWindow181(process);
            RECT frame{};
            if (window) GetWindowRect(window,&frame);
            qInfo()<<"CFX window"<<i<<attempt<<process<<currentPiano->editorVisible()<<bool(window)
                   <<"owned"<<(window&&GetWindow(window,GW_OWNER)==owner)
                   <<"minimized"<<(window&&IsIconic(window))<<frame.left<<frame.top<<frame.right<<frame.bottom
                   <<"child"<<(window&&GetWindow(window,GW_CHILD)!=nullptr)<<status->text();
            QVERIFY(currentPiano->editorVisible());
            QVERIFY(window);
            QVERIFY(!IsIconic(window));
            QVERIFY(!(GetWindowLongPtrW(window,GWL_EXSTYLE)&WS_EX_TOOLWINDOW));
            QVERIFY(GetWindow(window,GW_CHILD));
            QVERIFY(MonitorFromWindow(window,MONITOR_DEFAULTTONULL));
            if (!attempt) {
                ShowWindowAsync(window,SW_MINIMIZE);
                QTRY_VERIFY_WITH_TIMEOUT(IsIconic(window),1200);
            }
            else { PostMessageW(window,WM_CLOSE,0,0);QTRY_VERIFY_WITH_TIMEOUT(!currentPiano->editorVisible(),2000); }
        }
    }
    if (qEnvironmentVariableIsSet("KUMO_CFX_SWITCHES")) {
        auto currentWorker=[&] {
            auto channel=main->currentScore()->masterScore()->midiMapping().front().articulation();
            const int piano=engine->pianoSlot(channel->channel());
            auto plugin=engine->rack().plugin(piano ? piano : channel->bank());
            return plugin ? plugin->processingDiagnostics()["workerProcessId"].toUInt() : 0u;
        };
        const auto original=currentWorker();
        QVERIFY(original!=0);
        auto studio=main->findChild<QAction*>("kumo-workspace-studio");
        QVERIFY(studio);
        if(!studio->isChecked())studio->trigger();
        auto nav=main->findChild<QToolBar*>("kumoStudioBar");
        QVERIFY(nav);
        for (auto destination:{"transcribe","arrange","transcribe","arrange"}) {
            auto button=nav->findChild<QToolButton*>("studio-"+QString(destination));
            QVERIFY(button && button->isVisible());
            QTest::mouseClick(button,Qt::LeftButton);
            QTRY_COMPARE(main->property("kumoWorkspaceView").toString(),QString(destination));
            QTest::qWait(180);
            qInfo()<<"CFX workspace"<<destination<<currentWorker();
            QCOMPARE(currentWorker(),original);
        }
        // Switching away while a previous CFX is still restoring its samples.
        for (int index : {1,2,0,2,1,0}) {
            main->setCurrentView(0,main->scores().indexOf(scores[index]));
            QTest::qWait(150);
            QCOMPARE(main->currentScore()->masterScore(),scores[index]);
            qInfo()<<"CFX rapid tab"<<index<<currentWorker();
        }
        QTRY_VERIFY_WITH_TIMEOUT(!engine->rack().preparingSources(),45000);
        QVERIFY(currentWorker()!=0);
        QTest::qWait(1500);
        qInfo()<<"CFX after rapid tabs"<<currentWorker()<<"inactive"<<engine->rack().retainedSessions().size();
    }
#endif
}

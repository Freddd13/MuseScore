// GPL-2.0-or-later. Opening old layouts and retaining deliberate toolbar choices.
void TestPluginHost::workspaceToolbarRestore173()
{
    auto main=Ms::mscore;
    if(!WorkspacesManager::currentWorkspace())WorkspacesManager::initCurrentWorkspace();
    const QStringList names{"file-operations","transport-tools","entry-tools",
                            "alternative-operations","workspaces-tools","kumoPersonalTools"};
    QList<QToolBar*> bars;
    for(const auto& name:names){auto bar=main->findChild<QToolBar*>(name);QVERIFY2(bar,qPrintable(name));bars.append(bar);}
    main->hide();
    for(auto bar:bars)bar->hide();
    const auto oldLayout=main->saveState(1);
    for(auto bar:bars)bar->show();
    QSettings settings;
    settings.setValue("personalWorkspaceViews/arrange/layout",oldLayout);
    settings.remove("personalWorkspaceViews/arrange/toolbars");
    auto score=performanceScore123(_settings.filePath("toolbar173.mscx"),2);QVERIFY(score);
    auto first=main->appendScore(score);main->setCurrentScoreView(first);
    main->resize(1280,850);main->show();QTest::qWait(80);
    for(auto bar:bars)QVERIFY2(!bar->isHidden(),qPrintable("Opening Arrange hides "+bar->objectName()));
    const auto music=score->state();
    main->grab().save(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS")+"/toolbar173-open.png");
    // A manual choice is saved separately from the opaque dock-layout bytes.
    for(auto bar:bars)bar->hide();
    const auto file=_settings.filePath("toolbar173.mscz");QVERIFY(main->saveAs(score,false,file,"mscz"));
    auto saved=DocumentSettings(score).value("personalWorkspaceViews/arrange/toolbars").toMap();
    for(const auto& name:names){QVERIFY(saved.contains(name));QVERIFY(!saved.value(name).toBool());}
    main->findChild<QAction*>("kumo-workspace-engrave")->trigger();QTest::qWait(60);
    main->findChild<QAction*>("kumo-workspace-arrange")->trigger();QTest::qWait(60);
    for(auto bar:bars)QVERIFY(bar->isHidden());
    auto reopened=main->readScore(file);QVERIFY(reopened);
    auto reopenedView=main->appendScore(reopened);main->setCurrentScoreView(reopenedView);QTest::qWait(60);
    for(auto bar:bars)QVERIFY(bar->isHidden());
    auto reset=main->findChild<QAction*>("kumo-workspace-restore-toolbars");QVERIFY(reset);reset->trigger();
    for(auto bar:bars)QVERIFY(!bar->isHidden());
    auto entry=main->findChild<QToolBar*>("entry-tools");entry->hide();
    QVERIFY(main->saveAs(reopened,false,file,"mscz"));
    main->findChild<QAction*>("kumo-workspace-engrave")->trigger();QTest::qWait(60);
    main->findChild<QAction*>("kumo-workspace-arrange")->trigger();QTest::qWait(60);
    QVERIFY(entry->isHidden());QVERIFY(!bars.front()->isHidden());
    // Opening another old score repairs its own legacy layout, then returning
    // keeps this score's deliberate single-toolbar choice.
    auto other=performanceScore123(_settings.filePath("toolbar-other173.mscx"),2);QVERIFY(other);
    auto second=main->appendScore(other);main->setCurrentScoreView(second);QTest::qWait(60);
    for(auto bar:bars)QVERIFY(!bar->isHidden());
    main->setCurrentScoreView(reopenedView);QTest::qWait(60);
    QVERIFY(main->findChild<QToolBar*>("entry-tools")->isHidden());
    QCOMPARE(score->state(),music);
    reset->trigger();
}

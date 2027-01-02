// SPDX-License-Identifier: GPL-2.0-or-later
if(qEnvironmentVariableIsSet("KUMO_EAR_CHECK")) {
    const auto folder=QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    auto demo=qEnvironmentVariable("KUMO_PIANO_STUDY");
    auto target=main->readScore(demo);QVERIFY(target);
    main->resize(1366,768);
    main->setCurrentScoreView(main->appendScore(target));sequence->setScoreView(main->currentScoreView());
    QTest::qWait(370);
    auto ear=main->findChild<QToolButton*>("studio-transcribe");QVERIFY(ear);
    QTest::mouseClick(ear,Qt::LeftButton);
    auto chart=main->findChild<QWidget*>("transcriptionSpectrumCanvas");
    QTRY_VERIFY(chart && chart->isVisible());
    if (qEnvironmentVariableIsSet("KUMO_BROWSE_CHECK")) {
        auto s=main->findChild<QObject*>("transcriptionSpectrumSession");
        auto scroll=main->findChild<QScrollBar*>("spectrumTimeScroll");
        auto clips=main->findChild<QComboBox*>("transcriptionClips");
        QVERIFY(s && scroll && clips);
        clips->setCurrentIndex(0);
        auto info=[&]{return s->property("info").toMap();};
        QTRY_VERIFY_WITH_TIMEOUT(info()["preparedBlocks"].toInt()>=5,15000);
        auto total=info()["totalBlocks"].toInt();
        QTest::qWait(300);
        main->grab().save(folder.filePath("loading.png"));
        const int progress=info()["preparedBlocks"].toInt();
        qInfo()<<"TRACK preparing"<<progress<<total<<scroll->maximum()<<chart->size();
        QVERIFY(scroll->maximum()>10000);
        scroll->setValue(scroll->maximum()*3/4);
        QTest::qWait(230);
        QVERIFY(info()["preparedBlocks"].toInt()>=progress);
        QTRY_VERIFY_WITH_TIMEOUT(!s->property("backgroundBusy").toBool(),90000);
        QTRY_VERIFY_WITH_TIMEOUT(!s->property("busy").toBool(),5000);
        QCOMPARE(info()["preparedBlocks"].toInt(),total);
        qInfo()<<"TRACK finished"<<info()["backgroundComputed"]<<s->property("cacheOptions");
        QVector<double> frames;
        for (int n=0;n<30;++n) {
            const int pos=int(scroll->maximum()*((n*17)%31)/31.);
            QElapsedTimer timing;timing.start();
            scroll->setValue(pos);
            auto image=chart->grab().toImage();
            frames.append(timing.nsecsElapsed()/1.e6);
            if (n==20) main->grab().save(folder.filePath("jump.png"));
            // This grab precedes the 90 ms detail request. Inspect every column
            // against a continuous test sweep in the 10-minute input.
            int bright=0;
            for (int x=100;x<image.width()-30;x+=10)
                for(int y=35;y<image.height()-40;y+=2) {
                    auto pixel=image.pixel(x,y);
                    if(qGreen(pixel)>92 && qBlue(pixel)>70) { ++bright; break; }
                }
            qInfo()<<"JUMP"<<n<<pos<<frames.last()<<bright;
            QVERIFY(bright>image.width()/28);
        }
        std::sort(frames.begin(),frames.end());
        qInfo()<<"TRACK frame p95"<<frames[28]<<"max"<<frames[29];
        QTest::qWait(320);
        QCOMPARE(info()["computedBlocks"].toInt(),0);
        main->grab().save(folder.filePath("detail.png"));
        return;
    }
    QTest::qWait(3800);
    main->grab().save(folder.filePath("studio.png"));
    const auto path=qEnvironmentVariable("KUMO_EAR_CHECK");
    QPluginLoader loader(QCoreApplication::applicationDirPath()+"/kumo_referenceaudio");
    auto factory=qobject_cast<KumoSpectrumFactory*>(loader.instance());QVERIFY(factory);
    QScopedPointer<QObject> scope(factory->createSpectrum(nullptr));
    auto session=scope.data();QVERIFY(session);
    QTemporaryDir cache(folder.filePath("spectrum-XXXXXX"));QVERIFY(cache.isValid());
    QVERIFY(QMetaObject::invokeMethod(session,"setCacheOptions",Q_ARG(QString,cache.path()),Q_ARG(int,32),Q_ARG(int,0)));
    QVariantMap req{{"path",path},{"from",0.},{"until",8000.},{"columns",1024},{"rows",600},
                    {"lowPitch",24.},{"highPitch",96.},{"fftSize",16384}};
    auto project=[&](int step) {
        QElapsedTimer clock;clock.start();
        QVERIFY(QMetaObject::invokeMethod(session,"request",Q_ARG(QVariantMap,req)));
        while(session->property("busy").toBool() && clock.elapsed()<20000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents,8);
            QThread::msleep(1);
        }
        auto raw=qvariant_cast<QImage>(session->property("image"));
        QVERIFY2(!raw.isNull(),qPrintable(session->property("status").toString()));
        const auto info=session->property("info").toMap();
        const double analysis=clock.nsecsElapsed()/1e6;
        auto image=colorSpectrum(raw,QVariantMap{{"palette",0},{"gain",0.},{"contrast",1.5}},false);
        qInfo()<<"BAND"<<step<<analysis<<clock.nsecsElapsed()/1e6-analysis
               <<info["computedBlocks"]<<info["cachedBlocks"]<<info["workerMs"];
        if (!step) {
            QVERIFY(raw.save(folder.filePath("levels.png")));
            QVERIFY(image.save(folder.filePath("spectrum.png")));
        }
    };
    project(0);
    for (int i=1;i<=10;++i) {
        req["from"]=double(i*115);req["until"]=8000.-double(i*70);project(i);
    }
    return;
}
if(qEnvironmentVariableIsSet("KUMO_HEAVY_CHECK")) {
    const auto folder=QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    QFile fixture(QString(TESTROOT)+"/mtest/libmscore/midi/timed-arpeggio.mscx");
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    QByteArray xml=fixture.readAll();
    xml.truncate(xml.indexOf("</Part>")+7);
    xml.replace("<Staff id=\"2\"><StaffType", "<Staff id=\"2\"><defaultClef>F</defaultClef><StaffType");
    for (int staff:{1,2}) {
        xml+="<Staff id=\""+QByteArray::number(staff)+"\">";
        for (int bar=0;bar<200;++bar) {
            xml+="<Measure><voice>";
            if (bar>=4 && bar<8 && staff==1) {
                xml+="<Rest><durationType>whole</durationType></Rest>";
            } else {
                for(int j=0;j<8;++j) {
                    xml+="<Chord><durationType>eighth</durationType>";
                    auto piano=[&](int pitch,int tpc) {
                        xml+="<Note><pitch>"+QByteArray::number(pitch)+"</pitch><tpc>"+QByteArray::number(tpc)+"</tpc></Note>";
                    };
                    const int k=(j+bar+staff)%3;
                    piano((staff==1?60:36)+(k==1?4:k==2?7:0),k==1?18:k==2?15:14);
                    if((j%2)==0) piano(staff==1?72:48,14);
                    xml+="</Chord>";
                }
            }
            xml+="</voice></Measure>";
        }
        xml+="</Staff>";
    }
    xml+="</Score></museScore>";
    QFile file(folder.filePath("benchmark.mscx"));QVERIFY(file.open(QIODevice::WriteOnly));file.write(xml);file.close();
    auto sheet=main->readScore(file.fileName());QVERIFY(sheet);
    main->setCurrentScoreView(main->appendScore(sheet));
    auto view=main->currentScoreView();sequence->setScoreView(view);
    main->showNormal();main->resize(1920,1080);QTest::qWait(450);
    auto studio=main->findChild<QAction*>("kumo-workspace-studio");QVERIFY(studio);
    if (!studio->isChecked())studio->trigger();
    QTest::qWait(170);
    if(!qEnvironmentVariableIsSet("KUMO_LIGHT_CHECK")) {
        for (auto id:{"toggle-piano","toggle-selection-window","toggle-mixer","inspector"}) {
            auto action=getAction(id);QVERIFY(action);if(!action->isChecked())action->trigger();
            QTest::qWait(75);
        }
        showReferencePanel(true);
    }
    QTest::qWait(550);
    for(auto dock:main->findChildren<QDockWidget*>()) if(!dock->isHidden()){
        qInfo()<<"BENCH dock"<<dock->objectName()<<dock->windowTitle()<<dock->size();
        if(dock->objectName().contains("piano",Qt::CaseInsensitive)) {
            main->addDockWidget(Qt::TopDockWidgetArea,dock);
            main->resizeDocks({dock},{112},Qt::Vertical);
        }
        if(dock->objectName().contains("ReferencePlayer")) main->resizeDocks({dock},{245},Qt::Vertical);
    }
    QTest::qWait(450);
    if(!qEnvironmentVariableIsSet("KUMO_LIGHT_CHECK")) {
        auto filter=main->findChild<QDockWidget*>("SelectionWindow");QVERIFY(filter);
        main->removeDockWidget(filter);main->removeDockWidget(palette);
        main->addDockWidget(Qt::LeftDockWidgetArea,palette);
        main->addDockWidget(Qt::LeftDockWidgetArea,filter,Qt::Vertical);filter->show();palette->show();
        main->resizeDocks({palette,filter},{318,180},Qt::Vertical);
        auto ref=main->findChild<QDockWidget*>("kumoPanel/ReferencePlayer_MS3");QVERIFY(ref);
        main->resizeDocks({ref},{292},Qt::Vertical);
        auto path=QFileInfo(qEnvironmentVariable("KUMO_PIANO_STUDY")).dir().filePath("Tide.flac");
        QObject* root=nullptr;
        for(auto window:QGuiApplication::allWindows())if(auto quick=qobject_cast<QQuickView*>(window))
            if(quick->source().toString().contains("ReferencePlayer.view.qml"))root=quick->rootObject();
        QVERIFY(root);
        QVERIFY(QMetaObject::invokeMethod(root,"openAudio",Q_ARG(QVariant,QUrl::fromLocalFile(path).toString())));
        QTest::qWait(950);
        if(qEnvironmentVariableIsSet("KUMO_MEDIA_PROFILE")){
            auto project=referenceProject();QVERIFY(project);
            const QVariantList pieces{QVariantMap{{"from",0},{"until",5000},{"at",0},{"duration",5000}}};
            const QVariantList clips{QVariantMap{{"id","single"},{"pieces",pieces},{"path",path}}};
            for(int i=0;i<12;++i){
                const QVariantMap plan{{"clips",clips},{"offset",i*161},{"volume",0.}};
                QVariantMap result;
                QElapsedTimer elapsed;elapsed.start();
                QVERIFY(QMetaObject::invokeMethod(project,"start",Q_RETURN_ARG(QVariantMap,result),Q_ARG(QVariantMap,plan)));
                QVERIFY2(!result.contains("error"),qPrintable(result.value("error").toString()));
                QVariantMap state;
                do {
                    QCoreApplication::processEvents(QEventLoop::AllEvents,5);
                    state=project->property("diagnostics").toMap();
                    if(state["outputStarted"].toBool() || !project->property("playing").toBool())break;
                    QThread::msleep(1);
                } while(elapsed.elapsed()<4000);
                auto started=elapsed.nsecsElapsed();
                while(project->property("position").toDouble()<=i*161 && elapsed.elapsed()<4500) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents,5);
                    QThread::msleep(1);
                }
                qInfo()<<"OUTPUT"<<i<<state["deviceMilliseconds"].toDouble()
                       <<state["outputStartMilliseconds"].toDouble()<<started/1e6<<elapsed.nsecsElapsed()/1e6
                       <<state["outputStarted"].toBool()<<state["deviceReused"].toBool()<<state["deviceBufferMs"].toInt()
                       <<project->property("status");
                QVERIFY(state["outputStarted"].toBool());
                QVERIFY(project->property("position").toDouble()>i*161);
                QTest::qWait(90);
                if(i%2==1) {
                    QVERIFY(QMetaObject::invokeMethod(project,"stop"));QTest::qWait(i==5?1400:100);
                }
            }
            QVERIFY(QMetaObject::invokeMethod(project,"stop"));QTest::qWait(180);
        }
    }
    auto note=toChord(sheet->findCR(Fraction(0,1),0))->upNote();
    view->setFocus();sheet->select(note);sheet->update();QTest::qWait(130);
    auto frame=main->grab();
    {QPainter painter(&frame);
     for (auto window:QGuiApplication::allWindows())
         if (auto quick=qobject_cast<QQuickView*>(window)) if (quick->isVisible()&&!quick->isTopLevel())
             painter.drawImage(main->mapFromGlobal(quick->mapToGlobal(QPoint())),quick->grabWindow());}
    frame.save(folder.filePath("bench.png"));
    if (qEnvironmentVariableIsSet("KUMO_MIXER_FRAME")) {
        auto scroller=main->findChild<QScrollArea*>("mixerContentScroll");QVERIFY(scroller);
        scroller->verticalScrollBar()->setValue(scroller->verticalScrollBar()->maximum());
        QTest::qWait(180);
        auto mixerFrame=main->grab();
        QPainter overlay(&mixerFrame);
        for(auto window:QGuiApplication::allWindows())
            if(auto quick=qobject_cast<QQuickView*>(window)) if (quick->isVisible()&&!quick->isTopLevel())
                overlay.drawImage(main->mapFromGlobal(quick->mapToGlobal(QPoint())),quick->grabWindow());
        overlay.end();
        mixerFrame.save(folder.filePath("mixer.png"));
        return;
    }
    struct CheckPaint:QObject {
        int paints=0;
        bool eventFilter(QObject*,QEvent* event) override { if(event->type()==QEvent::Paint) ++paints; return false; }
    } marker;
    view->installEventFilter(&marker);
    auto measure=[&](const char* id,int sample){
        int previous=marker.paints;
        auto action=getAction(id);
        QElapsedTimer clock;clock.start();
        main->cmd(action);
        auto command=clock.nsecsElapsed();
        QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
        QCoreApplication::processEvents(QEventLoop::AllEvents,12);
        auto total=clock.nsecsElapsed();
        qInfo()<<"BENCH op"<<id<<sample<<command/1000000.<<total/1000000.<<marker.paints-previous;
        QTest::qWait(33);
    };
    for(int i=0;i<22;++i){
        int old=note->pitch();
        measure((i%2)?"pitch-down-octave":"pitch-up-octave",i);
        QCOMPARE(note->pitch(),old+(i%2?-12:12));
    }
    sheet->select(sheet->findCR(Fraction(4,1),0));
    sheet->update();
    main->cmd(getAction("note-input"));
    main->cmd(getAction("pad-note-8"));
    QTest::qWait(180);
    for(int i=0;i<22;++i) {
        auto pos=sheet->inputState().tick();
        measure((i%2)?"note-c":"note-e",i);
        QVERIFY(sheet->findCR(pos,0) && sheet->findCR(pos,0)->isChord());
        QVERIFY(sheet->inputState().tick()>pos);
    }
    return;
}
if(qEnvironmentVariableIsSet("KUMO_JAN_CHECK")) {
    auto folder=QDir(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    auto path=QString(TESTROOT)+"/mtest/libmscore/midi/timed-arpeggio.mscx";
    auto sheet=main->readScore(path);QVERIFY(sheet);
    main->setCurrentScoreView(main->appendScore(sheet));sequence->setScoreView(main->currentScoreView());
    QTest::qWait(380);
    auto studio=main->findChild<QAction*>("kumo-workspace-studio");QVERIFY(studio);
    QVERIFY(studio->isChecked());
    main->resize(1600,1050); QTest::qWait(260);
    auto view=main->currentScoreView();
    auto first=toChord(sheet->firstMeasure()->first(SegmentType::ChordRest)->element(0));
    auto second=toChord(sheet->firstMeasure()->nextMeasure()->first(SegmentType::ChordRest)->element(0));
    if (qEnvironmentVariableIsSet("KUMO_KEY_CHECK")) {
        view->setFocus();sheet->select(first->upNote());sheet->update();QTest::qWait(120);
        auto pressed=getAction("kumo-pedal-down");QVERIFY(pressed&&pressed->isEnabled());
        auto binding=QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::ALT|Qt::Key_P);
        pressed->setShortcut(binding);
        QMenu popup;NotationKeys::addMenu(&popup,first->upNote());
        auto menu=popup.actions().last()->menu();QVERIFY(menu);
        QCOMPARE(menu->actions().first()->shortcut(),binding);
        menu->popup(view->mapToGlobal(QPoint(230,165)));QTest::qWait(180);
        menu->grab().save(folder.filePath("keys.png"));menu->close();view->setFocus();QTest::qWait(90);
        auto find=[&](bool pedal)->Spanner*{
            for (auto pair:sheet->spannerMap().map()) if (pedal ? pair.second->isPedal():pair.second->isSlur()) return pair.second;
            return nullptr;
        };
        QTest::keyClick(view,Qt::Key_P,Qt::ControlModifier|Qt::ShiftModifier|Qt::AltModifier);
        QTest::qWait(140);
        auto line=find(true);QVERIFY(line && !line->spannerSegments().empty());
        auto invoke=[&](const char* key){
            auto action=getAction(key);QVERIFY(action && action->isEnabled());action->trigger();QTest::qWait(90);
        };
        sheet->select(line->frontSegment());sheet->update();
        invoke("kumo-pedal-star");
        QVERIFY(!toPedal(line)->lineVisible());
        invoke("undo");QVERIFY(toPedal(line)->lineVisible());
        invoke("redo");QVERIFY(!toPedal(line)->lineVisible());
        sheet->select(first->upNote());sheet->update();invoke("kumo-pedal-up");
        QVERIFY(!find(true));
        sheet->select(first->upNote());sheet->select(second->upNote(),SelectType::ADD);sheet->update();
        invoke("kumo-slur-free");
        auto arc=find(false);QVERIFY(arc && !arc->spannerSegments().empty());
        QVERIFY(arc->getProperty(Pid::FREE_SLUR_MODE).toBool());
        sheet->select(arc->frontSegment());sheet->update();
        invoke("kumo-slur-start-up");invoke("kumo-slur-end-down");
        QCOMPARE(arc->getProperty(Pid::FREE_SLUR_START_SIDE).toInt(),-1);
        QCOMPARE(arc->getProperty(Pid::FREE_SLUR_END_SIDE).toInt(),1);
        main->grab().save(folder.filePath("slur.png"));
        invoke("undo");QCOMPARE(arc->getProperty(Pid::FREE_SLUR_END_SIDE).toInt(),0);
        studio->trigger();QTest::qWait(180);QVERIFY(!studio->isChecked());
        main->setCurrentScoreView(0);QTest::qWait(220);QVERIFY(!studio->isChecked());
        studio->trigger();QTest::qWait(160);
        main->setCurrentScoreView(1);QTest::qWait(180);QVERIFY(studio->isChecked());
        return;
    }
    auto sign=new Arpeggio(sheet);sign->setTrack(0);sign->setParent(first);first->add(sign);
    sign->setProperty(Pid::ARP_INTERVAL_MS,45.);
    for (int span:{1,2}) for(int shape:{0,1}) for(int mode:{0,1,2}){
        sign->setSpan(span);
        sign->setArpeggioType(shape?ArpeggioType::DOWN_STRAIGHT:ArpeggioType::DOWN);
        sign->setProperty(Pid::ARP_TIMING_MODE,mode);
        const auto name=QString("down-%1-%2-%3").arg(span).arg(shape).arg(mode);
        QVERIFY(main->saveMidi(sheet,folder.filePath(name+".mid")));
        EventMap actual; SynthesizerState state;sheet->renderMidi(&actual,false,false,state);
        QStringList played;
        for (auto& pair:actual) if(pair.second.note()&&pair.second.velo()&&pair.first<480&&pair.second.note()->staffIdx()<span)
            played<<QString("%1@%2").arg(pair.second.pitch()).arg(pair.first);
        qInfo()<<name<<played;
    }
    sign->setProperty(Pid::ARP_TIMING_MODE,1);
    sign->setProperty(Pid::ARP_OFFSET_MS,600.);
    QVERIFY(main->saveMidi(sheet,folder.filePath("late.mid")));
    QFile fixture(path);QVERIFY(fixture.open(QIODevice::ReadOnly));auto xml=fixture.readAll();
    xml.replace(">quarter<",">eighth<");
    xml.replace("<Rest><dots>","<Rest><durationType>eighth</durationType></Rest><Rest><dots>");
    QFile duo(folder.filePath("triplets.mscx"));QVERIFY(duo.open(QIODevice::WriteOnly));duo.write(xml);duo.close();
    auto tuple=main->readScore(duo.fileName());QVERIFY(tuple);
    main->setCurrentScoreView(main->appendScore(tuple));sequence->setScoreView(main->currentScoreView());
    QTest::qWait(180);
    if(!studio->isChecked())studio->trigger();
    QTest::qWait(280);
    view=main->currentScoreView();
    QScopedValueRollback<bool> enable(MScore::disableMouseEntry,true);
    auto cr=[&](int tick){return tuple->findCR(Fraction::fromTicks(tick),0);};
    tuple->select(toChord(cr(0))->upNote());view->setFocus();
    auto testTriplet=[&](){main->cmd(getAction("triplet"));QTest::qWait(70);};
    testTriplet();
    for (int tick : {1920,2160}) {
        auto target=cr(tick);QVERIFY(target);
        auto hit=view->toPhysical((target->isChord()?static_cast<Element*>(toChord(target)->upNote()):target)->canvasBoundingRect().center()).toPoint();
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,hit);QTest::qWait(50);
        qInfo()<<"picked"<<(tuple->inputState().cr()==target)<<hit<<"remaining duration"<<tuple->inputState().duration().ticks();
        testTriplet();
    }
    for(int tick : {0,1920,2160}) {
        QVERIFY(cr(tick)->tuplet());QCOMPARE(cr(tick)->tuplet()->ticks().ticks(),240);
    }
    QTest::keyClick(view,Qt::Key_Escape);
    main->resize(1700,1070);
    if (palette->isHidden())getAction("toggle-palette")->trigger();
    main->resizeDocks({palette},{370},Qt::Horizontal);QTest::qWait(300);
    auto headers=[&](){
        QMap<int,QQuickItem*> found;QList<QQuickItem*> pending{paletteView->rootObject()};
        while (!pending.isEmpty()) {
            auto item=pending.takeFirst();pending.append(item->childItems());
            if (QByteArray(item->metaObject()->className()).startsWith("TreePaletteHeader")&&item->isVisible())
                found.insert(qRound(item->mapToScene(QPointF()).y()),item);
        }
        return found;
    };
    auto clickGroup=[&](QQuickItem* header){
        QTest::mouseClick(paletteView,Qt::LeftButton,Qt::NoModifier,
            header->mapToScene(QPointF(10,header->height()/2)).toPoint());
        QTest::qWait(245);
    };
    main->grab().save(folder.filePath("triplets.png"));
    QVector<QImage> categories;
    for(int index=0;index<14;++index){
        const auto list=headers().values();
        QVERIFY(list.size()>index);auto head=list.at(index);
        if (!head->property("expanded").toBool())clickGroup(head);
        QVERIFY(head->property("expanded").toBool());
        const auto frame=paletteView->grabWindow();QVERIFY(!frame.isNull());
        auto now=headers().values();
        int top=qMax(0,qRound(head->mapToScene(QPointF()).y()));
        int bottom=index+1<now.size()?qRound(now[index+1]->mapToScene(QPointF()).y()):qMin(frame.height(),top+72);
        qInfo()<<"expanded"<<index<<top<<bottom<<frame.height();
        categories<<frame.copy(0,top,frame.width(),qMin(bottom,frame.height())-top);
        categories.last().save(folder.filePath(QString("group%1.png").arg(index)));
            if(index==3 && qEnvironmentVariableIsSet("KUMO_EXTRA_FRAME")){
                QTest::mouseClick(paletteView,Qt::LeftButton,Qt::NoModifier,QPoint(frame.width()-33,bottom-18));
                QTest::qWait(420);
                int count=0;
                for(auto win:QGuiApplication::allWindows())
                    if(auto quick=qobject_cast<QQuickView*>(win))if(quick->isVisible())
                        quick->grabWindow().save(folder.filePath(QString("more%1.png").arg(count++)));
                QTest::keyClick(paletteView,Qt::Key_Escape);
                return;
            }
        clickGroup(head);
    }
    int columnHeight[2]={0,0};
    for(int i=0;i<categories.size();++i) columnHeight[i/7]+=categories[i].height();
    QImage panel(2*categories.first().width(),qMax(columnHeight[0],columnHeight[1]),QImage::Format_RGB32);
    panel.fill(categories.first().pixelColor(2,2));
    { QPainter painter(&panel);int y=0;
      for(int i=0;i<categories.size();++i) {
        if(i==7)y=0;
        painter.drawImage((i/7)*categories.first().width(),y,categories[i]);y+=categories[i].height();
      }
    }
    QVERIFY(panel.save(folder.filePath("palette.png")));
    return;
}

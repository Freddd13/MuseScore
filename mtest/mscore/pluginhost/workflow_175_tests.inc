// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include "mscore/performanceeditor/spectrumchords.h"
#include "mscore/workflow/panelwindowcontrols.h"
static QString chordAudio175(const QString& path)
{
    QFile file(path);if(!file.open(QIODevice::WriteOnly))return {};
    const int rate=22050,frames=rate*16;QDataStream stream(&file);stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF",4);stream<<quint32(36+frames*2);stream.writeRawData("WAVEfmt ",8);
    stream<<quint32(16)<<quint16(1)<<quint16(1)<<quint32(rate)<<quint32(rate*2)<<quint16(2)<<quint16(16);
    stream.writeRawData("data",4);stream<<quint32(frames*2);
    const QList<QList<int>> chords{{48,55,60,64,67},{41,48,57,60,65},{43,50,55,59,62,65},{45,52,57,60,64}};
    for(int i=0;i<frames;++i){double value=0;const auto notes=chords[i/(rate*4)];const double phase=double(i%(rate*4))/rate;
        const double envelope=qMin(1.,phase*20)*qMin(1.,(4-phase)*20);
        for(int note:notes)for(int h=1;h<=6;++h)value+=std::sin(2*3.14159265358979323846*440*std::pow(2.,(note-69)/12.)*h*i/rate)/h;
        stream<<qint16(value*2200*envelope);
    }
    return path;
}
void TestPluginHost::spectrumPlaybackAndChords175()
{
    auto score=spectrumScore078();QVERIFY(score);const auto path=chordAudio175(_settings.filePath("chords175.wav"));QVERIFY(!path.isEmpty());
    auto main=Ms::mscore;showReferencePanel(true);QPointer<QmlPlugin> reference;
    for(auto window:QGuiApplication::allWindows())if(auto view=qobject_cast<QQuickView*>(window))if(auto root=qobject_cast<QmlPlugin*>(view->rootObject()))if(root->menuPath()=="Plugins.Reference Player")reference=root;
    QVERIFY(reference);const QVariant url=QUrl::fromLocalFile(path).toString();QVERIFY(QMetaObject::invokeMethod(reference,"openAudio",Q_ARG(QVariant,url)));
    QTRY_VERIFY_WITH_TIMEOUT(!referenceProject()->property("tracks").toList().isEmpty(),10000);QTest::qWait(100);showReferencePanel(false);
    main->showPerformanceEditor(true);auto editor=main->performanceEditor();
    auto tabs=editor->findChild<QTabBar*>("workflowExpressionTabs");tabs->setCurrentIndex(2);
    auto pane=editor->findChild<SpectrumPane*>("transcriptionSpectrumPane");QVERIFY(pane);
    auto clips=pane->findChild<QComboBox*>("transcriptionClips");QTRY_VERIFY(clips->count()>=1);clips->setCurrentIndex(0);
    auto display=pane->findChild<QComboBox*>("transcriptionDisplay");display->setCurrentIndex(0);
    auto canvas=pane->findChild<QWidget*>("transcriptionSpectrumCanvas");auto media=referenceProject();QVERIFY(canvas&&media);
    media->setProperty("volume",0.);auto cleanup=qScopeGuard([&]{QMetaObject::invokeMethod(media,"stop");if(pane->property("kumoDetachedArea").toBool())floatAreaTest175("transcriptionSpectrumPane")->trigger();tabs->setCurrentIndex(0);});
    QTest::qWait(300);auto play=pane->findChild<QToolButton*>("transcriptionPlay");QVERIFY(play);
    QTRY_VERIFY_WITH_TIMEOUT(play->isEnabled(),10000);play->click();QTRY_VERIFY_WITH_TIMEOUT(media->property("playing").toBool(),10000);
    tabs->setCurrentIndex(0);QTest::qWait(100);QVERIFY(media->property("playing").toBool());tabs->setCurrentIndex(2);
    display->setCurrentIndex(1);floatAreaTest175("transcriptionSpectrumPane")->trigger();
    QTRY_VERIFY(pane->property("kumoDetachedArea").toBool());QCOMPARE(display->currentIndex(),0);
    auto dock=main->findChild<QDockWidget*>("kumoEditorArea/transcriptionSpectrumPane");QVERIFY(dock);dock->resize(950,720);
    auto fullscreen=installPanelWindowControls(dock)->fullscreenAction();fullscreen->setChecked(true);QTest::qWait(80);fullscreen->setChecked(false);
    QVERIFY(media->property("playing").toBool());floatAreaTest175("transcriptionSpectrumPane")->trigger();QTRY_VERIFY(!pane->property("kumoDetachedArea").toBool());QCOMPARE(display->currentIndex(),1);QVERIFY(media->property("playing").toBool());
    display->setCurrentIndex(0);QMetaObject::invokeMethod(media,"stop");
    auto noteCanvas=editor->findChild<QWidget*>("performanceNoteCanvas");QVERIFY(noteCanvas);const int x=noteCanvas->width()/3;
    QTest::mouseClick(noteCanvas,Qt::LeftButton,{},QPoint(x,noteCanvas->height()/2));QTest::qWait(50);
    const int tick=score->playPos().ticks();QVERIFY(tick>0);
    QVERIFY(qAbs(pane->viewInfo().value("sourcePosition").toDouble()-score->tempomap()->tick2time(tick)*1000.)<30);
    floatAreaTest175("transcriptionSpectrumPane")->trigger();dock->resize(950,780);
    auto options=pane->findChild<QToolButton*>("spectrumDisplaySettings");auto scroll=pane->findChild<QScrollArea*>("spectrumOptionsScroll");if(!scroll->isVisible())options->click();
    auto settingsTabs=pane->findChild<QTabWidget*>("spectrumOptionsTabs");auto chords=pane->findChild<SpectrumChordControls*>();QVERIFY(chords);
    for(int i=0;i<settingsTabs->count();++i)if(settingsTabs->widget(i)->isAncestorOf(chords)||settingsTabs->widget(i)==chords)settingsTabs->setCurrentIndex(i);
    auto identify=chords->findChild<QToolButton*>("spectrumChordAnalyse");auto cancel=chords->findChild<QToolButton*>("spectrumChordCancel");auto list=chords->findChild<QTreeWidget*>("spectrumChordResults");QVERIFY(identify&&cancel&&list);
    identify->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isVisible(),30000);QVERIFY2(list->topLevelItemCount()>=4,qPrintable(chords->findChild<QLabel*>("spectrumChordStatus")->text()));
    const auto items=chords->result().value("items").toList();QStringList middle;
    for(double at:{2000.,6000.,10000.,14000.})for(const auto& v:items){const auto c=v.toMap();if(c.value("from").toDouble()<=at&&c.value("until").toDouble()>at)middle.append(c.value("label").toString());}
    qInfo()<<"Known chord centres C F G7 Am:"<<middle;QCOMPARE(middle.size(),4);QCOMPARE(middle[0],QString("C"));QCOMPARE(middle[1],QString("F"));QVERIFY(middle[2].startsWith("G"));QVERIFY(middle[3].startsWith("A"));
    list->setCurrentItem(list->topLevelItem(0));auto name=chords->findChild<QLineEdit*>("spectrumChordName");name->setText("C/E");chords->findChild<QToolButton*>("spectrumChordRename")->click();QCOMPARE(list->topLevelItem(0)->text(1),QString("C/E"));
    const int count=list->topLevelItemCount();chords->findChild<QToolButton*>("spectrumChordDelete")->click();QCOMPARE(list->topLevelItemCount(),count-1);chords->findChild<QToolButton*>("spectrumChordUndo")->click();QCOMPARE(list->topLevelItemCount(),count);
    const auto out=qEnvironmentVariable("HARMONY_TEST_ARTIFACTS");pane->findChild<QSplitter*>("spectrumWorkspaceSplitter")->setSizes({370,360});QTest::qWait(100);QVERIFY(dock->grab().save(out+"/spectrum-chords175.png"));
    const auto record=chords->result();const auto saved=_settings.filePath("spectrum175.mscz");QVERIFY(main->saveAs(score,false,saved,"mscz"));
    auto reopened=main->readScore(saved);QVERIFY(reopened);main->setCurrentScoreView(main->appendScore(reopened));QTest::qWait(500);
    QTRY_COMPARE_WITH_TIMEOUT(chords->result(),record,3000);
}
void TestPluginHost::instrumentCalibration175()
{
    auto main=Ms::mscore;std::unique_ptr<MasterSynthesizer> synth(synthesizerFactory());synth->setSampleRate(44100);synth->init();
    QVERIFY(synth->synthesizer("Fluid")->loadSoundFonts({qEnvironmentVariable("P0_TEST_SOUNDFONT")}));
    QScopedValueRollback<MasterSynthesizer*> current(Ms::synti,synth.get());QScopedValueRollback<bool> sequencing(noSeq,false);QVERIFY(!Ms::seq);
    auto sequence=new Seq;Ms::seq=sequence;std::unique_ptr<Seq,std::function<void(Seq*)>> sequenceGuard(sequence,[](Seq* s){s->stopWait();s->synchronizeStoppedGui();s->waitForStoppedRendering();s->setScoreView(nullptr);delete s;Ms::seq=nullptr;});
    auto driver=new PalettePlaybackDriver093(sequence);sequence->setDriver(driver);sequence->setMasterSynthesizer(synth.get());QVERIFY(sequence->init());
    auto score=performanceScore123(_settings.filePath("probe175.mscx"),2);QVERIFY(score);main->setCurrentScoreView(main->appendScore(score));synth->setGain(.6f);
    auto channel=score->midiMapping(0)->articulation();const int id=channel->channel();channel->setVolume(100);
    QWidget window;window.resize(410,520);auto layout=new QVBoxLayout(&window);auto calibration=new AudioCalibrationPanel(&window,qEnvironmentVariable("KUMO_TEST_CALIBRATION_PROGRAM"));layout->addWidget(calibration);calibration->setInstrument(id,"钢琴");window.show();
    calibration->findChild<QToolButton*>("audioCalibrationToggle")->setChecked(true);auto scope=calibration->findChild<QComboBox*>("audioCalibrationScope");QCOMPARE(scope->currentData().toString(),QString("instrument"));
    auto measure=calibration->findChild<QToolButton*>("audioCalibrationMeasure");auto cancel=calibration->findChild<QToolButton*>("audioCalibrationCancel");auto apply=calibration->findChild<QToolButton*>("audioCalibrationApply");
    measure->click();QTRY_VERIFY_WITH_TIMEOUT(!cancel->isVisible(),90000);const auto key=QString("audioCalibration/instrument/%1").arg(id);const auto result=DocumentSettings(score).value(key).toMap();
    QVERIFY2(result.contains("chosenVolume"),qPrintable(calibration->findChild<QLabel*>("audioCalibrationStatus")->text()));QVERIFY(result.value("chosenPeak").toDouble()<=std::pow(10.,-6./20)*1.001);QVERIFY(result.value("chosenVolume").toInt()>0);
    QVERIFY(result.value("curve").toList().size()>=3);qInfo()<<"Instrument current volume/peak:"<<result.value("measuredVolume")<<result.value("peakDb")<<"proposed volume/peak:"<<result.value("chosenVolume")<<result.value("chosenPeak");
    if(apply->isEnabled()){apply->click();QCOMPARE(int(channel->volume()),result.value("chosenVolume").toInt());getAction("undo")->trigger();QCOMPARE(int(channel->volume()),100);getAction("redo")->trigger();}
    auto slider=calibration->findChild<QSlider*>("instrumentVolumeSlider");QVERIFY(slider);QCOMPARE(slider->value(),int(channel->volume()));
    const auto saved=_settings.filePath("probe175.mscz");QVERIFY(main->saveAs(score,false,saved,"mscz"));auto reopened=main->readScore(saved);QVERIFY(reopened);QCOMPARE(int(reopened->midiMapping(0)->articulation()->volume()),int(channel->volume()));
    main->setCurrentScoreView(main->appendScore(reopened));QTest::qWait(100);calibration->setInstrument(id,"钢琴");QCOMPARE(scope->currentData().toString(),QString("instrument"));QVERIFY(calibration->findChild<QLabel*>("audioCalibrationStatus")->text().contains("建议"));
    SynthControl synthWindow(main);synthWindow.setScore(reopened);synthWindow.resize(600,460);synthWindow.move(70,60);synthWindow.show();QTest::qWait(50);
    const auto geometry=synthWindow.saveGeometry();const auto secondSaved=_settings.filePath("probe175-with-window.mscz");QVERIFY(main->saveAs(reopened,false,secondSaved,"mscz"));
    auto finalScore=main->readScore(secondSaved);QVERIFY(finalScore);QCOMPARE(DocumentSettings(finalScore).value("synthControl/geometry").toByteArray(),geometry);
    delete finalScore;synthWindow.hide();
    QVERIFY(window.grab().save(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS")+"/instrument-calibration175.png"));
    showVstPanel(reopened->midiMapping(0)->articulation());auto source=main->findChild<QDockWidget*>("kumoVstPanel");QVERIFY(source);
    std::unique_ptr<QDockWidget> sourceGuard(source);source->setFloating(true);source->resize(440,850);source->show();QTest::qWait(100);
    auto sourceCalibration=source->findChild<AudioCalibrationPanel*>();QVERIFY(sourceCalibration);sourceCalibration->findChild<QToolButton*>("audioCalibrationToggle")->setChecked(true);
    QTest::qWait(100);QVERIFY(source->grab().save(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS")+"/source-panel175.png"));
}

// SPDX-License-Identifier: GPL-2.0-or-later
#include "mscore/workflow/referencebus.h"

// The second pass has a tempo change *between* two recording anchors.
// One take plays through. The other track changes recordings at the bar line.
void TestPluginHost::studioTiming180()
{
    const auto demo=qEnvironmentVariable("KUMO_PIANO_STUDY");
    if (demo.isEmpty()) QSKIP("Use Tide-A-B from the portable distribution");
    auto main=Ms::mscore;
    auto score=main->readScore(demo); QVERIFY(score);
    main->setCurrentScoreView(main->appendScore(score));
    const int bar=DIVISION*4, turn=bar+DIVISION*2, end=bar*2;
    auto segment=score->tick2segment(Fraction::fromTicks(bar),false,SegmentType::ChordRest);
    QVERIFY(segment);
    auto tempo=new TempoText(score);
    tempo->setParent(segment);
    tempo->setTrack(0);
    tempo->setTempo(84./60);
    tempo->setXmlText("<sym>metNoteQuarterUp</sym> = 84");
    score->startCmd();
    score->undoAddElement(tempo);
    score->endCmd();
    main->endCmd();
    score->setExpandRepeats(true);
    PluginAPI::Score wrapped(score);
    PluginAPI::ScoreObserver observer;
    observer.setScore(&wrapped);
    auto clip=[](int start,int end,double a,double b)->QVariantMap {
        return {{"start",start},{"end",end},{"from",a},{"until",b},{"occurrence",2}};
    };
    auto leader=clip(0,end,1000,5600);
    leader["anchors"]=QVariantList{QVariantMap{{"tick",turn},{"ms",4000}}};
    const QVariantList tracks{
        QVariantMap{{"id","leader"},{"associations",QVariantList{leader}}},
        QVariantMap{{"id","inner"},{"associations",QVariantList{
            clip(0,bar,2000,4000),clip(bar,turn,5050,6050),clip(turn,end,6050,7650)}}}};
    QVariantMap request{{"revision",observer.analysisRevision()},{"start",0},{"end",end},
                       {"occurrence",2},{"tracks",tracks},{"leader",leader},
                       {"mode",2},{"speed",.85}};
    const int pass=score->lastMeasure()->endTick().ticks();
    for (int start : {0,3*DIVISION+37}) {
        request["start"]=start;
        const auto plan=observer.referencePlan(request);
        QVERIFY2(!plan.contains("error"),qPrintable(plan["error"].toString()));
        QCOMPARE(plan["startUtick"].toInt(),pass+start);
        const auto pieces=plan["clips"].toList().at(1).toMap()["pieces"].toList();
        QVERIFY(pieces.size()>=2);
        const double offset=start*500./DIVISION;
        const double edge=(2000.-offset)/.85;
        QVERIFY(qAbs(pieces[1].toMap()["at"].toDouble()-edge)<.01);
        QVector<QPair<double,double>> clock;
        for (const auto& v:plan["clock"].toList()) {
            auto point=v.toMap();
            clock.append({point["score"].toDouble(),point["output"].toDouble()});
        }
        setReferenceClock(clock);
        auto release=qScopeGuard([]{setReferenceClock({});});
        const double origin=score->utick2utime(pass+start);
        for (int t:{bar,bar+DIVISION,turn,turn+DIVISION,end}) {
            const double at=t<=turn?t*500./DIVISION:3000+(t-turn)*800./DIVISION;
            const double expected=origin+(at-offset)/850.;
            const double normal=score->utick2utime(pass+t);
            const double error=(referenceOutputTime(normal)-expected)*1000.;
            qInfo()<<"Pass 2, tick"<<t<<"from"<<start<<"offset (ms)"<<error;
            QVERIFY(qAbs(error)<.01);
            QVERIFY(qAbs(referenceScoreTime(expected)-normal)<.00001);
        }
    }
}

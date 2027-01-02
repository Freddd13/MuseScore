// Copyright (C) 2027 Freddd13 and contributors; GPL-2.0-or-later.
// Capture what Qt actually submitted during the drag. QWidget::grab() would
// first repaint the score and conceal any stale strips in the backing store.
if (qEnvironmentVariableIsSet("KUMO_PAN_CHECK")) {
    QDir output(qEnvironmentVariable("HARMONY_TEST_ARTIFACTS"));
    auto sheet = main->readScore(qEnvironmentVariable("KUMO_PIANO_STUDY"));
    QVERIFY(sheet);
    main->setCurrentScoreView(main->appendScore(sheet));
    auto view = main->currentScoreView();
    sequence->setScoreView(view);
    const bool dense = qEnvironmentVariableIsSet("KUMO_DENSE_PAN");
    if (dense) {
        QSettings().setValue("workflow/reference/scoreControls", true);
        QSettings().setValue("workflow/reference/scoreRangeDisplay", "always");
        main->resize(1920, 1080);
        showReferencePanel(true);
        QTRY_VERIFY(!view->findChildren<QToolButton*>(QRegularExpression("^referenceScoreClip/")).isEmpty());
    }
    else
        main->resize(1366, 852);
    QTest::qWait(350);
    view->setLogicalZoom(ZoomIndex::ZOOM_FREE, 1.35);
    view->setOffset(16, -35);
    view->update();
    QTest::qWait(280);
    auto store = view->backingStore();
    QVERIFY(store && store->paintDevice());
    QCOMPARE(int(store->paintDevice()->devType()), int(QInternal::Image));
    auto frame = [&]() {
        auto image = static_cast<const QImage*>(store->paintDevice());
        const qreal ratio = image->devicePixelRatio();
        const QPoint origin = store->window()->mapFromGlobal(view->mapToGlobal(QPoint()));
        return image->copy(QRect(origin * ratio, view->size() * ratio)).convertToFormat(QImage::Format_RGB32);
    };
    auto flush = [] { QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest); };
    auto move = [&](QPoint pt) {
        QMouseEvent drag(QEvent::MouseMove, QPointF(pt), QPointF(view->mapToGlobal(pt)),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(view, &drag);
        flush();
    };
    class FrameCounter : public QObject {
    public:
        ScoreView* canvas = nullptr;
        QPointF last;
        int moved = 0, partial = 0;
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type() == QEvent::Paint && last != canvas->toPhysical(QPointF())) {
                last = canvas->toPhysical(QPointF());
                ++moved;
                if (static_cast<QPaintEvent*>(event)->region() != QRegion(canvas->rect()))
                    ++partial;
            }
            return false;
        }
    } painted;
    painted.canvas = view;
    view->installEventFilter(&painted);
    qInfo() << "PAN surface" << view->size() << "reference buttons"
            << view->findChildren<QToolButton*>(QRegularExpression("^referenceScoreClip/")).size();
    const QPoint start(27, 34);
    auto origin = view->toPhysical(QPointF());
    frame().save(output.filePath("start.png"));
    QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, start);
    move(start+QPoint(7, 5));
    move(start+QPoint(12, 8));
    QTest::qWait(70);
    int mismatches = 0;
    int i = 0;
    for (QPoint offset : {QPoint(112, 8), QPoint(112, 77), QPoint(-94, -62),
                          QPoint(-94, -185), QPoint(17, -66), QPoint(3, 3)}) {
        auto anchor = view->toPhysical(QPointF());
        const int before = painted.moved;
        move(start+offset);
        QElapsedTimer wait;
        wait.start();
        while (before == painted.moved && wait.elapsed() < 200) {
            QCoreApplication::processEvents();
            flush();
            if (before == painted.moved)
                QTest::qSleep(1);
        }
        QVERIFY(painted.moved > before);
        const auto dragged = frame();
        QTest::qWait(82);
        view->update();
        flush();
        const auto settled = frame();
        QCOMPARE(dragged.size(), settled.size());
        int diff = 0;
        QRect bounds;
        int worst = 0;
        for (int y = 0; y < settled.height(); ++y) {
            auto src = reinterpret_cast<const QRgb*>(dragged.constScanLine(y));
            auto dst = reinterpret_cast<const QRgb*>(settled.constScanLine(y));
            int row = 0;
            for (int x = 0; x < settled.width(); ++x) {
                if (qMax(qAbs(qRed(src[x])-qRed(dst[x])), qMax(qAbs(qGreen(src[x])-qGreen(dst[x])),
                    qAbs(qBlue(src[x])-qBlue(dst[x])))) <= 32)
                    continue;
                ++diff; ++row;
                bounds |= QRect(x,y,1,1);
            }
            worst = qMax(worst,row);
        }
        qInfo() << "PAN step" << i << view->toPhysical(QPointF())-anchor << "diff" << diff << bounds << "widest" << worst;
        dragged.save(output.filePath(QString("drag%1.png").arg(i)));
        settled.save(output.filePath(QString("full%1.png").arg(i)));
        mismatches += diff;
        ++i;
    }
    // Deliver a burst of horizontal and vertical moves through the real
    // event loop. The last position must survive release before the next tick.
    painted.moved = painted.partial = 0;
    QTimer input;
    input.setTimerType(Qt::PreciseTimer);
    QEventLoop run;
    QElapsedTimer elapsed;
    int samples = 0;
    QPoint last;
    QObject::connect(&input, &QTimer::timeout, &run, [&] {
        if (dense && elapsed.elapsed() < 3 * samples)
            return;
        const int step = samples % 80;
        const int x = step < 40 ? step : 80-step;
        last = start + QPoint(3*x, -2*x);
        move(last);
        ++samples;
        if (elapsed.elapsed() >= 950) run.quit();
    });
    elapsed.start();
    input.start(dense ? 0 : 2);
    run.exec();
    input.stop();
    qInfo() << "PAN burst ms" << elapsed.elapsed() << "events" << samples << "distinct frames"
            << painted.moved << "partial" << painted.partial << "DPR" << view->devicePixelRatioF();
    QVERIFY(painted.moved > 2);
    QCOMPARE(painted.partial, 0);
    last = start + QPoint(31, 19);
    move(last);
    QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, last);
    flush();
    QCOMPARE(view->toPhysical(QPointF()),origin+QPointF(last-start));
    QTest::qWait(90);
    QCOMPARE(view->toPhysical(QPointF()),origin+QPointF(last-start));
    view->removeEventFilter(&painted);
    frame().save(output.filePath("release.png"));
    if (dense)
        showReferencePanel(false);
    main->hide();
    QCoreApplication::processEvents();
    QCOMPARE(mismatches,0);
    return;
}

// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QEvent>
#include <QGuiApplication>
#include <QMainWindow>
#include <QKeyEvent>
#include <QPointer>
#include <QScreen>
#include <QRegion>
#include <QVector>
#include <QSignalBlocker>
#include <QStyle>
#include <QTimer>
#include <QToolBar>
#include <QVariantMap>
#include <functional>

namespace Ms {

// A restored window may straddle two displays or sit in the gap between
// monitors of unequal height. Keep the user's placement wherever it fits.
inline QRect restoredPanelFrame(const QRect& frame, const QVector<QRect>& available,
                                const QRect& fallback)
{
    if (!frame.isValid()) return frame;
    QRegion missing(frame);
    QRect target = fallback;
    qint64 largest = 0;
    for (const auto& screen : available) {
        missing -= screen;
        const QRect visible = frame.intersected(screen);
        const qint64 overlap = qint64(visible.width()) * visible.height();
        if (overlap > largest || (overlap && overlap == largest && screen.contains(frame.center()))) {
            largest = overlap;
            target = screen;
        }
    }
    if (missing.isEmpty() || !target.isValid()) return frame;
    const QRect bounds = target.adjusted(6, 6, -6, -6);
    if (!bounds.isValid()) return frame;
    QRect placed(frame.topLeft(), frame.size().boundedTo(bounds.size()));
    placed.moveLeft(qBound(bounds.left(), frame.left(), bounds.right()-placed.width()+1));
    placed.moveTop(qBound(bounds.top(), frame.top(), bounds.bottom()-placed.height()+1));
    return placed;
}

// QMainWindow holds the dock layout. The strip keeps an entry for each tool
// that the user minimized and can stop its own playback while it is hidden.
class PanelWindowControls final : public QObject {
    QPointer<QDockWidget> _dock;
    QPointer<QToolBar> _strip;
    QByteArray _geometry;
    QByteArray _minimizedGeometry;
    QSize _dockedSize;
    QSize _minimizedSize;
    bool _wasFloating = false, _fitting = false;
    QAction* _fullscreen;
    QAction* _escape;
    QAction* _minimize;
    QAction* _restore;
    QAction* _stop;
    QTimer _transportTimer;
    std::function<bool()> _playing;
    std::function<void()> _stopPlayback;

    void clearMinimized()
    {
        _transportTimer.stop();
        if (_strip) {
            _strip->removeAction(_restore);
            _strip->removeAction(_stop);
            _strip->setVisible(!_strip->actions().isEmpty());
            _strip.clear();
        }
    }
    void restoreMinimizedLayout()
    {
        _dock->setProperty("kumoPanelMinimized", false);
        clearMinimized();
        if (_dock->isFloating()) {
            if (!_minimizedGeometry.isEmpty())
                _dock->restoreGeometry(_minimizedGeometry);
            return;
        }
        if (auto main = qobject_cast<QMainWindow*>(_dock->parentWidget())) {
            const auto area = main->dockWidgetArea(_dock);
            const bool side = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea;
            main->resizeDocks({_dock.data()}, {side ? _minimizedSize.width() : _minimizedSize.height()},
                              side ? Qt::Horizontal : Qt::Vertical);
        }
    }
    void minimize()
    {
        auto main = _dock ? qobject_cast<QMainWindow*>(_dock->parentWidget()) : nullptr;
        if (!main || _dock->isHidden())
            return;
        _fullscreen->setChecked(false);
        _minimizedGeometry = _dock->isFloating() ? _dock->saveGeometry() : QByteArray();
        _minimizedSize = _dock->size();
        _dock->setProperty("kumoPanelMinimized", true);
        _dock->hide();
        const auto name = QStringLiteral("kumoMinimizedPanels");
        _strip = main->findChild<QToolBar*>(name, Qt::FindDirectChildrenOnly);
        if (!_strip) {
            _strip = new QToolBar(tr("已最小化的工具"), main);
            _strip->setObjectName(name);
            _strip->setAllowedAreas(Qt::BottomToolBarArea);
            _strip->setMovable(false);
            _strip->setFloatable(false);
            _strip->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            _strip->toggleViewAction()->setVisible(false);
            main->addToolBar(Qt::BottomToolBarArea, _strip);
        }
        _restore->setText(_dock->windowTitle());
        _restore->setToolTip(tr("恢复%1").arg(_dock->windowTitle()));
        _stop->setToolTip(tr("停止%1的播放").arg(_dock->windowTitle()));
        _strip->addAction(_restore);
        _strip->addAction(_stop);
        if (_playing)
            _transportTimer.start();
        updateTransport();
        _strip->show();
    }
    void updateTransport() { _stop->setVisible(_playing && _playing()); }


    void fullscreen(bool enabled)
    {
        if (!_dock)
            return;
        _dock->setProperty("kumoWindowTransition", true);
        _dock->setProperty("kumoPanelFullScreen", enabled);
        if (enabled) {
            _wasFloating = _dock->isFloating();
            _geometry = _dock->saveGeometry();
            _dockedSize = _dock->size();
            _dock->setFloating(true);
            _dock->showFullScreen();
            _dock->raise();
            _dock->activateWindow();
        } else {
            _dock->showNormal();
            if (!_wasFloating) {
                _dock->setFloating(false);
                if (auto main = qobject_cast<QMainWindow*>(_dock->parentWidget())) {
                    const auto area = main->dockWidgetArea(_dock);
                    const bool side = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea;
                    main->resizeDocks({_dock.data()}, {side ? _dockedSize.width() : _dockedSize.height()},
                                      side ? Qt::Horizontal : Qt::Vertical);
                }
            } else if (!_geometry.isEmpty())
                _dock->restoreGeometry(_geometry);
            fitOnScreen();
        }
        _fullscreen->setText(enabled ? tr("退出面板全屏") : tr("面板全屏"));
        _fullscreen->setIcon(_dock->style()->standardIcon(
            enabled ? QStyle::SP_TitleBarNormalButton : QStyle::SP_TitleBarMaxButton));
        _escape->setEnabled(enabled);
        QTimer::singleShot(0, this, [this] {
            if (_dock)
                _dock->setProperty("kumoWindowTransition", false);
        });
    }
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == _dock && (event->type() == QEvent::Show ||
                                event->type() == QEvent::ScreenChangeInternal)) {
            if (event->type() == QEvent::Show && _strip)
                restoreMinimizedLayout();
            QTimer::singleShot(0, this, [this] { fitOnScreen(); });
        }
        if (watched == _dock && event->type() == QEvent::Close) {
            _dock->setProperty("kumoPanelMinimized", false);
            clearMinimized();
            if (_fullscreen->isChecked())
                _fullscreen->setChecked(false);
            _dock->setProperty("kumoWindowTransition", false);
        }
        if (watched == _dock && event->type() == QEvent::KeyPress && _fullscreen->isChecked()) {
            auto key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape && key->modifiers() == Qt::NoModifier) {
                _fullscreen->setChecked(false);
                key->accept();
                return true;
            }
        }
        return QObject::eventFilter(watched, event);
    }

public:
    explicit PanelWindowControls(QDockWidget* dock) : QObject(dock), _dock(dock)
    {
        setObjectName("kumoPanelWindowControls");
        _fullscreen = new QAction(tr("面板全屏"), this);
        _fullscreen->setObjectName("kumoPanelFullscreen");
        _fullscreen->setCheckable(true);
        _fullscreen->setShortcut(QKeySequence("Ctrl+Shift+F11"));
        _fullscreen->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        _fullscreen->setIcon(dock->style()->standardIcon(QStyle::SP_TitleBarMaxButton));
        _fullscreen->setToolTip(tr("此面板单独全屏；再次点击或按 Esc 返回原位置。Ctrl+Shift+F11"));
        dock->addAction(_fullscreen);
        connect(_fullscreen, &QAction::toggled, this, [this](bool enabled) { fullscreen(enabled); });
        _escape = new QAction(this);
        _escape->setShortcut(QKeySequence(Qt::Key_Escape));
        _escape->setShortcutContext(Qt::WindowShortcut);
        _escape->setEnabled(false);
        dock->addAction(_escape);
        connect(_escape, &QAction::triggered, this, [this] { _fullscreen->setChecked(false); });
        _minimize = new QAction(dock->style()->standardIcon(QStyle::SP_TitleBarMinButton), tr("最小化面板"), this);
        _minimize->setObjectName("kumoPanelMinimize");
        _minimize->setToolTip(tr("把面板收到工作区底部，点击名称恢复。"));
        dock->addAction(_minimize);
        connect(_minimize, &QAction::triggered, this, [this] { minimize(); });
        _restore = new QAction(dock->style()->standardIcon(QStyle::SP_TitleBarNormalButton), QString(), this);
        _restore->setObjectName("kumoRestorePanel");
        connect(_restore, &QAction::triggered, this, [this] {
            if (!_dock)
                return;
            _dock->show();
            _dock->raise();
            if (_dock->isFloating())
                _dock->activateWindow();
        });
        _stop = new QAction(dock->style()->standardIcon(QStyle::SP_MediaStop), tr("停止"), this);
        _stop->setObjectName("kumoStopMinimizedPanel");
        _stop->setVisible(false);
        connect(_stop, &QAction::triggered, this, [this] {
            if (_stopPlayback)
                _stopPlayback();
            updateTransport();
        });
        _transportTimer.setInterval(200);
        connect(&_transportTimer, &QTimer::timeout, this, [this] { updateTransport(); });
        dock->installEventFilter(this);
        connect(qApp, &QGuiApplication::screenRemoved, this, [this] {
            QTimer::singleShot(0, this, [this] { fitOnScreen(); });
        });
        connect(dock, &QDockWidget::topLevelChanged, this, [this] {
            QTimer::singleShot(0, this, [this] { fitOnScreen(); });
        });
    }
    ~PanelWindowControls() override { clearMinimized(); }
    QAction* fullscreenAction() const { return _fullscreen; }
    QAction* minimizeAction() const { return _minimize; }
    QVariantMap documentState() const {
        if (!_dock) return {};
        return {{"fullscreen",_fullscreen->isChecked()},
                {"minimized",_dock->property("kumoPanelMinimized").toBool()},
                {"baseFloating",_wasFloating},{"baseGeometry",_geometry},{"baseSize",_dockedSize},
                {"minimizedGeometry",_minimizedGeometry},{"minimizedSize",_minimizedSize},
                {"features",int(_dock->features())},{"allowedAreas",int(_dock->allowedAreas())}};
    }
    void clearDocumentState() {
        _fullscreen->setChecked(false);
        if (_dock) _dock->setProperty("kumoPanelMinimized",false);
        clearMinimized();
    }
    void restoreDocumentState(const QVariantMap& state) {
        if (!_dock || state.isEmpty()) return;
        _dock->setFeatures(QDockWidget::DockWidgetFeatures(state.value("features",int(_dock->features())).toInt()));
        _dock->setAllowedAreas(Qt::DockWidgetAreas(state.value("allowedAreas",int(_dock->allowedAreas())).toInt()));
        if (state.value("fullscreen").toBool()) {
            const bool floating=state.value("baseFloating").toBool();
            _dock->setFloating(floating);
            if (floating) _dock->restoreGeometry(state.value("baseGeometry").toByteArray());
            _fullscreen->setChecked(true);
            _wasFloating=floating;_geometry=state.value("baseGeometry").toByteArray();_dockedSize=state.value("baseSize").toSize();
        } else if (state.value("minimized").toBool()) {
            _dock->show();minimize();
            _minimizedGeometry=state.value("minimizedGeometry").toByteArray();
            _minimizedSize=state.value("minimizedSize").toSize();
        }
    }
    void setTransport(std::function<bool()> playing, std::function<void()> stop)
    {
        _playing = std::move(playing);
        _stopPlayback = std::move(stop);
        if (_strip) {
            if (_playing)
                _transportTimer.start();
            else
                _transportTimer.stop();
            updateTransport();
        }
    }
    void fitOnScreen()
    {
        if (!_dock || !_dock->isFloating() || !_dock->isVisible() ||
            _dock->isFullScreen() || _dock->isMaximized() || _fitting ||
            QApplication::mouseButtons() != Qt::NoButton)
            return;
        auto fallback = _dock->parentWidget() ? _dock->parentWidget()->screen() : QGuiApplication::primaryScreen();
        QVector<QRect> displays;
        for (const auto screen : QGuiApplication::screens())
            displays.append(screen->availableGeometry());
        const auto frame = _dock->frameGeometry();
        const auto placed = restoredPanelFrame(frame, displays, fallback ? fallback->availableGeometry() : QRect());
        if (placed == frame) return;
        _fitting = true;
        const auto border = frame.size() - _dock->size();
        if (placed.size() != frame.size())
            _dock->resize(placed.size() - border);
        _dock->move(placed.topLeft());
        _fitting = false;
    }
};
inline PanelWindowControls* installPanelWindowControls(QDockWidget* dock)
{
    auto existing = dock->findChild<QObject*>("kumoPanelWindowControls", Qt::FindDirectChildrenOnly);
    if (existing)
        return static_cast<PanelWindowControls*>(existing);
    auto controls = new PanelWindowControls(dock);
    dock->setContextMenuPolicy(Qt::ActionsContextMenu);
    return controls;
}
} // namespace Ms

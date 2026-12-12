// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include "rhythmpane.h"
#include "../workflow/pointergesture.h"
#include "mscore/workflow/toolicons.h"
#include "../workflow/editorareas.h"
#include "../workflow/controlflowlayout.h"
#include "performanceeditor.h"
#include "mscore/musescore.h"
#include "mscore/shortcut.h"
#include "mscore/plugin/api/score.h"
#include "mscore/workflow/midiinput.h"
#include "mscore/workflow/workflowcontext.h"
#include "libmscore/measure.h"
#include "libmscore/tempo.h"
#include "importexport/midiimport/importmidi_quant.h"
#include "importexport/midiimport/importmidi_fraction.h"
#include <QComboBox>
#include <QCheckBox>
#include <QSpinBox>
#include <QToolButton>
#include <QPushButton>
#include <QLabel>
#include <QTableWidget>
#include <QStyledItemDelegate>
#include <QHeaderView>
#include <QGridLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QTabBar>
#include <QFileDialog>
#include <QFileInfo>
#include <QDockWidget>
#include <QLayout>
#include <QScreen>
#include <QWindow>
#include <QFutureWatcher>
#include <QRegularExpression>
#include "mscore/workflow/documentsettings.h"
#include <QSignalBlocker>
#include <QPainter>
#include <QMouseEvent>
#include <QToolTip>
#include <QUrl>
#include <QSet>
#include <QUndoStack>
#include <QUndoCommand>
#include <QKeyEvent>
#include "mscore/workflow/playbackpreview.h"
#include <algorithm>
#include <QtConcurrent>
#include <cmath>
#include <functional>
#include <limits>

namespace Ms {
namespace {
QString module(const QString &name, QString source) {
    source.remove(QRegularExpression("^\\.(pragma|import).*?$", QRegularExpression::MultilineOption));
    auto matches =
        QRegularExpression("^(?:function|var)\\s+([A-Za-z_$][\\w$]*)", QRegularExpression::MultilineOption)
            .globalMatch(source);
    QStringList names;
    while (matches.hasNext()) {
        auto n = matches.next().captured(1);
        names.append(n + ":" + n);
    }
    return "var " + name + "=(function(){\n" + source + "\nreturn {" + names.join(',') + "};})();\n";
}
QString pitchName(int p) {
    return QStringList{"C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"}.at((p % 12 + 12) %
                                                                                           12) +
           QString::number(p / 12 - 1);
}
double number(QString text, bool *valid) {
    auto parts = text.split('/');
    bool a = false, b = true;
    double x = parts[0].toDouble(&a), y = 1;
    if (parts.size() == 2)
        y = parts[1].toDouble(&b);
    *valid =
        a && b && parts.size() <= 2 && std::isfinite(x) && std::isfinite(y) && y != 0 && qAbs(x / y) < 100000;
    return *valid ? x / y : 0;
}
class RhythmSourceDelegate final : public QStyledItemDelegate {
    QTableWidget* _table;
    std::function<void(int)> _confirm;
public:
    RhythmSourceDelegate(QTableWidget* table, std::function<void(int)> confirm)
        : QStyledItemDelegate(table), _table(table), _confirm(std::move(confirm)) {}
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex&) const override {
        auto combo = new QComboBox(parent);
        combo->setObjectName("rhythmSourceChoice");
        combo->setMinimumWidth(240);
        combo->addItem(tr("跳过这次敲击"), 0);
        for (const auto& value : _table->property("rhythmSourceChoices").toList()) {
            const auto choice = value.toMap();
            combo->addItem(choice["text"].toString(), choice["number"]);
        }
        auto self = const_cast<RhythmSourceDelegate*>(this);
        connect(combo, QOverload<int>::of(&QComboBox::activated), self, [self, combo] {
            combo->setProperty("rhythmSourceConfirmed", true);
            emit self->commitData(combo);
            emit self->closeEditor(combo);
        });
        QTimer::singleShot(0, combo, &QComboBox::showPopup);
        return combo;
    }
    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        auto combo = qobject_cast<QComboBox*>(editor);
        combo->setCurrentIndex(qMax(0, combo->findData(index.data(Qt::EditRole).toInt())));
    }
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override {
        auto combo = qobject_cast<QComboBox*>(editor);
        const auto value = QString::number(combo->currentData().toInt());
        const bool confirmed = combo->property("rhythmSourceConfirmed").toBool();
        combo->setProperty("rhythmSourceConfirmed", false);
        if (index.data(Qt::EditRole).toString() == value) {
            if (confirmed)
                _confirm(index.row());
        }
        else
            model->setData(index, value, Qt::EditRole);
    }
};
} // namespace
namespace {
class RhythmEdit final : public QUndoCommand {
    std::function<void(bool)> _restore;
public:
    explicit RhythmEdit(std::function<void(bool)> restore) : _restore(std::move(restore)) {}
    void undo() override { _restore(false); }
    void redo() override { _restore(true); }
};
}
class RhythmCanvas : public QWidget {
    RhythmPane *_pane;
    int _drag = -1;
    bool _tail = false, _wasManual = false, _wasApplied = false;
    QVariantList _before;
    double _press = 0;
    int _original = 0;
    QVector<QPair<QRectF, int>> _hits;
    double span() const {
        auto scope = _pane->_data["scope"].toMap();
        return qMax(480, scope["end"].toInt() - scope["start"].toInt());
    }
    double x(int tick) const { return 52 + tick / span() * qMax(1, width() - 64); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), palette().base());
        _hits.clear();
        p.setPen(palette().mid().color());
        for (int beat = 0; beat <= span() / 480.; ++beat) {
            double at = x(beat * 480);
            p.setPen(palette().mid().color());
            p.drawLine(QPointF(at, 22), QPointF(at, height()));
            p.setPen(palette().text().color());
            p.drawText(QPointF(at + 3, 16), QString::number(beat + 1));
        }
        auto groups = _pane->_draft["sourceGroups"].toList();
        int low = 108, high = 21;
        for (auto group : groups)
            for (auto n : group.toMap()["notes"].toList()) {
                int pitch = n.toMap()["pitch"].toInt();
                low = qMin(low, pitch);
                high = qMax(high, pitch);
            }
        if (low > high) {
            p.setPen(palette().text().color());
            p.drawText(rect(), Qt::AlignCenter, tr("读取音高后，在这里拖动节奏草稿"));
            return;
        }
        low -= 2;
        high += 2;
        const double step = qMax(2., double(height() - 30) / qMax(5, high - low + 1));
        QSet<int> labels;
        for (int i = 0; i < _pane->_rows.size(); ++i) {
            auto row = _pane->_rows[i].toMap();
            int source = row["sourceIndex"].toInt();
            if (source < 0 || source >= groups.size())
                continue;
            auto notes = groups[source].toMap()["notes"].toList();
            int length = row.value("effectiveDuration", row.value("duration", 120)).toInt();
            if (length <= 0)
                length = 120;
            for (auto value : notes) {
                const auto note = value.toMap();
                int pitch = note["pitch"].toInt();
                const int noteLength = row["noteDurations"].toMap().value(note["id"].toString(), length).toInt();
                double y = 26 + (high - pitch) * step;
                QRectF box(x(row["start"].toInt()), y,
                           qMax(6., x(row["start"].toInt() + noteLength) - x(row["start"].toInt())),
                           qMax(4., step - 1));
                auto color = palette().color(QPalette::Active, QPalette::Highlight);
                color.setAlpha(row["estimated"].toBool() ? 105 : 195);
                p.setBrush(color);
                const bool selected = _pane->_table->currentRow() == i;
                p.setPen(QPen(selected ? palette().text().color() : palette().highlight().color(), selected ? 2 : 1));
                p.drawRoundedRect(box, 2, 2);
                _hits.append({box, i});
                if (box.width() > 34 && box.height() >= 11) {
                    p.setPen(palette().color(QPalette::Active, QPalette::HighlightedText));
                    p.drawText(box, Qt::AlignCenter, QString::number(row["velocity"].toInt()));
                }
                p.setPen(palette().text().color());
                if (!labels.contains(pitch) && (step >= 11 || pitch == low + 2 || pitch == high - 2)) {
                    labels.insert(pitch);
                    p.drawText(QRectF(0, y - 4, 48, qMax(12., step)), Qt::AlignRight | Qt::AlignVCenter,
                               pitchName(pitch));
                }
            }
        }
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() != Qt::LeftButton || !_pane->_ready ||
            _pane->_capture.state()["recording"].toBool())
            return;
        setFocus(Qt::MouseFocusReason);
        double best = std::numeric_limits<double>::infinity();
        QRectF chosen;
        for (const auto &hit : _hits)
            if (hit.first.adjusted(-3, -3, 3, 3).contains(e->pos())) {
                const double distance =
                    qAbs(e->pos().y() - hit.first.center().y()) / qMax(2., hit.first.height()) +
                    (hit.first.contains(e->pos()) ? 0 : 2);
                if (distance < best) {
                    best = distance;
                    _drag = hit.second;
                    chosen = hit.first;
                }
            }
        if (_drag >= 0) {
            if (playbackPreviewPrepared(_pane->_score, _pane->_candidate)) stopPlaybackPreview(true);
            _before = _pane->_rows;
            _wasManual = _pane->_manualRows;
            _wasApplied = _pane->_applied;
            _tail = e->pos().x() > chosen.right() - 6;
            _press = e->pos().x();
            auto row = _pane->_rows[_drag].toMap();
            _original = _tail ? row.value("effectiveDuration", 120).toInt() : row["start"].toInt();
            _pane->_table->selectRow(_drag);
            _pane->_draftTimer.stop();
            _pane->_observer.cancelReadOnlyJob();
            _pane->_calculating = false;
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (_drag < 0)
            return;
        if (staleHoverDuringDrag(e, Qt::LeftButton)) return;
        if (!(e->buttons() & Qt::LeftButton)) {
            cancelDrag();
            return;
        }
        auto row = _pane->_rows[_drag].toMap();
        int value =
            _pane->quantize(_original + qRound((e->pos().x() - _press) / qMax(1, width() - 64) * span()));
        if (_tail) {
            row["duration"] = qMax(_pane->_grid->currentData().toInt(), value);
            row["effectiveDuration"] = row["duration"];
            row["durationEdited"] = true;
            row.remove("noteDurations");
        } else
            row["start"] = qMax(0, value);
        row["estimated"] = false;
        row["manual"] = true;
        _pane->_rows[_drag] = row;
        _pane->_manualRows = true;
        _pane->_applied = false;
        _pane->_candidate.clear();
        _pane->_apply->setEnabled(false);
        update();
        QToolTip::showText(e->globalPos(),
                           tr("第%1音 · 第%2拍 · 力度%3")
                               .arg(row["sourceIndex"].toInt() + 1)
                               .arg(1. + row["start"].toInt() / 480., 0, 'f', 2)
                               .arg(row["velocity"].toInt()),
                           this);
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (_drag >= 0 && e->button()==Qt::LeftButton) {
            _drag = -1;
            QToolTip::hideText();
            _pane->commitRows(_before, _wasManual, _wasApplied);
        }
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Escape && _drag >= 0) {
            cancelDrag();
            e->accept();
        } else if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
            _pane->operate(playbackPreviewActive(_pane->_score, true) || playbackPreviewActive(_pane->_score, false) ? "stop" : "audition");
            e->accept();
        } else QWidget::keyPressEvent(e);
    }

    bool event(QEvent* e) override {
        if (e->type()==QEvent::Hide || e->type()==QEvent::WindowDeactivate
            || e->type()==QEvent::UngrabMouse)
            cancelDrag();
        return QWidget::event(e);
    }

  public:
    bool dragging() const { return _drag >= 0; }
    void cancelDrag() {
        if (_drag < 0) return;
        _pane->_rows = _before;
        _pane->_manualRows = _wasManual;
        _pane->_applied = _wasApplied;
        _drag = -1;
        QToolTip::hideText();
        _pane->queueDraft();
    }
    explicit RhythmCanvas(RhythmPane *pane) : QWidget(pane), _pane(pane) {
        setObjectName("rhythmDraftCanvas");
        setMinimumHeight(55);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setToolTip(tr("拖音符改变起音，拖右端改变时值；上方数字是选段中的拍位。"));
    }
};

RhythmPane::RhythmPane(PerformanceEditor *editor) : QWidget(editor), _observer(this), _capture(this) {
    setObjectName("rhythmWritingPane");
    setMinimumHeight(90);
    _edits = new QUndoStack(this);
    qApp->installEventFilter(this);
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(3);
    auto top = new QHBoxLayout;
    _scopeLabel = new QLabel(tr("先选择一段有音高的乐谱"));
    _scopeLabel->setWordWrap(true);
    _scopeLabel->setMinimumWidth(0);
    top->addWidget(_scopeLabel, 1);
    auto scope = new QPushButton(tr("读取当前选段"));
    setComponentToolIcon(scope, "score");
    scope->setObjectName("rhythmReadScope");
    top->addWidget(scope);
    layout->addLayout(top);
    auto settingsHost = new QWidget;
    settingsHost->setObjectName("rhythmSettingsTools");
    auto settingsRow = new ControlFlowLayout(settingsHost);
    _tracks = new QComboBox;
    _tracks->setObjectName("rhythmVoice");
    _tracks->setMinimumContentsLength(12);
    _tracks->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    _tracks->setMinimumWidth(160);
    _tracks->setMaximumWidth(280);
    auto voiceGroup = new QWidget;
    auto voiceLayout = new QHBoxLayout(voiceGroup);
    voiceLayout->setContentsMargins(0, 0, 0, 0);
    voiceLayout->setSpacing(4);
    voiceLayout->addWidget(new QLabel(tr("谱表／声部")));
    voiceLayout->addWidget(_tracks);
    settingsRow->addWidget(voiceGroup);
    _grid = new QComboBox;
    _grid->setObjectName("rhythmGrid");
    _grid->addItem(tr("十六分音符"), 120);
    _grid->addItem(tr("八分音符"), 240);
    _grid->addItem(tr("八分三连音"), 160);
    auto gridGroup = new QWidget;
    auto gridLayout = new QHBoxLayout(gridGroup);
    gridLayout->setContentsMargins(0, 0, 0, 0);
    gridLayout->setSpacing(4);
    gridLayout->addWidget(new QLabel(tr("节奏细分")));
    gridLayout->addWidget(_grid);
    settingsRow->addWidget(gridGroup);
    _releases = new QCheckBox(tr("按松键写休止"));
    _releases->setToolTip(
        tr("开启后，松键到下一次起音之间写休止；关闭时延续到下一次起音，最后沿用该音原时值。"));
    settingsRow->addWidget(_releases);
    auto original = new QCheckBox(tr("对照原卷帘"));
    original->setObjectName("rhythmShowOriginal");
    original->setChecked(DocumentSettings().value("rhythmWriting/showOriginal", false).toBool());
    setProperty("showOriginal", original->isChecked());
    settingsRow->addWidget(original);
    connect(original, &QCheckBox::toggled, this, [this, editor](bool on) {
        setProperty("showOriginal", on);
        DocumentSettings().setValue("rhythmWriting/showOriginal", on);
        if (isVisible())
            if (auto notes = editor->findChild<QWidget *>("performanceNotesArea"))
                notes->setVisible(on);
    });
    layout->addWidget(settingsHost);
    auto recordingHost = new QWidget;
    recordingHost->setObjectName("rhythmRecordingTools");
    auto recording = new ControlFlowLayout(recordingHost);
    _record = new QToolButton;
    _record->setText(tr("录制"));
    _record->setObjectName("rhythmRecord");
    setComponentToolIcon(_record, "record");
    recording->addWidget(_record);
    auto midiInput = new QToolButton;
    midiInput->setObjectName("rhythmMidiInput");
    midiInput->setDefaultAction(getAction("midi-on"));
    midiInput->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    recording->addWidget(midiInput);
    auto devices = new QPushButton(tr("MIDI设备…"));
    setComponentToolIcon(devices, "settings");
    devices->setObjectName("rhythmMidiDevices");
    connect(devices, &QPushButton::clicked, this, [] { getAction("pref")->trigger(); });
    recording->addWidget(devices);
    _endMode = new QComboBox;
    _endMode->addItem(tr("手动停止"), "manual");
    _endMode->addItem(tr("弹完音序后停止"), "passage");
    _endMode->addItem(tr("按秒数停止"), "duration");
    recording->addWidget(_endMode);
    _duration = new QSpinBox;
    _duration->setRange(1, 3600);
    _duration->setValue(30);
    _duration->setSuffix(tr("秒"));
    _duration->setVisible(false);
    recording->addWidget(_duration);
    auto import = new QPushButton(tr("导入节奏MIDI"));
    setComponentToolIcon(import, "open");
    import->setObjectName("rhythmImportMidi");
    recording->addWidget(import);
    auto restore = new QPushButton(tr("重用上次录音"));
    setComponentToolIcon(restore, "reset");
    restore->setObjectName("rhythmRestoreRecording");
    recording->addWidget(restore);
    layout->addWidget(recordingHost);
    auto split = new QSplitter(Qt::Vertical);
    _canvas = new RhythmCanvas(this);
    split->addWidget(_canvas);
    _table = new QTableWidget;
    _table->setObjectName("rhythmDraftTable");
    _table->setColumnCount(6);
    _table->setHorizontalHeaderLabels(
        {tr("音序"), tr("音高"), tr("起音（四分拍）"), tr("时值（四分拍）"), tr("力度"), tr("说明")});
    _table->setSelectionBehavior(QAbstractItemView::SelectRows);
    _table->setItemDelegateForColumn(0, new RhythmSourceDelegate(_table, [this](int row) { editCell(row, 0); }));
    _table->setMinimumHeight(50);
    _table->verticalHeader()->hide();
    _table->verticalHeader()->setDefaultSectionSize(24);
    _table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    _table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    _table->setToolTip(
        tr("双击音序可按音名和原谱拍位选择对应。起音从选段第1拍算起；时值可输入1/3等分数，填0会按下一次起音重新估计。"));
    split->addWidget(_table);
    if (!split->restoreState(DocumentSettings().value("performanceEditor/rhythmDraftLayout").toByteArray()))
        split->setSizes({160, 150});
    connect(split, &QSplitter::splitterMoved, this,
            [split] { DocumentSettings().setValue("performanceEditor/rhythmDraftLayout", split->saveState()); });
    layout->addWidget(split, 1);
    auto actionHost = new QWidget;
    actionHost->setObjectName("rhythmActionTools");
    auto actions = new ControlFlowLayout(actionHost);
    for (auto pair : QList<QPair<QString, QString>>{{tr("看谱面草稿"), "preview"},
                                                    {tr("试听草稿"), "audition"},
                                                    {tr("听谱中写法"), "original"},
                                                    {tr("停止试听"), "stop"}}) {
        auto button = new QPushButton(pair.first);
        button->setObjectName("rhythm-" + pair.second);
        setComponentToolIcon(button, pair.second == "stop" ? "stop" : pair.second == "preview" ? "score" : "audition");
        button->setCheckable(pair.second == "audition" || pair.second == "original");
        actions->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, pair] { operate(pair.second); });
    }
    _apply = new QPushButton(tr("使用草稿"));
    _apply->setObjectName("rhythmApply");
    setComponentToolIcon(_apply, "apply");
    _apply->setEnabled(false);
    actions->addWidget(_apply);
    auto choose = new QPushButton(tr("修改对应…"));
    choose->setObjectName("rhythmChooseSource");
    setComponentToolIcon(choose, "select");
    choose->setToolTip(tr("为选中这一行选择谱中的音或和弦组，列表中显示音名与原谱拍位。"));
    actions->addWidget(choose);
    connect(choose, &QPushButton::clicked, this, [this] {
        if (auto item = _table->item(_table->currentRow(), 0)) {
            _table->setCurrentItem(item);
            _table->editItem(item);
        }
    });
    auto ignore = new QPushButton(tr("忽略敲击"));
    ignore->setObjectName("rhythmIgnoreTap");
    setComponentToolIcon(ignore, "close");
    ignore->setToolTip(tr("这次多敲的音保留在录音里，写节奏时跳过。Ctrl+Z可恢复。"));
    actions->addWidget(ignore);
    connect(ignore, &QPushButton::clicked, this, [this] {
        if (auto item = _table->item(_table->currentRow(), 0))
            item->setData(Qt::EditRole, QStringLiteral("0"));
        _table->setFocus(Qt::OtherFocusReason);
    });
    layout->addWidget(actionHost);
    _status = new QLabel(tr("选择一条声部，用任意琴键敲它的节奏和力度。录完后可拖动草稿，再试听和采用。"));
    _status->setObjectName("rhythmStatus");
    _status->setWordWrap(true);
    layout->addWidget(_status);
    _pages.setInterval(0);
    _draftTimer.setSingleShot(true);
    _draftTimer.setInterval(70);
    connect(&_pages, &QTimer::timeout, this, &RhythmPane::readPage);
    connect(&_draftTimer, &QTimer::timeout, this, &RhythmPane::calculateDraft);
    connect(scope, &QPushButton::clicked, this, &RhythmPane::readScope);
    connect(_record, &QToolButton::clicked, this, &RhythmPane::record);
    connect(_apply, &QPushButton::clicked, this, [this] { operate("apply"); });
    connect(import, &QPushButton::clicked, this, [this] {
        auto path = QFileDialog::getOpenFileName(this, tr("选择用来写节奏的MIDI"), QString(),
                                                 tr("MIDI文件 (*.mid *.midi)"));
        if (!path.isEmpty())
            loadMidiFile(path);
    });
    connect(restore, &QPushButton::clicked, this, &RhythmPane::restoreRecording);
    connect(_tracks, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
        if (!_editing)
            queueDraft(true);
    });
    connect(_grid, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
        DocumentSettings().setValue("rhythmWriting/grid", _grid->currentData());
        queueDraft();
    });
    connect(_releases, &QCheckBox::toggled, this, [this] {
        DocumentSettings().setValue("rhythmWriting/releases", _releases->isChecked());
        queueDraft(true);
    });
    connect(_endMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this] { _duration->setVisible(_endMode->currentData() == "duration"); });
    connect(_table, &QTableWidget::cellChanged, this, &RhythmPane::editCell);
    connect(_table, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) { selectRow(row); updateActions(); });
    connect(workflowContext(), &WorkflowContext::auditionChanged, this, &RhythmPane::updateActions);
    connect(&_observer, &PluginAPI::ScoreObserver::scoreChanged, this, &RhythmPane::sourceChanged);
    connect(&_capture, &MidiCaptureSession::changed, this, &RhythmPane::recordingChanged);
    connect(&_capture, &MidiCaptureSession::finished, this,
            [this](const QString &path, const QString &) { loadMidiFile(path); });
    connect(&_capture, &MidiCaptureSession::failed, _status, &QLabel::setText);
    connect(workflowContext(), &WorkflowContext::activeScoreChanged, this, &RhythmPane::resetForScore);
    connect(&_observer, &PluginAPI::ScoreObserver::readOnlyJobFinished, this,
            [this](int token, const QVariantMap &result) {
                if (token != _token)
                    return;
                _calculating = false;
                updateActions();
                if (result.contains("error")) {
                    _draft.clear();
                    _pendingAction.clear();
                    updateActions();
                    _status->setText(result["error"].toString());
                    return;
                }
                if (_observer.analysisContentRevision() != _state["snapshotId"].toString()) {
                    _status->setText(tr("乐谱已经改变，点“读取当前选段”即可按现在的内容继续。"));
                    return;
                }
                _draft = result;
                _rows = result["rows"].toList();
                fillTable();
                _canvas->update();
                auto errors = result["errors"].toStringList();
                updateActions();
                if (_applied && errors.isEmpty()) {
                    _status->setText(tr("已采用节奏与力度。可继续拖动或修改表格；Ctrl+Z撤销采用，Ctrl+S保存。"));
                    return;
                }
                if (_midi["notes"].toList().isEmpty() && !_manualRows) {
                    _status->setText(tr("已读取%1组音高。点“录制”敲出节奏，或直接拖动草稿、修改表格。")
                                         .arg(result["sourceGroups"].toList().size()));
                    return;
                }
                _status->setText(
                    errors.isEmpty()
                        ? tr("%1组音高 · %2次敲击 · "
                             "%3组按前后估计。拖动草稿或修改表格后，直接试听或使用。演奏力度按100%采用。")
                              .arg(result["sourceGroups"].toList().size())
                              .arg(_midi["notes"].toList().size())
                              .arg(result["estimated"].toInt())
                        : errors.join("\n"));
                const auto pending = _pendingAction;
                _pendingAction.clear();
                updateActions();
                if (!pending.isEmpty() && errors.isEmpty())
                    QTimer::singleShot(0, this, [this, pending] { operate(pending); });
            });
    _grid->setCurrentIndex(qMax(0, _grid->findData(DocumentSettings().value("rhythmWriting/grid", 120))));
    _releases->setChecked(DocumentSettings().value("rhythmWriting/releases", false).toBool());
    connect(documentUiState(),&DocumentUiState::captureRequested,this,[this](Score* score){
        if(score&&_score&&score->masterScore()==_score->masterScore())captureDocumentState();
    });
}
RhythmPane::~RhythmPane() {
    _closing = true;
    disconnect(&_capture, nullptr, this, nullptr);
    disconnect(&_observer, nullptr, this, nullptr);
    disconnect(workflowContext(), nullptr, this, nullptr);
    qApp->removeEventFilter(this);
    _canvas->cancelDrag();
    _pages.stop();
    _draftTimer.stop();
    _observer.cancelReadOnlyJob();
    if (playbackPreviewPrepared(_score, _candidate)) stopPlaybackPreview(true);
    if (_cancelRead)
        _cancelRead->store(true);
    _capture.cancel();
}
QVariantMap RhythmPane::settings() const {
    return {{"track", _tracks->currentData()},
            {"quantum", _grid->currentData()},
            {"useReleases", _releases->isChecked()},
            {"keepAll", true}};
}
int RhythmPane::quantize(int tick) const {
    return Quantize::quantizeValue(ReducedFraction::fromTicks(tick),
                                   ReducedFraction::fromTicks(_grid->currentData().toInt()))
        .ticks();
}
void RhythmPane::resetForScore() {
    auto current = mscore ? mscore->currentScore() : nullptr;
    if (_score == current)
        return;
    _capture.cancel();
    _pages.stop();
    _draftTimer.stop();
    _observer.cancelReadOnlyJob();
    if (_cancelRead)
        _cancelRead->store(true);
    ++_readGeneration;
    _score = current;
    _restoringSession=DocumentSettings(current).value("rhythmWriting/session").toMap();
    {QSignalBlocker grid(_grid),releases(_releases),endMode(_endMode),duration(_duration);
     _grid->setCurrentIndex(qMax(0,_grid->findData(DocumentSettings(current).value("rhythmWriting/grid",120))));
     _releases->setChecked(DocumentSettings(current).value("rhythmWriting/releases",false).toBool());
     _endMode->setCurrentIndex(qBound(0,_restoringSession.value("endMode",0).toInt(),_endMode->count()-1));
     _duration->setValue(_restoringSession.value("duration",30).toInt());}
    _ready = false;
    _calculating = false;
    _edits->clear();
    _data.clear();
    _midi.clear();
    _rows.clear();
    _draft.clear();
    _candidate.clear();
    _pendingAction.clear();
    _apply->setEnabled(false);
    _table->setRowCount(0);
    _canvas->update();
    if (isVisible())
        QTimer::singleShot(0, this, [this]{readSource(_restoringSession.value("scope").toMap());});
}
void RhythmPane::captureDocumentState() {
    if(!_score)return;
    auto saved=_restoringSession;
    if(saved.isEmpty())saved={{"scope",_data.value("scope")},{"rows",_rows},{"midi",_midi},
        {"manual",_manualRows},{"applied",_applied},{"track",_tracks->currentData()}};
    saved["endMode"]=_endMode->currentIndex();saved["duration"]=_duration->value();
    DocumentSettings(_score).setValue("rhythmWriting/session",saved);
}
void RhythmPane::showEvent(QShowEvent *e) {
    PerformanceAppearance appearance;
    appearance.load();
    auto colors = appearance.colors;
    QPalette theme = palette();
    theme.setColor(QPalette::Window, colors[PerformanceAppearance::Background]);
    theme.setColor(QPalette::Base, colors[PerformanceAppearance::Background]);
    theme.setColor(QPalette::AlternateBase, colors[PerformanceAppearance::NaturalRow]);
    theme.setColor(QPalette::Text, colors[PerformanceAppearance::Text]);
    theme.setColor(QPalette::WindowText, colors[PerformanceAppearance::Text]);
    theme.setColor(QPalette::Button, colors[PerformanceAppearance::Background].lighter(125));
    theme.setColor(QPalette::ButtonText, colors[PerformanceAppearance::Text]);
    theme.setColor(QPalette::Mid, colors[PerformanceAppearance::Grid]);
    if (property("kumoDetachedArea").toBool())
        theme = QApplication::palette();
    setPalette(theme);
    setAutoFillBackground(true);
    _table->setPalette(theme);
    _table->setStyleSheet(QString("QTableWidget { background-color:%1; color:%2; gridline-color:%3; }"
                                  "QTableWidget::item { background-color:%1; color:%2; }"
                                  "QTableWidget::item:selected { background-color:%4; color:%5; }"
                                  "QHeaderView::section { background:%6; color:%2; border:0px; "
                                  "border-right:1px solid %3; border-bottom:1px solid %3; padding:3px; }")
                              .arg(theme.base().color().name(), theme.text().color().name(),
                                   theme.mid().color().name(), theme.highlight().color().name(),
                                   theme.highlightedText().color().name(), theme.button().color().name()));
    _canvas->setPalette(theme);
    QWidget::showEvent(e);
    auto current = mscore ? mscore->currentScore() : nullptr;
    if (current != _score) {
        resetForScore();
        return;
    }
    if (!_ready && !_pages.isActive())
        readScope();
    else
        queueDraft();
}
void RhythmPane::hideEvent(QHideEvent *e) {
    if (playbackPreviewPrepared(_score, _candidate)) stopPlaybackPreview(true);
    _capture.stop();
    _pages.stop();
    _draftTimer.stop();
    _observer.cancelReadOnlyJob();
    QWidget::hideEvent(e);
}
void RhythmPane::readScope() { readSource(_restoringSession.value("scope").toMap()); }
void RhythmPane::readSource(const QVariantMap &fixedScope, bool adopted) {
    if (_closing) return;
    if (_capture.state()["recording"].toBool()) {
        _status->setText(tr("先停止本次录制，再更换音高或选段。"));
        return;
    }
    auto score = mscore ? mscore->currentScore() : nullptr;
    if (!score) {
        _status->setText(tr("打开乐谱并选择要写节奏的小节。"));
        return;
    }
    _pages.stop();
    _draftTimer.stop();
    _observer.cancelReadOnlyJob();
    _calculating = false;
    _edits->clear();
    _ready = false;
    _pendingAction.clear();
    _score = score;
    PluginAPI::Score wrapped(score);
    _observer.setScore(&wrapped);
    auto selection = _observer.arrangementState(fixedScope.isEmpty() ? QVariantMap{} : QVariantMap{{"scope", fixedScope}});
    if (selection.contains("error")) {
        _status->setText(selection["error"].toString());
        return;
    }
    const auto selected = selection["scope"].toMap();
    _state = _observer.arrangementState(
        {{"firstMeasure", selected["firstMeasure"]}, {"lastMeasure", selected["lastMeasure"]}});
    if (_state.contains("error")) {
        _status->setText(_state["error"].toString());
        return;
    }
    auto scope = _state["scope"].toMap();
    scope["firstTrack"] = (selected["firstTrack"].toInt() / 4) * 4;
    scope["endTrack"] = ((selected["endTrack"].toInt() + 3) / 4) * 4;
    _state["scope"] = scope;
    _data = {{"scope", scope}, {"snapshotId", _state["snapshotId"]}};
    _cursor = scope["start"].toInt();
    _ready = false;
    _applied = adopted;
    _manualRows = false;
    _draft.clear();
    _candidate.clear();
    _apply->setEnabled(false);
    _tracks->setProperty("preferredTrack", selected["firstTrack"]);
    _pages.start();
    updateActions();
    _status->setText(tr("正在读取选段的音高…"));
}
void RhythmPane::readPage() {
    auto page = _observer.arrangementRange({{"snapshotId", _state["snapshotId"]},
                                            {"scope", _data["scope"]},
                                            {"fromTick", _cursor},
                                            {"limit", 24}});
    if (page.contains("error")) {
        _pages.stop();
        _status->setText(page["error"].toString());
        return;
    }
    for (const auto &name : QStringList{"notes", "rests", "meters", "tempos"}) {
        auto rows = _data[name].toList();
        rows.append(page[name].toList());
        _data[name] = rows;
    }
    if (_data["notes"].toList().size() > 2048) {
        _pages.stop();
        _status->setText(tr("先选较短的段落，一次为一条声部写节奏。"));
        return;
    }
    if (!page["done"].toBool()) {
        _cursor = page["nextTick"].toInt();
        return;
    }
    _pages.stop();
    _ready = true;
    _editing = true;
    _tracks->clear();
    QSet<int> tracks;
    for (auto value : _data["notes"].toList()) {
        auto n = value.toMap();
        if (!n["contextOnly"].toBool() && !n["tieBack"].toBool() && !n["grace"].toBool())
            tracks.insert(n["track"].toInt());
    }
    auto ordered = tracks.values();
    std::sort(ordered.begin(), ordered.end());
    for (int track : ordered)
        _tracks->addItem(tr("谱表%1 · 声部%2").arg(track / 4 + 1).arg(track % 4 + 1), track);
    _tracks->setCurrentIndex(qMax(0, _tracks->findData(_tracks->property("preferredTrack"))));
    if(!_restoringSession.isEmpty()) {
        _tracks->setCurrentIndex(qMax(0,_tracks->findData(_restoringSession.value("track"))));
        _rows=_restoringSession.value("rows").toList();_midi=_restoringSession.value("midi").toMap();
        _manualRows=_restoringSession.value("manual").toBool();_applied=_restoringSession.value("applied").toBool();
        _restoringSession.clear();
    }
    _editing = false;
    auto scope = _data["scope"].toMap();
    _scopeLabel->setText(tr("写入第%1–%2小节 · 一次一条声部")
                             .arg(scope["firstMeasure"].toInt())
                             .arg(scope["lastMeasure"].toInt()));
    queueDraft(!_manualRows);
}
void RhythmPane::queueDraft(bool fresh) {
    if (_closing) return;
    _observer.cancelReadOnlyJob();
    _token = 0;
    _calculating = _ready && isVisible();
    if (fresh)
        _manualRows = false;
    _candidate.clear();
    _apply->setEnabled(false);
    updateActions();
    if (_ready && isVisible())
        _draftTimer.start();
}
void RhythmPane::calculateDraft() {
    if (_closing) return;
    if (!_ready || !_score || _tracks->currentIndex() < 0) {
        _calculating = false;
        updateActions();
        return;
    }
    auto notes = _midi["notes"].toList();
    double first = std::numeric_limits<double>::infinity();
    for (auto value : notes)
        first = qMin(first, value.toMap()["seconds"].toDouble());
    int start = _data["scope"].toMap()["start"].toInt(), firstPitch = start;
    for (auto value : _data["notes"].toList()) {
        auto n = value.toMap();
        if (n["track"] == _tracks->currentData() && !n["contextOnly"].toBool() && !n["tieBack"].toBool()) {
            firstPitch = qMax(start, n["tick"].toInt());
            break;
        }
    }
    const double seconds = _score->tempomap()->tick2time(firstPitch);
    for (auto &value : notes) {
        auto n = value.toMap();
        n["relativeTick"] =
            quantize(_score->tempomap()->time2tick(seconds + n["seconds"].toDouble() - first) - start);
        n["relativeOffTick"] =
            quantize(_score->tempomap()->time2tick(seconds + n["endSeconds"].toDouble() - first) - start);
        value = n;
    }
    QString source = "(function(){";
    for (auto pair : QList<QPair<QString, QString>>{{"Alignment", "Alignment.js"}, {"Rhythm", "Rhythm.js"}}) {
        auto text = _observer.readTextFile(
            QUrl::fromLocalFile(mscoreGlobalShare + "plugins/PerformanceExpression/" + pair.second)
                .toString());
        if (text.isEmpty()) {
            _calculating = false;
            updateActions();
            _status->setText(tr("找不到节奏规则：%1").arg(pair.second));
            return;
        }
        source += module(pair.first, text);
    }
    source += "return Rhythm.build(input);})()";
    QVariantMap input{{"data", _data}, {"settings", settings()}, {"performance", notes}};
    if (_manualRows)
        input["rows"] = _rows;
    _token = _observer.startReadOnlyJob(source, input);
}
void RhythmPane::fillTable() {
    QSignalBlocker block(_table);
    const int selected = _table->currentRow();
    _table->setRowCount(_rows.size());
    auto groups = _draft["sourceGroups"].toList();
    QVariantList choices;
    for (int i = 0; i < groups.size(); ++i) {
        const auto group = groups[i].toMap();
        QStringList pitches;
        for (const auto& note : group["notes"].toList())
            pitches.append(pitchName(note.toMap()["pitch"].toInt()));
        const double beat = 1. + (group["time"].toDouble() - _data["scope"].toMap()["start"].toInt()) / 480.;
        choices.append(QVariantMap{{"number", i + 1},
                                   {"text", tr("%1 · %2 · 原谱第%3拍").arg(i + 1).arg(pitches.join(" ")).arg(beat, 0, 'g', 7)}});
    }
    _table->setProperty("rhythmSourceChoices", choices);
    for (int i = 0; i < _rows.size(); ++i) {
        auto row = _rows[i].toMap();
        int index = row["sourceIndex"].toInt();
        QStringList pitches;
        if (index >= 0 && index < groups.size())
            for (auto n : groups[index].toMap()["notes"].toList())
                pitches.append(pitchName(n.toMap()["pitch"].toInt()));
        QStringList texts{QString::number(index + 1),
                          pitches.join(" "),
                          QString::number(1. + row["start"].toInt() / 480., 'g', 7),
                          QString::number(row.value("effectiveDuration", row.value("duration", 0)).toInt() / 480., 'g', 7),
                          QString::number(row["velocity"].toInt()),
                          row["ignored"].toBool() && index < 0 ? tr("已忽略这次敲击") : row["status"].toString()};
        for (int col = 0; col < texts.size(); ++col) {
            auto item = new QTableWidgetItem(texts[col]);
            if (col == 1 || col == 5)
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            if (row["estimated"].toBool())
                item->setForeground(palette().link());
            else if (row["ignored"].toBool() && index < 0)
                item->setForeground(palette().mid());
            _table->setItem(i, col, item);
        }
        if (index >= 0 && index < groups.size()) {
            QStringList details;
            QSet<int> lengths, velocities;
            for (auto value : groups[index].toMap()["notes"].toList()) {
                const auto note = value.toMap();
                const int length = row["noteDurations"].toMap().value(note["id"].toString(), row["effectiveDuration"]).toInt();
                const int velocity = row["velocityEdited"].toBool() || !row["fromScore"].toBool() ? row["velocity"].toInt() : note["velocity"].toInt();
                lengths.insert(length); velocities.insert(velocity);
                details.append(tr("%1：%2拍，力度%3").arg(pitchName(note["pitch"].toInt())).arg(length / 480., 0, 'g', 7).arg(velocity));
            }
            _table->item(i, 3)->setToolTip(details.join('\n'));
            _table->item(i, 4)->setToolTip(details.join('\n') + tr("\n在力度列填入数值，可一起调整这一组。"));
            if (lengths.size() > 1 || velocities.size() > 1)
                _table->item(i, 5)->setText(texts[5] + tr(" · 各音保留自己的时值和力度"));
        }
    }
    if (selected >= 0 && selected < _table->rowCount()) _table->selectRow(selected);
}
void RhythmPane::editCell(int row, int col) {
    if (row < 0 || row >= _rows.size() || col == 1 || col == 5)
        return;
    if (playbackPreviewPrepared(_score, _candidate)) stopPlaybackPreview(true);
    const auto before = _rows;
    const bool wasManual = _manualRows, wasApplied = _applied;
    auto value = _rows[row].toMap();
    bool ok = false;
    double n = number(_table->item(row, col)->text(), &ok);
    if (!ok) {
        _status->setText(tr("请输入拍数或分数，例如1.5、1/3。"));
        _draft["errors"] = QStringList{tr("请先改好表格中的数值。")};
        _apply->setEnabled(false);
        _candidate.clear();
        return;
    }
    if (col == 0) {
        value["sourceIndex"] = qRound(n) - 1;
        value["ignored"] = qRound(n) == 0;
    } else if (col == 2)
        value["start"] = quantize(qRound((n - 1) * 480));
    else if (col == 3) {
        value["duration"] = n > 0 ? quantize(qRound(n * 480)) : 0;
        value["durationEdited"] = true;
    } else if (col == 4) {
        value["velocity"] = qBound(1, qRound(n), 127);
        value["velocityEdited"] = true;
    }
    value["estimated"] = false;
    value["manual"] = true;
    _rows[row] = value;
    _manualRows = true;
    _applied = false;
    _canvas->update();
    commitRows(before, wasManual, wasApplied);
}
void RhythmPane::record() {
    if (_capture.state()["recording"].toBool()) {
        _capture.stop();
        return;
    }
    stopPlaybackPreview(true);
    if (!_ready) {
        _status->setText(tr("先点“读取当前选段”，选择要写节奏的声部。"));
        return;
    }
    auto options = settings();
    options["notes"] = _data["notes"];
    options["role"] = 2;
    options["tap"] = true;
    options["monitor"] = false;
    options["endMode"] = _endMode->currentData();
    options["duration"] = _duration->value();
    options["firstTrack"] = _tracks->currentData();
    options["start"] = _data["scope"].toMap()["start"];
    auto result = _capture.start(options);
    if (result.contains("error"))
        _status->setText(result["error"].toString());
}
void RhythmPane::recordingChanged() {
    auto state = _capture.state();
    bool recording = state["recording"].toBool();
    _record->setText(recording ? tr("停止录制") : tr("录制"));
    setComponentToolIcon(_record, recording ? "stop" : "record");
    _record->setEnabled(!state["stopping"].toBool() && !state["saving"].toBool());
    updateActions();
    _canvas->update();
    if (recording)
        _status->setText(tr("录制中 · %1次起音 · %2秒 · 再点一次结束")
                             .arg(state["count"].toInt())
                             .arg(state["seconds"].toDouble(), 0, 'f', 1));
}
void RhythmPane::loadMidiFile(const QString &path) {
    _draft.clear();
    _candidate.clear();
    _apply->setEnabled(false);
    _calculating = true;
    _loadingMidi = true;
    updateActions();
    if (_cancelRead)
        _cancelRead->store(true);
    _cancelRead = std::make_shared<std::atomic_bool>(false);
    auto cancel = _cancelRead;
    const int generation = ++_readGeneration;
    auto watcher = new QFutureWatcher<QVariantMap>(this);
    _status->setText(tr("正在读取节奏MIDI…"));
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, generation] {
        auto result = watcher->result();
        watcher->deleteLater();
        if (generation != _readGeneration)
            return;
        _calculating = false;
        _loadingMidi = false;
        updateActions();
        if (result.contains("error")) {
            _status->setText(result["error"].toString());
            return;
        }
        if (result["notes"].toList().size() > 4096) {
            _status->setText(tr("这份录音较长，请选取对应段落的MIDI。"));
            return;
        }
        _midi = result;
        _applied = false;
        queueDraft(true);
    });
    watcher->setFuture(QtConcurrent::run([path, cancel] { return readPerformanceMidi(path, *cancel); }));
}
bool RhythmPane::prepare() {
    if (_capture.state()["recording"].toBool() || _capture.state()["saving"].toBool()) {
        _status->setText(tr("停止录制后即可试听或使用草稿。"));
        return false;
    }
    if (_calculating) {
        _status->setText(tr("正在更新刚才的调整，稍后即可试听或使用。"));
        return false;
    }
    if (_midi["notes"].toList().isEmpty() && !_manualRows) {
        _status->setText(tr("先录制节奏，或直接调整草稿，再试听和使用。"));
        return false;
    }
    if (!_candidate.isEmpty())
        return true;
    if (!_score || !_ready || _draft["voices"].toList().isEmpty() ||
        !_draft["errors"].toStringList().isEmpty()) {
        _status->setText(tr("先在草稿中调整提示的位置，再试听或使用。"));
        return false;
    }
    if (_draftTimer.isActive()) {
        _status->setText(tr("正在更新刚才的调整，稍后即可试听或使用。"));
        return false;
    }
    QVariantMap source{{"kind", _midi["notes"].toList().isEmpty() ? "rhythmDraft" : "rhythmTake"},
                       {"path", _midi["path"]},
                       {"sha256", _midi["sha256"]},
                       {"notes", _midi["notes"]},
                       {"rows", _rows},
                       {"settings", settings()}};
    QVariantMap option{{"title", tr("节奏草稿")},
                       {"summary", _draft["summary"]},
                       {"scope", _draft["scope"]},
                       {"voices", _draft["voices"]},
                       {"source", source}};
    auto result = _observer.arrangementRequest("submitArrangementOptions",
                                               {{"snapshotId", _state["snapshotId"]},
                                                {"options", QVariantList{option}},
                                                {"showPanel", false},
                                                {"taskBrief", QVariantMap{{"scope", _draft["scope"]},
                                                                          {"preserveTracks", QVariantList{}},
                                                                          {"allowMelodyChanges", true},
                                                                          {"preserveHarmony", true}}}});
    if (result.contains("error")) {
        _status->setText(result["error"].toString());
        return false;
    }
    _candidate = result["options"].toList().front().toMap()["id"].toString();
    return true;
}
void RhythmPane::operate(const QString &action) {
    if (action == "stop") _pendingAction.clear();
    else if (_calculating || _draftTimer.isActive()) {
        _pendingAction = action;
        _status->setText(action == "apply" ? tr("正在整理刚才的修改，完成后采用草稿…") : tr("正在整理刚才的修改，完成后开始试听…"));
        updateActions();
        return;
    }
    if (action != "stop" && !prepare())
        return;
    _applying = action == "apply";
    auto result = _observer.arrangementRequest("arrangementOption",
        {{"optionId", _candidate}, {"action", action}, {"exactStart", true}});
    _applying = false;
    if (result.contains("error")) {
        _status->setText(result["error"].toString());
        return;
    }
    if (action == "apply") {
        const auto scope = _data["scope"].toMap();
        _midi.clear();
        readSource(scope, true);
    } else if (action == "audition")
        _status->setText(tr("正在听：节奏草稿"));
    else if (action == "original")
        _status->setText(tr("正在听：谱中写法"));
    else if (action == "stop")
        _status->setText(tr("已停止试听，可以继续调整草稿。"));
    updateActions();
}
void RhythmPane::updateActions() {
    if (_closing) return;
    const auto capture = _capture.state();
    const bool recording = capture["recording"].toBool();
    const bool saving = capture["stopping"].toBool() || capture["saving"].toBool();
    const bool busy = recording || saving || _loadingMidi || !_ready;
    const int selected = _table->currentRow();
    const bool hasRow = selected >= 0 && selected < _rows.size();
    if (auto choose = findChild<QPushButton*>("rhythmChooseSource"))
        choose->setEnabled(!busy && !_calculating && hasRow);
    if (auto ignore = findChild<QPushButton*>("rhythmIgnoreTap")) {
        const auto row = hasRow ? _rows[selected].toMap() : QVariantMap{};
        ignore->setEnabled(!busy && !_calculating && hasRow && row["sourceIndex"].toInt() >= 0 &&
                           !row["fromScore"].toBool() && !row["estimated"].toBool() && !row.contains("estimatedFor"));
    }
    const bool valid = !busy && _pendingAction.isEmpty() && !_rows.isEmpty() && !_draft["voices"].toList().isEmpty() && _draft["errors"].toStringList().isEmpty();
    const bool own = _score && !_candidate.isEmpty() && playbackPreviewPrepared(_score, _candidate);
    const bool proposed = own && playbackPreviewActive(_score, true);
    const bool original = own && playbackPreviewActive(_score, false);
    _record->setEnabled(!saving && !_loadingMidi && (_ready || recording));
    _table->setEnabled(!busy);
    _canvas->setEnabled(!busy);
    for (auto name : {"rhythmReadScope", "rhythmImportMidi", "rhythmRestoreRecording"})
        if (auto button = findChild<QPushButton *>(name)) button->setEnabled(!recording && !saving && !_loadingMidi);
    for (QWidget *field : QList<QWidget *>{_tracks, _grid, _releases, _endMode}) field->setEnabled(!busy);
    for (auto action : {"preview", "audition", "original", "stop"}) {
        auto button = findChild<QPushButton *>(QString("rhythm-") + action);
        if (!button) continue;
        button->setEnabled(QString(action) == "stop" ? proposed || original : valid && (_manualRows || !_midi["notes"].toList().isEmpty()) && !_applied);
        button->setChecked(QString(action) == "audition" ? proposed : QString(action) == "original" && original);
    }
    _apply->setEnabled(valid && !_applied && (_manualRows || !_midi["notes"].toList().isEmpty()));
}
void RhythmPane::selectRow(int row) {
    _canvas->update();
    if (row < 0 || row >= _rows.size()) return;
    const auto groups = _draft["sourceGroups"].toList();
    const int index = _rows[row].toMap()["sourceIndex"].toInt();
    if (index < 0 || index >= groups.size()) return;
    const auto notes = groups[index].toMap()["notes"].toList();
    if (!notes.isEmpty()) {
        auto note = notes.front().toMap();
        note["revision"] = _observer.analysisRevision();
        _observer.selectExpressionNote(note);
    }
}
void RhythmPane::sourceChanged() {
    if (_closing || _applying || !isVisible() || !_ready || _refreshQueued ||
        _observer.analysisContentRevision() == _state["snapshotId"].toString()) return;
    _candidate.clear();
    _observer.cancelReadOnlyJob();
    _draftTimer.stop();
    _calculating = false;
    if (_manualRows && !_applied) {
        _ready = false;
        updateActions();
        _status->setText(tr("谱中内容已改变。点“读取当前选段”载入现在的音高，再继续写节奏。"));
        return;
    }
    _refreshQueued = true;
    QTimer::singleShot(0, this, [this] {
        _refreshQueued = false;
        if (isVisible()) readSource(_data["scope"].toMap());
    });
}
void RhythmPane::commitRows(const QVariantList &before, bool wasManual, bool wasApplied) {
    if (before == _rows) { queueDraft(); return; }
    const auto after = _rows;
    _edits->push(new RhythmEdit([this, before, after, wasManual, wasApplied](bool forward) {
        _rows = forward ? after : before;
        _manualRows = forward || wasManual;
        _applied = !forward && wasApplied;
        fillTable();
        _canvas->update();
        queueDraft();
    }));
}
bool RhythmPane::eventFilter(QObject *, QEvent *event) {
    auto focus = QApplication::focusWidget();
    if (!isVisible() || !focus || (focus != this && !isAncestorOf(focus))) return false;
    if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress) return false;
    if (focus->inherits("QLineEdit") || focus->inherits("QAbstractSpinBox")) return false;
    auto key = static_cast<QKeyEvent *>(event);
    if ((key->key() == Qt::Key_Escape || key->matches(QKeySequence::Undo)) && focus == _canvas && _canvas->dragging()) {
        if (event->type() == QEvent::KeyPress) _canvas->cancelDrag();
        event->accept();
        return true;
    }
    const bool undo = key->matches(QKeySequence::Undo), redo = key->matches(QKeySequence::Redo);
    if (!undo && !redo) return false;
    if (event->type() == QEvent::ShortcutOverride) { event->accept(); return true; }
    if (!key->isAutoRepeat()) {
        if (undo && _edits->canUndo()) _edits->undo();
        else if (redo && _edits->canRedo()) _edits->redo();
        else {
            getAction(undo ? "undo" : "redo")->trigger();
            sourceChanged();
        }
    }
    event->accept();
    return true;
}
void RhythmPane::restoreRecording() {
    auto saved = _observer.workflowData("arrangement");
    auto history = saved["adoptions"].toList();
    for (int i = history.size() - 1; i >= 0; --i) {
        auto source = history[i].toMap()["source"].toMap();
        if (source["kind"] != "rhythmTake")
            continue;
        auto raw = source["notes"];
        if (raw.toList().isEmpty())
            for (auto v : saved["materials"].toList()) {
                auto m = v.toMap();
                if (m["id"] == source["recordingId"])
                    raw = m["notes"];
            }
        {
            QSignalBlocker gridBlock(_grid), releaseBlock(_releases);
            auto savedSettings = source["settings"].toMap();
            _grid->setCurrentIndex(qMax(0, _grid->findData(savedSettings.value("quantum", 120))));
            _releases->setChecked(savedSettings.value("useReleases", false).toBool());
        }
        _midi = {{"path", source["path"]}, {"sha256", source["sha256"]}, {"notes", raw}};
        _rows = source["rows"].toList();
        _manualRows = true;
        _applied = false;
        queueDraft();
        _status->setText(tr("已取回上次录音，可重新调整和试听。"));
        return;
    }
    _status->setText(tr("这份谱还没有采用过节奏录音。先录制或导入，使用草稿后即可重用。"));
}
void installRhythmPane(PerformanceEditor *editor, QSplitter *splitter) {
    auto pane = new RhythmPane(editor);
    splitter->addWidget(pane);
    pane->hide();
    auto tabs = editor->findChild<QTabBar *>("workflowExpressionTabs");
    if (!tabs)
        return;
    tabs->addTab(QObject::tr("写节奏"));
    struct LayoutState {
        bool active = false;
        QMap<QWidget *, bool> visible;
    };
    auto state = std::make_shared<LayoutState>();
    QObject::connect(tabs, &QTabBar::currentChanged, pane, [pane, splitter, editor, state, tabs](int page) {
        auto restoreEditor = [state] {
            if (state->active) {
                for (auto it = state->visible.cbegin(); it != state->visible.cend(); ++it)
                    it.key()->setVisible(it.value());
                state->active = false;
            }
        };
        if(page==3&&showDetachedEditorArea(pane)){restoreEditor();return;}
        if(pane->property("kumoDetachedArea").toBool()){restoreEditor();return;}
        QSize before = mscore ? mscore->size() : QSize();
        if (mscore)
            if (auto screen = mscore->windowHandle() ? mscore->windowHandle()->screen()
                                                     : QGuiApplication::primaryScreen())
                before = before.boundedTo(screen->availableGeometry().size() - QSize(16, 48));
        if (page == 3) {
            const QSize opening = editor->property("windowBeforeEditor").toSize();
            if (opening.isValid())
                before = before.boundedTo(opening);
            if (!state->active) {
                state->visible.clear();
                std::function<void(QLayout *)> collect = [&](QLayout *layout) {
                    for (int i = 0; i < layout->count(); ++i) {
                        auto item = layout->itemAt(i);
                        if (item->layout())
                            collect(item->layout());
                        else if (auto w = item->widget())
                            if (w != splitter && w != tabs->parentWidget() && !qobject_cast<QTabBar *>(w))
                                state->visible[w] = !w->isHidden();
                    }
                };
                collect(editor->layout());
                for (auto name : QStringList{"performanceNotesArea", "performanceParametersArea",
                                             "performanceWorkflowPanel"})
                    if (auto w = editor->findChild<QWidget *>(name))
                        state->visible[w] = !w->isHidden();
                state->active = true;
            }
            for (auto it = state->visible.cbegin(); it != state->visible.cend(); ++it)
                it.key()->hide();
            if (pane->property("showOriginal").toBool())
                if (auto notes = editor->findChild<QWidget *>("performanceNotesArea"))
                    notes->show();
            pane->show();
            auto saved = DocumentSettings().value("performanceEditor/modeLayout/3").toByteArray();
            if (saved.isEmpty() || !splitter->restoreState(saved)) {
                auto sizes = splitter->sizes();
                for (int i = 0; i < sizes.size(); ++i)
                    sizes[i] = splitter->widget(i) == pane ? 440 : splitter->widget(i)->isVisible() ? 160 : 0;
                splitter->setSizes(sizes);
            }
            const auto workspace = mscore ? mscore->property("kumoWorkspaceView").toString() : QString();
            QTimer::singleShot(25, pane, [editor, before, tabs, pane, workspace] {
                if (!mscore || tabs->currentIndex() != 3 || !pane->isVisible() ||
                    mscore->property("kumoWorkspaceView").toString() != workspace)
                    return;
                if (editor->layout())
                    editor->layout()->activate();
                if (static_cast<QWidget *>(mscore)->layout())
                    static_cast<QWidget *>(mscore)->layout()->activate();
                if (before.isValid() && !mscore->isMaximized())
                    mscore->resize(before.boundedTo(mscore->size()));
                ensureEditorDockContent(editor);
            });
        } else {
            pane->hide();
            restoreEditor();
        }
    });
}
} // namespace Ms

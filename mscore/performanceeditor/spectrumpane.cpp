// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#include "spectrumpane.h"
#include "pianokeycolors.h"
#include "mscore/workflow/studiotheme.h"
#include "../workflow/pointergesture.h"
#include "../musescore.h"
#include "../scoreview.h"
#include "../seq.h"
#include "../plugin/api/scoreobserver.h"
#include "../workflow/builtinpanels.h"
#include "../workflow/editorareas.h"
#include "../workflow/referencefactory.h"
#include "../workflow/referencepanel.h"
#include "../workflow/workspaceviews.h"
#include "../workflow/workflowcontext.h"
#include "../workflow/toolicons.h"
#include "libmscore/input.h"
#include "libmscore/chordrest.h"
#include "libmscore/select.h"
#include "libmscore/note.h"
#include "libmscore/undo.h"
#include "performanceeditor.h"
#include "spectrumannotation.h"
#include "spectrumbeat.h"
#include "spectrumdisplay.h"
#include "spectrumoverview.h"
#include "spectrumscorepeek.h"
#include "studiosources.h"
#include "miditrackpane.h"
#include <QJSValue>
#include <QMenu>
#include "spectrumlisten.h"
#include "spectrumchords.h"
#include "../shortcut.h"
#include <QStyle>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDynamicPropertyChangeEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QScopedValueRollback>
#include "mscore/workflow/documentsettings.h"
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace Ms {
namespace {
constexpr int gutter = PerformanceViewport::gutter;
QString pitchName(int pitch) {
    static const QStringList names = {"C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"};
    return names[qBound(0, pitch, 127) % 12] + QString::number(pitch / 12 - 1);
}
} // namespace
class SpectrumCanvas : public QWidget {
    SpectrumPane *_pane;
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        _pane->paint(p, rect(), false);
    }
    void resizeEvent(QResizeEvent *) override { _pane->viewChanged(); }
    void mousePressEvent(QMouseEvent *e) override { _pane->pointer(e, false); }
    void mouseMoveEvent(QMouseEvent *e) override { _pane->pointer(e, false); }
    void mouseReleaseEvent(QMouseEvent *e) override { _pane->pointer(e, true); }
    void wheelEvent(QWheelEvent *e) override { _pane->wheel(e); }

  public:
    SpectrumCanvas(SpectrumPane *p) : QWidget(p), _pane(p) {
        setMinimumHeight(64);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setObjectName("transcriptionSpectrumCanvas");
    }
};

// Keep the full readout available to accessibility and hover, even if
// the current spectrum occupies a small floating window.
class SpectrumLabel final : public QLabel {
public:
    using QLabel::QLabel;
    void paintEvent(QPaintEvent* e) override {
        if (wordWrap() || fontMetrics().horizontalAdvance(text()) <= contentsRect().width()) {
            QLabel::paintEvent(e);
            return;
        }
        QPainter p(this);
        p.setPen(palette().color(foregroundRole()));
        p.drawText(contentsRect(), Qt::AlignVCenter | Qt::AlignLeft,
                   fontMetrics().elidedText(text(), Qt::ElideRight, contentsRect().width()));
    }
};

SpectrumPane::SpectrumPane(PerformanceEditor *editor) : QWidget(editor), _editor(editor) {
    _playOwner = QUuid::createUuid().toString(QUuid::WithoutBraces);
    setObjectName("transcriptionSpectrumPane");
    setMinimumHeight(180);
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(3);
    auto transport = new QHBoxLayout;
    transport->setContentsMargins(0, 0, 0, 0);
    transport->setSpacing(4);
    transport->setObjectName("spectrumPlaybackRow");
    layout->addLayout(transport);
    auto toolHost = new QWidget;
    auto tools = new ControlFlowLayout(toolHost);
    _tools = tools;
    toolHost->setObjectName("spectrumTransportTools");
    tools->setSpacing(5);
    auto toolbarScroll = new ControlScrollArea;
    toolbarScroll->setObjectName("spectrumToolsScroll");
    toolbarScroll->setWidget(toolHost);
    toolbarScroll->setWidgetResizable(true);
    toolbarScroll->setFrameShape(QFrame::NoFrame);
    toolbarScroll->setMaximumHeight(96);
    toolbarScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(toolbarScroll);
    auto button = [this, tools](const QString &text, int row, int col, auto fn) {
        auto b = new QToolButton(this);
        b->setText(text);
        connect(b, &QToolButton::clicked, this, fn);
        Q_UNUSED(row); Q_UNUSED(col);
        tools->addWidget(b);
        return b;
    };
    auto referenceButton = button(tr("原曲参考"), 0, 0, [] { showReferencePanel(true); });
    referenceButton->setObjectName("spectrumOpenReference");
    setComponentToolIcon(referenceButton, "waveform");
    _tracks = new QComboBox;
    _tracks->setObjectName("transcriptionTracks");
    _tracks->setPlaceholderText(tr("选择原曲音轨"));
    _tracks->addItem(tr("先打开音频"), QString());
    _tracks->setCurrentIndex(0);
    _tracks->setEnabled(false);
    _tracks->setMinimumContentsLength(12);
    _tracks->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    tools->addWidget(_tracks);
    _clips = new QComboBox;
    _clips->setObjectName("transcriptionClips");
    _clips->setPlaceholderText(tr("时间范围"));
    _clips->setToolTip(tr("整条录音可独立浏览。选择对齐片段后，与编辑器共用缩放和平移。"));
    _clips->addItem(tr("整条录音 · 原曲时间"), QVariantMap());
    _clips->setCurrentIndex(0);
    _clips->setEnabled(false);
    _clips->setMinimumContentsLength(10);
    _clips->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    tools->addWidget(_clips);
    _fitTime = button(tr("匹配视图"), 0, 0, [this] { fitTimeRange(); });
    _fitTime->setObjectName("spectrumFitTime");
    _fitTime->setToolTip(tr("匹配视图，显示整条录音或当前片段"));
    setComponentToolIcon(_fitTime, "fit");
    _fitTime->setEnabled(false);
    _display = new QComboBox;
    _display->setObjectName("transcriptionDisplay");
    _display->addItems({tr("上下对照"), tr("叠加对照")});
    _display->setToolTip(tr("叠加在钢琴卷帘后对照；按住 Alt 可以选择和拖动谱中音符。"));
    _display->setCurrentIndex(DocumentSettings().value("spectrum/display", 0).toInt());
    tools->addWidget(_display);
    _preset = new QComboBox;
    _preset->addItems({tr("音高与起音"), tr("低音更清楚"), tr("起音更清楚")});
    _preset->setCurrentIndex(DocumentSettings().value("spectrum/preset", 0).toInt());
    tools->addWidget(_preset);
    _tool = new QComboBox;
    _tool->setObjectName("transcriptionTool");
    _tool->addItems({tr("取音／试音"), tr("选择循环"), tr("手形平移"), tr("画／调整标注"),
                     tr("拖动节拍网格")});
    tools->addWidget(_tool);
    auto cacheButton = button(tr("缓存设置"), 0, 6, [this] { cacheSettings(); });
    setComponentToolIcon(cacheButton, "settings");
    _play = button(tr("播放原曲"), 1, 0, [this] { playSource(); });
    _play->setObjectName("transcriptionPlay");
    setComponentToolIcon(_play, "play");
    _play->setEnabled(false);
    tools->removeWidget(_play);
    transport->addWidget(_play);
    _follow = new QComboBox;
    _follow->setObjectName("spectrumPlaybackFollow");
    _follow->addItems({tr("固定视图"), tr("到边翻页"), tr("平滑跟随")});
    _follow->setCurrentIndex(qBound(0, DocumentSettings().value("spectrum/playbackFollow", 0).toInt(), 2));
    _follow->setToolTip(tr("原曲正在播放时，选择频谱视图怎样跟随播放线。"));
    transport->addWidget(_follow);
    _returnToPlayback = new QToolButton;
    _returnToPlayback->setObjectName("spectrumReturnToPlayback");
    _returnToPlayback->setAccessibleName(tr("回到播放位置"));
    _returnToPlayback->setToolTip(tr("回到播放位置。手动平移或缩放后，也可在这里恢复跟随。"));
    setComponentToolIcon(_returnToPlayback, "locate");
    transport->addWidget(_returnToPlayback);
    connect(_returnToPlayback, &QToolButton::clicked, this, [this] {
        _followSuspended = false;
        _returnToPlayback->setToolTip(tr("回到播放位置。手动平移或缩放后，也可在这里恢复跟随。"));
        followPlaybackView(true);
    });
    connect(_follow, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int mode) {
        DocumentSettings().setValue("spectrum/playbackFollow", mode);
        _followSuspended = false;
        _returnToPlayback->setToolTip(tr("回到播放位置。手动平移或缩放后，也可在这里恢复跟随。"));
        if (mode)
            followPlaybackView();
    });
    _loop = button(tr("循环"), 1, 1, [this] {
        if (_a < 0 || _b <= _a) {
            setStatus(tr("使用“选择循环”拖过要反复听的片段。"));
            _loop->setChecked(false);
            return;
        }
        if (ownsPlayback() && _media->property("playing").toBool()) {
            const double at = sourcePosition();
            QMetaObject::invokeMethod(_media, "stop");
            _cursorMs = at;
            playSource();
        }
    });
    _loop->setCheckable(true);
    setComponentToolIcon(_loop, "loop");
    tools->removeWidget(_loop);
    transport->addWidget(_loop);
    transport->addStretch(1);
    _speed = new QDoubleSpinBox;
    _speed->setRange(50, 150);
    _speed->setSuffix("%");
    _speed->setValue(100);
    _speed->setToolTip(tr("保调播放速度"));
    auto speedControl = new QWidget;
    speedControl->setObjectName("spectrumSpeed");
    auto speedLayout = new QHBoxLayout(speedControl);
    speedLayout->setContentsMargins(0, 0, 0, 0);
    speedLayout->setSpacing(3);
    auto speedSlider = new QSlider(Qt::Horizontal);
    speedSlider->setObjectName("spectrumSpeedSlider");
    speedSlider->setRange(50, 150);
    speedSlider->setValue(100);
    speedSlider->setMinimumWidth(30);
    speedSlider->setToolTip(tr("保调播放速度：50%–150%"));
    speedLayout->addWidget(new QLabel(tr("速度")));
    speedLayout->addWidget(speedSlider, 1);
    speedLayout->addWidget(_speed);
    connect(speedSlider, &QSlider::valueChanged, this, [this](int value) { _speed->setValue(value); });
    connect(_speed, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [speedSlider](double value) {
        QSignalBlocker block(speedSlider);
        speedSlider->setValue(qRound(value));
    });
    tools->addWidget(speedControl);
    _tuning = new QDoubleSpinBox;
    _tuning->setRange(400, 480);
    _tuning->setDecimals(1);
    _tuning->setSuffix(" Hz");
    _tuning->setPrefix("A4 ");
    _tuning->setValue(DocumentSettings().value("spectrum/tuning", 440).toDouble());
    _tuning->setToolTip(tr("A4 调律频率；只改变频率与音名的对照"));
    tools->addWidget(_tuning);
    _transpose = new QSpinBox;
    _transpose->setRange(-24, 24);
    _transpose->setPrefix(tr("移调 "));
    _transpose->setSuffix(tr(" 半音"));
    _transpose->setValue(DocumentSettings().value("spectrum/transpose", 0).toInt());
    _transpose->setToolTip(tr("将选出的音名移调后标注和输入；录音频率保持原值"));
    tools->addWidget(_transpose);
    _harmonics = button(tr("谐波参考"), 1, 5, [this] {
        _canvas->update();
        _editor->updateSurfaces();
    });
    _harmonics->setCheckable(true);
    _harmonics->setObjectName("spectrumHarmonics");
    _harmonics->setChecked(true);
    auto inputButton = button(tr("输入乐谱"), 1, 6, [this] { insertPitches(); });
    inputButton->setObjectName("transcriptionInput");
    setComponentToolIcon(inputButton, "score");
    inputButton->setEnabled(false);
    inputButton->setToolTip(
        tr("把选中的音高按当前输入位置、声部和时值写入；多个音高组成和弦。Ctrl+Z 撤销。"));
    _controls = {referenceButton, _tracks, _clips, _display, _preset, _tool,
                 cacheButton, _play, _loop, speedControl, _tuning, _transpose,
                 _harmonics, inputButton};
    auto displayButton = button(tr("频谱设置"), 2, 0, [this] {
        selectSidebar(Sidebar::Settings, _displayPanel->isHidden());
    });
    _settingsToggle = displayButton;
    displayButton->setCheckable(true);
    displayButton->setObjectName("spectrumDisplaySettings");
    setComponentToolIcon(displayButton, "settings");
    _controls.append(displayButton);
    auto rebuild = button(tr("重新分析"), 2, 1, [this] {
        _forceSpectrum = true;
        _request.clear();
        viewChanged();
    });
    _controls.append(rebuild);
    setComponentToolIcon(rebuild, "refresh");
    auto cancel = button(tr("停止分析"), 2, 2, [this] {
        if (_session)
            QMetaObject::invokeMethod(_session, "cancel");
        setStatus(tr("已请求停止分析，已有频谱继续保留。"));
    });
    _controls.append(cancel);
    setComponentToolIcon(cancel, "stop");
    _displayControls = new SpectrumDisplayControls(this);
    auto options = new QTabWidget;
    options->setObjectName("spectrumOptionsTabs");
    auto addOptionsPage = [options](QWidget* page, const QString& title, const char* name) {
        auto scroll = new QScrollArea;
        scroll->setObjectName(name);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto content = new QWidget;
        auto row = new QHBoxLayout(content);
        row->setContentsMargins(0, 0, 0, 0);
        page->setMaximumWidth(560);
        row->addWidget(page, 1, Qt::AlignTop);
        row->addStretch();
        scroll->setWidget(content);
        options->addTab(scroll, title);
    };
    addOptionsPage(_displayControls, tr("显示"), "spectrumOptionsScroll");
    _listenControls = new SpectrumListenControls(this);
    addOptionsPage(_listenControls, tr("听辨"), "spectrumListenScroll");
    _beatControls = new SpectrumBeatControls(this);
    addOptionsPage(_beatControls, tr("节拍"), "spectrumBeatScroll");
    _chordControls=new SpectrumChordControls(this);
    addOptionsPage(_chordControls,tr("和弦"),"spectrumChordScroll");
    tools->removeWidget(_preset);
    tools->removeWidget(cacheButton);
    tools->removeWidget(rebuild);
    tools->removeWidget(cancel);
    auto analysis = new QWidget;
    auto analysisBox = new QVBoxLayout(analysis);
    analysisBox->setContentsMargins(4, 4, 4, 4);
    analysisBox->addWidget(new QLabel(tr("分析方式")));
    analysisBox->addWidget(_preset);
    _durationFromMark = new QCheckBox(tr("输入乐谱时，按标注长度估计记谱时值"));
    _durationFromMark->setObjectName("spectrumInputMarkedDuration");
    _durationFromMark->setChecked(DocumentSettings().value("spectrum/inputMarkedDuration", false).toBool());
    analysisBox->addWidget(_durationFromMark);
    auto preload=new QCheckBox(tr("后台准备整条音轨"));preload->setObjectName("spectrumPreloadTrack");
    preload->setChecked(DocumentSettings().value("spectrum/preloadTrack",true).toBool());
    preload->setToolTip(tr("先准备可见部分，再准备相邻位置和整条录音。关闭面板时暂停，重新打开继续复用。"));
    analysisBox->addWidget(preload);
    connect(preload,&QCheckBox::clicked,this,[this](bool on){DocumentSettings().setValue("spectrum/preloadTrack",on);_request.clear();viewChanged();});
    connect(_durationFromMark, &QCheckBox::clicked, this,
            [](bool checked) { DocumentSettings().setValue("spectrum/inputMarkedDuration", checked); });
    auto analysisButtons = new QHBoxLayout;
    analysisButtons->addWidget(cacheButton);
    analysisButtons->addWidget(rebuild);
    analysisButtons->addWidget(cancel);
    analysisBox->addLayout(analysisButtons);
    analysisBox->addStretch();
    addOptionsPage(analysis, tr("分析"), "spectrumAnalysisScroll");
    options->setCurrentIndex(0);
    for (auto control : _controls)
        tools->removeWidget(control);
    _controls = {referenceButton, _tracks, _clips, _display, _tool, inputButton,
                 displayButton, speedControl, _tuning, _transpose, _harmonics};
    auto detachButton = new QToolButton;
    detachButton->setObjectName("spectrumDetach");
    detachButton->setDefaultAction(getAction("editor-float-spectrum"));
    setComponentToolIcon(detachButton, "panel");
    detachButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    _controls.insert(1,detachButton);
    _scorePeek=new SpectrumScorePeek(this);
    auto peek=new QToolButton;
    peek->setObjectName("spectrumPeekScore");
    peek->setText(tr("按住看谱"));
    peek->setFocusPolicy(Qt::NoFocus);
    peek->setToolTip(tr("按住查看当前拍的乐谱，松开回到频谱。可在“偏好设置 → 快捷键”搜索“按住看谱”。"));
    connect(peek,&QToolButton::pressed,_scorePeek,[this]{_scorePeek->begin();});
    connect(peek,&QToolButton::released,_scorePeek,&SpectrumScorePeek::closePeek);
    _controls.insert(_controls.indexOf(_clips)+1,peek);
    for (auto control : _controls) {
        control->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        control->setMinimumWidth(0);
    }
    speedControl->setFixedWidth(224);
    for (auto box : {_tracks, _clips}) {
        box->setMinimumWidth(140);
        box->setMaximumWidth(240);
    }
    _clips->setMinimumWidth(180);
    _clips->setMaximumWidth(280);
    tools->removeWidget(_fitTime);
    for (auto control : _controls) {
        tools->addWidget(control);
        if (control == _clips)
            tools->addWidget(_fitTime);
    }

    auto roll = new QToolButton;
    roll->setObjectName("studioRoll");
    roll->setText(tr("卷帘"));
    roll->setCheckable(true);
    roll->setToolTip(tr("展开或收起钢琴卷帘。叠加对照时，频谱显示在音符后面。"));
    connect(roll,&QToolButton::clicked,this,[this](bool shown){
        if (!shown && _display->currentIndex()==1) _display->setCurrentIndex(0);
        setEditorAreaVisible(_editor,"performanceNotesArea",shown);
    });
    auto regions = new QToolButton;
    regions->setObjectName("studioRegions");
    regions->setText(tr("更多区域"));
    regions->setPopupMode(QToolButton::InstantPopup);
    if (auto source=editor->findChild<QToolButton*>("performanceAreaMenu")) regions->setMenu(source->menu());
    _sourceToggle=new QToolButton;
    _sourceToggle->setObjectName("studioSourceToggle");
    _sourceToggle->setText(tr("音轨与片段"));
    _sourceToggle->setToolTip(tr("选择录音和遍次，导入 MIDI 或新建临时轨，调整静音和独听"));
    _sourceToggle->setCheckable(true);
    _sourceToggle->hide();
    connect(_sourceToggle,&QToolButton::clicked,this,[this](bool checked){
        selectSidebar(Sidebar::Sources, checked);
    });
    transport->addWidget(_sourceToggle);
    transport->addWidget(roll);
    transport->addWidget(regions);
    roll->hide();
    regions->hide();
    _displayPanel = options;
    _displayPanel->setMinimumHeight(64);
    _displayPanel->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Ignored);
    _displayPanel->setVisible(DocumentSettings().value("spectrum/displayControls", false).toBool());
    _settingsToggle->setChecked(!_displayPanel->isHidden());
    _workspaceSplitter=new QSplitter(Qt::Vertical);_workspaceSplitter->setObjectName("spectrumWorkspaceSplitter");
    _workspaceSplitter->setChildrenCollapsible(false);_workspaceSplitter->addWidget(_displayPanel);
    _sourceArea=new QSplitter(Qt::Horizontal);
    _sourceArea->setChildrenCollapsible(false);
    _sourceColumn=new QSplitter(Qt::Vertical);
    _sourceColumn->setObjectName("studioSourceColumn");
    _sourceColumn->setMinimumWidth(224);
    _sourceColumn->setMaximumWidth(420);
    _sourceColumn->setChildrenCollapsible(false);
    _sources=new StudioSources(_sourceColumn);
    _sourceColumn->addWidget(_sources);
    _sourceArea->addWidget(_sourceColumn);
    _sourceColumn->hide();
    connect(_sourceColumn,&QSplitter::splitterMoved,this,[this]{
        if (_studio && !_compactStudio && _sourceColumn->isVisible() && _sourceColumn->height()>0)
            DocumentSettings().setValue("spectrum/studio/audioFraction",
                double(_sources->height())/_sourceColumn->height());
    });
    _sourceArea->addWidget(_workspaceSplitter);
    _sourceArea->setStretchFactor(0,0);
    _sourceArea->setStretchFactor(1,1);
    layout->addWidget(_sourceArea,1);
    connect(_sourceArea,&QSplitter::splitterMoved,this,[this]{
        if (!_compactStudio && _sources->isVisible()) DocumentSettings().setValue("spectrum/studio/sourceWidth",_sources->width());
    });
    _sources->chooseSource=[this](const QString& id,const QString& clip){chooseSource(id,clip);};
    _sources->toggle=[this](const QString& id,const QByteArray& key,bool enabled){
        auto root=referenceTransport();
        if (!root) return;
        const int index=_tracks->findData(id);
        if (index<0) return;
        QMetaObject::invokeMethod(root,"setTrackFlag",Q_ARG(QVariant,index),
                                  Q_ARG(QVariant,QString::fromLatin1(key)),Q_ARG(QVariant,enabled));
        refreshSources();
    };
    connect(_tracks,QOverload<int>::of(&QComboBox::activated),this,[this](int index){
        if (_studio) chooseSource(_tracks->itemData(index).toString(),_clip.value("id").toString());
    });
    connect(_clips,QOverload<int>::of(&QComboBox::activated),this,[this](int index){
        if (_studio) chooseSource(_track.value("id").toString(),_clips->itemData(index).toMap().value("id").toString());
    });
    connect(_workspaceSplitter,&QSplitter::splitterMoved,this,[this]{
        if (!_compactStudio && _displayPanel->isVisible()) {
            const int size=_studio?_displayPanel->width():_displayPanel->height();
            if (size>0) DocumentSettings().setValue(_studio?"spectrum/studio/settingsWidth":"spectrum/settingsHeight",size);
        }
    });
    auto updateSettingsHeight = [this] {
        _workspaceSplitter->setVisible(!_displayPanel->isHidden()||!_marksSplitter->isHidden());
        sizeSettings();
        setMinimumHeight(_display->currentIndex()==0?180:72);
    };
    connect(displayButton, &QToolButton::clicked, this, updateSettingsHeight);
    auto gridButton = new QToolButton;
    gridButton->setObjectName("spectrumGridSettings");
    gridButton->setText(tr("网格"));
    gridButton->setToolTip(tr("打开节拍网格、第一拍和偏移设置。"));
    transport->insertWidget(4, gridButton);
    connect(gridButton, &QToolButton::clicked, this, [this, options, updateSettingsHeight] {
        options->setCurrentIndex(2);
        selectSidebar(Sidebar::Settings, true);
        updateSettingsHeight();
    });
    connect(_beatControls, &SpectrumBeatControls::changed, this, [this] {
        if (!_track.value("id").toString().isEmpty())
            _grids[_track.value("id").toString()] = _beatControls->values();
        _canvas->update();
        _editor->_noteCanvas->update();
    });
    connect(_beatControls, &SpectrumBeatControls::estimateRequested, this, &SpectrumPane::estimateTempo);
    connect(_beatControls, &SpectrumBeatControls::tapRequested, this, &SpectrumPane::tapGrid);
    connect(_beatControls, &SpectrumBeatControls::firstBeatRequested, this,
            [this] { _beatControls->setFirstBeat(sourceInPlayback() ? sourcePosition() : _cursorMs); });
    connect(_beatControls, &SpectrumBeatControls::twoPointsRequested, this, [this] { selectGridPoints(true); });
    connect(_beatControls, &SpectrumBeatControls::saveRequested, this, [this] {
        if (_track.value("id").toString().isEmpty()) {
            setStatus(tr("先选择一条原曲音轨，再保存节拍网格。"));
            return;
        }
        saveMarks();
    });
    _listenTimer.setSingleShot(true);
    _listenTimer.setInterval(120);
    connect(_listenControls, &SpectrumListenControls::changed, this, [this] { _listenTimer.start(); });
    connect(&_listenTimer, &QTimer::timeout, this, [this] {
        if (ownsPlayback() && _media->property("playing").toBool()) {
            const double at = sourcePosition();
            QMetaObject::invokeMethod(_media, "stop");
            _cursorMs = at;
            playSource();
        }
    });
    connect(_displayControls, &SpectrumDisplayControls::changed, this, [this](bool analysis) {
        if (analysis) {
            _request.clear();
            viewChanged();
        } else
            recolor();
    });
    auto canvasHost = new QWidget;
    auto canvasGrid = new QGridLayout(canvasHost);
    canvasGrid->setContentsMargins(0, 0, 0, 0);
    canvasGrid->setSpacing(0);
    _canvas = new SpectrumCanvas(this);
    _overview=new SpectrumOverview(this);
    _overview->hide();
    _overview->jump=[this](double ms) {
        if (!_audioLoaded) return;
        if (!_clip.isEmpty())
            ms=qBound(_clip.value("from").toDouble(),ms,qMax(_clip.value("from").toDouble(),_clip.value("until").toDouble()-1.));
        if (_media->property("joint").toBool()) {
            setStatus(tr("一起播放时由乐谱定位。点停止后可以移动原曲播放头。"));
            return;
        }
        auto reference=referenceTransport();
        if (reference && !ownsPlayback() && _media->property("playing").toBool()) {
            if (!sourceInPlayback()) {setStatus(tr("请选择正在播放的音轨，或先停止播放。"));return;}
            QMetaObject::invokeMethod(reference,"seekAudio",Q_ARG(QVariant,ms));
        } else {
            seekSource(ms);
            if (reference && !_media->property("playing").toBool())
                QMetaObject::invokeMethod(reference,"seekAudio",Q_ARG(QVariant,ms));
        }
        _cursorMs=ms;
        suspendPlaybackFollow();
        if (!usesScoreTimeline()) _from=qMax(0.,ms-_span*.5);
        else if (_editor->score()) {
            const int tick=_clip.isEmpty()?_editor->score()->tempomap()->time2tick(ms/1000.):qRound(_alignment.tick(ms));
            _editor->_scroll->setValue(qMax(0,_editor->leftTickForAnchor(tick,sourceWidth()/2)));
        }
        _canvas->setFocus(Qt::MouseFocusReason);
        viewChanged();
    };
    canvasGrid->addWidget(_overview,0,0);
    canvasGrid->addWidget(_canvas,1,0);
    _pitchScroll = new QScrollBar(Qt::Vertical);
    _pitchScroll->setObjectName("spectrumPitchScroll");
    canvasGrid->addWidget(_pitchScroll, 1, 1);
    _timeScroll = new QScrollBar(Qt::Horizontal);
    _timeScroll->setObjectName("spectrumTimeScroll");
    canvasGrid->addWidget(_timeScroll, 2, 0);
    _marksSplitter = new QSplitter(Qt::Vertical);
    _marksSplitter->setObjectName("spectrumMarksSplitter");
    _marksSplitter->setChildrenCollapsible(false);
    _marksSplitter->addWidget(canvasHost);
    _workspaceSplitter->addWidget(_marksSplitter);
    _workspaceSplitter->setSizes({DocumentSettings().value("spectrum/settingsHeight",160).toInt(),400});
    connect(_timeScroll, &QScrollBar::valueChanged, this, [this](int value) {
        suspendPlaybackFollow();
        if (!usesScoreTimeline())
            _from = value;
        else
            _editor->_scroll->setValue(value);
        viewChanged();
    });
    connect(_pitchScroll, &QScrollBar::valueChanged, this, [this](int value) {
        const double span = _high - _low;
        _high = 128 - value / 100.;
        _low = _high - span;
        viewChanged();
    });
    _target = new SpectrumLabel;
    _target->setObjectName("spectrumInputTarget");
    _target->setMinimumWidth(0);
    _target->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    auto footer = new QBoxLayout(QBoxLayout::TopToBottom);
    footer->setObjectName("spectrumFooter");
    layout->addLayout(footer);
    footer->addWidget(_target);
    auto bottomHost = new QWidget;
    bottomHost->setObjectName("spectrumMarkTools");
    auto bottom = new ControlFlowLayout(bottomHost);
    _status = new SpectrumLabel(tr("先在原曲参考中打开音频。"));
    _status->setObjectName("spectrumStatus");
    _status->setWordWrap(true);
    _status->setMaximumHeight(fontMetrics().lineSpacing() * 2 + 4);
    _status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    footer->addWidget(_status);
    auto mark = new QToolButton;
    mark->setObjectName("transcriptionMark");
    mark->setText(tr("标注这个音"));
    setComponentToolIcon(mark, "pencil");
    mark->setEnabled(false);
    mark->setToolTip(tr("保存点击选中的音高和时间；鼠标移动后仍保留刚才的选择。"));
    connect(mark, &QToolButton::clicked, this, &SpectrumPane::markPitch);
    bottom->addWidget(mark);
    _toMidi = new QToolButton;
    _toMidi->setText(tr("放入临时轨"));
    _toMidi->setObjectName("studioSendToMidi");
    _toMidi->setToolTip(tr("单击取音时从落点开始，先放半拍。选了标注就采用标注的起止。放入后可在卷帘里改，Ctrl+Z 撤销。"));
    setComponentToolIcon(_toMidi, "midi");
    _toMidi->setVisible(false);
    _toMidi->setEnabled(false);
    connect(_toMidi,&QToolButton::clicked,this,&SpectrumPane::sendToScratchTrack);
    bottom->addWidget(_toMidi);
    auto remove = new QToolButton;
    remove->setText(tr("删除选中标注"));
    setComponentToolIcon(remove, "delete");
    remove->setObjectName("spectrumDeleteMarks");
    connect(remove, &QToolButton::clicked, this, [this] {
        QSet<QString> ids;
        for (auto item : _marks->selectedItems())
            ids.insert(item->data(Qt::UserRole).toString());
        for (int i = _annotations.size() - 1; i >= 0; --i)
            if (ids.contains(_annotations[i].toMap().value("id").toString()))
                _annotations.removeAt(i);
        saveMarks();
    });
    bottom->addWidget(remove);
    _marksToggle = new QToolButton;
    _marksToggle->setObjectName("spectrumMarksToggle");
    _marksToggle->setCheckable(true);
    _marksToggle->setChecked(DocumentSettings().value("spectrum/showMarks", true).toBool());
    _marksToggle->setToolTip(tr("展开或收起已经保存的音高标注。拖动频谱与列表之间的分隔条可调整高度。"));
    connect(_marksToggle, &QToolButton::clicked, this, [this](bool checked) {
        DocumentSettings().setValue("spectrum/showMarks", checked);
        updateMarksVisibility();
    });
    bottom->addWidget(_marksToggle);
    footer->addWidget(bottomHost);
    _marks = new QListWidget;
    _marks->setObjectName("transcriptionMarks");
    _marks->setSelectionMode(QAbstractItemView::ExtendedSelection);
    _marks->setMinimumHeight(28);
    _marks->setMinimumWidth(0);
    _marks->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    _marks->setToolTip(tr("点击标注可定位与试音，按住 Ctrl 选择多个音高后输入为和弦。"));
    _marksSplitter->addWidget(_marks);
    _marksSplitter->setStretchFactor(0, 5);
    _marksSplitter->setStretchFactor(1, 1);
    _marksSplitter->setSizes({400, 80});
    const auto markSizes = DocumentSettings().value("spectrum/marksSplitter").toByteArray();
    if (!markSizes.isEmpty())
        _marksSplitter->restoreState(markSizes);
    connect(_marksSplitter, &QSplitter::splitterMoved, this, [this] {
        DocumentSettings().setValue("spectrum/marksSplitter", _marksSplitter->saveState());
    });
    connect(_marks, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        auto m = item->data(Qt::UserRole + 1).toMap();
        _pickMs = m.value("ms").toDouble();
        _cursorMs = _pickMs;
        _pickFrequency = m.value("frequency", 440).toDouble();
        _listenControls->setFrequency(_pickFrequency);
        _hasPick = true;
        _cursorPitch = 69. + 12. * std::log2(m.value("frequency", 440).toDouble() / _tuning->value());
        if (_clip.isEmpty())
            _from = qMax(0., _cursorMs - _span / 2);
        seekSource(_cursorMs);
        _editor->auditionPitch(inputPitch(m));
        viewChanged();
    });
    connect(_marks, &QListWidget::itemSelectionChanged, this, &SpectrumPane::updateActions);
    _requestTimer.setSingleShot(true);
    _requestTimer.setInterval(90);
    connect(&_requestTimer, &QTimer::timeout, this, &SpectrumPane::requestVisible);
    connect(workflowContext(), &WorkflowContext::activeScoreChanged, this, &SpectrumPane::scoreChanged);
    connect(documentUiState(),&DocumentUiState::captureRequested,this,[this](Score* score){
        if(score&&_editor->score()&&score->masterScore()==_editor->score()->masterScore())captureDocumentState();
    });
    connect(_tracks, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        const auto tracks = _media->property("tracks").toList();
        const auto previousTrack = _track.value("id");
        const auto previousClip = _clip;
        _track = index >= 0 && index < tracks.size() ? tracks[index].toMap() : QVariantMap();
        _clips->setEnabled(!_track.isEmpty());
        if (index >= 0 && index < tracks.size() && _media->property("selectedTrack").toInt() != index)
            _media->setProperty("selectedTrack", index);
        const auto path = _track.value("path").toString();
        if (previousTrack!=_track.value("id")) _hasPick=false;
        if (path != _path) {
            cancelPointer();
            _path = path;
            selectGridPoints(false);
            _followSuspended = false;
            _editingMark.clear();
            _browseImage = {};
        _image = QImage();
            _rawImage = QImage();
            _info.clear();
            _request.clear();
            _from = 0;
            _a = _b = -1;
            _cursorMs = 0;
            _hasPick = false;
            if (_session)
                QMetaObject::invokeMethod(_session, "cancel");
            setStatus(_path.isEmpty() ? tr("在原曲参考中选择音频。") : tr("正在读取选中的音轨…"));
            if (ownsPlayback())
                QMetaObject::invokeMethod(_media, "stop");
            if (_audio) {
                QMetaObject::invokeMethod(_audio, "pause");
                _audioLoaded = false;
                _metadataCancelled = false;
                if (!_path.isEmpty())
                    QMetaObject::invokeMethod(_audio, "open", Q_ARG(QString, _path));
            }
        }
        QSignalBlocker block(_clips);
        _clips->clear();
        _clips->addItem(tr("整条录音 · 原曲时间"), QVariantMap());
        for (auto c : _track.value("associations").toList()) {
            auto a = c.toMap();
            _clips->addItem(tr("对齐 · %1").arg(a.value("name", tr("对应片段")).toString()), a);
        }
        int selected = 0;
        const bool resuming=_pendingNavigation.contains("clip") &&
            _pendingNavigation.value("track")==_track.value("id");
        const auto savedView = resuming ? _pendingNavigation.value("clip").toString()
                                        : DocumentSettings(_editor->score()).value(timeViewKey()).toString();
        for (int i = 1; i < _clips->count(); ++i)
            if (!savedView.isEmpty() && _clips->itemData(i).toMap().value("id").toString() == savedView) {
                selected = i;
                break;
            }
        if (!resuming && previousTrack==_track.value("id") && !previousClip.isEmpty()) {
            for (int i=1;i<_clips->count();++i) {
                const auto c=_clips->itemData(i).toMap();
                if ((!previousClip.value("id").toString().isEmpty() &&
                      c.value("id")==previousClip.value("id")) || c==previousClip) {
                    selected=i;
                    break;
                }
            }
        }
        _clips->setCurrentIndex(selected);
        setCurrentClip(_clips->currentData().toMap());
        if (_studio) refreshSources();
        _request.clear();
        if (previousTrack != _track.value("id"))
            restoreGrid();
        refreshMarks();
        updateActions();
        if(_chordControls)_chordControls->setContext(_editor->score(),_track,_path);
        viewChanged();
    });
    connect(_clips, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
        setCurrentClip(_clips->currentData().toMap());
        if (_studio) refreshSources();
        DocumentSettings().setValue(timeViewKey(), _clip.value("id").toString());
        _request.clear();
        if (!_clip.isEmpty())
            fitTimeRange();
        viewChanged();
    });
    connect(_tool, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SpectrumPane::cancelPointer);
    connect(_display, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int n) {
        cancelPointer();
        if (!_standalone) DocumentSettings().setValue("spectrum/display", n);
        updateMarksVisibility();
        if (_studio) settleEditorAreaLayout(_editor);
        recolor();
        setMinimumHeight(n == 1 ? 126 : 180);
        viewChanged();
        _editor->invalidateVisual();
        if (n == 1)
            QTimer::singleShot(0, this, [this] {
                const auto &v = _editor->_viewport;
                _editor->_viewport.topPitch =
                    v.pitchAtIndex(v.pitchIndex(_cursorPitch + _transpose->value()) +
                                   _editor->_noteCanvas->height() / (2 * v.rowHeight) - .5);
                _editor->invalidateVisual();
            });
    });
    connect(_preset, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int n) {
        DocumentSettings().setValue("spectrum/preset", n);
        viewChanged();
    });
    connect(_tuning, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double n) {
        DocumentSettings().setValue("spectrum/tuning", n);
        if (_hasPick)
            _cursorPitch = 69. + 12. * std::log2(_pickFrequency / n);
        viewChanged();
    });
    connect(_transpose, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int n) {
        DocumentSettings().setValue("spectrum/transpose", n);
        refreshMarks();
        _canvas->update();
        _editor->_noteCanvas->update();
    });
    connect(_speed, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) { _listenTimer.start(); });
    connect(_editor->_scroll, &QScrollBar::valueChanged, this, [this] {
        if (usesScoreTimeline() && !_editor->_automaticScroll)
            suspendPlaybackFollow();
        viewChanged();
    });
    updateMarksVisibility();
    setMinimumHeight(_display->currentIndex() == 1 ? 126 : 180);
    applyAppearance();
    installEventFilter(this);
    for (auto widget : findChildren<QWidget *>())
        widget->installEventFilter(this);
}
void SpectrumPane::setStatus(const QString &text) {
    _status->setText(text);
    _status->setToolTip(text);
}
int SpectrumPane::sourceWidth() const {
    return _display->currentIndex() == 1 ? _editor->_noteCanvas->width() : _canvas->width();
}
int SpectrumPane::plotWidth() const {
    return qMax(1, sourceWidth() - gutter - PerformanceViewport::rightMargin);
}
QString SpectrumPane::timeViewKey() const {
    const auto identity = (_track.value("id").toString() + "\n" + _path).toUtf8();
    return "spectrum/timeView/" + QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex();
}
void SpectrumPane::fitTimeRange() {
    suspendPlaybackFollow();
    if (!_clip.isEmpty()) {
        if (!_editor->score())
            return;
        const int from = _clip.value("start").toInt(), until = _clip.value("end").toInt();
        const auto score = _editor->score();
        const double units = _editor->comparisonTimeActive()
            ? 2. * (score->tempomap()->tick2time(until) - score->tempomap()->tick2time(from))
            : double(until - from) / DIVISION;
        if (units <= 0)
            return;
        _editor->pauseFollow();
        _editor->_viewport.pixelsPerQuarter = qBound(.01, plotWidth() / units, 1000.);
        _editor->surfaceResized(PerformanceSurface::Parameter);
        _editor->_scroll->setValue(from);
        _editor->invalidateVisual();
    } else if (_audio && _audio->property("duration").toDouble() > 0) {
        const double span = qBound(250., _audio->property("duration").toDouble(), 86400000.);
        if (_display->currentIndex() == 1 && _editor->score()) {
            auto tempo=_editor->score()->tempomap();
            const double begin=qMax(0.,_cursorMs-span/2),end=qMin(_audio->property("duration").toDouble(),begin+span);
            const int first=tempo->time2tick(begin/1000.),last=tempo->time2tick(end/1000.);
            const double units=_editor->comparisonTimeActive()?2.*(end-begin)/1000.:double(last-first)/DIVISION;
            if(units>0){_editor->_viewport.pixelsPerQuarter=qBound(.01,plotWidth()/units,1000.);_editor->surfaceResized(PerformanceSurface::Notes);_editor->_scroll->setValue(first);_editor->invalidateVisual();}
        }else {_span=span;_from=qMax(0.,_cursorMs-_span/2);}
    }
    viewChanged();
}
bool SpectrumPane::showRollNotes() const {
    return !isVisible() || _display->currentIndex() != 1 ||
           _displayControls->values().value("showNotes", true).toBool();
}
void SpectrumPane::recolor() {
    const auto values=_displayControls->values();QVariantMap colors;
    for(const auto& key:QStringList{"palette","gain","contrast","opacity","middle","high"})colors.insert(key,values.value(key));
    const bool overlay=_display->currentIndex()==1;
    if(_coloredRaw!=_rawImage.cacheKey() || _coloredStyle!=colors || _coloredOverlay!=overlay) {
        _browseImage = {};
        _image=colorSpectrum(_rawImage,values,overlay);_coloredRaw=_rawImage.cacheKey();_coloredStyle=colors;_coloredOverlay=overlay;
    }
    _canvas->update();
    _editor->_noteCanvas->update();
}
void SpectrumPane::syncScrollBars() {
    QSignalBlocker horizontal(_timeScroll), vertical(_pitchScroll);
    if (!usesScoreTimeline()) {
        const int duration = qBound(0., _audio ? _audio->property("duration").toDouble() : 0., 2147480000.);
        _timeScroll->setRange(0, qMax(0, duration - qRound(_span)));
        _timeScroll->setPageStep(qRound(_span));
        _timeScroll->setSingleStep(qMax(1, qRound(_span / 20)));
        _from = qBound(0., _from, double(_timeScroll->maximum()));
        _timeScroll->setValue(qRound(_from));
    } else {
        _timeScroll->setRange(_editor->_scroll->minimum(), _editor->_scroll->maximum());
        _timeScroll->setPageStep(_editor->_scroll->pageStep());
        _timeScroll->setValue(_editor->_scroll->value());
    }
    const double span = _high - _low;
    _pitchScroll->setRange(0, qRound((128 - span) * 100));
    _pitchScroll->setPageStep(qRound(span * 100));
    _pitchScroll->setSingleStep(100);
    _pitchScroll->setValue(qRound((128 - _high) * 100));
}
bool SpectrumPane::eventFilter(QObject *object, QEvent *event) {
    if ((object == this || object == _canvas) &&
        (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::UngrabMouse))
        cancelPointer();
    if(object==_canvas && event->type()==QEvent::Leave)clearHover();
    if ((object == this || object == _canvas) && _dragButton != Qt::NoButton &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        if (event->type() == QEvent::KeyPress) cancelPointer();
        event->accept();
        return true;
    }
    if (object == this && _displayControls &&
        (event->type() == QEvent::ParentChange ||
         (event->type() == QEvent::DynamicPropertyChange &&
          static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "kumoDetachedArea")))
        applyAppearance();
    if (isVisible() && event->type() == QEvent::KeyPress && (object == _canvas || object == _marks)) {
        auto key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape && _selectingGridPoints) {
            selectGridPoints(false);
            setStatus(tr("已取消选择拍点。"));
            event->accept();
            return true;
        }
        if (key->key() == Qt::Key_Delete && key->modifiers() == Qt::NoModifier &&
            (_tool->currentIndex() == 3 || object == _marks)) {
            if (auto remove = findChild<QToolButton *>("spectrumDeleteMarks"))
                remove->click();
            event->accept();
            return true;
        }
    }
    if (isVisible() && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress ||
                        event->type() == QEvent::KeyRelease)) {
        auto key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Space &&
            (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::ShiftModifier) &&
            !qobject_cast<QLineEdit *>(object)) {
            event->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
                if (key->modifiers() == Qt::ShiftModifier)
                    tapGrid();
                else if (!_studio || !studioPlayKey())
                    playSource();
            }
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}
void SpectrumPane::restoreGrid() {
    if (_beatControls)
        _beatControls->restore(_grids.value(_track.value("id").toString()).toMap());
}
void SpectrumPane::tapGrid() {
    const bool playing = sourceInPlayback();
    _beatControls->tap(playing ? sourcePosition() : _cursorMs, playing);
    _canvas->update();
    _editor->_noteCanvas->update();
}
void SpectrumPane::selectGridPoints(bool start) {
    if (start && _path.isEmpty()) {
        setStatus(tr("先选择原曲音轨，再选拍点。"));
        return;
    }
    _selectingGridPoints = start;
    _firstGridPoint = -1;
    if (start) {
        QWidget* surface = _display->currentIndex() == 1
            ? static_cast<QWidget*>(_editor->_noteCanvas) : _canvas;
        surface->setFocus(Qt::OtherFocusReason);
        setStatus(tr("在频谱图上点击起始拍。按 Esc 取消。"));
    }
}
void SpectrumPane::estimateTempo() {
    if (!_session || _path.isEmpty()) {
        setStatus(tr("先选择原曲音轨，再估计速度。"));
        return;
    }
    const double duration = _audio ? _audio->property("duration").toDouble() : 0.;
    const double from = _a >= 0 && _b > _a ? _a : qMax(0., timeAtX(gutter)),
                 until = _a >= 0 && _b > _a ? _b : qMin(duration, from + qBound(4000., _span, 120000.));
    const QVariantMap request{{"path", _path}, {"from", from}, {"until", until}};
    QMetaObject::invokeMethod(_session, "estimateTempo", Q_ARG(QVariantMap, request));
}
void SpectrumPane::tempoStateChanged() {
    _beatControls->setBusy(_session && _session->property("tempoBusy").toBool());
}
void SpectrumPane::tempoReady(const QVariantMap &result) {
    _beatControls->setCandidates(result);
    _canvas->update();
    _editor->_noteCanvas->update();
}
void SpectrumPane::paintGrid(QPainter &p, const QRectF &bounds) {
    const auto values = _beatControls->values();
    if (!values.value("visible").toBool())
        return;
    auto draw = [&](double x, bool bar, const QString &label) {
        if (x < gutter || x > bounds.right())
            return;
        p.setPen(QPen(QColor(210, 222, 235, bar ? 150 : 65), bar ? 1.2 : .7));
        p.drawLine(QPointF(x, 0), QPointF(x, bounds.height()));
        if (bar) {
            p.setPen(QColor(225, 233, 240));
            p.drawText(QPointF(x + 3, 12), label);
        }
    };
    if (values.value("source").toInt() == 1 && !_clip.isEmpty()) {
        const int from = _editor->tickForX(gutter, false), until = _editor->tickForX(bounds.right(), false);
        int drawn = 0;
        auto measure = std::lower_bound(_editor->_measures.cbegin(), _editor->_measures.cend(), from,
                                        [](const auto &m, int tick) { return m.until <= tick; });
        for (; measure != _editor->_measures.cend() && measure->from <= until && drawn < 1000; ++measure)
            for (int tick = measure->from; tick < measure->until && drawn < 1000;
                 tick += qMax(1, measure->beat)) {
                if (tick < from)
                    continue;
                ++drawn;
                const double x = _editor->xForTick(tick, false);
                draw(x, tick == measure->from, QString::number(measure->bar + 1));
            }
        return;
    }
    const double interval = 60000. / values.value("bpm", 120.).toDouble() * 4 /
                            values.value("denominator", 4).toInt(),
                 first = values.value("firstBeat", 0.).toDouble() + values.value("offset", 0).toInt();
    const int numerator = values.value("numerator", 4).toInt();
    const double from = timeAtX(gutter), until = timeAtX(bounds.right());
    if (interval <= 0 || until <= from)
        return;
    const qint64 start = qint64(std::floor((from - first) / interval)),
                 end = qint64(std::ceil((until - first) / interval));
    const int stride =
        end - start > 500 ? qMax(1, int(std::ceil(double(end - start) / 500 / numerator)) * numerator) : 1;
    for (qint64 index = start - start % stride; index <= end; index += stride) {
        const double ms = first + index * interval;
        if (ms < 0)
            continue;
        const bool bar = index % numerator == 0;
        draw(xAtTime(ms), bar, index >= 0 ? QString::number(index / numerator + 1) : QString());
    }
}
QVariantMap SpectrumPane::pitchMark() const {
    QVariantMap identity;
    if (_audio)
        QMetaObject::invokeMethod(_audio, "identity", Q_RETURN_ARG(QVariantMap, identity));
    return {{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {"trackId", _track.value("id")},
            {"identity", identity},
            {"path", _path},
            {"ms", _pickMs},
            {"pickedMs", _pickMs},
            {"frequency", _pickFrequency},
            {"originalFrequency", _pickFrequency},
            {"pitch", qBound(0, qRound(_cursorPitch) + _transpose->value(), 127)},
            {"tuning", _tuning->value()},
            {"transpose", _transpose->value()}};
}
void SpectrumPane::selectMark(const QString &id) {
    for (auto item : _marks->findItems("*", Qt::MatchWildcard)) {
        item->setSelected(item->data(Qt::UserRole).toString() == id);
    }
    updateActions();
}
QVariantMap SpectrumPane::pickedInterval() const {
    auto mark = pitchMark();
    auto info = _info;
    info["tuning"] = _tuning->value();
    info["fftSize"] = _request.value("fftSize");
    const auto extent = estimateSpectrumExtent(_rawImage, info, _pickMs, _pickFrequency);
    for (auto i = extent.cbegin(); i != extent.cend(); ++i)
        mark[i.key()] = i.value();
    return mark;
}
void SpectrumPane::markPitch() {
    if (_path.isEmpty() || !_editor->score())
        return;
    auto mark = pickedInterval();
    _annotations.append(mark);
    saveMarks();
    selectMark(mark.value("id").toString());
}
void SpectrumPane::sendToScratchTrack()
{
    if (!_editor->_midiTracks || !_audio || !_toMidi->isEnabled()) return;
    QVariantList intervals;
    for (auto item : _marks->selectedItems()) intervals.append(item->data(Qt::UserRole+1));
    // A single pick is a point in time. Sustained harmonics can extend well
    // outside the attack under the pointer. Use extents only for marked notes.
    if (intervals.isEmpty() && _hasPick) intervals.append(pitchMark());
    const double duration=_audio->property("duration").toDouble();
    const double halfBeat=30000./qMax(1.,_beatControls->values().value("bpm",120.).toDouble());
    QVariantList notes;
    for (const auto& entry : intervals) {
        const auto mark=entry.toMap();
        const int pitch=inputPitch(mark);
        const double from=mark.value("ms").toDouble();
        double until=mark.value("until").toDouble();
        if (until<=from) until=from+halfBeat;
        until=qMin(duration,until);
        if (from<0 || until<=from || pitch<0 || pitch>127) {
            setStatus(tr("请核对选中标注的起止位置和移调后的音高。"));
            return;
        }
        notes.append(QVariantMap{{"pitch",pitch},{"start",from/1000.},{"end",until/1000.}});
    }
    if (!_sourceToggle->isChecked()) _sourceToggle->click();
    const QString name=_clip.isEmpty()?_track.value("name").toString():_clip.value("name").toString();
    setStatus(_editor->_midiTracks->addSpectrumPicks(_track.value("id").toString(),
            _clip.value("id").toString(),name,notes));
    _canvas->update();
}
void SpectrumPane::finishDrawnMark() {
    _drawingMark = false;
    _canvas->update();
    _editor->_noteCanvas->update();
    double from = qMin(_drawStart, _drawEnd), until = qMax(_drawStart, _drawEnd);
    if (until - from < 20)
        return;
    auto mark = pitchMark();
    int previous = -1;
    if (!_editingMark.isEmpty()) {
        for (int i = 0; i < _annotations.size(); ++i)
            if (_annotations[i].toMap().value("id").toString() == _editingMark) {
                previous = i;
                mark = _annotations[i].toMap();
                break;
            }
        if (previous < 0)
            return;
    }
    mark["ms"] = from;
    mark["until"] = until;
    mark["frequency"] = _drawFrequency;
    mark["originalFrequency"] = _drawOriginal;
    mark["pitch"] =
        qBound(0, qRound(69 + 12 * std::log2(_drawFrequency / _tuning->value())) + _transpose->value(), 127);
    mark["durationSource"] = "drawn";
    mark["manual"] = true;
    _hasPick = true;
    _pickMs = from;
    _pickFrequency = _drawFrequency;
    _cursorPitch = 69 + 12 * std::log2(_drawFrequency / _tuning->value());
    if (previous < 0)
        _annotations.append(mark);
    else
        _annotations[previous] = mark;
    saveMarks();
    selectMark(mark.value("id").toString());
}
void SpectrumPane::updateInputTarget() {
    if (!_target)
        return;
    auto score = _editor->score();
    auto segment = score ? score->inputState().segment() : nullptr;
    int track = score ? score->inputState().track() : -1;
    if (score && !score->noteEntryMode()) {
        const auto selected = score->selection().firstChordRest();
        segment = selected ? selected->segment() : nullptr;
        track = selected ? selected->track() : -1;
    }
    if (!score || !segment || track < 0) {
        _target->setText(tr("写入位置：先在乐谱中选择音符或休止符。"));
        return;
    }
    const auto &input = score->inputState();
    auto measure = segment->measure();
    const QString text = tr("写入：第 %1 小节 · 谱表 %2 · 声部 %3 · %4")
                             .arg(measure ? measure->no() + 1 : 1)
                             .arg(track / 4 + 1)
                             .arg(track % 4 + 1)
                             .arg(_durationFromMark && _durationFromMark->isChecked()
                                      ? tr("按标注长度估计时值")
                                      : input.duration().type() == TDuration::DurationType::V_INVALID
                                            ? tr("输入时选择时值") : input.duration().durationTypeUserName());
    _target->setText(text);
    _target->setToolTip(text);
}
void SpectrumPane::ensureSessions() {
    if (_session)
        return;
    _media = referenceProject();
    connect(_media, SIGNAL(tracksChanged()), this, SLOT(refreshTracks()));
    connect(_media, SIGNAL(changed()), this, SLOT(projectChanged()));
    _session = createReferenceSpectrum(this);
    _session->setObjectName("transcriptionSpectrumSession");
    connect(_session, SIGNAL(changed()), this, SLOT(spectrumChanged()));
    connect(_session, SIGNAL(tempoStateChanged()), this, SLOT(tempoStateChanged()));
    connect(_session, SIGNAL(tempoReady(QVariantMap)), this, SLOT(tempoReady(QVariantMap)));
    _audio = createReferenceMedia(this);
    _audio->setProperty("waveformEnabled", false);
    connect(_audio, SIGNAL(changed()), this, SLOT(audioChanged()));
    if (!_session->property("available").toBool()) {
        setStatus(_session->property("status").toString());
        for (const char *name : {"transcriptionInput", "transcriptionMark"})
            if (auto button = findChild<QToolButton *>(name))
                button->setEnabled(false);
    }
}
QString SpectrumPane::settingsVisibleKey() const {
    return _studio ? "spectrum/studio/displayControls" : "spectrum/displayControls";
}
// Narrow windows leave the canvas open. Tracks and settings then share one
// slot, without changing the two independent choices in the wide workspace.
constexpr int studioDualSidebarWidth = 1500;

void SpectrumPane::selectSidebar(Sidebar side, bool visible) {
    DocumentSettings settings(_editor->score());
    const bool tracks = side == Sidebar::Sources;
    if (_compactStudio)
        settings.setValue(_standalone ? "spectrum/studio/floatingPanel" : "spectrum/studio/narrowPanel", visible ? (tracks ? "tracks" : "settings") : "none");
    else
        settings.setValue(tracks ? QStringLiteral("spectrum/studio/sourceList") : settingsVisibleKey(), visible);
    restoreSidebars();
}

void SpectrumPane::restoreSidebars() {
    DocumentSettings settings(_editor->score());
    _compactStudio = _studio && width() < studioDualSidebarWidth;
    const auto side = settings.value(_standalone ? "spectrum/studio/floatingPanel" : "spectrum/studio/narrowPanel",
        settings.value("spectrum/studio/sourceList", false).toBool() ? "tracks" :
        width() >= 1080 && settings.value(settingsVisibleKey(), true).toBool() ? "settings" : "none").toString();
    const bool sources = _compactStudio ? side == "tracks"
        : _studio && settings.value("spectrum/studio/sourceList", _editor->window()->width() >= 1580).toBool();
    const bool options = _compactStudio ? side == "settings"
        : settings.value(settingsVisibleKey(), _studio).toBool();
    showSources(sources);
    _settingsToggle->setChecked(options);
    _displayPanel->setVisible(options);
    updateMarksVisibility();
    sizeSettings();
}

void SpectrumPane::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (_studio && _compactStudio != (width() < studioDualSidebarWidth))
        restoreSidebars();
    if (_studio) updateStudioStrip();
}

void SpectrumPane::sizeSettings() {
    if (_displayPanel->isHidden()) return;
    if (_studio) {
        const int left = _sourceColumn->isHidden() ? 0 : _sourceColumn->width() + _sourceArea->handleWidth();
        const int available = qMax(0, width() - left - _workspaceSplitter->handleWidth());
        const int preferred = _compactStudio ? 332 : DocumentSettings().value("spectrum/studio/settingsWidth",344).toInt();
        const int w = qBound(220, preferred, qMax(220, available - qRound(width() * .55) - style()->pixelMetric(QStyle::PM_ScrollBarExtent)));
        _workspaceSplitter->setSizes({available-w,w});
    } else {
        const int h=DocumentSettings().value("spectrum/settingsHeight",160).toInt();
        _workspaceSplitter->setSizes({h,qMax(80,_workspaceSplitter->height()-h)});
    }
}
void SpectrumPane::syncOverview() {
    auto reference=referenceTransport();
    auto obj=reference ? reference->property("media") : QVariant();
    auto media=obj.canConvert<QJSValue>() ? obj.value<QJSValue>().toQObject() : obj.value<QObject*>();
    if (!media || !_audioLoaded || !reference || reference->property("selectedTrack").toInt()!=_tracks->currentIndex()) {
        _overview->hide();
        return;
    }
    _overview->bind(media);
    _overview->setRange(timeAtX(gutter),timeAtX(gutter+plotWidth()));
    _overview->setPosition(_sourceWasPlaying ? _lastAudioMs : _cursorMs);
    _overview->show();
}
void SpectrumPane::showSources(bool on) {
    DocumentSettings settings;
    _sourceToggle->setChecked(on);
    // Folding the sidebar changes only the list, not MIDI editing or monitoring.
    if (_editor->_midiTracks)
        _editor->_midiTracks->setStudioColumn(_studio ? _sourceColumn : nullptr);
    _sourceColumn->setVisible(on);
    _tracks->setVisible(!on);
    _clips->setVisible(!on);
    if (on) {
        const int w=_compactStudio ? 244 : qBound(224,settings.value("spectrum/studio/sourceWidth",256).toInt(),420);
        const double fraction=qBound(.15,settings.value("spectrum/studio/audioFraction",.46).toDouble(),.85);
        _sourceColumn->setSizes({qRound(fraction*1000),qRound((1.-fraction)*1000)});
        _sourceArea->setSizes({w,qMax(360,width()-w)});
        refreshSources();
    }
}
void SpectrumPane::refreshSources() {
    if (!_studio || _sourceColumn->isHidden() || !_media) return;
    auto rows=_media->property("tracks").toList();
    // The live mix can change before the document is written at playback stop.
    if (auto reference=referenceTransport()) {
        auto live=reference->property("tracks").value<QJSValue>().toVariant().toList();
        if (!live.isEmpty()) rows=live;
    }
    _sources->refresh(rows,_track.value("id").toString(),_clip.value("id").toString());
}
void SpectrumPane::chooseSource(const QString& id,const QString& clip) {
    auto root=referenceTransport(true);
    if (!root || id.isEmpty()) return;
    auto tracks=root->property("tracks").value<QJSValue>().toVariant().toList();
    const int index=_tracks->findData(id);
    if (index<0 || tracks.value(index).toMap().value("id")!=id) return;
    if (root->property("selectedTrack").toInt()!=index)
        QMetaObject::invokeMethod(root,"selectTrack",Q_ARG(QVariant,index));
    if (_tracks->currentIndex()!=index) _tracks->setCurrentIndex(index);
    int alignment=0;
    if (!clip.isEmpty()) {
        for(int i=1;i<_clips->count();++i)
            if (_clips->itemData(i).toMap().value("id")==clip) { alignment=i; break; }
        if (alignment==0) return;
        const auto links=root->property("associations").value<QJSValue>().toVariant().toList();
        for (int i=0;i<links.size();++i) {
            const auto link=links.at(i).toMap();
            if (link.value("id")!=clip) continue;
            const bool keepPosition=_media->property("playing").toBool();
            QMetaObject::invokeMethod(root,"focusAssociation",Q_ARG(QVariant,i),Q_ARG(QVariant,keepPosition));
            if (!keepPosition) _cursorMs=link.value("from").toDouble();
            break;
        }
    }
    _clips->setCurrentIndex(alignment);
    refreshSources();
    viewChanged();
}
void SpectrumPane::setStudioWorkspace(bool on) {
    auto roll=findChild<QToolButton*>("studioRoll");
    if (auto notes=_editor->findChild<QWidget*>("performanceNotesArea"))
        roll->setChecked(!notes->isHidden());
    if (_studio==on) { if (on) updateStudioStrip(); return; }
    _studio=on;
    _sourceToggle->setVisible(on);
    _toMidi->setVisible(on);
    _displayControls->setStudio(on);
    roll->setVisible(on);
    findChild<QToolButton*>("studioRegions")->setVisible(on);
    auto speed=findChild<QWidget*>("spectrumSpeed");
    auto transport=findChild<QHBoxLayout*>("spectrumPlaybackRow");
    auto footer = findChild<QBoxLayout*>("spectrumFooter");
    auto marks = findChild<QWidget*>("spectrumMarkTools");
    auto insert = findChild<QToolButton*>("transcriptionInput");
    auto grid = findChild<QToolButton*>("spectrumGridSettings");
    auto extras = findChild<QWidget*>("spectrumDisplayExtras");
    if (!extras) {
        extras = new QWidget(_displayControls);
        extras->setObjectName("spectrumDisplayExtras");
        new ControlFlowLayout(extras);
        static_cast<QGridLayout*>(_displayControls->layout())->addWidget(extras, 9, 0, 1, 3);
    }
    extras->setVisible(on);
    auto scroll = findChild<QScrollArea*>("spectrumToolsScroll");
    scroll->setSizePolicy(QSizePolicy::Expanding, on ? QSizePolicy::Maximum : QSizePolicy::Preferred);
    footer->setDirection(on ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    footer->setSpacing(on ? 8 : 3);
    _status->setWordWrap(!on);
    marks->setSizePolicy(on ? QSizePolicy::Fixed : QSizePolicy::Preferred, QSizePolicy::Preferred);
    // These are the same live widgets in both layouts. Restore their initial
    // order when leaving Studio; no alternate actions or playback state.
    const QList<QWidget*> leading{_play, _follow, _returnToPlayback, _loop, grid};
    const QList<QWidget*> trailing{_sourceToggle, roll, findChild<QToolButton*>("studioRegions")};
    for (auto c : _controls) _tools->removeWidget(c);
    _tools->removeWidget(_fitTime);
    _tools->setSpacing(on ? 4 : 5);
    if (on) {
        for (auto c : leading) _tools->addWidget(c);
        _tools->addWidget(speed);
        _tools->addWidget(_sourceToggle);
        for (auto c : _controls) {
            if (c == speed) continue;
            if (c == _tuning || c == _transpose || c == _harmonics) {
                extras->layout()->addWidget(c);
                c->show();
            } else if (c == insert) {
                footer->insertWidget(2, c);
                c->show();
            } else {
                _tools->addWidget(c);
                if (c == _clips) _tools->addWidget(_fitTime);
            }
        }
        _tools->addWidget(roll);
        _tools->addWidget(trailing.back());
        for (auto c : trailing) c->show();
        _fitTime->show();
        speed->show();
        footer->setStretch(0, 3);
        footer->setStretch(1, 5);
        grid->show();
        _follow->show();
        _returnToPlayback->show();
        _loop->show();
    } else {
        for (int i=0; i<leading.size(); ++i) {
            transport->insertWidget(i, leading[i]);
            leading[i]->show();
        }
        for (auto c : trailing) {
            transport->addWidget(c);
            c->hide();
        }
        for (auto c : _controls) {
            _tools->addWidget(c);
            if (c==_clips) _tools->addWidget(_fitTime);
        }
        for (auto c : QList<QWidget*>{insert, _tuning, _transpose, _harmonics}) c->show();
        footer->setStretch(0, 0);
        footer->setStretch(1, 0);
        _target->show();
        _tracks->setMaximumWidth(240);
        _clips->setMaximumWidth(280);
        speed->setFixedWidth(224);
    }
    _workspaceSplitter->setOrientation(on ? Qt::Horizontal : Qt::Vertical);
    _workspaceSplitter->insertWidget(0,on?static_cast<QWidget*>(_marksSplitter):_displayPanel);
    _displayPanel->setSizePolicy(on ? QSizePolicy::Ignored : QSizePolicy::Expanding,QSizePolicy::Ignored);
    _displayPanel->setMinimumWidth(on?220:0);
    _workspaceSplitter->setStretchFactor(0,on?1:0);
    _workspaceSplitter->setStretchFactor(1,on?0:1);
    if (!on) _overview->hide();
    restoreSidebars();
    applyAppearance();
    viewChanged();
}
void SpectrumPane::updateStudioStrip() {
    // An independent window must remain usable with the main window behind it.
    const bool embedded = _studio && !_standalone && window() == mscore;
    auto detach = findChild<QToolButton*>("spectrumDetach");
    detach->setText(_standalone ? tr("放回编辑器") : tr("独立频谱"));
    detach->setToolTip(detach->text());
    detach->setAccessibleName(detach->text());
    if (embedded) { detach->setText(tr("拆出")); if (detach->icon().isNull()) setComponentToolIcon(detach, "panel"); }
    detach->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    findChild<QToolButton*>("spectrumOpenReference")->setVisible(!embedded);
    _play->setVisible(!embedded);
    _loop->setToolButtonStyle(embedded ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    _fitTime->setToolButtonStyle(embedded ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    const bool compact = _studio && width() < 1520;
    const bool floatingCompact = _studio && !embedded && width() < 980;
    const auto buttonStyle = floatingCompact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon;
    auto reference = findChild<QToolButton*>("spectrumOpenReference");
    reference->setToolButtonStyle(buttonStyle);
    reference->setToolTip(tr("原曲参考"));
    _settingsToggle->setToolButtonStyle(buttonStyle);
    _settingsToggle->setToolTip(tr("频谱设置"));
    if (floatingCompact) {
        _loop->setToolButtonStyle(Qt::ToolButtonIconOnly);
        _fitTime->setToolButtonStyle(Qt::ToolButtonIconOnly);
        if (_standalone) detach->setText(tr("放回"));
    }
    _sourceToggle->setText(compact ? tr("音轨") : tr("音轨与片段"));
    _sourceToggle->setToolTip(tr("音轨与片段 · 选择录音和遍次，导入 MIDI 或新建临时轨，调整静音和独听"));
    findChild<QToolButton*>("studioRegions")->setText(compact ? tr("区域") : tr("更多区域"));
    _tracks->setMinimumWidth(compact ? 118 : 140);
    _clips->setMinimumWidth(floatingCompact ? 198 : (compact ? 168 : 180));
    if (!_studio) return;
    findChild<QWidget*>("spectrumSpeed")->setFixedWidth(width() >= 1520 ? 202 : 164);
    _tracks->setMaximumWidth(width() >= 1520 ? 225 : (compact ? 124 : 150));
    _clips->setMaximumWidth(floatingCompact ? 212 : (width() >= 1520 ? 264 : 185));
    _target->setVisible(width() >= 1010);
    _display->setVisible(!_standalone);
    _tools->parentWidget()->updateGeometry();
}
void SpectrumPane::applyAppearance() {
    const bool outside = property("kumoDetachedArea").toBool();
    if (outside != _standalone && _display) {
        if (outside) _embeddedDisplay = _display->currentIndex();
        _standalone = outside;
        _display->setCurrentIndex(outside ? 0 : _embeddedDisplay);
        _display->setVisible(!outside);
        if (_studio) restoreSidebars();
    }
    updateStudioStrip();
    if (property("kumoDetachedArea").toBool()) {
        setStyleSheet(QString());
        setPalette(QApplication::palette());
        setAutoFillBackground(true);
        return;
    }
    if (StudioTheme::active()) {
        setPalette(QApplication::palette());
        setAttribute(Qt::WA_StyledBackground,true);
        setStyleSheet(QString());
        return;
    }
    const auto &colors = _editor->_appearance.colors;
    setPalette(QPalette());
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(QString("QWidget#transcriptionSpectrumPane {background:%1;} QListWidget,QTreeWidget,QLineEdit,QSpinBox "
                          "{background:%1;color:%2;border:1px solid %3;} QListWidget::item:selected "
                          "{background:%4;color:%2;}")
                      .arg(colors[PerformanceAppearance::Background].name(),
                           colors[PerformanceAppearance::Text].name(),
                           colors[PerformanceAppearance::Grid].name(), palette().highlight().color().name()));
}
void SpectrumPane::refreshTracks() {
    if (!_media || !isVisible())
        return;
    auto tracks = workflowContext()->referenceCurrent(_editor->score()) ? _media->property("tracks").toList()
                                                                        : QVariantList();
    if (_studio) refreshSources();
    QStringList ids;
    for (auto value : tracks)
        ids.append(value.toMap().value("id").toString());
    QStringList old;
    for (int i = 0; i < _tracks->count(); ++i)
        if (!_tracks->itemData(i).toString().isEmpty())
            old.append(_tracks->itemData(i).toString());
    const int wanted =
        tracks.isEmpty() ? -1 : qBound(0, _media->property("selectedTrack").toInt(), tracks.size() - 1);
    const int displayedIndex = tracks.isEmpty() ? 0 : wanted;
    if(ids==old&&_tracks->currentIndex()==displayedIndex&&wanted>=0){
        auto current=tracks[wanted].toMap(),previous=_track;
        for(const char* field:{"volume","mute","solo","participate"}){current.remove(field);previous.remove(field);}
        if(current==previous){_track=tracks[wanted].toMap();return;}
    }
    if (ids == old && _tracks->currentIndex() == displayedIndex &&
        (wanted < 0 ? _track.isEmpty() : tracks[wanted].toMap() == _track))
        return;
    QString selected = wanted < 0 ? QString() : tracks[wanted].toMap().value("id").toString();
    {
        QSignalBlocker block(_tracks);
        _tracks->clear();
        if (tracks.isEmpty())
            _tracks->addItem(tr("先打开音频"), QString());
        for (auto value : tracks) {
            auto t = value.toMap();
            _tracks->addItem(t.value("name").toString(), t.value("id"));
        }
    }
    _tracks->setEnabled(!tracks.isEmpty());
    int index = _tracks->findData(selected);
    if (index < 0)
        index = qBound(0, _media->property("selectedTrack").toInt(), qMax(0, _tracks->count() - 1));
    {
        QSignalBlocker block(_tracks);
        _tracks->setCurrentIndex(tracks.isEmpty() ? 0 : index);
    }
    QMetaObject::invokeMethod(_tracks, "currentIndexChanged", Q_ARG(int, tracks.isEmpty() ? -1 : _tracks->currentIndex()));
}
void SpectrumPane::audioChanged() {
    const auto wanted=QUrl(_path).isLocalFile()?QUrl(_path).toLocalFile():_path;
    const bool ready=!_path.isEmpty()&&!_audio->property("reading").toBool()&&_audio->property("duration").toDouble()>0&&QFileInfo(_audio->property("path").toString()).absoluteFilePath()==QFileInfo(wanted).absoluteFilePath();
    _play->setEnabled(ready||(_media&&_media->property("playing").toBool()));
    const auto fileStatus = _audio->property("status").toString();
    if (!ready && (fileStatus.startsWith("Cannot")||fileStatus.startsWith(QString::fromUtf8("无法读取")))) {
        setStatus(tr("无法读取这份音频。请在原曲参考中检查文件位置。"));
        _status->setToolTip(fileStatus);
    }
    if (!_audioLoaded && ready) {
        _audioLoaded = true;
        _span = qBound(250., _audio->property("duration").toDouble(), 8000.);
        viewChanged();
    }
    restoreNavigation();
    updateActions();
    _canvas->update();
    _editor->_noteCanvas->update();
}
bool SpectrumPane::ownsPlayback() const {
    return _media && _media->property("workflowPlaybackOwner").toString() == _playOwner;
}
bool SpectrumPane::peekScoreEvent(QObject* object,QEvent* event) {
    return _scorePeek && _scorePeek->handleKey(object,event);
}
QVariantMap SpectrumPane::associationAt(double ms) const {
    const auto matches=[ms](const QVariantMap& c) {
        return !c.value("stale").toBool() && ms>=c.value("from").toDouble()
               && ms<c.value("until").toDouble();
    };
    if (matches(_clip)) return _clip;
    const QString active=_media ? _media->property("activeAssociation").toString() : QString();
    QVariantMap match;
    int count=0;
    for (int i=1;i<_clips->count();++i) {
        const auto item=_clips->itemData(i).toMap();
        if (!matches(item)) continue;
        if (!active.isEmpty() && item.value("id").toString()==active) return item;
        if (item.value("active",true).toBool()) { match=item; ++count; }
    }
    // Two passes may deliberately use the same audio. Don't guess a pass.
    return count==1 ? match : QVariantMap();
}
bool SpectrumPane::sourceInPlayback() const {
    if (!_media || !_media->property("playing").toBool())
        return false;
    for (auto value : _media->property("workflowPlaybackPlan").toMap().value("clips").toList()) {
        const auto clip=value.toMap();
        if(clip.contains("id")&&!_track.value("id").toString().isEmpty()&&clip.value("id")!=_track.value("id"))continue;
        const auto text = value.toMap().value("path").toString();
        const auto path = QUrl(text).isLocalFile() ? QUrl(text).toLocalFile() : text;
        if (QFileInfo(path).absoluteFilePath() == QFileInfo(_path).absoluteFilePath())
            return true;
    }
    return false;
}
bool SpectrumPane::controlsPlaybackViewport() const {
    return isVisible() && _sourceWasPlaying && usesScoreTimeline();
}
bool SpectrumPane::sourceTransportActive() const {
    return sourceInPlayback() && _media->property("playing").toBool();
}
void SpectrumPane::stopSourceTransport() {
    if (!sourceTransportActive())
        return;
    _cursorMs = sourcePosition();
    QMetaObject::invokeMethod(_media, "stop");
}
void SpectrumPane::suspendPlaybackFollow() {
    if (_follow->currentIndex() && _sourceWasPlaying) {
        _followSuspended = true;
        _returnToPlayback->setToolTip(tr("跟随已暂停。点击回到播放位置并继续跟随。"));
    }
}
bool SpectrumPane::followPlaybackView(bool recenter) {
    const int mode = _follow->currentIndex();
    if (!isVisible() || !_audioLoaded || (!recenter &&
        (!mode || _followSuspended || !_sourceWasPlaying || _dragButton != Qt::NoButton)))
        return false;
    const double at = _sourceWasPlaying ? _lastAudioMs : _cursorMs;
    if (!_clip.isEmpty() && (at < _clip.value("from").toDouble() || at > _clip.value("until").toDouble()))
        return false;

    const auto width = plotWidth();
    const auto current = xAtTime(at) - gutter;
    const double anchor = recenter || mode == 2 ? .45 : .12;
    if (!recenter && current >= 0 && current < width * (mode == 2 ? .45 : .85))
        return false;
    if (usesScoreTimeline()) {
        if (!_editor->score())
            return false;
        const auto tick = _clip.isEmpty() ? _editor->score()->tempomap()->time2tick(at / 1000.)
                                          : qRound(_alignment.tick( at));
        auto scroll = _editor->_scroll;
        const auto wanted = qBound(scroll->minimum(), _editor->leftTickForAnchor(tick, gutter + width * anchor),
                                   scroll->maximum());
        if (wanted == scroll->value())
            return false;
        QScopedValueRollback<bool> automatic(_editor->_automaticScroll, true);
        scroll->setValue(wanted);
    } else {
        const double wanted = qBound(0., at - _span * anchor, double(_timeScroll->maximum()));
        if (qAbs(_from - wanted) < qMax(1., _span / width))
            return false;
        _from = wanted;
        viewChanged();
    }
    return true;
}
int SpectrumPane::linkedTimelineWidth() const { return isVisible() && usesScoreTimeline() ? sourceWidth() : -1; }
double SpectrumPane::sourcePosition() const {
    double at = -1;
    if (_media && _media->property("available").toBool() &&
        QMetaObject::invokeMethod(_media, "sourcePosition", Q_RETURN_ARG(double, at),
                                  Q_ARG(QString, _path), Q_ARG(QString, _track.value("id").toString())) && at >= 0)
        return at;
    if (ownsPlayback() && _media->property("playing").toBool())
        return qBound(_playStart, _playStart + _media->property("position").toDouble() * _playSpeed,
                      _playUntil);
    return _lastAudioMs;
}
void SpectrumPane::playSource() {
    if (!_media || !_audio)
        return;
    if (_media->property("playing").toBool()) {
        const double at = sourcePosition();
        if(_media->property("joint").toBool()){PluginAPI::ScoreObserver observer;observer.stopReferencePlayback();}
        else QMetaObject::invokeMethod(_media, "stop");
        _cursorMs = at;
        setStatus(tr("原曲已暂停"));
        return;
    }
    if(!_audioLoaded||_audio->property("reading").toBool()){setStatus(tr("音频读取完成后即可播放；缺失文件可在原曲参考中找回。"));return;}
    if (_studio && _track.value("mute").toBool()) {
        setStatus(tr("这条录音已静音。在“音轨与片段”点 M 即可恢复。"));
        return;
    }
    if (_studio && _editor->_midiTracks) _editor->_midiTracks->stopPreview();
    const double begin = _loop->isChecked() && _a >= 0 ? _a
                         : _clip.isEmpty()             ? 0
                                                       : _clip.value("from").toDouble();
    const double until = _loop->isChecked() && _b > _a ? _b
                         : _clip.isEmpty()             ? _audio->property("duration").toDouble()
                                                       : _clip.value("until").toDouble();
    const double from = _cursorMs >= begin && _cursorMs < until ? _cursorMs : begin;
    _playStart = begin;
    _playUntil = until;
    _playSpeed = _speed->value() / 100.;
    _lastAudioMs = from;
    const QVariantMap piece{{"from", begin},
                            {"until", until},
                            {"at", 0.},
                            {"duration", (until - begin) / _playSpeed},
                            {"fade", true}};
    const QVariantMap clip{{"id", _track.value("id")},
                           {"path", _path},
                           {"identity", _track.value("identity")},
                           {"listen", _listenControls->values()},
                           {"volume", _track.value("volume", 1.)},
                           {"pieces", QVariantList{piece}}};
    const QVariantMap plan{{"owner", _playOwner},
                           {"clips", QVariantList{clip}},
                           {"joint", false},
                           {"loop", _loop->isChecked()},
                           {"offset", (from - begin) / _playSpeed},
                           {"volume", 1.}};
    QVariantMap result;
    const bool called = QMetaObject::invokeMethod(_media, "start", Q_RETURN_ARG(QVariantMap, result),
                                                  Q_ARG(QVariantMap, plan));
    if (!called || result.contains("error"))
        setStatus(called ? result.value("error").toString() : tr("原曲音频模块尚未就绪。"));
    else
        setStatus(tr("正在播放所选原曲片段"));
}
void SpectrumPane::seekSource(double ms) {
    const bool playing = ownsPlayback() && _media->property("playing").toBool();
    if (playing)
        QMetaObject::invokeMethod(_media, "stop");
    _cursorMs = _lastAudioMs = ms;
    if (_audio)
        QMetaObject::invokeMethod(_audio, "seek", Q_ARG(double, ms));
    if (_studio) {
        _overview->setPosition(ms);
        auto root=referenceTransport();
        if (root && root->property("selectedTrack").toInt()==_tracks->currentIndex() &&
            root->property("audioReady").toBool() && !_media->property("playing").toBool())
            QMetaObject::invokeMethod(root,"seekAudio",Q_ARG(QVariant,ms));
    }
    if (playing)
        playSource();
}
void SpectrumPane::projectChanged() {
    const double previous=_lastAudioMs;
    const bool wasPlaying=_sourceWasPlaying;
    const bool playing = _media->property("playing").toBool();
    const auto label = playing ? tr("暂停原曲") : tr("播放原曲");
    if (_play->text() != label) {
        _play->setText(label);
        setComponentToolIcon(_play, playing ? "pause" : "play");
    }
    _lastAudioMs = sourcePosition();
    _sourceWasPlaying=sourceInPlayback();
    if (_studio && _overview->isVisible() && (_sourceWasPlaying || wasPlaying)) _overview->setPosition(_lastAudioMs);
    if (!playing) {
        _cursorMs = _lastAudioMs;
        setStatus(_media->property("status").toString());
    }
    if (isVisible()) {
        if (followPlaybackView())
            return;
        if(wasPlaying && _sourceWasPlaying) {
            for(double at:{previous,_lastAudioMs}) {
                _canvas->update(QRect(qRound(xAtTime(at))-4,0,9,_canvas->height()));
                if(_editor->_score) {
                    const double x=_clip.isEmpty()?_editor->xForTick(_editor->_score->tempomap()->time2tick(at/1000.),false):xAtTime(at);
                    _editor->invalidatePlayheadLine(x);
                }
            }
        } else if (wasPlaying || _sourceWasPlaying || previous != _lastAudioMs || !playing) {
            _canvas->update();
            _editor->_noteCanvas->update();
            _editor->_canvas->update();
            _editor->_ruler->update();
            if (_editor->_continuousPlayhead)
                _editor->_continuousPlayhead->update();
        }
    }
}
void SpectrumPane::showEvent(QShowEvent *) {
    ensureSessions();
    refreshTracks();
    if (_metadataCancelled && _audio && _audio->property("available").toBool() && !_path.isEmpty()) {
        _metadataCancelled = false;
        QMetaObject::invokeMethod(_audio, "open", Q_ARG(QString, _path));
    }
    scoreChanged();
    viewChanged();
}
void SpectrumPane::hideEvent(QHideEvent *) {
    cancelPointer();
    _scorePeek->closePeek();
    clearHover();
    for (auto owner = static_cast<QWidget*>(this); owner; owner = owner->parentWidget())
        if (owner->property("kumoAreaMoving").toBool() || owner->property("kumoWindowTransition").toBool())
            return;
    selectGridPoints(false);
    _listenTimer.stop();
    _requestTimer.stop();
    _request.clear();
    if (_session)
        QMetaObject::invokeMethod(_session, "cancel");
    // This widget presents a shared reference session. Visibility changes,
    // including changing editor pages, leave that session playing.
    if (_audio && !_audioLoaded && _session && _session->property("available").toBool()) {
        _metadataCancelled = true;
        QMetaObject::invokeMethod(_audio, "cancelRead");
    }
    _editor->surfaceResized(PerformanceSurface::Parameter);
}
void SpectrumPane::scoreChanged() {
    const auto score = _editor->score();
    if(_chordControls)_chordControls->setContext(score,_track,_path);
    const auto text = score ? score->masterScore()->metaTag("kumo.transcription") : QString();
    if (score != _documentScore) {
        _scorePeek->closePeek();
        _documentScore = score;
        DocumentSettings settings(score);
        _pendingNavigation=settings.value("spectrum/navigation").toMap();
        _embeddedDisplay=qBound(0,settings.value("spectrum/display",0).toInt(),1);
        _display->setCurrentIndex(_standalone?0:_embeddedDisplay);
        _preset->setCurrentIndex(qBound(0,settings.value("spectrum/preset",0).toInt(),_preset->count()-1));
        _follow->setCurrentIndex(qBound(0,settings.value("spectrum/playbackFollow",0).toInt(),2));
        _tuning->setValue(settings.value("spectrum/tuning",440.).toDouble());
        _transpose->setValue(settings.value("spectrum/transpose",0).toInt());
        _displayPanel->setCurrentIndex(qBound(0,settings.value("spectrum/settingsTab",0).toInt(),_displayPanel->count()-1));
        _marksToggle->setChecked(settings.value("spectrum/showMarks",true).toBool());
        _durationFromMark->setChecked(settings.value("spectrum/inputMarkedDuration",false).toBool());
        _displayControls->reloadSettings();_listenControls->reloadSettings();
        const auto marks=settings.value("spectrum/marksSplitter").toByteArray();if(!marks.isEmpty())_marksSplitter->restoreState(marks);
        restoreSidebars();
        const auto document = QJsonDocument::fromJson(text.toUtf8()).toVariant().toMap();
        cancelPointer();
        _grids = document.value("grids").toMap();
        _annotations = document.value("pitches").toList();
        restoreGrid();
        refreshMarks();
        _drawingMark = false;
        _editingMark.clear();
        _hasPick = false;
        const auto view = QJsonDocument::fromJson(text.toUtf8()).toVariant().toMap().value("view").toMap();
        if (!view.isEmpty()) {
            QSignalBlocker a(_tuning), b(_transpose);
            _tuning->setValue(view.value("tuning", 440).toDouble());
            _transpose->setValue(view.value("transpose", 0).toInt());
        }
    }
    if (text != _savedData) {
        _savedData = text;
        const auto data = QJsonDocument::fromJson(text.toUtf8()).toVariant().toMap();
        _annotations = data.value("pitches").toList();
        const auto grids = data.value("grids").toMap();
        if (grids != _grids) {
            _grids = grids;
            restoreGrid();
        }
        refreshMarks();
    }
    refreshTracks();
    restoreNavigation();
    viewChanged();
}
void SpectrumPane::captureDocumentState() {
    if(!_documentScore)return;
    DocumentSettings settings(_documentScore);
    settings.setValue("spectrum/settingsTab",_displayPanel->currentIndex());
    settings.setValue("spectrum/marksSplitter",_marksSplitter->saveState());
    settings.setValue("spectrum/navigation",QVariantMap{{"track",_track.value("id")},{"clip",_clip.value("id")},
        {"from",_from},{"span",_span},{"low",_low},{"high",_high},{"cursor",sourceInPlayback()?sourcePosition():_cursorMs},
        {"pickFrequency",_pickFrequency},{"hasPick",_hasPick},{"pickMs",_pickMs},{"a",_a},{"b",_b},
        {"loop",_loop->isChecked()},{"harmonics",_harmonics->isChecked()},{"tool",_tool->currentIndex()}});
}
void SpectrumPane::restoreNavigation() {
    if(!_audioLoaded||_pendingNavigation.isEmpty()||_pendingNavigation.value("track")!=_track.value("id"))return;
    const auto value=_pendingNavigation;_pendingNavigation.clear();
    // The recording and association list can become ready in either order.
    // Restore directly by ID without triggering the user's “fit” or seek action.
    if (value.contains("clip")) {
        const auto saved=value.value("clip").toString();
        QSignalBlocker block(_clips);
        for (int i=0;i<_clips->count();++i) {
            const auto clip=_clips->itemData(i).toMap();
            if (clip.value("id").toString()!=saved) continue;
            _clips->setCurrentIndex(i);
            setCurrentClip(clip);
            break;
        }
        if (_studio) refreshSources();
    }
    _from=qMax(0.,value.value("from").toDouble());_span=qMax(250.,value.value("span",8000.).toDouble());
    _low=value.value("low",20.5).toDouble();_high=qMax(_low+1.,value.value("high",108.5).toDouble());
    _lastAudioMs=_cursorMs=value.value("cursor",0.).toDouble();
    _pickFrequency=value.value("pickFrequency",440.).toDouble();
    _cursorPitch=69.+12.*std::log2(qMax(.01,_pickFrequency)/_tuning->value());
    _hasPick=value.value("hasPick").toBool();_pickMs=value.value("pickMs").toDouble();_a=value.value("a",-1.).toDouble();_b=value.value("b",-1.).toDouble();
    _loop->setChecked(value.value("loop").toBool());_harmonics->setChecked(value.value("harmonics").toBool());
    _tool->setCurrentIndex(qBound(0,value.value("tool").toInt(),_tool->count()-1));
    _listenControls->setFrequency(_pickFrequency);
    updateActions();
    viewChanged();
}
void SpectrumPane::viewChanged() {
    if (!isVisible())
        return;
    const int width = linkedTimelineWidth();
    const int end=timelineEndTick();
    if (property("linkedTimelineWidth").toInt() != width || property("spectrumTimelineEnd").toInt()!=end) {
        setProperty("spectrumTimelineEnd",end);
        setProperty("linkedTimelineWidth", width);
        _editor->surfaceResized(PerformanceSurface::Parameter);
    }
    updateActions();
    const auto score = _editor->score();
    const auto text = score ? score->masterScore()->metaTag("kumo.transcription") : QString();
    if (text != _savedData) {
        _savedData = text;
        const auto data = QJsonDocument::fromJson(text.toUtf8()).toVariant().toMap();
        _annotations = data.value("pitches").toList();
        const auto grids = data.value("grids").toMap();
        if (grids != _grids) {
            _grids = grids;
            restoreGrid();
        }
        refreshMarks();
    }
    if (!_requestTimer.isActive())
        _requestTimer.start();
    syncScrollBars();
    if (_studio) syncOverview();
    _canvas->update();
}
void SpectrumPane::editorTimelineZoomed(double,double) {
    if (isVisible() && usesScoreTimeline()) {
        suspendPlaybackFollow();
        viewChanged();
    }
}
double SpectrumPane::timeAtX(double x) const {
    if(!_clip.isEmpty())return _alignment.milliseconds(_editor->tickForX(x,false));
    if(_display->currentIndex()==1 && _editor->score())return _editor->score()->tempomap()->tick2time(_editor->tickForX(x,false))*1000.;
    return _from+(x-gutter)/plotWidth()*_span;
}
double SpectrumPane::xAtTime(double ms) const {
    if(!_clip.isEmpty())return _editor->xForTick(qRound(_alignment.tick(ms)),false);
    if(_display->currentIndex()==1 && _editor->score())return _editor->xForTick(_editor->score()->tempomap()->time2tick(ms/1000.),false);
    return gutter+(ms-_from)/_span*plotWidth();
}
double SpectrumPane::pitchAtY(double y, bool overlay) const {
    return overlay
               ? _editor->_viewport.pitchAtIndex(_editor->_viewport.pitchIndex(_editor->_viewport.topPitch) -
                                                 y / _editor->_viewport.rowHeight + .5) -
                     _transpose->value()
               : _high - y / qMax(1, _canvas->height()) * (_high - _low);
}
double SpectrumPane::yAtPitch(double pitch, bool overlay) const {
    return overlay ? _editor->_viewport.pitchY(pitch + _transpose->value()) + _editor->_viewport.rowHeight / 2
                   : (_high - pitch) / (_high - _low) * _canvas->height();
}
void SpectrumPane::requestVisible() {
    if (_path.isEmpty() || !_session || !_session->property("available").toBool())
        return;
    double from = timeAtX(gutter), until = timeAtX(sourceWidth() - PerformanceViewport::rightMargin);
    if (!_clip.isEmpty()) {
        from = qMax(_clip.value("from").toDouble(), from);
        until = qMin(_clip.value("until").toDouble(), until);
    }
    if (until <= from)
        return;
    const bool buffered = _follow->currentIndex() == 2 && _sourceWasPlaying && !_followSuspended;
    if (buffered) {
        // Keep one look-ahead range while the playhead moves by small amounts.
        // Otherwise every transport update would replace the projection of the same blocks.
        const double span = qBound(250., std::ceil((until - from) / 250.) * 250., 43200000.);
        from = std::floor(from / (span / 2.)) * (span / 2.);
        until = from + span * 2.;
        if (!_clip.isEmpty()) {
            from = qMax(_clip.value("from").toDouble(), from);
            until = qMin(_clip.value("until").toDouble(), until);
        }
    }
    // One bounded viewport; horizontal requests are quantized to avoid repaint-sized recomputation.
    from = qMax(0., std::floor(from / 20.) * 20.);
    until = qMin(from + 86400000., std::ceil(until / 20.) * 20.);
    QVariantMap request{{"path", _path},
                        {"from", from},
                        {"until", until},
                        {"columns", qBound(64, (sourceWidth() - gutter) / (buffered ? 1 : 2), 1024)},
                        {"rows", 512},
                        {"lowPitch", 0.},
                        {"highPitch", 128.},
                        {"fundamentalMix", _displayControls->values().value("fundamental", 0.)},
                        {"preload",DocumentSettings().value("spectrum/preloadTrack",true)},
                        {"fftSize", _preset->currentIndex() == 1   ? 32768
                                    : _preset->currentIndex() == 2 ? 4096
                                                                   : 16384},
                        {"tuning", _tuning->value()}};
    if (request == _request && !_forceSpectrum)
        return;
    _request = request;
    if (_forceSpectrum) {
        request["refresh"] = true;
        _forceSpectrum = false;
    }
    QMetaObject::invokeMethod(_session, "request", Q_ARG(QVariantMap, request));
}
void SpectrumPane::spectrumChanged() {
    const auto info = _session->property("info").toMap();
    const auto local = QUrl(_path).isLocalFile() ? QUrl(_path).toLocalFile() : _path;
    if (QFileInfo(info.value("sourcePath").toString()).absoluteFilePath() !=
        QFileInfo(local).absoluteFilePath()) {
        setStatus(_session->property("status").toString());
        return;
    }
    const auto next = qvariant_cast<QImage>(_session->property("image"));
    const bool changed = _rawImage.cacheKey() != next.cacheKey();
    _rawImage = next;
    const bool progress = _info.value("preparedBlocks") != info.value("preparedBlocks") ||
                          _info.value("backgroundBusy") != info.value("backgroundBusy");
    _info = info;
    if (changed) updateActions();
    if (progress) {
        (_display->currentIndex()==1 ? static_cast<QWidget*>(_editor->_noteCanvas) : _canvas)->update();
    }
    QString status = _session->property("status").toString();
    if (_hasPick && !_session->property("busy").toBool() && !_image.isNull())
        status = tr("已选 %1 · %2 秒 · %3 Hz · ")
                     .arg(pitchName(qBound(0, qRound(_cursorPitch) + _transpose->value(), 127)))
                     .arg(_pickMs / 1000., 0, 'f', 3)
                     .arg(_pickFrequency, 0, 'f', 1) +
                 status;
    setStatus(status);
    if (changed)
        recolor();
}
void SpectrumPane::paint(QPainter &p, const QRectF &bounds, bool overlay) {
    p.save();
    if (!overlay) {
        p.fillRect(QRectF(0, 0, gutter, bounds.height()), palette().window());
        const double row = bounds.height() / (_high - _low), top = _high - .5;
        QVector<QPair<int, QRectF>> labels;
        p.save();
        p.setClipRect(QRectF(0, 0, gutter, bounds.height()));
        for (bool black : {false, true})
            for (int pitch = qMax(0, int(std::floor(_low)) - 1);
                 pitch <= qMin(127, int(std::ceil(_high)) + 1); ++pitch) {
                const int shown = pitch + _transpose->value();
                if (shown < 0 || shown > 127 || PerformanceKeyboard::isBlack(shown) != black)
                    continue;
                const auto shape = PerformanceKeyboard::shape(shown, top + _transpose->value(), row, gutter);
                p.setBrush(shown==_hoverKey?palette().highlight().color():PianoKeyColors::key(black));
                if (row < 3)
                    p.setPen(Qt::NoPen);
                else
                    p.setPen(black ? PianoKeyColors::key(true) : QColor("#8993A2"));
                p.drawPolygon(shape);
                if (row >= 10 || shown % 12 == 0)
                    labels.append(qMakePair(shown, shape.boundingRect()));
            }
        // Adjacent keys can cover text at small row heights. Finish the key
        // shapes first, then center labels in the visible part of each key.
        auto font = p.font();
        font.setPixelSize(qBound(7, int(row * .82), 12));
        p.setFont(font);
        const double labelHeight = qMax(row, double(p.fontMetrics().height() + 2));
        for (const auto &label : labels) {
            const double center = label.second.center().y();
            if (center < 0 || center > bounds.height())
                continue;
            const bool black = PerformanceKeyboard::isBlack(label.first);
            const double y = qBound(0., center - labelHeight / 2,
                                    qMax(0., bounds.height() - labelHeight));
            PianoKeyColors::label(p, QRectF(black ? 2 : gutter * .58 + 2, y,
                              gutter * (black ? .58 : .42) - 4, labelHeight),
                       pitchName(label.first), black, label.first % 12 == 0,
                       label.first==_hoverKey ? palette().highlight().color() : QColor());
        }
        p.restore();
    }
    p.setClipRect(bounds.adjusted(gutter, 0, -PerformanceViewport::rightMargin, 0));
    if (!overlay)
        p.fillRect(bounds, QColor("#181c20"));
    const bool outsideClip = !_clip.isEmpty() &&
        (_editor->tickForX(bounds.right() - PerformanceViewport::rightMargin, false) <= _clip.value("start").toInt() ||
         _editor->tickForX(gutter, false) >= _clip.value("end").toInt());
    if (outsideClip) {
        p.setPen(QColor("#cbd1d7"));
        p.drawText(bounds.adjusted(gutter + 12, 8, -24, -8), Qt::AlignCenter | Qt::TextWordWrap,
                   tr("当前视口在所选关联片段之外\n点击“匹配片段”回到这一段，或切换到“整条录音”。"));
    }
    auto drawSpectrum = [&](const QImage& image, double from, double until) {
        p.save();
        if (!_clip.isEmpty()) {
            const double left = _editor->xForTick(_clip.value("start").toInt(), false);
            const double right = _editor->xForTick(_clip.value("end").toInt(), false);
            p.setClipRect(QRectF(left, bounds.top(), right - left, bounds.height()), Qt::IntersectClip);
        }
        // Draw each linear alignment interval as one image piece; reuse the
        // same pitch mapping as compressed keyboards in overlay mode.
        QVector<double> cuts{from};
        if (!_clip.isEmpty())
            for (auto value : _clip.value("anchors").toList()) {
                const double ms = value.toMap().value("ms").toDouble();
                if (ms > cuts.front() && ms < until)
                    cuts.append(ms);
            }
        if(_clip.isEmpty() && overlay && _editor->score()) {
            auto tempo=_editor->score()->tempomap();
            for(const auto& entry:*tempo) {
                const double ms=tempo->tick2time(entry.first)*1000.;
                if(ms>cuts.front() && ms<until)cuts.append(ms);
            }
        }
        cuts.append(until);
        std::sort(cuts.begin(), cuts.end());
        const double high = _info.value("highPitch").toDouble(), low = _info.value("lowPitch").toDouble();
        auto sourceY = [&](double pitch) { return (high - pitch) / qMax(.01, high - low) * image.height(); };
        p.setOpacity(1.);
        for (int i = 1; i < cuts.size(); ++i) {
            double x0 = xAtTime(cuts[i - 1]), x1 = xAtTime(cuts[i]);
            if (x1 <= gutter || x0 >= bounds.right() || x1 <= x0)
                continue;
            const double sx = (cuts[i - 1] - cuts.front()) / qMax(.001, cuts.back() - cuts.front()) *
                              image.width(),
                         sw = (cuts[i] - cuts[i - 1]) / qMax(.001, cuts.back() - cuts.front()) *
                              image.width();
            if (overlay && !_editor->_viewport.pitchRows.isEmpty())
                for (int pitch : _editor->_viewport.pitchRows) {
                    double top = yAtPitch(pitch + .5 - _transpose->value(), true),
                           bottom = yAtPitch(pitch - .5 - _transpose->value(), true);
                    if (bottom < 0 || top > bounds.bottom())
                        continue;
                    p.drawImage(QRectF(x0, top, x1 - x0, bottom - top), image,
                                QRectF(sx, sourceY(pitch + .5 - _transpose->value()), sw,
                                       sourceY(pitch - .5 - _transpose->value()) -
                                           sourceY(pitch + .5 - _transpose->value())));
                }
            else {
                const double top = yAtPitch(high, overlay), bottom = yAtPitch(low, overlay);
                p.drawImage(QRectF(x0, top, x1 - x0, bottom - top), image,
                            QRectF(sx, 0, sw, image.height()));
            }
        }
        p.restore();
    };
    const double detailFrom = _info.value("from").toDouble();
    const double detailUntil = _info.value("until").toDouble();
    if (!outsideClip && !_image.isNull()) {
        // On a jump, paint already analysed audio on the very first frame.
        // The more detailed projection still owns the exact anchors and EQ.
        const double from = qMax(0.,timeAtX(gutter));
        const double until = timeAtX(bounds.right()-PerformanceViewport::rightMargin);
        const int ready = _info.value("preparedBlocks").toInt();
        if (_session && ready && until>from && (from<detailFrom-.01 || until>detailUntil+.01)) {
            const int columns = qBound(64,int(bounds.width()-gutter),1536);
            if (_browseImage.isNull() || _browseFrom!=from || _browseUntil!=until ||
                _browseTuning!=_tuning->value() || _browseReady!=ready || _browseImage.width()!=columns) {
                _browseFrom=from; _browseUntil=until; _browseTuning=_tuning->value(); _browseReady=ready;
                QImage raw;
                QMetaObject::invokeMethod(_session,"overview",Q_RETURN_ARG(QImage,raw),
                    Q_ARG(double,from), Q_ARG(double,until), Q_ARG(int,columns), Q_ARG(double,_browseTuning));
                _browseImage=colorSpectrum(raw,_displayControls->values(),overlay);
            }
            if (!_browseImage.isNull()) drawSpectrum(_browseImage,from,until);
        }
        drawSpectrum(_image,detailFrom,detailUntil);
    }
    p.setOpacity(1);
    paintGrid(p, bounds);
    const QColor accent = palette().highlight().color();
    if (_a >= 0 && _b > _a) {
        QColor c = accent;
        c.setAlpha(35);
        p.fillRect(QRectF(xAtTime(_a), 0, xAtTime(_b) - xAtTime(_a), bounds.height()), c);
    }
    paintMidi(p,bounds,overlay);
    paintReferences(p,bounds,overlay);
    p.setPen(accent);
    for (auto value : _annotations) {
        auto m = value.toMap();
        if (m.value("trackId") != _track.value("id"))
            continue;
        double x = xAtTime(m.value("ms").toDouble()),
               pitch = 69. + 12. * std::log2(m.value("frequency", 440).toDouble() / _tuning->value());
        const double y = yAtPitch(pitch, overlay), end = m.value("until", m.value("ms")).toDouble();
        if (end > m.value("ms").toDouble()) {
            const QRectF note(x, y - 4, qMax(2., xAtTime(end) - x), 8);
            QColor fill = accent;
            fill.setAlpha(45);
            p.setBrush(fill);
            p.drawRoundedRect(note, 2, 2);
            p.setBrush(Qt::NoBrush);
            p.drawLine(QPointF(note.left(), y - 7), QPointF(note.left(), y + 7));
            p.drawLine(QPointF(note.right(), y - 7), QPointF(note.right(), y + 7));
        } else
            p.drawEllipse(QPointF(x, y), 4, 4);
    }
    if (_drawingMark) {
        const double y = yAtPitch(69 + 12 * std::log2(_drawFrequency / _tuning->value()), overlay);
        QColor fill = accent;
        fill.setAlpha(65);
        p.setBrush(fill);
        p.drawRoundedRect(QRectF(QPointF(xAtTime(qMin(_drawStart, _drawEnd)), y - 5),
                                 QPointF(xAtTime(qMax(_drawStart, _drawEnd)), y + 5)),
                          2, 2);
        p.setBrush(Qt::NoBrush);
    }
    if (_hasPick) {
        const double cursor = xAtTime(_pickMs);
        p.setPen(QPen(accent, 1));
        p.drawLine(QPointF(cursor, 0), QPointF(cursor, bounds.height()));
        p.drawEllipse(QPointF(cursor, yAtPitch(_cursorPitch, overlay)), 4, 4);
    }
    if (sourceInPlayback()) {
        const double play = xAtTime(_lastAudioMs);
        p.setPen(QPen(palette().highlight().color(), 2));
        p.drawLine(QPointF(play, 0), QPointF(play, bounds.height()));
    }
    if (!overlay) {
        p.setPen(QColor("#d9dfe5"));
        const int divisions = qBound(1, plotWidth() / 160, 6);
        for (int i = 0; i <= divisions; ++i) {
            const double x = gutter + double(plotWidth()) * i / divisions;
            if (!_clip.isEmpty() &&
                (x < _editor->xForTick(_clip.value("start").toInt(), false) - .5 ||
                 x > _editor->xForTick(_clip.value("end").toInt(), false) + .5))
                continue;
            const auto text = QString::number(timeAtX(x) / 1000., 'f', 2) + tr("秒");
            const double left = qMin(x + 3, double(sourceWidth() - PerformanceViewport::rightMargin - p.fontMetrics().horizontalAdvance(text) - 3));
            p.drawText(QPointF(left, _beatControls->values().value("visible").toBool() ? 26 : 13), text);
        }
    }
    if(_chordControls)_chordControls->paint(p,bounds,overlay);
    if (_info.value("backgroundBusy").toBool() && bounds.width()>gutter+180 && bounds.height()>70) {
        const int total=qMax(1,_info.value("totalBlocks").toInt());
        const int percent=qBound(0,_info.value("preparedBlocks").toInt()*100/total,99);
        const QString text=tr("频谱加载中 %1%").arg(percent);
        const int w=p.fontMetrics().horizontalAdvance(text)+18;
        const QRectF badge(bounds.right()-PerformanceViewport::rightMargin-w-8,bounds.bottom()-31,w,23);
        p.setPen(Qt::NoPen);p.setBrush(QColor(29,30,33,220));p.drawRoundedRect(badge,4,4);
        p.setPen(QColor("#E8E9EC"));p.drawText(badge,Qt::AlignCenter,text);
    }
    paintHoverInfo(p,bounds,overlay);
    p.restore();
}
void SpectrumPane::paintOverlay(QPainter &p, const QRectF &rect) {
    if (isVisible() && _display->currentIndex() == 1)
        paint(p, rect, true);
}
void SpectrumPane::cancelPointer() {
    _rollButton = Qt::NoButton;
    if (_dragButton == Qt::NoButton) return;
    _dragButton = Qt::NoButton;
    if (_selectingLoop) {
        _a = _previousLoopA;
        _b = _previousLoopB;
    }
    if (_gridDragging) _beatControls->setOffset(_gridDragOffset);
    _panning = _drawingMark = _gridDragging = _selectingLoop = false;
    _canvas->update();
    _editor->_noteCanvas->update();
}
void SpectrumPane::pointer(QMouseEvent *e, bool release) {
    if (_dragButton != Qt::NoButton) {
        if (staleHoverDuringDrag(e, _dragButton)) return;
        if (e->type() == QEvent::MouseButtonPress) cancelPointer();
        else if (release && e->button() != _dragButton) return;
        else if (!release && !(e->buttons() & _dragButton)) cancelPointer();
    }
    if (release && _dragButton == Qt::NoButton) return;
    const bool continuing = _dragButton != Qt::NoButton;
    if (release) _dragButton = Qt::NoButton;
    hoverChanged(e->localPos(),_display->currentIndex()==1);
    // Right-click only auditions pitch; it leaves the audio position, loop,
    // annotations and the selected writing tool where the user put them.
    if (e->button() == Qt::RightButton || (e->buttons() & Qt::RightButton)) {
        if (e->type() == QEvent::MouseButtonPress) {
            const bool overlay = _display->currentIndex() == 1;
            const int pitch = e->x() < gutter && !overlay
                ? PerformanceKeyboard::pitchAt(e->localPos(), _high - .5 + _transpose->value(),
                                               _canvas->height() / (_high - _low), gutter)
                : qBound(0, qRound(pitchAtY(e->y(), overlay)) + _transpose->value(), 127);
            if (pitch >= 0) {
                if (!seq || !seq->isRunning() || !_editor->_score || seq->score() != _editor->_score->masterScore())
                    setStatus(tr("请先启用声音设备并打开当前乐谱，然后右键试音。"));
                else if (seq->isPlaying())
                    setStatus(tr("暂停乐谱后可试音；原曲可以继续播放。"));
                else {
                    const bool enabled = _editor->_auditionButton->isChecked();
                    _editor->_auditionButton->setChecked(true);
                    _editor->auditionPitch(pitch);
                    _editor->_auditionButton->setChecked(enabled);
                    setStatus(tr("试音 %1 · 右键只试音，左键按当前工具操作").arg(pitchName(pitch)));
                }
            }
        }
        e->accept();
        return;
    }
    if (!continuing && e->x() < gutter && _display->currentIndex() == 0) {
        if (e->type() == QEvent::MouseButtonPress && e->button() == Qt::LeftButton) {
            const int pitch = PerformanceKeyboard::pitchAt(e->localPos(), _high - .5 + _transpose->value(),
                                                           _canvas->height() / (_high - _low), gutter);
            if (pitch >= 0) {
                const bool enabled = _editor->_auditionButton->isChecked();
                _editor->_auditionButton->setChecked(true);
                _editor->auditionPitch(pitch);
                _editor->_auditionButton->setChecked(enabled);
                setStatus(tr("试音 %1").arg(pitchName(pitch)));
            }
        }
        e->accept();
        return;
    }
    const bool leftPress = e->type() == QEvent::MouseButtonPress && e->button() == Qt::LeftButton;
    if (!_path.isEmpty() && e->x() >= gutter && _selectingGridPoints) {
        if (leftPress) {
            const double point = qMax(0., timeAtX(e->x()));
            if (_firstGridPoint < 0.) {
                _firstGridPoint = point;
                setStatus(tr("起始拍在 %1 秒。请点击后面的拍点。").arg(point / 1000., 0, 'f', 3));
            } else if (_beatControls->setGridFromPoints(_firstGridPoint, point)) {
                selectGridPoints(false);
                setStatus(tr("网格已按两个拍点对齐。点“保存节拍”随乐谱保留。"));
            } else {
                setStatus(tr("请选在起始拍之后、符合所填拍数的结束拍。"));
            }
        }
        e->accept();
        return;
    }
    if (!_path.isEmpty() && (_gridDragging || (leftPress && e->x() >= gutter && _tool->currentIndex() == 4))) {
        if (leftPress) {
            const auto grid = _beatControls->values();
            if (!grid.value("source").toInt() || _clip.isEmpty()) {
                _dragButton = e->button();
                _gridDragging = true;
                _gridDragTime = timeAtX(e->x());
                _gridDragOffset = grid.value("offset").toInt();
            } else {
                setStatus(tr("当前网格随乐谱拍位。如需移动录音，请在原曲参考中编辑关联。"));
            }
        } else {
            const auto offset = _gridDragOffset + qRound(timeAtX(e->x()) - _gridDragTime);
            _beatControls->setOffset(offset);
            if (release) {
                _gridDragging = false;
                setStatus(tr("网格偏移 %1 毫秒。点“保存节拍”随乐谱保留。")
                              .arg(_beatControls->values().value("offset").toInt()));
            }
        }
        e->accept();
        return;
    }
    if (!continuing && (_path.isEmpty() || _image.isNull())) {
        e->accept();
        return;
    }
    const bool overlay = _display->currentIndex() == 1;
    if (!_clip.isEmpty() && e->type() == QEvent::MouseButtonPress &&
        e->button() == Qt::LeftButton && _tool->currentIndex() != 2 &&
        (e->x() < _editor->xForTick(_clip.value("start").toInt(), false) ||
         e->x() > _editor->xForTick(_clip.value("end").toInt(), false))) {
        _hasPick = false;
        updateActions();
        setStatus(tr("此处在当前关联片段之外。点击“匹配片段”返回，或切换到“整条录音”。"));
        _canvas->update();
        _editor->_noteCanvas->update();
        e->accept();
        return;
    }
    const double ms = qMax(0., timeAtX(e->x())), pitch = pitchAtY(e->y(), overlay),
                 frequency = _tuning->value() * std::pow(2., (pitch - 69.) / 12.);
    if (!_panning && _tool->currentIndex() == 3 && e->button() != Qt::RightButton) {
        if (e->type() == QEvent::MouseButtonPress && e->button() == Qt::LeftButton) {
            _dragButton = e->button();
            _drawingMark = true;
            _editingMark.clear();
            _hasPick = true;
            _pickMs = ms;
            _pickFrequency = frequency;
            _cursorPitch = pitch;
            _drawStart = _drawEnd = ms;
            _drawFrequency = _drawOriginal = frequency;
            _drawEdge = 1;
            for (int i = _annotations.size() - 1; i >= 0; --i) {
                const auto mark = _annotations[i].toMap();
                if (mark.value("trackId") != _track.value("id"))
                    continue;
                const double begin = mark.value("ms").toDouble(), end = mark.value("until", begin).toDouble(),
                             f = mark.value("frequency", 440.).toDouble(),
                             y = yAtPitch(69 + 12 * std::log2(f / _tuning->value()), overlay);
                if (qAbs(e->y() - y) > 8 || e->x() < xAtTime(begin) - 6 || e->x() > xAtTime(end) + 6)
                    continue;
                _editingMark = mark.value("id").toString();
                _drawStart = begin;
                _drawEnd = end;
                _drawFrequency = f;
                _drawOriginal = mark.value("originalFrequency", f).toDouble();
                _drawEdge = qAbs(e->x() - xAtTime(begin)) < 6 ? 0 : qAbs(e->x() - xAtTime(end)) < 6 ? 1 : 2;
                _drawOffset = ms - begin;
                selectMark(_editingMark);
                break;
            }
            e->accept();
            return;
        }
        if (_drawingMark) {
            const double limit = _audio ? _audio->property("duration").toDouble() : ms;
            const double point = qBound(0., ms, limit > 0 ? limit : ms);
            if (_drawEdge == 0)
                _drawStart = point;
            else if (_drawEdge == 1)
                _drawEnd = point;
            else {
                const double length = _drawEnd - _drawStart;
                _drawStart = qMax(0., point - _drawOffset);
                _drawEnd = _drawStart + length;
                _drawFrequency = frequency;
            }
            _canvas->update();
            _editor->_noteCanvas->update();
            if (release)
                finishDrawnMark();
            e->accept();
            return;
        }
    }
    if (e->type() == QEvent::MouseButtonPress) {
        _press = e->localPos();
        _pressFrom = _from;
        _panning = e->button() == Qt::MiddleButton || _tool->currentIndex() == 2;
        _dragButton = e->button();
        if (_panning)
            suspendPlaybackFollow();
        _selectingLoop = _tool->currentIndex() == 1 && !_panning;
        if (_selectingLoop) {
            _previousLoopA = _a;
            _previousLoopB = _b;
            _a = ms;
            _b = ms;
        }
        if (e->button() == Qt::LeftButton && _tool->currentIndex() == 0 && !_panning && e->x() >= gutter) {
            _hasPick = true;
            _pickMs = ms;
            _pickFrequency = frequency;
            // A fresh pick replaces the previous list selection for all destinations.
            if (_marks) _marks->clearSelection();
            _listenControls->setFrequency(_pickFrequency);
            _cursorMs = ms;
            _cursorPitch = pitch;
            seekSource(ms);
            const bool enabled = _editor->_auditionButton->isChecked();
            _editor->_auditionButton->setChecked(true);
            _editor->auditionPitch(qBound(0, qRound(pitch) + _transpose->value(), 127));
            _editor->_auditionButton->setChecked(enabled);
            updateActions();
        }
    }
    if (_panning) {
        const double delta = (e->x() - _press.x()) / plotWidth() * _span;
        if (!usesScoreTimeline())
            _from = qMax(0., _pressFrom - delta);
        else
            _editor->_scroll->setValue(
                _editor->_scroll->value() -
                qRound((e->x() - _press.x()) / _editor->_viewport.pixelsPerQuarter * DIVISION));
        _press = e->localPos();
        _pressFrom = _from;
        viewChanged();
    } else if (_selectingLoop) {
        _b = ms;
        setStatus(tr("循环片段 %1–%2 秒")
                      .arg(qMin(_a, _b) / 1000., 0, 'f', 3)
                      .arg(qMax(_a, _b) / 1000., 0, 'f', 3));
    } else {
        QString text = _displayControls->values().value("pitchHint",0).toInt()==3 ? QString() : tr("鼠标 %1 秒 · %2 Hz · %3")
                           .arg(ms / 1000., 0, 'f', 3)
                           .arg(frequency, 0, 'f', 1)
                           .arg(pitchName(qBound(0, qRound(pitch) + _transpose->value(), 127)));
        if (_hasPick)
            text = tr("已选 %1 · %2 秒 · ")
                       .arg(pitchName(qBound(0, qRound(_cursorPitch) + _transpose->value(), 127)))
                       .arg(_pickMs / 1000., 0, 'f', 3) +
                   text;
        setStatus(text);
    }
    _canvas->update();
    _editor->_noteCanvas->update();
    if (release) {
        _panning = false;
        // Panning and pitch audition leave the current loop playing in place.
        if (!_selectingLoop) return;
        _selectingLoop = false;
        if (_b < _a)
            std::swap(_a, _b);
        if (_loop->isChecked() && _b > _a && ownsPlayback() && _media->property("playing").toBool()) {
            QMetaObject::invokeMethod(_media, "stop");
            _cursorMs = _a;
            playSource();
        }
    }
    e->accept();
}
bool SpectrumPane::overlayEvent(QEvent *event) {
    if (!isVisible() || _display->currentIndex() != 1)
        return false;
    if(auto tabs=_editor->findChild<QTabBar*>("workflowExpressionTabs"))if(tabs->currentIndex()!=2)return false;
    if (event->type()==QEvent::WindowDeactivate || event->type()==QEvent::UngrabMouse ||
        event->type()==QEvent::Hide) cancelPointer();
    if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
        auto key = static_cast<QKeyEvent *>(event);
        if (_dragButton != Qt::NoButton && key->key() == Qt::Key_Escape) {
            if (event->type() == QEvent::KeyPress) cancelPointer();
            event->accept();
            return true;
        }
        if (_selectingGridPoints && key->key() == Qt::Key_Escape) {
            if (event->type() == QEvent::KeyPress) {
                selectGridPoints(false);
                setStatus(tr("已取消选择拍点。"));
            }
            event->accept();
            return true;
        }
        if (key->key() == Qt::Key_Space &&
            (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::ShiftModifier)) {
            event->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
                if (key->modifiers() == Qt::ShiftModifier)
                    tapGrid();
                else if (!_studio || !studioPlayKey())
                    playSource();
            }
            return true;
        }
    }
    if (event->type() == QEvent::Wheel) {
        auto e = static_cast<QWheelEvent *>(event);
        if ((e->modifiers() & Qt::ControlModifier) && !(e->modifiers() & Qt::ShiftModifier) && e->posF().x() >= gutter) {
            wheel(e);
            return true;
        }
    }
    // Alt keeps ordinary roll selection available while the transcription page is open.
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseMove ||
        event->type() == QEvent::MouseButtonRelease) {
        auto e = static_cast<QMouseEvent *>(event);
        if (event->type()==QEvent::MouseButtonPress)
            _rollButton=(e->modifiers() & Qt::AltModifier) ? e->button() : Qt::NoButton;
        if (_rollButton!=Qt::NoButton) {
            if (e->button()==_rollButton && event->type()==QEvent::MouseButtonRelease)
                _rollButton=Qt::NoButton;
            return false;
        }
        if (_dragButton==Qt::NoButton && (e->modifiers() & Qt::AltModifier))
            return false;
        pointer(e, event->type() == QEvent::MouseButtonRelease);
        return true;
    }
    return false;
}
void SpectrumPane::wheel(QWheelEvent *e) {
    suspendPlaybackFollow();
    const double factor = std::pow(1.2, e->angleDelta().y() / 120.);
    if (e->modifiers() & Qt::ShiftModifier) {
        double centre = pitchAtY(e->posF().y()), span = qBound(12., (_high - _low) / factor, 108.);
        _low = qBound(0., centre - span / 2, 128. - span);
        _high = _low + span;
    } else if (e->modifiers() & Qt::ControlModifier) {
        if (_clip.isEmpty() && _display->currentIndex() != 1) {
            double anchor = timeAtX(e->posF().x()), ratio = (anchor - _from) / _span;
            _span = qBound(250., _span / factor, 86400000.);
            _from = qMax(0., anchor - ratio * _span);
        } else {
            _editor->zoomTimeline(factor, e->posF().x());
        }
    } else {
        if (!usesScoreTimeline())
            _from = qMax(0., _from - e->angleDelta().y() / 120. * _span * .15);
        else
            _editor->_scroll->setValue(_editor->_scroll->value() - e->angleDelta().y() * 2);
    }
    viewChanged();
    e->accept();
}
int SpectrumPane::inputPitch(const QVariantMap &mark) const {
    return mark.value("pitch").toInt() + _transpose->value() - mark.value("transpose", 0).toInt();
}
void SpectrumPane::updateActions() {
    updateInputTarget();
    _fitTime->setEnabled(!_path.isEmpty() && _audioLoaded && _audio && !_audio->property("reading").toBool());
    _returnToPlayback->setEnabled(_fitTime->isEnabled());
    _fitTime->setText(_clip.isEmpty() ? tr("匹配音频") : tr("匹配片段"));
    _fitTime->setToolTip(_clip.isEmpty() ? tr("扩大可见原曲范围；用底部滚动条浏览整条录音。")
                                     : tr("将当前关联片段放到视口内，卷帘与频谱一起调整。"));
    if (auto remove = findChild<QToolButton *>("spectrumDeleteMarks"))
        remove->setEnabled(_marks && !_marks->selectedItems().isEmpty());
    const bool editable =
        _editor->score() && !_editor->score()->masterScore()->readOnly() && (!seq || !seq->isPlaying());
    if (_toMidi) {
        const int count=_marks->selectedItems().size();
        _toMidi->setText(count>1 ? tr("放入临时轨 · %1 音").arg(count) : tr("放入临时轨"));
        _toMidi->setEnabled(editable && _audioLoaded && (count || (_hasPick && !_image.isNull())));
    }
    if (auto button = findChild<QToolButton *>("transcriptionMark"))
        button->setEnabled(editable && _hasPick && !_image.isNull());
    if (auto button = findChild<QToolButton *>("transcriptionInput"))
        button->setEnabled(editable &&
                           (!_marks->selectedItems().isEmpty() || (_hasPick && !_image.isNull())));
}
void SpectrumPane::refreshMarks() {
    QSet<QString> selected;
    for (auto item : _marks->selectedItems())
        selected.insert(item->data(Qt::UserRole).toString());
    _marks->clear();
    for (auto value : _annotations) {
        auto m = value.toMap();
        if (m.value("trackId") != _track.value("id"))
            continue;
        auto item = new QListWidgetItem(tr("%1 秒 · %2 · %3 Hz")
                                            .arg(m.value("ms").toDouble() / 1000, 0, 'f', 3)
                                            .arg(pitchName(m.value("pitch").toInt()))
                                            .arg(m.value("frequency").toDouble(), 0, 'f', 1),
                                        _marks);
        const int target = inputPitch(m);
        if (target != m.value("pitch").toInt())
            item->setText(item->text() + tr(" → 输入 %1").arg(pitchName(qBound(0, target, 127))));
        if (m.value("until").toDouble() > m.value("ms").toDouble())
            item->setText(
                item->text() +
                tr(" · 长 %1 秒")
                    .arg((m.value("until").toDouble() - m.value("ms").toDouble()) / 1000, 0, 'f', 3));
        item->setData(Qt::UserRole, m.value("id"));
        item->setData(Qt::UserRole + 1, m);
        item->setSelected(selected.contains(m.value("id").toString()));
    }
    updateMarksVisibility();
    updateActions();
}
void SpectrumPane::updateMarksVisibility() {
    const bool hasMarks = _marks->count() > 0;
    const bool showMarks = hasMarks && _marksToggle->isChecked();
    const bool showCanvas = _display->currentIndex() == 0;
    _marksToggle->setText(tr("标注列表 · %1").arg(_marks->count()));
    _marksToggle->setEnabled(hasMarks);
    _marks->setVisible(showMarks);
    _canvas->parentWidget()->setVisible(showCanvas);
    _marksSplitter->setVisible(showCanvas || showMarks);
    _workspaceSplitter->setVisible(showCanvas || showMarks || !_displayPanel->isHidden());
    setMinimumHeight(showCanvas?180:72);
}
void SpectrumPane::saveMarks() {
    auto score = _editor->score();
    if (!score)
        return;
    if (seq && seq->isPlaying()) {
        setStatus(tr("暂停乐谱播放后保存取音标注。"));
        scoreChanged();
        return;
    }
    auto master = score->masterScore();
    if (master->readOnly()) {
        setStatus(tr("这份乐谱以只读方式打开，请另存后标注。"));
        return;
    }
    auto data = QJsonDocument::fromJson(master->metaTag("kumo.transcription").toUtf8()).toVariant().toMap();
    data["schema"] = 1;
    data["pitches"] = _annotations;
    data["grids"] = _grids;
    data["view"] = QVariantMap{{"tuning", _tuning->value()}, {"transpose", _transpose->value()}};
    const auto text = QString::fromUtf8(QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact));
    if (master->metaTag("kumo.transcription") == text) {
        setStatus(tr("标注和节拍网格已经保存。"));
        return;
    }
    master->startCmd();
    master->undo(new ChangeMetaText(master, "kumo.transcription", text));
    master->endCmd();
    if (mscore)
        mscore->endCmd();
    _savedData = text;
    refreshMarks();
    _canvas->update();
    setStatus(tr("标注和节拍网格已保存 · Ctrl+S 保留到乐谱，Ctrl+Z 撤销。"));
}
void SpectrumPane::insertPitches() {
    auto score = _editor->score();
    if (!score || !_editor->_view)
        return;
    if (score->masterScore()->readOnly()) {
        setStatus(tr("这份乐谱以只读方式打开，请另存后输入音符。"));
        return;
    }
    if (seq && seq->isPlaying()) {
        setStatus(tr("先暂停乐谱播放，再输入选出的音高。"));
        return;
    }
    QSet<int> selected;
    for (auto item : _marks->selectedItems())
        selected.insert(inputPitch(item->data(Qt::UserRole + 1).toMap()));
    if (selected.isEmpty()) {
        if (!_hasPick) {
            setStatus(tr("先在频谱点选一个音高，或在下面选择已有标注。"));
            return;
        }
        selected.insert(qRound(_cursorPitch) + _transpose->value());
    }
    for (int pitch : selected)
        if (pitch < 0 || pitch > 127) {
            setStatus(tr("移调后的音高超出了可输入范围，请减小移调。"));
            return;
        }
    if (!score->noteEntryMode())
        _editor->_view->cmd("note-input");
    auto &input = score->inputState();
    if (!input.segment() || input.track() < 0 || input.track() >= score->ntracks() ||
        input.duration().type() == TDuration::DurationType::V_INVALID) {
        setStatus(tr("先在乐谱选择输入位置和时值，再点“输入乐谱”。"));
        return;
    }
    const auto previousDuration = input.duration();
    if (_durationFromMark->isChecked()) {
        double duration = 0;
        QVariantList ranges;
        for (auto item : _marks->selectedItems())
            ranges.append(item->data(Qt::UserRole + 1));
        if (ranges.isEmpty() && _hasPick) {
            auto info = _info;
            info["tuning"] = _tuning->value();
            info["fftSize"] = _request.value("fftSize");
            ranges.append(estimateSpectrumExtent(_rawImage, info, _pickMs, _pickFrequency));
        }
        for (auto value : ranges) {
            const auto mark = value.toMap();
            const double from = mark.value("ms").toDouble(), until = mark.value("until", from).toDouble();
            if (until > from)
                duration =
                    qMax(duration, _clip.isEmpty() ? (until - from) / 60000 *
                                                         _beatControls->values().value("bpm", 120.).toDouble()
                                                   : (_alignment.tick( until) - _alignment.tick( from)) / DIVISION);
        }
        if (duration <= 0) {
            setStatus(tr("先用“画／调整标注”画出音的起止，再按标注长度输入。"));
            return;
        }
        input.setDuration(spectrumInputDuration(duration));
    }
    const auto writtenDuration = input.duration();
    QList<int> pitches = selected.values();
    std::sort(pitches.begin(), pitches.end());
    score->startCmd();
    bool add = false;
    for (int pitch : pitches) {
        NoteVal value(pitch);
        if (!score->addPitch(value, add)) {
            input.setDuration(previousDuration);
            score->endCmd(true);
            setStatus(tr("当前位置无法输入，请选一个音符或休止符后重试。"));
            return;
        }
        add = true;
    }
    auto master = score->masterScore();
    auto data = QJsonDocument::fromJson(master->metaTag("kumo.transcription").toUtf8()).toVariant().toMap();
    data["schema"] = 1;
    data["pitches"] = _annotations;
    data["grids"] = _grids;
    data["view"] = QVariantMap{{"tuning", _tuning->value()}, {"transpose", _transpose->value()}};
    const auto text = QString::fromUtf8(QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact));
    if (master->metaTag("kumo.transcription") != text)
        master->undo(new ChangeMetaText(master, "kumo.transcription", text));
    input.setDuration(previousDuration);
    score->endCmd();
    if (mscore)
        mscore->endCmd();
    _savedData = text;
    const auto durationName =
        (writtenDuration.dots() ? tr("附点 ") : QString()) + writtenDuration.durationTypeUserName();
    setStatus(tr("已输入 %1 个音高 · %2 · Ctrl+Z 撤销").arg(pitches.size()).arg(durationName));
    updateInputTarget();
}
void SpectrumPane::cacheSettings() {
    auto values = _session->property("cacheOptions").toMap();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("频谱缓存"));
    auto layout = new QVBoxLayout(&dialog);
    QString directory = values.value("directory").toString();
    auto path = new QToolButton;
    path->setText(directory);
    connect(path, &QToolButton::clicked, &dialog, [&] {
        auto next = QFileDialog::getExistingDirectory(&dialog, tr("选择缓存位置"), directory);
        if (!next.isEmpty()) {
            directory = next;
            path->setText(next);
        }
    });
    layout->addWidget(new QLabel(tr("计算过的频谱保存在这里，方便再次打开。达到容量后清理较早的频谱缓存。")));
    layout->addWidget(path);
    auto ram = new QSpinBox;
    ram->setRange(8, 1024);
    ram->setValue(values.value("memoryMiB", 128).toInt());
    ram->setSuffix(tr(" MiB 内存"));
    layout->addWidget(ram);
    auto disk = new QSpinBox;
    disk->setRange(0, 16384);
    disk->setValue(values.value("diskMiB", 1024).toInt());
    disk->setSuffix(tr(" MiB 磁盘"));
    layout->addWidget(disk);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted)
        QMetaObject::invokeMethod(_session, "setCacheOptions", Q_ARG(QString, directory),
                                  Q_ARG(int, ram->value()), Q_ARG(int, disk->value()));
}
void installSpectrumPane(PerformanceEditor *editor, QSplitter *splitter) {
    auto pane = new SpectrumPane(editor);
    editor->_spectrum = pane;
    splitter->addWidget(pane);
    pane->hide();
    auto tabs = editor->findChild<QTabBar *>("workflowExpressionTabs");
    if (!tabs)
        return;
    tabs->addTab(QObject::tr("扒谱"));
    QObject::connect(tabs, &QTabBar::currentChanged, pane, [pane, splitter, tabs, editor](int page) {
        if (page == 2 && showDetachedEditorArea(pane))
            return;
        if (!pane->property("kumoDetachedArea").toBool())
            pane->setVisible(page == 2);
        const auto saved =
            DocumentSettings().value("performanceEditor/modeLayout/" + QString::number(page)).toByteArray();
        if (!saved.isEmpty())
            splitter->restoreState(saved);
        else if (page == 2)
            splitter->setSizes({220, 0, 0, 0, 220});
        if (page == 2)
            editor->centerPitch(true);
        tabs->setProperty("previousLayoutPage", page);
    });
    QObject::connect(splitter, &QSplitter::splitterMoved, pane, [tabs, splitter] {
        DocumentSettings().setValue("performanceEditor/modeLayout/" + QString::number(tabs->currentIndex()),
                             splitter->saveState());
    });
}
} // namespace Ms

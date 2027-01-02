// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#pragma once
#include <QImage>
#include "../workflow/referencealignment.h"
#include <QPointer>
#include <QTimer>
#include <QVariantMap>
#include <QVector>
#include <QWidget>
class QGridLayout;
class QSplitter;
class QMouseEvent;
class QWheelEvent;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QToolButton;
class QLabel;
class QListWidget;
class QPainter;
class QScrollBar;
class QTabWidget;
class QCheckBox;
namespace Ms {
class Score;
class PerformanceEditor;
class SpectrumScorePeek;
class SpectrumCanvas;
class SpectrumOverview;
class StudioSources;
class ControlFlowLayout;
class SpectrumDisplayControls;
class SpectrumListenControls;
class SpectrumBeatControls;
class SpectrumChordControls;
class SpectrumPane : public QWidget {
    Q_OBJECT
    friend class SpectrumScorePeek;
    friend class SpectrumCanvas;
    SpectrumScorePeek* _scorePeek = nullptr;
    QVariantMap associationAt(double ms) const;
    friend class SpectrumChordControls;
    PerformanceEditor *_editor;
    QPointer<Score> _documentScore;
    bool _hasPick = false, _metadataCancelled = false;
    double _pickMs = 0, _pickFrequency = 440;
    QObject *_session = nullptr, *_media = nullptr, *_audio = nullptr;
    QComboBox *_tracks = nullptr, *_clips = nullptr, *_display = nullptr, *_preset = nullptr,
              *_tool = nullptr, *_follow = nullptr;
    QDoubleSpinBox *_tuning = nullptr, *_speed = nullptr;
    QSpinBox *_transpose = nullptr;
    QToolButton *_play = nullptr, *_fitTime = nullptr, *_loop = nullptr, *_harmonics = nullptr,
                *_returnToPlayback = nullptr;
    QLabel *_status = nullptr, *_target = nullptr;
    QCheckBox *_durationFromMark = nullptr;
    bool _drawingMark = false;
    double _drawStart = 0, _drawEnd = 0, _drawFrequency = 440, _drawOriginal = 440, _drawOffset = 0;
    int _drawEdge = 1;
    QString _editingMark;
    QListWidget *_marks = nullptr;
    QSplitter *_marksSplitter = nullptr, *_workspaceSplitter = nullptr;
    int _hoverKey = -1;
    bool _hoverOnRoll = false;
    bool _standalone = false, _rollSeeking = false;
    int _embeddedDisplay = 0;
    QPointF _rollPress, _hoverPoint;
    QRect _hoverHintRect;
    double _hoverFrequency = 0, _hoverTime = 0, _hoverCents = 0;
    bool _sourceWasPlaying = false;
    bool _followSuspended = false;
    bool _gridDragging = false, _selectingGridPoints = false;
    double _gridDragTime = 0, _firstGridPoint = -1;
    int _gridDragOffset = 0;
    QVariantMap _coloredStyle;
    qint64 _coloredRaw = 0;
    bool _coloredOverlay = false;
    QToolButton *_marksToggle = nullptr;
    QWidget *_canvas = nullptr;
    SpectrumOverview *_overview = nullptr;
    StudioSources *_sources = nullptr;
    QSplitter *_sourceArea = nullptr, *_sourceColumn = nullptr;
    QToolButton *_toMidi = nullptr;
    QVariantMap pickedInterval() const;
    void sendToScratchTrack();
    QToolButton *_sourceToggle = nullptr;
    void refreshSources();
    void chooseSource(const QString& id,const QString& clip);
    void showSources(bool on);
    bool _studio = false;
    bool _compactStudio = false;
    QToolButton *_settingsToggle = nullptr;
    enum class Sidebar { Sources, Settings };
    void selectSidebar(Sidebar, bool visible);
    void restoreSidebars();
    void sizeSettings();
    void syncOverview();
    QString settingsVisibleKey() const;
    ControlFlowLayout *_tools = nullptr;
    QVector<QWidget *> _controls;
    QTimer _requestTimer;
    SpectrumDisplayControls *_displayControls = nullptr;
    SpectrumListenControls *_listenControls = nullptr;
    SpectrumBeatControls *_beatControls = nullptr;
    SpectrumChordControls *_chordControls = nullptr;
    QVariantMap _grids;
    QTimer _listenTimer;
    QScrollBar *_timeScroll = nullptr, *_pitchScroll = nullptr;
    QTabWidget *_displayPanel = nullptr;
    QImage _rawImage, _image;
    QImage _browseImage;
    double _browseFrom=0, _browseUntil=0, _browseTuning=0;
    int _browseReady=0;
    QVariantMap _info, _request, _track, _clip;
    ReferenceAlignment _alignment;
    void setCurrentClip(const QVariantMap& clip) {
        _clip=clip;
        _alignment=ReferenceAlignment(clip);
    }
    QVariantList _annotations;
    QString _path, _savedData, _playOwner;
    QVariantMap _pendingNavigation;
    void captureDocumentState();
    void restoreNavigation();
    double _playStart = 0, _playUntil = 0, _playSpeed = 1, _lastAudioMs = 0;
    double _from = 0, _span = 8000, _low = 20.5, _high = 108.5, _cursorMs = 0, _cursorPitch = 69;
    double _a = -1, _b = -1;
    QPointF _press;
    double _pressFrom = 0;
    Qt::MouseButton _dragButton = Qt::NoButton, _rollButton = Qt::NoButton;
    bool _panning = false, _selectingLoop = false;
    double _previousLoopA = -1, _previousLoopB = -1;
    void cancelPointer();
    bool _audioLoaded = false, _forceSpectrum = false;
    Q_SLOT void refreshTracks();
    Q_SLOT void audioChanged();
    Q_SLOT void projectChanged();
    void refreshMarks();
    void updateMarksVisibility();
    QVariantMap pitchMark() const;
    void markPitch();
    void finishDrawnMark();
    void selectMark(const QString &);
    void restoreGrid();
    void estimateTempo();
    void tapGrid();
    void suspendPlaybackFollow();
    bool followPlaybackView(bool recenter = false);
    void selectGridPoints(bool start);
    void paintGrid(QPainter &, const QRectF &);
    void hoverChanged(QPointF,bool);
    void paintHoverInfo(QPainter&,const QRectF&,bool);
    void seekFromRoll(double);
    void clearHover();
    void paintReferences(QPainter&,const QRectF&,bool);
    void paintMidi(QPainter&,const QRectF&,bool);
    bool usesScoreTimeline() const;
    void recolor();
    void syncScrollBars();
    void setStatus(const QString &);
    int sourceWidth() const;
    int plotWidth() const;
    QString timeViewKey() const;
    void fitTimeRange();
    bool eventFilter(QObject *, QEvent *) override;
    void updateActions();
    int inputPitch(const QVariantMap &) const;
    void updateStudioStrip();
    void requestVisible();
    void ensureSessions();
    void saveMarks();
    void insertPitches();
    void playSource();
    void seekSource(double);
    bool ownsPlayback() const;
    bool sourceInPlayback() const;
    double sourcePosition() const;
    void cacheSettings();
    double timeAtX(double) const;
    double xAtTime(double) const;
    double pitchAtY(double, bool overlay = false) const;
    double yAtPitch(double, bool overlay = false) const;
    void paint(QPainter &, const QRectF &, bool overlay);
    void pointer(QMouseEvent *, bool release);
    void wheel(QWheelEvent *);

    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
  private slots:
    void spectrumChanged();
    void tempoStateChanged();
    void tempoReady(const QVariantMap &);

  public:
    explicit SpectrumPane(PerformanceEditor *);
    Q_SLOT void viewChanged();
    Q_INVOKABLE QVariantMap viewInfo() const;
    void editorTimelineZoomed(double previousScale, double anchorX);
    void scoreChanged();
    void updateInputTarget();
    void applyAppearance();
    void setStudioWorkspace(bool);
    void paintOverlay(QPainter &, const QRectF &);
    bool showRollNotes() const;
    bool showMidiNotes() const;
    void paintKeyboardHover(QPainter&,QWidget*) const;
    int timelineEndTick() const;
    bool paintRollPlayhead(QPainter&,QWidget*) const;
    bool controlsPlaybackViewport() const;
    bool sourceTransportActive() const;
    void stopSourceTransport();
    int linkedTimelineWidth() const;
    bool overlayEvent(QEvent *);
    bool rollEvent(QEvent*,bool ruler);
    bool peekScoreEvent(QObject*, QEvent*);
};
void installSpectrumPane(PerformanceEditor *, QSplitter *);
} // namespace Ms

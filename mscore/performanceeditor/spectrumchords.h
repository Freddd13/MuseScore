// Copyright (C) 2026 Freddd13 and contributors; GPL-2.0-or-later.
#pragma once
#include <QWidget>
#include <QPointer>
#include <QProcess>
#include <QUndoStack>
#include <QVariantMap>
class QComboBox;class QTreeWidget;class QLineEdit;class QLabel;class QProgressBar;class QCheckBox;class QToolButton;class QPainter;
namespace Ms {
class Score;class SpectrumPane;
class SpectrumChordControls final : public QWidget {
    Q_OBJECT
    SpectrumPane* pane;
    QPointer<Score> owner,jobOwner;
    QString trackId,path,jobTrack,stored;
    QVariantMap identity,data,jobIdentity;
    QProcess process;
    QUndoStack edits;
    QByteArray progressText;
    QComboBox* range;
    QTreeWidget* list;
    QLineEdit* name;
    QLabel* status;
    QProgressBar* progress;
    QCheckBox* visible;
    QToolButton *analyseButton,*cancel,*play,*rename,*remove,*clear,*add,*undo,*redo;
    bool cancelled=false,loading=false;
    QString key() const;
    void refresh();void reload();void replace(const QVariantMap&);
    void setData(const QVariantMap&);
    void finished(int);
    int selectedRow() const;
    bool eventFilter(QObject*,QEvent*) override;
public:
    explicit SpectrumChordControls(SpectrumPane*);
    ~SpectrumChordControls() override;
    void setContext(Score*,const QVariantMap& track,const QString&);
    void paint(QPainter&,const QRectF&,bool overlay);
    Q_INVOKABLE QVariantMap result() const {return data;}
public slots:
    void analyse();
    void renameSelected();
    void removeSelected();
    void addAtCursor();
};
}

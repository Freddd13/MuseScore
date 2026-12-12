// GPL-2.0-or-later
#pragma once
#include <QString>
class QMenu;
class QObject;
namespace Ms {
class Score;
class MasterScore;
void showReferencePanel(bool visible=true);
// The spectrum and the Studio transport also need the document when its
// reference dock has never been displayed. Keep one project and one player.
QObject* referenceTransport(bool prepare = false);
void addReferencePanelAction(QMenu*);
void flushReferencePanelForScore(Score*);

class ReferenceScoreSave {
public:
    ReferenceScoreSave(Score*, const QString& targetPath);
    ~ReferenceScoreSave();
    ReferenceScoreSave(const ReferenceScoreSave&) = delete;
    ReferenceScoreSave& operator=(const ReferenceScoreSave&) = delete;
    void accept();

private:
    MasterScore* _master = nullptr;
    QString _previous;
    bool _hadReference = false;
    bool _staged = false;
};
}

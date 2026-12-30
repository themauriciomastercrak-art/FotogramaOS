#pragma once
#include "library.h"
#include "panels.h"
#include "timeline.h"
#include <QDockWidget>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QTimer>
class QButtonGroup;
class QToolButton;
class QProgressBar;
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    void openFiles(const QStringList&);  // proyecto o medios
    void smokeTest(const QString& dir);  // recorrido automático para CI: capturas + informe y sale
protected:
    void closeEvent(QCloseEvent*) override;

private:
    struct Command {
        QString id, text;
        QKeySequence def;
        QAction* action;
    };
    QAction* cmd(const QString& id, const QString& text, const QKeySequence&, std::function<void()>);
    void buildCommands();
    void buildMenus();
    void buildDocks();
    void editShortcuts();
    void preferences();
    void workspace(int, bool restore = true);
    void defaultLayout(int);
    void tick();
    void setSimple(bool);
    void quickExport();
    void beatAction(bool cut);
    void seek(fg::Tick);
    void step(int frames);
    void jumpCut(int dir);
    void shuttle(int dir);
    void insertMedia(fg::Id, bool insert);
    void addTitle(fg::TitleSpec = {}, double y = 0);
    void chooseFiles();
    void addFiles(const QStringList&);
    bool confirmDiscard();
    bool save(bool as);
    void refreshTitle();
    void showMessage(const QString&, bool);
    Document doc_;
    QList<Command> cmds_;
    Viewer* viewer_;
    Timeline* timeline_;
    MediaPool* pool_;
    Library* lib_;
    Inspector* insp_;
    ColorPanel* color_;
    Scopes* scopes_;
    Mixer* mixer_;
    Deliver* deliver_;
    QDockWidget *dPool_, *dInsp_, *dColor_, *dScopes_, *dMixer_, *dDeliver_, *dTime_;
    QLabel *tc_, *dur_, *stat_, *name_;
    QToolButton* play_;
    QComboBox* quality_;
    QButtonGroup *spaces_, *tools_;
    QTimer timer_, autosave_;
    QWidget *task_, *seg_;
    QLabel* taskText_;
    QProgressBar* taskBar_;
    QToolButton* simpleBtn_;
    QList<QAction*> proTools_;
    bool simple_ = false;
    int space_ = 0;
    double shuttle_ = 0;
    int ticks_ = 0;
};

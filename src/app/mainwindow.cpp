#include "mainwindow.h"
#include "creator.h"
#include "models.h"
#include "winshell.h"
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeySequenceEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTextStream>
#include <QToolBar>
#include <QToolButton>
#include <cmath>
using namespace fg;

QAction* MainWindow::cmd(const QString& id, const QString& text, const QKeySequence& k,
                         std::function<void()> f) {
    auto* a = new QAction(text, this);
    a->setShortcut(QSettings().value("keys/" + id, k).value<QKeySequence>());
    connect(a, &QAction::triggered, this, std::move(f));
    addAction(a);
    cmds_.append({id, text, k, a});
    return a;
}

MainWindow::MainWindow() {
    resize(1600, 940);
    setDockOptions(AnimatedDocks | AllowNestedDocks | AllowTabbedDocks);
    setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
    auto* c = new QWidget;
    auto* v = new QVBoxLayout(c);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    viewer_ = new Viewer;
    viewer_->setDocument(&doc_);
    v->addWidget(viewer_, 1);
    auto* bar = new QWidget;
    bar->setObjectName("transport");
    bar->setAttribute(Qt::WA_StyledBackground);
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(10, 5, 10, 5);
    tc_ = new QLabel("00:00:00:00");
    QFont f("Consolas");
    f.setStyleHint(QFont::Monospace);
    f.setPixelSize(17);
    tc_->setFont(f);
    tc_->setStyleSheet("font-size:17px");
    h->addWidget(tc_);
    dur_ = new QLabel;
    dur_->setProperty("dim", true);
    h->addWidget(dur_);
    h->addStretch();
    auto btn = [&](const char* ic, const QString& tip, std::function<void()> fn) {
        auto* b = new QToolButton;
        b->setIcon(theme::icon(ic));
        b->setIconSize(QString(ic) == "play" ? QSize(26, 26) : QSize(20, 20));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        h->addWidget(b);
        connect(b, &QToolButton::clicked, this, fn);
        return b;
    };
    btn("start", tr("Ir al inicio (Inicio)"), [this] { seek(0); });
    btn("back", tr("Fotograma anterior (←)"), [this] { step(-1); });
    play_ = btn("play", tr("Reproducir / pausa (Espacio)"), [this] { shuttle(0); });
    btn("fwd", tr("Fotograma siguiente (→)"), [this] { step(1); });
    btn("end", tr("Ir al final (Fin)"), [this] { seek(doc_.seq().duration()); });
    h->addStretch();
    quality_ = new QComboBox;
    quality_->addItems({tr("Calidad auto"), tr("Completa"), "1/2", "1/4"});
    quality_->setFocusPolicy(Qt::NoFocus);
    h->addWidget(quality_);
    connect(quality_, &QComboBox::activated, this, [this](int i) {
        const int d[] = {0, 1, 2, 4};
        doc_.engine.setQuality(d[i]);
    });
    v->addWidget(bar);
    // Trabajo en segundo plano: siempre visible, con cancelar.
    task_ = new QWidget;
    task_->setObjectName("task");
    task_->setAttribute(Qt::WA_StyledBackground);
    auto* th = new QHBoxLayout(task_);
    th->setContentsMargins(12, 6, 8, 6);
    taskText_ = new QLabel;
    taskBar_ = new QProgressBar;
    taskBar_->setRange(0, 1000);
    taskBar_->setFixedWidth(200);
    auto* tc = new QPushButton(tr("Cancelar"));
    th->addWidget(taskText_, 1);
    th->addWidget(taskBar_);
    th->addWidget(tc);
    connect(tc, &QPushButton::clicked, this, [this] { doc_.cancelTask(); });
    connect(&doc_, &Document::taskChanged, this, [this] {
        task_->setVisible(doc_.taskBusy());
        taskText_->setText(doc_.taskLabel());
    });
    task_->hide();
    v->addWidget(task_);
    setCentralWidget(c);
    buildDocks();
    buildCommands();
    buildMenus();
    stat_ = new QLabel;
    statusBar()->addPermanentWidget(stat_);
    statusBar()->setSizeGripEnabled(false);
    connect(&doc_, &Document::changed, this, [this] { refreshTitle(); });
    connect(&doc_, &Document::message, this, &MainWindow::showMessage);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &MainWindow::tick);
    timer_.start(8);
    connect(&autosave_, &QTimer::timeout, &doc_, &Document::autosave);
    autosave_.start(60000);
    workspace(0);
    setSimple(QSettings().value("simple", false).toBool());
    refreshTitle();
    doc_.queue.items();
    QTimer::singleShot(0, this, [this] {
        if (!QApplication::arguments().contains("--smoke") && QFile::exists(doc_.autosavePath())) {
            if (QMessageBox::question(
                    this, tr("Recuperar"),
                    tr("Hay un proyecto sin guardar de la sesión anterior. ¿Recuperarlo?")) ==
                QMessageBox::Yes)
                doc_.restoreAutosave();
            else
                QFile::remove(doc_.autosavePath());
        }
    });
}
void MainWindow::buildDocks() {
    pool_ = new MediaPool(doc_);
    lib_ = new Library(doc_, pool_);
    insp_ = new Inspector(doc_);
    color_ = new ColorPanel(doc_);
    scopes_ = new Scopes;
    mixer_ = new Mixer(doc_);
    deliver_ = new Deliver(doc_);
    auto* tl = new QWidget;
    auto* v = new QVBoxLayout(tl);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto* tb = new QToolBar;
    tb->setIconSize({18, 18});
    timeline_ = new Timeline(doc_);
    tools_ = new QButtonGroup(this);
    const struct {
        const char *ic, *n;
        Tool t;
    } ts[] = {{"select", "Selección (V)", Tool::Select}, {"ripple", "Recorte ripple (B)", Tool::Ripple},
              {"roll", "Roll (N)", Tool::Roll},          {"slip", "Slip (Y)", Tool::Slip},
              {"slide", "Slide (U)", Tool::Slide},       {"razor", "Cuchilla (C)", Tool::Razor}};
    for (auto& t : ts) {
        auto* b = new QToolButton;
        b->setIcon(theme::icon(t.ic));
        b->setToolTip(tr(t.n));
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        tools_->addButton(b, int(t.t));
        auto* act = tb->addWidget(b);
        if (t.t != Tool::Select && t.t != Tool::Razor) proTools_ << act;
        connect(b, &QToolButton::clicked, this, [this, k = t.t] { timeline_->setTool(k); });
    }
    tools_->button(0)->setChecked(true);
    connect(timeline_, &Timeline::toolChanged, this,
            [this] { tools_->button(int(timeline_->tool()))->setChecked(true); });
    tb->addSeparator();
    auto* sn = new QToolButton;
    sn->setIcon(theme::icon("snap"));
    sn->setCheckable(true);
    sn->setChecked(true);
    sn->setToolTip(tr("Ajuste magnético (S)"));
    sn->setObjectName("snap");
    sn->setFocusPolicy(Qt::NoFocus);
    connect(sn, &QToolButton::toggled, this, [this](bool on) { timeline_->setSnap(on); });
    tb->addWidget(sn);
    auto* tt = new QToolButton;
    tt->setIcon(theme::icon("title"));
    tt->setToolTip(tr("Añadir título (T)"));
    tt->setFocusPolicy(Qt::NoFocus);
    connect(tt, &QToolButton::clicked, this, [this] { addTitle(); });
    tb->addWidget(tt);
    auto* mk = new QToolButton;
    mk->setIcon(theme::icon("mic"));
    mk->setToolTip(tr("Grabar mi voz (R)"));
    mk->setFocusPolicy(Qt::NoFocus);
    connect(mk, &QToolButton::clicked, this, [this] {
        lib_->showPage(Library::Voice);
        lib_->voicePage()->toggleRecording();
    });
    tb->addWidget(mk);
    auto* bt = new QToolButton;
    bt->setIcon(theme::icon("beat"));
    bt->setToolTip(tr("Ajustar los cortes al ritmo de la música"));
    bt->setFocusPolicy(Qt::NoFocus);
    connect(bt, &QToolButton::clicked, this, [this] { beatAction(true); });
    tb->addWidget(bt);
    v->addWidget(tb);
    v->addWidget(timeline_, 1);
    auto dock = [&](const QString& id, const QString& t, QWidget* w) {
        auto* d = new QDockWidget(t);
        d->setObjectName(id);
        d->setWidget(w);
        addDockWidget(Qt::BottomDockWidgetArea, d);
        return d;
    };
    dPool_ = dock("pool", tr("Biblioteca"), lib_);
    dInsp_ = dock("insp", tr("Inspector"), insp_);
    dColor_ = dock("color", tr("Color"), color_);
    dScopes_ = dock("scopes", tr("Scopes"), scopes_);
    dMixer_ = dock("mixer", tr("Mezclador"), mixer_);
    dDeliver_ = dock("deliver", tr("Entrega"), deliver_);
    dTime_ = dock("timeline", tr("Timeline"), tl);
    connect(timeline_, &Timeline::scrubbed, this, &MainWindow::seek);
    connect(timeline_, &Timeline::openNested, &doc_, &Document::openSequence);
    connect(pool_, &MediaPool::sequenceRequested, &doc_, &Document::openSequence);
    connect(pool_, &MediaPool::insertRequested, this, &MainWindow::insertMedia);
    connect(pool_, &MediaPool::importRequested, this, &MainWindow::chooseFiles);
    connect(viewer_, &Viewer::importRequested, this, &MainWindow::chooseFiles);
    connect(viewer_, &Viewer::filesDropped, this, &MainWindow::addFiles);
    connect(lib_, &Library::titleRequested, this, [this](const TitleSpec& t, double y) { addTitle(t, y); });
    connect(timeline_, &Timeline::lookDropped, this, [this](const QString& kind, const QString& id, Id clip) {
        if (kind == "template")
            lib_->useTemplate(id);
        else
            lib_->applyLook(kind, id, clip ? std::vector<Id>{clip} : std::vector<Id>{});
    });
    // Cabecera: proyecto a la izquierda, espacios en el centro, exportar a la derecha.
    auto* tb2 = new QToolBar;
    tb2->setObjectName("spaces");
    tb2->setMovable(false);
    tb2->setStyleSheet("QToolBar{background:#121317}");
    auto* hd = new QWidget;
    hd->setObjectName("header");
    auto* g = new QGridLayout(hd);
    g->setContentsMargins(6, 2, 6, 4);
    auto* left = new QWidget;
    auto* lh = new QHBoxLayout(left);
    lh->setContentsMargins(0, 0, 0, 0);
    lh->setSpacing(8);
    auto* logo = new QLabel;
    logo->setPixmap(QIcon(":/icono.png").pixmap(26, 26));
    name_ = new QLabel;
    name_->setObjectName("project");
    lh->addWidget(logo);
    lh->addWidget(name_);
    for (auto [ic, tip] :
         {std::pair{"undo", tr("Deshacer (Ctrl+Z)")}, std::pair{"redo", tr("Rehacer (Ctrl+Mayús+Z)")}}) {
        auto* b = new QToolButton;
        b->setIcon(theme::icon(ic));
        b->setIconSize({18, 18});
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        const bool u = QString(ic) == "undo";
        connect(b, &QToolButton::clicked, this, [this, u] { u ? doc_.undo() : doc_.redo(); });
        lh->addWidget(b);
    }
    lh->addStretch();
    auto* seg = seg_ = new QWidget;
    seg->setObjectName("segments");
    seg->setAttribute(Qt::WA_StyledBackground);
    auto* sh = new QHBoxLayout(seg);
    sh->setContentsMargins(3, 3, 3, 3);
    sh->setSpacing(2);
    spaces_ = new QButtonGroup(this);
    const QString n[] = {tr("Edición"), tr("Color"), tr("Audio"), tr("Entrega")};
    for (int i = 0; i < 4; ++i) {
        auto* b = new QPushButton(n[i]);
        b->setObjectName("segment");
        b->setCheckable(true);
        b->setFocusPolicy(Qt::NoFocus);
        spaces_->addButton(b, i);
        sh->addWidget(b);
    }
    connect(spaces_, &QButtonGroup::idClicked, this, [this](int i) { workspace(i); });
    auto* ex = new QPushButton(tr("Exportar"));
    ex->setProperty("primary", true);
    ex->setFocusPolicy(Qt::NoFocus);
    connect(ex, &QPushButton::clicked, this, [this] { simple_ ? quickExport() : workspace(3); });
    simpleBtn_ = new QToolButton;
    simpleBtn_->setText(tr("Modo simple"));
    simpleBtn_->setCheckable(true);
    simpleBtn_->setFocusPolicy(Qt::NoFocus);
    simpleBtn_->setToolTip(tr("Muestra solo lo necesario para un video corto"));
    simpleBtn_->setStyleSheet("padding:5px 10px");
    connect(simpleBtn_, &QToolButton::clicked, this, [this](bool on) { setSimple(on); });
    auto* rightSide = new QWidget;
    auto* rh = new QHBoxLayout(rightSide);
    rh->setContentsMargins(0, 0, 0, 0);
    rh->setSpacing(8);
    rh->addWidget(simpleBtn_);
    rh->addWidget(ex);
    g->addWidget(left, 0, 0);
    g->addWidget(seg, 0, 1, Qt::AlignCenter);
    g->addWidget(rightSide, 0, 2, Qt::AlignRight | Qt::AlignVCenter);
    g->setColumnStretch(0, 1);
    g->setColumnStretch(2, 1);
    hd->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb2->addWidget(hd);
    tb2->toggleViewAction()->setEnabled(false);
    addToolBar(tb2);
}
void MainWindow::defaultLayout(int i) {
    for (auto* d : {dPool_, dInsp_, dColor_, dScopes_, dMixer_, dDeliver_, dTime_}) {
        d->setFloating(false);
        removeDockWidget(d);
    }
    auto show = [&](Qt::DockWidgetArea a, QDockWidget* d) {
        addDockWidget(a, d);
        d->show();
    };
    show(Qt::BottomDockWidgetArea, dTime_);
    if (i == 0) {
        show(Qt::LeftDockWidgetArea, dPool_);
        show(Qt::RightDockWidgetArea, dInsp_);
        resizeDocks({dPool_, dInsp_}, {440, 300}, Qt::Horizontal);
        resizeDocks({dTime_}, {345}, Qt::Vertical);
    } else if (i == 1) {
        show(Qt::RightDockWidgetArea, dScopes_);
        show(Qt::BottomDockWidgetArea, dColor_);
        splitDockWidget(dTime_, dColor_, Qt::Vertical);
        resizeDocks({dScopes_}, {560}, Qt::Horizontal);
        resizeDocks({dTime_, dColor_}, {250, 262}, Qt::Vertical);
    } else if (i == 2) {
        show(Qt::RightDockWidgetArea, dMixer_);
        show(Qt::LeftDockWidgetArea, dInsp_);
        resizeDocks({dMixer_, dInsp_}, {440, 300}, Qt::Horizontal);
        resizeDocks({dTime_}, {400}, Qt::Vertical);
    } else {
        splitDockWidget(dTime_, dDeliver_, Qt::Vertical);
        dDeliver_->show();
        resizeDocks({dTime_, dDeliver_}, {200, 330}, Qt::Vertical);
    }
}
void MainWindow::workspace(int i, bool restore) {
    space_ = i;
    spaces_->button(i)->setChecked(true);
    defaultLayout(i);
    if (restore)
        if (const auto s = QSettings().value(QString("layout/%1").arg(i)).toByteArray(); !s.isEmpty())
            restoreState(s, 2);
}
void MainWindow::buildCommands() {
    using K = QKeySequence;
    auto sel = [this](bool ripple) {
        auto v = doc_.selected();
        if (!v.empty())
            doc_.apply(edit::remove(*doc_.committed(), doc_.seqId(), v, ripple),
                       ripple ? tr("Borrar con ripple") : tr("Borrar"));
    };
    cmd("file.new", tr("Nuevo proyecto…"), K::New, [this] {
        if (!confirmDiscard()) return;
        const QStringList o{"1920×1080 · 25",     "1920×1080 · 23.976", "1920×1080 · 29.97", "3840×2160 · 25",
                            "3840×2160 · 23.976", "3840×2160 · 59.94",  "1080×1920 · 30"};
        const struct {
            Rational r;
            int w, h;
        } v[] = {{{25, 1}, 1920, 1080}, {{24000, 1001}, 1920, 1080}, {{30000, 1001}, 1920, 1080},
                 {{25, 1}, 3840, 2160}, {{24000, 1001}, 3840, 2160}, {{60000, 1001}, 3840, 2160},
                 {{30, 1}, 1080, 1920}};
        bool ok;
        const QString s = QInputDialog::getItem(this, tr("Nuevo proyecto"), tr("Formato de la secuencia"), o,
                                                0, false, &ok);
        if (ok) {
            auto& q = v[o.indexOf(s)];
            doc_.newProject(q.r, q.w, q.h);
        }
    });
    cmd("file.open", tr("Abrir proyecto…"), K::Open, [this] {
        if (!confirmDiscard()) return;
        const QString f = QFileDialog::getOpenFileName(this, tr("Abrir"), {}, tr("Proyecto (*.fgproj)"));
        if (!f.isEmpty()) openFiles({f});
    });
    cmd("file.save", tr("Guardar"), K::Save, [this] { save(false); });
    cmd("file.saveas", tr("Guardar como…"), K("Ctrl+Shift+S"), [this] { save(true); });
    cmd("file.import", tr("Importar medios…"), K("Ctrl+I"), [this] { emit pool_->importRequested(); });
    cmd("file.export", tr("Exportar…"), K("Ctrl+M"), [this] { simple_ ? quickExport() : workspace(3); });
    cmd("file.srt", tr("Exportar subtítulos (.srt)…"), {}, [this] { lib_->captionsPage()->exportSrt(); });
    cmd("file.quit", tr("Salir"), K("Ctrl+Q"), [this] { close(); });
    cmd("edit.undo", tr("Deshacer"), K("Ctrl+Z"), [this] { doc_.undo(); });
    cmd("edit.redo", tr("Rehacer"), K("Ctrl+Shift+Z"), [this] { doc_.redo(); });
    cmd("edit.delete", tr("Borrar"), K("Delete"), [sel] { sel(false); });
    cmd("edit.ripple", tr("Borrar y cerrar hueco"), K("Shift+Delete"), [sel] { sel(true); });
    cmd("edit.all", tr("Seleccionar todo"), K("Ctrl+A"), [this] {
        std::set<Id> s;
        for (auto& t : doc_.seq().tracks)
            for (auto& c : t->clips) s.insert(c.id);
        doc_.select(s);
    });
    cmd("edit.split", tr("Cortar en el cabezal"), K("Ctrl+K"), [this] {
        doc_.apply(edit::split(*doc_.committed(), doc_.seqId(), timeline_->playhead(), doc_.selected()),
                   tr("Cortar"));
    });
    auto edge = [this](Edge e) {
        auto* c = doc_.seq().tracks.empty() ? nullptr : [&]() -> const Clip* {
            for (auto it = doc_.seq().tracks.rbegin(); it != doc_.seq().tracks.rend(); ++it)
                if ((*it)->kind == TrackKind::Video)
                    if (auto* q = (*it)->clipAt(timeline_->playhead())) return q;
            return nullptr;
        }();
        if (!c) return;
        const Tick h = timeline_->playhead(), at = c->start;
        doc_.apply(edit::trim(*doc_.committed(), doc_.seqId(), c->id, e,
                              e == Edge::Head ? h - c->start : h - c->end(), true),
                   tr("Recortar al cabezal"));
        if (e == Edge::Head) seek(at);
    };
    cmd("edit.trimstart", tr("Recortar inicio hasta el cabezal"), K("Q"), [edge] { edge(Edge::Head); });
    cmd("edit.trimend", tr("Recortar final hasta el cabezal"), K("W"), [edge] { edge(Edge::Tail); });
    cmd("edit.transition", tr("Disolvencia de 1 s"), K("Ctrl+T"), [this] {
        auto p = doc_.committed();
        bool any = false;
        for (Id i : doc_.selected())
            if (auto r = edit::setTransition(*p, doc_.seqId(), i, kTicksPerSecond)) {
                p = r.project;
                any = true;
            }
        if (any) doc_.apply({p, {}, 0, {}}, tr("Disolvencia"));
    });
    cmd("edit.nest", tr("Anidar selección"), K("Ctrl+G"),
        [this] { doc_.apply(edit::nest(*doc_.committed(), doc_.seqId(), doc_.selected()), tr("Anidar")); });
    cmd("edit.title", tr("Añadir título"), K("T"), [this] { addTitle(); });
    cmd("voice.record", tr("Grabar mi voz"), K("R"), [this] {
        lib_->showPage(Library::Voice);
        lib_->voicePage()->toggleRecording();
    });
    cmd("captions.make", tr("Crear subtítulos automáticos"), K("Ctrl+Shift+T"), [this] {
        lib_->showPage(Library::Captions);
        lib_->captionsPage()->generate();
    });
    cmd("beat.cut", tr("Ajustar los cortes al ritmo"), {}, [this] { beatAction(true); });
    cmd("beat.mark", tr("Marcar el ritmo en el timeline"), {}, [this] { beatAction(false); });
    cmd("key.add", tr("Marcar punto de animación"), K("P"), [this] {
        std::vector<Id> v;
        for (auto& t : doc_.seq().tracks)
            if (t->kind == TrackKind::Video)
                for (auto& c : t->clips)
                    if (doc_.selection().count(c.id)) v.push_back(c.id);
        if (v.empty())
            showMessage(tr("Selecciona el clip que quieres animar"), false);
        else
            doc_.apply(edit::addKey(*doc_.committed(), doc_.seqId(), v, doc_.engine.position()), tr("Marcar punto"));
    });
    cmd("view.simple", tr("Modo simple"), K("Ctrl+Shift+M"), [this] { setSimple(!simple_); });
    cmd("mark.add", tr("Añadir marcador"), K("M"), [this] {
        doc_.apply(
            edit::addMarker(*doc_.committed(), doc_.seqId(), {0, timeline_->playhead(), 0, "", "#e0a030"}),
            tr("Marcador"));
    });
    cmd("mark.region", tr("Región desde la selección"), K("Shift+M"), [this] {
        Tick a = -1, b = 0;
        for (auto& t : doc_.seq().tracks)
            for (auto& c : t->clips)
                if (doc_.selection().count(c.id)) {
                    a = a < 0 ? c.start : std::min(a, c.start);
                    b = std::max(b, c.end());
                }
        if (a < 0) {
            showMessage(tr("Selecciona los clips que delimitan la región"), false);
            return;
        }
        doc_.apply(
            edit::addMarker(*doc_.committed(), doc_.seqId(),
                            {0, a, b - a, u8(tr("Región %1").arg(doc_.seq().markers.size() + 1)), "#5aa0d8"}),
            tr("Región"));
    });
    cmd("mark.del", tr("Borrar marcador en el cabezal"), K("Alt+M"), [this] {
        for (auto& m : doc_.seq().markers)
            if (m.at == timeline_->playhead()) {
                doc_.apply(edit::removeMarker(*doc_.committed(), doc_.seqId(), m.id), tr("Borrar marcador"));
                return;
            }
    });
    cmd("play.toggle", tr("Reproducir / pausa"), K("Space"), [this] { shuttle(0); });
    cmd("play.back", tr("Lanzadera atrás"), K("J"), [this] { shuttle(-1); });
    cmd("play.stop", tr("Detener"), K("K"), [this] {
        shuttle_ = 0;
        doc_.engine.pause();
    });
    cmd("play.fwd", tr("Lanzadera adelante"), K("L"), [this] { shuttle(1); });
    cmd("go.prev", tr("Fotograma anterior"), K("Left"), [this] { step(-1); });
    cmd("go.next", tr("Fotograma siguiente"), K("Right"), [this] { step(1); });
    cmd("go.prev10", tr("10 fotogramas atrás"), K("Shift+Left"), [this] { step(-10); });
    cmd("go.next10", tr("10 fotogramas adelante"), K("Shift+Right"), [this] { step(10); });
    cmd("go.cutprev", tr("Corte anterior"), K("Up"), [this] { jumpCut(-1); });
    cmd("go.cutnext", tr("Corte siguiente"), K("Down"), [this] { jumpCut(1); });
    cmd("go.home", tr("Ir al inicio"), K("Home"), [this] { seek(0); });
    cmd("go.end", tr("Ir al final"), K("End"), [this] { seek(doc_.seq().duration()); });
    const struct {
        const char *id, *n, *k;
        Tool t;
    } ts[] = {{"tool.select", "Herramienta selección", "V", Tool::Select},
              {"tool.ripple", "Herramienta ripple", "B", Tool::Ripple},
              {"tool.roll", "Herramienta roll", "N", Tool::Roll},
              {"tool.slip", "Herramienta slip", "Y", Tool::Slip},
              {"tool.slide", "Herramienta slide", "U", Tool::Slide},
              {"tool.razor", "Herramienta cuchilla", "C", Tool::Razor}};
    for (auto& t : ts) cmd(t.id, tr(t.n), K(t.k), [this, k = t.t] { timeline_->setTool(k); });
    cmd("view.snap", tr("Ajuste magnético"), K("S"), [this] { findChild<QToolButton*>("snap")->toggle(); });
    cmd("view.in", tr("Acercar"), K("+"), [this] { timeline_->zoom(1.4); });
    cmd("view.out", tr("Alejar"), K("-"), [this] { timeline_->zoom(1 / 1.4); });
    cmd("view.fit", tr("Ajustar a la ventana"), K("Shift+Z"), [this] { timeline_->fit(); });
    auto* g = cmd("view.guides", tr("Guías de seguridad"), K("'"), {});
    g->setCheckable(true);
    connect(g, &QAction::toggled, this, [this](bool on) { viewer_->setGuides(on); });
    auto* px = cmd("view.proxies", tr("Usar proxies"), K("Ctrl+P"), {});
    px->setCheckable(true);
    px->setChecked(true);
    connect(px, &QAction::toggled, this, [this](bool on) { doc_.engine.setProxies(on); });
    for (int i = 0; i < 4; ++i)
        cmd(QString("space.%1").arg(i), tr("Espacio %1").arg(spaces_->button(i)->text()),
            K(QString("Shift+%1").arg(i + 2)), [this, i] { workspace(i); });
    cmd("space.save", tr("Guardar disposición de este espacio"), {}, [this] {
        QSettings().setValue(QString("layout/%1").arg(space_), saveState(2));
        showMessage(tr("Disposición guardada"), false);
    });
    cmd("space.reset", tr("Restablecer disposición"), {}, [this] {
        QSettings().remove(QString("layout/%1").arg(space_));
        workspace(space_);
    });
    cmd("app.keys", tr("Atajos de teclado…"), K("Ctrl+Alt+K"), [this] { editShortcuts(); });
    cmd("app.prefs", tr("Preferencias…"), K("Ctrl+,"), [this] { preferences(); });
}
void MainWindow::buildMenus() {
    const std::pair<QString, QStringList> ms[] = {
        {tr("Archivo"),
         {"file.new", "file.open", "file.save", "file.saveas", "", "file.import", "file.export", "file.srt", "",
          "app.prefs", "file.quit"}},
        {tr("Edición"),
         {"edit.undo", "edit.redo", "", "edit.split", "edit.trimstart", "edit.trimend", "edit.delete",
          "edit.ripple", "edit.all", "", "edit.transition", "edit.title", "key.add", "edit.nest", "", "app.keys"}},
        {tr("Crear"), {"captions.make", "voice.record", "", "beat.cut", "beat.mark"}},
        {tr("Marcadores"), {"mark.add", "mark.region", "mark.del"}},
        {tr("Reproducción"),
         {"play.toggle", "play.back", "play.stop", "play.fwd", "", "go.prev", "go.next", "go.cutprev",
          "go.cutnext", "go.home", "go.end"}},
        {tr("Vista"),
         {"view.in", "view.out", "view.fit", "view.snap", "view.guides", "view.proxies", "", "view.simple", "", "space.0",
          "space.1", "space.2", "space.3", "space.save", "space.reset"}}};
    for (auto& [t, ids] : ms) {
        auto* m = menuBar()->addMenu(t);
        for (auto& id : ids)
            if (id.isEmpty())
                m->addSeparator();
            else
                for (auto& c : cmds_)
                    if (c.id == id) m->addAction(c.action);
        if (t == tr("Edición"))
            connect(m, &QMenu::aboutToShow, this, [this] {
                for (auto& c : cmds_) {
                    if (c.id == "edit.undo") {
                        c.action->setText(tr("Deshacer %1").arg(doc_.undoLabel()));
                        c.action->setEnabled(!doc_.undoLabel().isEmpty());
                    }
                    if (c.id == "edit.redo") {
                        c.action->setText(tr("Rehacer %1").arg(doc_.redoLabel()));
                        c.action->setEnabled(!doc_.redoLabel().isEmpty());
                    }
                }
            });
        if (t == tr("Edición"))
            connect(m, &QMenu::aboutToHide, this, [this] {
                for (auto& c : cmds_)
                    if (c.id == "edit.undo" || c.id == "edit.redo") c.action->setEnabled(true);
            });
    }
}
void MainWindow::editShortcuts() {
    QDialog d(this);
    d.setWindowTitle(tr("Atajos de teclado"));
    d.resize(560, 620);
    auto* v = new QVBoxLayout(&d);
    auto* t = new QTableWidget(int(cmds_.size()), 2);
    t->setHorizontalHeaderLabels({tr("Comando"), tr("Atajo")});
    t->verticalHeader()->hide();
    t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    t->setColumnWidth(1, 180);
    QList<QKeySequenceEdit*> ed;
    for (int i = 0; i < cmds_.size(); ++i) {
        auto* it = new QTableWidgetItem(cmds_[i].text);
        it->setFlags(Qt::ItemIsEnabled);
        t->setItem(i, 0, it);
        ed << new QKeySequenceEdit(cmds_[i].action->shortcut());
        t->setCellWidget(i, 1, ed.last());
    }
    v->addWidget(t);
    auto* w = new QLabel;
    w->setStyleSheet("color:#e06a5d");
    v->addWidget(w);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel |
                                    QDialogButtonBox::RestoreDefaults);
    v->addWidget(bb);
    auto check = [&] {
        QMap<QString, int> n;
        for (int i = 0; i < ed.size(); ++i) {
            const QString k = ed[i]->keySequence().toString();
            if (k.isEmpty()) continue;
            if (n.contains(k)) {
                w->setText(tr("%1 está repetido: «%2» y «%3»").arg(k, cmds_[n[k]].text, cmds_[i].text));
                bb->button(QDialogButtonBox::Ok)->setEnabled(false);
                return;
            }
            n[k] = i;
        }
        w->clear();
        bb->button(QDialogButtonBox::Ok)->setEnabled(true);
    };
    for (auto* e : ed) connect(e, &QKeySequenceEdit::keySequenceChanged, &d, check);
    connect(bb->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &d, [&] {
        for (int i = 0; i < ed.size(); ++i) ed[i]->setKeySequence(cmds_[i].def);
    });
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    QSettings s;
    for (int i = 0; i < ed.size(); ++i) {
        cmds_[i].action->setShortcut(ed[i]->keySequence());
        if (ed[i]->keySequence() == cmds_[i].def)
            s.remove("keys/" + cmds_[i].id);
        else
            s.setValue("keys/" + cmds_[i].id, ed[i]->keySequence());
    }
}
void MainWindow::preferences() {
    QDialog d(this);
    d.setWindowTitle(tr("Preferencias"));
    auto* v = new QVBoxLayout(&d);
    QSettings s;
    auto* hw = new QCheckBox(tr("Decodificar por hardware"));
    hw->setChecked(s.value("hwDecode", true).toBool());
    auto* px = new QCheckBox(tr("Generar proxies automáticamente para material pesado"));
    px->setChecked(s.value("autoProxy", true).toBool());
    auto* mb = new Param(tr("Caché de vista"), 256, 16384, 1536, 0, " MB");
    mb->setValue(s.value("cacheMB", 1536).toDouble());
    auto* n = new QLabel(tr("La caché y la decodificación por hardware se aplican al reiniciar.\nAudio: %1")
                             .arg(qs(doc_.engine.stats().audio)));
    n->setStyleSheet("color:#8b929c");
    v->addWidget(hw);
    v->addWidget(px);
    v->addWidget(mb);
    v->addWidget(n);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() == QDialog::Accepted) {
        s.setValue("hwDecode", hw->isChecked());
        s.setValue("autoProxy", px->isChecked());
        s.setValue("cacheMB", int(mb->value()));
    }
}
void MainWindow::tick() {
    auto f = doc_.engine.current();
    viewer_->setFrame(f);
    const bool pl = doc_.engine.playing();
    const Tick pos = pl && f ? f->t : doc_.engine.position();
    timeline_->setPlayhead(pos, pl);
    tc_->setText(qs(timecode(pos, doc_.seq().fps)));
    viewer_->setEmpty(doc_.seq().duration() == 0 && doc_.project()->media.empty());
    if (!pl) {
        shuttle_ = 0;
        insp_->followPlayhead(pos);
    }
    if (doc_.taskBusy()) taskBar_->setValue(int(doc_.taskProgress() * 1000));
    if (play_->property("on").toBool() != pl) {
        play_->setProperty("on", pl);
        play_->setIcon(theme::icon(pl ? "pause" : "play"));
    }
    if (++ticks_ % 4 == 0) {
        if (mixer_->isVisible()) mixer_->setMeters(pl ? doc_.engine.meters() : std::map<Id, Meter>{});
        scopes_->feed(f);
    }
    if (ticks_ % 40 == 0) {
        dur_->setText("/ " + qs(timecode(doc_.seq().duration(), doc_.seq().fps)));
        double prog = -1;
        for (auto& i : doc_.queue.items())
            if (i.state == RenderQueue::State::Running) prog = i.progress;
        winshell::taskbarProgress(this, prog);
        for (auto& e : doc_.engine.takeErrors()) showMessage(qs(e), true);
        if (deliver_->isVisible()) deliver_->refreshQueue();
        const auto s = doc_.engine.stats();
        stat_->setText(tr("Render %1 ms · descartados %2 · vista 1/%3 · caché %4 MB")
                           .arg(s.renderMs, 0, 'f', 1)
                           .arg(s.dropped)
                           .arg(s.divisor)
                           .arg(s.cache.bytes >> 20));
    }
}
void MainWindow::seek(Tick t) {
    const auto& s = doc_.seq();
    doc_.engine.seek(std::clamp<Tick>(t, 0, std::max<Tick>(0, s.duration())));
}
void MainWindow::step(int n) {
    doc_.engine.pause();
    seek(snapToFrame(doc_.engine.position(), doc_.seq().fps) + n * frameDuration(doc_.seq().fps));
}
void MainWindow::jumpCut(int dir) {
    std::set<Tick> c{0, doc_.seq().duration()};
    for (auto& t : doc_.seq().tracks)
        for (auto& k : t->clips) {
            c.insert(k.start);
            c.insert(k.end());
        }
    const Tick p = doc_.engine.position();
    if (dir > 0) {
        auto it = c.upper_bound(p);
        if (it != c.end()) seek(*it);
    } else {
        auto it = c.lower_bound(p);
        if (it != c.begin()) seek(*std::prev(it));
    }
}
void MainWindow::shuttle(int d) {
    auto& e = doc_.engine;
    if (!d) {
        shuttle_ = 0;
        if (e.playing())
            e.pause();
        else {
            if (e.position() >= doc_.seq().duration() - frameDuration(doc_.seq().fps)) e.seek(0);
            if (doc_.seq().duration() > 0) e.play();
        }
        return;
    }
    shuttle_ = shuttle_ * d > 0 ? std::clamp(shuttle_ * 2, -16., 16.) : d;
    if (doc_.seq().duration() > 0) e.play(shuttle_);
}
void MainWindow::insertMedia(Id m, bool ins) {
    auto r = edit::placeMedia(*doc_.committed(), doc_.seqId(), m, timeline_->targetTrack(TrackKind::Video),
                              timeline_->targetTrack(TrackKind::Audio), doc_.engine.position(),
                              ins ? PlaceMode::Insert : PlaceMode::Overwrite);
    if (doc_.apply(r, ins ? tr("Insertar") : tr("Sobrescribir")))
        seek(doc_.project()->findClip(doc_.seqId(), r.ids[0])->end());
}
void MainWindow::chooseFiles() {
    addFiles(QFileDialog::getOpenFileNames(
        this, tr("Importar medios"), QSettings().value("importDir").toString(),
        tr("Medios (*.mp4 *.mov *.mkv *.mxf *.avi *.webm *.m4v *.mts *.m2ts *.ts *.wav *.mp3 *.aac *.m4a "
           "*.flac *.ogg *.png *.jpg *.jpeg *.tif *.tiff *.exr *.dpx);;Todos (*)")));
}
void MainWindow::addFiles(const QStringList& f) {
    if (f.isEmpty()) return;
    QSettings().setValue("importDir", QFileInfo(f[0]).path());
    openFiles(f);
    lib_->showPage(0);
}
void MainWindow::addTitle(TitleSpec spec, double y) {
    Clip c;
    c.source = SourceKind::Title;
    c.name = "Título";
    c.title = spec;
    c.xf.y = y;
    c.start = timeline_->playhead();
    c.duration = 4 * kTicksPerSecond;
    c.fadeIn = c.fadeOut = spec.anim.empty() && !spec.box ? kTicksPerSecond / 2 : 0;
    Id track = 0;
    for (auto& t : doc_.seq().tracks)
        if (t->kind == TrackKind::Video && !t->locked) {
            bool free = true;
            for (auto& k : t->clips) free &= k.end() <= c.start || k.start >= c.end();
            if (free) {
                bool above = true;
                for (auto& q : doc_.seq().tracks) {
                    if (q == t)
                        above = false;
                    else if (!above && q->kind == TrackKind::Video)
                        for (auto& k : q->clips)
                            if (k.end() > c.start && k.start < c.end()) free = false;
                }
                if (free) {
                    track = t->id;
                    break;
                }
            }
        }
    auto p = doc_.committed();
    if (!track) {
        auto r = edit::addTrack(*p, doc_.seqId(), TrackKind::Video);
        p = r.project;
        track = r.ids[0];
    }
    auto r = edit::place(*p, doc_.seqId(), {{track, c}}, PlaceMode::Overwrite);
    if (doc_.apply(r, tr("Título"))) doc_.select({r.ids[0]});
}
bool MainWindow::confirmDiscard() {
    if (!doc_.dirty()) return true;
    const auto r =
        QMessageBox::question(this, tr("Cambios sin guardar"), tr("¿Guardar los cambios del proyecto?"),
                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (r == QMessageBox::Save) return save(false);
    if (r == QMessageBox::Discard) QFile::remove(doc_.autosavePath());
    return r == QMessageBox::Discard;
}
bool MainWindow::save(bool as) {
    QString f = doc_.path();
    if (as || f.isEmpty())
        f = QFileDialog::getSaveFileName(this, tr("Guardar proyecto"), f, tr("Proyecto (*.fgproj)"));
    if (f.isEmpty()) return false;
    if (!f.endsWith(".fgproj")) f += ".fgproj";
    const bool ok = doc_.save(f);
    if (ok) showMessage(tr("Guardado"), false);
    refreshTitle();
    return ok;
}
void MainWindow::refreshTitle() {
    name_->setText((doc_.path().isEmpty() ? tr("Sin título") : QFileInfo(doc_.path()).completeBaseName()) +
                   (doc_.dirty() ? " •" : ""));
    setWindowTitle(
        QString("%1%2 — Fotograma")
            .arg(doc_.path().isEmpty() ? tr("Sin título") : QFileInfo(doc_.path()).completeBaseName(),
                 doc_.dirty() ? "*" : ""));
}
void MainWindow::showMessage(const QString& s, bool err) {
    statusBar()->setStyleSheet(err ? "QStatusBar{color:#ff8a7d}" : "");
    statusBar()->showMessage(s, err ? 12000 : 4000);
}
void MainWindow::openFiles(const QStringList& f) {
    QStringList m;
    for (auto& s : f)
        if (s.endsWith(".fgproj", Qt::CaseInsensitive)) {
            if (doc_.open(s)) timeline_->fit();
        } else
            m << s;
    if (!m.isEmpty()) doc_.import(m);
}
void MainWindow::closeEvent(QCloseEvent* e) {
    bool busy = false;
    for (auto& i : doc_.queue.items())
        busy |= i.state == RenderQueue::State::Pending || i.state == RenderQueue::State::Running;
    if (busy &&
        QMessageBox::question(this, tr("Exportación en curso"),
                              tr("Si sales ahora se cancelan las exportaciones pendientes. ¿Salir?")) !=
            QMessageBox::Yes) {
        e->ignore();
        return;
    }
    if (!confirmDiscard()) {
        e->ignore();
        return;
    }
    doc_.engine.pause();
    e->accept();
}
void MainWindow::beatAction(bool cut) {
    doc_.withBeats([this, cut](const std::vector<Tick>& v, double bpm) {
        if (cut) {
            if (auto r = cutToBeats(*doc_.committed(), doc_.seqId(), v); doc_.apply(r, tr("Cortes al ritmo")))
                showMessage(tr("%1 cortes ajustados a %2 pulsos por minuto").arg(r.applied).arg(bpm, 0, 'f', 0), false);
            return;
        }
        auto r = edit::modifySequence(*doc_.committed(), doc_.seqId(), [&](Sequence& s) {
            std::erase_if(s.markers, [](auto& m) { return m.color == "#5ad1c0"; });  // repetir los reemplaza
        });
        auto p = std::make_shared<Project>(*r.project);
        r = edit::modifySequence(*p, doc_.seqId(), [&](Sequence& s) {
            for (Tick t : v) s.markers.push_back({p->nextId++, snapToFrame(t, s.fps), 0, "", "#5ad1c0"});
            std::sort(s.markers.begin(), s.markers.end(), [](auto& a, auto& b) { return a.at < b.at; });
        });
        auto q = std::make_shared<Project>(*r.project);
        q->nextId = p->nextId;
        if (doc_.apply({q, {}, 0, {}}, tr("Marcar el ritmo")))
            showMessage(tr("Ritmo marcado: los clips se pegan a los golpes al moverlos"), false);
    });
}
void MainWindow::setSimple(bool on) {
    simple_ = on;
    QSettings().setValue("simple", on);
    simpleBtn_->setChecked(on);
    seg_->setVisible(!on);
    quality_->setVisible(!on);
    stat_->setVisible(!on);
    for (auto* a : proTools_) a->setVisible(!on);
    if (on && timeline_->tool() != Tool::Select && timeline_->tool() != Tool::Razor) timeline_->setTool(Tool::Select);
    insp_->setSimple(on);
    if (on && space_ != 0) workspace(0);
}
void MainWindow::quickExport() {
    if (doc_.seq().duration() <= 0) {
        showMessage(tr("Añade primero algún video al timeline"), false);
        return;
    }
    if (doc_.mattesPending()) {
        showMessage(tr("Espera a que termine de separarse el fondo antes de exportar"), false);
        return;
    }
    QDialog d(this);
    d.setWindowTitle(tr("Exportar"));
    d.setMinimumWidth(440);
    auto* v = new QVBoxLayout(&d);
    v->setContentsMargins(18, 16, 18, 14);
    v->setSpacing(10);
    v->addWidget(new QLabel(tr("¿Dónde lo vas a publicar?")));
    auto* what = new QComboBox;
    what->addItem(tr("TikTok, Reels o Shorts · vertical 1080×1920"), "tiktok");
    what->addItem(tr("YouTube · 1920×1080"), "yt1080");
    what->addItem(tr("Tal como está la secuencia · %1×%2").arg(doc_.seq().width).arg(doc_.seq().height), "match");
    what->setCurrentIndex(doc_.seq().height > doc_.seq().width ? 0 : 2);
    v->addWidget(what);
    auto* row = new QHBoxLayout;
    const QString base = doc_.path().isEmpty() ? tr("Mi video") : QFileInfo(doc_.path()).completeBaseName();
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/Fotograma";
    QString first = dir + "/" + base + ".mp4";
    for (int i = 2; QFile::exists(first); ++i) first = QString("%1/%2 (%3).mp4").arg(dir, base).arg(i);
    auto* path = new QLineEdit(first);
    auto* pick = new QPushButton(tr("Cambiar…"));
    row->addWidget(path, 1);
    row->addWidget(pick);
    v->addLayout(row);
    connect(pick, &QPushButton::clicked, &d, [&] {
        QString f = QFileDialog::getSaveFileName(&d, tr("Guardar el video"), path->text(), "*.mp4");
        if (!f.isEmpty()) path->setText(f.endsWith(".mp4", Qt::CaseInsensitive) ? f : f + ".mp4");
    });
    auto* bar = new QProgressBar;
    bar->setRange(0, 1000);
    bar->hide();
    auto* info = new QLabel;
    info->setWordWrap(true);
    info->hide();
    v->addWidget(bar);
    v->addWidget(info);
    auto* bb = new QDialogButtonBox;
    auto* go = bb->addButton(tr("Exportar"), QDialogButtonBox::ActionRole);
    go->setProperty("primary", true);
    auto* close = bb->addButton(tr("Cerrar"), QDialogButtonBox::RejectRole);
    v->addWidget(bb);
    int job = 0;
    QTimer poll;
    connect(go, &QPushButton::clicked, &d, [&] {
        for (auto& m : doc_.committed()->media)
            if (QFileInfo(qs(m->path)) == QFileInfo(path->text())) {
                info->setText(tr("Ese archivo es uno de los videos del proyecto: elige otro nombre."));
                info->show();
                return;
            }
        for (auto& x : exportPresets())
            if (qs(x.id) == what->currentData().toString()) {
                ExportJob j;
                j.project = doc_.committed();
                j.seq = doc_.seqId();
                j.spec = x.spec;
                j.spec.path = u8(QDir::cleanPath(path->text()));
                j.fill = x.fill;
                j.label = u8(QFileInfo(path->text()).fileName());
                QDir().mkpath(QFileInfo(path->text()).path());
                job = doc_.queue.add(std::move(j));
            }
        go->setEnabled(false);
        what->setEnabled(false);
        path->setEnabled(false);
        pick->setEnabled(false);
        close->setText(tr("Cancelar"));
        bar->show();
        info->setText(tr("Exportando…"));
        info->show();
        poll.start(120);
    });
    connect(&poll, &QTimer::timeout, &d, [&] {
        for (auto& i : doc_.queue.items())
            if (i.id == job) {
                bar->setValue(int(i.progress * 1000));
                if (i.state == RenderQueue::State::Pending || i.state == RenderQueue::State::Running) return;
                poll.stop();
                close->setText(tr("Cerrar"));
                info->setText(i.state == RenderQueue::State::Done ? tr("Listo. Guardado en %1").arg(qs(i.path))
                                                                  : tr("No se pudo exportar: %1").arg(qs(i.message)));
            }
    });
    connect(close, &QPushButton::clicked, &d, [&] {
        if (poll.isActive()) doc_.queue.cancel(job);
        d.accept();
    });
    d.exec();
    if (poll.isActive()) doc_.queue.cancel(job);
}

void MainWindow::smokeTest(const QString& dir) {
    // Construye un montaje con lo importado y recorre la interfaz. Cada paso espera a que el anterior se vea.
    QDir().mkpath(dir);
    auto shot = [this, dir](const QString& n) { grab().save(dir + "/" + n + ".png"); };
    auto* log = new QStringList;
    connect(&doc_, &Document::message, this, [log](const QString& s, bool err) {
        if (err) *log << "ERROR " + s;
    });
    auto wait = [](int ms) {
        QEventLoop l;
        QTimer::singleShot(ms, &l, &QEventLoop::quit);
        l.exec();
    };
    QTimer::singleShot(1500, this, [=, this] {
        const auto& med = doc_.project()->media;
        if (med.empty()) {
            *log << "ERROR sin medios";
        } else {
            if (doc_.seq().duration() == 0) {
                for (auto& m : std::vector<MediaPtr>(med)) insertMedia(m->id, false);
                const Tick d = doc_.seq().duration();
                auto snap = [&](double k) { return snapToFrame(Tick(double(d) * k), doc_.seq().fps); };
                doc_.apply(edit::split(*doc_.committed(), doc_.seqId(), snap(.18)), "Cortar");
                auto s = edit::split(*doc_.committed(), doc_.seqId(), snap(.4));
                doc_.apply(s, "Cortar");
                auto p = doc_.committed();
                for (Id i : s.ids) p = edit::setTransition(*p, doc_.seqId(), i, kTicksPerSecond).project;
                doc_.apply({p, {}, 0, {}}, "Disolvencia");
                seek(snap(.05));
                wait(50);
                addTitle();
                doc_.editSelection("Texto", true, [](Clip& c) { c.title.text = "Fotograma"; });
                doc_.apply(
                    edit::addMarker(*doc_.committed(), doc_.seqId(), {0, snap(.3), 0, "Revisar", "#e0a030"}),
                    "Marcador");
                doc_.apply(edit::addMarker(*doc_.committed(), doc_.seqId(),
                                           {0, snap(.5), snap(.2), "Región 1", "#5aa0d8"}),
                           "Región");
            }
            timeline_->fit();
            seek(snapToFrame(doc_.seq().duration() / 12, doc_.seq().fps));
            wait(1800);
            shot("1_edicion");
            auto first = doc_.seq().tracks[0]->clips[0];
            std::set<Id> sel;
            for (Id i : edit::withLinked(*doc_.project(), doc_.seqId(), {first.id})) sel.insert(i);
            doc_.select(sel);
            workspace(1, false);
            doc_.editSelection(
                "Etalonaje", true,
                [](Clip& c) {
                    c.grade.gain = {1.12, 1.0, .88};
                    c.grade.lift = {-.02, 0, .03};
                    c.grade.contrast = 1.1;
                },
                TrackKind::Video);
            wait(1200);
            shot("2_color");
            workspace(2, false);
            const auto t0 = doc_.engine.stats();
            seek(0);
            doc_.engine.play();
            QElapsedTimer el;
            el.start();
            wait(3000);
            const double at = toSeconds(doc_.engine.position()), wall = el.elapsed() / 1000.;
            shot("3_audio");
            doc_.engine.pause();
            const auto t1 = doc_.engine.stats();
            *log << QString("audio: %1").arg(qs(t1.audio))
                 << QString("reproduccion: %1 s de secuencia en %2 s reales")
                        .arg(at, 0, 'f', 2)
                        .arg(wall, 0, 'f', 2)
                 << QString("mostrados %1, descartados %2, render %3 ms, vista 1/%4")
                        .arg(t1.shown - t0.shown)
                        .arg(t1.dropped - t0.dropped)
                        .arg(t1.renderMs, 0, 'f', 1)
                        .arg(t1.divisor);
            workspace(0, false);
            const Id main = doc_.seqId();
            const int clipsBefore = int(doc_.seq().tracks[0]->clips.size());
            doc_.select({});
            lib_->showPage(Library::Filters);
            seek(kTicksPerSecond);
            wait(300);
            lib_->applyLook("filter", "cine");
            lib_->applyLook("effect", "zoom_in");
            wait(700);
            shot("5_filtros");
            lib_->showPage(Library::Effects);
            wait(400);
            shot("6_efectos");
            lib_->showPage(Library::Transitions);
            doc_.select({});
            lib_->applyLook("transition", "circle");
            wait(900);
            shot("7_transiciones");
            lib_->showPage(Library::Text);
            wait(300);
            shot("8_texto");
            lib_->showPage(Library::Templates);
            QStringList names;
            pool_->setSort(0);
            for (Id i : pool_->ordered()) names << qs(doc_.project()->findMedia(i)->name);
            *log << "orden A-Z: " + names.join(" | ");
            pool_->setSort(1);
            names.clear();
            for (Id i : pool_->ordered()) names << qs(doc_.project()->findMedia(i)->name);
            *log << "orden Z-A: " + names.join(" | ");
            pool_->setSort(0);
            const bool ok = lib_->useTemplate("viaje");
            for (int i = 0; i < 300 && doc_.taskBusy(); ++i) wait(100);
            wait(1200);
            doc_.engine.pause();
            seek(snapToFrame(fromSeconds(1.2), doc_.seq().fps));
            timeline_->fit();
            wait(1200);
            shot("9_plantillas");
            *log << QString("plantilla: %1, %2 clips, %3x%4")
                        .arg(ok ? "ok" : "ERROR")
                        .arg(doc_.seq().tracks[0]->clips.size())
                        .arg(doc_.seq().width)
                        .arg(doc_.seq().height);
            // Funciones de video corto, sobre la plantilla.
            auto idle = [&](int s) {
                for (int i = 0; i < s * 10 && doc_.taskBusy(); ++i) wait(100);
                wait(300);
                return !doc_.taskBusy();
            };
            auto check = [&](const QString& n, bool good) { *log << n + (good ? ": ok" : ": ERROR"); };
            auto clips = [&](TrackKind k) {
                size_t n = 0;
                for (auto& t : doc_.seq().tracks)
                    if (t->kind == k) n += t->clips.size();
                return n;
            };
            seek(fromSeconds(1));
            wait(300);
            size_t v0 = clips(TrackKind::Video), a0 = clips(TrackKind::Audio);
            lib_->showPage(Library::Stickers);
            check("sticker", doc_.addSticker(keepAsset("stickers/fuego.png"), "Fuego") && clips(TrackKind::Video) == v0 + 1);
            {
                const Id st = *doc_.selection().begin();
                doc_.apply(edit::addKey(*doc_.committed(), doc_.seqId(), {st}, doc_.engine.position()), "Punto");
                seek(fromSeconds(2.5));
                wait(200);
                doc_.editTransform("Mover", true, [](Transform& t) { t.x = .25; t.y = .2; t.scale = .45; });
                check("animacion", doc_.project()->findClip(doc_.seqId(), st)->keys.size() == 2);
                seek(snapToFrame(fromSeconds(1.8), doc_.seq().fps));
            }
            wait(900);
            shot("10_stickers");
            lib_->showPage(Library::Sounds);
            check("sonido", doc_.placeAudio(keepAsset("sonidos/campanita.wav"), fromSeconds(1), "Sonidos", "Campanita") &&
                                clips(TrackKind::Audio) == a0 + 1);
            wait(600);
            shot("11_sonidos");
            lib_->showPage(Library::Voice);
            if (qEnvironmentVariableIsSet("FG_FAKE_MIC")) {
                seek(0);
                wait(200);
                a0 = clips(TrackKind::Audio);
                lib_->voicePage()->toggleRecording();
                wait(4600);
                shot("12_grabando");
                lib_->voicePage()->toggleRecording();
                wait(400);
                check("grabar voz", clips(TrackKind::Audio) == a0 + 1 && doc_.primary(TrackKind::Audio) &&
                                        doc_.primary(TrackKind::Audio)->start == 0);
            }
            if (models::installed("voz-espana") || qEnvironmentVariableIsSet("FG_YES")) {
                seek(fromSeconds(.5));
                a0 = clips(TrackKind::Audio);
                lib_->voicePage()->setText(tr("Hola, este video se editó con Fotograma. Los subtítulos se escribieron solos."));
                lib_->voicePage()->readAloud();
                check("leer texto", idle(120) && clips(TrackKind::Audio) == a0 + 1);
            }
            if (models::installed("oido-preciso")) {
                Id voz = 0;
                for (auto& t : doc_.seq().tracks)
                    for (auto& c : t->clips)
                        if (qs(c.name).startsWith("Lectura")) voz = t->id;
                lib_->showPage(Library::Captions);
                ai::CaptionOptions o;
                doc_.makeCaptions(models::path("oido-preciso"), voz, o, captionStyles()[1].spec, .24);
                check("subtitulos", idle(240) && doc_.captions().size() >= 3);
                QString all;
                for (auto& c : doc_.captions()) all += qs(c.title.text) + " / ";
                *log << "texto: " + all;
                if (!doc_.captions().empty()) {
                    const auto c = doc_.captions()[doc_.captions().size() / 2];
                    doc_.select({c.id});
                    seek(snapToFrame(c.start + c.duration / 2, doc_.seq().fps));
                }
                check("srt", lib_->captionsPage()->exportSrt(dir + "/subtitulos.srt"));
                timeline_->fit();
                wait(1500);
                shot("13_subtitulos");
            }
            {
                Id who = 0;
                for (auto& c : doc_.seq().tracks[0]->clips)
                    if (auto* m = doc_.project()->findMedia(c.sourceId); !who && m && qs(m->name).startsWith("persona")) who = c.id;
                if (who) {
                    const auto c = *doc_.project()->findClip(doc_.seqId(), who);
                    doc_.select({who});
                    seek(snapToFrame(c.start + c.duration * 2 / 3, doc_.seq().fps));
                    doc_.cutout(Cutout::Blur);
                    wait(200);
                    check("fondo", idle(240) && !doc_.mattesPending());
                    wait(900);
                    shot("14_fondo");
                }
            }
            if (const Id mus = doc_.musicMedia()) {
                beatAction(false);
                idle(60);
                *log << QString("ritmo: %1 marcas en %2").arg(doc_.seq().markers.size()).arg(qs(doc_.project()->findMedia(mus)->name));
            }
            setSimple(true);
            wait(700);
            shot("15_simple");
            setSimple(false);
            const Id montage = doc_.seqId();
            deliver_->setOutput(dir + "/corto.mp4");
            deliver_->add();
            for (int i = 0; i < 2400; ++i) {
                wait(100);
                auto q = doc_.queue.items();
                if (!q.empty() && q.back().state != RenderQueue::State::Running && q.back().state != RenderQueue::State::Pending) break;
            }
            check("exportar corto", !doc_.queue.items().empty() && doc_.queue.items().back().state == RenderQueue::State::Done);
            doc_.queue.clearFinished();
            Q_UNUSED(montage);
            doc_.openSequence(main);
            *log << QString("secuencia original intacta: %1")
                        .arg(int(doc_.seq().tracks[0]->clips.size()) == clipsBefore ? "ok" : "ERROR");
            timeline_->fit();
            workspace(3, false);
            deliver_->setOutput(dir + "/smoke.mp4");
            deliver_->add();
            for (int i = 0; i < 1200; ++i) {
                wait(100);
                auto q = doc_.queue.items();
                if (!q.empty() && q[0].state != RenderQueue::State::Running &&
                    q[0].state != RenderQueue::State::Pending)
                    break;
            }
            wait(500);
            shot("4_entrega");
            for (auto& q : doc_.queue.items())
                *log << QString("exportacion: estado %1, %2").arg(int(q.state)).arg(qs(q.message));
            *log << QString("guardar: %1").arg(doc_.save(dir + "/smoke.fgproj") ? "ok" : "ERROR");
            while (!doc_.undoLabel().isEmpty()) doc_.undo();
            *log << QString("deshacer todo: %1 clips").arg(doc_.seq().tracks[0]->clips.size());
            *log << QString("reabrir: %1").arg(doc_.open(dir + "/smoke.fgproj") ? "ok" : "ERROR");
        }
        for (auto& e : doc_.engine.takeErrors()) *log << "ERROR " + qs(e);
        QFile f(dir + "/informe.txt");
        if (f.open(QIODevice::WriteOnly)) f.write(log->join("\n").toUtf8() + "\n");
        QApplication::exit(log->filter("ERROR").isEmpty() ? 0 : 1);
    });
}

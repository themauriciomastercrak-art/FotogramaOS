#include "creator.h"
#include "ai/runtime.h"
#include "engine/looks.h"
#include "models.h"
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPainter>
#include <algorithm>
#include <cmath>
using namespace fg;

const std::vector<CaptionStyle>& captionStyles() {
    static const std::vector<CaptionStyle> v = [] {
        auto s = [](const char* id, const char* name, double size, const char* color, const char* mode,
                    const char* mark, bool outline, const char* box, bool up) {
            TitleSpec t;
            t.caption = true;
            t.size = size;
            t.color = color;
            t.wordMode = mode;
            t.wordColor = mark;
            t.outline = outline;
            t.box = *box;
            if (*box) t.boxColor = box;
            t.shadow = !outline && !*box;
            return CaptionStyle{id, name, t, up};
        };
        return std::vector<CaptionStyle>{
            s("marca", "Palabra en color", .045, "#ffffff", "color", "#ffd23f", true, "", false),
            s("caja", "Palabra en caja", .045, "#ffffff", "box", "#ff7a2f", true, "", false),
            s("grande", "De a una palabra", .075, "#ffffff", "single", "#ffe14d", true, "", true),
            s("suma", "Se va escribiendo", .045, "#ffffff", "build", "#7df0c5", true, "", false),
            s("mayus", "Mayúsculas verdes", .048, "#ffffff", "color", "#43f06b", true, "", true),
            s("cartel", "Cartel claro", .04, "#16171b", "color", "#e2470f", false, "#ffffff", false),
            s("noche", "Cartel oscuro", .04, "#ffffff", "color", "#ffc23f", false, "#16171b", false),
            s("limpio", "Limpio", .038, "#ffffff", "", "#ffffff", false, "", false)};
    }();
    return v;
}
static QLabel* section(const QString& s) {
    auto* l = new QLabel(s);
    l->setProperty("head", true);
    return l;
}
static QLabel* note(const QString& s) {
    auto* l = new QLabel(s);
    l->setProperty("dim", true);
    l->setWordWrap(true);
    return l;
}
// Lo ya descargado antes que lo que habría que bajar.
static void preferInstalled(QComboBox* c) {
    for (int i = 0; i < c->count(); ++i)
        if (models::installed(c->itemData(i).toString())) {
            c->setCurrentIndex(i);
            return;
        }
}
CaptionsPage::CaptionsPage(Document& d, QWidget* p) : QWidget(p), doc_(d) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(10, 10, 8, 10);
    v->setSpacing(6);
    go_ = new QPushButton(tr("Crear subtítulos automáticos"));
    go_->setProperty("primary", true);
    go_->setToolTip(tr("Escucha las voces de la secuencia y escribe los subtítulos en este equipo"));
    v->addWidget(go_);
    auto* h = new QHBoxLayout;
    source_ = new QComboBox;
    source_->setToolTip(tr("Qué audio se escucha. Si hay música fuerte, elige solo la pista de la voz"));
    words_ = new QComboBox;
    words_->addItems({tr("Frases cortas"), tr("2 palabras"), tr("Frases largas")});
    words_->setToolTip(tr("Cuánto texto aparece a la vez"));
    h->addWidget(source_, 1);
    h->addWidget(words_);
    v->addLayout(h);
    model_ = new QComboBox;
    for (auto& m : models::catalog())
        if (!m.voice) model_->addItem("", QString(m.id));
    model_->setToolTip(tr("Modelo que reconoce la voz. Se descarga una sola vez"));
    v->addWidget(model_);
    preferInstalled(model_);
    QList<CardGrid::Card> cards;
    for (auto& s : captionStyles()) cards << CardGrid::Card{s.id, tr(s.name.toUtf8()), ""};
    styles_ = new CardGrid("caption", cards, {160, 90}, [](const QString& id, double t) {
        QImage o(160, 90, QImage::Format_RGB32);
        QPainter g(&o);
        QLinearGradient bg(0, 0, 160, 90);
        bg.setColorAt(0, QColor(0x3d, 0x4a, 0x63));
        bg.setColorAt(1, QColor(0x6a, 0x4a, 0x55));
        g.fillRect(o.rect(), bg);
        for (auto& s : captionStyles())
            if (s.id == id) {
                TitleSpec z = s.spec;
                z.text = u8(s.upper ? tr("ASÍ SE VERÁ") : tr("Así se verá"));
                z.size = s.spec.wordMode == "single" ? .34 : .21;
                z.active = t < 0 ? 1 : int(t / .4) % 3;
                const auto im = rasterizeTitle(z, 320, 180);
                QImage q(320, 180, QImage::Format_RGBA64_Premultiplied);
                for (int y = 0; y < 180; ++y) std::memcpy(q.scanLine(y), im->row(y), 320 * 8);
                g.setRenderHint(QPainter::SmoothPixmapTransform);
                g.drawImage(QRect(0, 0, 160, 90), q);
            }
        return o;
    });
    styles_->setCurrent(captionStyles()[0].id);
    styles_->setMinimumHeight(150);
    v->addWidget(styles_, 3);
    size_ = new Param(tr("Tamaño"), 2, 14, 4.5, 1, " %");
    pos_ = new Param(tr("Altura"), -45, 45, 24, 0, " %");
    v->addWidget(size_);
    v->addWidget(pos_);
    list_ = new QTableWidget(0, 2);
    list_->horizontalHeader()->hide();
    list_->verticalHeader()->hide();
    list_->setColumnWidth(0, 58);
    list_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    list_->setSelectionBehavior(QAbstractItemView::SelectRows);
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_->setMinimumHeight(90);
    v->addWidget(list_, 4);
    auto* b = new QHBoxLayout;
    srt_ = new QPushButton(tr("Guardar .srt…"));
    clear_ = new QPushButton(tr("Quitar todos"));
    b->addWidget(srt_);
    b->addWidget(clear_);
    v->addLayout(b);
    connect(go_, &QPushButton::clicked, this, &CaptionsPage::generate);
    connect(srt_, &QPushButton::clicked, this, [this] { exportSrt(); });
    connect(clear_, &QPushButton::clicked, this, [this] {
        std::vector<Id> v;
        for (auto& c : doc_.captions()) v.push_back(c.id);
        if (!v.empty()) doc_.apply(edit::remove(*doc_.committed(), doc_.seqId(), v, false), tr("Quitar subtítulos"));
    });
    connect(styles_, &CardGrid::picked, this, &CaptionsPage::restyle);
    auto all = [this](const QString& n, bool commit, const std::function<void(Clip&)>& f) {
        std::vector<Id> v;
        for (auto& c : doc_.captions()) v.push_back(c.id);
        if (v.empty()) return;
        auto r = edit::modifyClips(*doc_.committed(), doc_.seqId(), v, f);
        if (commit)
            doc_.apply(r, n);
        else
            doc_.setPreview(r);
    };
    for (bool commit : {false, true}) {
        connect(size_, commit ? &Param::commit : &Param::live, this, [=](double x) {
            all(tr("Tamaño de los subtítulos"), commit, [x](Clip& c) { c.title.size = x / 100; });
        });
        connect(pos_, commit ? &Param::commit : &Param::live, this, [=](double x) {
            all(tr("Altura de los subtítulos"), commit, [x](Clip& c) {
                c.keys.clear();
                c.xf.y = x / 100;
            });
        });
    }
    connect(list_, &QTableWidget::cellClicked, this, [this](int r, int) {
        if (r < 0 || size_t(r) >= ids_.size()) return;
        if (auto* c = doc_.project()->findClip(doc_.seqId(), ids_[size_t(r)])) {
            doc_.engine.seek(c->start + frameDuration(doc_.seq().fps));
            doc_.select({c->id});
        }
    });
    connect(list_, &QTableWidget::cellChanged, this, [this](int r, int k) {
        if (quiet_ || k != 1 || size_t(r) >= ids_.size()) return;
        const std::string t = u8(list_->item(r, 1)->text());
        doc_.apply(edit::modifyClips(*doc_.committed(), doc_.seqId(), {ids_[size_t(r)]},
                                     [&](Clip& c) {
                                         c.title.text = t;
                                         retimeWords(c);
                                     }),
                   tr("Corregir subtítulo"));
    });
    connect(&d, &Document::changed, this, &CaptionsPage::refresh);
    connect(&d, &Document::taskChanged, this, [this] { go_->setEnabled(!doc_.taskBusy()); });
    refresh();
}
void CaptionsPage::refresh() {
    quiet_ = true;
    const auto cur = source_->currentData().toLongLong();
    source_->clear();
    source_->addItem(tr("Todo el audio"), qlonglong(0));
    for (auto& t : doc_.seq().tracks)
        if (t->kind == TrackKind::Audio && !t->clips.empty()) source_->addItem(tr("Solo %1").arg(qs(t->name)), qlonglong(t->id));
    source_->setCurrentIndex(std::max(0, source_->findData(cur)));
    for (int i = 0; i < model_->count(); ++i) {
        auto* m = models::find(model_->itemData(i).toString());
        model_->setItemText(i, tr("%1 · %2%3")
                                   .arg(tr(m->name), tr(m->about),
                                        models::installed(m->id) ? QString() : tr(" · %1 MB").arg(m->size / 1000000)));
    }
    const auto caps = doc_.captions();
    std::vector<Id> ids;
    for (auto& c : caps) ids.push_back(c.id);
    srt_->setEnabled(!caps.empty());
    clear_->setEnabled(!caps.empty());
    {
        ids_ = ids;
        list_->setRowCount(int(caps.size()));
        for (int i = 0; i < int(caps.size()); ++i) {
            const auto& c = caps[size_t(i)];
            const int s = int(toSeconds(c.start) * 10);
            auto put = [&](int k, const QString& t) {
                auto* it = list_->item(i, k);
                if (!it) list_->setItem(i, k, it = new QTableWidgetItem);
                if (it->text() != t) it->setText(t);
                it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | (k ? Qt::ItemIsEditable : Qt::NoItemFlags));
            };
            put(0, QString("%1:%2,%3").arg(s / 600).arg(s / 10 % 60, 2, 10, QChar('0')).arg(s % 10));
            put(1, qs(c.title.text));
        }
    }
    if (!caps.empty()) {
        size_->setValue(caps[0].title.size * 100);
        pos_->setValue(caps[0].xf.y * 100);
    }
    quiet_ = false;
}
void CaptionsPage::generate() {
    if (doc_.seq().duration() <= 0) {
        emit doc_.message(tr("Pon primero un video con voz en el timeline"), false);
        return;
    }
    if (!ai::available()) {
        emit doc_.message(tr("Falta la carpeta «motor» o está incompleta. Vuelve a instalar Fotograma"), true);
        return;
    }
    const QString id = model_->currentData().toString();
    if (!models::ensure(this, id)) return;
    refresh();
    const CaptionStyle* st = &captionStyles()[0];
    for (auto& s : captionStyles())
        if (s.id == styles_->current()) st = &s;
    ai::CaptionOptions o;
    const int w = words_->currentIndex();
    const bool wide = doc_.seq().width > doc_.seq().height;
    o.maxWords = w == 1 ? 2 : w == 2 ? 9 : wide ? 6 : 4;
    o.maxChars = w == 1 ? 18 : w == 2 ? 42 : wide ? 34 : 22;
    o.upper = st->upper;
    o.stripPunctuation = w != 2;
    TitleSpec spec = st->spec;
    if (wide) spec.size *= 1.45;  // el tamaño va respecto al alto
    doc_.makeCaptions(models::path(id), source_->currentData().toLongLong(), o, spec, wide ? .36 : .24);
}
void CaptionsPage::restyle(const QString& id) {
    styles_->setCurrent(id);
    std::vector<Id> v;
    for (auto& c : doc_.captions()) v.push_back(c.id);
    if (v.empty()) return;
    const bool wide = doc_.seq().width > doc_.seq().height;
    for (auto& s : captionStyles())
        if (s.id == id)
            doc_.apply(edit::modifyClips(*doc_.committed(), doc_.seqId(), v,
                                         [&](Clip& c) {
                                             TitleSpec t = s.spec;
                                             if (wide) t.size *= 1.45;
                                             t.font = c.title.font;
                                             t.words = c.title.words;
                                             t.text = s.upper ? u8(qs(c.title.text).toUpper()) : c.title.text;
                                             c.title = t;
                                         }),
                       tr("Estilo de los subtítulos"));
}
bool CaptionsPage::exportSrt(const QString& to) {
    QString f = to.isEmpty() ? QFileDialog::getSaveFileName(this, tr("Guardar subtítulos"), {}, tr("Subtítulos (*.srt)"))
                             : to;
    if (f.isEmpty()) return false;
    if (!f.endsWith(".srt", Qt::CaseInsensitive)) f += ".srt";
    QFile o(f);
    const std::string s = "\xEF\xBB\xBF" + ai::toSrt(*doc_.committed(), doc_.seqId());
    const bool ok = o.open(QIODevice::WriteOnly) && o.write(s.data(), qint64(s.size())) == qint64(s.size());
    emit doc_.message(ok ? tr("Subtítulos guardados") : tr("No se pudo escribir el archivo"), !ok);
    return ok;
}

VoicePage::VoicePage(Document& d, QWidget* p) : QWidget(p), doc_(d) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(10, 4, 8, 10);
    v->setSpacing(6);
    v->addWidget(section(tr("Grabar mi voz")));
    v->addWidget(note(tr("Graba mientras ves el video. Se coloca sola donde está el cabezal.")));
    auto* h = new QHBoxLayout;
    rec_ = new QPushButton(tr("Grabar"));
    rec_->setObjectName("record");
    rec_->setMinimumHeight(38);
    rec_->setIcon(theme::icon("mic"));
    meter_ = new MeterBar;
    meter_->setMinimumHeight(38);
    meter_->setFixedHeight(38);
    h->addWidget(rec_, 1);
    h->addWidget(meter_);
    v->addLayout(h);
    state_ = note("");
    v->addWidget(state_);
    count_ = new QCheckBox(tr("Cuenta atrás de 3 segundos"));
    count_->setChecked(true);
    mute_ = new QCheckBox(tr("Silenciar el video mientras grabo"));
    mute_->setChecked(true);
    mute_->setToolTip(tr("Evita que el micrófono vuelva a grabar lo que sale por los parlantes"));
    v->addWidget(count_);
    v->addWidget(mute_);
    v->addWidget(section(tr("Leer un texto en voz alta")));
    text_ = new QPlainTextEdit;
    text_->setPlaceholderText(tr("Escribe lo que quieres que diga…"));
    text_->setMinimumHeight(80);
    v->addWidget(text_, 1);
    voice_ = new QComboBox;
    for (auto& m : models::catalog())
        if (m.voice) voice_->addItem("", QString(m.id));
    v->addWidget(voice_);
    speed_ = new Param(tr("Velocidad"), 60, 160, 100, 0, " %");
    v->addWidget(speed_);
    show_ = new QCheckBox(tr("Mostrar también el texto en pantalla"));
    v->addWidget(show_);
    say_ = new QPushButton(tr("Añadir la voz en el cabezal"));
    say_->setProperty("primary", true);
    v->addWidget(say_);
    v->addWidget(note(tr("Las voces son sintéticas y se generan en este equipo.")));
    v->addStretch();
    auto names = [this] {
        for (int i = 0; i < voice_->count(); ++i) {
            auto* m = models::find(voice_->itemData(i).toString());
            voice_->setItemText(i, tr(m->name) + (models::installed(m->id) ? "" : tr(" · %1 MB").arg(m->size / 1000000)));
        }
    };
    names();
    preferInstalled(voice_);
    connect(rec_, &QPushButton::clicked, this, &VoicePage::toggleRecording);
    connect(say_, &QPushButton::clicked, this, [=, this] {
        readAloud();
        names();
    });
    connect(&d, &Document::taskChanged, this, [this] { say_->setEnabled(!doc_.taskBusy()); });
    timer_.setInterval(30);
    connect(&timer_, &QTimer::timeout, this, &VoicePage::tick);
}
void VoicePage::readAloud() {
    const QString t = text_->toPlainText().trimmed();
    if (t.isEmpty()) {
        emit doc_.message(tr("Escribe primero el texto que quieres que lea"), false);
        return;
    }
    if (!ai::available()) {
        emit doc_.message(tr("Falta la carpeta «motor» o está incompleta. Vuelve a instalar Fotograma"), true);
        return;
    }
    const QString id = voice_->currentData().toString();
    if (models::ensure(this, id)) doc_.speak(t, models::path(id), speed_->value() / 100, show_->isChecked());
}
void VoicePage::toggleRecording() {
    if (mic_) {
        finish();
        return;
    }
    if (countdown_ > 0) {
        countdown_ = 0;
        timer_.stop();
        rec_->setText(tr("Grabar"));
        state_->clear();
        return;
    }
    doc_.engine.pause();
    if (!count_->isChecked()) {
        begin();
        return;
    }
    countdown_ = 3;
    t0_ = steadySeconds();
    rec_->setText("3");
    timer_.start();
}
void VoicePage::begin() {
    countdown_ = 0;
    try {
        mic_ = openMicrophone();
    } catch (const std::exception& e) {
        timer_.stop();
        rec_->setText(tr("Grabar"));
        state_->setText(QString::fromUtf8(e.what()));
        emit doc_.message(QString::fromUtf8(e.what()), true);
        return;
    }
    at_ = snapToFrame(doc_.engine.position(), doc_.seq().fps);
    sync_ = -1;
    t0_ = steadySeconds();
    played_ = doc_.seq().duration() > at_ + kTicksPerSecond / 5;
    if (played_) {
        if (mute_->isChecked())
            doc_.setPreview(edit::modifySequence(*doc_.committed(), doc_.seqId(), [](Sequence& s) { s.masterGainDb = -120; }));
        doc_.engine.play();
    }
    rec_->setText(tr("Detener"));
    rec_->setProperty("on", true);
    rec_->style()->polish(rec_);
    timer_.start();
}
void VoicePage::tick() {
    if (countdown_ > 0) {
        const int left = 3 - int(steadySeconds() - t0_);
        if (left <= 0)
            begin();
        else if (left != countdown_)
            rec_->setText(QString::number(countdown_ = left));
        return;
    }
    if (!mic_) {
        timer_.stop();
        return;
    }
    // Con la reproducción ya estable, calcula en qué instante real sonó el punto de partida.
    const Tick pos = doc_.engine.position();
    if (played_ && sync_ < 0 && doc_.engine.playing() && pos > at_ + kTicksPerSecond / 4)
        sync_ = steadySeconds() - toSeconds(pos - at_);
    const float l = mic_->level();
    meter_->set(l, l);
    const double s = steadySeconds() - t0_;
    state_->setText(tr("Grabando %1:%2").arg(int(s) / 60).arg(int(s) % 60, 2, 10, QChar('0')));
}
void VoicePage::finish() {
    timer_.stop();
    const double first = mic_->firstSampleTime();
    auto s = mic_->stop();
    mic_.reset();
    doc_.engine.pause();
    doc_.cancelPreview();
    meter_->set(0, 0);
    rec_->setText(tr("Grabar"));
    rec_->setProperty("on", false);
    rec_->style()->polish(rec_);
    state_->clear();
    const double skip = sync_ > 0 && first > 0 ? sync_ - first : 0;  // lo grabado antes de que arrancara el video
    const size_t cut = size_t(std::clamp(skip, 0., 5.) * AudioRecorder::kRate);
    if (s.size() < cut + AudioRecorder::kRate / 5) {
        emit doc_.message(tr("La grabación es demasiado corta"), false);
        return;
    }
    s.erase(s.begin(), s.begin() + std::ptrdiff_t(cut));
    float peak = 0;
    for (float x : s) peak = std::max(peak, std::abs(x));
    const QString file =
        recordingsDir() + "/" + tr("Voz %1.wav").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH.mm.ss"));
    try {
        writeWav(u8(file), s.data(), s.size(), 1, AudioRecorder::kRate);
    } catch (const std::exception& e) {
        emit doc_.message(QString::fromUtf8(e.what()), true);
        return;
    }
    if (doc_.placeAudio(file, at_, tr("Voz"), tr("Mi voz"))) {
        doc_.engine.seek(at_);
        emit doc_.message(peak < .003f ? tr("Se grabó, pero en silencio: revisa qué micrófono usa Windows")
                                       : tr("Voz añadida. El archivo está en Documentos › Fotograma › Grabaciones"),
                          peak < .003f);
    }
}

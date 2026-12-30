#include "models.h"
#include "ai/archive.h"
#include "document.h"
#include "winshell.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QMessageBox>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QThread>
#include <atomic>
#define SHERPA "https://github.com/k2-fsa/sherpa-onnx/releases/download/"
namespace models {
const std::vector<ModelInfo>& catalog() {
    static const std::vector<ModelInfo> v = {
        {"oido-preciso", QT_TRANSLATE_NOOP("models", "Preciso (recomendado)"),
         QT_TRANSLATE_NOOP("models", "25 idiomas, con puntuación y mayúsculas"),
         SHERPA "asr-models/sherpa-onnx-nemo-parakeet-tdt-0.6b-v3-int8.tar.bz2",
         "45894326b0394a80b928be7f80dad937e94275acd0ebbd8de356c95f4d539f9d", 488140948, false},
        {"oido-ligero", QT_TRANSLATE_NOOP("models", "Ligero"),
         QT_TRANSLATE_NOOP("models", "10 idiomas, sin puntuación; se equivoca más"),
         SHERPA
         "asr-models/sherpa-onnx-nemo-fast-conformer-transducer-be-de-en-es-fr-hr-it-pl-ru-uk-20k-int8.tar.bz2",
         "06072bad277f0f4c29cc866d7c62b0e47936da39afafeae453faa925025ccad6", 106546673, false},
        {"voz-rioplatense", QT_TRANSLATE_NOOP("models", "Daniela · Río de la Plata"), "",
         SHERPA "tts-models/vits-piper-es_AR-daniela-high.tar.bz2",
         "71cbf6b7f646ab74f3c51336151abef41e6c54467ac929ffdb19ed706a07dd7b", 115562134, true},
        {"voz-mexico", QT_TRANSLATE_NOOP("models", "Voz de México"), "",
         SHERPA "tts-models/vits-piper-es_MX-claude-high.tar.bz2",
         "ec33fb689c248fe64810aab564cba97babf0f506672cfd404928d46e751a4721", 67207890, true},
        {"voz-espana", QT_TRANSLATE_NOOP("models", "Voz de España"), "",
         SHERPA "tts-models/vits-piper-es_ES-davefx-medium.tar.bz2",
         "a3f6beb54a9cb893279f72978a22f807a4d9fc9c7848157b524d5cc7b7f58b22", 67184952, true},
        {"voz-brasil", QT_TRANSLATE_NOOP("models", "Portugués de Brasil"), "",
         SHERPA "tts-models/vits-piper-pt_BR-faber-medium.tar.bz2",
         "7add3f923ad6bc25ca8a192805fd1a64d1b3893e4611c4a9719545a825039a83", 67183065, true},
        {"voz-ingles", QT_TRANSLATE_NOOP("models", "Inglés de Estados Unidos"), "",
         SHERPA "tts-models/vits-piper-en_US-ljspeech-medium.tar.bz2",
         "3dfb4b759d8be032a4903a9538d128b0fda2a06ab1de6cbc2d93a97e2dd83dba", 67169893, true},
    };
    return v;
}
const ModelInfo* find(const QString& id) {
    for (auto& m : catalog())
        if (id == m.id) return &m;
    return nullptr;
}
static QString root() {
    QString d = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
#ifdef _WIN32
    // Las bibliotecas de voz fallan con rutas que llevan tildes o ñ («C:/Users/José»): ahí se usa la común.
    bool plain = true;
    for (QChar c : d) plain &= c.unicode() < 128;
    if (!plain) d = qEnvironmentVariable("ProgramData", "C:/ProgramData").replace('\\', '/') + "/Fotograma";
#endif
    return d + "/modelos";
}
QString path(const QString& id) { return root() + "/" + id; }
bool installed(const QString& id) { return QFile::exists(path(id) + "/completo"); }
void remove(const QString& id) { QDir(path(id)).removeRecursively(); }

bool ensure(QWidget* parent, const QString& id) {
    if (installed(id)) return true;
    const ModelInfo* m = find(id);
    if (!m) return false;
    auto tr = [](const char* s) { return QCoreApplication::translate("models", s); };
    const int mb = int(m->size / 1000000);
    if (!qEnvironmentVariableIsSet("FG_YES") &&
        QMessageBox::question(
            parent, tr("Descargar una vez"),
            tr("Hace falta descargar «%1» (%2 MB) desde GitHub.\n\nSe hace una sola vez. Después funciona sin "
               "internet y tus videos no salen de este equipo.")
                .arg(tr(m->name))
                .arg(mb),
            QMessageBox::Ok | QMessageBox::Cancel) != QMessageBox::Ok)
        return false;
    QDir().mkpath(root());
    if (QStorageInfo(root()).bytesAvailable() < m->size * 3) {
        QMessageBox::warning(parent, tr("Falta espacio"),
                             tr("Hacen falta unos %1 MB libres en el disco.").arg(mb * 3));
        return false;
    }
    const QString file = root() + "/" + id + ".descarga", part = path(id) + ".parcial";
    QDir(part).removeRecursively();
    QProgressDialog dlg(tr("Descargando «%1»…").arg(tr(m->name)), tr("Cancelar"), 0, 1000, parent);
    dlg.setWindowTitle("Fotograma");
    dlg.setWindowModality(Qt::WindowModal);
    dlg.setMinimumDuration(0);
    dlg.setAutoClose(false);
    dlg.setAutoReset(false);
    dlg.setMinimumWidth(420);
    std::atomic<bool> cancel{false};
    std::atomic<int> pm{0}, phase{0};
    QString err;
    auto* th = QThread::create([&, url = QString(m->url), size = m->size, sha = QByteArray(m->sha)] {
        try {
            const QString e = winshell::download(url, file, cancel, [&](qint64 got) {
                pm = int(std::min<qint64>(1000, got * 1000 / size));
            });
            if (cancel) return;
            if (!e.isEmpty()) throw std::runtime_error(u8(e));
            phase = 1;
            QFile f(file);
            QCryptographicHash h(QCryptographicHash::Sha256);
            if (!f.open(QIODevice::ReadOnly) || !h.addData(&f) || h.result().toHex() != sha)
                throw std::runtime_error("La descarga llegó dañada. Inténtalo de nuevo");
            f.close();
            phase = 2;
            fg::ai::extractTarBz2(u8(file), u8(part), cancel, [&](double q) { pm = int(q * 1000); });
            if (cancel) return;
            QDir(path(id)).removeRecursively();
            if (!QDir().rename(part, path(id))) throw std::runtime_error("No se pudo guardar el modelo");
            QFile done(path(id) + "/completo");
            if (!done.open(QIODevice::WriteOnly)) throw std::runtime_error("No se pudo guardar el modelo");
        } catch (const std::exception& x) {
            err = QString::fromUtf8(x.what());
        }
    });
    QEventLoop loop;
    QObject::connect(th, &QThread::finished, &loop, &QEventLoop::quit);
    QObject::connect(&dlg, &QProgressDialog::canceled, [&] { cancel = true; });
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, [&] {
        if (cancel) return;
        dlg.setLabelText(phase == 0 ? tr("Descargando «%1»: %2 de %3 MB")
                                          .arg(tr(m->name))
                                          .arg(qint64(mb) * pm / 1000)
                                          .arg(mb)
                         : phase == 1 ? tr("Comprobando la descarga…")
                                      : tr("Instalando…"));
        dlg.setValue(pm);
    });
    tick.start(150);
    th->start();
    loop.exec();
    th->wait();
    delete th;
    dlg.close();
    QFile::remove(file);
    QDir(part).removeRecursively();
    if (!err.isEmpty() && !cancel) QMessageBox::warning(parent, tr("No se pudo descargar"), err);
    return installed(id);
}
}  // namespace models

QString assetDir() {
    for (const QString& d : {QCoreApplication::applicationDirPath() + "/recursos", qEnvironmentVariable("FG_RECURSOS")})
        if (!d.isEmpty() && QDir(d).exists()) return d;
    return {};
}
QString keepAsset(const QString& rel) {
    // Copia estable: el proyecto sigue abriendo aunque se mueva o actualice el programa.
    const QString dst = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/biblioteca/" + rel;
    if (!QFile::exists(dst)) {
        QDir().mkpath(QFileInfo(dst).path());
        QFile::copy(assetDir() + "/" + rel, dst);
    }
    return dst;
}
QString recordingsDir() {
    const QString d = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Fotograma/Grabaciones";
    QDir().mkpath(d);
    return d;
}

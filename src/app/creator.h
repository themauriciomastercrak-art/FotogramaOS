// Páginas de la biblioteca para videos cortos: subtítulos automáticos y voz (grabar o leer un texto).
#pragma once
#include "document.h"
#include "engine/audio_device.h"
#include "library.h"
#include <QCheckBox>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
class QProgressBar;

struct CaptionStyle {
    QString id, name;
    fg::TitleSpec spec;
    bool upper = false;
};
const std::vector<CaptionStyle>& captionStyles();

class CaptionsPage : public QWidget {
    Q_OBJECT
public:
    explicit CaptionsPage(Document&, QWidget* = nullptr);
    void generate();
    void restyle(const QString& id);
    bool exportSrt(const QString& file = {});

private:
    void refresh();
    Document& doc_;
    CardGrid* styles_;
    QComboBox *source_, *model_, *words_;
    QPushButton *go_, *srt_, *clear_;
    QTableWidget* list_;
    Param *size_, *pos_;
    bool quiet_ = false;
    std::vector<fg::Id> ids_;
};
class VoicePage : public QWidget {
    Q_OBJECT
public:
    explicit VoicePage(Document&, QWidget* = nullptr);
    void toggleRecording();
    bool recording() const { return bool(mic_); }
    void readAloud();
    void setText(const QString& s) { text_->setPlainText(s); }

private:
    void begin();
    void finish();
    void tick();
    Document& doc_;
    QPushButton *rec_, *say_, *voices_;
    QLabel* state_;
    MeterBar* meter_;
    QCheckBox *mute_, *count_, *show_;
    QPlainTextEdit* text_;
    QComboBox* voice_;
    Param* speed_;
    std::unique_ptr<fg::AudioRecorder> mic_;
    QTimer timer_;
    int countdown_ = 0;
    fg::Tick at_ = 0;
    double t0_ = 0, sync_ = -1;  // reloj al empezar; instante real en que sonó `at_`
    bool played_ = false;
};

// Voz: transcripción con el tiempo de cada palabra, reparto en subtítulos y lectura de texto.
#pragma once
#include "core/edit.h"
#include <atomic>
#include <functional>
#include <string>
#include <vector>
namespace fg::ai {
struct Word {
    double start = 0, end = 0;  // segundos
    std::string text;           // con su puntuación
};
using Progress = std::function<void(double)>;
// Audio mono a 16 kHz. modelDir: carpeta con encoder/decoder/joiner/tokens.
std::vector<Word> transcribe(const std::vector<float>& mono16k, const std::string& modelDir,
                             const std::atomic<bool>& cancel, const Progress&);
// Mezcla de la secuencia a mono 16 kHz. track = 0: todas las pistas; si no, solo esa.
std::vector<float> speechAudio(const Project&, Id seq, Id track, const std::atomic<bool>& cancel,
                               const Progress&);

struct CaptionOptions {
    int maxWords = 4, maxChars = 22;
    double maxPause = .55, hold = .25;  // s
    bool upper = false, stripPunctuation = false;
};
struct Caption {
    double start = 0, end = 0;
    std::string text;
    std::vector<double> words;  // relativos a start
};
std::vector<Caption> groupCaptions(const std::vector<Word>&, const CaptionOptions&);
// Coloca los subtítulos en su propia pista, reemplazando los que hubiera. ids = clips creados.
EditResult placeCaptions(const Project&, Id seq, const std::vector<Caption>&, const TitleSpec& style, double y);
std::string toSrt(const Project&, Id seq);

struct Speech {
    std::vector<float> samples;
    int rate = 22050;
};
Speech speak(const std::string& text, const std::string& voiceDir, double speed, const std::atomic<bool>& cancel);
}  // namespace fg::ai

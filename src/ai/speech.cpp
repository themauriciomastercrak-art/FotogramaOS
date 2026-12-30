#include "ai/speech.h"
#include "ai/runtime.h"
#include "engine/audio_mixer.h"
#include "sherpa-c-api.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <thread>
namespace fg::ai {
namespace {
template <class F>
F* fn(F*, const char* name) {
    return reinterpret_cast<F*>(symbol(false, name));
}
#define SH(name) fn(static_cast<decltype(&name)>(nullptr), #name)
std::filesystem::path u8p(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
int threads() { return std::clamp(int(std::thread::hardware_concurrency()) / 2, 1, 6); }
std::string file(const std::string& dir, const std::string& name) {
    const std::string p = dir + "/" + name;
    if (!std::filesystem::exists(u8p(p))) throw std::runtime_error("Al modelo de voz le falta " + name);
    return p;
}
size_t letters(const std::string& s) {
    return size_t(std::count_if(s.begin(), s.end(), [](char c) { return (c & 0xC0) != 0x80; }));
}
std::string upper(const std::string& s) {  // ASCII y las letras latinas con tilde (U+00E0..U+00FE)
    std::string o = s;
    for (size_t i = 0; i < o.size(); ++i) {
        auto c = static_cast<unsigned char>(o[i]);
        if (c < 0x80)
            o[i] = char(std::toupper(c));
        else if (c == 0xC3 && i + 1 < o.size()) {
            auto& n = o[++i];
            const auto k = static_cast<unsigned char>(n);
            if (k >= 0xA0 && k <= 0xBE && k != 0xB7) n = char(k - 0x20);
        }
    }
    return o;
}
bool ends(const std::string& w, const char* set) { return !w.empty() && std::strchr(set, w.back()); }
// El modelo anuncia cada palabra un poco antes de que suene: unos 0,06 s hablando seguido y hasta 0,4 s tras un
// silencio. Si en el inicio aún no hay sonido, lo lleva al primer ataque.
void alignToSound(std::vector<Word>& w, const std::vector<float>& pcm) {
    constexpr int kHop = 160;  // 10 ms
    std::vector<float> e(pcm.size() / kHop + 1, 0.f);
    for (size_t i = 0; i < pcm.size(); ++i) e[i / kHop] += pcm[i] * pcm[i];
    for (auto& x : e) x = std::sqrt(x / kHop);
    for (size_t i = 0; i < w.size(); ++i) {
        const double limit = i + 1 < w.size() ? w[i + 1].start + .02 : w[i].start + .6;
        double t = std::min(w[i].start + .06, limit);
        const size_t a = size_t(std::max(0., t) * 100), b = std::min(e.size(), a + 55);
        if (a < b) {
            const float top = *std::max_element(e.begin() + std::ptrdiff_t(a), e.begin() + std::ptrdiff_t(b));
            size_t k = a;
            while (k < b && e[k] < top * .08f) ++k;
            if (k > a + 2 && k < b) t = std::max(t, std::min(double(k) / 100, limit));
        }
        const double d = t - w[i].start;
        w[i].start = t;
        w[i].end = std::max(w[i].end + std::min(d, .1), t + .05);
    }
}
}  // namespace

std::vector<float> speechAudio(const Project& src, Id seq, Id track, const std::atomic<bool>& cancel,
                               const Progress& progress) {
    auto p = std::make_shared<Project>(src);
    for (auto& s : p->sequences)
        if (s->id == seq && track) {
            auto q = std::make_shared<Sequence>(*s);
            for (auto& t : q->tracks)
                if (t->kind == TrackKind::Audio) {
                    auto n = std::make_shared<Track>(*t);
                    n->enabled = t->id == track;
                    n->strip.mute = n->strip.solo = false;
                    t = n;
                }
            s = q;
        }
    auto* s = p->findSequence(seq);
    if (!s) return {};
    const int rate = s->sampleRate, block = rate / 10;
    const std::int64_t total = tickToSample(s->duration(), rate);
    AudioMixer mx;
    std::vector<float> b(size_t(block) * 2), mono, out;
    out.reserve(size_t(double(total) / rate * 16000) + 16);
    // Promedia los tramos que cubre cada muestra de salida: basta como filtro para el reconocedor.
    const double ratio = rate / 16000.;
    double pos = 0, acc = 0, w = 0;
    for (std::int64_t at = 0; at < total && !cancel; at += block) {
        mx.mix(*p, seq, at, block, b.data());
        for (int i = 0; i < block; ++i) {
            acc += (b[size_t(i) * 2] + b[size_t(i) * 2 + 1]) * .5;
            w += 1;
            pos += 1;
            if (pos >= ratio) {
                out.push_back(float(acc / w));
                pos -= ratio;
                acc = w = 0;
            }
        }
        if (progress && (at / block) % 20 == 0) progress(double(at) / double(total));
    }
    return out;
}

std::vector<Word> transcribe(const std::vector<float>& pcm, const std::string& dir,
                             const std::atomic<bool>& cancel, const Progress& progress) {
    const auto create = SH(SherpaOnnxCreateOfflineRecognizer);
    const auto destroy = SH(SherpaOnnxDestroyOfflineRecognizer);
    const auto newStream = SH(SherpaOnnxCreateOfflineStream);
    const auto delStream = SH(SherpaOnnxDestroyOfflineStream);
    const auto feed = SH(SherpaOnnxAcceptWaveformOffline);
    const auto decode = SH(SherpaOnnxDecodeOfflineStream);
    const auto result = SH(SherpaOnnxGetOfflineStreamResult);
    const auto delResult = SH(SherpaOnnxDestroyOfflineRecognizerResult);
    const std::string e = file(dir, "encoder.int8.onnx"), d = file(dir, "decoder.int8.onnx"),
                      j = file(dir, "joiner.int8.onnx"), t = file(dir, "tokens.txt");
    SherpaOnnxOfflineRecognizerConfig c;
    std::memset(&c, 0, sizeof c);
    c.feat_config.sample_rate = 16000;
    c.feat_config.feature_dim = 80;
    c.model_config.transducer.encoder = e.c_str();
    c.model_config.transducer.decoder = d.c_str();
    c.model_config.transducer.joiner = j.c_str();
    c.model_config.tokens = t.c_str();
    c.model_config.num_threads = threads();
    c.model_config.provider = "cpu";
    c.model_config.model_type = "nemo_transducer";
    c.decoding_method = "greedy_search";
    std::unique_ptr<const SherpaOnnxOfflineRecognizer, decltype(destroy)> rec(create(&c), destroy);
    if (!rec) throw std::runtime_error("No se pudo abrir el modelo de voz. Bórralo y vuelve a descargarlo");

    std::vector<Word> out;
    const size_t n = pcm.size(), lo = 16000 * 14, hi = 16000 * 26, win = 16000 / 25;
    for (size_t a = 0; a < n && !cancel;) {
        size_t b = std::min(n, a + hi);
        if (b < n) {  // corta en el momento más silencioso, no a mitad de palabra
            double best = 1e30;
            const size_t from = a + lo;
            for (size_t q = from; q + win * 5 < a + hi; q += win) {
                double s = 0;
                for (size_t i = q; i < q + win * 5; ++i) s += double(pcm[i]) * pcm[i];
                if (s < best) {
                    best = s;
                    b = q + win * 5 / 2;
                }
            }
        }
        double peak = 0;
        for (size_t i = a; i < b; ++i) peak = std::max(peak, double(std::abs(pcm[i])));
        if (peak > .004) {
            // Sube las voces grabadas muy bajo.
            std::vector<float> x(pcm.begin() + std::ptrdiff_t(a), pcm.begin() + std::ptrdiff_t(b));
            const float g = float(std::min(12., .7 / peak));
            for (auto& v : x) v *= g;
            std::unique_ptr<const SherpaOnnxOfflineStream, decltype(delStream)> st(newStream(rec.get()),
                                                                                  delStream);
            feed(st.get(), 16000, x.data(), int32_t(x.size()));
            decode(rec.get(), st.get());
            std::unique_ptr<const SherpaOnnxOfflineRecognizerResult, decltype(delResult)> r(result(st.get()),
                                                                                           delResult);
            const double off = double(a) / 16000;
            if (r && r->timestamps && r->tokens_arr) {
                bool open = false;
                for (int i = 0; i < r->count; ++i) {
                    std::string k = r->tokens_arr[i];
                    if (k.rfind("\xE2\x96\x81", 0) == 0) k = " " + k.substr(3);
                    if (k.empty() || k[0] == '<') continue;
                    const double at = off + r->timestamps[i];
                    if (k[0] == ' ') {
                        k.erase(0, k.find_first_not_of(' ') == std::string::npos ? k.size()
                                                                                 : k.find_first_not_of(' '));
                        open = false;
                    }
                    if (k.empty()) continue;
                    if (!open || out.empty()) {
                        out.push_back({at, at, ""});
                        open = true;
                    }
                    out.back().text += k;
                    out.back().end = std::max(out.back().end, at + (std::ispunct(static_cast<unsigned char>(k[0]))
                                                                        ? 0.
                                                                        : .16));
                }
            }
        }
        a = b;
        if (progress) progress(double(a) / double(n));
    }
    alignToSound(out, pcm);
    for (size_t i = 0; i + 1 < out.size(); ++i) {
        out[i].end = std::min(std::max(out[i].end, std::min(out[i + 1].start, out[i].end + .2)), out[i + 1].start);
        if (out[i].end <= out[i].start) out[i].end = out[i].start + .02;
    }
    return out;
}

std::vector<Caption> groupCaptions(const std::vector<Word>& w, const CaptionOptions& o) {
    std::vector<Caption> v;
    // 1) Frases: hasta un signo de puntuación o una pausa. 2) Cada frase se reparte en trozos parejos, para no dejar
    // una palabra suelta al final.
    for (size_t a = 0; a < w.size();) {
        size_t b = a + 1;
        while (b < w.size() && !ends(w[b - 1].text, ".?!") && w[b].start - w[b - 1].end <= o.maxPause &&
               !(b > a + 1 && ends(w[b - 1].text, ",;:")))
            ++b;
        auto pack = [&](int per) {
            std::vector<size_t> cut{a};
            size_t chars = 0;
            for (size_t i = a; i < b; ++i) {
                const size_t add = letters(w[i].text) + (i > cut.back());
                if (i > cut.back() && (int(i - cut.back()) >= per || int(chars + add) > o.maxChars)) {
                    cut.push_back(i);
                    chars = 0;
                }
                chars += letters(w[i].text) + (i > cut.back());
            }
            cut.push_back(b);
            return cut;
        };
        const int most = std::max(1, o.maxWords);
        auto cut = pack(most);
        for (int per = most - 1; per >= 1; --per) {  // mismo número de trozos con menos palabras cada uno
            auto q = pack(per);
            if (q.size() > cut.size()) break;
            cut = std::move(q);
        }
        for (size_t n = 0; n + 1 < cut.size(); ++n) {
            const size_t i = cut[n], j = cut[n + 1];
            Caption c;
            c.start = w[i].start;
            c.end = w[j - 1].end + o.hold;
            if (j < w.size()) c.end = w[j].start - c.end < .35 ? w[j].start : std::min(c.end, w[j].start);
            for (size_t k = i; k < j; ++k) {
                std::string t = o.upper ? upper(w[k].text) : w[k].text;
                if (o.stripPunctuation)
                    while (ends(t, ".,;:") && t.size() > 1) t.pop_back();
                c.text += (k > i ? " " : "") + t;
                c.words.push_back(w[k].start - c.start);
            }
            v.push_back(std::move(c));
        }
        a = b;
    }
    return v;
}

EditResult placeCaptions(const Project& src, Id seq, const std::vector<Caption>& caps, const TitleSpec& style,
                         double y) {
    if (caps.empty()) return {nullptr, "No se reconoció ninguna palabra", 0, {}};
    auto p = std::make_shared<const Project>(src);
    auto* s = p->findSequence(seq);
    if (!s) return {nullptr, "Secuencia no encontrada", 0, {}};
    std::vector<Id> old;
    Id track = 0;
    for (auto& t : s->tracks)
        for (auto& c : t->clips)
            if (c.source == SourceKind::Title && c.title.caption) {
                old.push_back(c.id);
                if (!t->locked) track = t->id;
            }
    if (!old.empty()) {
        auto r = edit::remove(*p, seq, old, false);
        if (!r) return r;
        p = r.project;
    }
    // Pista propia y por encima de todo: si la que había tiene otras cosas, se crea una nueva.
    if (track)
        for (auto& t : p->findSequence(seq)->tracks)
            if (t->id == track && !t->clips.empty()) track = 0;
    if (!track) {
        auto r = edit::addTrack(*p, seq, TrackKind::Video);
        if (!r) return r;
        track = r.ids[0];
        r = edit::modifyTrack(*r.project, seq, track, [](Track& t) { t.name = "Subtítulos"; });
        p = r.project;
    }
    const Rational fps = p->findSequence(seq)->fps;
    const Tick fr = frameDuration(fps);
    std::vector<edit::Placement> pl;
    Tick prev = 0;
    for (auto& k : caps) {
        Clip c;
        c.source = SourceKind::Title;
        c.name = "Subtítulo";
        c.title = style;
        c.title.caption = true;
        c.title.text = k.text;
        c.xf.y = y;
        c.start = std::max(prev, snapToFrame(fromSeconds(k.start), fps));
        c.duration = std::max(fr * 2, snapToFrame(fromSeconds(k.end), fps) - c.start);
        for (double t : k.words) c.title.words.push_back(std::max(0., t + k.start - toSeconds(c.start)));
        prev = c.end();
        pl.push_back({track, c});
    }
    return edit::place(*p, seq, pl, PlaceMode::Overwrite);
}
std::string toSrt(const Project& p, Id seq) {
    auto* s = p.findSequence(seq);
    std::vector<const Clip*> v;
    if (s)
        for (auto& t : s->tracks)
            for (auto& c : t->clips)
                if (c.source == SourceKind::Title && c.title.caption) v.push_back(&c);
    std::sort(v.begin(), v.end(), [](auto* a, auto* b) { return a->start < b->start; });
    auto ts = [](Tick t) {
        const long long ms = std::llround(toSeconds(t) * 1000);
        char b[32];
        std::snprintf(b, sizeof b, "%02lld:%02lld:%02lld,%03lld", ms / 3600000, ms / 60000 % 60, ms / 1000 % 60,
                      ms % 1000);
        return std::string(b);
    };
    std::string o;
    int n = 0;
    for (auto* c : v)
        o += std::to_string(++n) + "\r\n" + ts(c->start) + " --> " + ts(c->end()) + "\r\n" + c->title.text +
             "\r\n\r\n";
    return o;
}

Speech speak(const std::string& text, const std::string& dir, double speed, const std::atomic<bool>& cancel) {
    const auto create = SH(SherpaOnnxCreateOfflineTts);
    const auto destroy = SH(SherpaOnnxDestroyOfflineTts);
    using Gen = const SherpaOnnxGeneratedAudio*(const SherpaOnnxOfflineTts*, const char*, int32_t, float);
    const auto generate = reinterpret_cast<Gen*>(symbol(false, "SherpaOnnxOfflineTtsGenerate"));
    const auto drop = SH(SherpaOnnxDestroyOfflineTtsGeneratedAudio);
    std::string model;
    std::error_code ec;
    for (auto& f : std::filesystem::directory_iterator(u8p(dir), ec))
        if (f.path().extension() == ".onnx") {
            const auto u = f.path().filename().u8string();
            model = dir + "/" + std::string(u.begin(), u.end());
        }
    if (model.empty()) throw std::runtime_error("La voz está incompleta. Vuelve a descargarla");
    const std::string tok = file(dir, "tokens.txt"), data = file(dir, "espeak-ng-data");
    SherpaOnnxOfflineTtsConfig c;
    std::memset(&c, 0, sizeof c);
    c.model.vits.model = model.c_str();
    c.model.vits.tokens = tok.c_str();
    c.model.vits.data_dir = data.c_str();
    c.model.vits.noise_scale = .667f;
    c.model.vits.noise_scale_w = .8f;
    c.model.vits.length_scale = 1;
    c.model.num_threads = threads();
    c.model.provider = "cpu";
    c.max_num_sentences = 1;
    c.silence_scale = .35f;
    std::unique_ptr<const SherpaOnnxOfflineTts, decltype(destroy)> tts(create(&c), destroy);
    if (!tts) throw std::runtime_error("No se pudo abrir la voz. Bórrala y vuelve a descargarla");
    Speech out;
    if (cancel) return out;
    std::unique_ptr<const SherpaOnnxGeneratedAudio, decltype(drop)> a(
        generate(tts.get(), text.c_str(), 0, float(std::clamp(speed, .5, 2.))), drop);
    if (!a || a->n <= 0) throw std::runtime_error("La voz no pudo leer ese texto");
    out.rate = a->sample_rate;
    out.samples.assign(a->samples, a->samples + a->n);
    return out;
}
}  // namespace fg::ai

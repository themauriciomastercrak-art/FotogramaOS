#pragma once
#include "engine/compositor.h"
#include "media/encoder.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
namespace fg {
struct ExportJob {
    ProjectPtr project;
    Id seq = 0;
    Tick from = 0, to = 0;
    EncodeSpec spec;
    bool fill = false;
    std::string label;
};  // to=0: hasta el final
struct ExportReport {
    std::int64_t frames = 0;
    double seconds = 0;
    std::string encoder;
};
// Render y codificación en hilos separados con cola acotada. Siempre lee los originales, nunca proxies. Lanza
// si falla.
ExportReport exportSequence(const ExportJob&, const TitleRasterizer&, const std::atomic<bool>& cancel,
                            const std::function<void(double frac, double fps)>& progress);

struct ExportPreset {
    std::string id, name;
    EncodeSpec spec;
    bool fill = false;
};
const std::vector<ExportPreset>& exportPresets();

class RenderQueue {  // un trabajo a la vez; cada uno conserva su snapshot del proyecto
public:
    enum class State { Pending, Running, Done, Failed, Cancelled };
    struct Item {
        int id;
        std::string label, path, message;
        State state;
        double progress, fps;
    };
    explicit RenderQueue(TitleRasterizer t);
    ~RenderQueue();
    int add(ExportJob);
    void cancel(int id);
    void clearFinished();
    std::vector<Item> items() const;

private:
    struct Entry {
        Item item;
        ExportJob job;
        std::atomic<bool> cancel{false};
    };
    void loop();
    TitleRasterizer titles_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::vector<std::shared_ptr<Entry>> q_;
    int next_ = 1;
    bool stop_ = false;
    std::thread th_;
};
}  // namespace fg

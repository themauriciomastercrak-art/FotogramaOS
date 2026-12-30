#include "engine/parallel.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
namespace fg {
namespace {
struct Job {
    const std::function<void(int, int)>* fn;
    int n, grain;
    std::atomic<int> next{0}, active{0};
    std::mutex m;
    std::condition_variable cv;
    void run() {
        for (;;) {
            const int b = next.fetch_add(grain);
            if (b >= n) return;
            (*fn)(b, std::min(n, b + grain));
        }
    }
};
struct Pool {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::shared_ptr<Job>> q;
    bool stop = false;
    std::vector<std::thread> th;
    Pool() {
        const unsigned n = std::max(1u, std::thread::hardware_concurrency()) - 1;
        for (unsigned i = 0; i < n; ++i)
            th.emplace_back([this] {
                for (;;) {
                    std::shared_ptr<Job> j;
                    {
                        std::unique_lock l(m);
                        cv.wait(l, [&] { return stop || !q.empty(); });
                        if (stop) return;
                        j = q.front();
                        q.pop_front();
                        j->active++;
                    }
                    j->run();
                    {
                        std::lock_guard l(j->m);
                        j->active--;
                    }
                    j->cv.notify_all();
                }
            });
    }
    ~Pool() {
        {
            std::lock_guard l(m);
            stop = true;
        }
        cv.notify_all();
        for (auto& t : th) t.join();
    }
};
Pool& pool() {
    static Pool p;
    return p;
}
}  // namespace
void parallelFor(int n, int grain, const std::function<void(int, int)>& fn) {
    auto& p = pool();
    const int helpers = std::min<int>(int(p.th.size()), (n + grain - 1) / grain - 1);
    if (helpers <= 0) {
        if (n > 0) fn(0, n);
        return;
    }
    auto j = std::make_shared<Job>();
    j->fn = &fn;
    j->n = n;
    j->grain = grain;
    {
        std::lock_guard l(p.m);
        for (int i = 0; i < helpers; ++i) p.q.push_back(j);
    }
    p.cv.notify_all();
    j->run();
    {
        std::lock_guard l(p.m);
        std::erase(p.q, j);
    }  // los que no arrancaron ya no hacen falta
    std::unique_lock l(j->m);
    j->cv.wait(l, [&] { return j->active == 0; });
}
}  // namespace fg

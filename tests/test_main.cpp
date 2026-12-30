#include "check.h"
#include <cstring>
extern "C" {
#include <libavutil/log.h>
}
int main(int argc, char** argv) {
    av_log_set_level(AV_LOG_ERROR);
    int bad = 0, n = 0;
    for (auto& t : tests()) {
        if (argc > 1 && !std::strstr(t.name, argv[1])) continue;
        const int f = failures();
        ++n;
        try {
            t.fn();
        } catch (const std::exception& e) {
            ++failures();
            std::printf("    EXCEPCIÓN %s\n", e.what());
        }
        const bool ok = f == failures();
        bad += !ok;
        std::printf("[%s] %s\n", ok ? " ok " : "MAL ", t.name);
        std::fflush(stdout);
    }
    std::printf("%d pruebas, %d con fallos\n", n, bad);
    return bad != 0;
}

#include "ai/archive.h"
#include "bzlib.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>
#include <vector>
namespace fg::ai {
namespace {
std::filesystem::path u8p(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
struct Bz {
    bz_stream z{};
    std::ifstream f;
    std::vector<char> in = std::vector<char>(1 << 18);
    std::uint64_t read = 0;
    bool end = false;
    explicit Bz(const std::string& p) : f(u8p(p), std::ios::binary) {
        if (!f || BZ2_bzDecompressInit(&z, 0, 0) != BZ_OK) throw std::runtime_error("No se pudo abrir la descarga");
    }
    ~Bz() { BZ2_bzDecompressEnd(&z); }
    void get(char* out, size_t n) {
        z.next_out = out;
        z.avail_out = unsigned(n);
        while (z.avail_out) {
            if (!z.avail_in) {
                f.read(in.data(), std::streamsize(in.size()));
                z.next_in = in.data();
                z.avail_in = unsigned(f.gcount());
                read += std::uint64_t(f.gcount());
                if (!z.avail_in) throw std::runtime_error("La descarga está incompleta");
            }
            if (end) throw std::runtime_error("La descarga está incompleta");
            const int r = BZ2_bzDecompress(&z);
            if (r == BZ_STREAM_END)
                end = true;
            else if (r != BZ_OK)
                throw std::runtime_error("La descarga está dañada");
        }
    }
};
}  // namespace
void extractTarBz2(const std::string& file, const std::string& dir, const std::atomic<bool>& cancel,
                   const std::function<void(double)>& progress) {
    const double total = double(std::max<std::uintmax_t>(1, std::filesystem::file_size(u8p(file))));
    Bz z(file);
    char h[512];
    std::vector<char> buf(1 << 16);
    std::string longName;
    while (!cancel) {
        z.get(h, 512);
        if (!h[0]) return;  // bloque vacío: fin
        std::string name(h, strnlen(h, 100));
        if (!std::memcmp(h + 257, "ustar", 5) && h[345]) name = std::string(h + 345, strnlen(h + 345, 155)) + "/" + name;
        const std::uint64_t size = std::strtoull(std::string(h + 124, 12).c_str(), nullptr, 8);
        const std::uint64_t padded = (size + 511) / 512 * 512;
        const char type = h[156];
        if (type == 'L') {
            if (size > 4096) throw std::runtime_error("La descarga está dañada");
            std::vector<char> q(padded);
            z.get(q.data(), q.size());
            longName.assign(q.data(), strnlen(q.data(), size));
            continue;
        }
        if (!longName.empty()) name = std::exchange(longName, {});
        std::replace(name.begin(), name.end(), '\\', '/');
        if (name.rfind("./", 0) == 0) name.erase(0, 2);
        const size_t cut = name.find('/');
        const std::string rel = cut == std::string::npos ? "" : name.substr(cut + 1);
        std::ofstream o;
        if ((type == '0' || type == 0) && !rel.empty() && rel.rfind("test_wavs", 0) != 0) {
            const auto path = u8p(rel).lexically_normal();
            if (path.is_absolute() || path.has_root_name() || (!path.empty() && *path.begin() == ".."))
                throw std::runtime_error("La descarga contiene rutas no válidas");
            const auto dst = u8p(dir) / path;
            std::filesystem::create_directories(dst.parent_path());
            o.open(dst, std::ios::binary);
            if (!o) throw std::runtime_error("No se pudo escribir en el disco");
        }
        std::uint64_t left = size;
        for (std::uint64_t p = 0; p < padded && !cancel;) {
            const size_t n = size_t(std::min<std::uint64_t>(buf.size(), padded - p));
            z.get(buf.data(), n);
            if (o.is_open() && left) {
                o.write(buf.data(), std::streamsize(std::min<std::uint64_t>(n, left)));
                if (!o) throw std::runtime_error("No queda espacio en el disco");
            }
            left -= std::min<std::uint64_t>(n, left);
            p += n;
            if (progress) progress(double(z.read) / total);
        }
    }
}
}  // namespace fg::ai

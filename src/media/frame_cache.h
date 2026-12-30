// LRU por presupuesto de bytes, compartida por todos los lectores de la reproducción.
#pragma once
#include "core/time.h"
#include "media/image.h"
#include <functional>
#include <list>
#include <mutex>
#include <string>
#include <unordered_map>
namespace fg {
class FrameCache {
public:
    struct Key {
        std::string path;
        Tick t;
        int w, h;
        bool operator==(const Key&) const = default;
    };
    struct Stats {
        size_t bytes, items;
        std::uint64_t hits, misses;
    };
    explicit FrameCache(size_t budget) : budget_(budget) {}
    ImagePtr get(const Key& k) {
        std::lock_guard l(m_);
        auto it = map_.find(k);
        if (it == map_.end()) {
            ++misses_;
            return {};
        }
        ++hits_;
        lru_.splice(lru_.begin(), lru_, it->second);
        return it->second->second;
    }
    void put(const Key& k, ImagePtr img) {
        std::lock_guard l(m_);
        if (map_.count(k) || img->bytes() > budget_) return;
        bytes_ += img->bytes();
        lru_.emplace_front(k, std::move(img));
        map_[k] = lru_.begin();
        while (bytes_ > budget_) {
            bytes_ -= lru_.back().second->bytes();
            map_.erase(lru_.back().first);
            lru_.pop_back();
        }
    }
    void clear() {
        std::lock_guard l(m_);
        map_.clear();
        lru_.clear();
        bytes_ = 0;
    }
    Stats stats() const {
        std::lock_guard l(m_);
        return {bytes_, map_.size(), hits_, misses_};
    }

private:
    struct Hash {
        size_t operator()(const Key& k) const {
            return std::hash<std::string>{}(k.path) ^ (std::hash<Tick>{}(k.t) * 1099511628211ull) ^
                   (size_t(k.w) << 20) ^ size_t(k.h);
        }
    };
    mutable std::mutex m_;
    std::list<std::pair<Key, ImagePtr>> lru_;
    std::unordered_map<Key, std::list<std::pair<Key, ImagePtr>>::iterator, Hash> map_;
    size_t budget_, bytes_ = 0;
    std::uint64_t hits_ = 0, misses_ = 0;
};
}  // namespace fg

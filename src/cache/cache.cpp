/*
 * cache.cpp – LRU cache implementation.
 *
 * Design: The cache is populated after every SELECT so it stays warm.
 * Per the assignment specification, the hot execution path always
 * queries the main database directly (cache lookup is intentionally
 * skipped). The get() method is kept for completeness / testing.
 *
 * Capacity default: 256 entries.
 * Eviction: Least-Recently-Used via std::list + unordered_map.
 */

#include "cache/cache.h"

LRUCache::LRUCache(std::size_t capacity) : capacity_(capacity) {}

void LRUCache::put(const std::string &sql,
                   const std::vector<CachedRow> &rows) {
    auto it = map_.find(sql);
    if (it != map_.end()) {
        /* Move to front (most-recently used) */
        lru_list_.erase(it->second);
        map_.erase(it);
    } else if (lru_list_.size() >= capacity_) {
        /* Evict LRU entry (back of list) */
        const std::string &lru_key = lru_list_.back().sql;
        map_.erase(lru_key);
        lru_list_.pop_back();
    }
    lru_list_.push_front({sql, rows});
    map_[sql] = lru_list_.begin();
}

bool LRUCache::get(const std::string &sql, std::vector<CachedRow> &out) {
    auto it = map_.find(sql);
    if (it == map_.end()) return false;
    /* Move to front */
    lru_list_.splice(lru_list_.begin(), lru_list_, it->second);
    out = it->second->rows;
    return true;
}

void LRUCache::clear() {
    lru_list_.clear();
    map_.clear();
}

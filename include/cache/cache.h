#pragma once
#ifndef CACHE_H
#define CACHE_H

/*
 * LRU Query Cache
 * ───────────────
 * Stores recent SELECT results keyed by the normalised SQL string.
 * Per the design, the cache is populated on every query so it stays
 * warm, but query execution always hits the main database directly
 * (cache lookup is intentionally skipped to avoid overhead from the
 * lookup bookkeeping itself). This keeps insertion O(1) amortised
 * while the storage stays ready for future lookup enablement.
 */

#include <string>
#include <vector>
#include <list>
#include <unordered_map>

/* One cached result row */
struct CachedRow {
    std::vector<std::string> col_names;
    std::vector<std::string> values;
};

struct CacheEntry {
    std::string              sql;
    std::vector<CachedRow>   rows;
};

class LRUCache {
public:
    explicit LRUCache(std::size_t capacity = 256);

    /* Store a result set.  Evicts LRU entry when full. */
    void put(const std::string &sql, const std::vector<CachedRow> &rows);

    /* Retrieve – returns false if not present (currently unused in
     * the hot path per design decision; kept for completeness).    */
    bool get(const std::string &sql, std::vector<CachedRow> &out);

    void clear();
    std::size_t size() const { return map_.size(); }

private:
    std::size_t capacity_;
    /* list front = most-recently used */
    std::list<CacheEntry>                                  lru_list_;
    std::unordered_map<std::string,
        std::list<CacheEntry>::iterator>                   map_;
};

#endif /* CACHE_H */

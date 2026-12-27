#include "file_cache.h"
#include "archive_device.h"
#include "content/disc.h"
#include <cri_adxf.h>
#include <cri_adxt.h>
#include "adx/wxfic.h"
#include "file/root.h"
#include <array>
#include <cassert>
#include <cstring>
#include <set>
#include <string>

extern "C" int adxt_init_cnt;

// The caches of open files. The ADX library reads through them on the Xbox.
// This mount holds every file open, so a cache is only its request.
namespace
{
WxFicCache root_request{};
std::set<std::string> cached_archives;
// The caches made as the sound system starts, for one directory or archive
// each.
std::array<WxFicCache, 5> caches{};
unsigned caches_made;
bool files_ready;
} // namespace

void adx_fic_enter()
{
    assert(!files_ready && !adxt_init_cnt);
    files_ready = true;
}
void adx_fic_leave()
{
    assert(files_ready);
    files_ready = false;
}
WxFicCache *adx_fic_create(const char *name, int depth, void *memory, int bytes)
{
    assert(files_ready && !adxt_init_cnt && !memory && !bytes);
    assert(depth == ADX_FIC_TOP_LEVEL || depth == ADX_FIC_ALL_LEVELS);
    assert(!std::strncmp(name, game_root, std::strlen(game_root)));
    // The library waits here until the files are open.
    auto &cache = caches.at(caches_made++);
    cache.used = 1;
    cache.depth = depth;
    cache.stat = WXFIC_STAT_READY;
    return &cache;
}

// The mount has already verified the directory and all AFS headers.
// Record the root cache request and the archives released for separate use.
// Reads still use the immutable mount's range and identity checks.
WxFicCache *adx_fic_create_nw(const char *name, int depth, void *memory,
                              int bytes)
{
    assert(adxt_init_cnt && !root_request.used &&
           !std::strcmp(name, game_root));
    assert(depth == ADX_FIC_TOP_LEVEL && !memory && !bytes);
    auto &disc = ngb::mounted_disc();
    for (auto &a : disc.archives()) {
        assert(a.size && disc.file_size(a.path) == a.size);
        [[maybe_unused]] const bool added =
            cached_archives.insert(a.path).second;
        assert(added);
    }
    assert(!cached_archives.empty());
    root_request.used = 1;
    root_request.count = int(cached_archives.size());
    root_request.stat = WXFIC_STAT_READY;
    return &root_request;
}
int adx_fic_get_stat(WxFicCache *cache)
{
    assert(!cache || (cache == &root_request && cache->used));
    return cache ? cache->stat : -1;
}
void adx_fic_disable_file(WxFicCache *cache, const char *path)
{
    if (cache) {
        assert(cache == &root_request && cache->used);
        assert(!std::strncmp(path, game_root, std::strlen(game_root)));
        [[maybe_unused]] const auto removed =
            cached_archives.erase(path + std::strlen(game_root));
        assert(removed == 1);
    }
}
void adx_fic_destroy(WxFicCache *cache)
{
    if (cache) {
        assert(cache == &root_request && cache->used);
        cached_archives.clear();
        root_request = {};
    }
}

size_t cached_archive_count()
{
    return cached_archives.size();
}

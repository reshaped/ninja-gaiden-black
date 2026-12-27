// ADX tracks how many clients share the WXFIC file cache

#include <cri_adxf.h>
#include "adx/compiler.h"
#include "adx/wxfic.h"

// the adx_fic_enter calls that no adx_fic_leave has answered
long adx_fic_enter_cnt = 0;

void adx_fic_enter(void)
{
    long users = _InterlockedIncrement(&adx_fic_enter_cnt);
    if (users == 1) {
        wxFicInit();
    }
}

void adx_fic_leave(void)
{
    long users = _InterlockedDecrement(&adx_fic_enter_cnt);
    if (users == 0) {
        wxFicFinish();
    }
}

struct WxFicCache *adx_fic_create(const char *dirname, int depth, void *memory,
                                  int size)
{
    if (dirname == 0) {
        return 0;
    }
    return wxFicCreate(dirname, depth, memory, size);
}

struct WxFicCache *adx_fic_create_nw(const char *dirname, int depth,
                                     void *memory, int size)
{
    if (dirname == 0) {
        return 0;
    }
    return wxFicCreateNw(dirname, depth, memory, size);
}

int adx_fic_get_stat(struct WxFicCache *cache)
{
    if (cache == 0) {
        return -1;
    }
    return wxFicGetStat(cache);
}

void adx_fic_destroy(struct WxFicCache *cache)
{
    if (cache != 0) {
        wxFicDestroy(cache);
    }
}

void adx_fic_disable_file(struct WxFicCache *cache, const char *fname)
{
    if (cache != 0 && fname != 0) {
        wxFicDisableFile(cache, fname);
    }
}

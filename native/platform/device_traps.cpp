#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <sys/mman.h>

extern "C" unsigned char unused_device_page[16384];

void protect_unused_devices()
{
    int result =
        mprotect(unused_device_page, sizeof(unused_device_page), PROT_NONE);
    assert(result == 0);
}

extern "C" [[noreturn]] void unexpected_device_call(const char *name)
{
    std::fprintf(stderr, "Unexpected device call %s\n", name);
    std::abort();
}

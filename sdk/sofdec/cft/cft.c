// converter registration, CPU feature tests and CFT version information

#include "sofdec/cft/cft.h"
#include "sofdec/cft/cft/text.inc"

// CFT's name, version and build time, and then a second text of the compiler
// and the SDK it was built with
const char cft_version_text[76] = {
#include "sofdec/cft/cft/cft_version_text.inc"
};

const char *cft_own_name = NO_OWN_NAME_TEXT; // nothing reads it

const char *cft_version = 0; // nothing reads it

int cft_mode = 0; // nothing sets it

int cft_has_sse(void)
{
    return 1;
}

int cft_has_mmx(void)
{
    return 1;
}

void cft_init(void)
{
    cft_version = cft_version_text;
    cft_init_hook();
    cft_int2smp_init();
}

void cft_set_own_name(const char *name)
{
    cft_own_name = name;
}

int cft_get_mode(void)
{
    return cft_mode;
}

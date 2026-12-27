// thread-local storage directory for the image

#include "xapi/image.h"
#include "xapi/tls.h"

const IMAGE_TLS_DIRECTORY _tls_used = {
#include "xapi/tls_used/_tls_used.inc"
};

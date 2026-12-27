// the data of the requests to the KDC, as kerberos.h says of each

#include <winnt.h>
#include "xonline/kerberos.h"
#include "xonline/kerberos_asn1.h"
#include "xonline/section.h"

KrbIntList xo_kerb_encryption_types = {
#include "xonline/kerberos_data/xo_kerb_encryption_types.inc"
};

LARGE_INTEGER xo_kerb_max_time = {
#include "xonline/kerberos_data/xo_kerb_max_time.inc"
};

extern const ULONGLONG xo_kerb_client_version = {
#include "xonline/kerberos_data/xo_kerb_client_version.inc"
};

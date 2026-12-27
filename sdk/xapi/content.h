// metadata file header for a content package or a title update
#ifndef XAPI_CONTENT_H
#define XAPI_CONTENT_H
#include <windef.h>

// XapiContentHeader.magic, "XCSF" in the file
#define XAPI_CONTENT_MAGIC 'FSCX'
// XapiContentHeader.flags: the file is a title update's
#define XAPI_CONTENT_FLAG_UPDATE 0x1

// the start of a file's header, all that XAPI keeps of it. the whole header is
// header_size bytes, which can be more than this record
typedef struct XapiContentHeader {
    // the HMAC-SHA1 of the header's bytes from magic on, keyed by the content
    // signature key of its title
    unsigned char digest[20];
    unsigned long magic; // XAPI_CONTENT_MAGIC
    unsigned long header_size; // bytes, the digest included
    unsigned long unk_1c;
    unsigned long flags;
    unsigned long title_id;
    unsigned char unk_28[12];
    // the data, which for a title update lists the versions it updates
    unsigned long data_offset; // bytes from the file's start
    unsigned long data_size;
    unsigned char data_digest[20]; // the SHA-1 of the data
    unsigned char unk_50[56];
} XapiContentHeader;

#ifdef __cplusplus
extern "C" {
#endif

// read the header at the start of file into *header, zeroed past header_size.
// verify checks its digest for title_id, or for the title the header names when
// title_id is 0. it returns FALSE with the last error set: ERROR_INVALID_DATA
// for a wrong magic, ERROR_ACCESS_DENIED for a wrong digest, or the error of a
// failed or short read. a header_size below 28 can run the read past *header
BOOL __stdcall XapiLoadContentMetadataHeader(void *file, unsigned long title_id,
                                             BOOL verify,
                                             XapiContentHeader *header);

#ifdef __cplusplus
}
#endif

#endif

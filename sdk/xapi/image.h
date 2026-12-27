// the title's image as the loader leaves it in memory: its header, its
// certificate and the directory of its thread-local data
#ifndef XAPI_IMAGE_H
#define XAPI_IMAGE_H

struct XbeSectionHeader;

// where the loader maps every image
#define XBE_IMAGE_BASE 0x10000
#define XeImageHeader() ((XbeHeader *)XBE_IMAGE_BASE)

// XbeHeader.init_flags: what XAPI readies before the title runs
#define XINIT_MOUNT_UTILITY_DRIVE 0x1
#define XINIT_FORMAT_UTILITY_DRIVE 0x2 // format the drive as it is mounted
// leave the hard disk alone: no check, no utility drive, no T: and no U:
#define XINIT_NO_SETUP_HARD_DISK 0x8
// make no directory for any title, and leave T: and U: unlinked
#define XINIT_DONT_MODIFY_HARD_DISK 0x10
// the top two bits hold n, for utility drive clusters of 16 KB << n
#define XINIT_UTILITY_CLUSTER_SHIFT 30

// the image's directory of its thread-local data. each thread's copy is the
// template, the data's initial bytes, and then SizeOfZeroFill zeros
typedef struct IMAGE_TLS_DIRECTORY {
    unsigned long StartAddressOfRawData; // the template's first byte
    unsigned long EndAddressOfRawData; // the byte past the template's last
    long *AddressOfIndex; // _tls_index
    void *AddressOfCallBacks;
    unsigned long SizeOfZeroFill; // bytes
    unsigned long Characteristics;
} IMAGE_TLS_DIRECTORY;

// the other titles a certificate may name
#define XBE_ALTERNATE_TITLE_COUNT 16

// the title's certificate
typedef struct XbeCertificate {
    unsigned long size; // bytes
    unsigned long time_date;
    unsigned long title_id;
    unsigned short title_name[40]; // UTF-16
    // the titles whose data this one may mount. a 0 ends a partial list
    unsigned long alternate_title_ids[XBE_ALTERNATE_TITLE_COUNT];
    unsigned long allowed_media;
    unsigned long game_region;
    unsigned long game_ratings;
    unsigned long disk_number;
    unsigned long version;
    unsigned char lan_key[16];
    unsigned char signature_key[16];
    // one for each of alternate_title_ids
    unsigned char alternate_signature_keys[XBE_ALTERNATE_TITLE_COUNT][16];
    unsigned long original_size;
    unsigned long online_service; // a name of four characters, or 0
    unsigned char unk_1d8[20];
} XbeCertificate;

// the image's header, which XeImageHeader gives
typedef struct XbeHeader {
    unsigned long magic;
    unsigned char signature[256];
    unsigned long base_address; // XBE_IMAGE_BASE
    unsigned long size_of_headers;
    unsigned long size_of_image;
    unsigned long size_of_image_header;
    unsigned long time_date;
    XbeCertificate *certificate;
    unsigned long section_count;
    struct XbeSectionHeader *sections; // section_count of them
    unsigned long init_flags; // XINIT_ flags
    void *entry_point;
    IMAGE_TLS_DIRECTORY *tls;
    // the stack of a thread or a fiber that asks for no size, in bytes
    unsigned long stack_commit;
    // the sizes XapiProcessHeap is made with, in bytes
    unsigned long heap_reserve;
    unsigned long heap_commit;
    unsigned long pe_base_address;
    unsigned long pe_size_of_image;
    unsigned long pe_checksum;
    unsigned long pe_time_date;
    char *debug_path_name;
    char *debug_file_name;
    unsigned short *debug_unicode_file_name;
    void *kernel_thunk_table;
    void *import_directory;
    unsigned long library_version_count;
    void *library_versions;
    void *kernel_library_version;
    void *xapi_library_version;
    void *logo_bitmap;
    unsigned long logo_bitmap_size;
    unsigned long unk_178[3];
} XbeHeader;

#endif
